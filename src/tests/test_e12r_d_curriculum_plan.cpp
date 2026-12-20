#include <QtTest/QtTest>

#include <QHash>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <memory>

#include "Application/ContentGenerationService.h"
#include "Application/CurriculumService.h"
#include "Application/CurriculumValidator.h"
#include "Application/RelationService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/Curriculum.h"
#include "Domain/StudyPlan.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/RelationRepository.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

namespace
{

QString richContent(const QString &title)
{
    return QStringLiteral(
               "%1 是 C++ 编程中的核心概念，用于在对象作用域结束时自动管理资源并避免内存泄漏。\n"
               "核心原理：%1 通过 RAII（资源获取即初始化）把资源生命周期绑定到对象上，"
               "对象构造时获取资源、析构时自动释放，从而避免忘记释放或异常路径下的泄漏。\n"
               "```cpp\n#include <memory>\nint main() { std::unique_ptr<int> p(new int(42)); return *p; }\n```\n"
               "使用时注意：不要手动释放同一资源；传入函数时留意所有权是否转移；"
               "多线程共享时保证访问安全；理解移动语义与拷贝的区别，并留意悬垂引用。")
        .arg(title);
}

struct Fx
{
    QTemporaryDir dir;
    std::unique_ptr<Database> db;

    bool open(const QString &tag)
    {
        if (!dir.isValid())
            return false;
        db = std::make_unique<Database>(QStringLiteral("e12rd-%1").arg(tag));
        return db->open(dir.path() + QStringLiteral("/%1.db").arg(tag)).isOk();
    }

    qint64 newSubject(const QString &name)
    {
        qint64 id = 0;
        if (!SubjectService(*db).create(name, QString(), QString(), &id).isOk())
            return 0;
        return id;
    }

    qint64 addNode(qint64 subjectId, const QString &name, const QString &description,
                   const QString &content, int difficulty = -1, int minutes = -1,
                   qint64 parentId = 0)
    {
        KnowledgeCandidate candidate;
        candidate.name = name;
        candidate.summary = description;
        candidate.score = 0.5;
        candidate.confidence = 0.5;
        candidate.algorithm = QStringLiteral("fixture");
        candidate.algorithmVersion = QStringLiteral("v1");
        qint64 id = 0;
        if (!KnowledgeRepository(*db).upsertCandidate(subjectId, candidate, nullptr, &id).isOk())
            return 0;
        QSqlQuery q(db->acquireForCurrentThread());
        if (!q.prepare(QStringLiteral(
                "UPDATE knowledge_points SET description=?,content=?,difficulty=?,"
                "estimated_minutes=?,parent_id=? WHERE id=?")))
            return 0;
        q.addBindValue(description.isNull() ? QStringLiteral("") : description);
        q.addBindValue(content.isNull() ? QStringLiteral("") : content);
        q.addBindValue(difficulty > 0 ? difficulty : 2);
        q.addBindValue(minutes > 0 ? minutes : 20);
        q.addBindValue(parentId > 0 ? QVariant(parentId) : QVariant());
        q.addBindValue(id);
        if (!q.exec())
            return 0;
        return id;
    }

    qint64 addRelation(qint64 subjectId, qint64 from, qint64 to)
    {
        KnowledgeRelation relation;
        relation.subjectId = subjectId;
        relation.sourceId = from;
        relation.targetId = to;
        relation.type = RelationType::Prerequisite;
        relation.confidence = 0.8;
        relation.sourceType = QStringLiteral("auto");
        relation.reason = QStringLiteral("fixture");
        relation.algorithm = QStringLiteral("fixture");
        relation.algorithmVersion = QStringLiteral("v1");

        RelationRepository repo(*db);
        RelationRepository::UpsertStat stat;
        if (!repo.upsert(subjectId, { relation }, &stat).isOk())
            return 0;
        QList<KnowledgeRelation> all;
        if (!repo.list(subjectId, -1, &all).isOk())
            return 0;
        qint64 id = 0;
        for (const KnowledgeRelation &item : all)
            if (item.sourceId == from && item.targetId == to && item.type == RelationType::Prerequisite)
            {
                id = item.id;
                break;
            }
        if (id > 0 && !RelationService(*db).accept(id).isOk())
            return 0;
        return id;
    }

    bool buildCourse(qint64 subjectId, QList<qint64> *lessonIds,
                     CurriculumBuildReport *reportOut = nullptr)
    {
        CurriculumService service(*db);
        QList<ModuleDraft> modules;
        if (!service.preview(subjectId, {}, &modules, reportOut).isOk())
            return false;
        return CurriculumRepository(*db)
            .rebuildFromKnowledge(subjectId, modules, CurriculumService::algorithmVersion(), lessonIds)
            .isOk();
    }
};

} // namespace

class TestE12RDCurriculumPlan : public QObject
{
    Q_OBJECT

private slots:
    void modulesFollowKnowledgeTree();
    void lessonsCarryRealMetadataAndPrerequisites();
    void dependencyOrderRejectsMisorderedLessons();
    void cyclesReportedAsOrderViolations();
    void contentBasedEstimateUpdatesLessonMinutes();
    void dailyPlanUsesLessonTitlesAndEstimates();
};

void TestE12RDCurriculumPlan::modulesFollowKnowledgeTree()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("tree")));
    const qint64 subjectId = fx.newSubject(QStringLiteral("C++ 模块组织"));
    QVERIFY(subjectId > 0);

    const qint64 rootA = fx.addNode(subjectId, QStringLiteral("基础语法"),
                                    QStringLiteral("C++ 程序的词法与类型基础。"), QString(), 1, 15);
    const qint64 childA = fx.addNode(subjectId, QStringLiteral("变量与类型"),
                                     QStringLiteral("基本类型、字面量与类型转换。"),
                                     richContent(QStringLiteral("变量与类型")), 3, 35, rootA);
    const qint64 rootB = fx.addNode(subjectId, QStringLiteral("内存管理"),
                                    QStringLiteral("对象生命周期与资源管理。"), QString(), 1, 15);
    const qint64 childB = fx.addNode(subjectId, QStringLiteral("智能指针"),
                                     QStringLiteral("unique_ptr 与 shared_ptr 的所有权语义。"),
                                     richContent(QStringLiteral("智能指针")), 4, 50, rootB);
    QVERIFY(rootA > 0 && childA > 0 && rootB > 0 && childB > 0);

    CurriculumService service(*fx.db);
    QList<ModuleDraft> modules;
    CurriculumBuildReport report;
    QVERIFY(service.preview(subjectId, {}, &modules, &report).isOk());

    // 模块来自真实知识树根节点，而不是「第N阶段 / 课程体系」占位名。
    QCOMPARE(modules.size(), 2);
    QCOMPARE(modules.at(0).title, QStringLiteral("基础语法"));
    QCOMPARE(modules.at(0).lessons.size(), 2);
    QVERIFY2(modules.at(0).description.contains(QStringLiteral("词法")), "模块说明应取自根节点真实描述");
    QVERIFY(modules.at(0).learningGoal.contains(QStringLiteral("基础语法")));
    QCOMPARE(modules.at(1).title, QStringLiteral("内存管理"));
    QCOMPARE(modules.at(1).lessons.size(), 2);
    QVERIFY(modules.at(1).description.contains(QStringLiteral("生命周期")));
    QCOMPARE(report.moduleCount, 2);
    QVERIFY(report.orderFromDag);
}

void TestE12RDCurriculumPlan::lessonsCarryRealMetadataAndPrerequisites()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("meta")));
    const qint64 subjectId = fx.newSubject(QStringLiteral("机器学习 课程元数据"));
    QVERIFY(subjectId > 0);

    const qint64 a = fx.addNode(subjectId, QStringLiteral("梯度下降"),
                                QStringLiteral("一种按负梯度方向迭代优化的方法。"), QString(), 3, 30);
    const qint64 b = fx.addNode(subjectId, QStringLiteral("反向传播"),
                                QStringLiteral("按链式法则逐层计算梯度的方法。"), QString(), 4, 45);
    QVERIFY(a > 0 && b > 0);
    QVERIFY(fx.addRelation(subjectId, a, b) > 0);

    CurriculumService service(*fx.db);
    QList<ModuleDraft> modules;
    CurriculumBuildReport report;
    QVERIFY(service.preview(subjectId, {}, &modules, &report).isOk());
    QCOMPARE(report.scheduledCount, 2);
    QCOMPARE(report.orderViolationCount, 0);
    QVERIFY(report.notes.join(QStringLiteral(" ")).isEmpty()
            || !report.notes.join(QStringLiteral(" ")).contains(QStringLiteral("先修")));

    QList<LessonDraft> lessons;
    for (const ModuleDraft &m : modules)
        lessons.append(m.lessons);
    QCOMPARE(lessons.size(), 2);
    const LessonDraft &first = lessons.at(0);
    const LessonDraft &second = lessons.at(1);
    QCOMPARE(first.title, QStringLiteral("梯度下降"));
    QCOMPARE(first.difficulty, 3);
    QCOMPARE(first.estimatedMinutes, 30);
    QVERIFY2(first.goals.join(QStringLiteral(" ")).contains(QStringLiteral("负梯度方向")),
             "学习目标应来自知识点真实简介");
    QVERIFY(first.prerequisiteKeys.isEmpty());

    QCOMPARE(second.title, QStringLiteral("反向传播"));
    QCOMPARE(second.difficulty, 4);
    QCOMPARE(second.estimatedMinutes, 45);
    QVERIFY(second.prerequisiteKeys.contains(QString::number(a)));
    QVERIFY(second.prerequisiteTitles.contains(QStringLiteral("梯度下降")));

    // 先修课时 id 必须真实落库（prerequisite_lesson_ids_json），不是空数组。
    QList<qint64> lessonIds;
    QVERIFY(CurriculumRepository(*fx.db)
                .rebuildFromKnowledge(subjectId, modules, CurriculumService::algorithmVersion(), &lessonIds)
                .isOk());
    QCOMPARE(lessonIds.size(), 2);

    QList<CurriculumRepository::LessonRow> rows;
    QVERIFY(CurriculumRepository(*fx.db).listLessons(subjectId, &rows).isOk());
    QCOMPARE(rows.size(), 2);
    const CurriculumRepository::LessonRow &rowA = rows.at(0);
    const CurriculumRepository::LessonRow &rowB = rows.at(1);
    QCOMPARE(rowA.title, QStringLiteral("梯度下降"));
    QCOMPARE(rowB.title, QStringLiteral("反向传播"));
    QVERIFY2(rowB.prerequisiteTitles.contains(QString::number(rowA.id)),
             qPrintable(QStringLiteral("先修课时 id 未落库：%1")
                            .arg(rowB.prerequisiteTitles.join(QStringLiteral(",")))));
}

void TestE12RDCurriculumPlan::dependencyOrderRejectsMisorderedLessons()
{
    ModuleDraft module;
    module.title = QStringLiteral("顺序测试");

    LessonDraft a;
    a.title = QStringLiteral("先修A");
    a.knowledgeKeys = QStringList{ QStringLiteral("1") };

    LessonDraft b;
    b.title = QStringLiteral("后继B");
    b.knowledgeKeys = QStringList{ QStringLiteral("2") };
    b.prerequisiteKeys = QStringList{ QStringLiteral("1") };

    // 错序：后继排在先修前 → 校验必须拒绝并指出具体课时。
    module.lessons = { b, a };
    GateResult wrong = CurriculumValidator::checkDependencyOrder({ module });
    QVERIFY(!wrong.passed);
    QVERIFY2(!wrong.reasons.isEmpty(), "错序必须给出原因");
    QVERIFY(wrong.reasons.join(QStringLiteral(" ")).contains(QStringLiteral("后继B")));

    // 正确顺序 → 通过。
    module.lessons = { a, b };
    GateResult right = CurriculumValidator::checkDependencyOrder({ module });
    QVERIFY2(right.passed, qPrintable(right.reasons.join(QStringLiteral("；"))));

    // 先修缺失（键不在任何课时）同样不能静默通过。
    LessonDraft orphan;
    orphan.title = QStringLiteral("缺先修C");
    orphan.knowledgeKeys = QStringList{ QStringLiteral("3") };
    orphan.prerequisiteKeys = QStringList{ QStringLiteral("999") };
    module.lessons = { a, orphan };
    GateResult missing = CurriculumValidator::checkDependencyOrder({ module });
    QVERIFY(!missing.passed);
}

void TestE12RDCurriculumPlan::cyclesReportedAsOrderViolations()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("cycle")));
    const qint64 subjectId = fx.newSubject(QStringLiteral("依赖环 顺序"));
    QVERIFY(subjectId > 0);
    const qint64 x = fx.addNode(subjectId, QStringLiteral("环甲"), QStringLiteral("甲"), QString());
    const qint64 y = fx.addNode(subjectId, QStringLiteral("环乙"), QStringLiteral("乙"), QString());
    QVERIFY(x > 0 && y > 0);
    QVERIFY(fx.addRelation(subjectId, x, y) > 0);
    QVERIFY(fx.addRelation(subjectId, y, x) > 0);

    CurriculumService service(*fx.db);
    QList<ModuleDraft> modules;
    CurriculumBuildReport report;
    QVERIFY(service.preview(subjectId, {}, &modules, &report).isOk());
    // 环内课时不丢，但顺序违约如实计数并说明原因。
    QCOMPARE(report.scheduledCount, 2);
    QVERIFY2(report.orderViolationCount > 0, "依赖环导致的先修顺序违约必须如实报告");
    QVERIFY(report.notes.join(QStringLiteral(" ")).contains(QStringLiteral("先修")));
}

void TestE12RDCurriculumPlan::contentBasedEstimateUpdatesLessonMinutes()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("estimate")));
    const qint64 subjectId = fx.newSubject(QStringLiteral("C++ 内容估时"));
    QVERIFY(subjectId > 0);

    const qint64 rich = fx.addNode(subjectId, QStringLiteral("RAII 资源管理"),
                                   QStringLiteral("用对象生命周期管理资源。"),
                                   richContent(QStringLiteral("RAII 资源管理")), 3, 25);
    const qint64 thin = fx.addNode(subjectId, QStringLiteral("智能指针概述"),
                                   QStringLiteral("智能指针的用途。"),
                                   QStringLiteral("智能指针用于自动释放内存。"), 2, 25);
    QVERIFY(rich > 0 && thin > 0);
    QVERIFY(fx.addRelation(subjectId, rich, thin) > 0);

    QList<qint64> lessonIds;
    QVERIFY(fx.buildCourse(subjectId, &lessonIds));
    QCOMPARE(lessonIds.size(), 2);
    CurriculumRepository repo(*fx.db);
    QList<CurriculumRepository::LessonRow> before;
    QVERIFY(repo.listLessons(subjectId, &before).isOk());
    const int richLessonId = before.at(0).title == QStringLiteral("RAII 资源管理")
                                 ? static_cast<int>(before.at(0).id)
                                 : static_cast<int>(before.at(1).id);
    QCOMPARE(before.at(0).estimatedMinutes, 25);
    QCOMPARE(before.at(1).estimatedMinutes, 25);

    ContentGenerationService generator(*fx.db, nullptr);
    ContentGenerationOptions options;
    options.days = 3;
    options.minutesPerDay = 120;
    ContentGenerationReport genReport;
    const AppError err = generator.generateForSubject(subjectId, options, &genReport);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QVERIFY(genReport.sectionsWritten > 0);

    QList<CurriculumRepository::LessonRow> after;
    QVERIFY(repo.listLessons(subjectId, &after).isOk());
    QCOMPARE(after.size(), 2);

    for (const CurriculumRepository::LessonRow &row : after)
    {
        QList<CurriculumRepository::SectionRow> sections;
        QVERIFY(repo.listSections(row.id, &sections).isOk());
        int totalChars = 0;
        for (const CurriculumRepository::SectionRow &s : sections)
            totalChars += s.content.trimmed().size();
        const int expected = qBound(8, 5 + totalChars / 180, 90);
        QCOMPARE(row.estimatedMinutes, expected);
    }
    // 内容更多的课时估时更长（由内容体量推导，而非统一占位值）。
    int richMinutes = 0, thinMinutes = 0;
    for (const CurriculumRepository::LessonRow &row : after)
    {
        if (row.id == richLessonId)
            richMinutes = row.estimatedMinutes;
        else
            thinMinutes = row.estimatedMinutes;
    }
    QVERIFY2(richMinutes > thinMinutes,
             qPrintable(QStringLiteral("rich=%1 thin=%2").arg(richMinutes).arg(thinMinutes)));
    QVERIFY(richMinutes != 25 || thinMinutes != 25);
}

void TestE12RDCurriculumPlan::dailyPlanUsesLessonTitlesAndEstimates()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("plan")));
    const qint64 subjectId = fx.newSubject(QStringLiteral("C++ 每日课程计划"));
    QVERIFY(subjectId > 0);
    const qint64 a = fx.addNode(subjectId, QStringLiteral("引用与指针"),
                                QStringLiteral("引用的绑定与指针的区别。"),
                                richContent(QStringLiteral("引用与指针")), 2, 20);
    const qint64 b = fx.addNode(subjectId, QStringLiteral("RAII 资源管理"),
                                QStringLiteral("用对象生命周期管理资源。"),
                                richContent(QStringLiteral("RAII 资源管理")), 3, 20);
    QVERIFY(a > 0 && b > 0);
    QVERIFY(fx.addRelation(subjectId, a, b) > 0);

    QList<qint64> lessonIds;
    QVERIFY(fx.buildCourse(subjectId, &lessonIds));
    ContentGenerationService generator(*fx.db, nullptr);
    ContentGenerationOptions options;
    options.days = 3;
    options.minutesPerDay = 120;
    QVERIFY(generator.generateForSubject(subjectId, options).isOk());

    StudyPlanService plans(*fx.db);
    PlanGenerationResult result;
    QVERIFY2(plans.generateSimplified(subjectId, 120, 7, &result).isOk(),
             qPrintable(result.errorMessage));
    QVERIFY(result.usedCurriculum);
    QVERIFY(result.newTaskCount >= 2);

    // 课时标题可解析：今日/计划任务展示具体课程标题（而非知识点标题）。
    QString titleA, titleB;
    QVERIFY(plans.lessonTitleFor(lessonIds.at(0), &titleA).isOk());
    QVERIFY(plans.lessonTitleFor(lessonIds.at(1), &titleB).isOk());
    QCOMPARE(titleA, QStringLiteral("引用与指针"));
    QCOMPARE(titleB, QStringLiteral("RAII 资源管理"));
    QString ignored;
    QVERIFY(!plans.lessonTitleFor(0, &ignored).isOk());
    QVERIFY(!plans.lessonTitleFor(999999, &ignored).isOk());

    // 新学任务按课程顺序（DAG）排课，估时取内容推导后的课时估时。
    CurriculumRepository repo(*fx.db);
    QList<CurriculumRepository::LessonRow> rows;
    QVERIFY(repo.listLessons(subjectId, &rows).isOk());
    QHash<qint64, int> minutesByLesson;
    for (const CurriculumRepository::LessonRow &row : rows)
        minutesByLesson.insert(row.id, row.estimatedMinutes);

    QList<qint64> newTaskLessonOrder;
    for (const DailyTask &t : result.tasks)
    {
        if (t.taskType != TaskType::New)
            continue;
        QVERIFY(t.lessonId > 0);
        QCOMPARE(t.estimatedMinutes, minutesByLesson.value(t.lessonId));
        newTaskLessonOrder.append(t.lessonId);
        QString title;
        QVERIFY(plans.lessonTitleFor(t.lessonId, &title).isOk());
        QVERIFY(!title.trimmed().isEmpty());
        QVERIFY(title != QStringLiteral("知识点 #%1").arg(t.knowledgeId));
    }
    QCOMPARE(newTaskLessonOrder, lessonIds);
    QVERIFY2(minutesByLesson.value(lessonIds.at(0)) >= 8,
             "估时下限 8 分钟（内容体量推导）");
}

QTEST_MAIN(TestE12RDCurriculumPlan)
#include "test_e12r_d_curriculum_plan.moc"
