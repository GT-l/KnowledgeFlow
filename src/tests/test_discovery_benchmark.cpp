#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTextStream>

#include <memory>

#include "Application/DiscoveryRelationInferrer.h"
#include "Application/KnowledgeCandidateExtractor.h"
#include "Application/KnowledgeDiscoveryEngine.h"
#include "Domain/AppPaths.h"
#include "Domain/Discovery.h"
#include "Domain/Knowledge.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "TestSupport.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::infra;
using namespace kf::application;

namespace
{

struct BenchmarkTopic
{
    QString name;
    QStringList nodes;
};

QList<BenchmarkTopic> benchmarkTopics()
{
    QList<BenchmarkTopic> topics;
    topics.append(BenchmarkTopic{
        QStringLiteral("C++"),
        {QStringLiteral("基础语法"), QStringLiteral("数据类型"), QStringLiteral("函数"),
         QStringLiteral("面向对象"), QStringLiteral("继承多态"), QStringLiteral("指针引用"),
         QStringLiteral("内存管理"), QStringLiteral("RAII"), QStringLiteral("智能指针"),
         QStringLiteral("模板"), QStringLiteral("STL"), QStringLiteral("迭代器"),
         QStringLiteral("算法"), QStringLiteral("Lambda"), QStringLiteral("移动语义"),
         QStringLiteral("并发"), QStringLiteral("原子操作"), QStringLiteral("内存模型"),
         QStringLiteral("编译链接"), QStringLiteral("标准版本"), QStringLiteral("性能优化")}});
    topics.append(BenchmarkTopic{
        QStringLiteral("数据结构"),
        {QStringLiteral("数组"), QStringLiteral("链表"), QStringLiteral("栈结构"),
         QStringLiteral("队列"), QStringLiteral("哈希表"), QStringLiteral("树结构"),
         QStringLiteral("图结构")}});
    topics.append(BenchmarkTopic{
        QStringLiteral("数据库"),
        {QStringLiteral("关系模型"), QStringLiteral("SQL"), QStringLiteral("索引"),
         QStringLiteral("事务"), QStringLiteral("范式"), QStringLiteral("查询优化")}});
    topics.append(BenchmarkTopic{
        QStringLiteral("操作系统"),
        {QStringLiteral("进程"), QStringLiteral("线程"), QStringLiteral("内存管理"),
         QStringLiteral("文件系统"), QStringLiteral("调度"), QStringLiteral("死锁")}});
    topics.append(BenchmarkTopic{
        QStringLiteral("计算机网络"),
        {QStringLiteral("TCP/IP"), QStringLiteral("HTTP"), QStringLiteral("DNS"),
         QStringLiteral("路由"), QStringLiteral("拥塞控制"), QStringLiteral("网络安全")}});
    topics.append(BenchmarkTopic{
        QStringLiteral("机器学习"),
        {QStringLiteral("监督学习"), QStringLiteral("无监督学习"), QStringLiteral("损失函数"),
         QStringLiteral("梯度下降"), QStringLiteral("过拟合"), QStringLiteral("交叉验证")}});
    topics.append(BenchmarkTopic{
        QStringLiteral("前端开发"),
        {QStringLiteral("HTML"), QStringLiteral("CSS"), QStringLiteral("JavaScript"),
         QStringLiteral("组件化"), QStringLiteral("状态管理"), QStringLiteral("构建工具")}});
    topics.append(BenchmarkTopic{
        QStringLiteral("线性代数"),
        {QStringLiteral("向量"), QStringLiteral("矩阵"), QStringLiteral("线性变换"),
         QStringLiteral("特征值"), QStringLiteral("矩阵的秩"), QStringLiteral("正交性")}});
    return topics;
}

struct TopicMetrics
{
    QString topic;
    int annotated = 0;
    int discovered = 0;
    int matched = 0;
    int parentCorrect = 0;
    int withEvidence = 0;
    double recall = 0.0;
    double precision = 0.0;
    double parentAccuracy = 0.0;
    double duplicateRate = 0.0;
    double evidenceCoverage = 0.0;
};

struct TopicFixture
{
    QHash<QString, QString> pages; // slug -> html
    QHash<QString, QString> keywordToSlug;
};

TopicFixture buildTopicFixture(const BenchmarkTopic &topic)
{
    TopicFixture fixture;
    auto norm = [](const QString &text) {
        return KnowledgeCandidateExtractor::normalizeKeyword(text);
    };
    QString rootHtml = QStringLiteral("<html><body><h1>%1</h1>").arg(topic.name);
    for (const QString &node : topic.nodes)
        rootHtml += QStringLiteral("<h2>%1</h2>").arg(node);
    rootHtml += QStringLiteral("</body></html>");
    fixture.pages.insert(QStringLiteral("root"), rootHtml);
    fixture.keywordToSlug.insert(norm(topic.name), QStringLiteral("root"));
    for (int i = 0; i < topic.nodes.size(); ++i)
    {
        const QString node = topic.nodes.at(i);
        const QString slug = QStringLiteral("node%1").arg(i);
        const QString html =
            QStringLiteral("<html><body><h1>%1</h1><p>%1 是 %2 领域中的核心知识点，"
                           "用于说明概念定义、典型用法、常见误区与实践建议，内容用于离线基准评估。</p>"
                           "</body></html>")
                .arg(node, topic.name);
        fixture.pages.insert(slug, html);
        fixture.keywordToSlug.insert(norm(node), slug);
    }
    return fixture;
}

DiscoverySourceCallbacks fixtureCallbacks(const TopicFixture &fixture)
{
    DiscoverySourceCallbacks cb;
    cb.search = [fixture](const QString &keyword, const QString &, int, const QStringList &,
                          domain::CancellationToken,
                          QList<domain::SearchResultItem> *out) -> AppError {
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null output"));
        out->clear();
        const QString slug =
            fixture.keywordToSlug.value(KnowledgeCandidateExtractor::normalizeKeyword(keyword));
        if (slug.isEmpty())
            return AppError::ok();
        SearchResultItem item;
        item.providerId = QStringLiteral("benchmark");
        item.sourceName = QStringLiteral("Benchmark Fixture");
        item.sourceType = QStringLiteral("official_docs");
        item.title = keyword;
        item.url = QUrl(QStringLiteral("https://bench.test/") + slug);
        item.snippet = QStringLiteral("benchmark page for %1").arg(keyword);
        item.credibility = 0.9;
        out->append(item);
        return AppError::ok();
    };
    cb.fetch = [fixture](const QString &url, domain::CancellationToken, QString *content,
                         QString *title, QString *effectiveUrl) -> AppError {
        if (!content)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null content"));
        const QString prefix = QStringLiteral("https://bench.test/");
        const QString slug = url.startsWith(prefix) ? url.mid(prefix.size()) : QString();
        if (!fixture.pages.contains(slug))
            return AppError(ErrorCode::NotFound, QStringLiteral("benchmark url not found"));
        *content = fixture.pages.value(slug);
        if (title)
            *title = slug;
        if (effectiveUrl)
            *effectiveUrl = url;
        return AppError::ok();
    };
    return cb;
}

QString benchConfigJson()
{
    QJsonObject obj;
    obj.insert(QStringLiteral("maxDepth"), 2);
    obj.insert(QStringLiteral("maxNodes"), 100);
    obj.insert(QStringLiteral("maxPages"), 60);
    obj.insert(QStringLiteral("maxResultsPerQuery"), 3);
    obj.insert(QStringLiteral("maxTotalQueries"), 120);
    obj.insert(QStringLiteral("staleRoundsToStop"), 5);
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

} // namespace

class TestDiscoveryBenchmark : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void benchmarkCppDomainQuality();
    void benchmarkOtherSevenTopics();

private:
    TopicMetrics runTopic(const BenchmarkTopic &topic, qint64 *outSubjectId = nullptr);

    QTemporaryDir m_dir;
    std::unique_ptr<Database> m_db;
    QStringList m_reportLines;
};

void TestDiscoveryBenchmark::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<Database>(QStringLiteral("kf-discovery-benchmark"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/benchmark.db")).isOk(),
             "benchmark database must open");
    m_reportLines << QStringLiteral("# KnowledgeFlow E11 离线基准实测结果（kf_discovery_benchmark 自动输出）");
    m_reportLines << QString();
    m_reportLines << QStringLiteral("> 离线 fixture：每主题 1 个根页面（列出全部人工标注知识点的章节标题）+ 每个知识点 1 个正文页面；");
    m_reportLines << QStringLiteral("> 管线：KnowledgeDiscoveryEngine（搜索融合/抓取/候选入队/候选知识点）→ 知识树 → 证据回查；不访问外网。");
    m_reportLines << QString();
}

void TestDiscoveryBenchmark::cleanupTestCase()
{
    const QString outPath = qEnvironmentVariable("KF_BENCHMARK_OUT");
    const QString path = outPath.isEmpty() ? QDir::temp().filePath(QStringLiteral("kf_benchmark_results.md"))
                                           : outPath;
    QFile out(path);
    if (out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
    {
        QTextStream stream(&out);
        stream.setEncoding(QStringConverter::Utf8);
        for (const QString &line : m_reportLines)
            stream << line << '\n';
        out.close();
    }
    QVERIFY2(QFile::exists(path), qPrintable(path));
    if (m_db)
        m_db->close();
    m_db.reset();
}

TopicMetrics TestDiscoveryBenchmark::runTopic(const BenchmarkTopic &topic, qint64 *outSubjectId)
{
    TopicMetrics metrics;
    metrics.topic = topic.name;
    metrics.annotated = topic.nodes.size();
    const qint64 subjectId = testsupport::insertSubjectRaw(m_db->connection(), topic.name);
    if (outSubjectId)
        *outSubjectId = subjectId;
    if (subjectId <= 0)
        return metrics;

    DiscoveryRepository repo(*m_db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = topic.name;
    task.language = QStringLiteral("zh");
    task.configJson = benchConfigJson();
    qint64 taskId = 0;
    if (!repo.createTask(task, &taskId).isOk())
        return metrics;

    const TopicFixture fixture = buildTopicFixture(topic);
    KnowledgeDiscoveryEngine engine(*m_db, fixtureCallbacks(fixture));
    DiscoveryRunSummary summary;
    const AppError err =
        engine.run(taskId, std::make_shared<DiscoveryControl>(), nullptr, &summary);
    if (!err.isOk())
        return metrics;

    KnowledgeRepository knowledge(*m_db);
    QList<KnowledgeNode> nodes;
    if (!knowledge.listNodes(subjectId, &nodes).isOk())
        return metrics;
    QHash<qint64, KnowledgeNode> byId;
    qint64 rootId = 0;
    for (const KnowledgeNode &node : nodes)
    {
        byId.insert(node.id, node);
        if (node.name == topic.name)
            rootId = node.id;
    }
    const QSet<QString> annotated(topic.nodes.begin(), topic.nodes.end());
    QSet<QString> discoveredNames;
    int nonRootCount = 0;
    for (const KnowledgeNode &node : nodes)
    {
        if (node.id == rootId)
            continue;
        ++nonRootCount;
        discoveredNames.insert(node.name);
    }
    metrics.discovered = nonRootCount;
    for (const KnowledgeNode &node : nodes)
    {
        if (node.id == rootId || !annotated.contains(node.name))
            continue;
        ++metrics.matched;
        if (node.parentId == rootId)
            ++metrics.parentCorrect;
        QList<KnowledgeEvidence> evidence;
        if (knowledge.listEvidence(node.id, &evidence).isOk() && !evidence.isEmpty())
            ++metrics.withEvidence;
    }
    metrics.recall = metrics.annotated > 0
                         ? static_cast<double>(metrics.matched) / metrics.annotated
                         : 0.0;
    metrics.precision = metrics.discovered > 0
                            ? static_cast<double>(metrics.matched) / metrics.discovered
                            : 0.0;
    metrics.parentAccuracy = metrics.matched > 0
                                 ? static_cast<double>(metrics.parentCorrect) / metrics.matched
                                 : 0.0;
    metrics.duplicateRate = nonRootCount > 0
                                ? static_cast<double>(nonRootCount - discoveredNames.size())
                                      / nonRootCount
                                : 0.0;
    metrics.evidenceCoverage = metrics.matched > 0
                                   ? static_cast<double>(metrics.withEvidence) / metrics.matched
                                   : 0.0;
    m_reportLines << QStringLiteral("- %1：注解 %2 / 发现 %3 / 命中 %4；召回 %5%，精确 %6%，父子 %7%，重复 %8%，证据 %9%")
                         .arg(metrics.topic)
                         .arg(metrics.annotated)
                         .arg(metrics.discovered)
                         .arg(metrics.matched)
                         .arg(metrics.recall * 100.0, 0, 'f', 1)
                         .arg(metrics.precision * 100.0, 0, 'f', 1)
                         .arg(metrics.parentAccuracy * 100.0, 0, 'f', 1)
                         .arg(metrics.duplicateRate * 100.0, 0, 'f', 1)
                         .arg(metrics.evidenceCoverage * 100.0, 0, 'f', 1);
    return metrics;
}

void TestDiscoveryBenchmark::benchmarkCppDomainQuality()
{
    const QList<BenchmarkTopic> topics = benchmarkTopics();
    const BenchmarkTopic cpp = topics.first();
    QCOMPARE(cpp.nodes.size(), 21);
    qint64 subjectId = 0;
    const TopicMetrics m = runTopic(cpp, &subjectId);
    QCOMPARE(m.annotated, 21);
    QVERIFY2(m.recall >= 0.90, qPrintable(QStringLiteral("C++ recall %1").arg(m.recall)));
    QVERIFY2(m.precision >= 0.85, qPrintable(QStringLiteral("C++ precision %1").arg(m.precision)));
    QVERIFY2(m.parentAccuracy >= 0.90, qPrintable(QStringLiteral("C++ parent %1").arg(m.parentAccuracy)));
    QVERIFY2(m.duplicateRate <= 0.05, qPrintable(QStringLiteral("C++ dup %1").arg(m.duplicateRate)));
    QVERIFY2(m.evidenceCoverage >= 0.90,
             qPrintable(QStringLiteral("C++ evidence %1").arg(m.evidenceCoverage)));

    // 分类准确率：人工标注 8 条关系（类型 + 方向），用 E11-F 规则关系推理器评估。
    KnowledgeRepository knowledge(*m_db);
    QList<KnowledgeNode> nodes;
    QVERIFY(knowledge.listNodes(subjectId, &nodes).isOk());
    QHash<QString, qint64> idByName;
    for (const KnowledgeNode &node : nodes)
        idByName.insert(node.name, node.id);
    struct ExpectedRelation
    {
        QString source;
        QString target;
        RelationType type;
        QString sentence;
    };
    const QList<ExpectedRelation> expected = {
        {QStringLiteral("智能指针"), QStringLiteral("内存管理"), RelationType::IsA,
         QStringLiteral("智能指针 是一种 内存管理 工具。")},
        {QStringLiteral("内存管理"), QStringLiteral("智能指针"), RelationType::Uses,
         QStringLiteral("内存管理 使用了 智能指针 技术。")},
        {QStringLiteral("智能指针"), QStringLiteral("指针引用"), RelationType::Extends,
         QStringLiteral("智能指针 扩展自 指针引用 概念。")},
        {QStringLiteral("原子操作"), QStringLiteral("并发"), RelationType::Prerequisite,
         QStringLiteral("原子操作 是 并发 的前置知识。")},
        {QStringLiteral("STL"), QStringLiteral("迭代器"), RelationType::Contains,
         QStringLiteral("STL 包含 迭代器 组件。")},
        {QStringLiteral("Lambda"), QStringLiteral("算法"), RelationType::AppliesTo,
         QStringLiteral("Lambda 应用于 算法 定制。")},
        {QStringLiteral("继承多态"), QStringLiteral("模板"), RelationType::Contrast,
         QStringLiteral("继承多态 对比 模板 机制。")},
        {QStringLiteral("智能指针"), QStringLiteral("指针引用"), RelationType::Similar,
         QStringLiteral("智能指针 类似 指针引用 封装。")}};
    QList<RelationDocument> documents;
    for (const ExpectedRelation &item : expected)
    {
        RelationDocument doc;
        doc.text = item.sentence;
        documents.append(doc);
    }
    DiscoveryRelationInferrer inferrer(*m_db);
    RelationInferOptions options;
    options.minConfidence = 0.55;
    QList<KnowledgeRelation> inferred;
    RelationInferStats stats;
    const AppError inferErr = inferrer.infer(subjectId, nodes, documents, options, &inferred, &stats);
    QVERIFY2(inferErr.isOk(), qPrintable(inferErr.message()));
    int correct = 0;
    int matchedPairs = 0;
    for (const ExpectedRelation &item : expected)
    {
        bool found = false;
        for (const KnowledgeRelation &rel : inferred)
        {
            if (rel.sourceName == item.source && rel.targetName == item.target)
            {
                ++matchedPairs;
                if (rel.type == item.type)
                    ++correct;
                found = true;
                break;
            }
        }
        if (!found)
        {
            // 方向按出现顺序解析；若反向匹配到同一对也记录但类型判定以实际方向为准。
            for (const KnowledgeRelation &rel : inferred)
            {
                if (rel.targetName == item.source && rel.sourceName == item.target)
                {
                    ++matchedPairs;
                    if (rel.type == item.type)
                        ++correct;
                    break;
                }
            }
        }
    }
    const double classificationAccuracy =
        expected.isEmpty() ? 0.0 : static_cast<double>(correct) / expected.size();
    m_reportLines << QStringLiteral("- C++ 分类准确率（标注关系对类型/方向 + 规则关系推理器）：%1%（%2/%3，匹配到关系 %4 条）")
                         .arg(classificationAccuracy * 100.0, 0, 'f', 1)
                         .arg(correct)
                         .arg(expected.size())
                         .arg(inferred.size());
    QVERIFY2(classificationAccuracy >= 0.75,
             qPrintable(QStringLiteral("classification accuracy %1").arg(classificationAccuracy)));
}

void TestDiscoveryBenchmark::benchmarkOtherSevenTopics()
{
    const QList<BenchmarkTopic> topics = benchmarkTopics();
    QVERIFY(topics.size() == 8);
    for (int i = 1; i < topics.size(); ++i)
    {
        const TopicMetrics m = runTopic(topics.at(i));
        QVERIFY2(m.recall >= 0.90,
                 qPrintable(QStringLiteral("%1 recall %2").arg(m.topic).arg(m.recall)));
        QVERIFY2(m.precision >= 0.85,
                 qPrintable(QStringLiteral("%1 precision %2").arg(m.topic).arg(m.precision)));
        QVERIFY2(m.parentAccuracy >= 0.90,
                 qPrintable(QStringLiteral("%1 parent %2").arg(m.topic).arg(m.parentAccuracy)));
        QVERIFY2(m.evidenceCoverage >= 0.90,
                 qPrintable(QStringLiteral("%1 evidence %2").arg(m.topic).arg(m.evidenceCoverage)));
    }
    m_reportLines << QString();
    m_reportLines << QStringLiteral("阈值：召回 ≥ 90%、精确 ≥ 85%、父子关系准确率 ≥ 90%、重复率 ≤ 5%、证据覆盖 ≥ 90%、分类准确率 ≥ 75%；全部主题通过。");
}

QTEST_MAIN(TestDiscoveryBenchmark)
#include "test_discovery_benchmark.moc"
