#include <QtTest/QtTest>

#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQueue>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#include <memory>

#include "Application/KnowledgeDiscoveryEngine.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningContentService.h"
#include "Application/SubjectService.h"
#include "Application/TopicUnderstandingService.h"
#include "Domain/AppPaths.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/LlmConfigStore.h"
#include "Domain/Llm.h"
#include "Infrastructure/DomainProfileStore.h"
#include "Infrastructure/NullSemanticEnhancer.h"
#include "Infrastructure/OpenAiCompatibleEnhancer.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::infra;
using namespace kf::application;

namespace
{

void clearLlmEnv()
{
    for (const char *name : {"KF_LLM_ENABLED", "KF_LLM_BASE_URL", "KF_LLM_MODEL",
                             "KF_LLM_FALLBACK_MODEL", "KF_LLM_API_KEY", "KF_LLM_TIMEOUT_MS",
                             "KF_LLM_MAX_RETRIES"})
    {
        qunsetenv(name);
    }
}

void setLlmEnv(const QString &baseUrl, const QString &model = QStringLiteral("primary-model"),
               const QString &fallback = QStringLiteral("fallback-model"),
               const QString &key = QStringLiteral("test-secret-key"), int timeoutMs = 3000,
               int maxRetries = 0)
{
    clearLlmEnv();
    qputenv("KF_LLM_ENABLED", "1");
    qputenv("KF_LLM_BASE_URL", baseUrl.toUtf8());
    qputenv("KF_LLM_MODEL", model.toUtf8());
    qputenv("KF_LLM_FALLBACK_MODEL", fallback.toUtf8());
    qputenv("KF_LLM_API_KEY", key.toUtf8());
    qputenv("KF_LLM_TIMEOUT_MS", QByteArray::number(timeoutMs));
    qputenv("KF_LLM_MAX_RETRIES", QByteArray::number(maxRetries));
}

QByteArray chatCompletion(const QString &content)
{
    QJsonObject message;
    message.insert(QStringLiteral("role"), QStringLiteral("assistant"));
    message.insert(QStringLiteral("content"), content);
    QJsonObject choice;
    choice.insert(QStringLiteral("index"), 0);
    choice.insert(QStringLiteral("message"), message);
    choice.insert(QStringLiteral("finish_reason"), QStringLiteral("stop"));
    QJsonArray choices;
    choices.append(choice);
    QJsonObject root;
    root.insert(QStringLiteral("id"), QStringLiteral("chatcmpl-test"));
    root.insert(QStringLiteral("object"), QStringLiteral("chat.completion"));
    root.insert(QStringLiteral("choices"), choices);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QString contentJson(const QJsonObject &obj)
{
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

/// 本地 OpenAI 兼容 fixture 服务器：按队列返回响应，记录完整 HTTP 请求。
class FakeLlmServer
{
public:
    struct Reply
    {
        int status = 200;
        QByteArray body;
        int delayMs = 0; // <0 表示永不响应（用于超时测试）
    };

    FakeLlmServer()
    {
        QObject::connect(&m_server, &QTcpServer::newConnection, &m_server, [this]() {
            onNewConnection();
        });
    }

    bool start() { return m_server.listen(QHostAddress::LocalHost, 0); }
    quint16 port() const { return m_server.serverPort(); }
    QString baseUrl() const
    {
        return QStringLiteral("http://127.0.0.1:%1/v1").arg(m_server.serverPort());
    }

    void enqueue(int status, const QByteArray &body, int delayMs = 0)
    {
        m_queue.append(Reply{status, body, delayMs});
    }
    void enqueueChat(const QString &content, int delayMs = 0)
    {
        enqueue(200, chatCompletion(content), delayMs);
    }

    QList<QByteArray> requests;
    QList<QString> requestedModels() const
    {
        QList<QString> models;
        for (const QByteArray &req : requests)
        {
            const int idx = req.indexOf("\r\n\r\n");
            if (idx < 0)
                continue;
            const QJsonDocument doc = QJsonDocument::fromJson(req.mid(idx + 4));
            if (doc.isObject())
                models.append(doc.object().value(QStringLiteral("model")).toString());
        }
        return models;
    }

private:
    void onNewConnection()
    {
        while (m_server.hasPendingConnections())
        {
            QTcpSocket *socket = m_server.nextPendingConnection();
            socket->setParent(&m_server);
            m_buffers.insert(socket, QByteArray());
            QObject::connect(socket, &QTcpSocket::readyRead, &m_server,
                             [this, socket]() { onReadyRead(socket); });
        }
    }

    void onReadyRead(QTcpSocket *socket)
    {
        QByteArray &buffer = m_buffers[socket];
        buffer.append(socket->readAll());
        const int headerEnd = buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0)
            return;
        int contentLength = 0;
        const QList<QByteArray> headerLines = buffer.left(headerEnd).split('\n');
        for (const QByteArray &line : headerLines)
        {
            const QByteArray trimmed = line.trimmed();
            if (trimmed.toLower().startsWith("content-length:"))
                contentLength = trimmed.mid(15).trimmed().toInt();
        }
        const int total = headerEnd + 4 + contentLength;
        if (buffer.size() < total)
            return;
        const QByteArray request = buffer.left(total);
        buffer.remove(0, total);
        requests.append(request);

        Reply reply;
        if (m_queue.isEmpty())
        {
            reply.status = 500;
            reply.body = QByteArray("{\"error\":{\"message\":\"no fixture reply\",\"code\":500}}");
        }
        else
        {
            reply = m_queue.takeFirst();
        }
        if (reply.delayMs < 0)
            return; // 永不响应
        const QByteArray response = buildResponse(reply);
        if (reply.delayMs == 0)
        {
            socket->write(response);
            socket->flush();
            socket->disconnectFromHost();
            return;
        }
        QTimer::singleShot(reply.delayMs, socket, [socket, response]() {
            socket->write(response);
            socket->flush();
            socket->disconnectFromHost();
        });
    }

    static QByteArray buildResponse(const Reply &reply)
    {
        const QByteArray statusText = reply.status == 200 ? "OK" : "Error";
        QByteArray out;
        out += "HTTP/1.1 " + QByteArray::number(reply.status) + " " + statusText + "\r\n";
        out += "Content-Type: application/json\r\n";
        out += "Content-Length: " + QByteArray::number(reply.body.size()) + "\r\n";
        out += "Connection: close\r\n\r\n";
        out += reply.body;
        return out;
    }

    QTcpServer m_server;
    QQueue<Reply> m_queue;
    QHash<QTcpSocket *, QByteArray> m_buffers;
};

} // namespace

class TestDiscoveryLlm : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void environmentDefaultsOffAndNeverExposesKey();
    void enhanceTopicParsesOpenAiResponseAndStripsThink();
    void suggestDimensionsAndKeywordsValidateAndMarkUnverified();
    void summarizeRejectsFabricatedUrlAndRequiresEvidence();
    void suggestRelationsValidatesIdsTypesSourcesAndUrls();
    void malformedResponsesFailSafelyAndTolerantParsingWorks();
    void retriesOnRateLimitAndFallsBackToFallbackModel();
    void timeoutAndFailuresFallBackToRulePathInService();
    void proofreadResourceExtractsValidPointsAndFiltersNoise();
    void generateLessonParsesStructuredLessonAndRejectsShallow();
    void generatedLessonIsStoredAndReused();
    void llmConfigStoreRoundTripAndEnvOverride();
    void engineUsesProofreadPointsWithContentAndOverview();

private:
    static QString missingUserPath(const QTemporaryDir &dir)
    {
        return dir.path() + QStringLiteral("/no-such-user-profiles.json");
    }
};

void TestDiscoveryLlm::init()
{
    clearLlmEnv();
}

void TestDiscoveryLlm::cleanup()
{
    clearLlmEnv();
}

void TestDiscoveryLlm::environmentDefaultsOffAndNeverExposesKey()
{
    // 默认关闭：未设置任何环境变量 → 不可用，所有增强返回 LlmUnavailable 且清空输出。
    OpenAiCompatibleEnhancer off = OpenAiCompatibleEnhancer::fromEnvironment();
    QVERIFY(!off.available());
    QCOMPARE(off.name(), QStringLiteral("openai-compatible"));
    QVERIFY(!off.hasApiKey());

    TopicProfile profile;
    profile.primaryDomain = QStringLiteral("残留");
    QCOMPARE(off.enhanceTopic(QStringLiteral("C++"), {}, &profile).code(),
             ErrorCode::LlmUnavailable);
    QVERIFY(profile.primaryDomain.isEmpty());
    QList<DiscoveryDimension> dims;
    dims.append(DiscoveryDimension());
    QCOMPARE(off.suggestDimensions(profile, &dims).code(), ErrorCode::LlmUnavailable);
    QVERIFY(dims.isEmpty());
    QList<ExpandedKeyword> kws;
    kws.append(ExpandedKeyword());
    QCOMPARE(off.suggestKeywords(profile, {}, &kws).code(), ErrorCode::LlmUnavailable);
    QVERIFY(kws.isEmpty());
    QString summary = QStringLiteral("残留");
    QCOMPARE(off.summarize(QStringLiteral("x"), {QStringLiteral("证据")}, &summary).code(),
             ErrorCode::LlmUnavailable);
    QVERIFY(summary.isEmpty());
    QList<SemanticRelationSuggestion> rels;
    rels.append(SemanticRelationSuggestion());
    SemanticNodeRef node;
    node.knowledgeId = 1;
    node.name = QStringLiteral("A");
    QCOMPARE(off.suggestRelations({node}, &rels).code(), ErrorCode::LlmUnavailable);
    QVERIFY(rels.isEmpty());

    // 空输出指针始终是 InvalidArgument。
    QCOMPARE(off.enhanceTopic(QStringLiteral("C++"), {}, nullptr).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(off.summarize(QStringLiteral("x"), {QStringLiteral("证据")}, nullptr).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(off.suggestRelations({node}, nullptr).code(), ErrorCode::InvalidArgument);

    // 仅有 Key 但未启用 → 仍不可用，note 不含 Key。
    qputenv("KF_LLM_ENABLED", "0");
    qputenv("KF_LLM_API_KEY", "super-secret-key");
    qputenv("KF_LLM_BASE_URL", "http://127.0.0.1:1/v1");
    qputenv("KF_LLM_MODEL", "m");
    QString apiKey;
    QString note;
    LlmConfig cfg = OpenAiCompatibleEnhancer::configFromEnvironment(&apiKey, &note);
    QVERIFY(!cfg.enabled);
    QCOMPARE(apiKey, QStringLiteral("super-secret-key"));
    QVERIFY(note.contains(QStringLiteral("未启用")));
    QVERIFY(!note.contains(QStringLiteral("super-secret-key")));
    OpenAiCompatibleEnhancer explicitOff(cfg, apiKey);
    QVERIFY(!explicitOff.available());

    // 启用但配置不完整 → 不可用。
    qputenv("KF_LLM_ENABLED", "true");
    qunsetenv("KF_LLM_MODEL");
    cfg = OpenAiCompatibleEnhancer::configFromEnvironment(&apiKey, &note);
    QVERIFY(cfg.enabled);
    QVERIFY(note.contains(QStringLiteral("配置不完整")));
    QVERIFY(!note.contains(QStringLiteral("super-secret-key")));
    QVERIFY(!OpenAiCompatibleEnhancer(cfg, apiKey).available());

    // 配置完整 → available，名称与错误不泄露 Key；工厂按环境返回对应实现。
    setLlmEnv(QStringLiteral("http://127.0.0.1:9/v1"));
    OpenAiCompatibleEnhancer on = OpenAiCompatibleEnhancer::fromEnvironment();
    QVERIFY(on.available());
    QCOMPARE(on.name(), QStringLiteral("openai-compatible"));
    QCOMPARE(on.configuredModel(), QStringLiteral("primary-model"));
    QCOMPARE(on.configuredFallbackModel(), QStringLiteral("fallback-model"));
    QVERIFY(on.hasApiKey());
    QVERIFY(!on.name().contains(QStringLiteral("test-secret-key")));
    const LlmConfig fullCfg = OpenAiCompatibleEnhancer::configFromEnvironment(&apiKey, &note);
    QVERIFY(fullCfg.enabled);
    QCOMPARE(fullCfg.timeoutMs, 3000);
    QCOMPARE(fullCfg.maxRetries, 0);
    QVERIFY(note.isEmpty());
    QVERIFY(!note.contains(QStringLiteral("test-secret-key")));

    QString factoryNote;
    std::unique_ptr<ISemanticEnhancer> factoryOn =
        createSemanticEnhancerFromEnvironment(&factoryNote);
    QVERIFY(factoryOn != nullptr);
    QVERIFY(factoryOn->available());
    QCOMPARE(factoryOn->name(), QStringLiteral("openai-compatible"));
    QVERIFY(factoryNote.isEmpty());

    clearLlmEnv();
    factoryNote.clear();
    std::unique_ptr<ISemanticEnhancer> factoryOff =
        createSemanticEnhancerFromEnvironment(&factoryNote);
    QVERIFY(factoryOff != nullptr);
    QVERIFY(!factoryOff->available());
    QCOMPARE(factoryOff->name(), QStringLiteral("null"));
    QVERIFY(!factoryNote.isEmpty());
    QVERIFY(!factoryNote.contains(QStringLiteral("super-secret-key")));

    // Null 实现仍保持不可用语义。
    NullSemanticEnhancer nullEnhancer;
    QVERIFY(!nullEnhancer.available());
    QCOMPARE(nullEnhancer.name(), QStringLiteral("null"));
}

void TestDiscoveryLlm::enhanceTopicParsesOpenAiResponseAndStripsThink()
{
    FakeLlmServer server;
    QVERIFY(server.start());
    setLlmEnv(server.baseUrl());

    OpenAiCompatibleEnhancer enhancer = OpenAiCompatibleEnhancer::fromEnvironment();
    QVERIFY(enhancer.available());

    const QString modelContent =
        QStringLiteral(
            "<think>{\"draft\":\"ignore\"}</think>\n```json\n"
            "{\"primaryDomain\":\"编程语言\",\"direction\":\"系统编程\","
            "\"specificField\":\"C++\",\"knowledgeTypes\":[\"概念\",\"工具\",\"\"],"
            "\"relatedFields\":[\"操作系统\"],\"synonyms\":[\"C加加\"],"
            "\"englishNames\":[\"C++\"],\"abbreviations\":[\"CPP\"],"
            "\"broader\":[\"编程语言\"],\"narrower\":[\"模板\"],\"adjacent\":[\"Rust\"],"
            "\"basics\":[\"语法\"],\"advanced\":[\"模板元编程\"],\"practical\":[\"项目\"],"
            "\"confusable\":[\"C\"],\"confidence\":1.5}\n```");
    server.enqueueChat(modelContent);
    TopicProfile profile;
    QVERIFY2(enhancer.enhanceTopic(QStringLiteral("C++"), {QStringLiteral("编程语言")}, &profile)
                 .isOk(),
             "enhanceTopic should parse fenced JSON after stripping think block");
    QCOMPARE(profile.topic, QStringLiteral("C++"));
    QCOMPARE(profile.primaryDomain, QStringLiteral("编程语言"));
    QCOMPARE(profile.direction, QStringLiteral("系统编程"));
    QCOMPARE(profile.specificField, QStringLiteral("C++"));
    QCOMPARE(profile.knowledgeTypes, QStringList({QStringLiteral("概念"), QStringLiteral("工具")}));
    QCOMPARE(profile.relatedFields, QStringList({QStringLiteral("操作系统")}));
    QCOMPARE(profile.synonyms, QStringList({QStringLiteral("C加加")}));
    QCOMPARE(profile.englishNames, QStringList({QStringLiteral("C++")}));
    QCOMPARE(profile.abbreviations, QStringList({QStringLiteral("CPP")}));
    QCOMPARE(profile.broader, QStringList({QStringLiteral("编程语言")}));
    QCOMPARE(profile.narrower, QStringList({QStringLiteral("模板")}));
    QCOMPARE(profile.adjacent, QStringList({QStringLiteral("Rust")}));
    QCOMPARE(profile.basics, QStringList({QStringLiteral("语法")}));
    QCOMPARE(profile.advanced, QStringList({QStringLiteral("模板元编程")}));
    QCOMPARE(profile.practical, QStringList({QStringLiteral("项目")}));
    QCOMPARE(profile.confusable, QStringList({QStringLiteral("C")}));
    QVERIFY(profile.confidence <= 1.0 && profile.confidence >= 0.0);
    QCOMPARE(profile.generatedBy, QStringLiteral("llm"));

    QCOMPARE(server.requests.size(), 1);
    const QByteArray req = server.requests.first();
    QVERIFY(req.startsWith("POST /v1/chat/completions HTTP/1.1"));
    QVERIFY(req.toLower().contains("authorization: bearer test-secret-key"));
    QVERIFY(req.toLower().contains("content-type: application/json"));
    const int bodyIdx = req.indexOf("\r\n\r\n");
    QVERIFY(bodyIdx > 0);
    const QJsonObject body = QJsonDocument::fromJson(req.mid(bodyIdx + 4)).object();
    QCOMPARE(body.value(QStringLiteral("model")).toString(), QStringLiteral("primary-model"));
    QCOMPARE(body.value(QStringLiteral("response_format")).toObject().value(QStringLiteral("type")).toString(),
             QStringLiteral("json_object"));
    const QJsonArray messages = body.value(QStringLiteral("messages")).toArray();
    QCOMPARE(messages.size(), 2);
    QCOMPARE(messages.at(0).toObject().value(QStringLiteral("role")).toString(),
             QStringLiteral("system"));
    QVERIFY(messages.at(1).toObject().value(QStringLiteral("content")).toString().contains(
        QStringLiteral("C++")));

    // 非法 JSON → LlmUnavailable 且输出清空。
    server.enqueueChat(QStringLiteral("这不是 JSON"));
    profile.primaryDomain = QStringLiteral("残留");
    QCOMPARE(enhancer.enhanceTopic(QStringLiteral("C++"), {}, &profile).code(),
             ErrorCode::LlmUnavailable);
    QVERIFY(profile.primaryDomain.isEmpty());

    // 缺 recognized 字段 → schema 校验失败。
    server.enqueueChat(QStringLiteral("{\"foo\":\"bar\"}"));
    QCOMPARE(enhancer.enhanceTopic(QStringLiteral("C++"), {}, &profile).code(),
             ErrorCode::LlmUnavailable);

    // 输出未提供 URL → 拒绝。
    server.enqueueChat(
        QStringLiteral("{\"primaryDomain\":\"从 http://evil.example/x 获取\"}"));
    QCOMPARE(enhancer.enhanceTopic(QStringLiteral("C++"), {}, &profile).code(),
             ErrorCode::LlmUnavailable);
    QVERIFY(profile.primaryDomain.isEmpty());
}

void TestDiscoveryLlm::suggestDimensionsAndKeywordsValidateAndMarkUnverified()
{
    FakeLlmServer server;
    QVERIFY(server.start());
    setLlmEnv(server.baseUrl());
    OpenAiCompatibleEnhancer enhancer = OpenAiCompatibleEnhancer::fromEnvironment();
    QVERIFY(enhancer.available());

    TopicProfile profile;
    profile.topic = QStringLiteral("C++");
    profile.primaryDomain = QStringLiteral("编程语言");

    // 维度：合法项保留，空 key/name、重复 key、含 URL 项丢弃。
    const QJsonObject dimsObj = QJsonDocument::fromJson(
        QStringLiteral(
            "{\"dimensions\":["
            "{\"key\":\"Memory\",\"name\":\"内存管理\",\"description\":\"内存模型与分配\","
            "\"knowledgeType\":\"概念\",\"weight\":0.9,\"seedKeywords\":[\"指针\",\"RAII\"]},"
            "{\"key\":\"\",\"name\":\"无key\"},"
            "{\"key\":\"memory\",\"name\":\"重复key\"},"
            "{\"key\":\"bad\",\"name\":\"带链接维度\",\"description\":\"http://evil.test/x\"}"
            "]}").toUtf8())
                                                  .object();
    server.enqueueChat(contentJson(dimsObj));
    QList<DiscoveryDimension> dims;
    QVERIFY(enhancer.suggestDimensions(profile, &dims).isOk());
    QCOMPARE(dims.size(), 1);
    QCOMPARE(dims.first().key, QStringLiteral("Memory"));
    QCOMPARE(dims.first().name, QStringLiteral("内存管理"));
    QCOMPARE(dims.first().description, QStringLiteral("内存模型与分配"));
    QCOMPARE(dims.first().knowledgeType, QStringLiteral("概念"));
    QVERIFY(dims.first().weight > 0.85 && dims.first().weight <= 1.0);
    QCOMPARE(dims.first().seedKeywords, QStringList({QStringLiteral("指针"), QStringLiteral("RAII")}));
    QCOMPARE(dims.first().origin, QStringLiteral("llm"));
    QVERIFY(!dims.first().appliesToRoot);

    // 关键词：已有词去重、空词/含 URL 丢弃、非法关系回落 related、默认元数据。
    QList<ExpandedKeyword> existing;
    ExpandedKeyword existingKw;
    existingKw.keyword = QStringLiteral("内存管理");
    existing.append(existingKw);

    const QJsonObject kwsObj = QJsonDocument::fromJson(
        QStringLiteral(
            "{\"keywords\":["
            "{\"keyword\":\"智能指针\",\"dimension\":\"Memory\",\"relationToRoot\":\"subtopic\","
            "\"knowledgeType\":\"概念\",\"priority\":0.4,\"reason\":\"相关\",\"language\":\"en\"},"
            "{\"keyword\":\"内存管理\",\"dimension\":\"definition\"},"
            "{\"keyword\":\"\",\"dimension\":\"definition\"},"
            "{\"keyword\":\"坏词\",\"dimension\":\"definition\",\"reason\":\"http://evil.test/x\"},"
            "{\"keyword\":\"RAII\",\"relationToRoot\":\"bogus\"}"
            "]}").toUtf8())
                                                  .object();
    server.enqueueChat(contentJson(kwsObj));
    QList<ExpandedKeyword> kws;
    QVERIFY(enhancer.suggestKeywords(profile, existing, &kws).isOk());
    QCOMPARE(kws.size(), 2);
    QCOMPARE(kws.at(0).keyword, QStringLiteral("智能指针"));
    QCOMPARE(kws.at(0).dimension, QStringLiteral("Memory"));
    QCOMPARE(kws.at(0).relationToRoot, KeywordRelationKind::Subtopic);
    QCOMPARE(kws.at(0).knowledgeType, QStringLiteral("概念"));
    QVERIFY(kws.at(0).priority > 0.0 && kws.at(0).priority <= 1.0);
    QCOMPARE(kws.at(0).reason, QStringLiteral("相关"));
    QCOMPARE(kws.at(0).language, QStringLiteral("en"));
    QCOMPARE(kws.at(0).source, KeywordSource::Llm);
    QCOMPARE(kws.at(0).validationStatus, KeywordValidationStatus::Unverified);
    QVERIFY(kws.at(0).normalizedKey.isEmpty());

    QCOMPARE(kws.at(1).keyword, QStringLiteral("RAII"));
    QCOMPARE(kws.at(1).relationToRoot, KeywordRelationKind::Related);
    QCOMPARE(kws.at(1).dimension, QStringLiteral("llm"));
    QCOMPARE(kws.at(1).knowledgeType, QStringLiteral("LLM 建议"));
    QCOMPARE(kws.at(1).language, QStringLiteral("zh"));
    QCOMPARE(kws.at(1).validationStatus, KeywordValidationStatus::Unverified);
    QVERIFY(!kws.at(1).reason.isEmpty());
    QVERIFY(kws.at(1).priority > 0.0);

    // 缺少必要数组 → 校验失败。
    server.enqueueChat(QStringLiteral("{}"));
    QCOMPARE(enhancer.suggestDimensions(profile, &dims).code(), ErrorCode::LlmUnavailable);
    QVERIFY(dims.isEmpty());
    server.enqueueChat(QStringLiteral("{}"));
    QCOMPARE(enhancer.suggestKeywords(profile, existing, &kws).code(), ErrorCode::LlmUnavailable);
    QVERIFY(kws.isEmpty());
}

void TestDiscoveryLlm::summarizeRejectsFabricatedUrlAndRequiresEvidence()
{
    FakeLlmServer server;
    QVERIFY(server.start());
    setLlmEnv(server.baseUrl());
    OpenAiCompatibleEnhancer enhancer = OpenAiCompatibleEnhancer::fromEnvironment();
    QVERIFY(enhancer.available());

    const QStringList evidence = {QStringLiteral("智能指针通过 RAII 与引用计数管理内存。"),
                                  QStringLiteral("参考文档：https://docs.test/ref")};
    server.enqueueChat(
        QStringLiteral("{\"summary\":\"智能指针通过 RAII 与引用计数管理内存，参考 "
                       "https://docs.test/ref。\"}"));
    QString summary;
    QVERIFY2(enhancer.summarize(QStringLiteral("智能指针"), evidence, &summary).isOk(),
             "summary with evidence URL should be accepted");
    QVERIFY(summary.contains(QStringLiteral("RAII")));
    QVERIFY(summary.contains(QStringLiteral("https://docs.test/ref")));

    // 证据中不存在的 URL（幻觉）→ 拒绝并清空。
    server.enqueueChat(
        QStringLiteral("{\"summary\":\"详见 https://fake.example/hallucination 了解更多\"}"));
    summary = QStringLiteral("残留");
    QCOMPARE(enhancer.summarize(QStringLiteral("智能指针"),
                                {QStringLiteral("智能指针通过引用计数管理内存。")}, &summary)
                 .code(),
             ErrorCode::LlmUnavailable);
    QVERIFY(summary.isEmpty());

    // 缺少 summary / 空 summary → 拒绝。
    server.enqueueChat(QStringLiteral("{}"));
    QCOMPARE(enhancer.summarize(QStringLiteral("x"), evidence, &summary).code(),
             ErrorCode::LlmUnavailable);
    server.enqueueChat(QStringLiteral("{\"summary\":\"   \"}"));
    QCOMPARE(enhancer.summarize(QStringLiteral("x"), evidence, &summary).code(),
             ErrorCode::LlmUnavailable);

    // 无证据 → InvalidArgument（不调用网络）。
    const int before = server.requests.size();
    QCOMPARE(enhancer.summarize(QStringLiteral("x"), {}, &summary).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(enhancer.summarize(QStringLiteral("x"), {QStringLiteral("  ")}, &summary).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(server.requests.size(), before);
}

void TestDiscoveryLlm::suggestRelationsValidatesIdsTypesSourcesAndUrls()
{
    FakeLlmServer server;
    QVERIFY(server.start());
    setLlmEnv(server.baseUrl());
    OpenAiCompatibleEnhancer enhancer = OpenAiCompatibleEnhancer::fromEnvironment();
    QVERIFY(enhancer.available());

    SemanticNodeRef a;
    a.knowledgeId = 101;
    a.name = QStringLiteral("智能指针");
    a.evidenceTexts = {QStringLiteral("智能指针是一种内存管理工具。")};
    SemanticNodeRef b;
    b.knowledgeId = 102;
    b.name = QStringLiteral("内存管理");
    b.evidenceTexts = {QStringLiteral("内存管理包含引用计数。")};
    SemanticNodeRef c;
    c.knowledgeId = 103;
    c.name = QStringLiteral("shared_ptr");
    c.evidenceTexts = {QStringLiteral("shared_ptr 实现了引用计数。")};
    const QList<SemanticNodeRef> nodes = {a, b, c};

    const QJsonObject relsObj = QJsonDocument::fromJson(
        QStringLiteral(
            "{\"relations\":["
            "{\"from\":101,\"to\":102,\"type\":\"is_a\",\"confidence\":0.8,"
            "\"reason\":\"智能指针是一种内存管理工具\",\"sourceIds\":[101]},"
            "{\"from\":102,\"to\":103,\"type\":\"contains\",\"confidence\":0.7,"
            "\"reason\":\"包含关系\",\"sourceIds\":[102,103]},"
            "{\"from\":103,\"to\":101,\"type\":\"uses\",\"confidence\":5.0,"
            "\"reason\":\"使用\",\"sourceIds\":[103]},"
            "{\"from\":101,\"to\":999,\"type\":\"is_a\",\"confidence\":0.9,"
            "\"reason\":\"未知节点\",\"sourceIds\":[101]},"
            "{\"from\":101,\"to\":101,\"type\":\"is_a\",\"confidence\":0.9,"
            "\"reason\":\"自环\",\"sourceIds\":[101]},"
            "{\"from\":101,\"to\":102,\"type\":\"bogus\",\"confidence\":0.9,"
            "\"reason\":\"非法类型\",\"sourceIds\":[101]},"
            "{\"from\":102,\"to\":101,\"type\":\"prerequisite\",\"confidence\":0.9,"
            "\"reason\":\"未知证据\",\"sourceIds\":[777]},"
            "{\"from\":103,\"to\":102,\"type\":\"implements\",\"confidence\":0.9,"
            "\"reason\":\"空证据\",\"sourceIds\":[]},"
            "{\"from\":103,\"to\":102,\"type\":\"is_a\",\"confidence\":0.9,"
            "\"reason\":\"伪造来源 https://fake.example/x\",\"sourceIds\":[103]},"
            "{\"from\":101,\"to\":102,\"type\":\"is_a\",\"confidence\":0.5,"
            "\"reason\":\"重复关系\",\"sourceIds\":[101]}"
            "]}").toUtf8())
                                                  .object();
    server.enqueueChat(contentJson(relsObj));
    QList<SemanticRelationSuggestion> rels;
    QVERIFY(enhancer.suggestRelations(nodes, &rels).isOk());
    QCOMPARE(rels.size(), 3);
    QCOMPARE(rels.at(0).fromKnowledgeId, 101);
    QCOMPARE(rels.at(0).toKnowledgeId, 102);
    QCOMPARE(rels.at(0).relationType, QStringLiteral("is_a"));
    QVERIFY(rels.at(0).confidence > 0.79 && rels.at(0).confidence < 0.81);
    QCOMPARE(rels.at(0).sourceIds, QStringList({QStringLiteral("101")}));
    QCOMPARE(rels.at(1).fromKnowledgeId, 102);
    QCOMPARE(rels.at(1).toKnowledgeId, 103);
    QCOMPARE(rels.at(1).relationType, QStringLiteral("contains"));
    QCOMPARE(rels.at(1).sourceIds, QStringList({QStringLiteral("102"), QStringLiteral("103")}));
    QCOMPARE(rels.at(2).fromKnowledgeId, 103);
    QCOMPARE(rels.at(2).toKnowledgeId, 101);
    QCOMPARE(rels.at(2).relationType, QStringLiteral("uses"));
    QVERIFY(rels.at(2).confidence <= 1.0);

    // 缺 relations 数组 → schema 失败。
    server.enqueueChat(QStringLiteral("{}"));
    QCOMPARE(enhancer.suggestRelations(nodes, &rels).code(), ErrorCode::LlmUnavailable);
    QVERIFY(rels.isEmpty());

    // 无有效节点 → 直接空结果且不调用网络。
    const int before = server.requests.size();
    SemanticNodeRef invalidNode;
    invalidNode.knowledgeId = 0;
    invalidNode.name = QStringLiteral("无效");
    QVERIFY(enhancer.suggestRelations({invalidNode}, &rels).isOk());
    QVERIFY(rels.isEmpty());
    QCOMPARE(server.requests.size(), before);
}

void TestDiscoveryLlm::malformedResponsesFailSafelyAndTolerantParsingWorks()
{
    FakeLlmServer server;
    QVERIFY(server.start());
    setLlmEnv(server.baseUrl(), QStringLiteral("primary-model"),
              QStringLiteral("fallback-model"), QStringLiteral("test-secret-key"), 3000, 0);
    OpenAiCompatibleEnhancer enhancer = OpenAiCompatibleEnhancer::fromEnvironment();
    QVERIFY(enhancer.available());

    // 外层不是 JSON。
    server.enqueue(200, QByteArray("not-json-body"));
    TopicProfile profile;
    QCOMPARE(enhancer.enhanceTopic(QStringLiteral("C++"), {}, &profile).code(),
             ErrorCode::LlmUnavailable);
    // choices 为空。
    server.enqueue(200, QByteArray("{\"choices\":[]}"));
    QCOMPARE(enhancer.enhanceTopic(QStringLiteral("C++"), {}, &profile).code(),
             ErrorCode::LlmUnavailable);

    // 仅有 </think> 关闭标签的推理前缀。
    server.enqueueChat(QStringLiteral("推理过程</think>{\"summary\":\"结果\"}"));
    QString summary;
    QVERIFY(enhancer.summarize(QStringLiteral("x"), {QStringLiteral("证据一")}, &summary).isOk());
    QCOMPARE(summary, QStringLiteral("结果"));

    // JSON 前后带说明文字，容错截取首尾花括号。
    server.enqueueChat(QStringLiteral("说明：{\"summary\":\"容错结果\"} 完"));
    QVERIFY(enhancer.summarize(QStringLiteral("x"), {QStringLiteral("证据一")}, &summary).isOk());
    QCOMPARE(summary, QStringLiteral("容错结果"));
}

void TestDiscoveryLlm::retriesOnRateLimitAndFallsBackToFallbackModel()
{
    FakeLlmServer server;
    QVERIFY(server.start());
    setLlmEnv(server.baseUrl(), QStringLiteral("primary-model"),
              QStringLiteral("fallback-model"), QStringLiteral("test-secret-key"), 3000, 1);
    OpenAiCompatibleEnhancer enhancer = OpenAiCompatibleEnhancer::fromEnvironment();
    QVERIFY(enhancer.available());

    // 主模型：429 + 错误码 1302（退避重试一次）→ 503（重试耗尽）→ 切到 fallback 成功。
    server.enqueue(429, QByteArray("{\"error\":{\"message\":\"rate limited\",\"code\":1302}}"));
    server.enqueue(503, QByteArray("{\"error\":{\"message\":\"upstream\",\"code\":503}}"));
    server.enqueueChat(QStringLiteral("{\"summary\":\"回退成功\"}"));
    QString summary;
    QVERIFY2(enhancer.summarize(QStringLiteral("x"), {QStringLiteral("证据")}, &summary).isOk(),
             "fallback model should succeed after primary failures");
    QCOMPARE(summary, QStringLiteral("回退成功"));
    QCOMPARE(server.requests.size(), 3);
    QCOMPARE(server.requestedModels(),
             QList<QString>({QStringLiteral("primary-model"), QStringLiteral("primary-model"),
                             QStringLiteral("fallback-model")}));

    // 1305 限流后重试成功（不再切换模型）。
    server.requests.clear();
    server.enqueue(429, QByteArray("{\"error\":{\"message\":\"too many requests\",\"code\":1305}}"));
    server.enqueueChat(QStringLiteral("{\"summary\":\"重试成功\"}"));
    QVERIFY(enhancer.summarize(QStringLiteral("x"), {QStringLiteral("证据")}, &summary).isOk());
    QCOMPARE(summary, QStringLiteral("重试成功"));
    QCOMPARE(server.requests.size(), 2);
    QCOMPARE(server.requestedModels(),
             QList<QString>({QStringLiteral("primary-model"), QStringLiteral("primary-model")}));

    // 错误文本不泄露 Key。
    server.requests.clear();
    server.enqueue(401, QByteArray("{\"error\":{\"message\":\"unauthorized\",\"code\":401}}"));
    server.enqueue(401, QByteArray("{\"error\":{\"message\":\"unauthorized\",\"code\":401}}"));
    const AppError denied =
        enhancer.summarize(QStringLiteral("x"), {QStringLiteral("证据")}, &summary);
    QCOMPARE(denied.code(), ErrorCode::LlmUnavailable);
    QVERIFY(!denied.message().contains(QStringLiteral("test-secret-key")));
    QVERIFY(summary.isEmpty());
}

void TestDiscoveryLlm::timeoutAndFailuresFallBackToRulePathInService()
{
    FakeLlmServer server;
    QVERIFY(server.start());
    setLlmEnv(server.baseUrl(), QStringLiteral("primary-model"), QString(),
              QStringLiteral("test-secret-key"), 150, 0);
    OpenAiCompatibleEnhancer enhancer = OpenAiCompatibleEnhancer::fromEnvironment();
    QVERIFY(enhancer.available());

    // 服务器永不响应 → 超时返回 LlmUnavailable，耗时受控，错误不含 Key。
    server.enqueue(200, QByteArray("{}"), -1);
    QElapsedTimer timer;
    timer.start();
    QString summary;
    const AppError timeoutErr =
        enhancer.summarize(QStringLiteral("x"), {QStringLiteral("证据")}, &summary);
    const qint64 elapsed = timer.elapsed();
    QCOMPARE(timeoutErr.code(), ErrorCode::LlmUnavailable);
    QVERIFY(timeoutErr.message().contains(QStringLiteral("超时")));
    QVERIFY(!timeoutErr.message().contains(QStringLiteral("test-secret-key")));
    QVERIFY2(elapsed < 3000, qPrintable(QStringLiteral("timeout took %1 ms").arg(elapsed)));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));

    // 成功路径：真实 OpenAI 兼容 enhancer 接入主题理解（画像/维度/关键词），
    // 所有 LLM 关键词仍是 unverified + source=llm，不覆盖规则路径。
    FakeLlmServer okServer;
    QVERIFY(okServer.start());
    setLlmEnv(okServer.baseUrl());
    OpenAiCompatibleEnhancer okEnhancer = OpenAiCompatibleEnhancer::fromEnvironment();
    QVERIFY(okEnhancer.available());
    okServer.enqueueChat(
        QStringLiteral("{\"primaryDomain\":\"物理学\",\"direction\":\"量子信息\","
                       "\"specificField\":\"量子基础\",\"knowledgeTypes\":[\"量子力学基础\"],"
                       "\"synonyms\":[\"量子物理\"],\"confidence\":0.7}"));
    okServer.enqueueChat(
        QStringLiteral("{\"dimensions\":[{\"key\":\"quantum_exp\",\"name\":\"量子实验\","
                       "\"knowledgeType\":\"实践\",\"weight\":0.8,"
                       "\"seedKeywords\":[\"双缝实验\"]}]}"));
    okServer.enqueueChat(
        QStringLiteral("{\"keywords\":[{\"keyword\":\"量子纠缠\",\"dimension\":\"definition\","
                       "\"relationToRoot\":\"subtopic\",\"knowledgeType\":\"概念\","
                       "\"priority\":0.4,\"reason\":\"增强\",\"language\":\"zh\"}]}"));
    TopicUnderstandingService okService(store, &okEnhancer);
    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("量子力学");
    request.llmEnhanced = true;
    TopicUnderstandingResult result;
    QVERIFY(okService.analyze(request, &result).isOk());
    QVERIFY(result.warnings.isEmpty());
    QCOMPARE(result.profile.generatedBy, QStringLiteral("llm+rule-v1"));
    QCOMPARE(result.profile.primaryDomain, QStringLiteral("物理学"));
    bool foundLlmKeyword = false;
    for (const ExpandedKeyword &kw : result.keywords)
    {
        if (kw.keyword == QStringLiteral("量子纠缠"))
        {
            foundLlmKeyword = true;
            QCOMPARE(kw.source, KeywordSource::Llm);
            QCOMPARE(kw.validationStatus, KeywordValidationStatus::Unverified);
        }
    }
    QVERIFY(foundLlmKeyword);
    bool foundLlmDim = false;
    for (const DiscoveryDimension &dim : result.dimensions)
    {
        if (dim.key == QStringLiteral("quantum_exp"))
        {
            foundLlmDim = true;
            QCOMPARE(dim.origin, QStringLiteral("llm"));
        }
    }
    QVERIFY(foundLlmDim);

    // 失败回落：服务器默认返回 500（每个方法失败），规则路径照常产出多维度关键词。
    FakeLlmServer failServer;
    QVERIFY(failServer.start());
    setLlmEnv(failServer.baseUrl());
    OpenAiCompatibleEnhancer failEnhancer = OpenAiCompatibleEnhancer::fromEnvironment();
    TopicUnderstandingService failService(store, &failEnhancer);
    TopicUnderstandingRequest cppRequest;
    cppRequest.topic = QStringLiteral("C++");
    cppRequest.llmEnhanced = true;
    TopicUnderstandingResult fallback;
    QVERIFY(failService.analyze(cppRequest, &fallback).isOk());
    QCOMPARE(fallback.profile.generatedBy, QStringLiteral("rule-v1"));
    QVERIFY(!fallback.warnings.isEmpty());
    bool warned = false;
    for (const QString &w : fallback.warnings)
        warned = warned || w.contains(QStringLiteral("LLM"));
    QVERIFY(warned);
    bool hasRuleKeyword = false;
    for (const ExpandedKeyword &kw : fallback.keywords)
    {
        if (kw.keyword == QStringLiteral("智能指针"))
            hasRuleKeyword = true;
        QVERIFY(kw.source != KeywordSource::Llm);
    }
    QVERIFY(hasRuleKeyword);
}


void TestDiscoveryLlm::proofreadResourceExtractsValidPointsAndFiltersNoise()
{
    FakeLlmServer server;
    QVERIFY(server.start());
    setLlmEnv(server.baseUrl(), QStringLiteral("primary-model"),
              QStringLiteral("fallback-model"), QStringLiteral("test-secret-key"), 3000, 0);
    OpenAiCompatibleEnhancer enhancer = OpenAiCompatibleEnhancer::fromEnvironment();
    QVERIFY(enhancer.available());

    const QString pageText = QStringLiteral(
        "C++ 智能指针用于自动管理内存。std::shared_ptr 通过引用计数共享所有权。"
        "示例：std::shared_ptr<int> p = std::make_shared<int>(42); "
        "RAII 是资源获取即初始化，对象析构时自动释放资源。");
    QJsonObject valid;
    valid.insert(QStringLiteral("title"), QStringLiteral("智能指针"));
    valid.insert(QStringLiteral("summary"), QStringLiteral("自动管理内存的对象"));
    valid.insert(QStringLiteral("content"), QStringLiteral("智能指针通过 RAII 自动释放内存。"));
    valid.insert(QStringLiteral("example"),
                 QStringLiteral("std::shared_ptr<int> p = std::make_shared<int>(42);"));
    valid.insert(QStringLiteral("evidence"), QStringLiteral("C++ 智能指针用于自动管理内存"));
    valid.insert(QStringLiteral("knowledgeType"), QStringLiteral("概念"));
    valid.insert(QStringLiteral("confidence"), 0.9);
    QJsonObject noise;
    noise.insert(QStringLiteral("title"), QStringLiteral("Navigation Menu"));
    noise.insert(QStringLiteral("summary"), QStringLiteral("导航"));
    noise.insert(QStringLiteral("content"), QStringLiteral("导航菜单"));
    noise.insert(QStringLiteral("evidence"), QStringLiteral("Navigation Menu"));
    QJsonObject fabricated;
    fabricated.insert(QStringLiteral("title"), QStringLiteral("虚构概念"));
    fabricated.insert(QStringLiteral("summary"), QStringLiteral("编造"));
    fabricated.insert(QStringLiteral("content"), QStringLiteral("页面没有的内容"));
    fabricated.insert(QStringLiteral("evidence"), QStringLiteral("这句话根本不在页面里"));
    QJsonObject duplicate = valid;
    duplicate.insert(QStringLiteral("summary"), QStringLiteral("重复条目"));
    QJsonObject badUrl = valid;
    badUrl.insert(QStringLiteral("title"), QStringLiteral("带链接概念"));
    badUrl.insert(QStringLiteral("summary"), QStringLiteral("见 https://evil.example/x"));
    QJsonObject points;
    points.insert(QStringLiteral("points"),
                  QJsonArray{valid, noise, fabricated, duplicate, badUrl});
    server.enqueueChat(QString::fromUtf8(QJsonDocument(points).toJson(QJsonDocument::Compact)));

    QList<ResourceKnowledgePoint> out;
    const AppError err = enhancer.proofreadResource(QStringLiteral("C++"),
                                                    QStringLiteral("C++ 智能指针"), pageText, &out);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(out.size(), 1);
    QCOMPARE(out.at(0).title, QStringLiteral("智能指针"));
    QCOMPARE(out.at(0).summary, QStringLiteral("自动管理内存的对象"));
    QVERIFY(out.at(0).content.contains(QStringLiteral("RAII")));
    QVERIFY(out.at(0).example.contains(QStringLiteral("shared_ptr")));
    QCOMPARE(out.at(0).evidence, QStringLiteral("C++ 智能指针用于自动管理内存"));
    QCOMPARE(out.at(0).knowledgeType, QStringLiteral("概念"));
    QCOMPARE(out.at(0).confidence, 0.9);

    QVERIFY(!server.requests.isEmpty());
    const QByteArray &req = server.requests.last();
    const int idx = req.indexOf("\r\n\r\n");
    QVERIFY(idx > 0);
    const QJsonObject body = QJsonDocument::fromJson(req.mid(idx + 4)).object();
    QCOMPARE(body.value(QStringLiteral("max_tokens")).toInt(), 1800);
    const QJsonArray msgs = body.value(QStringLiteral("messages")).toArray();
    QVERIFY(msgs.size() >= 2);
    QVERIFY(msgs.at(0).toObject().value(QStringLiteral("content")).toString().contains(
        QStringLiteral("知识点")));
    QVERIFY(msgs.at(1).toObject().value(QStringLiteral("content")).toString().contains(
        QStringLiteral("pageText")));

    // 连接自检。
    server.enqueueChat(QStringLiteral("{\"ok\":true,\"message\":\"pong\"}"));
    QString pingMessage;
    const AppError pingErr = enhancer.ping(&pingMessage);
    QVERIFY2(pingErr.isOk(), qPrintable(pingErr.message()));
    QVERIFY(pingMessage.contains(QStringLiteral("primary-model")));
    QVERIFY(!pingMessage.contains(QStringLiteral("test-secret-key")));

    // 页面太短：不发请求，直接返回空列表交由规则抽取。
    const int requestsBefore = server.requests.size();
    QList<ResourceKnowledgePoint> shortOut;
    QVERIFY(enhancer.proofreadResource(QStringLiteral("C++"), QStringLiteral("t"),
                                       QStringLiteral("太短"), &shortOut)
                .isOk());
    QVERIFY(shortOut.isEmpty());
    QCOMPARE(server.requests.size(), requestsBefore);

    // 返回缺少 points 数组 → LlmUnavailable。
    server.enqueueChat(QStringLiteral("{\"foo\":1}"));
    QList<ResourceKnowledgePoint> badOut;
    QCOMPARE(enhancer.proofreadResource(QStringLiteral("C++"), QStringLiteral("t"), pageText,
                                        &badOut)
                 .code(),
             ErrorCode::LlmUnavailable);
    QVERIFY(badOut.isEmpty());
}

void TestDiscoveryLlm::generateLessonParsesStructuredLessonAndRejectsShallow()
{
    FakeLlmServer server;
    QVERIFY(server.start());
    setLlmEnv(server.baseUrl(), QStringLiteral("primary-model"),
              QStringLiteral("fallback-model"), QStringLiteral("test-secret-key"), 3000, 0);
    OpenAiCompatibleEnhancer enhancer = OpenAiCompatibleEnhancer::fromEnvironment();
    QVERIFY(enhancer.available());

    QJsonObject lesson;
    lesson.insert(QStringLiteral("summary"), QStringLiteral("用对象生命周期自动管理资源的技术"));
    lesson.insert(QStringLiteral("content"),
                  QStringLiteral("1. 是什么：RAII 把资源的获取与释放绑定到对象构造与析构上。\n"
                                 "2. 为什么重要：异常路径也能自动释放，避免内存泄漏。\n"
                                 "3. 怎么用：把资源封装进类，构造时获取、析构时释放。"));
    lesson.insert(QStringLiteral("example"),
                  QStringLiteral("class File { FILE *f; public: File(const char *p){f=fopen(p,\"r\");} "
                                 "~File(){if(f)fclose(f);} };"));
    // 模型可能把 pitfalls 写成数组、selfCheck 写成 {question, answer} 对象，必须宽松解析。
    lesson.insert(QStringLiteral("pitfalls"),
                  QJsonArray{QStringLiteral("误区：只靠手动 delete，异常发生时资源泄漏。"),
                             QStringLiteral("误区：把同一裸指针交给两个 shared_ptr。")});
    QJsonObject selfCheck;
    selfCheck.insert(QStringLiteral("question"), QStringLiteral("unique_ptr 离开作用域会发生什么？"));
    selfCheck.insert(QStringLiteral("answer"), QStringLiteral("自动释放所管理的对象。"));
    lesson.insert(QStringLiteral("selfCheck"), selfCheck);
    lesson.insert(QStringLiteral("knowledgeType"), QStringLiteral("概念"));
    server.enqueueChat(QString::fromUtf8(QJsonDocument(lesson).toJson(QJsonDocument::Compact)));

    ResourceKnowledgePoint out;
    const AppError err =
        enhancer.generateLesson(QStringLiteral("C++"), QStringLiteral("RAII"),
                                QStringLiteral("RAII 是资源获取即初始化。"), &out);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(out.title, QStringLiteral("RAII"));
    QCOMPARE(out.summary, QStringLiteral("用对象生命周期自动管理资源的技术"));
    QVERIFY(out.content.contains(QStringLiteral("是什么")));
    QVERIFY2(out.content.contains(QLatin1Char('\n')), "微课正文必须保留多行分点结构");
    QVERIFY(out.example.contains(QStringLiteral("File")));
    QVERIFY(out.pitfalls.contains(QStringLiteral("误区")));
    QVERIFY2(out.pitfalls.contains(QStringLiteral("两个 shared_ptr")), qPrintable(out.pitfalls));
    QVERIFY(out.selfCheck.contains(QStringLiteral("问题：")));
    QVERIFY(out.selfCheck.contains(QStringLiteral("参考答案：")));
    QCOMPARE(out.knowledgeType, QStringLiteral("概念"));

    const QByteArray &req = server.requests.last();
    const int idx = req.indexOf("\r\n\r\n");
    QVERIFY(idx > 0);
    const QJsonObject body = QJsonDocument::fromJson(req.mid(idx + 4)).object();
    QCOMPARE(body.value(QStringLiteral("max_tokens")).toInt(), 1600);
    const QJsonArray msgs = body.value(QStringLiteral("messages")).toArray();
    QVERIFY(msgs.size() >= 2);
    QVERIFY(msgs.at(0).toObject().value(QStringLiteral("content")).toString().contains(
        QStringLiteral("微课")));
    const QString userMsg = msgs.at(1).toObject().value(QStringLiteral("content")).toString();
    QVERIFY(userMsg.contains(QStringLiteral("RAII")));
    QVERIFY(userMsg.contains(QStringLiteral("hints")));

    // 过短/缺字段的返回被判为失败，调用方回落资料摘要展示。
    server.enqueueChat(QStringLiteral("{\"summary\":\"太短\",\"content\":\"只有一句\"}"));
    ResourceKnowledgePoint shallow;
    QCOMPARE(enhancer.generateLesson(QStringLiteral("C++"), QStringLiteral("RAII"), QString(),
                                     &shallow)
                 .code(),
             ErrorCode::LlmUnavailable);
    QVERIFY(shallow.content.isEmpty());

    // 包含未提供的 URL → 拒绝。
    QJsonObject withUrl = lesson;
    withUrl.insert(QStringLiteral("content"),
                   withUrl.value(QStringLiteral("content")).toString()
                       + QStringLiteral(" 详见 https://evil.example/x"));
    server.enqueueChat(QString::fromUtf8(QJsonDocument(withUrl).toJson(QJsonDocument::Compact)));
    QCOMPARE(enhancer.generateLesson(QStringLiteral("C++"), QStringLiteral("RAII"), QString(),
                                     &shallow)
                 .code(),
             ErrorCode::LlmUnavailable);
}

void TestDiscoveryLlm::llmConfigStoreRoundTripAndEnvOverride()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppPaths::setOverrideRoot(dir.path());
    clearLlmEnv();

    const LlmSettings defaults = LlmConfigStore::defaults();
    QVERIFY(!defaults.config.enabled);
    QVERIFY(defaults.config.baseUrl.contains(QStringLiteral("bigmodel.cn")));
    QCOMPARE(defaults.config.model, QStringLiteral("glm-4-flash-250414"));
    QVERIFY(!LlmConfigStore::hasEnvironmentApiKey());
    QString note;
    QVERIFY(LlmConfigStore::makeEnhancer(&note) == nullptr);
    QVERIFY(!note.isEmpty());

    LlmSettings saved = defaults;
    saved.config.enabled = true;
    saved.config.baseUrl = QStringLiteral("http://127.0.0.1:9/v1");
    saved.config.model = QStringLiteral("m1");
    saved.config.fallbackModel = QStringLiteral("m2");
    saved.apiKey = QStringLiteral("must-not-be-persisted");
    QString saveError;
    QVERIFY2(LlmConfigStore::save(saved, &saveError), qPrintable(saveError));

    // 安全约束（E12-R-B 决策 #4）：Key 绝不写入 llm.json，即使调用方传入了 apiKey。
    {
        QFile cfg(LlmConfigStore::configPath());
        QVERIFY(cfg.open(QIODevice::ReadOnly));
        const QByteArray raw = cfg.readAll();
        cfg.close();
        QVERIFY(!raw.contains("must-not-be-persisted"));
        QVERIFY(!raw.contains("apiKey"));
    }
    QVERIFY(!LlmConfigStore::hasEnvironmentApiKey());
    QVERIFY(LlmConfigStore::load().apiKey.isEmpty());

    // 只有环境变量能提供 Key；非敏感配置仍从 llm.json 正确回读。
    qputenv("KF_LLM_API_KEY", "env-secret-key");
    const LlmSettings loaded = LlmConfigStore::load();
    QVERIFY(loaded.config.enabled);
    QCOMPARE(loaded.config.baseUrl, QStringLiteral("http://127.0.0.1:9/v1"));
    QCOMPARE(loaded.config.model, QStringLiteral("m1"));
    QCOMPARE(loaded.config.fallbackModel, QStringLiteral("m2"));
    QCOMPARE(loaded.apiKey, QStringLiteral("env-secret-key"));
    QVERIFY(LlmConfigStore::hasEnvironmentApiKey());

    auto enhancer = LlmConfigStore::makeEnhancer(&note);
    QVERIFY(enhancer != nullptr);
    QVERIFY(enhancer->available());
    QCOMPARE(enhancer->configuredModel(), QStringLiteral("m1"));
    QVERIFY(note.isEmpty());

    // 环境变量 Key 也不会被 save() 写入配置文件。
    QVERIFY2(LlmConfigStore::save(loaded, &saveError), qPrintable(saveError));
    {
        QFile cfg(LlmConfigStore::configPath());
        QVERIFY(cfg.open(QIODevice::ReadOnly));
        const QByteArray raw = cfg.readAll();
        cfg.close();
        QVERIFY(!raw.contains("env-secret-key"));
        QVERIFY(!raw.contains("apiKey"));
    }

    // 环境变量覆盖本机配置（便于 CI / 临时切换模型）。
    qputenv("KF_LLM_MODEL", "env-model");
    QCOMPARE(LlmConfigStore::load().config.model, QStringLiteral("env-model"));
    qputenv("KF_LLM_ENABLED", "0");
    QVERIFY(!LlmConfigStore::load().config.enabled);
    QVERIFY(LlmConfigStore::makeEnhancer(&note) == nullptr);

    clearLlmEnv();
    AppPaths::clearOverrideRoot();
}

namespace
{

class FakeProofreadEnhancer : public ISemanticEnhancer
{
public:
    bool available() const override { return true; }
    QString name() const override { return QStringLiteral("fake-proofread"); }
    AppError enhanceTopic(const QString &, const QStringList &, TopicProfile *) const override
    {
        return AppError::ok();
    }
    AppError suggestDimensions(const TopicProfile &, QList<DiscoveryDimension> *) const override
    {
        return AppError::ok();
    }
    AppError suggestKeywords(const TopicProfile &, const QList<ExpandedKeyword> &,
                             QList<ExpandedKeyword> *) const override
    {
        return AppError::ok();
    }
    AppError summarize(const QString &, const QStringList &, QString *) const override
    {
        return AppError::ok();
    }
    AppError suggestRelations(const QList<SemanticNodeRef> &,
                              QList<SemanticRelationSuggestion> *) const override
    {
        return AppError::ok();
    }
    AppError proofreadResource(const QString &parentTopic, const QString &,
                               const QString &pageText,
                               QList<ResourceKnowledgePoint> *out) const override
    {
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null output"));
        out->clear();
        if (parentTopic.isEmpty())
        {
            ResourceKnowledgePoint overview;
            overview.title = QStringLiteral("C++ 总览");
            overview.summary = QStringLiteral("C++ 学习总览");
            overview.content = QStringLiteral("C++ 包含智能指针与 RAII 等核心概念。");
            overview.example = QStringLiteral("std::shared_ptr<int> p;");
            overview.evidence = QStringLiteral("- 智能指针：自动管理内存");
            overview.confidence = 0.8;
            out->append(overview);
            return AppError::ok();
        }
        if (!pageText.contains(QStringLiteral("智能指针")))
            return AppError::ok();
        ResourceKnowledgePoint p1;
        p1.title = QStringLiteral("智能指针");
        p1.summary = QStringLiteral("自动管理内存的对象");
        p1.content = QStringLiteral("智能指针通过 RAII 自动释放内存。");
        p1.example = QStringLiteral("std::shared_ptr<int> p = std::make_shared<int>(42);");
        p1.pitfalls = QStringLiteral("不要用两个 shared_ptr 分别接管同一裸指针。");
        p1.selfCheck = QStringLiteral("问题：shared_ptr 何时释放对象？参考答案：引用计数归零时。");
        p1.evidence = QStringLiteral("智能指针用于自动管理内存");
        p1.confidence = 0.85;
        out->append(p1);
        ResourceKnowledgePoint p2;
        p2.title = QStringLiteral("RAII");
        p2.summary = QStringLiteral("资源获取即初始化");
        p2.content = QStringLiteral("RAII 在对象构造时获取资源，析构时释放。");
        p2.evidence = QStringLiteral("RAII 是资源获取即初始化");
        p2.confidence = 0.8;
        out->append(p2);
        return AppError::ok();
    }

    mutable int lessonCalls = 0;
    AppError generateLesson(const QString &, const QString &name, const QString &,
                            ResourceKnowledgePoint *out) const override
    {
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null output"));
        ++lessonCalls;
        out->title = name;
        out->summary = name + QStringLiteral("：一句话定义");
        out->content = QStringLiteral(
            "1. 是什么：%1 是 %2 学习体系中的核心概念，用来解决一类具体问题。\n"
            "2. 为什么重要：不理解它，后续的进阶内容会缺少基础，遇到问题时也无法判断该用哪种做法。\n"
            "3. 核心原理与使用步骤：先明确它的输入与输出，再按「定义 → 适用场景 → 操作步骤 → 验证结果」的顺序理解；"
            "实际使用时先写最小示例验证，再逐步加入边界情况。")
                           .arg(name, QStringLiteral("C++"));
        out->example = QStringLiteral(
            "示例场景：写一个最小程序，只保留 %1 的关键步骤，运行后观察输出并解释每一步在做什么。")
                           .arg(name);
        out->pitfalls = QStringLiteral("常见误区：只背结论不理解原理，换一个场景就不会用。");
        out->selfCheck = QStringLiteral("问题：%1 解决什么问题？参考答案：结合它适用的场景与边界条件说明。")
                             .arg(name);
        out->knowledgeType = QStringLiteral("概念");
        out->confidence = 0.78;
        return AppError::ok();
    }
};

} // namespace

void TestDiscoveryLlm::generatedLessonIsStoredAndReused()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppPaths::setOverrideRoot(dir.path());
    Database db(QStringLiteral("kf-lesson-store-test"));
    QVERIFY(db.open(dir.path() + QStringLiteral("/lesson.db")).isOk());
    SubjectService subjects(db);
    qint64 subjectId = 0;
    QVERIFY(subjects.create(QStringLiteral("C++"), QStringLiteral("C++"), QString(), &subjectId)
                .isOk());
    KnowledgeService knowledge(db);
    qint64 knowledgeId = 0;
    QVERIFY(knowledge
                .create(subjectId, QStringLiteral("智能指针"),
                        QStringLiteral("知识发现候选（任务主题：C++）"), QString(), &knowledgeId)
                .isOk());
    QVERIFY(knowledgeId > 0);

    LearningContentService contentService(db);
    auto enhancer = std::make_shared<FakeProofreadEnhancer>();

    domain::LearningContent content;
    bool generated = false;
    const AppError err =
        contentService.generateLesson(knowledgeId, enhancer, &content, &generated);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QVERIFY(generated);
    QCOMPARE(enhancer->lessonCalls, 1);
    QCOMPARE(content.title, QStringLiteral("智能指针"));
    QVERIFY(content.fromNodeContent);
    QVERIFY(content.content.contains(QStringLiteral("是什么")));
    QVERIFY(content.content.contains(QStringLiteral("常见误区")));
    QVERIFY(content.content.contains(QStringLiteral("自测")));
    QVERIFY(content.example.contains(QStringLiteral("最小程序")));

    KnowledgeRepository repo(db);
    KnowledgeNode stored;
    QVERIFY(repo.findNode(knowledgeId, &stored).isOk());
    QCOMPARE(stored.contentOrigin, QStringLiteral("model_generated"));
    QVERIFY(stored.description.contains(QStringLiteral("一句话定义")));
    QVERIFY(!stored.description.startsWith(QStringLiteral("知识发现候选")));
    QVERIFY(stored.content.contains(QStringLiteral("核心原理与使用步骤")));

    // 已有实质微课：再次请求不再调用模型。
    domain::LearningContent again;
    bool regenerated = true;
    QVERIFY(contentService.generateLesson(knowledgeId, enhancer, &again, &regenerated).isOk());
    QVERIFY(!regenerated);
    QCOMPARE(enhancer->lessonCalls, 1);

    // 空正文 + 通用占位简介 → 需要生成；模型不可用时返回 LlmUnavailable 且不改库。
    qint64 emptyId = 0;
    QVERIFY(knowledge
                .create(subjectId, QStringLiteral("虚函数表"),
                        QStringLiteral("知识发现候选（任务主题：C++）"), QString(), &emptyId)
                .isOk());
    KnowledgeNode before;
    QVERIFY(repo.findNode(emptyId, &before).isOk());
    QVERIFY(!LearningContentService::hasLessonContent(before));
    domain::LearningContent none;
    bool noneGenerated = true;
    QCOMPARE(contentService.generateLesson(emptyId, nullptr, &none, &noneGenerated).code(),
             ErrorCode::LlmUnavailable);
    QVERIFY(!noneGenerated);
    KnowledgeNode unchanged;
    QVERIFY(repo.findNode(emptyId, &unchanged).isOk());
    QVERIFY(unchanged.content.trimmed().isEmpty());

    db.close();
    AppPaths::clearOverrideRoot();
}

void TestDiscoveryLlm::engineUsesProofreadPointsWithContentAndOverview()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppPaths::setOverrideRoot(dir.path());
    Database db(QStringLiteral("kf-llm-engine-test"));
    QVERIFY(db.open(dir.path() + QStringLiteral("/engine.db")).isOk());
    SubjectService subjects(db);
    qint64 subjectId = 0;
    QVERIFY(subjects.create(QStringLiteral("C++"), QStringLiteral("C++"), QString(), &subjectId).isOk());

    DiscoveryRepository repo(db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    task.language = QStringLiteral("zh");
    task.configJson = QStringLiteral(
        "{\"language\":\"zh\",\"maxDepth\":2,\"maxNodes\":20,\"maxPages\":10,"
        "\"maxTotalQueries\":20,\"maxQueriesPerNode\":2,\"maxResultsPerQuery\":2,"
        "\"staleRoundsToStop\":3,\"useLlmEnhancement\":true}");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());
    DiscoveryNodeRecord root;
    root.taskId = taskId;
    root.subjectId = subjectId;
    root.keyword = QStringLiteral("C++");
    root.normalizedKeyword = QStringLiteral("c++");
    root.depth = 0;
    root.priority = 1.0;
    root.status = DiscoveryNodeStatus::Pending;
    root.sourceOrigin = QStringLiteral("root");
    qint64 rootId = 0;
    bool inserted = false;
    QVERIFY(repo.addNode(root, &rootId, &inserted).isOk());

    DiscoverySourceCallbacks cb;
    cb.enhancer = std::make_shared<FakeProofreadEnhancer>();
    cb.search = [](const QString &keyword, const QString &, int, const QStringList &,
                   CancellationToken, QList<SearchResultItem> *out) -> AppError {
        out->clear();
        if (keyword == QStringLiteral("C++"))
        {
            SearchResultItem item;
            item.providerId = QStringLiteral("fixture");
            item.sourceName = QStringLiteral("Fixture Docs");
            item.sourceType = QStringLiteral("official_docs");
            item.title = QStringLiteral("C++ 智能指针");
            item.url = QUrl(QStringLiteral("https://docs.test/cpp"));
            item.snippet = QStringLiteral("fixture");
            out->append(item);
        }
        return AppError::ok();
    };
    cb.fetch = [](const QString &, CancellationToken, QString *content, QString *title,
                  QString *effectiveUrl) -> AppError {
        *content = QStringLiteral(
            "<html><body><h1>C++</h1><nav>Navigation Menu</nav>"
            "<p>智能指针用于自动管理内存，RAII 是资源获取即初始化。</p></body></html>");
        if (title)
            *title = QStringLiteral("C++ 智能指针");
        if (effectiveUrl)
            *effectiveUrl = QStringLiteral("https://docs.test/cpp");
        return AppError::ok();
    };

    KnowledgeDiscoveryEngine engine(db, cb);
    DiscoveryRunSummary summary;
    const AppError err =
        engine.run(taskId, std::make_shared<DiscoveryControl>(), nullptr, &summary);
    QVERIFY2(err.isOk(), qPrintable(err.message()));

    QList<KnowledgeNode> nodes;
    KnowledgeRepository knowledge(db);
    QVERIFY(knowledge.listNodes(subjectId, &nodes).isOk());
    bool hasSmart = false;
    bool hasOverview = false;
    for (const KnowledgeNode &n : nodes)
    {
        QVERIFY2(n.name != QStringLiteral("Navigation Menu"),
                 "LLM 校对模式不得把导航标题当作知识点");
        if (n.name == QStringLiteral("智能指针"))
        {
            hasSmart = true;
            QCOMPARE(n.description, QStringLiteral("自动管理内存的对象"));
            QVERIFY(n.content.contains(QStringLiteral("RAII")));
            QVERIFY(n.content.contains(QStringLiteral("示例")));
            QVERIFY(n.content.contains(QStringLiteral("shared_ptr")));
            QVERIFY(n.content.contains(QStringLiteral("常见误区")));
            QVERIFY(n.content.contains(QStringLiteral("自测")));
            QVERIFY(n.content.contains(QStringLiteral("参考答案")));
            QCOMPARE(n.contentOrigin, QStringLiteral("model_generated"));
        }
        if (n.name == QStringLiteral("C++"))
        {
            hasOverview = true;
            QVERIFY(!n.content.trimmed().isEmpty());
            QVERIFY(n.description != QStringLiteral("知识发现候选（任务主题：C++）"));
        }
    }
    QVERIFY2(hasSmart, "应生成带正文的智能指针知识点");
    QVERIFY2(hasOverview, "根主题应获得 LLM 总览内容");

    db.close();
    AppPaths::clearOverrideRoot();
}

QTEST_MAIN(TestDiscoveryLlm)
#include "test_discovery_llm.moc"
