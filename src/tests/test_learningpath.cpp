#include <QtTest/QtTest>

#include <QJsonDocument>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/LearningPathService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/LearningPath.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/LearningPathBuilder.h"

using namespace kf;

/**
 * @brief C04 个性化学习路径测试。
 *
 * 验收口径（批次提示词）：
 *  1. 设定目标 → 生成路径，跳过已掌握知识，补齐前置；
 *  2. 路径调整必须可预览、应用后才落库、撤销不改历史；
 *  3. 依赖环如实阻断、跨主题目标拒绝、归档主题只读。
 */
class TestLearningPath : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void targetOrderAndPrerequisiteClosure();
    void masteredTargetSkipsWholeUpstream();
    void includePrerequisitesCanBeDisabled();
    void cycleBlocksPath();
    void missingTargetIsReported();
    void sameInputIsDeterministic();

    void previewDoesNotPersist();
    void applyPersistsSnapshotAndHistory();
    void revokeIsSoftDelete();
    void crossSubjectTargetRejected();
    void archivedSubjectCannotApply();
    void cascadingDeleteRemovesPaths();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name);
    void addPrerequisite(qint64 fromId, qint64 toId);
    void setMastery(qint64 subjectId, qint64 knowledgeId, double score, bool uncertain);
    domain::PathInput inputFor(qint64 subjectId, const QList<qint64> &targets);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::LearningPathService> m_paths;
};

void TestLearningPath::initTestCase()
{
    QVERIFY(m_dir.isValid());
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-learningpath-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/path-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 18);
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_paths = std::make_unique<application::LearningPathService>(*m_db);
}

qint64 TestLearningPath::newSubject(const QString &name)
{
    qint64 id = 0;
    return m_subjects->create(name, QString(), QString(), &id).isOk() ? id : 0;
}

qint64 TestLearningPath::addKnowledge(qint64 subjectId, const QString &name)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points "
        "(subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
        " importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
        " source_type,sort_order,created_at,updated_at) "
        "VALUES (?,NULL,?,'','',2,20,2,'confirmed','','manual','',0,0,'user',0,?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(name);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

void TestLearningPath::addPrerequisite(qint64 fromId, qint64 toId)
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

void TestLearningPath::setMastery(qint64 subjectId, qint64 knowledgeId, double score,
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

domain::PathInput TestLearningPath::inputFor(qint64 subjectId, const QList<qint64> &targets)
{
    domain::PathInput input;
    domain::PathResult ignored;
    // 经 Service 的 preview 拿不到 input；这里直接构造等价 input 给纯 Builder 测试。
    // 取数：用 SQL 读 confirmed 知识点与 confirmed 前置边。
    QSqlQuery nodes(m_db->connection());
    nodes.exec(QStringLiteral(
        "SELECT id,name,estimated_minutes FROM knowledge_points "
        "WHERE subject_id=%1 AND review_status='confirmed' ORDER BY id").arg(subjectId));
    while (nodes.next())
    {
        domain::PathStep step;
        step.knowledgeId = nodes.value(0).toLongLong();
        step.name = nodes.value(1).toString();
        step.estimatedMinutes = nodes.value(2).toInt();
        input.knowledge.append(step);
    }
    QSqlQuery edges(m_db->connection());
    edges.exec(QStringLiteral(
        "SELECT r.source_knowledge_id,r.target_knowledge_id FROM knowledge_relations r "
        "JOIN knowledge_points a ON a.id=r.source_knowledge_id "
        "JOIN knowledge_points b ON b.id=r.target_knowledge_id "
        "WHERE a.subject_id=%1 AND b.subject_id=%1 AND r.relation_type='prerequisite' "
        "AND r.review_status='confirmed' ORDER BY r.id").arg(subjectId));
    while (edges.next())
        input.edges.append(qMakePair(edges.value(0).toLongLong(),
                                     edges.value(1).toLongLong()));
    QSqlQuery mastery(m_db->connection());
    mastery.exec(QStringLiteral(
        "SELECT knowledge_id,score,uncertain FROM knowledge_mastery WHERE subject_id=%1")
                     .arg(subjectId));
    QHash<qint64, QPair<double, bool>> byId;
    while (mastery.next())
        byId.insert(mastery.value(0).toLongLong(),
                    qMakePair(mastery.value(1).toDouble(), mastery.value(2).toInt() != 0));
    for (domain::PathStep &step : input.knowledge)
    {
        const auto found = byId.constFind(step.knowledgeId);
        if (found != byId.constEnd())
        {
            step.mastery = found->first;
            step.masteryUncertain = found->second;
        }
    }
    input.subjectId = subjectId;
    input.targetIds = targets;
    Q_UNUSED(ignored)
    return input;
}

void TestLearningPath::targetOrderAndPrerequisiteClosure()
{
    const qint64 s = newSubject(QStringLiteral("目标与前置"));
    const qint64 a = addKnowledge(s, QStringLiteral("A 基础"));
    const qint64 b = addKnowledge(s, QStringLiteral("B 进阶"));
    const qint64 c = addKnowledge(s, QStringLiteral("C 目标"));
    addPrerequisite(a, b);
    addPrerequisite(b, c);

    const domain::PathResult result =
        infra::LearningPathBuilder::build(inputFor(s, {c}), domain::PathOptions{});
    QCOMPARE(result.targetCount, 1);
    QCOMPARE(result.addedPrerequisites, 2);
    QVERIFY(!result.hasCycle);
    QCOMPARE(result.steps.size(), 3);
    // 拓扑序：A → B → C，目标 C 标 target，其余标 prerequisite。
    QCOMPARE(result.steps.at(0).name, QStringLiteral("A 基础"));
    QCOMPARE(result.steps.at(1).name, QStringLiteral("B 进阶"));
    QCOMPARE(result.steps.at(2).name, QStringLiteral("C 目标"));
    QCOMPARE(result.steps.at(2).reason, domain::PathStepReason::Target);
    QCOMPARE(result.steps.at(0).reason, domain::PathStepReason::Prerequisite);
}

void TestLearningPath::masteredTargetSkipsWholeUpstream()
{
    const qint64 s = newSubject(QStringLiteral("掌握跳过"));
    const qint64 a = addKnowledge(s, QStringLiteral("A"));
    const qint64 b = addKnowledge(s, QStringLiteral("B"));
    const qint64 c = addKnowledge(s, QStringLiteral("C"));
    addPrerequisite(a, b);
    addPrerequisite(b, c);
    setMastery(s, c, 0.95, false); // C 已掌握 → 连同 A、B 整条上游都跳过

    const domain::PathResult result =
        infra::LearningPathBuilder::build(inputFor(s, {c}), domain::PathOptions{});
    QCOMPARE(result.skippedMastered, 3);
    QCOMPARE(result.steps.size(), 3);
    for (const domain::PathStep &step : result.steps)
    {
        QVERIFY(step.skip);
        QCOMPARE(step.reason, domain::PathStepReason::SkippedMastered);
    }
}

void TestLearningPath::includePrerequisitesCanBeDisabled()
{
    const qint64 s = newSubject(QStringLiteral("不补前置"));
    const qint64 a = addKnowledge(s, QStringLiteral("A"));
    const qint64 b = addKnowledge(s, QStringLiteral("B"));
    addPrerequisite(a, b);
    domain::PathOptions options;
    options.includePrerequisites = false;
    const domain::PathResult result =
        infra::LearningPathBuilder::build(inputFor(s, {b}), options);
    QCOMPARE(result.steps.size(), 1);
    QCOMPARE(result.steps.first().name, QStringLiteral("B"));
    QCOMPARE(result.addedPrerequisites, 0);
}

void TestLearningPath::cycleBlocksPath()
{
    const qint64 s = newSubject(QStringLiteral("环阻断"));
    const qint64 a = addKnowledge(s, QStringLiteral("A"));
    const qint64 b = addKnowledge(s, QStringLiteral("B"));
    addPrerequisite(a, b);
    addPrerequisite(b, a);

    domain::PathInput input = inputFor(s, {b});
    input.cycleNodeIds = {a, b}; // 模拟 B04 检出的环
    const domain::PathResult result =
        infra::LearningPathBuilder::build(input, domain::PathOptions{});
    QVERIFY(result.hasCycle);
    QCOMPARE(result.cycleBlocked, 2);
    for (const domain::PathStep &step : result.steps)
        QCOMPARE(step.reason, domain::PathStepReason::OnCycle);
}

void TestLearningPath::missingTargetIsReported()
{
    const qint64 s = newSubject(QStringLiteral("缺失目标"));
    addKnowledge(s, QStringLiteral("A"));
    const domain::PathResult result =
        infra::LearningPathBuilder::build(inputFor(s, {999999}), domain::PathOptions{});
    QCOMPARE(result.missingTargets, 1);
    QCOMPARE(result.targetCount, 0);
    QVERIFY(result.steps.isEmpty());
    QVERIFY(result.notes.join(QStringLiteral(" ")).contains(QStringLiteral("不在主题")));
}

void TestLearningPath::sameInputIsDeterministic()
{
    const qint64 s = newSubject(QStringLiteral("确定性"));
    const qint64 a = addKnowledge(s, QStringLiteral("A"));
    const qint64 b = addKnowledge(s, QStringLiteral("B"));
    const qint64 c = addKnowledge(s, QStringLiteral("C"));
    addPrerequisite(a, c);
    addPrerequisite(b, c);
    const domain::PathInput input = inputFor(s, {c});
    const domain::PathResult one = infra::LearningPathBuilder::build(input, domain::PathOptions{});
    const domain::PathResult two = infra::LearningPathBuilder::build(input, domain::PathOptions{});
    QCOMPARE(one.steps.size(), two.steps.size());
    for (int i = 0; i < one.steps.size(); ++i)
    {
        QCOMPARE(one.steps.at(i).knowledgeId, two.steps.at(i).knowledgeId);
        QCOMPARE(one.steps.at(i).order, two.steps.at(i).order);
    }
}

void TestLearningPath::previewDoesNotPersist()
{
    const qint64 s = newSubject(QStringLiteral("预览不落库"));
    const qint64 a = addKnowledge(s, QStringLiteral("A"));
    domain::PathResult result;
    QVERIFY(m_paths->preview(s, {a}, domain::PathOptions{}, &result).isOk());
    QCOMPARE(result.steps.size(), 1);
    int count = 0;
    QVERIFY(m_paths->list(s, nullptr).isOk());
    QSqlQuery q(m_db->connection());
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM learning_paths WHERE subject_id=%1").arg(s)));
    QVERIFY(q.next());
    count = q.value(0).toInt();
    QCOMPARE(count, 0);
}

void TestLearningPath::applyPersistsSnapshotAndHistory()
{
    const qint64 s = newSubject(QStringLiteral("应用落库"));
    const qint64 a = addKnowledge(s, QStringLiteral("A"));
    const qint64 b = addKnowledge(s, QStringLiteral("B"));
    addPrerequisite(a, b);
    domain::PathResult result;
    qint64 pathId = 0;
    QVERIFY(m_paths->apply(s, {b}, domain::PathOptions{}, &result, &pathId,
                           QStringLiteral("我的路径"), QStringLiteral("掌握 B")).isOk());
    QVERIFY(pathId > 0);
    QCOMPARE(result.steps.size(), 2);

    domain::LearningPath stored;
    QVERIFY(m_paths->find(pathId, &stored).isOk());
    QCOMPARE(stored.subjectId, s);
    QCOMPARE(stored.name, QStringLiteral("我的路径"));
    QCOMPARE(stored.goal, QStringLiteral("掌握 B"));
    QCOMPARE(stored.status, domain::PathStatus::Active);
    QCOMPARE(stored.steps.size(), 2);
    QCOMPARE(stored.steps.first().name, QStringLiteral("A"));
    QVERIFY(stored.createdAt.size() > 0);

    // 目标 id 以 JSON 留存，快照可复查。
    const QJsonDocument doc = QJsonDocument::fromJson(stored.targetIdsJson.toUtf8());
    QVERIFY(doc.isArray());
    QCOMPARE(doc.array().size(), 1);
}

void TestLearningPath::revokeIsSoftDelete()
{
    const qint64 s = newSubject(QStringLiteral("撤销"));
    const qint64 a = addKnowledge(s, QStringLiteral("A"));
    domain::PathResult result;
    qint64 pathId = 0;
    QVERIFY(m_paths->apply(s, {a}, domain::PathOptions{}, &result, &pathId).isOk());
    QVERIFY(pathId > 0);
    QVERIFY(m_paths->revoke(pathId).isOk());

    domain::LearningPath stored;
    QVERIFY(m_paths->find(pathId, &stored).isOk()); // 历史行仍在
    QCOMPARE(stored.status, domain::PathStatus::Revoked);
    QVERIFY(stored.revokedAt.size() > 0);
    QCOMPARE(stored.steps.size(), 1); // 快照未被篡改
}

void TestLearningPath::crossSubjectTargetRejected()
{
    const qint64 s1 = newSubject(QStringLiteral("主题一"));
    const qint64 s2 = newSubject(QStringLiteral("主题二"));
    const qint64 a2 = addKnowledge(s2, QStringLiteral("他主题知识"));
    domain::PathResult result;
    // 目标属于 s2，但声明的 subject 是 s1 → 目标校验报缺失，不跨主题拉数据。
    QVERIFY(m_paths->preview(s1, {a2}, domain::PathOptions{}, &result).isOk());
    QCOMPARE(result.missingTargets, 1);
    QVERIFY(result.steps.isEmpty());
    qint64 pathId = 0;
    // 目标全缺失 → 零步骤路径：明确拒绝，不落空快照、不伪装成功。
    QVERIFY(!m_paths->apply(s1, {a2}, domain::PathOptions{}, &result, &pathId).isOk());
    QCOMPARE(pathId, 0);
}

void TestLearningPath::archivedSubjectCannotApply()
{
    const qint64 s = newSubject(QStringLiteral("归档主题"));
    const qint64 a = addKnowledge(s, QStringLiteral("A"));
    QVERIFY(m_subjects->archive(s).isOk());
    domain::PathResult result;
    qint64 pathId = 0;
    QVERIFY(!m_paths->apply(s, {a}, domain::PathOptions{}, &result, &pathId).isOk());
    QCOMPARE(pathId, 0);
}

void TestLearningPath::cascadingDeleteRemovesPaths()
{
    const qint64 s = newSubject(QStringLiteral("级联删除"));
    const qint64 a = addKnowledge(s, QStringLiteral("A"));
    domain::PathResult result;
    qint64 pathId = 0;
    QVERIFY(m_paths->apply(s, {a}, domain::PathOptions{}, &result, &pathId).isOk());
    QVERIFY(pathId > 0);
    QVERIFY(m_subjects->remove(s).isOk());
    domain::LearningPath stored;
    QVERIFY(!m_paths->find(pathId, &stored).isOk());
}

QTEST_GUILESS_MAIN(TestLearningPath)
#include "test_learningpath.moc"
