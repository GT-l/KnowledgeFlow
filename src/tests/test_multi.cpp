#include <QtTest/QtTest>

#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/AdaptivePlanService.h"
#include "Application/ClassificationService.h"
#include "Application/CrossSubjectService.h"
#include "Application/DuplicateService.h"
#include "Application/EffortService.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningService.h"
#include "Application/PacingService.h"
#include "Application/QuizService.h"
#include "Application/RelationService.h"
#include "Application/ReviewService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/CrossSubject.h"
#include "Domain/Pacing.h"
#include "Infrastructure/Database.h"
#include "Presentation/pages/SubjectsPage.h"

using namespace kf;

/**
 * @brief C00 多主题与数据隔离。
 *
 * 验收口径：
 *  1. 主题隔离是硬约束：同名知识点在不同主题互不影响，跨主题合并/父子一律拒绝；
 *  2. 跨主题引用是**受控例外**：默认关闭、必须写理由、必须核对知识点归属，
 *     引用只记录关系，不把数据混进来源主题；
 *  3. 归档主题只读：写入口统一返回 PermissionDenied，读路径不受影响；
 *     暂停（paused）不拦；resume 后恢复可写；
 *  4. 当前主题持久化到 user_settings，跨服务实例可读；主题被删后自动失效；
 *  5. 删除主题级联清理（含跨主题引用），且不影响其他主题。
 */
class TestMultiSubject : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void sameKnowledgeNameIsIsolatedPerSubject();
    void crossSubjectReferenceIsOffByDefault();
    void crossSubjectReferenceRequiresReasonAndOwnership();
    void crossSubjectReferenceIsListedBothDirections();
    void crossSubjectMergeAndParentAreRejected();
    void archivedSubjectIsReadOnly();
    void pausedSubjectStaysWritable();
    void resumedSubjectIsWritableAgain();
    void currentSubjectPersistsAndSurvivesDeletion();
    void deletingSubjectLeavesOtherSubjectIntact();
    void subjectsPageCanSwitchCurrentSubject();

private:
    qint64 newSubject(const QString &name);
    qint64 newKnowledge(qint64 subjectId, const QString &name);
    qint64 newQuestion(qint64 subjectId, qint64 knowledgeId);
    qint64 newPlan(qint64 subjectId);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::KnowledgeService> m_knowledge;
    std::unique_ptr<application::StudyPlanService> m_plans;
    std::unique_ptr<application::LearningService> m_learning;
    std::unique_ptr<application::QuizService> m_quiz;
    std::unique_ptr<application::ReviewService> m_review;
    std::unique_ptr<application::EffortService> m_effort;
    std::unique_ptr<application::DuplicateService> m_duplicates;
    std::unique_ptr<application::RelationService> m_relations;
    std::unique_ptr<application::ClassificationService> m_classification;
    std::unique_ptr<application::AdaptivePlanService> m_adaptive;
    std::unique_ptr<application::PacingService> m_pacing;
    std::unique_ptr<application::CrossSubjectService> m_cross;
};

void TestMultiSubject::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-multi-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/multi.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 21);

    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_knowledge = std::make_unique<application::KnowledgeService>(*m_db);
    m_plans = std::make_unique<application::StudyPlanService>(*m_db);
    m_learning = std::make_unique<application::LearningService>(*m_db);
    m_quiz = std::make_unique<application::QuizService>(*m_db);
    m_review = std::make_unique<application::ReviewService>(*m_db);
    m_effort = std::make_unique<application::EffortService>(*m_db);
    m_duplicates = std::make_unique<application::DuplicateService>(*m_db);
    m_relations = std::make_unique<application::RelationService>(*m_db);
    m_classification = std::make_unique<application::ClassificationService>(*m_db);
    m_adaptive = std::make_unique<application::AdaptivePlanService>(*m_db);
    m_pacing = std::make_unique<application::PacingService>(*m_db);
    m_cross = std::make_unique<application::CrossSubjectService>(*m_db);
}

qint64 TestMultiSubject::newSubject(const QString &name)
{
    qint64 id = 0;
    const domain::AppError err = m_subjects->create(name, QString(), QString(), &id);
    return err.isOk() ? id : 0;
}

qint64 TestMultiSubject::newKnowledge(qint64 subjectId, const QString &name)
{
    qint64 id = 0;
    const domain::AppError err =
        m_knowledge->create(subjectId, name, QStringLiteral("描述"), QStringLiteral("正文内容"),
                            &id);
    return err.isOk() ? id : 0;
}

qint64 TestMultiSubject::newQuestion(qint64 subjectId, qint64 knowledgeId)
{
    domain::Question question;
    question.subjectId = subjectId;
    question.knowledgeId = knowledgeId;
    question.questionType = domain::QuestionType::TrueFalse;
    question.content = QStringLiteral("判断题");
    question.answerData = QStringLiteral("\"true\"");
    question.verificationStatus = QStringLiteral("verified");
    qint64 id = 0;
    const domain::AppError err = m_quiz->createQuestion(question, &id);
    return err.isOk() ? id : 0;
}

qint64 TestMultiSubject::newPlan(qint64 subjectId)
{
    domain::PlanConfig config;
    config.subjectId = subjectId;
    config.startDate = QDate::currentDate();
    config.days = 5;
    config.dailyMinutes = 45;
    domain::PlanGenerationResult result;
    if (!m_plans->generate(config, &result).isOk())
        return 0;
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT id FROM study_plans WHERE subject_id = ? "
                             "ORDER BY id DESC LIMIT 1"));
    q.addBindValue(subjectId);
    if (!q.exec() || !q.next())
        return 0;
    const qint64 id = q.value(0).toLongLong();
    q.finish();
    return id;
}

void TestMultiSubject::sameKnowledgeNameIsIsolatedPerSubject()
{
    const qint64 a = newSubject(QStringLiteral("C00 主题A"));
    const qint64 b = newSubject(QStringLiteral("C00 主题B"));
    QVERIFY(a > 0 && b > 0);

    const qint64 ka = newKnowledge(a, QStringLiteral("同名知识点"));
    const qint64 kb = newKnowledge(b, QStringLiteral("同名知识点"));
    QVERIFY2(ka > 0 && kb > 0, "同名知识点在不同主题必须都能创建（隔离不是全局唯一）");
    QVERIFY(ka != kb);

    QList<domain::KnowledgeNode> listA;
    QList<domain::KnowledgeNode> listB;
    QVERIFY(m_knowledge->list(a, &listA).isOk());
    QVERIFY(m_knowledge->list(b, &listB).isOk());
    QCOMPARE(listA.size(), 1);
    QCOMPARE(listB.size(), 1);
    QCOMPARE(listA.first().id, ka);
    QCOMPARE(listB.first().id, kb);

    // 题目、计划、复习、评估都按 subject_id 取数，互不串。
    QVERIFY(newQuestion(a, ka) > 0);
    QList<domain::Question> questionsB;
    QVERIFY(m_quiz->listBySubject(b, &questionsB).isOk());
    QCOMPARE(questionsB.size(), 0);

    int enrolled = 0;
    QVERIFY(m_review->enroll(a, QDate::currentDate(), &enrolled).isOk());
    domain::ReviewStats statsB;
    QVERIFY(m_review->stats(b, QDate::currentDate(), &statsB).isOk());
    QCOMPARE(statsB.stateCount, 0);
}

void TestMultiSubject::crossSubjectReferenceIsOffByDefault()
{
    const qint64 a = newSubject(QStringLiteral("C00 引用-来源"));
    const qint64 b = newSubject(QStringLiteral("C00 引用-目标"));
    const qint64 kb = newKnowledge(b, QStringLiteral("被引用的知识点"));
    QVERIFY(a > 0 && b > 0 && kb > 0);

    bool enabled = true;
    QVERIFY(m_cross->isEnabled(&enabled).isOk());
    QVERIFY2(!enabled, "跨主题引用必须默认关闭");

    qint64 refId = 0;
    const domain::AppError err = m_cross->createRef(a, b, kb, QStringLiteral("先修关系"),
                                                    &refId);
    QCOMPARE(err.code(), domain::ErrorCode::PermissionDenied);
    QCOMPARE(refId, 0LL);

    int count = -1;
    QSqlQuery q(m_db->connection());
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM cross_subject_refs")));
    QVERIFY(q.next());
    count = q.value(0).toInt();
    q.finish();
    QCOMPARE(count, 0); // 关闭时不得留下任何痕迹
}

void TestMultiSubject::crossSubjectReferenceRequiresReasonAndOwnership()
{
    const qint64 a = newSubject(QStringLiteral("C00 引用校验-来源"));
    const qint64 b = newSubject(QStringLiteral("C00 引用校验-目标"));
    const qint64 ka = newKnowledge(a, QStringLiteral("来源知识点"));
    const qint64 kb = newKnowledge(b, QStringLiteral("目标知识点"));
    QVERIFY(a > 0 && b > 0 && ka > 0 && kb > 0);
    QVERIFY(m_cross->setEnabled(true).isOk());

    qint64 refId = 0;
    // 空理由：隔离例外必须说清「为什么」。
    QCOMPARE(m_cross->createRef(a, b, kb, QStringLiteral("   "), &refId).code(),
             domain::ErrorCode::InvalidArgument);
    // 同主题：不需要跨主题引用。
    QCOMPARE(m_cross->createRef(a, a, ka, QStringLiteral("自引用"), &refId).code(),
             domain::ErrorCode::InvalidArgument);
    // 知识点不属于目标主题：按 id 猜归属是隔离漏洞。
    QCOMPARE(m_cross->createRef(a, b, ka, QStringLiteral("归属错误"), &refId).code(),
             domain::ErrorCode::InvalidArgument);
    // 主题不存在：NotFound，不静默通过。
    QCOMPARE(m_cross->createRef(a, 999999, kb, QStringLiteral("目标不存在"), &refId).code(),
             domain::ErrorCode::NotFound);

    QVERIFY2(m_cross->createRef(a, b, kb, QStringLiteral("B 是 A 的前置知识"), &refId).isOk(),
             "开启 + 有理由 + 归属正确时必须能建立引用");
    QVERIFY(refId > 0);
    // 重复引用同一对：AlreadyExists，不产生第二条。
    QCOMPARE(m_cross->createRef(a, b, kb, QStringLiteral("重复"), &refId).code(),
             domain::ErrorCode::AlreadyExists);

    QVERIFY(m_cross->setEnabled(false).isOk());
}

void TestMultiSubject::crossSubjectReferenceIsListedBothDirections()
{
    const qint64 a = newSubject(QStringLiteral("C00 引用列表-来源"));
    const qint64 b = newSubject(QStringLiteral("C00 引用列表-目标"));
    const qint64 kb = newKnowledge(b, QStringLiteral("被引用知识点"));
    QVERIFY(a > 0 && b > 0 && kb > 0);
    QVERIFY(m_cross->setEnabled(true).isOk());

    qint64 refId = 0;
    QVERIFY(m_cross->createRef(a, b, kb, QStringLiteral("需要先学 B"), &refId).isOk());

    QList<domain::CrossSubjectRef> refsA;
    QList<domain::CrossSubjectRef> refsB;
    QVERIFY(m_cross->listRefs(a, &refsA).isOk());
    QVERIFY(m_cross->listRefs(b, &refsB).isOk());
    QCOMPARE(refsA.size(), 1);
    QCOMPARE(refsB.size(), 1);
    QCOMPARE(refsA.first().fromSubjectId, a);
    QCOMPARE(refsA.first().toSubjectId, b);
    QCOMPARE(refsA.first().knowledgeId, kb);
    QCOMPARE(refsA.first().reason, QStringLiteral("需要先学 B"));
    QCOMPARE(refsA.first().status, domain::CrossRefStatus::Pending);

    QVERIFY(m_cross->confirm(refId).isOk());
    QVERIFY(m_cross->listRefs(a, &refsA).isOk());
    QCOMPARE(refsA.first().status, domain::CrossRefStatus::Confirmed);
    QVERIFY(!refsA.first().reviewedAt.isEmpty());

    QVERIFY(m_cross->reject(refId).isOk());
    QVERIFY(m_cross->listRefs(b, &refsB).isOk());
    QCOMPARE(refsB.first().status, domain::CrossRefStatus::Rejected);
    QCOMPARE(m_cross->confirm(999999).code(), domain::ErrorCode::NotFound);

    QVERIFY(m_cross->setEnabled(false).isOk());
}

void TestMultiSubject::crossSubjectMergeAndParentAreRejected()
{
    const qint64 a = newSubject(QStringLiteral("C00 合并-主题A"));
    const qint64 b = newSubject(QStringLiteral("C00 合并-主题B"));
    const qint64 ka = newKnowledge(a, QStringLiteral("A 知识点"));
    const qint64 kb = newKnowledge(b, QStringLiteral("B 知识点"));
    QVERIFY(a > 0 && b > 0 && ka > 0 && kb > 0);

    // 引用例外不改变隔离：跨主题合并与父子仍然拒绝。
    QCOMPARE(m_knowledge->merge(ka, kb).code(), domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_knowledge->setParent(ka, kb).code(), domain::ErrorCode::InvalidArgument);

    // 主题内父子仍然可用（证明不是把功能一起关掉）。
    const qint64 ka2 = newKnowledge(a, QStringLiteral("A 子知识点"));
    QVERIFY(ka2 > 0);
    QVERIFY(m_knowledge->setParent(ka2, ka).isOk());
}

void TestMultiSubject::archivedSubjectIsReadOnly()
{
    const qint64 subjectId = newSubject(QStringLiteral("C00 归档只读"));
    QVERIFY(subjectId > 0);
    const qint64 knowledgeId = newKnowledge(subjectId, QStringLiteral("归档前知识点"));
    const qint64 questionId = newQuestion(subjectId, knowledgeId);
    const qint64 planId = newPlan(subjectId);
    QVERIFY(knowledgeId > 0 && questionId > 0 && planId > 0);
    int enrolled = 0;
    QVERIFY(m_review->enroll(subjectId, QDate::currentDate(), &enrolled).isOk());

    QVERIFY(m_subjects->archive(subjectId).isOk());

    // ---- 写：一律 PermissionDenied ----
    qint64 newId = 0;
    QCOMPARE(m_knowledge->create(subjectId, QStringLiteral("归档后新建"), QString(),
                                 QString(), &newId)
                 .code(),
             domain::ErrorCode::PermissionDenied);
    QCOMPARE(m_knowledge->edit(knowledgeId, QStringLiteral("改名"), QString(), QString(), 3, 20, 2)
                 .code(),
             domain::ErrorCode::PermissionDenied);
    QCOMPARE(m_knowledge->archive(knowledgeId).code(), domain::ErrorCode::PermissionDenied);
    QCOMPARE(m_knowledge->move(knowledgeId, true).code(), domain::ErrorCode::PermissionDenied);

    domain::PlanConfig config;
    config.subjectId = subjectId;
    config.startDate = QDate::currentDate();
    config.days = 3;
    domain::PlanGenerationResult generated;
    QCOMPARE(m_plans->generate(config, &generated).code(),
             domain::ErrorCode::PermissionDenied);
    QCOMPARE(m_plans->cancelPlan(planId).code(), domain::ErrorCode::PermissionDenied);

    QList<domain::DailyTask> tasks;
    QVERIFY(m_plans->listTasks(planId, &tasks).isOk());
    QVERIFY(!tasks.isEmpty());
    qint64 recordId = 0;
    QCOMPARE(m_learning->startTask(tasks.first().id, &recordId).code(),
             domain::ErrorCode::PermissionDenied);

    domain::QuestionRecord record;
    QCOMPARE(m_quiz->submitAnswer(QStringLiteral("c00-session"), questionId,
                                  QStringLiteral("true"), 10, &record)
                 .code(),
             domain::ErrorCode::PermissionDenied);

    domain::Sm2Outcome outcome;
    QCOMPARE(m_review->grade(knowledgeId, 4, QDate::currentDate(), &outcome).code(),
             domain::ErrorCode::PermissionDenied);
    QCOMPARE(m_review->enroll(subjectId, QDate::currentDate(), &enrolled).code(),
             domain::ErrorCode::PermissionDenied);

    domain::EffortEstimate estimate;
    QCOMPARE(m_effort->override(knowledgeId, 3, 30, &estimate).code(),
             domain::ErrorCode::PermissionDenied);
    QList<domain::DuplicateCandidate> duplicates;
    QCOMPARE(m_duplicates->detect(subjectId, domain::DedupOptions(), &duplicates).code(),
             domain::ErrorCode::PermissionDenied);
    domain::RelationResult relations;
    QCOMPARE(m_relations->detect(subjectId, domain::RelationOptions(), &relations, nullptr).code(),
             domain::ErrorCode::PermissionDenied);
    domain::ClassificationResult suggestions;
    QCOMPARE(m_classification->detect(subjectId, domain::ClassificationOptions(), &suggestions)
                 .code(),
             domain::ErrorCode::PermissionDenied);

    domain::AdaptivePlanResult adaptive;
    QCOMPARE(m_adaptive->apply(planId, domain::AdaptivePlanOptions(), &adaptive, nullptr).code(),
             domain::ErrorCode::PermissionDenied);
    domain::PacingAssessment assessment;
    QCOMPARE(m_pacing->assess(subjectId, QDate::currentDate(), &assessment).code(),
             domain::ErrorCode::PermissionDenied);

    // ---- 读：完全不受影响 ----
    QList<domain::KnowledgeNode> nodes;
    QVERIFY2(m_knowledge->list(subjectId, &nodes).isOk(), "归档主题必须仍可读");
    QVERIFY(!nodes.isEmpty());
    domain::StudyPlan plan;
    QVERIFY2(m_plans->find(planId, &plan).isOk(), "归档主题的计划必须仍可读");
}

void TestMultiSubject::pausedSubjectStaysWritable()
{
    const qint64 subjectId = newSubject(QStringLiteral("C00 暂停可写"));
    QVERIFY(subjectId > 0);
    QVERIFY(m_subjects->pause(subjectId).isOk());

    const qint64 knowledgeId = newKnowledge(subjectId, QStringLiteral("暂停期知识点"));
    QVERIFY2(knowledgeId > 0, "暂停只是暂时不学，数据仍可维护");
    QVERIFY(m_knowledge->edit(knowledgeId, QStringLiteral("暂停期改名"), QString(),
                              QString(), 3, 20, 2)
                .isOk());
}

void TestMultiSubject::resumedSubjectIsWritableAgain()
{
    const qint64 subjectId = newSubject(QStringLiteral("C00 归档后恢复"));
    QVERIFY(subjectId > 0);
    QVERIFY(m_subjects->archive(subjectId).isOk());
    qint64 blocked = 0;
    QCOMPARE(m_knowledge->create(subjectId, QStringLiteral("归档中"), QString(), QString(),
                                 &blocked)
                 .code(),
             domain::ErrorCode::PermissionDenied);

    QVERIFY(m_subjects->resume(subjectId).isOk());
    qint64 knowledgeId = 0;
    QVERIFY2(m_knowledge->create(subjectId, QStringLiteral("恢复后新建"), QString(),
                                 QString(), &knowledgeId)
                .isOk(),
             "resume 后必须恢复可写");
    QVERIFY(knowledgeId > 0);
}

void TestMultiSubject::currentSubjectPersistsAndSurvivesDeletion()
{
    qint64 current = -1;
    QVERIFY(m_subjects->currentSubject(&current).isOk());
    QCOMPARE(current, 0LL); // 从未设置：返回 0 而不是报错

    const qint64 a = newSubject(QStringLiteral("C00 当前主题A"));
    const qint64 b = newSubject(QStringLiteral("C00 当前主题B"));
    QVERIFY(a > 0 && b > 0);
    QVERIFY(m_subjects->setCurrentSubject(b).isOk());

    // 另一个服务实例（模拟重启后的新会话）必须读到同一个值。
    application::SubjectService reopened(*m_db);
    qint64 restored = -1;
    QVERIFY(reopened.currentSubject(&restored).isOk());
    QCOMPARE(restored, b);

    QCOMPARE(m_subjects->setCurrentSubject(999999).code(), domain::ErrorCode::NotFound);
    QCOMPARE(m_subjects->setCurrentSubject(0).code(), domain::ErrorCode::InvalidArgument);

    // 当前主题被删除后，旧 id 不得悬空成「读不到」的错误。
    QVERIFY(m_subjects->remove(b).isOk());
    qint64 afterRemove = -1;
    QVERIFY(m_subjects->currentSubject(&afterRemove).isOk());
    QCOMPARE(afterRemove, 0LL);
}

void TestMultiSubject::deletingSubjectLeavesOtherSubjectIntact()
{
    const qint64 keep = newSubject(QStringLiteral("C00 保留主题"));
    const qint64 drop = newSubject(QStringLiteral("C00 待删主题"));
    QVERIFY(keep > 0 && drop > 0);
    const qint64 keepKnowledge = newKnowledge(keep, QStringLiteral("保留知识点"));
    const qint64 dropKnowledge = newKnowledge(drop, QStringLiteral("待删知识点"));
    QVERIFY(keepKnowledge > 0 && dropKnowledge > 0);

    QVERIFY(m_cross->setEnabled(true).isOk());
    qint64 refId = 0;
    QVERIFY(m_cross->createRef(keep, drop, dropKnowledge, QStringLiteral("临时引用"), &refId)
                .isOk());
    QVERIFY(m_cross->setEnabled(false).isOk());

    QVERIFY(m_subjects->remove(drop).isOk());

    QList<domain::KnowledgeNode> keepNodes;
    QVERIFY(m_knowledge->list(keep, &keepNodes).isOk());
    QCOMPARE(keepNodes.size(), 1);
    QCOMPARE(keepNodes.first().id, keepKnowledge);

    // 被删主题的引用必须级联消失，不能留下指向不存在主题的悬空引用。
    QList<domain::CrossSubjectRef> refs;
    QVERIFY(m_cross->listRefs(keep, &refs).isOk());
    QCOMPARE(refs.size(), 0);
}

void TestMultiSubject::subjectsPageCanSwitchCurrentSubject()
{
    const qint64 subjectId = newSubject(QStringLiteral("C00 界面当前主题"));
    QVERIFY(subjectId > 0);

    application::SubjectService subjects(*m_db);
    presentation::SubjectsPage page(&subjects);
    page.refresh();

    auto *list = page.findChild<QListWidget *>();
    auto *button = page.findChild<QPushButton *>(QStringLiteral("subjectsSetCurrentButton"));
    auto *label = page.findChild<QLabel *>(QStringLiteral("subjectsCurrentLabel"));
    QVERIFY(list && button && label);
    QVERIFY(list->count() > 0);
    QVERIFY2(!button->isEnabled(), "没有选中主题时按钮必须禁用（不做摆样子的按钮）");
    QVERIFY2(label->text().contains(QStringLiteral("尚未设置")), qPrintable(label->text()));

    list->setCurrentRow(0);
    QVERIFY(button->isEnabled());
    button->click();

    qint64 current = 0;
    QVERIFY(m_subjects->currentSubject(&current).isOk());
    QCOMPARE(current, list->item(0)->data(Qt::UserRole).toLongLong());
    QVERIFY2(label->text().contains(QStringLiteral("当前主题：")), qPrintable(label->text()));
}

QTEST_MAIN(TestMultiSubject)
#include "test_multi.moc"
