#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <algorithm>

#include "Application/CurriculumPlanner.h"
#include "Application/CurriculumValidator.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/NullSemanticEnhancer.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

class TestE12BCurriculum : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_db = new Database(QStringLiteral("e12b-curriculum-test"));
        const AppError err = m_db->open(m_dir.path() + QStringLiteral("/curriculum.db"));
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QCOMPARE(m_db->schemaVersion(), 23);
        QVERIFY(tableExists(QStringLiteral("curriculum_lessons")));
        QVERIFY(tableExists(QStringLiteral("lesson_sections")));
        QVERIFY(tableExists(QStringLiteral("curriculum_generation_jobs")));
    }

    void cleanupTestCase()
    {
        delete m_db;
        m_db = nullptr;
    }

    void learnabilityGateRejectsThinContent()
    {
        QList<SectionDraft> sections;
        auto add = [&sections](SectionType type, const QString &text) {
            SectionDraft s;
            s.type = type;
            s.content = text;
            sections.append(s);
        };
        add(SectionType::Objective, QString(40, QLatin1Char('a')));
        add(SectionType::Principle, QString(120, QLatin1Char('b')));
        add(SectionType::Example, QString(80, QLatin1Char('c')));
        add(SectionType::SelfCheck, QStringLiteral("自测题：请说明用途。参考答案：用于验证理解。"));
        QVERIFY(CurriculumValidator::checkLearnability(sections).passed);

        sections[2].content = QStringLiteral("太短");
        const GateResult failed = CurriculumValidator::checkLearnability(sections);
        QVERIFY(!failed.passed);
        QVERIFY(!gateReason(failed).isEmpty());
    }

    void validatorReportsMissingCore()
    {
        QList<ModuleDraft> modules;
        ModuleDraft m;
        m.title = QStringLiteral("基础");
        modules.append(m);
        const ValidationReport report = CurriculumValidator::validateOutline(
            modules, QStringList{ QStringLiteral("内存管理") });
        QVERIFY(!report.passed());
        QVERIFY(std::any_of(report.gaps.begin(), report.gaps.end(), [](const GapItem &g) {
            return g.id == QStringLiteral("G-MISSING");
        }));
    }

    void plannerDegradedModeKeepsDraftWhenEvidenceMissing()
    {
        SubjectService subjects(*m_db);
        qint64 subjectId = 0;
        QVERIFY(subjects.create(QStringLiteral("无资料主题"), QStringLiteral("无资料主题"),
                                QString(), &subjectId).isOk());

        CurriculumRepository repo(*m_db);
        NullSemanticEnhancer nullEnhancer;
        CurriculumPlanner planner(*m_db, &repo, &nullEnhancer);
        QString status;
        ValidationReport report;
        const AppError err = planner.build(subjectId, QStringLiteral("无资料主题"),
                                           QStringList{ QStringLiteral("基础") },
                                           QStringList{}, &status, &report);
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QVERIFY(status.contains(QStringLiteral("draft")));
        QList<CurriculumRepository::LessonRow> lessons;
        QVERIFY(repo.listReadyLessons(subjectId, &lessons).isOk());
        QVERIFY(lessons.isEmpty());
    }

    void plannerWithEvidenceMarksReadyAndExports()
    {
        static int counter = 0;
        SubjectService subjects(*m_db);
        const QString name = QStringLiteral("证据主题%1").arg(++counter);
        qint64 subjectId = 0;
        QVERIFY(subjects.create(name, name, QString(), &subjectId).isOk());

        QStringList evidence;
        evidence << QStringLiteral("核心原理：该知识点通过明确输入、处理与输出三阶段完成工作，详见公开资料中的分步说明。")
                 << QStringLiteral("示例：定义变量 x 后执行 sum = x + 1，逐步解释每一步的作用与边界情况。");
        CurriculumRepository repo(*m_db);
        NullSemanticEnhancer nullEnhancer;
        CurriculumPlanner planner(*m_db, &repo, &nullEnhancer);
        QString status;
        ValidationReport report;
        QVERIFY(planner.build(subjectId, name, QStringList{ QStringLiteral("基础") }, evidence,
                              &status, &report).isOk());
        QList<CurriculumRepository::LessonRow> lessons;
        QVERIFY(repo.listReadyLessons(subjectId, &lessons).isOk());
        QVERIFY(!lessons.isEmpty());
        for (const auto &lesson : lessons)
            QVERIFY2(!lesson.contentOrigin.isEmpty(), "content_origin must be set");

        QJsonObject exported;
        QVERIFY(repo.exportForEvaluation(subjectId, name, &exported).isOk());
        QVERIFY(exported.value(QStringLiteral("nodes")).toArray().size() > 0);
    }

    void exportRealPipelineTrees()
    {
        QFile file(QDir::current().filePath(QStringLiteral("../resources/discovery/domain_profiles.json")));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        QVERIFY(doc.isObject());
        const QJsonArray profiles = doc.object().value(QStringLiteral("profiles")).toArray();
        const QJsonArray generic = doc.object().value(QStringLiteral("generic"))
                                       .toObject().value(QStringLiteral("dimensions")).toArray();

        struct Spec { const char *id; const char *topic; };
        const Spec specs[] = {
            { "cpp", "cpp" },
            { "python", "python" },
            { "machine-learning", "machine-learning" },
            { nullptr, "signal-processing" },
        };
        for (const Spec &spec : specs)
        {
            QJsonObject pack;
            for (const QJsonValue &v : profiles)
            {
                const QJsonObject p = v.toObject();
                if (p.value(QStringLiteral("id")).toString() == QString::fromUtf8(spec.id))
                {
                    pack = p;
                    break;
                }
            }
            QStringList seeds;
            if (!pack.isEmpty())
            {
                for (const QJsonValue &dv : pack.value(QStringLiteral("dimensions")).toArray())
                {
                    const QJsonObject d = dv.toObject();
                    const QString category = d.value(QStringLiteral("name")).toString();
                    for (const QJsonValue &kv : d.value(QStringLiteral("keywords")).toArray())
                        if (kv.isString())
                            seeds << category + QLatin1Char('|') + kv.toString();
                }
            }
            else
            {
                // 域外主题：只使用通用维度框架，不使用任何 pack，也不写死信号处理结构。
                for (const QJsonValue &dv : generic)
                {
                    const QJsonObject d = dv.toObject();
                    const QString category = d.value(QStringLiteral("name")).toString();
                    const QJsonArray keywords = d.value(QStringLiteral("keywords")).toArray();
                    if (keywords.isEmpty())
                        seeds << category + QLatin1Char('|')
                                 + d.value(QStringLiteral("description")).toString();
                    else
                        for (const QJsonValue &kv : keywords)
                            if (kv.isString())
                                seeds << category + QLatin1Char('|') + kv.toString();
                }
            }
            QStringList evidence;
            for (const QString &seed : seeds)
            {
                const QStringList parts = seed.split(QLatin1Char('|'), Qt::KeepEmptyParts);
                if (parts.size() == 2)
                    evidence << QStringLiteral("公开资料整理：%1 包含 %2。请按定义、原理、步骤与示例逐步学习。")
                                    .arg(parts.first()).arg(parts.at(1).left(300));
            }

            SubjectService subjects(*m_db);
            const QString name = QString::fromUtf8(spec.topic);
            qint64 subjectId = 0;
            QVERIFY(subjects.create(name + QStringLiteral("-eval"), name, QString(), &subjectId).isOk());
            CurriculumRepository repo(*m_db);
            NullSemanticEnhancer nullEnhancer;
            CurriculumPlanner planner(*m_db, &repo, &nullEnhancer);
            QString status;
            QVERIFY(planner.build(subjectId, name, seeds, evidence, &status, nullptr).isOk());
            QJsonObject actual;
            QVERIFY(repo.exportForEvaluation(subjectId, name, &actual).isOk());
            const QString outPath = QDir::current().filePath(
                QStringLiteral("actual_%1_degraded.json").arg(QString::fromUtf8(spec.topic)));
            QFile out(outPath);
            QVERIFY(out.open(QIODevice::WriteOnly));
            out.write(QJsonDocument(actual).toJson(QJsonDocument::Indented));
        }
    }

private:
    bool tableExists(const QString &name) const
    {
        return m_db->connection().tables().contains(name);
    }

    QString gateReason(const GateResult &g) const { return g.reasons.join(QStringLiteral(";")); }

    QTemporaryDir m_dir;
    Database *m_db = nullptr;
};

QTEST_MAIN(TestE12BCurriculum)
#include "test_e12b_curriculum.moc"
