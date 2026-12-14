#include <QtTest/QtTest>

#include <QSet>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/ClassificationService.h"
#include "Application/KnowledgeService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Classification.h"
#include "Domain/Knowledge.h"
#include "Infrastructure/ClassificationRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeClusterer.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/KnowledgeVectorizer.h"
#include "Infrastructure/RuleTokenizer.h"
#include "Infrastructure/StopWordList.h"

using namespace kf;

/**
 * @brief B02：文档向量、聚类、分类置信度与人工确认。
 *
 * 纪律：算法只给「类别建议」；用户确认/排除受保护；小样本与稀疏文本必须显式降级。
 */
class TestClassification : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    // ---- 向量 ----
    void vectorsReflectSharedTerms();
    // ---- 聚类 ----
    void clusteringGroupsRelatedPoints();
    void clusteringIsDeterministic();
    // ---- 端到端：建议持久化 / 证据 / 置信度 ----
    void detectPersistsSuggestionsWithEvidence();
    // ---- 人工确认保护 ----
    void confirmedSuggestionIsProtected();
    void rejectedSuggestionIsNotSuggestedAgain();
    // ---- 降级 ----
    void smallSampleDegradesWithExplicitNote();
    void sparseDocumentsAreSkippedAndExplained();
    void userClassifiedNodesAreNotReclassified();
    // ---- 事务与错误 ----
    void acceptRollsBackWhenParentCycleDetected();
    void reviewMissingSuggestionReturnsNotFound();

private:
    qint64 newSubject(const QString &name);
    qint64 addNode(qint64 subjectId, const QString &name, const QString &description,
                   const QStringList &keywords = QStringList());
    qint64 addManualNode(qint64 subjectId, const QString &name, const QString &content,
                         qint64 parentId = 0);
    qint64 parentOf(qint64 knowledgeId);
    /// 建 6 个节点：3 个「神经网络/深度学习」+ 3 个「数据库/索引」。
    /// 词汇取自内置词典（A07 分词器只识别词典词与组合词），保证特征可复现。
    bool addTwoFamilies(qint64 subjectId);
    QString statusOf(qint64 suggestionId);
    domain::ClassificationOptions sensitiveOptions() const;

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::KnowledgeService> m_knowledge;
    std::unique_ptr<application::ClassificationService> m_service;
    std::unique_ptr<infra::KnowledgeRepository> m_repo;
    int m_seq = 0;
};

void TestClassification::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/classification-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 7); // B02 新增 knowledge_classifications
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_knowledge = std::make_unique<application::KnowledgeService>(*m_db);
    m_service = std::make_unique<application::ClassificationService>(*m_db);
    m_repo = std::make_unique<infra::KnowledgeRepository>(*m_db);
}

qint64 TestClassification::newSubject(const QString &name)
{
    qint64 id = 0;
    if (!m_subjects->create(name, QString(), QString(), &id).isOk())
        return 0;
    return id;
}

qint64 TestClassification::addNode(qint64 subjectId, const QString &name,
                                   const QString &description, const QStringList &keywords)
{
    domain::KnowledgeCandidate candidate;
    candidate.name = name;
    candidate.summary = description;
    candidate.score = 0.5;
    candidate.confidence = 0.5;
    candidate.algorithm = QStringLiteral("fixture");
    candidate.algorithmVersion = QStringLiteral("v1");
    candidate.keywords = keywords;
    qint64 id = 0;
    if (!m_repo->upsertCandidate(subjectId, candidate, nullptr, &id).isOk())
        return 0;
    return id;
}

qint64 TestClassification::addManualNode(qint64 subjectId, const QString &name,
                                         const QString &content, qint64 parentId)
{
    domain::KnowledgeDraft draft;
    draft.subjectId = subjectId;
    draft.name = name;
    draft.content = content;
    draft.parentId = parentId;
    qint64 id = 0;
    if (!m_knowledge->create(draft, &id).isOk())
        return 0;
    return id;
}

bool TestClassification::addTwoFamilies(qint64 subjectId)
{
    const QList<QPair<QString, QString>> fixtures = {
        {QStringLiteral("神经网络模型"),
         QStringLiteral("神经网络 深度学习 训练 梯度 权重 参数 模型 特征")},
        {QStringLiteral("深度学习训练"),
         QStringLiteral("深度学习 训练 模型 梯度 参数 权重 特征 向量")},
        {QStringLiteral("梯度下降"),
         QStringLiteral("梯度 权重 参数 训练 神经网络 模型 学习率")},
        {QStringLiteral("数据库索引"),
         QStringLiteral("数据库 索引 查询 线程 内存 缓存 集群")},
        {QStringLiteral("查询计划"),
         QStringLiteral("查询 数据库 索引 内存 缓存 集群 分布式")},
        {QStringLiteral("分布式缓存"),
         QStringLiteral("分布式 缓存 集群 内存 线程 数据库 索引")},
    };
    for (const auto &item : fixtures)
    {
        if (addNode(subjectId, item.first, item.second) <= 0)
            return false;
    }
    return true;
}

qint64 TestClassification::parentOf(qint64 knowledgeId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT COALESCE(parent_id,0) FROM knowledge_points WHERE id=?"));
    q.addBindValue(knowledgeId);
    if (!q.exec() || !q.next())
        return -1;
    return q.value(0).toLongLong();
}

QString TestClassification::statusOf(qint64 suggestionId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT status FROM knowledge_classifications WHERE id=?"));
    q.addBindValue(suggestionId);
    if (!q.exec() || !q.next())
        return QString();
    return q.value(0).toString();
}

domain::ClassificationOptions TestClassification::sensitiveOptions() const
{
    // 中文短文本的余弦天然偏低，测试用较低阈值验证算法本身；
    // 默认值（0.35）的产品行为由 smallSample/sparse 用例与文档说明。
    domain::ClassificationOptions options;
    options.minSimilarity = 0.12;
    options.minConfidence = 0.1;
    options.minDocuments = 3;
    return options;
}

void TestClassification::vectorsReflectSharedTerms()
{
    infra::StopWordList stop;
    infra::RuleTokenizer tokenizer(stop);
    infra::KnowledgeVectorizer vectorizer(tokenizer, stop);

    QList<domain::KnowledgeNode> nodes;
    domain::KnowledgeNode a;
    a.id = 1;
    a.name = QStringLiteral("神经网络模型");
    a.description = QStringLiteral("神经网络 深度学习 训练 梯度 权重 参数 模型 特征");
    domain::KnowledgeNode b;
    b.id = 2;
    b.name = QStringLiteral("深度学习训练");
    b.description = QStringLiteral("深度学习 训练 模型 梯度 参数 权重 特征 向量");
    domain::KnowledgeNode c;
    c.id = 3;
    c.name = QStringLiteral("数据库索引");
    c.description = QStringLiteral("数据库 索引 查询 线程 内存 缓存 集群");
    nodes << a << b << c;

    const QList<domain::DocumentVector> vectors = vectorizer.build(nodes, nullptr);
    QCOMPARE(vectors.size(), 3);
    for (const domain::DocumentVector &vec : vectors)
    {
        QVERIFY2(!vec.isEmpty(), "每个文档都应有有效特征");
        QVERIFY2(vec.norm > 0.999 && vec.norm < 1.0001, "向量必须 L2 归一");
    }

    const double related = infra::KnowledgeVectorizer::cosine(vectors.at(0), vectors.at(1));
    const double unrelated = infra::KnowledgeVectorizer::cosine(vectors.at(0), vectors.at(2));
    QVERIFY2(related > unrelated,
             qPrintable(QStringLiteral("related=%1 unrelated=%2").arg(related).arg(unrelated)));
    QVERIFY2(related > 0.1, qPrintable(QStringLiteral("related=%1 too low").arg(related)));
}

void TestClassification::clusteringGroupsRelatedPoints()
{
    infra::StopWordList stop;
    infra::RuleTokenizer tokenizer(stop);
    infra::KnowledgeVectorizer vectorizer(tokenizer, stop);
    infra::KnowledgeClusterer clusterer;

    domain::ClassificationOptions options = sensitiveOptions();
    QList<domain::KnowledgeNode> nodes;
    const QList<QPair<QString, QString>> fixtures = {
        {QStringLiteral("神经网络模型"),
         QStringLiteral("神经网络 深度学习 训练 梯度 权重 参数 模型 特征")},
        {QStringLiteral("深度学习训练"),
         QStringLiteral("深度学习 训练 模型 梯度 参数 权重 特征 向量")},
        {QStringLiteral("梯度下降"),
         QStringLiteral("梯度 权重 参数 训练 神经网络 模型 学习率")},
        {QStringLiteral("数据库索引"),
         QStringLiteral("数据库 索引 查询 线程 内存 缓存 集群")},
        {QStringLiteral("查询计划"),
         QStringLiteral("查询 数据库 索引 内存 缓存 集群 分布式")},
        {QStringLiteral("分布式缓存"),
         QStringLiteral("分布式 缓存 集群 内存 线程 数据库 索引")},
    };
    for (int i = 0; i < fixtures.size(); ++i)
    {
        domain::KnowledgeNode node;
        node.id = i + 1;
        node.name = fixtures.at(i).first;
        node.description = fixtures.at(i).second;
        nodes.append(node);
    }

    const QList<domain::DocumentVector> vectors = vectorizer.build(nodes, nullptr);
    const QList<domain::ClassificationCluster> clusters = clusterer.cluster(vectors, options);
    QCOMPARE(clusters.size(), 2); // 两个语义簇
    for (const domain::ClassificationCluster &cluster : clusters)
    {
        QCOMPARE(cluster.memberIds.size(), 3);
        QVERIFY(cluster.representativeId > 0);
        QVERIFY2(!cluster.terms.isEmpty(), "簇必须给出共有术语作为证据");
        // 同一个簇不得同时包含 CNN 与数据库两族
        bool hasCnn = false;
        bool hasDb = false;
        for (const qint64 id : cluster.memberIds)
        {
            if (id <= 3) hasCnn = true;
            else hasDb = true;
        }
        QVERIFY2(!(hasCnn && hasDb), "不同语义族不得混进同一个簇");
    }
}

void TestClassification::clusteringIsDeterministic()
{
    infra::StopWordList stop;
    infra::RuleTokenizer tokenizer(stop);
    infra::KnowledgeVectorizer vectorizer(tokenizer, stop);
    infra::KnowledgeClusterer clusterer;

    QList<domain::KnowledgeNode> nodes;
    for (int i = 0; i < 6; ++i)
    {
        domain::KnowledgeNode node;
        node.id = i + 1;
        node.name = QStringLiteral("知识点%1").arg(i + 1);
        node.description = (i < 3)
                               ? QStringLiteral("神经网络 深度学习 训练 梯度 权重")
                               : QStringLiteral("数据库 索引 查询 内存 缓存");
        nodes.append(node);
    }
    const QList<domain::DocumentVector> vectors = vectorizer.build(nodes, nullptr);
    const auto first = clusterer.cluster(vectors, sensitiveOptions());
    const auto second = clusterer.cluster(vectors, sensitiveOptions());

    QCOMPARE(second.size(), first.size());
    for (int i = 0; i < first.size(); ++i)
    {
        QCOMPARE(second.at(i).representativeId, first.at(i).representativeId);
        QCOMPARE(second.at(i).memberIds, first.at(i).memberIds);
        QCOMPARE(second.at(i).terms, first.at(i).terms);
    }
}

void TestClassification::detectPersistsSuggestionsWithEvidence()
{
    const qint64 subjectId = newSubject(QStringLiteral("分类-持久化"));
    QVERIFY(subjectId > 0);
    QVERIFY(addTwoFamilies(subjectId));

    int newCount = 0;
    domain::ClassificationResult result;
    const domain::AppError err = m_service->detect(subjectId, sensitiveOptions(), &result, &newCount);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(result.considered, 6);
    QCOMPARE(result.clusters.size(), 2);
    QVERIFY2(!result.suggestions.isEmpty(), "应产出类别建议");
    QCOMPARE(newCount, result.suggestions.size());

    for (const domain::ClassificationSuggestion &item : result.suggestions)
    {
        QVERIFY(item.id > 0);
        QVERIFY(item.suggestedParentId > 0);
        QVERIFY(item.knowledgeId != item.suggestedParentId);
        QVERIFY2(item.confidence >= sensitiveOptions().minConfidence && item.confidence <= 1.0,
                 qPrintable(QStringLiteral("confidence=%1").arg(item.confidence)));
        QVERIFY2(item.evidence.contains(QStringLiteral("共有术语")), qPrintable(item.evidence));
        QVERIFY2(item.reason.contains(QStringLiteral("centroid=")), qPrintable(item.reason));
        QCOMPARE(item.status, domain::ClassificationStatus::Suggested);
        QVERIFY(!item.knowledgeName.isEmpty());
        QVERIFY(!item.parentName.isEmpty());
    }

    // 落库可查，且重复检测不会产生重复行（UNIQUE(subject_id,knowledge_id)）。
    QList<domain::ClassificationSuggestion> listed;
    QVERIFY(m_service->list(subjectId, -1, &listed).isOk());
    QCOMPARE(listed.size(), result.suggestions.size());

    domain::ClassificationResult again;
    QVERIFY(m_service->detect(subjectId, sensitiveOptions(), &again, &newCount).isOk());
    QCOMPARE(newCount, 0); // 全部是已有 suggested，只更新不新增
    QList<domain::ClassificationSuggestion> listedAgain;
    QVERIFY(m_service->list(subjectId, -1, &listedAgain).isOk());
    QCOMPARE(listedAgain.size(), listed.size());
}

void TestClassification::confirmedSuggestionIsProtected()
{
    const qint64 subjectId = newSubject(QStringLiteral("分类-确认保护"));
    QVERIFY(subjectId > 0);
    QVERIFY(addTwoFamilies(subjectId));

    domain::ClassificationResult result;
    QVERIFY(m_service->detect(subjectId, sensitiveOptions(), &result).isOk());
    QVERIFY(!result.suggestions.isEmpty());

    const domain::ClassificationSuggestion target = result.suggestions.first();
    QVERIFY(m_service->accept(target.id).isOk());
    QCOMPARE(parentOf(target.knowledgeId), target.suggestedParentId);
    QCOMPARE(statusOf(target.id), QStringLiteral("confirmed"));

    // 重跑：confirmed 行不得被改写（confidence/父节点都不变）。
    domain::ClassificationResult again;
    QVERIFY(m_service->detect(subjectId, sensitiveOptions(), &again).isOk());
    QCOMPARE(parentOf(target.knowledgeId), target.suggestedParentId);
    QCOMPARE(statusOf(target.id), QStringLiteral("confirmed"));

    // 再次 accept 是幂等的，不报错也不改动树。
    QVERIFY(m_service->accept(target.id).isOk());
    QCOMPARE(parentOf(target.knowledgeId), target.suggestedParentId);
    QVERIFY2(again.notes.join(QLatin1Char(';')).contains(QStringLiteral("未改写")),
             qPrintable(again.notes.join(QLatin1Char(';'))));
}

void TestClassification::rejectedSuggestionIsNotSuggestedAgain()
{
    const qint64 subjectId = newSubject(QStringLiteral("分类-排除保护"));
    QVERIFY(subjectId > 0);
    QVERIFY(addTwoFamilies(subjectId));

    domain::ClassificationResult result;
    QVERIFY(m_service->detect(subjectId, sensitiveOptions(), &result).isOk());
    QVERIFY(!result.suggestions.isEmpty());

    const domain::ClassificationSuggestion target = result.suggestions.first();
    QVERIFY(m_service->reject(target.id).isOk());
    QCOMPARE(statusOf(target.id), QStringLiteral("rejected"));
    QCOMPARE(parentOf(target.knowledgeId), qint64(0)); // 排除不动知识树

    domain::ClassificationResult again;
    QVERIFY(m_service->detect(subjectId, sensitiveOptions(), &again).isOk());
    QCOMPARE(statusOf(target.id), QStringLiteral("rejected"));
    for (const domain::ClassificationSuggestion &item : again.suggestions)
        QVERIFY2(item.knowledgeId != target.knowledgeId, "被排除的建议不得再次出现");

    // 排除后不能再确认
    const domain::AppError err = m_service->accept(target.id);
    QVERIFY(!err.isOk());
    QCOMPARE(err.code(), domain::ErrorCode::InvalidArgument);
}

void TestClassification::smallSampleDegradesWithExplicitNote()
{
    const qint64 subjectId = newSubject(QStringLiteral("分类-小样本"));
    QVERIFY(subjectId > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("卷积神经网络"),
                    QStringLiteral("卷积神经网络 卷积核 池化")) > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("数据库索引"),
                    QStringLiteral("数据库 索引 查询优化")) > 0);

    domain::ClassificationResult result;
    QVERIFY(m_service->detect(subjectId, sensitiveOptions(), &result).isOk());
    QCOMPARE(result.considered, 2);
    QVERIFY(result.suggestions.isEmpty());
    QVERIFY2(!result.notes.isEmpty(), "降级必须说明原因");
    QVERIFY2(result.notes.join(QLatin1Char(';')).contains(QStringLiteral("样本不足")),
             qPrintable(result.notes.join(QLatin1Char(';'))));
    QVERIFY(result.clusters.isEmpty());
}

void TestClassification::sparseDocumentsAreSkippedAndExplained()
{
    const qint64 subjectId = newSubject(QStringLiteral("分类-稀疏"));
    QVERIFY(subjectId > 0);
    // 名称是停用词/单字，没有可用的文本特征。
    QVERIFY(addNode(subjectId, QStringLiteral("的"), QString()) > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("了"), QString()) > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("和"), QString()) > 0);

    domain::ClassificationResult result;
    QVERIFY(m_service->detect(subjectId, sensitiveOptions(), &result).isOk());
    QCOMPARE(result.skippedSparse, 3);
    QVERIFY(result.suggestions.isEmpty());
    const QString notes = result.notes.join(QLatin1Char(';'));
    QVERIFY2(notes.contains(QStringLiteral("有效文本特征不足")), qPrintable(notes));
}

void TestClassification::userClassifiedNodesAreNotReclassified()
{
    const qint64 subjectId = newSubject(QStringLiteral("分类-人工归类"));
    QVERIFY(subjectId > 0);

    // 用户手工建立的父子：父 + 已归类子节点 → 子节点不参与自动分类。
    const qint64 manualParent = addManualNode(subjectId, QStringLiteral("深度学习"),
                                              QStringLiteral("深度学习 神经网络 训练"));
    QVERIFY(manualParent > 0);
    const qint64 manualChild = addManualNode(
        subjectId, QStringLiteral("卷积网络笔记"),
        QStringLiteral("卷积 池化 特征图 反向传播"), manualParent);
    QVERIFY(manualChild > 0);

    QVERIFY(addNode(subjectId, QStringLiteral("卷积神经网络"),
                    QStringLiteral("卷积神经网络 卷积核 池化 特征图 反向传播 梯度")) > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("池化层"),
                    QStringLiteral("池化 卷积 特征图 下采样 卷积神经网络")) > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("反向传播"),
                    QStringLiteral("反向传播 梯度 卷积神经网络 参数更新 损失函数")) > 0);

    domain::ClassificationResult result;
    QVERIFY(m_service->detect(subjectId, sensitiveOptions(), &result).isOk());
    QCOMPARE(result.skippedProtected, 1); // 只有「卷积网络笔记」被保护
    QCOMPARE(parentOf(manualChild), manualParent); // 人工父节点未被改动
    for (const domain::ClassificationSuggestion &item : result.suggestions)
        QVERIFY(item.knowledgeId != manualChild);
}

void TestClassification::acceptRollsBackWhenParentCycleDetected()
{
    const qint64 subjectId = newSubject(QStringLiteral("分类-环检测"));
    QVERIFY(subjectId > 0);
    QVERIFY(addTwoFamilies(subjectId));

    domain::ClassificationResult result;
    QVERIFY(m_service->detect(subjectId, sensitiveOptions(), &result).isOk());
    QVERIFY(!result.suggestions.isEmpty());

    // 人为制造环：把「建议父节点」挂到「成员」之下，再确认成员→父节点。
    const domain::ClassificationSuggestion target = result.suggestions.first();
    QVERIFY(target.suggestedParentId != target.knowledgeId);
    QVERIFY(m_knowledge->setParent(target.suggestedParentId, target.knowledgeId).isOk());

    const domain::AppError err = m_service->accept(target.id);
    QVERIFY2(!err.isOk(), "成环的确认必须被拒绝");
    QCOMPARE(err.code(), domain::ErrorCode::InvalidArgument);
    // 事务回滚：成员父节点未被改动，建议仍待确认。
    QCOMPARE(parentOf(target.knowledgeId), qint64(0));
    QCOMPARE(statusOf(target.id), QStringLiteral("suggested"));
}

void TestClassification::reviewMissingSuggestionReturnsNotFound()
{
    QCOMPARE(m_service->accept(999999).code(), domain::ErrorCode::NotFound);
    QCOMPARE(m_service->reject(999999).code(), domain::ErrorCode::NotFound);
}

QTEST_MAIN(TestClassification)
#include "test_classification.moc"
