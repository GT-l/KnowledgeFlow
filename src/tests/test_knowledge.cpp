#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSqlError>
#include <QSqlQuery>
#include <QPlainTextEdit>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTreeWidget>
#include <memory>

#include "Application/KnowledgeService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Knowledge.h"
#include "Domain/KnowledgeCard.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/KnowledgePage.h"

using namespace kf;

/**
 * @brief A08 测试：候选确认/编辑/合并/归档、父子分类与环检测、同级排序、
 *        来源证据可追溯、重启持久化，以及知识树 UI 的真实数据行为。
 */
class TestKnowledge : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void autoCandidatesAppearAsCandidates();
    void confirmProtectsFromAlgorithmRerun();
    void editPersistsAndProtectsUserResult();
    void mergeCombinesEvidenceAndMarksSource();
    void mergeKeepsRelationConfidenceAndSource();
    void mergeIntoDescendantRejected();
    void archiveIsProtectedAndHiddenFromTree();
    void editArchivedRejectedKeepsArchivedStatus();
    void confirmKeepsAlgorithmScoreAndConfidence();
    void knowledgePageSeparatesConfidenceFromManualConfirmation();
    void parentChildClassificationPersists();
    void selfAndCycleParentRejected();
    void crossSubjectParentRejected();
    void siblingReorderPersists();
    void evidenceCarriesResourceAndOffsets();
    void duplicateNameRejected();
    void treeSurvivesRestart();
    void knowledgePageRendersAndConfirms();
    void knowledgePageSavePreservesStructuredCard();

    // ---- FIX-04 F-29/F-30 ----
    void createHonorsMetricsAndParent();
    void treeFilterKeepsAncestorsVisible();

private:
    qint64 newSubject(const QString &name);
    qint64 insertResource(qint64 subjectId, const QString &title);
    qint64 insertCandidate(qint64 subjectId, const QString &name,
                           const QStringList &keywords, const QString &evidenceText);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::KnowledgeService> m_service;
    std::unique_ptr<infra::KnowledgeRepository> m_repo;
    int m_seq = 0;
};

void TestKnowledge::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/knowledge-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 29);
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_service = std::make_unique<application::KnowledgeService>(*m_db);
    m_repo = std::make_unique<infra::KnowledgeRepository>(*m_db);
}

qint64 TestKnowledge::newSubject(const QString &name)
{
    qint64 id = 0;
    if (!m_subjects->create(name, QString(), QString(), &id).isOk())
        return 0;
    return id;
}

qint64 TestKnowledge::insertResource(qint64 subjectId, const QString &title)
{
    const QString ts = infra::Database::nowIsoUtc();
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO resources "
        "(subject_id,title,url,source_name,author,published_at,fetched_at,content,"
        "content_hash,language,status,error_message,created_at,updated_at) "
        "VALUES (:s,:t,:u,'fixture','','',:ts,:c,:h,'zh','cleaned','',:ts,:ts)"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":t"), title);
    q.bindValue(QStringLiteral(":u"), QStringLiteral("https://example.invalid/%1").arg(++m_seq));
    q.bindValue(QStringLiteral(":ts"), ts);
    q.bindValue(QStringLiteral(":c"), QStringLiteral("段落正文：%1").arg(title));
    q.bindValue(QStringLiteral(":h"), QStringLiteral("hash-%1").arg(m_seq));
    if (!q.exec())
        return 0;

    const qint64 resourceId = q.lastInsertId().toLongLong();
    QSqlQuery seg(m_db->connection());
    seg.prepare(QStringLiteral(
        "INSERT INTO resource_segments "
        "(resource_id,segment_index,heading,content,start_offset,end_offset,page_number) "
        "VALUES (:r,0,'段落标题',:c,10,40,NULL)"));
    seg.bindValue(QStringLiteral(":r"), resourceId);
    seg.bindValue(QStringLiteral(":c"), QStringLiteral("段落正文：%1").arg(title));
    if (!seg.exec())
        return 0;
    return resourceId;
}

qint64 TestKnowledge::insertCandidate(qint64 subjectId, const QString &name,
                                      const QStringList &keywords,
                                      const QString &evidenceText)
{
    domain::KnowledgeCandidate candidate;
    candidate.name = name;
    candidate.summary = QStringLiteral("系统整理摘要：%1").arg(name);
    candidate.score = 0.5;
    candidate.confidence = 0.4;
    candidate.algorithm = QStringLiteral("HybridTermExtractor");
    candidate.algorithmVersion = QStringLiteral("1.0.0");
    candidate.keywords = keywords;

    domain::CandidateEvidence evidence;
    evidence.resourceId = insertResource(subjectId, name + QStringLiteral("资料"));
    QSqlQuery seg(m_db->connection());
    seg.prepare(QStringLiteral(
        "SELECT id FROM resource_segments WHERE resource_id=:r ORDER BY id LIMIT 1"));
    seg.bindValue(QStringLiteral(":r"), evidence.resourceId);
    evidence.segmentId = (seg.exec() && seg.next()) ? seg.value(0).toLongLong() : 0;
    evidence.evidenceText = evidenceText;
    evidence.evidenceStart = 4;
    evidence.evidenceEnd = 12;
    evidence.weight = 0.8;
    candidate.evidence.append(evidence);

    qint64 id = 0;
    infra::KnowledgeRepository::UpsertOutcome outcome =
        infra::KnowledgeRepository::UpsertOutcome::Protected;
    const domain::AppError err = m_repo->upsertCandidate(
        subjectId, candidate, &outcome, &id);
    if (!err.isOk() || id <= 0)
        return 0;
    return id;
}

void TestKnowledge::autoCandidatesAppearAsCandidates()
{
    const qint64 subject = newSubject(QStringLiteral("自动候选主题"));
    QVERIFY(subject > 0);
    const qint64 id = insertCandidate(subject, QStringLiteral("互斥锁"),
                                      {QStringLiteral("mutex")}, QStringLiteral("mutex 保证互斥"));
    QVERIFY(id > 0);

    domain::KnowledgeNode node;
    QVERIFY(m_service->find(id, &node).isOk());
    QCOMPARE(node.reviewStatus, domain::KnowledgeReviewStatus::Candidate);
    QCOMPARE(node.sourceType, QStringLiteral("auto"));

    QList<domain::KnowledgeNode> nodes;
    QVERIFY(m_service->list(subject, &nodes).isOk());
    QVERIFY(!nodes.isEmpty());
    QCOMPARE(nodes.first().name, QStringLiteral("互斥锁"));
}

void TestKnowledge::confirmProtectsFromAlgorithmRerun()
{
    const qint64 subject = newSubject(QStringLiteral("确认保护主题"));
    const qint64 id = insertCandidate(subject, QStringLiteral("条件变量"),
                                      {QStringLiteral("condvar")}, QStringLiteral("条件变量等待"));
    QVERIFY(id > 0);
    QVERIFY(m_service->confirm(id).isOk());

    insertCandidate(subject, QStringLiteral("条件变量"), {QStringLiteral("新词")},
                    QStringLiteral("算法重跑的新证据"));

    domain::KnowledgeNode node;
    QVERIFY(m_service->find(id, &node).isOk());
    QCOMPARE(node.reviewStatus, domain::KnowledgeReviewStatus::Confirmed);
    QCOMPARE(node.sourceType, QStringLiteral("user"));
    QVERIFY(node.keywords.contains(QStringLiteral("condvar")));
    QVERIFY(!node.keywords.contains(QStringLiteral("新词")));

    QList<domain::KnowledgeEvidence> evidence;
    QVERIFY(m_service->evidence(id, &evidence).isOk());
    QCOMPARE(evidence.size(), 1); // 算法重跑未覆盖用户确认的证据
}

void TestKnowledge::editPersistsAndProtectsUserResult()
{
    const qint64 subject = newSubject(QStringLiteral("编辑保护主题"));
    const qint64 id = insertCandidate(subject, QStringLiteral("数据竞争"),
                                      {QStringLiteral("race")}, QStringLiteral("数据竞争证据"));
    QVERIFY(id > 0);
    QVERIFY(m_service->edit(id, QStringLiteral("数据竞争（已整理）"),
                            QStringLiteral("手工定义的简介"), QStringLiteral("手工详细内容"),
                            4, 35, 3)
                .isOk());
    insertCandidate(subject, QStringLiteral("数据竞争（已整理）"), {QStringLiteral("覆盖")},
                    QStringLiteral("不应覆盖"));

    domain::KnowledgeNode node;
    QVERIFY(m_service->find(id, &node).isOk());
    QCOMPARE(node.name, QStringLiteral("数据竞争（已整理）"));
    QCOMPARE(node.description, QStringLiteral("手工定义的简介"));
    QCOMPARE(node.content, QStringLiteral("手工详细内容"));
    QCOMPARE(node.difficulty, 4);
    QCOMPARE(node.estimatedMinutes, 35);
    QCOMPARE(node.importance, 3);
    QCOMPARE(node.reviewStatus, domain::KnowledgeReviewStatus::Confirmed);
    QCOMPARE(node.sourceType, QStringLiteral("user"));
}

void TestKnowledge::mergeCombinesEvidenceAndMarksSource()
{
    const qint64 subject = newSubject(QStringLiteral("合并主题"));
    const qint64 source = insertCandidate(subject, QStringLiteral("来源知识点"),
                                          {QStringLiteral("src")}, QStringLiteral("来源证据一"));
    const qint64 target = insertCandidate(subject, QStringLiteral("目标知识点"),
                                          {QStringLiteral("dst")}, QStringLiteral("目标证据一"));
    QVERIFY(source > 0 && target > 0);

    // 来源再加一条证据，验证合并保留全部引用。
    QSqlQuery extra(m_db->connection());
    extra.prepare(QStringLiteral(
        "INSERT INTO knowledge_sources "
        "(knowledge_id,resource_id,segment_id,evidence_text,evidence_start,evidence_end,"
        "relation_type,weight,algorithm) VALUES (:k,:r,NULL,:t,4,12,'evidence',0.6,'manual')"));
    extra.bindValue(QStringLiteral(":k"), source);
    extra.bindValue(QStringLiteral(":r"), insertResource(subject, QStringLiteral("补充资料")));
    extra.bindValue(QStringLiteral(":t"), QStringLiteral("来源证据二"));
    QVERIFY2(extra.exec(), qPrintable(extra.lastError().text()));

    QSqlQuery kw(m_db->connection());
    kw.prepare(QStringLiteral(
        "UPDATE knowledge_points SET keywords=keywords||',extra' WHERE id=:id"));
    kw.bindValue(QStringLiteral(":id"), source);
    QVERIFY(kw.exec());

    QVERIFY(m_service->merge(source, target).isOk());

    domain::KnowledgeNode mergedSource;
    QVERIFY(m_service->find(source, &mergedSource).isOk());
    QCOMPARE(mergedSource.reviewStatus, domain::KnowledgeReviewStatus::Merged);
    QCOMPARE(mergedSource.mergedIntoId, target);

    domain::KnowledgeNode mergedTarget;
    QVERIFY(m_service->find(target, &mergedTarget).isOk());
    QVERIFY(mergedTarget.keywords.contains(QStringLiteral("src")));
    QVERIFY(mergedTarget.keywords.contains(QStringLiteral("dst")));
    QVERIFY(mergedTarget.keywords.contains(QStringLiteral("extra")));

    QList<domain::KnowledgeEvidence> evidence;
    QVERIFY(m_service->evidence(target, &evidence).isOk());
    QCOMPARE(evidence.size(), 3);

    QList<domain::KnowledgeNode> nodes;
    QVERIFY(m_service->list(subject, &nodes).isOk());
    bool hidden = true;
    for (const domain::KnowledgeNode &n : nodes)
        if (n.id == source)
            hidden = false;
    QVERIFY(hidden); // 已合并节点不出现在树中
}

void TestKnowledge::mergeKeepsRelationConfidenceAndSource()
{
    // FIX-02 F-09：合并知识点时迁移关系必须保留原 confidence / source_type。
    // 旧实现 SELECT 只取三列并硬编码 confidence=0 / source_type='user'，
    // 算法推断关系的置信度与来源在合并后被静默清零且不可恢复。
    const qint64 subject = newSubject(QStringLiteral("合并关系元数据主题"));
    const qint64 source = insertCandidate(subject, QStringLiteral("关系来源知识点"), {},
                                          QStringLiteral("来源证据"));
    const qint64 target = insertCandidate(subject, QStringLiteral("关系目标知识点"), {},
                                          QStringLiteral("目标证据"));
    const qint64 other = insertCandidate(subject, QStringLiteral("关系第三方知识点"), {},
                                         QStringLiteral("第三方证据"));
    QVERIFY(source > 0 && target > 0 && other > 0);

    QSqlQuery rel(m_db->connection());
    rel.prepare(QStringLiteral(
        "INSERT INTO knowledge_relations "
        "(source_knowledge_id,target_knowledge_id,relation_type,confidence,source_type,review_status) "
        "VALUES (:s,:t,'related_to',0.82,'auto','confirmed')"));
    rel.bindValue(QStringLiteral(":s"), source);
    rel.bindValue(QStringLiteral(":t"), other);
    QVERIFY2(rel.exec(), qPrintable(rel.lastError().text()));

    QVERIFY(m_service->merge(source, target).isOk());

    // 关系必须迁到目标知识点，且 confidence / source_type 与合并前一致
    QSqlQuery check(m_db->connection());
    check.prepare(QStringLiteral(
        "SELECT source_knowledge_id,target_knowledge_id,confidence,source_type,review_status "
        "FROM knowledge_relations WHERE relation_type='related_to'"));
    QVERIFY(check.exec());
    QVERIFY(check.next());
    QCOMPARE(check.value(0).toLongLong(), target);
    QCOMPARE(check.value(1).toLongLong(), other);
    QCOMPARE(check.value(2).toDouble(), 0.82);
    QCOMPARE(check.value(3).toString(), QStringLiteral("auto"));
    // 算法来源的关系迁为待复核，但置信度与来源不得丢失
    QCOMPARE(check.value(4).toString(), QStringLiteral("pending"));
    QVERIFY(!check.next()); // 关系行数守恒：迁移后仍然只有 1 行

    // 来源节点上不得残留关系
    QSqlQuery left(m_db->connection());
    left.prepare(QStringLiteral(
        "SELECT count(*) FROM knowledge_relations "
        "WHERE source_knowledge_id=:s OR target_knowledge_id=:s"));
    left.bindValue(QStringLiteral(":s"), source);
    QVERIFY(left.exec() && left.next());
    QCOMPARE(left.value(0).toInt(), 0);
}

void TestKnowledge::mergeIntoDescendantRejected()
{
    const qint64 subject = newSubject(QStringLiteral("合并环检测主题"));
    const qint64 parent =
        insertCandidate(subject, QStringLiteral("合并父节点"), {}, QStringLiteral("根"));
    const qint64 child =
        insertCandidate(subject, QStringLiteral("合并子节点"), {}, QStringLiteral("子"));
    const qint64 grandChild =
        insertCandidate(subject, QStringLiteral("合并孙节点"), {}, QStringLiteral("孙"));
    QVERIFY(parent > 0 && child > 0 && grandChild > 0);
    QVERIFY(m_service->setParent(child, parent).isOk());
    QVERIFY(m_service->setParent(grandChild, child).isOk());

    // 把祖先合并进后代会令 child.parent_id 指向自己，知识树成环；必须拒绝且数据不变。
    QCOMPARE(m_service->merge(parent, child).code(), domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->merge(parent, grandChild).code(), domain::ErrorCode::InvalidArgument);

    domain::KnowledgeNode node;
    QVERIFY(m_service->find(child, &node).isOk());
    QCOMPARE(node.parentId, parent);
    QCOMPARE(node.reviewStatus, domain::KnowledgeReviewStatus::Candidate);
    QVERIFY(m_service->find(grandChild, &node).isOk());
    QCOMPARE(node.parentId, child);
    QVERIFY(m_service->find(parent, &node).isOk());
    QCOMPARE(node.reviewStatus, domain::KnowledgeReviewStatus::Candidate);

    // 反方向合法：把子节点合并进祖先，不应被误伤。
    QVERIFY(m_service->merge(child, parent).isOk());
}

void TestKnowledge::archiveIsProtectedAndHiddenFromTree()
{
    const qint64 subject = newSubject(QStringLiteral("归档主题"));
    const qint64 id = insertCandidate(subject, QStringLiteral("归档候选"),
                                      {QStringLiteral("old")}, QStringLiteral("归档证据"));
    QVERIFY(id > 0);
    QVERIFY(m_service->archive(id).isOk());
    insertCandidate(subject, QStringLiteral("归档候选"), {QStringLiteral("new")},
                    QStringLiteral("不应覆盖归档"));

    domain::KnowledgeNode node;
    QVERIFY(m_service->find(id, &node).isOk());
    QCOMPARE(node.reviewStatus, domain::KnowledgeReviewStatus::Archived);
    QVERIFY(!node.keywords.contains(QStringLiteral("new")));
}

void TestKnowledge::parentChildClassificationPersists()
{
    const qint64 subject = newSubject(QStringLiteral("分类主题"));
    const qint64 parent = insertCandidate(subject, QStringLiteral("线程同步"), {}, QStringLiteral("根"));
    const qint64 child = insertCandidate(subject, QStringLiteral("互斥锁分类"), {}, QStringLiteral("子"));
    QVERIFY(parent > 0 && child > 0);
    QVERIFY(m_service->setParent(child, parent).isOk());

    domain::KnowledgeNode node;
    QVERIFY(m_service->find(child, &node).isOk());
    QCOMPARE(node.parentId, parent);
}

void TestKnowledge::selfAndCycleParentRejected()
{
    const qint64 subject = newSubject(QStringLiteral("环检测主题"));
    const qint64 root = insertCandidate(subject, QStringLiteral("根节点"), {}, QStringLiteral("根"));
    const qint64 child = insertCandidate(subject, QStringLiteral("子节点"), {}, QStringLiteral("子"));
    QVERIFY(root > 0 && child > 0);
    QVERIFY(m_service->setParent(child, root).isOk());

    QCOMPARE(m_service->setParent(root, root).code(), domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->setParent(root, child).code(), domain::ErrorCode::InvalidArgument);

    domain::KnowledgeNode node;
    QVERIFY(m_service->find(root, &node).isOk());
    QCOMPARE(node.parentId, qint64(0)); // 环被拒绝，原结构不变
}

void TestKnowledge::crossSubjectParentRejected()
{
    const qint64 a = newSubject(QStringLiteral("主题甲"));
    const qint64 b = newSubject(QStringLiteral("主题乙"));
    const qint64 nodeA = insertCandidate(a, QStringLiteral("甲知识点"), {}, QStringLiteral("甲"));
    const qint64 nodeB = insertCandidate(b, QStringLiteral("乙知识点"), {}, QStringLiteral("乙"));
    QVERIFY(nodeA > 0 && nodeB > 0);
    QCOMPARE(m_service->setParent(nodeA, nodeB).code(), domain::ErrorCode::InvalidArgument);
}

void TestKnowledge::siblingReorderPersists()
{
    const qint64 subject = newSubject(QStringLiteral("排序主题"));
    const qint64 one = insertCandidate(subject, QStringLiteral("排序一"), {}, QStringLiteral("1"));
    const qint64 two = insertCandidate(subject, QStringLiteral("排序二"), {}, QStringLiteral("2"));
    QVERIFY(one > 0 && two > 0);
    QVERIFY(m_service->move(two, true).isOk());

    QList<domain::KnowledgeNode> nodes;
    QVERIFY(m_service->list(subject, &nodes).isOk());
    QVERIFY(nodes.size() >= 2);
    QCOMPARE(nodes.at(0).id, two);
    QCOMPARE(nodes.at(1).id, one);
}

void TestKnowledge::evidenceCarriesResourceAndOffsets()
{
    const qint64 subject = newSubject(QStringLiteral("证据主题"));
    const qint64 id = insertCandidate(subject, QStringLiteral("证据知识点"), {},
                                      QStringLiteral("可追溯片段"));
    QVERIFY(id > 0);
    QList<domain::KnowledgeEvidence> evidence;
    QVERIFY(m_service->evidence(id, &evidence).isOk());
    QCOMPARE(evidence.size(), 1);
    QCOMPARE(evidence.first().evidenceText, QStringLiteral("可追溯片段"));
    QCOMPARE(evidence.first().evidenceStart, 4);
    QCOMPARE(evidence.first().evidenceEnd, 12);
    QVERIFY(!evidence.first().resourceTitle.isEmpty());
    QVERIFY(evidence.first().resourceUrl.startsWith(QStringLiteral("https://")));
    QCOMPARE(evidence.first().segmentHeading, QStringLiteral("段落标题"));
}

void TestKnowledge::duplicateNameRejected()
{
    const qint64 subject = newSubject(QStringLiteral("重名主题"));
    const qint64 id = insertCandidate(subject, QStringLiteral("唯一名称"), {}, QStringLiteral("证据"));
    QVERIFY(id > 0);
    qint64 duplicate = 0;
    QCOMPARE(m_service->create(subject, QStringLiteral("唯一名称"), QString(), QString(),
                               &duplicate)
                 .code(),
             domain::ErrorCode::AlreadyExists);
    QCOMPARE(duplicate, qint64(0));
}

void TestKnowledge::treeSurvivesRestart()
{
    const qint64 subject = newSubject(QStringLiteral("重启主题"));
    const qint64 parent = insertCandidate(subject, QStringLiteral("重启父节点"), {}, QStringLiteral("根"));
    const qint64 child = insertCandidate(subject, QStringLiteral("重启子节点"), {}, QStringLiteral("子"));
    QVERIFY(parent > 0 && child > 0);
    QVERIFY(m_service->setParent(child, parent).isOk());
    QVERIFY(m_service->confirm(parent).isOk());

    const QString path = m_db->connection().databaseName();
    m_repo.reset();
    m_service.reset();
    m_subjects.reset();
    m_db.reset();

    auto reopened = std::make_unique<infra::Database>();
    QVERIFY(reopened->open(path).isOk());
    auto service = std::make_unique<application::KnowledgeService>(*reopened);
    domain::KnowledgeNode node;
    QVERIFY(service->find(child, &node).isOk());
    QCOMPARE(node.parentId, parent);
    QVERIFY(service->find(parent, &node).isOk());
    QCOMPARE(node.reviewStatus, domain::KnowledgeReviewStatus::Confirmed);

    // 后续用例继续使用同一个库连接。
    m_db = std::move(reopened);
    m_service = std::move(service);
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_repo = std::make_unique<infra::KnowledgeRepository>(*m_db);
}

void TestKnowledge::knowledgePageRendersAndConfirms()
{
    const qint64 subject = newSubject(QStringLiteral("UI 主题"));
    const qint64 id = insertCandidate(subject, QStringLiteral("UI 候选"), {}, QStringLiteral("证据"));
    QVERIFY(id > 0);

    presentation::MainWindow win(m_subjects.get(), m_service.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageKnowledge);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("knowledgeSubjectCombo"));
    QVERIFY(combo != nullptr);
    const int subjectIndex = combo->findData(subject);
    QVERIFY(subjectIndex >= 0);
    combo->setCurrentIndex(subjectIndex);

    QTreeWidget *tree = win.findChild<QTreeWidget *>(QStringLiteral("knowledgeTree"));
    QVERIFY2(tree != nullptr, "knowledge page must expose a real tree");
    QVERIFY(tree->topLevelItemCount() >= 1);

    QTreeWidgetItem *item = tree->topLevelItem(0);
    tree->setCurrentItem(item);
    QCOMPARE(item->text(0), QStringLiteral("UI 候选"));
    QCOMPARE(item->text(1), QStringLiteral("候选"));

    QPushButton *confirmBtn = nullptr;
    const QList<QPushButton *> buttons = win.findChildren<QPushButton *>();
    for (QPushButton *b : buttons)
        if (b->text() == QStringLiteral("确认候选"))
            confirmBtn = b;
    QVERIFY(confirmBtn != nullptr);
    QVERIFY(confirmBtn->isEnabled());
    QTest::mouseClick(confirmBtn, Qt::LeftButton);

    domain::KnowledgeNode node;
    QVERIFY(m_service->find(id, &node).isOk());
    QCOMPARE(node.reviewStatus, domain::KnowledgeReviewStatus::Confirmed);
}

void TestKnowledge::knowledgePageSavePreservesStructuredCard()
{
    const qint64 subject = newSubject(QStringLiteral("结构化卡片保存主题"));
    const qint64 id = insertCandidate(subject, QStringLiteral("RAII 资源管理"),
                                      {QStringLiteral("RAII")}, QStringLiteral("证据"));
    QVERIFY(id > 0);

    domain::KnowledgeCard card;
    card.title = QStringLiteral("RAII 资源管理");
    card.subject = QStringLiteral("C++");
    card.definition = QStringLiteral("RAII 是指将资源生命周期绑定到对象作用域的技术。");
    card.keyPropositions = {QStringLiteral("构造时获取资源，析构时自动释放资源。"),
                            QStringLiteral("依赖栈展开保证异常路径也能释放资源。")};
    card.why = QStringLiteral("避免手动释放遗漏导致的内存泄漏。");
    card.mechanism = {QStringLiteral("进入作用域调用构造函数获取句柄。"),
                      QStringLiteral("离开作用域自动调用析构函数释放句柄。")};
    card.examples = {QStringLiteral("std::unique_ptr 离开作用域自动释放堆对象。")};
    card.selfCheck = QStringLiteral("异常抛出时局部对象如何析构？");
    card.sourceQuotes = {QStringLiteral("RAII 将资源生命周期绑定到对象作用域。")};
    const QString rawJson = card.toContent();
    QVERIFY(card.isValid());

    domain::KnowledgeNode before;
    QVERIFY(m_service->find(id, &before).isOk());
    QVERIFY(m_service->edit(id, before.name, card.definition, rawJson,
                            before.difficulty, before.estimatedMinutes,
                            before.importance).isOk());

    presentation::MainWindow win(m_subjects.get(), m_service.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageKnowledge);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("knowledgeSubjectCombo"));
    QVERIFY(combo != nullptr);
    const int subjectIndex = combo->findData(subject);
    QVERIFY(subjectIndex >= 0);
    combo->setCurrentIndex(subjectIndex);

    QTreeWidget *tree = win.findChild<QTreeWidget *>(QStringLiteral("knowledgeTree"));
    QVERIFY(tree != nullptr);
    QTreeWidgetItem *targetItem = nullptr;
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        if (tree->topLevelItem(i)->data(0, Qt::UserRole).toLongLong() == id) {
            targetItem = tree->topLevelItem(i);
            break;
        }
    }
    QVERIFY(targetItem != nullptr);
    tree->setCurrentItem(targetItem);

    auto *reader = win.findChild<QTextBrowser *>(QStringLiteral("knowledgeCardReader"));
    QVERIFY(reader != nullptr);
    QVERIFY(reader->toHtml().contains(QStringLiteral("自动释放资源")));

    QPushButton *saveBtn = nullptr;
    for (QPushButton *b : win.findChildren<QPushButton *>())
        if (b->text() == QStringLiteral("保存编辑"))
            saveBtn = b;
    QVERIFY(saveBtn != nullptr);
    QTest::mouseClick(saveBtn, Qt::LeftButton);

    domain::KnowledgeNode saved;
    QVERIFY(m_service->find(id, &saved).isOk());
    QCOMPARE(saved.content, rawJson);
    QVERIFY(domain::KnowledgeCard::fromContent(saved.content).isValid());

    // 用户主动修改正文时仍应正常保存新文本
    const QString editedText = QStringLiteral("用户手动修订后的正文说明");
    if (auto *edit = win.findChild<QPlainTextEdit *>(QStringLiteral("knowledgeContentEdit")))
        edit->setPlainText(editedText);
    else
        QVERIFY2(false, "expected knowledgeContentEdit objectName for body editor");
    QTest::mouseClick(saveBtn, Qt::LeftButton);
    QVERIFY(m_service->find(id, &saved).isOk());
    QCOMPARE(saved.content, editedText);
}

void TestKnowledge::editArchivedRejectedKeepsArchivedStatus()
{
    const qint64 subject = newSubject(QStringLiteral("归档后编辑主题"));
    const qint64 id = insertCandidate(subject, QStringLiteral("归档后编辑"),
                                      {QStringLiteral("old")}, QStringLiteral("归档证据"));
    QVERIFY(id > 0);
    QVERIFY(m_service->archive(id).isOk());

    // 已归档的知识点不得编辑（否则「编辑一次」就静默撤销归档）
    const domain::AppError err =
        m_service->edit(id, QStringLiteral("改名尝试"), QStringLiteral("新简介"),
                        QStringLiteral("新内容"), 5, 60, 3);
    QCOMPARE(err.code(), domain::ErrorCode::InvalidArgument);

    // 状态与内容都不得被改写
    domain::KnowledgeNode node;
    QVERIFY(m_service->find(id, &node).isOk());
    QCOMPARE(node.reviewStatus, domain::KnowledgeReviewStatus::Archived);
    QCOMPARE(node.name, QStringLiteral("归档后编辑"));
    QCOMPARE(node.description, QStringLiteral("系统整理摘要：归档后编辑"));
    QCOMPARE(node.difficulty, 2);
    QCOMPARE(node.estimatedMinutes, 20);
    QCOMPARE(node.importance, 2);
}

void TestKnowledge::confirmKeepsAlgorithmScoreAndConfidence()
{
    const qint64 subject = newSubject(QStringLiteral("确认不改算法分主题"));
    const qint64 id = insertCandidate(subject, QStringLiteral("算法评分保持"),
                                      {QStringLiteral("kw")}, QStringLiteral("算法证据"));
    QVERIFY(id > 0);

    domain::KnowledgeNode before;
    QVERIFY(m_service->find(id, &before).isOk());
    QCOMPARE(before.score, 0.5);
    QCOMPARE(before.confidence, 0.4);
    QVERIFY(before.reviewedAt.isEmpty());

    QVERIFY(m_service->confirm(id).isOk());

    // 人工确认只改审核状态与来源标记，算法评分必须原样保留
    domain::KnowledgeNode after;
    QVERIFY(m_service->find(id, &after).isOk());
    QCOMPARE(after.reviewStatus, domain::KnowledgeReviewStatus::Confirmed);
    QCOMPARE(after.sourceType, QStringLiteral("user"));
    QCOMPARE(after.score, before.score);
    QCOMPARE(after.confidence, before.confidence);
    QVERIFY2(after.confidence != 1.0, "人工确认不得把算法置信度改成 1");

    // 人工审核痕迹必须落库
    QVERIFY2(!after.reviewedAt.isEmpty(), "reviewed_at 必须记录人工确认时间");
    QCOMPARE(after.reviewedBy, QStringLiteral("user"));
}

void TestKnowledge::knowledgePageSeparatesConfidenceFromManualConfirmation()
{
    const qint64 subject = newSubject(QStringLiteral("UI 置信度主题"));
    const qint64 id = insertCandidate(subject, QStringLiteral("UI 置信度候选"), {},
                                      QStringLiteral("证据"));
    QVERIFY(id > 0);

    presentation::MainWindow win(m_subjects.get(), m_service.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageKnowledge);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("knowledgeSubjectCombo"));
    QVERIFY(combo != nullptr);
    const int subjectIndex = combo->findData(subject);
    QVERIFY(subjectIndex >= 0);
    combo->setCurrentIndex(subjectIndex);

    QTreeWidget *tree = win.findChild<QTreeWidget *>(QStringLiteral("knowledgeTree"));
    QVERIFY(tree != nullptr);
    QTreeWidgetItem *item = tree->topLevelItem(0);
    QVERIFY(item != nullptr);
    tree->setCurrentItem(item);

    QLabel *status = win.findChild<QLabel *>(QStringLiteral("knowledgeStatus"));
    QVERIFY(status != nullptr);
    QVERIFY(status->text().contains(QStringLiteral("算法置信度 0.40")));
    QVERIFY2(!status->text().contains(QStringLiteral("人工已确认")),
             "未确认前不得显示人工已确认");

    QPushButton *confirmBtn = nullptr;
    for (QPushButton *b : win.findChildren<QPushButton *>())
        if (b->text() == QStringLiteral("确认候选"))
            confirmBtn = b;
    QVERIFY(confirmBtn != nullptr);
    QTest::mouseClick(confirmBtn, Qt::LeftButton);

    const QString text = status->text();
    QVERIFY2(text.contains(QStringLiteral("人工已确认")),
             "人工确认必须单独显示，不得混入算法置信度");
    QVERIFY2(text.contains(QStringLiteral("算法置信度 0.40")),
             "算法置信度必须保持算法真实值");
    QVERIFY2(!text.contains(QStringLiteral("置信度 1.00")),
             "人工确认不得渲染成算法置信度 1.00");

    // 两行分别显示：算法置信度行不含「人工已确认」，反之亦然
    QString confidenceLine;
    QString reviewedLine;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines)
    {
        if (line.contains(QStringLiteral("算法置信度")))
            confidenceLine = line;
        if (line.contains(QStringLiteral("人工已确认")))
            reviewedLine = line;
    }
    QVERIFY(!confidenceLine.isEmpty());
    QVERIFY(!reviewedLine.isEmpty());
    QVERIFY(!confidenceLine.contains(QStringLiteral("人工已确认")));
    QVERIFY(!reviewedLine.contains(QStringLiteral("算法置信度")));
}

void TestKnowledge::createHonorsMetricsAndParent()
{
    // FIX-04 F-30：界面填的难度/预计时长/重要性/父节点必须落库，
    // 旧实现把它们写死成 2/20/2/NULL。
    const qint64 subject = newSubject(QStringLiteral("F30 主题"));
    QVERIFY(subject > 0);

    domain::KnowledgeDraft parentDraft;
    parentDraft.subjectId = subject;
    parentDraft.name = QStringLiteral("父节点");
    qint64 parentId = 0;
    QVERIFY(m_service->create(parentDraft, &parentId).isOk());

    domain::KnowledgeDraft draft;
    draft.subjectId = subject;
    draft.name = QStringLiteral("带参知识点");
    draft.description = QStringLiteral("简介");
    draft.content = QStringLiteral("正文");
    draft.difficulty = 5;
    draft.estimatedMinutes = 90;
    draft.importance = 3;
    draft.parentId = parentId;

    qint64 id = 0;
    QVERIFY(m_service->create(draft, &id).isOk());
    domain::KnowledgeNode node;
    QVERIFY(m_service->find(id, &node).isOk());
    QCOMPARE(node.difficulty, 5);
    QCOMPARE(node.estimatedMinutes, 90);
    QCOMPARE(node.importance, 3);
    QCOMPARE(node.parentId, parentId);

    // 越界参数在业务层拒绝，不得写进库。
    domain::KnowledgeDraft bad = draft;
    bad.name = QStringLiteral("越界知识点");
    bad.difficulty = 9;
    qint64 badId = 0;
    QCOMPARE(m_service->create(bad, &badId).code(), domain::ErrorCode::InvalidArgument);
    QCOMPARE(badId, qint64(0));
}

void TestKnowledge::treeFilterKeepsAncestorsVisible()
{
    // FIX-04 F-29：搜索命中子节点时，其所有祖先必须可见（否则命中项被折叠父链藏住）。
    const qint64 subject = newSubject(QStringLiteral("F29 主题"));
    QVERIFY(subject > 0);

    domain::KnowledgeDraft parentDraft;
    parentDraft.subjectId = subject;
    parentDraft.name = QStringLiteral("根分类节点");
    qint64 parentId = 0;
    QVERIFY(m_service->create(parentDraft, &parentId).isOk());

    domain::KnowledgeDraft childDraft;
    childDraft.subjectId = subject;
    childDraft.name = QStringLiteral("命中的子节点");
    childDraft.parentId = parentId;
    qint64 childId = 0;
    QVERIFY(m_service->create(childDraft, &childId).isOk());

    domain::KnowledgeDraft otherDraft;
    otherDraft.subjectId = subject;
    otherDraft.name = QStringLiteral("无关节点");
    qint64 otherId = 0;
    QVERIFY(m_service->create(otherDraft, &otherId).isOk());

    presentation::MainWindow win(m_subjects.get(), m_service.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageKnowledge);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("knowledgeSubjectCombo"));
    QVERIFY(combo != nullptr);
    const int index = combo->findData(subject);
    QVERIFY(index >= 0);
    combo->setCurrentIndex(index);

    auto *filter = win.findChild<QLineEdit *>(QStringLiteral("knowledgeFilter"));
    QVERIFY2(filter != nullptr, "knowledge page must expose the search box");
    filter->setText(QStringLiteral("命中的子节点"));

    QTreeWidget *tree = win.findChild<QTreeWidget *>(QStringLiteral("knowledgeTree"));
    QVERIFY(tree != nullptr);

    QTreeWidgetItem *parentItem = nullptr;
    QTreeWidgetItem *childItem = nullptr;
    QTreeWidgetItem *otherItem = nullptr;
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem *top = tree->topLevelItem(i);
        if (top->data(0, Qt::UserRole).toLongLong() == parentId)
            parentItem = top;
        if (top->data(0, Qt::UserRole).toLongLong() == otherId)
            otherItem = top;
        for (int c = 0; c < top->childCount(); ++c)
        {
            if (top->child(c)->data(0, Qt::UserRole).toLongLong() == childId)
                childItem = top->child(c);
        }
    }
    QVERIFY2(parentItem != nullptr, "parent node must exist in tree");
    QVERIFY2(childItem != nullptr, "child node must exist in tree");
    QVERIFY2(otherItem != nullptr, "unrelated node must exist in tree");

    // FIX-05 F-39：输入有 180ms 防抖，等结果落地再断言（旧实现是同步的）。
    QTRY_VERIFY_WITH_TIMEOUT(otherItem->isHidden(), 2000);
    QVERIFY2(!parentItem->isHidden(), "ancestor must stay visible so the hit can be shown");
    QVERIFY2(!childItem->isHidden(), "matched child must be visible");

    // 清空搜索框后全部恢复可见，且树项指针不变（说明只是切 hidden，没有重建整棵树）
    filter->setText(QString());
    QTRY_VERIFY_WITH_TIMEOUT(!otherItem->isHidden(), 2000);
    QVERIFY(!parentItem->isHidden());
    QVERIFY(!childItem->isHidden());

    bool sameTopLevel = false;
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
    {
        if (tree->topLevelItem(i) == parentItem)
            sameTopLevel = true;
    }
    QVERIFY2(sameTopLevel,
             "filtering must not rebuild the tree: item pointers must stay stable");
}

QTEST_MAIN(TestKnowledge)
#include "test_knowledge.moc"
