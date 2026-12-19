#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/KnowledgeService.h"
#include "Application/LearningPathService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/LearningPath.h"
#include "Infrastructure/Database.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/LearningPathPage.h"

using namespace kf;

/**
 * @brief D03 学习路径界面测试（L3）。
 *
 * 验收口径：
 *  1. 「学习路径」页接入 C04 LearningPathService（不自算、不自写库）；
 *  2. 目标只来自本主题已确认知识点；预览不落库，应用才保存一条快照；
 *  3. 补齐前置 / 跳过已掌握 / 环阻断等摘要与说明全部来自服务层；
 *  4. 已保存路径展示快照（知识点改名不回写旧路径），撤销只标状态不删历史；
 *  5. 归档主题只读：可预览但保存被服务拒绝；服务缺失时诚实提示不可用。
 */
class TestLearningPathUi : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void pageIsWiredAndNavigable();
    void pageStatesUnavailable();
    void previewShowsOrderAndDoesNotPersist();
    void applySavesSnapshotAndListsIt();
    void masteredTargetIsSkipped();
    void revokeSelectedPathKeepsHistory();
    void archivedSubjectCannotApply();
    void loadSelectedPathShowsSnapshot();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name,
                        const QString &reviewStatus = QStringLiteral("confirmed"));
    void addPrerequisite(qint64 fromId, qint64 toId);
    void setMastery(qint64 subjectId, qint64 knowledgeId, double score, bool uncertain);
    static void checkTarget(QListWidget *targets, qint64 knowledgeId);
    presentation::AppServices services();

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::KnowledgeService> m_knowledge;
    std::unique_ptr<application::LearningPathService> m_paths;

    qint64 m_subjectId = 0;
    qint64 m_nodeA = 0;
    qint64 m_nodeB = 0;
    qint64 m_nodeC = 0;
};

void TestLearningPathUi::initTestCase()
{
    QVERIFY(m_dir.isValid());
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-learning-path-ui-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/path-ui-test.db")).isOk(),
             "test database must open");
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_knowledge = std::make_unique<application::KnowledgeService>(*m_db);
    m_paths = std::make_unique<application::LearningPathService>(*m_db);

    m_subjectId = newSubject(QStringLiteral("路径 UI 主题"));
    QVERIFY(m_subjectId > 0);
    m_nodeA = addKnowledge(m_subjectId, QStringLiteral("路径A 基础"));
    m_nodeB = addKnowledge(m_subjectId, QStringLiteral("路径B 进阶"));
    m_nodeC = addKnowledge(m_subjectId, QStringLiteral("路径C 目标"));
    QVERIFY(m_nodeA > 0 && m_nodeB > 0 && m_nodeC > 0);
    addPrerequisite(m_nodeA, m_nodeB);
    addPrerequisite(m_nodeB, m_nodeC);
    // 候选知识点不应进入路径，也不应出现在目标勾选列表里。
    const qint64 candidate = addKnowledge(m_subjectId, QStringLiteral("路径候选 词条"),
                                          QStringLiteral("candidate"));
    QVERIFY(candidate > 0);
}

presentation::AppServices TestLearningPathUi::services()
{
    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.learningPath = m_paths.get();
    return svc;
}

qint64 TestLearningPathUi::newSubject(const QString &name)
{
    qint64 id = 0;
    return m_subjects->create(name, QString(), QString(), &id).isOk() ? id : 0;
}

qint64 TestLearningPathUi::addKnowledge(qint64 subjectId, const QString &name,
                                        const QString &reviewStatus)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points "
        "(subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
        " importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
        " source_type,sort_order,created_at,updated_at) "
        "VALUES (?,NULL,?,'','',2,20,2,?,'','manual','',0,0,'user',0,?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(name);
    q.addBindValue(reviewStatus);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

void TestLearningPathUi::addPrerequisite(qint64 fromId, qint64 toId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_relations (source_knowledge_id,target_knowledge_id,"
        "relation_type,confidence,source_type,review_status) "
        "VALUES (?,?,'prerequisite',0.9,'user','confirmed')"));
    q.addBindValue(fromId);
    q.addBindValue(toId);
    QVERIFY(q.exec());
}

void TestLearningPathUi::setMastery(qint64 subjectId, qint64 knowledgeId, double score,
                                    bool uncertain)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_mastery (subject_id,knowledge_id,score,confidence,uncertain,"
        "level,quiz_attempts,quiz_correct,review_count,study_count,components,algorithm,"
        "algorithm_version,computed_at) VALUES (?,?,?,?,?,'',5,5,0,0,'','b07','b07-v1',?) "
        "ON CONFLICT(knowledge_id) DO UPDATE SET score=excluded.score, "
        "uncertain=excluded.uncertain"));
    q.addBindValue(subjectId);
    q.addBindValue(knowledgeId);
    q.addBindValue(score);
    q.addBindValue(uncertain ? 0.2 : 0.9);
    q.addBindValue(uncertain ? 1 : 0);
    q.addBindValue(infra::Database::nowIsoUtc());
    QVERIFY(q.exec());
}

void TestLearningPathUi::checkTarget(QListWidget *targets, qint64 knowledgeId)
{
    for (int i = 0; i < targets->count(); ++i)
    {
        QListWidgetItem *item = targets->item(i);
        if (item->data(Qt::UserRole).toLongLong() == knowledgeId)
        {
            item->setCheckState(Qt::Checked);
            return;
        }
    }
    QVERIFY2(false, "target knowledge not listed");
}

void TestLearningPathUi::pageIsWiredAndNavigable()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    const QList<QPushButton *> navButtons =
        win.findChildren<QPushButton *>(QStringLiteral("navItem"));
    QCOMPARE(navButtons.size(), 16);
    bool foundNav = false;
    for (QPushButton *btn : navButtons)
        if (btn->text() == QStringLiteral("学习路径"))
            foundNav = true;
    QVERIFY2(foundNav, "sidebar must offer 学习路径");

    win.navigateTo(presentation::MainWindow::PageLearningPath);
    auto *page = win.findChild<presentation::LearningPathPage *>();
    QVERIFY2(page != nullptr, "learning path page must be a real LearningPathPage");
    QVERIFY(win.findChild<QWidget *>(QStringLiteral("learningPathPage")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("pathUnavailable")) == nullptr);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("pathSubjectCombo"));
    QVERIFY(combo != nullptr);
    QVERIFY2(combo->findData(m_subjectId) >= 0, "page must list real subjects");
    combo->setCurrentIndex(combo->findData(m_subjectId));

    auto *targets = win.findChild<QListWidget *>(QStringLiteral("pathTargetList"));
    QVERIFY(targets != nullptr);
    QCOMPARE(targets->count(), 3); // 仅已确认知识点，候选不列出
    for (int i = 0; i < targets->count(); ++i)
        QVERIFY2(!targets->item(i)->text().contains(QStringLiteral("路径候选")),
                 "candidate knowledge must not be offered as path target");
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("pathPreviewButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("pathApplyButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("pathLoadButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("pathRevokeButton")) != nullptr);
    QVERIFY(win.findChild<QListWidget *>(QStringLiteral("pathStepList")) != nullptr);
    QVERIFY(win.findChild<QListWidget *>(QStringLiteral("pathSavedList")) != nullptr);
}

void TestLearningPathUi::pageStatesUnavailable()
{
    presentation::MainWindow win(m_subjects.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageLearningPath);

    QLabel *unavailable = win.findChild<QLabel *>(QStringLiteral("pathUnavailable"));
    QVERIFY2(unavailable != nullptr, "missing learning path service must be stated honestly");
    QVERIFY(unavailable->text().contains(QStringLiteral("不可用")));
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("pathPreviewButton")) == nullptr);
}

void TestLearningPathUi::previewShowsOrderAndDoesNotPersist()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageLearningPath);
    auto *page = win.findChild<presentation::LearningPathPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("pathSubjectCombo"));
    auto *targets = win.findChild<QListWidget *>(QStringLiteral("pathTargetList"));
    auto *steps = win.findChild<QListWidget *>(QStringLiteral("pathStepList"));
    auto *summary = win.findChild<QLabel *>(QStringLiteral("pathSummary"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("pathStatus"));
    QVERIFY(page && combo && targets && steps && summary && status);
    combo->setCurrentIndex(combo->findData(m_subjectId));

    checkTarget(targets, m_nodeC);
    QVERIFY(page->previewSelected());
    QCOMPARE(steps->count(), 3);
    QVERIFY2(steps->item(0)->text().contains(QStringLiteral("路径A 基础")), qPrintable(steps->item(0)->text()));
    QVERIFY(steps->item(0)->text().contains(QStringLiteral("补齐前置")));
    QVERIFY(steps->item(1)->text().contains(QStringLiteral("路径B 进阶")));
    QVERIFY(steps->item(2)->text().contains(QStringLiteral("路径C 目标")));
    QVERIFY(steps->item(2)->text().contains(QStringLiteral("[目标]")));
    QVERIFY2(summary->text().contains(QStringLiteral("补齐前置 2")), qPrintable(summary->text()));
    QVERIFY2(status->text().contains(QStringLiteral("尚未保存")), qPrintable(status->text()));

    // 预览只算不落库。
    QList<domain::LearningPath> saved;
    QVERIFY(m_paths->list(m_subjectId, &saved).isOk());
    QVERIFY2(saved.isEmpty(), "preview must not persist a path");
}

void TestLearningPathUi::applySavesSnapshotAndListsIt()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageLearningPath);
    auto *page = win.findChild<presentation::LearningPathPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("pathSubjectCombo"));
    auto *targets = win.findChild<QListWidget *>(QStringLiteral("pathTargetList"));
    auto *nameEdit = win.findChild<QLineEdit *>(QStringLiteral("pathNameEdit"));
    auto *saved = win.findChild<QListWidget *>(QStringLiteral("pathSavedList"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("pathStatus"));
    QVERIFY(page && combo && targets && nameEdit && saved && status);
    combo->setCurrentIndex(combo->findData(m_subjectId));
    nameEdit->setText(QStringLiteral("冲刺目标"));
    checkTarget(targets, m_nodeC);

    const qint64 pathId = page->applySelected();
    QVERIFY2(pathId > 0, qPrintable(status->text()));
    QVERIFY2(status->text().contains(QStringLiteral("已保存学习路径 #")), qPrintable(status->text()));
    QCOMPARE(saved->count(), 1);
    const QString row = saved->item(0)->text();
    QVERIFY2(row.contains(QStringLiteral("[进行中]")), qPrintable(row));
    QVERIFY(row.contains(QStringLiteral("冲刺目标")));
    QVERIFY(row.contains(QStringLiteral("3 步")));

    domain::LearningPath stored;
    QVERIFY(m_paths->find(pathId, &stored).isOk());
    QCOMPARE(stored.status, domain::PathStatus::Active);
    QCOMPARE(stored.stepCount, 3);
    QCOMPARE(stored.steps.size(), 3);
    QCOMPARE(stored.name, QStringLiteral("冲刺目标"));
}

void TestLearningPathUi::masteredTargetIsSkipped()
{
    const qint64 subject = newSubject(QStringLiteral("路径掌握主题"));
    QVERIFY(subject > 0);
    const qint64 a = addKnowledge(subject, QStringLiteral("掌握A"));
    const qint64 b = addKnowledge(subject, QStringLiteral("掌握B"));
    const qint64 c = addKnowledge(subject, QStringLiteral("掌握C 目标"));
    addPrerequisite(a, b);
    addPrerequisite(b, c);
    setMastery(subject, a, 0.95, false);
    setMastery(subject, b, 0.95, false);

    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageLearningPath);
    auto *page = win.findChild<presentation::LearningPathPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("pathSubjectCombo"));
    auto *targets = win.findChild<QListWidget *>(QStringLiteral("pathTargetList"));
    auto *steps = win.findChild<QListWidget *>(QStringLiteral("pathStepList"));
    auto *summary = win.findChild<QLabel *>(QStringLiteral("pathSummary"));
    QVERIFY(page && combo && targets && steps && summary);
    combo->setCurrentIndex(combo->findData(subject));
    checkTarget(targets, c);

    QVERIFY(page->previewSelected());
    QCOMPARE(steps->count(), 3); // 待学目标在前，跳过的已掌握节点随后如实列出
    QVERIFY2(steps->item(0)->text().contains(QStringLiteral("[目标]")),
             qPrintable(steps->item(0)->text()));
    QVERIFY2(steps->item(1)->text().contains(QStringLiteral("已掌握（跳过）")),
             qPrintable(steps->item(1)->text()));
    QVERIFY2(steps->item(2)->text().contains(QStringLiteral("已掌握（跳过）")),
             qPrintable(steps->item(2)->text()));
    QVERIFY2(summary->text().contains(QStringLiteral("跳过已掌握 2")), qPrintable(summary->text()));
    QVERIFY2(summary->text().contains(QStringLiteral("需学 1 步")), qPrintable(summary->text()));
}

void TestLearningPathUi::revokeSelectedPathKeepsHistory()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageLearningPath);
    auto *page = win.findChild<presentation::LearningPathPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("pathSubjectCombo"));
    auto *targets = win.findChild<QListWidget *>(QStringLiteral("pathTargetList"));
    auto *saved = win.findChild<QListWidget *>(QStringLiteral("pathSavedList"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("pathStatus"));
    QVERIFY(page && combo && targets && saved && status);
    combo->setCurrentIndex(combo->findData(m_subjectId));
    checkTarget(targets, m_nodeC);

    const int before = saved->count();
    const qint64 pathId = page->applySelected();
    QVERIFY(pathId > 0);
    QCOMPARE(saved->count(), before + 1);
    QVERIFY2(saved->currentItem() != nullptr, "newly saved path must be selected");
    QVERIFY(page->revokeSelected());
    QVERIFY2(status->text().contains(QStringLiteral("已撤销路径")), qPrintable(status->text()));

    QCOMPARE(saved->count(), before + 1); // 历史行保留，不删除
    int row = -1;
    for (int i = 0; i < saved->count(); ++i)
        if (saved->item(i)->data(Qt::UserRole).toLongLong() == pathId)
            row = i;
    QVERIFY2(row >= 0, "revoked path must still be listed");
    QVERIFY2(saved->item(row)->text().contains(QStringLiteral("[已撤销]")),
             qPrintable(saved->item(row)->text()));

    domain::LearningPath stored;
    QVERIFY(m_paths->find(pathId, &stored).isOk());
    QCOMPARE(stored.status, domain::PathStatus::Revoked);
    QVERIFY(!stored.revokedAt.isEmpty());
    QCOMPARE(stored.steps.size(), 3);
}

void TestLearningPathUi::archivedSubjectCannotApply()
{
    const qint64 archivedId = newSubject(QStringLiteral("路径归档主题"));
    QVERIFY(archivedId > 0);
    const qint64 node = addKnowledge(archivedId, QStringLiteral("归档节点"));
    QVERIFY(node > 0);
    QVERIFY(m_subjects->archive(archivedId).isOk());

    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageLearningPath);
    auto *page = win.findChild<presentation::LearningPathPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("pathSubjectCombo"));
    auto *targets = win.findChild<QListWidget *>(QStringLiteral("pathTargetList"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("pathStatus"));
    QVERIFY(page && combo && targets && status);
    const int idx = combo->findData(archivedId);
    QVERIFY(idx >= 0);
    QVERIFY2(combo->itemText(idx).contains(QStringLiteral("已归档")),
             "archived subject must be labelled in the selector");
    combo->setCurrentIndex(idx);
    checkTarget(targets, node);

    // 归档主题只读：预览可以（读），保存必须被服务层拒绝并如实显示原因。
    QVERIFY(page->previewSelected());
    QCOMPARE(page->applySelected(), 0);
    QVERIFY2(status->text().contains(QStringLiteral("保存路径失败")), qPrintable(status->text()));
    QVERIFY2(status->text().contains(QStringLiteral("archived")), qPrintable(status->text()));

    QList<domain::LearningPath> saved;
    QVERIFY(m_paths->list(archivedId, &saved).isOk());
    QVERIFY2(saved.isEmpty(), "archived subject must not persist a path");
}

void TestLearningPathUi::loadSelectedPathShowsSnapshot()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageLearningPath);
    auto *page = win.findChild<presentation::LearningPathPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("pathSubjectCombo"));
    auto *targets = win.findChild<QListWidget *>(QStringLiteral("pathTargetList"));
    auto *saved = win.findChild<QListWidget *>(QStringLiteral("pathSavedList"));
    auto *steps = win.findChild<QListWidget *>(QStringLiteral("pathStepList"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("pathStatus"));
    QVERIFY(page && combo && targets && saved && steps && status);
    combo->setCurrentIndex(combo->findData(m_subjectId));
    checkTarget(targets, m_nodeC);
    const qint64 pathId = page->applySelected();
    QVERIFY(pathId > 0);

    // 知识点改名后：旧路径是快照，查看它必须仍是生成时的名称。
    QVERIFY(m_knowledge->edit(m_nodeA, QStringLiteral("路径A 已改名"), QString(), QString(), 2, 20,
                              2)
                .isOk());
    saved->setCurrentRow(0);
    QVERIFY(page->loadSelectedPath());
    QCOMPARE(steps->count(), 3);
    QVERIFY2(steps->item(0)->text().contains(QStringLiteral("路径A 基础")),
             qPrintable(steps->item(0)->text()));
    QVERIFY2(!steps->item(0)->text().contains(QStringLiteral("已改名")),
             "saved path must stay a snapshot, not drift with renamed knowledge");
    QVERIFY2(status->text().contains(QStringLiteral("快照")), qPrintable(status->text()));

    // 还原名称，避免影响后续用例对目标列表名的断言。
    QVERIFY(m_knowledge->edit(m_nodeA, QStringLiteral("路径A 基础"), QString(), QString(), 2, 20,
                              2)
                .isOk());
}

QTEST_MAIN(TestLearningPathUi)
#include "test_learning_path_ui.moc"
