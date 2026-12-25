#include <QtTest/QtTest>

#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <memory>

#include "Application/DiscoveryControl.h"
#include "Application/KnowledgeCandidateExtractor.h"
#include "Application/KnowledgeCardBuilder.h"
#include "Application/KnowledgeDiscoveryEngine.h"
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

QString pageUrl(const QString &slug)
{
    return QStringLiteral("https://docs.test/") + slug;
}

/// 归一关键词 → fixture 页面 slug（避免非 ASCII 与下划线在 URL 中的编码差异）。
QString slugFor(const QString &keyword)
{
    const QString norm = KnowledgeCandidateExtractor::normalizeKeyword(keyword);
    if (norm == QStringLiteral("c++"))
        return QStringLiteral("cpp");
    if (norm == QStringLiteral("内存管理"))
        return QStringLiteral("memory");
    if (norm == QStringLiteral("智能指针"))
        return QStringLiteral("smart");
    if (norm == KnowledgeCandidateExtractor::normalizeKeyword(QStringLiteral("shared_ptr")))
        return QStringLiteral("shared");
    if (norm == QStringLiteral("引用计数"))
        return QStringLiteral("refcount");
    return QString();
}

DiscoverySourceCallbacks makeCallbacks(const QHash<QString, QString> &pages)
{
    DiscoverySourceCallbacks cb;
    cb.search = [pages](const QString &keyword, const QString &language, int maxResults,
                        const QStringList &providers, domain::CancellationToken token,
                        QList<domain::SearchResultItem> *out) -> domain::AppError {
        Q_UNUSED(language);
        Q_UNUSED(providers);
        Q_UNUSED(token);
        if (!out)
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("null search output"));
        out->clear();
        const QString slug = slugFor(keyword);
        if (slug.isEmpty() || !pages.contains(slug))
            return domain::AppError::ok();
        domain::SearchResultItem item;
        item.providerId = QStringLiteral("fixture");
        item.sourceName = QStringLiteral("Fixture Docs");
        item.sourceType = QStringLiteral("official_docs");
        item.title = keyword;
        item.url = QUrl(pageUrl(slug));
        item.snippet = QStringLiteral("fixture page for %1").arg(keyword);
        item.credibility = 0.9;
        out->append(item);
        if (out->size() >= maxResults)
            return domain::AppError::ok();
        return domain::AppError::ok();
    };
    cb.fetch = [pages](const QString &url, domain::CancellationToken token, QString *content,
                       QString *title, QString *effectiveUrl) -> domain::AppError {
        Q_UNUSED(token);
        if (!content)
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("null fetch content"));
        const QString prefix = QStringLiteral("https://docs.test/");
        const QString key = url.startsWith(prefix) ? url.mid(prefix.size()) : QString();
        if (key.isEmpty() || !pages.contains(key))
            return domain::AppError(domain::ErrorCode::NotFound,
                                    QStringLiteral("fixture url not found: %1").arg(url));
        *content = pages.value(key);
        if (title)
            *title = key;
        if (effectiveUrl)
            *effectiveUrl = url;
        return domain::AppError::ok();
    };
    return cb;
}

QHash<QString, QString> fixturePages()
{
    QHash<QString, QString> pages;
    pages.insert(QStringLiteral("cpp"),
                 QStringLiteral("<html><body><h1>C++</h1><h2>历史</h2><h2>概述</h2>"
                                "<h2>内存管理</h2><h2>参见</h2></body></html>"));
    pages.insert(QStringLiteral("memory"),
                 QStringLiteral("<html><body><h1>内存管理</h1><h2>智能指针</h2>"
                                "<h2>参考文献</h2></body></html>"));
    pages.insert(QStringLiteral("smart"),
                 QStringLiteral("<html><body><h1>智能指针</h1><h2>shared_ptr</h2>"
                                "</body></html>"));
    pages.insert(QStringLiteral("shared"),
                 QStringLiteral("<html><body><h1>shared_ptr</h1><h2>引用计数</h2>"
                                "</body></html>"));
    pages.insert(QStringLiteral("refcount"),
                 QStringLiteral("<html><body><h1>引用计数</h1><p>引用计数是一种内存管理技术。</p>"
                                "</body></html>"));
    return pages;
}

QString configJson(int maxDepth, int maxNodes = 50, int maxPages = 20, int maxTotalQueries = 50,
                   int staleRounds = 5)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("maxDepth"), maxDepth);
    obj.insert(QStringLiteral("maxNodes"), maxNodes);
    obj.insert(QStringLiteral("maxPages"), maxPages);
    obj.insert(QStringLiteral("maxResultsPerQuery"), 5);
    obj.insert(QStringLiteral("maxTotalQueries"), maxTotalQueries);
    obj.insert(QStringLiteral("staleRoundsToStop"), staleRounds);
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

DiscoveryNodeRecord findNodeByKeyword(DiscoveryRepository &repo, qint64 taskId,
                                      const QString &keyword)
{
    QList<DiscoveryNodeRecord> nodes;
    repo.listNodes(taskId, -1, 200, &nodes);
    const QString norm = KnowledgeCandidateExtractor::normalizeKeyword(keyword);
    for (const DiscoveryNodeRecord &n : nodes)
    {
        if (n.normalizedKeyword == norm)
            return n;
    }
    return DiscoveryNodeRecord();
}

} // namespace

class TestDiscoveryEngine : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void extractorFiltersTemplateTitlesAndExtractsStructure();
    void extractorCapturesSectionBodyAsEvidence();
    void engineBuildsLayeredDiscoveryTreeWithParents();
    void engineRerunIsIdempotent();
    void engineProtectsUserConfirmedAndAdjustedNodes();
    void engineStopsAtMaxDepth();
    void engineStopsAtMaxNodesQueriesPagesAndStaleRounds();
    void engineCancelKeepsResultsAndResumeContinues();
    void engineEmitsMonotonicProgress();
    void engineExpandsSingleNodeWithoutDuplicates();
    void engineWorksOfflineAndValidatesArguments();
    void engineFillsVerifiableBodyForDiscoveredNodes();

private:
    QString dbPath() const { return m_dir->path() + QStringLiteral("/engine.db"); }
    qint64 seedSubject(const QString &name);
    qint64 seedTask(qint64 subjectId, const QString &topic, const QString &config);

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Database> m_db;
    qint64 m_subjectId = 0;
};

void TestDiscoveryEngine::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    m_db = std::make_unique<Database>(QStringLiteral("kf-engine-test"));
    QVERIFY2(m_db->open(dbPath()).isOk(), "open engine db");
    m_subjectId = seedSubject(QStringLiteral("C++ 学习"));
    QVERIFY(m_subjectId > 0);
}

void TestDiscoveryEngine::cleanup()
{
    if (m_db)
        m_db->close();
    m_db.reset();
    m_dir.reset();
}

qint64 TestDiscoveryEngine::seedSubject(const QString &name)
{
    return testsupport::insertSubjectRaw(m_db->connection(), name);
}

qint64 TestDiscoveryEngine::seedTask(qint64 subjectId, const QString &topic,
                                     const QString &config)
{
    DiscoveryRepository repo(*m_db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = topic;
    task.language = QStringLiteral("zh");
    task.configJson = config;
    qint64 id = 0;
    const AppError err = repo.createTask(task, &id);
    Q_ASSERT(err.isOk());
    return id;
}

void TestDiscoveryEngine::extractorCapturesSectionBodyAsEvidence()
{
    const QString html = QStringLiteral(
        "<html><body>"
        "<h2>智能指针</h2>"
        "<p>智能指针是一种利用对象作用域自动管理动态内存的 C++ 类模板，是 RAII 原则的典型应用。</p>"
        "<p>它通过析构函数在离开作用域时自动释放所指向的对象，从而避免手动 delete 造成的内存泄漏；"
        "std::shared_ptr 使用控制块维护强引用计数，计数归零时才销毁托管对象。</p>"
        "<h2>循环引用</h2>"
        "<p>当两个对象互相持有 shared_ptr 时引用计数永远不归零，会造成内存泄漏，需要改用 weak_ptr。</p>"
        "</body></html>");
    QList<DiscoveredCandidate> out;
    CandidateExtractionOptions options;
    QVERIFY(KnowledgeCandidateExtractor::extract(
                html, QStringLiteral("https://docs.test/smartptr"), QStringLiteral("C++"),
                options, &out).isOk());
    const auto it = std::find_if(out.begin(), out.end(), [](const DiscoveredCandidate &c) {
        return c.keyword == QStringLiteral("智能指针");
    });
    QVERIFY(it != out.end());
    QVERIFY2(it->evidenceText.size() > 80,
             qPrintable(QStringLiteral("证据不能只保留关键词名：%1").arg(it->evidenceText)));
    QVERIFY(it->evidenceText.contains(QStringLiteral("自动管理动态内存")));
    QVERIFY(it->evidenceText.contains(QStringLiteral("控制块维护强引用计数")));

    // 抽取候选经 makeNodeCandidate 后应立即形成完整知识卡正文而非关键词复述。
    KnowledgeCardInput input;
    input.title = it->keyword;
    input.passages.append(it->evidenceText);
    const domain::KnowledgeCard card = KnowledgeCardBuilder::build(input);
    QVERIFY(card.isValid());
    QVERIFY(card.definition.contains(QStringLiteral("自动管理动态内存")));
}

void TestDiscoveryEngine::extractorFiltersTemplateTitlesAndExtractsStructure()
{
    const QString html = QStringLiteral(
        "<html><body><h1>C++</h1><h2>历史</h2><h2>内存管理</h2><h3>RAII</h3>"
        "<h2>参见</h2><a href=\"/smart\">智能指针</a><a href=\"/tpl\">点击这里</a>"
        "<a href=\"https://other.test/x\">外部链接</a><strong>引用计数</strong>"
        "<script>var x='<h2>脚本标题</h2>';</script></body></html>");
    QList<DiscoveredCandidate> out;
    CandidateExtractionOptions options;
    const AppError err = KnowledgeCandidateExtractor::extract(
        html, QStringLiteral("https://docs.test/cpp"), QStringLiteral("C++"), options, &out);
    QVERIFY(err.isOk());
    QStringList keywords;
    for (const DiscoveredCandidate &c : out)
        keywords.append(c.keyword);
    QVERIFY(keywords.contains(QStringLiteral("内存管理")));
    QVERIFY(keywords.contains(QStringLiteral("RAII")));
    QVERIFY(keywords.contains(QStringLiteral("智能指针")));
    QVERIFY(keywords.contains(QStringLiteral("引用计数")));
    QVERIFY(!keywords.contains(QStringLiteral("历史")));
    QVERIFY(!keywords.contains(QStringLiteral("参见")));
    QVERIFY(!keywords.contains(QStringLiteral("C++")));
    QVERIFY(!keywords.contains(QStringLiteral("点击这里")));
    QVERIFY(!keywords.contains(QStringLiteral("外部链接")));
    QVERIFY(!keywords.contains(QStringLiteral("脚本标题")));
    // 标题优先级高于内链/术语；内链来源仅同源。
    const DiscoveredCandidate memory = out.at(0);
    QCOMPARE(memory.keyword, QStringLiteral("内存管理"));
    QCOMPARE(memory.sourceOrigin, QStringLiteral("heading"));
    QVERIFY(KnowledgeCandidateExtractor::isTemplateSectionTitle(QStringLiteral("See also")));
    QVERIFY(KnowledgeCandidateExtractor::isTemplateSectionTitle(QStringLiteral("外部链接")));
    QVERIFY(!KnowledgeCandidateExtractor::isTemplateSectionTitle(QStringLiteral("内存管理")));

    // 纯文本/Markdown 输入：标题行成为候选，句子被过滤。
    QList<DiscoveredCandidate> textOut;
    const AppError textErr = KnowledgeCandidateExtractor::extract(
        QStringLiteral("# 智能指针\n共享所有权是一种设计。\nshared_ptr\n"),
        QString(), QStringLiteral("C++ 内存"), options, &textOut);
    QVERIFY(textErr.isOk());
    QStringList textKeywords;
    for (const DiscoveredCandidate &c : textOut)
        textKeywords.append(c.keyword);
    QVERIFY(textKeywords.contains(QStringLiteral("智能指针")));
    QVERIFY(textKeywords.contains(QStringLiteral("shared_ptr")));
    QVERIFY(!textKeywords.contains(QStringLiteral("共享所有权是一种设计。")));
}

void TestDiscoveryEngine::engineBuildsLayeredDiscoveryTreeWithParents()
{
    const QString cfg = configJson(4);
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), cfg);
    KnowledgeDiscoveryEngine engine(*m_db, makeCallbacks(fixturePages()));
    auto control = std::make_shared<DiscoveryControl>();
    DiscoveryRunSummary summary;
    const AppError err = engine.run(taskId, control, nullptr, &summary);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(summary.stopReason, DiscoveryStopReason::Completed);
    QCOMPARE(summary.nodesAdded, 4);
    QCOMPARE(summary.maxDepthReached, 4);
    QCOMPARE(summary.pagesFetched, 5);
    QCOMPARE(summary.queriesExecuted, 5);

    DiscoveryRepository repo(*m_db);
    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(taskId, -1, 200, &nodes).isOk());
    QCOMPARE(nodes.size(), 5);
    const QStringList chain = {QStringLiteral("C++"), QStringLiteral("内存管理"),
                               QStringLiteral("智能指针"), QStringLiteral("shared_ptr"),
                               QStringLiteral("引用计数")};
    qint64 parentNodeId = 0;
    for (int i = 0; i < chain.size(); ++i)
    {
        const DiscoveryNodeRecord n = findNodeByKeyword(repo, taskId, chain.at(i));
        QVERIFY2(n.id > 0, qPrintable(chain.at(i)));
        QCOMPARE(n.depth, i);
        QCOMPARE(n.parentNodeId, parentNodeId);
        QCOMPARE(n.status, DiscoveryNodeStatus::Expanded);
        QVERIFY(n.knowledgeId > 0);
        parentNodeId = n.id;
    }

    // 知识点候选树：全部 candidate/auto，父子链与发现树一致。
    KnowledgeRepository knowledge(*m_db);
    QList<KnowledgeNode> knodes;
    QVERIFY(knowledge.listNodes(m_subjectId, &knodes).isOk());
    QCOMPARE(knodes.size(), 5);
    QHash<qint64, KnowledgeNode> byId;
    for (const KnowledgeNode &n : knodes)
    {
        QCOMPARE(n.reviewStatus, KnowledgeReviewStatus::Candidate);
        QCOMPARE(n.sourceType, QStringLiteral("auto"));
        byId.insert(n.id, n);
    }
    qint64 parentKnowledge = 0;
    for (const QString &kw : chain)
    {
        const DiscoveryNodeRecord n = findNodeByKeyword(repo, taskId, kw);
        QVERIFY(byId.contains(n.knowledgeId));
        const KnowledgeNode &kn = byId.value(n.knowledgeId);
        QCOMPARE(kn.parentId, parentKnowledge);
        parentKnowledge = kn.id;
    }
    // 证据回指来源页面，缺证据节点（根）不伪造。
    QList<KnowledgeEvidence> evidence;
    QVERIFY(knowledge.listEvidence(findNodeByKeyword(repo, taskId, QStringLiteral("智能指针"))
                                       .knowledgeId,
                                   &evidence)
                .isOk());
    QVERIFY(!evidence.isEmpty());
    QVERIFY(evidence.first().evidenceText.contains(QStringLiteral("https://docs.test/")));

    // 查询与结果落库：每条结果保留来源追溯字段。
    QList<DiscoveryQueryRecord> queries;
    QVERIFY(repo.listQueries(taskId, &queries).isOk());
    QCOMPARE(queries.size(), 5);
    for (const DiscoveryQueryRecord &q : queries)
    {
        QCOMPARE(q.status, DiscoveryQueryStatus::Done);
        QCOMPARE(q.resultCount, 1);
    }
    QList<DiscoveryResultRecord> results;
    QVERIFY(repo.listResults(taskId, &results).isOk());
    QCOMPARE(results.size(), 5);
    for (const DiscoveryResultRecord &r : results)
    {
        QCOMPARE(r.provider, QStringLiteral("fixture"));
        QCOMPARE(r.sourceName, QStringLiteral("Fixture Docs"));
        QCOMPARE(r.sourceType, SourceType::OfficialDocs);
        QVERIFY(qAbs(r.credibility - 0.9) < 1e-9);
        QVERIFY(!r.normalizedUrl.isEmpty());
        QVERIFY(!r.contentHash.isEmpty());
        QVERIFY(r.collectionStatus == DiscoveryResultStatus::Fetched
                || r.collectionStatus == DiscoveryResultStatus::New);
    }

    // 运行记录与任务终态。
    DiscoveryTaskRecord task;
    QVERIFY(repo.findTask(taskId, &task).isOk());
    QCOMPARE(task.status, DiscoveryTaskStatus::Completed);
    QCOMPARE(task.stopReason, QStringLiteral("completed"));
    QCOMPARE(task.counters.totalNodes, 5);
    QCOMPARE(task.counters.expandedNodes, 5);
    QCOMPARE(task.counters.discoveredNodes, 4);
    QCOMPARE(task.counters.pagesFetched, 5);
    QList<DiscoveryRunRecord> runs;
    QVERIFY(repo.listRuns(taskId, &runs).isOk());
    QCOMPARE(runs.size(), 1);
    QCOMPARE(runs.first().status, DiscoveryRunStatus::Completed);
    QCOMPARE(runs.first().nodesAdded, 4);
}

void TestDiscoveryEngine::engineRerunIsIdempotent()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(4));
    KnowledgeDiscoveryEngine engine(*m_db, makeCallbacks(fixturePages()));
    auto control = std::make_shared<DiscoveryControl>();
    DiscoveryRunSummary first;
    QVERIFY(engine.run(taskId, control, nullptr, &first).isOk());
    QCOMPARE(first.nodesAdded, 4);
    KnowledgeRepository knowledge(*m_db);
    int knowledgeCount = 0;
    QVERIFY(knowledge.countBySubject(m_subjectId, &knowledgeCount).isOk());

    // 第二次：所有节点已 expanded → 不再扩展、不新增节点/知识点/查询。
    DiscoveryRunSummary second;
    QVERIFY(engine.run(taskId, std::make_shared<DiscoveryControl>(), nullptr, &second).isOk());
    QCOMPARE(second.stopReason, DiscoveryStopReason::Completed);
    QCOMPARE(second.nodesAdded, 0);
    QCOMPARE(second.queriesExecuted, 0);
    QCOMPARE(second.pagesFetched, 0);
    DiscoveryRepository repo(*m_db);
    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(taskId, -1, 200, &nodes).isOk());
    QCOMPARE(nodes.size(), 5);
    QList<DiscoveryNodeRecord> pending;
    QVERIFY(repo.listNodes(taskId, static_cast<int>(DiscoveryNodeStatus::Pending), 50, &pending)
                .isOk());
    QVERIFY(pending.isEmpty());
    int afterCount = 0;
    QVERIFY(knowledge.countBySubject(m_subjectId, &afterCount).isOk());
    QCOMPARE(afterCount, knowledgeCount);
    QList<DiscoveryRunRecord> runs;
    QVERIFY(repo.listRuns(taskId, &runs).isOk());
    QCOMPARE(runs.size(), 2);
    QCOMPARE(runs.at(0).runIndex, 1);
    QCOMPARE(runs.at(1).runIndex, 2);
}

void TestDiscoveryEngine::engineProtectsUserConfirmedAndAdjustedNodes()
{
    // 预置用户手动知识点：已确认的「内存管理」（用户调整到根下）与自建的「智能指针」（保持根）。
    KnowledgeRepository knowledge(*m_db);
    qint64 confirmedId = 0;
    QVERIFY(knowledge
                .createManual(m_subjectId, QStringLiteral("内存管理"), QStringLiteral("用户整理"),
                              QStringLiteral("用户内容"), &confirmedId)
                .isOk());
    QList<KnowledgeNode> before;
    QVERIFY(knowledge.listNodes(m_subjectId, &before).isOk());
    QString confirmedBefore;
    for (const KnowledgeNode &n : before)
    {
        if (n.id == confirmedId)
            confirmedBefore = n.description + QLatin1Char('|') + n.content;
    }

    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(4));
    KnowledgeDiscoveryEngine engine(*m_db, makeCallbacks(fixturePages()));
    DiscoveryRunSummary summary;
    QVERIFY(engine.run(taskId, std::make_shared<DiscoveryControl>(), nullptr, &summary).isOk());
    QCOMPARE(summary.stopReason, DiscoveryStopReason::Completed);

    DiscoveryRepository repo(*m_db);
    const DiscoveryNodeRecord memoryNode =
        findNodeByKeyword(repo, taskId, QStringLiteral("内存管理"));
    QCOMPARE(memoryNode.knowledgeId, confirmedId); // 复用用户节点而非新建
    QList<KnowledgeNode> after;
    QVERIFY(knowledge.listNodes(m_subjectId, &after).isOk());
    bool foundConfirmed = false;
    int memoryNamedCount = 0;
    for (const KnowledgeNode &n : after)
    {
        if (n.name == QStringLiteral("内存管理"))
            ++memoryNamedCount;
        if (n.id == confirmedId)
        {
            foundConfirmed = true;
            QCOMPARE(n.reviewStatus, KnowledgeReviewStatus::Confirmed);
            QCOMPARE(n.sourceType, QStringLiteral("user"));
            QCOMPARE(n.description + QLatin1Char('|') + n.content, confirmedBefore);
            QCOMPARE(n.parentId, 0); // 用户手调层级（根）不被覆盖
        }
    }
    QVERIFY(foundConfirmed);
    QCOMPARE(memoryNamedCount, 1);
    // 其余候选仍为自动候选，子节点挂在保护节点之下（parent 由发现树给出）。
    const DiscoveryNodeRecord smartNode =
        findNodeByKeyword(repo, taskId, QStringLiteral("智能指针"));
    QVERIFY(smartNode.knowledgeId > 0);
    QVERIFY(smartNode.knowledgeId != confirmedId);
    for (const KnowledgeNode &n : after)
    {
        if (n.id == smartNode.knowledgeId)
        {
            QCOMPARE(n.parentId, confirmedId);
            QCOMPARE(n.reviewStatus, KnowledgeReviewStatus::Candidate);
        }
    }
}

void TestDiscoveryEngine::engineStopsAtMaxDepth()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(1, 50, 20, 50, 10));
    KnowledgeDiscoveryEngine engine(*m_db, makeCallbacks(fixturePages()));
    DiscoveryRunSummary summary;
    QVERIFY(engine.run(taskId, std::make_shared<DiscoveryControl>(), nullptr, &summary).isOk());
    QCOMPARE(summary.stopReason, DiscoveryStopReason::MaxDepth);
    QCOMPARE(summary.maxDepthReached, 1);
    QCOMPARE(summary.nodesAdded, 1);

    DiscoveryRepository repo(*m_db);
    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(taskId, -1, 200, &nodes).isOk());
    QCOMPARE(nodes.size(), 2);
    for (const DiscoveryNodeRecord &n : nodes)
    {
        QVERIFY(n.depth <= 1);
        QCOMPARE(n.status, DiscoveryNodeStatus::Expanded);
    }
}

void TestDiscoveryEngine::engineStopsAtMaxNodesQueriesPagesAndStaleRounds()
{
    DiscoveryRepository repo(*m_db);
    KnowledgeDiscoveryEngine engine(*m_db, makeCallbacks(fixturePages()));
    auto runWith = [&](const QString &cfg) {
        const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), cfg);
        DiscoveryRunSummary summary;
        const AppError err =
            engine.run(taskId, std::make_shared<DiscoveryControl>(), nullptr, &summary);
        Q_ASSERT(err.isOk());
        return qMakePair(taskId, summary);
    };

    // maxNodes=2：根 + 1 个子节点后达到上限停止。
    const auto nodesRes = runWith(configJson(4, 2, 20, 50, 10));
    QCOMPARE(nodesRes.second.stopReason, DiscoveryStopReason::MaxNodes);
    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(nodesRes.first, -1, 200, &nodes).isOk());
    QCOMPARE(nodes.size(), 2);

    // maxTotalQueries=1：仅根查询后停止。
    const auto queryRes = runWith(configJson(4, 50, 20, 1, 10));
    QCOMPARE(queryRes.second.stopReason, DiscoveryStopReason::MaxQueries);
    QCOMPARE(queryRes.second.queriesExecuted, 1);

    // maxPages=1：仅抓取 1 页后停止。
    const auto pagesRes = runWith(configJson(4, 50, 1, 50, 10));
    QCOMPARE(pagesRes.second.stopReason, DiscoveryStopReason::MaxPages);
    QCOMPARE(pagesRes.second.pagesFetched, 1);

    // staleRoundsToStop=1：根页面无子候选（fixture 里去掉子标题）→ 连续无新增停止。
    QHash<QString, QString> stalePages;
    stalePages.insert(QStringLiteral("cpp"),
                      QStringLiteral("<html><body><h1>C++</h1><h2>历史</h2></body></html>"));
    KnowledgeDiscoveryEngine staleEngine(*m_db, makeCallbacks(stalePages));
    const qint64 staleTask =
        seedTask(m_subjectId, QStringLiteral("C++"), configJson(4, 50, 20, 50, 1));
    DiscoveryRunSummary staleSummary;
    QVERIFY(staleEngine.run(staleTask, std::make_shared<DiscoveryControl>(), nullptr,
                            &staleSummary)
                .isOk());
    QCOMPARE(staleSummary.stopReason, DiscoveryStopReason::NoNewKnowledge);
    QCOMPARE(staleSummary.nodesAdded, 0);
}

void TestDiscoveryEngine::engineCancelKeepsResultsAndResumeContinues()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(4));
    auto control = std::make_shared<DiscoveryControl>();
    DiscoverySourceCallbacks cb = makeCallbacks(fixturePages());
    const DiscoverySourceCallbacks::FetchFn baseFetch = cb.fetch;
    cb.fetch = [baseFetch, control](const QString &url, domain::CancellationToken token,
                                    QString *content, QString *title,
                                    QString *effectiveUrl) -> domain::AppError {
        if (url.endsWith(QStringLiteral("/memory")))
            control->cancel();
        return baseFetch(url, token, content, title, effectiveUrl);
    };
    KnowledgeDiscoveryEngine engine(*m_db, cb);
    DiscoveryRunSummary cancelled;
    QVERIFY(engine.run(taskId, control, nullptr, &cancelled).isOk());
    QCOMPARE(cancelled.stopReason, DiscoveryStopReason::Cancelled);
    QCOMPARE(cancelled.nodesAdded, 1); // 根页面已发现「内存管理」

    DiscoveryRepository repo(*m_db);
    DiscoveryTaskRecord task;
    QVERIFY(repo.findTask(taskId, &task).isOk());
    QCOMPARE(task.status, DiscoveryTaskStatus::Cancelled);
    QCOMPARE(task.stopReason, QStringLiteral("cancelled"));
    const DiscoveryNodeRecord memoryNode =
        findNodeByKeyword(repo, taskId, QStringLiteral("内存管理"));
    QVERIFY(memoryNode.id > 0);
    QCOMPARE(memoryNode.status, DiscoveryNodeStatus::Pending); // 取消保留节点待续跑
    // 已抓取的根结果保留。
    QList<DiscoveryResultRecord> results;
    QVERIFY(repo.listResults(taskId, &results).isOk());
    QVERIFY(results.size() >= 2);
    bool rootFetched = false;
    for (const DiscoveryResultRecord &r : results)
    {
        if (r.normalizedUrl == QStringLiteral("https://docs.test/cpp"))
            rootFetched = rootFetched || r.collectionStatus == DiscoveryResultStatus::Fetched;
    }
    QVERIFY(rootFetched);

    // 断点续跑：只处理 pending 的「内存管理」，继续到「引用计数」，不重复创建。
    DiscoveryRunSummary resumed;
    QVERIFY(engine.run(taskId, std::make_shared<DiscoveryControl>(), nullptr, &resumed).isOk());
    QCOMPARE(resumed.stopReason, DiscoveryStopReason::Completed);
    QCOMPARE(resumed.nodesAdded, 3);
    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(taskId, -1, 200, &nodes).isOk());
    QCOMPARE(nodes.size(), 5);
    for (const DiscoveryNodeRecord &n : nodes)
        QCOMPARE(n.status, DiscoveryNodeStatus::Expanded);
    QList<DiscoveryRunRecord> runs;
    QVERIFY(repo.listRuns(taskId, &runs).isOk());
    QCOMPARE(runs.size(), 2);
    QCOMPARE(runs.at(0).status, DiscoveryRunStatus::Cancelled);
    QCOMPARE(runs.at(1).status, DiscoveryRunStatus::Completed);
}

void TestDiscoveryEngine::engineEmitsMonotonicProgress()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(4));
    KnowledgeDiscoveryEngine engine(*m_db, makeCallbacks(fixturePages()));
    QList<DiscoveryProgress> events;
    DiscoveryRunSummary summary;
    const auto cb = [&events](const DiscoveryProgress &p) { events.append(p); };
    QVERIFY(engine.run(taskId, std::make_shared<DiscoveryControl>(), cb, &summary).isOk());
    QVERIFY(events.size() >= 5);
    QCOMPARE(events.first().stage, QStringLiteral("understanding"));
    QCOMPARE(events.last().stage, QStringLiteral("done"));
    int lastExpanded = 0;
    int lastTotal = 0;
    bool sawSearching = false;
    bool sawFetching = false;
    bool sawExtracting = false;
    for (const DiscoveryProgress &p : events)
    {
        QVERIFY(p.nodesExpanded >= lastExpanded);
        QVERIFY(p.nodesTotal >= lastTotal);
        lastExpanded = p.nodesExpanded;
        lastTotal = p.nodesTotal;
        if (p.stage == QStringLiteral("searching"))
            sawSearching = true;
        if (p.stage == QStringLiteral("fetching"))
            sawFetching = true;
        if (p.stage == QStringLiteral("extracting"))
            sawExtracting = true;
    }
    QVERIFY(sawSearching);
    QVERIFY(sawFetching);
    QVERIFY(sawExtracting);
    QCOMPARE(events.last().nodesTotal, 5);
    QCOMPARE(events.last().nodesExpanded, 5);
    QCOMPARE(events.last().nodesPending, 0);
    QCOMPARE(events.last().pagesFetched, 5);
}

void TestDiscoveryEngine::engineExpandsSingleNodeWithoutDuplicates()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(4));
    KnowledgeDiscoveryEngine engine(*m_db, makeCallbacks(fixturePages()));
    QVERIFY(engine.run(taskId, std::make_shared<DiscoveryControl>(), nullptr, nullptr).isOk());
    DiscoveryRepository repo(*m_db);
    const DiscoveryNodeRecord root = findNodeByKeyword(repo, taskId, QStringLiteral("C++"));
    QVERIFY(root.id > 0);

    DiscoveryRunSummary single;
    QVERIFY(engine.expandSingleNode(taskId, root.id, std::make_shared<DiscoveryControl>(),
                                    nullptr, &single)
                .isOk());
    QCOMPARE(single.stopReason, DiscoveryStopReason::Completed);
    QCOMPARE(single.nodesAdded, 0);
    // 同 URL 结果在融合阶段判定重复，不重复抓取/提取；节点不重复创建。
    QCOMPARE(single.pagesFetched, 0);
    QCOMPARE(single.nodesDuplicate, 0);
    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(taskId, -1, 200, &nodes).isOk());
    QCOMPARE(nodes.size(), 5);
    const DiscoveryNodeRecord rootAfter = findNodeByKeyword(repo, taskId, QStringLiteral("C++"));
    QCOMPARE(rootAfter.status, DiscoveryNodeStatus::Expanded);
    QVERIFY(rootAfter.expandCount >= 2);

    // 参数校验。
    DiscoveryRunSummary bad;
    QCOMPARE(engine.expandSingleNode(0, root.id, nullptr, nullptr, &bad).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(engine.expandSingleNode(taskId, 999999, nullptr, nullptr, &bad).code(),
             domain::ErrorCode::NotFound);
}

void TestDiscoveryEngine::engineWorksOfflineAndValidatesArguments()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("数据结构"), configJson(2));
    KnowledgeDiscoveryEngine offline(*m_db);
    DiscoveryRunSummary summary;
    QVERIFY(offline.run(taskId, std::make_shared<DiscoveryControl>(), nullptr, &summary).isOk());
    QCOMPARE(summary.stopReason, DiscoveryStopReason::Completed);
    QCOMPARE(summary.queriesExecuted, 0);
    QCOMPARE(summary.pagesFetched, 0);
    DiscoveryRepository repo(*m_db);
    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(taskId, -1, 200, &nodes).isOk());
    QCOMPARE(nodes.size(), 1);
    QCOMPARE(nodes.first().keyword, QStringLiteral("数据结构"));
    QCOMPARE(nodes.first().status, DiscoveryNodeStatus::Expanded);
    QVERIFY(nodes.first().knowledgeId > 0);

    QCOMPARE(offline.run(0, nullptr, nullptr, &summary).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(offline.run(999999, nullptr, nullptr, &summary).code(),
             domain::ErrorCode::NotFound);

    // 节点已全部扩展后再次运行：仍为 Completed 且不新增。
    DiscoveryRunSummary again;
    QVERIFY(offline.run(taskId, nullptr, nullptr, &again).isOk());
    QCOMPARE(again.stopReason, DiscoveryStopReason::Completed);
    QCOMPARE(again.nodesAdded, 0);
}

void TestDiscoveryEngine::engineFillsVerifiableBodyForDiscoveredNodes()
{
    // 联网发现（无 LLM）常见故障：知识点标题都出来了，正文却是空的。
    // 用带真实段落的离线 fixture 页面复现，并断言所有自动候选都有可核对正文。
    QHash<QString, QString> pages;
    pages.insert(QStringLiteral("cpp"), QStringLiteral(
        "<html><body><h1>C++</h1>"
        "<h2>内存管理</h2>"
        "<p>C++ 的内存管理强调资源获取即初始化，对象生命周期结束时由析构函数自动释放资源，"
        "避免手工 delete 造成的泄漏和重复释放。</p>"
        "<h2>智能指针</h2>"
        "<p>智能指针以 RAII 封装裸指针，std::unique_ptr 表达独占所有权，"
        "std::shared_ptr 通过引用计数实现共享所有权。</p>"
        "</body></html>"));
    pages.insert(QStringLiteral("memory"), QStringLiteral(
        "<html><body><h1>内存管理</h1>"
        "<h2>智能指针</h2>"
        "<p>内存管理的核心问题是确定资源的归属与释放时机。"
        "现代 C++ 推荐使用智能指针与容器管理动态资源，减少手工内存操作。</p>"
        "<h2>引用计数</h2>"
        "<p>引用计数记录同一个对象被多少个 shared_ptr 共同持有，"
        "计数归零时自动销毁对象；循环引用需要 weak_ptr 打破。</p>"
        "</body></html>"));
    pages.insert(QStringLiteral("smart"), QStringLiteral(
        "<html><body><h1>智能指针</h1>"
        "<p>std::unique_ptr 不允许拷贝，只能移动；std::shared_ptr 可共享，"
        "但要注意循环引用带来的内存泄漏。</p>"
        "</body></html>"));
    pages.insert(QStringLiteral("shared"), QStringLiteral(
        "<html><body><h1>shared_ptr</h1>"
        "<p>shared_ptr 使用控制块保存引用计数，每增加一名所有者强引用计数加一，"
        "析构时减一，最后一个持有者负责释放对象。</p>"
        "</body></html>"));
    pages.insert(QStringLiteral("refcount"), QStringLiteral(
        "<html><body><h1>引用计数</h1>"
        "<p>引用计数是一种内存管理技术，通过记录共享对象的所有者数量决定释放时机；"
        "它简单高效，但无法自动处理环形依赖。</p>"
        "</body></html>"));

    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(3));
    KnowledgeDiscoveryEngine engine(*m_db, makeCallbacks(pages));
    DiscoveryRunSummary summary;
    QVERIFY2(engine.run(taskId, std::make_shared<DiscoveryControl>(), nullptr, &summary).isOk(),
             "online discovery run should succeed");

    KnowledgeRepository knowledge(*m_db);
    QList<KnowledgeNode> nodes;
    QVERIFY(knowledge.listNodes(m_subjectId, &nodes).isOk());
    QVERIFY2(nodes.size() >= 4, "discovery should produce several knowledge points");
    int withBody = 0;
    for (const auto &n : nodes)
    {
        if (n.content.trimmed().size() >= 40)
            ++withBody;
        QVERIFY2(!n.description.startsWith(QStringLiteral("来自知识发现任务")),
                 qPrintable(QStringLiteral("节点 %1 仍只有占位简介").arg(n.name)));
    }
    QCOMPARE(withBody, nodes.size());
    // 兜底补齐后再次调用应保持幂等（不覆盖已有正文）。
    QVERIFY(KnowledgeDiscoveryEngine::fillMissingCandidateBodies(*m_db, m_subjectId, taskId).isOk());
    QList<KnowledgeNode> after;
    QVERIFY(knowledge.listNodes(m_subjectId, &after).isOk());
    QCOMPARE(after.size(), nodes.size());
    for (const auto &n : after)
        QVERIFY(n.content.trimmed().size() >= 40);
}

QTEST_GUILESS_MAIN(TestDiscoveryEngine)
#include "test_discovery_engine.moc"
