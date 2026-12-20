#include <QtTest/QtTest>

#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <algorithm>

#include "Application/CurriculumGenerationJob.h"
#include "Application/CurriculumService.h"
#include "Application/DependencyService.h"
#include "Application/RelationService.h"
#include "Application/SubjectService.h"
#include "Domain/Curriculum.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/RelationRepository.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

class TestE12CCurriculumService : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_db = new Database(QStringLiteral("e12c-curriculum-test"));
        const AppError err = m_db->open(m_dir.path() + QStringLiteral("/curriculum.db"));
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QCOMPARE(m_db->schemaVersion(), 29);
    }

    void cleanupTestCase()
    {
        delete m_db;
        m_db = nullptr;
    }

    void dagOrderOverridesImportance()
    {
        // E12-B §1.3 硬约束：低 importance 但为前置的节点，必须排在高 importance 后继之前。
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("DAG顺序%1").arg(++counter));
        QVERIFY(subjectId > 0);
        const qint64 base = addNode(subjectId, QStringLiteral("梯度下降"), 1);
        const qint64 next = addNode(subjectId, QStringLiteral("反向传播"), 3);
        QVERIFY(base > 0 && next > 0);
        QVERIFY(addRelation(subjectId, base, next, RelationType::Prerequisite, 0.7, true) > 0);

        CurriculumService service(*m_db);
        QList<ModuleDraft> modules;
        CurriculumBuildReport report;
        QVERIFY(service.preview(subjectId, {}, &modules, &report).isOk());
        QCOMPARE(report.scheduledCount, 2);
        QVERIFY(report.orderFromDag);

        const QStringList titles = collectTitles(modules);
        QCOMPARE(titles.first(), QStringLiteral("梯度下降")); // 低 importance 的前置排第一
        QCOMPARE(titles.last(), QStringLiteral("反向传播"));

        // 关键断言：order_index 严格按 DAG 拓扑序，与 importance 无关。
        QCOMPARE(lessonOrderIndex(modules, QStringLiteral("梯度下降")), 0);
        QCOMPARE(lessonOrderIndex(modules, QStringLiteral("反向传播")), 1);

        // 落库后复查真实 order_index（不是只验草稿列表顺序）。
        CurriculumRepository repo(*m_db);
        QVERIFY(repo.rebuildFromKnowledge(subjectId, modules, CurriculumService::algorithmVersion()).isOk());
        QList<CurriculumRepository::LessonRow> lessons;
        QVERIFY(repo.listLessons(subjectId, &lessons).isOk());
        QCOMPARE(lessons.size(), 2);
        QCOMPARE(lessons.at(0).title, QStringLiteral("梯度下降"));
        QCOMPARE(lessons.at(0).orderIndex, 0);
        QCOMPARE(lessons.at(1).title, QStringLiteral("反向传播"));
        QCOMPARE(lessons.at(1).orderIndex, 1);
    }

    void moduleOrderFollowsDagLevels()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("分层模块%1").arg(++counter));
        QVERIFY(subjectId > 0);
        const qint64 a = addNode(subjectId, QStringLiteral("第一层"), 1);
        const qint64 b = addNode(subjectId, QStringLiteral("第二层"), 3);
        const qint64 c = addNode(subjectId, QStringLiteral("第三层"), 2);
        QVERIFY(a > 0 && b > 0 && c > 0);
        QVERIFY(addRelation(subjectId, a, b, RelationType::Prerequisite, 0.7, true) > 0);
        QVERIFY(addRelation(subjectId, b, c, RelationType::Prerequisite, 0.7, true) > 0);

        CurriculumBuildOptions options;
        options.lessonsPerModule = 1;
        CurriculumService service(*m_db);
        QList<ModuleDraft> modules;
        CurriculumBuildReport report;
        QVERIFY(service.preview(subjectId, options, &modules, &report).isOk());
        QCOMPARE(modules.size(), 3);
        QCOMPARE(modules.at(0).title, QStringLiteral("第1阶段"));
        QCOMPARE(modules.at(0).lessons.first().title, QStringLiteral("第一层"));
        QCOMPARE(modules.at(2).lessons.first().title, QStringLiteral("第三层"));
        QCOMPARE(report.moduleCount, 3);
    }

    void cyclicNodesAreReportedNotDropped()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("环报告%1").arg(++counter));
        QVERIFY(subjectId > 0);
        const qint64 a = addNode(subjectId, QStringLiteral("环A"), 2);
        const qint64 b = addNode(subjectId, QStringLiteral("环B"), 2);
        const qint64 free = addNode(subjectId, QStringLiteral("独立点"), 1);
        QVERIFY(a > 0 && b > 0 && free > 0);
        QVERIFY(addRelation(subjectId, a, b, RelationType::Prerequisite, 0.7, true) > 0);
        QVERIFY(addRelation(subjectId, b, a, RelationType::Prerequisite, 0.7, true) > 0);

        CurriculumService service(*m_db);
        QList<ModuleDraft> modules;
        CurriculumBuildReport report;
        QVERIFY(service.preview(subjectId, {}, &modules, &report).isOk());
        QVERIFY2(report.cycleCount > 0, "cycle must be reported");
        QVERIFY2(!report.cycleExplanations.isEmpty(), "cycle explanation required");
        // 环内节点不静默裁剪：3 个知识点都要有课时。
        QCOMPARE(report.scheduledCount, 3);
        const QStringList titles = collectTitles(modules);
        QVERIFY(titles.contains(QStringLiteral("环A")));
        QVERIFY(titles.contains(QStringLiteral("环B")));
        QVERIFY(titles.contains(QStringLiteral("独立点")));
    }

    void everyLessonHasPrimaryKnowledgeMapping()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("映射归属%1").arg(++counter));
        QVERIFY(subjectId > 0);
        const qint64 a = addNode(subjectId, QStringLiteral("概念甲"), 2);
        const qint64 b = addNode(subjectId, QStringLiteral("概念乙"), 2);
        QVERIFY(addRelation(subjectId, a, b, RelationType::Prerequisite, 0.7, true) > 0);

        CurriculumService service(*m_db);
        QList<ModuleDraft> modules;
        QVERIFY(service.preview(subjectId, {}, &modules).isOk());
        QList<ModuleDraft> toSave = modules;
        // preview 不落库：此时还没有课程表行。
        CurriculumRepository repo(*m_db);
        QList<CurriculumRepository::LessonRow> before;
        QVERIFY(repo.listLessons(subjectId, &before).isOk());
        QVERIFY(before.isEmpty());

        QVERIFY(repo.rebuildFromKnowledge(subjectId, toSave, CurriculumService::algorithmVersion()).isOk());
        QList<CurriculumRepository::LessonRow> after;
        QVERIFY(repo.listLessons(subjectId, &after).isOk());
        QCOMPARE(after.size(), 2);

        QSqlQuery q(m_db->connection());
        QVERIFY(q.exec(QStringLiteral(
            "SELECT COUNT(*) FROM lesson_knowledge_mapping WHERE teaching_role='primary'")));
        QVERIFY(q.next());
        QVERIFY2(q.value(0).toInt() >= 2, "each lesson must have a primary knowledge mapping");
        const QString titles = collectTitles(toSave).join(QLatin1Char(','));
        QVERIFY(titles.contains(QStringLiteral("概念甲")));
        QVERIFY(titles.contains(QStringLiteral("概念乙")));
        Q_UNUSED(a);
        Q_UNUSED(b);
    }

    void rebuildRejectsUserModifiedLessons()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("用户修改保护%1").arg(++counter));
        QVERIFY(subjectId > 0);
        addNode(subjectId, QStringLiteral("受保护概念"), 2);

        CurriculumService service(*m_db);
        QList<ModuleDraft> modules;
        QVERIFY(service.preview(subjectId, {}, &modules).isOk());
        CurriculumRepository repo(*m_db);
        QVERIFY(repo.rebuildFromKnowledge(subjectId, modules, CurriculumService::algorithmVersion()).isOk());

        QSqlQuery q(m_db->acquireForCurrentThread());
        QVERIFY(q.prepare(QStringLiteral(
            "UPDATE curriculum_lessons SET user_modified=1 WHERE subject_id=?")));
        q.addBindValue(subjectId);
        QVERIFY(q.exec());

        modules.clear();
        QVERIFY(service.preview(subjectId, {}, &modules).isOk());
        const AppError err = repo.rebuildFromKnowledge(subjectId, modules, CurriculumService::algorithmVersion());
        QVERIFY2(!err.isOk(), "rebuild must reject when user-modified lessons exist");
        QCOMPARE(err.code(), ErrorCode::PermissionDenied);
    }

    void generationJobBuildsFromKnowledgeInBackground()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("后台重建%1").arg(++counter));
        QVERIFY(subjectId > 0);
        const qint64 a = addNode(subjectId, QStringLiteral("前置"), 1);
        const qint64 b = addNode(subjectId, QStringLiteral("后继"), 3);
        QVERIFY(addRelation(subjectId, a, b, RelationType::Prerequisite, 0.7, true) > 0);

        CurriculumGenerationJob job(*m_db, nullptr);
        QSignalSpy spy(&job, &CurriculumGenerationJob::finished);
        job.startFromKnowledge(subjectId);
        QVERIFY2(spy.wait(5000), "background curriculum generation must finish");
        QCOMPARE(spy.size(), 1);
        const QList<QVariant> args = spy.takeFirst();
        QCOMPARE(args.at(0).toInt(), static_cast<int>(ErrorCode::NoError));
        QVERIFY(args.at(2).toString().contains(QStringLiteral("orderFromDag=1")));

        CurriculumRepository repo(*m_db);
        QList<CurriculumRepository::LessonRow> lessons;
        QVERIFY(repo.listLessons(subjectId, &lessons).isOk());
        QCOMPARE(lessons.size(), 2);
        QCOMPARE(lessons.first().title, QStringLiteral("前置"));
    }

private:
    qint64 newSubject(const QString &name)
    {
        qint64 id = 0;
        if (!SubjectService(*m_db).create(name, QString(), QString(), &id).isOk())
            return 0;
        return id;
    }

    qint64 addNode(qint64 subjectId, const QString &name, int importance)
    {
        KnowledgeCandidate candidate;
        candidate.name = name;
        candidate.summary = QStringLiteral("fixture: %1").arg(name);
        candidate.score = 0.5;
        candidate.confidence = 0.5;
        candidate.algorithm = QStringLiteral("fixture");
        candidate.algorithmVersion = QStringLiteral("v1");
        qint64 id = 0;
        if (!KnowledgeRepository(*m_db).upsertCandidate(subjectId, candidate, nullptr, &id).isOk())
            return 0;
        QSqlQuery q(m_db->acquireForCurrentThread());
        q.prepare(QStringLiteral("UPDATE knowledge_points SET importance=? WHERE id=?"));
        q.addBindValue(importance);
        q.addBindValue(id);
        q.exec();
        return id;
    }

    qint64 addRelation(qint64 subjectId, qint64 from, qint64 to, RelationType type,
                       double confidence, bool confirmed)
    {
        KnowledgeRelation relation;
        relation.subjectId = subjectId;
        relation.sourceId = from;
        relation.targetId = to;
        relation.type = type;
        relation.confidence = confidence;
        relation.sourceType = QStringLiteral("auto");
        relation.reason = QStringLiteral("fixture");
        relation.algorithm = QStringLiteral("fixture");
        relation.algorithmVersion = QStringLiteral("v1");

        RelationRepository repo(*m_db);
        RelationRepository::UpsertStat stat;
        if (!repo.upsert(subjectId, { relation }, &stat).isOk())
            return 0;
        QList<KnowledgeRelation> all;
        if (!repo.list(subjectId, -1, &all).isOk())
            return 0;
        qint64 id = 0;
        for (const KnowledgeRelation &item : all)
            if (item.sourceId == from && item.targetId == to && item.type == type)
            {
                id = item.id;
                break;
            }
        if (id > 0 && confirmed && !RelationService(*m_db).accept(id).isOk())
            return 0;
        return id;
    }

    static QStringList collectTitles(const QList<ModuleDraft> &modules)
    {
        QStringList out;
        for (const ModuleDraft &m : modules)
            for (const LessonDraft &l : m.lessons)
                out.append(l.title);
        return out;
    }

    static int lessonOrderIndex(const QList<ModuleDraft> &modules, const QString &title)
    {
        int idx = 0;
        for (const ModuleDraft &m : modules)
            for (const LessonDraft &l : m.lessons)
            {
                if (l.title == title)
                    return idx;
                ++idx;
            }
        return -1;
    }

    QTemporaryDir m_dir;
    Database *m_db = nullptr;
};

QTEST_MAIN(TestE12CCurriculumService)
#include "test_e12c_curriculum_service.moc"
