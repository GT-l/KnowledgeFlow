#include "Infrastructure/OpenAiCompatibleEnhancer.h"

#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVector>

#include <cmath>
#include <utility>

#include "Domain/Relation.h"
#include "Domain/TeachingStrategy.h"
#include "Infrastructure/NullSemanticEnhancer.h"

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::DiscoveryDimension;
using domain::ErrorCode;
using domain::ExpandedKeyword;
using domain::KeywordRelationKind;
using domain::KeywordSource;
using domain::KeywordValidationStatus;
using domain::LlmConfig;
using domain::SemanticNodeRef;
using domain::SemanticRelationSuggestion;
using domain::TopicProfile;

namespace
{

AppError llmUnavailable(const QString &message)
{
    return AppError(ErrorCode::LlmUnavailable, QStringLiteral("LLM 增强不可用：%1").arg(message));
}

bool envTruthy(const QByteArray &raw)
{
    const QString v = QString::fromLatin1(raw).trimmed().toLower();
    return v == QStringLiteral("1") || v == QStringLiteral("true") || v == QStringLiteral("yes")
           || v == QStringLiteral("on");
}

QString envString(const char *name)
{
    return QString::fromUtf8(qgetenv(name)).trimmed();
}

int envInt(const char *name, int defaultValue, int minimum, int maximum)
{
    const QString raw = envString(name);
    if (raw.isEmpty())
        return defaultValue;
    bool ok = false;
    const int v = raw.toInt(&ok);
    if (!ok)
        return defaultValue;
    return qBound(minimum, v, maximum);
}

QString stripThinkAndFence(const QString &raw)
{
    QString s = raw;
    static const QRegularExpression thinkBlock(QStringLiteral("<think>[\\s\\S]*?</think>"),
                                               QRegularExpression::CaseInsensitiveOption);
    s.remove(thinkBlock);
    // 模型可能只输出关闭标签前的推理内容：取最后一个 </think> 之后的部分。
    const int closeIdx = s.lastIndexOf(QStringLiteral("</think>"), -1, Qt::CaseInsensitive);
    if (closeIdx >= 0)
        s = s.mid(closeIdx + 8);
    static const QRegularExpression openTag(QStringLiteral("<think>"),
                                            QRegularExpression::CaseInsensitiveOption);
    s.remove(openTag);
    s = s.trimmed();

    static const QRegularExpression fenceStart(
        QStringLiteral("^```[a-zA-Z0-9_-]*\\s*\\n?"));
    s.remove(fenceStart);
    if (s.endsWith(QStringLiteral("```")))
        s.chop(3);
    return s.trimmed();
}

bool parseJsonObjectTolerant(const QString &content, QJsonObject *outObject)
{
    if (outObject)
        *outObject = QJsonObject();
    const QString cleaned = stripThinkAndFence(content);
    if (cleaned.isEmpty())
        return false;
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(cleaned.toUtf8(), &err);
    if (err.error == QJsonParseError::NoError && doc.isObject())
    {
        if (outObject)
            *outObject = doc.object();
        return true;
    }
    // 容错：截取首尾花括号之间的 JSON（模型偶尔附加前缀/后缀说明）。
    const int first = cleaned.indexOf(QLatin1Char('{'));
    const int last = cleaned.lastIndexOf(QLatin1Char('}'));
    if (first >= 0 && last > first)
    {
        const QByteArray slice = cleaned.mid(first, last - first + 1).toUtf8();
        QJsonDocument sliceDoc = QJsonDocument::fromJson(slice, &err);
        if (err.error == QJsonParseError::NoError && sliceDoc.isObject())
        {
            if (outObject)
                *outObject = sliceDoc.object();
            return true;
        }
    }
    return false;
}

QStringList extractUrls(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("https?://[^\\s\\\"'<>)\\]]+"),
                                       QRegularExpression::CaseInsensitiveOption);
    QStringList urls;
    QRegularExpressionMatchIterator it = re.globalMatch(text);
    while (it.hasNext())
        urls.append(it.next().captured(0));
    return urls;
}

/// 禁止输出输入证据中不存在的 URL（allowedLower 为空表示任何 URL 都不允许）。
bool hasForbiddenUrl(const QString &text, const QStringList &allowedLower)
{
    const QStringList urls = extractUrls(text);
    if (urls.isEmpty())
        return false;
    QString joined = allowedLower.join(QLatin1Char('\n'));
    for (QString url : urls)
    {
        // 去掉句末标点（如中文句号/逗号/右括号），避免把标点算进 URL 比对。
        while (!url.isEmpty())
        {
            const QChar c = url.at(url.size() - 1);
            if (c == QLatin1Char('.') || c == QLatin1Char(',') || c == QLatin1Char(';')
                || c == QLatin1Char(':') || c == QLatin1Char('!') || c == QLatin1Char('?')
                || c == QLatin1Char(')') || c == QLatin1Char(']') || c == QLatin1Char('}')
                || c == QChar(0x3002) || c == QChar(0xFF0C) || c == QChar(0xFF1B)
                || c == QChar(0xFF1A) || c == QChar(0xFF01) || c == QChar(0xFF1F)
                || c == QChar(0x3001))
                url.chop(1);
            else
                break;
        }
        if (!url.isEmpty() && !joined.contains(url.toLower()))
            return true;
    }
    return false;
}

QStringList boundedStringList(const QJsonObject &obj, const QString &key, int maxItems,
                              int maxLength)
{
    QStringList result;
    const QJsonArray arr = obj.value(key).toArray();
    for (const QJsonValue &v : arr)
    {
        if (!v.isString())
            continue;
        const QString s = v.toString().trimmed();
        if (s.isEmpty() || s.size() > maxLength * 4)
            continue;
        if (!result.contains(s))
            result.append(s.left(maxLength));
        if (result.size() >= maxItems)
            break;
    }
    return result;
}

bool anyStringFieldHasForbiddenUrl(const QJsonObject &obj, const QStringList &allowedLower)
{
    for (auto it = obj.begin(); it != obj.end(); ++it)
    {
        if (it.value().isString())
        {
            if (hasForbiddenUrl(it.value().toString(), allowedLower))
                return true;
        }
        else if (it.value().isArray())
        {
            const QJsonArray arr = it.value().toArray();
            for (const QJsonValue &v : arr)
            {
                if (v.isString() && hasForbiddenUrl(v.toString(), allowedLower))
                    return true;
            }
        }
    }
    return false;
}

struct HttpResult
{
    bool completed = false;
    int status = 0;
    QByteArray body;
    QString failure; // 网络/超时等非 HTTP 错误说明（不含密钥）
    qint64 errorCode = 0; // OpenAI 兼容 error.code（如 1302/1305 限流）
};

HttpResult postJson(const QUrl &url, const QByteArray &payload,
                    const QHash<QString, QString> &headers, int timeoutMs)
{
    HttpResult result;
    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it)
        request.setRawHeader(it.key().toLatin1(), it.value().toUtf8());
    request.setRawHeader("Accept", "application/json");

    QNetworkReply *reply = manager.post(request, payload);
    QEventLoop loop;
    QTimer timeoutTimer;
    timeoutTimer.setSingleShot(true);
    bool timedOut = false;
    bool tooLarge = false;
    QByteArray body;
    qint64 received = 0;
    const qint64 maxBytes = 2 * 1024 * 1024;

    QObject::connect(&timeoutTimer, &QTimer::timeout, &loop, [&]() {
        timedOut = true;
        reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&]() {
        if (tooLarge)
            return;
        const QByteArray chunk = reply->readAll();
        received += chunk.size();
        body.append(chunk);
        if (received > maxBytes)
        {
            tooLarge = true;
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timeoutTimer.start(qBound(10, timeoutMs, 120000));
    loop.exec();
    timeoutTimer.stop();

    if (!tooLarge && reply->isOpen())
    {
        const QByteArray trailing = reply->readAll();
        received += trailing.size();
        body.append(trailing);
    }
    result.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    result.body = body;
    const QNetworkReply::NetworkError netError = reply->error();
    reply->deleteLater();

    if (tooLarge)
    {
        result.failure = QStringLiteral("响应超过 %1 字节").arg(maxBytes);
        return result;
    }
    if (timedOut)
    {
        result.failure = QStringLiteral("请求超时（%1 ms）").arg(timeoutMs);
        return result;
    }
    if (result.status >= 400)
    {
        result.completed = true;
        const QJsonDocument doc = QJsonDocument::fromJson(result.body);
        if (doc.isObject())
        {
            const QJsonObject errObj = doc.object().value(QStringLiteral("error")).toObject();
            const QJsonValue codeVal = errObj.value(QStringLiteral("code"));
            if (codeVal.isDouble())
                result.errorCode = static_cast<qint64>(codeVal.toDouble());
            else if (codeVal.isString())
                result.errorCode = codeVal.toString().toLongLong();
            if (result.errorCode == 0)
            {
                const QJsonValue rootCode = doc.object().value(QStringLiteral("code"));
                if (rootCode.isDouble())
                    result.errorCode = static_cast<qint64>(rootCode.toDouble());
                else if (rootCode.isString())
                    result.errorCode = rootCode.toString().toLongLong();
            }
        }
        return result;
    }
    if (netError != QNetworkReply::NoError || result.status <= 0)
    {
        result.failure = QStringLiteral("网络错误（%1）").arg(static_cast<int>(netError));
        return result;
    }
    result.completed = true;
    return result;
}

bool isRateLimit(const HttpResult &r)
{
    return r.status == 429 || r.errorCode == 1302 || r.errorCode == 1305;
}

} // namespace

LlmConfig OpenAiCompatibleEnhancer::configFromEnvironment(QString *apiKeyOut, QString *noteOut)
{
    if (apiKeyOut)
        apiKeyOut->clear();
    if (noteOut)
        noteOut->clear();

    LlmConfig config;
    config.enabled = enabledInEnvironment();
    config.baseUrl = envString("KF_LLM_BASE_URL");
    config.model = envString("KF_LLM_MODEL");
    config.fallbackModel = envString("KF_LLM_FALLBACK_MODEL");
    config.timeoutMs = envInt("KF_LLM_TIMEOUT_MS", 20000, 50, 120000);
    config.maxRetries = envInt("KF_LLM_MAX_RETRIES", 2, 0, 5);
    const QString apiKey = envString("KF_LLM_API_KEY");
    if (apiKeyOut)
        *apiKeyOut = apiKey;

    if (noteOut)
    {
        if (!config.enabled)
            *noteOut = QStringLiteral("LLM 未启用（默认关闭，使用规则算法）");
        else if (apiKey.isEmpty() || config.baseUrl.isEmpty() || config.model.isEmpty())
            *noteOut = QStringLiteral("LLM 配置不完整（缺少 API Key / Base URL / 模型），使用规则算法");
        else
            noteOut->clear();
    }
    return config;
}

bool OpenAiCompatibleEnhancer::enabledInEnvironment()
{
    return envTruthy(qgetenv("KF_LLM_ENABLED"));
}

OpenAiCompatibleEnhancer OpenAiCompatibleEnhancer::fromEnvironment()
{
    QString apiKey;
    const LlmConfig config = configFromEnvironment(&apiKey, nullptr);
    return OpenAiCompatibleEnhancer(config, apiKey);
}

OpenAiCompatibleEnhancer::OpenAiCompatibleEnhancer(LlmConfig config, QString apiKey)
    : m_config(std::move(config))
    , m_apiKey(std::move(apiKey))
{
}

bool OpenAiCompatibleEnhancer::available() const
{
    if (!m_config.enabled)
        return false;
    if (m_apiKey.trimmed().isEmpty() || m_config.baseUrl.trimmed().isEmpty()
        || m_config.model.trimmed().isEmpty())
    {
        return false;
    }
    const QUrl url(m_config.baseUrl.trimmed());
    return url.isValid()
           && (url.scheme() == QStringLiteral("http") || url.scheme() == QStringLiteral("https"))
           && !url.host().isEmpty();
}

QString OpenAiCompatibleEnhancer::name() const
{
    return QStringLiteral("openai-compatible");
}

AppError OpenAiCompatibleEnhancer::chatJson(const QString &systemPrompt,
                                            const QString &userPrompt,
                                            QJsonObject *outObject, int maxTokens) const
{
    if (outObject)
        *outObject = QJsonObject();
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));

    QString base = m_config.baseUrl.trimmed();
    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    const QUrl url(base + QStringLiteral("/chat/completions"));
    if (!url.isValid())
        return llmUnavailable(QStringLiteral("Base URL 无效"));

    QHash<QString, QString> headers;
    headers.insert(QStringLiteral("Content-Type"), QStringLiteral("application/json"));
    if (!m_apiKey.trimmed().isEmpty())
        headers.insert(QStringLiteral("Authorization"), QStringLiteral("Bearer %1").arg(m_apiKey));

    QStringList models;
    models.append(m_config.model.trimmed());
    const QString fallback = m_config.fallbackModel.trimmed();
    if (!fallback.isEmpty() && fallback != models.first())
        models.append(fallback);

    const int maxRetries = qBound(0, m_config.maxRetries, 5);
    const int timeoutMs = qBound(50, m_config.timeoutMs, 120000);
    AppError lastError = llmUnavailable(QStringLiteral("未获取到有效响应"));

    for (const QString &model : models)
    {
        QJsonObject payload;
        payload.insert(QStringLiteral("model"), model);
        payload.insert(QStringLiteral("temperature"), 0.2);
        payload.insert(QStringLiteral("stream"), false);
        QJsonArray messages;
        QJsonObject sysMsg;
        sysMsg.insert(QStringLiteral("role"), QStringLiteral("system"));
        sysMsg.insert(QStringLiteral("content"), systemPrompt);
        messages.append(sysMsg);
        QJsonObject userMsg;
        userMsg.insert(QStringLiteral("role"), QStringLiteral("user"));
        userMsg.insert(QStringLiteral("content"), userPrompt);
        messages.append(userMsg);
        payload.insert(QStringLiteral("messages"), messages);
        payload.insert(QStringLiteral("max_tokens"), qBound(64, maxTokens, 4096));
        QJsonObject responseFormat;
        responseFormat.insert(QStringLiteral("type"), QStringLiteral("json_object"));
        payload.insert(QStringLiteral("response_format"), responseFormat);
        const QByteArray payloadBytes = QJsonDocument(payload).toJson(QJsonDocument::Compact);

        for (int attempt = 0; attempt <= maxRetries; ++attempt)
        {
            const HttpResult result = postJson(url, payloadBytes, headers, timeoutMs);
            if (result.completed && result.status >= 200 && result.status < 300)
            {
                const QJsonDocument doc = QJsonDocument::fromJson(result.body);
                if (!doc.isObject())
                {
                    lastError = llmUnavailable(QStringLiteral("响应不是 JSON 对象"));
                    break;
                }
                const QJsonArray choices =
                    doc.object().value(QStringLiteral("choices")).toArray();
                if (choices.isEmpty())
                {
                    lastError = llmUnavailable(QStringLiteral("响应缺少 choices"));
                    break;
                }
                const QJsonObject message =
                    choices.at(0).toObject().value(QStringLiteral("message")).toObject();
                const QString content = message.value(QStringLiteral("content")).toString();
                if (content.trimmed().isEmpty())
                {
                    lastError = llmUnavailable(QStringLiteral("模型返回空内容"));
                    break;
                }
                QJsonObject parsed;
                if (!parseJsonObjectTolerant(content, &parsed))
                {
                    lastError = llmUnavailable(QStringLiteral("模型返回内容不是有效 JSON"));
                    break;
                }
                if (outObject)
                    *outObject = parsed;
                return AppError::ok();
            }

            if (result.completed && result.status >= 400)
            {
                if (isRateLimit(result))
                {
                    lastError = llmUnavailable(
                        QStringLiteral("请求被限流（HTTP %1%2）")
                            .arg(result.status)
                            .arg(result.errorCode > 0
                                     ? QStringLiteral("，错误码 %1").arg(result.errorCode)
                                     : QString()));
                    if (attempt < maxRetries)
                    {
                        QThread::msleep(static_cast<unsigned long>(30 * (attempt + 1)));
                        continue;
                    }
                    break;
                }
                if (result.status >= 500)
                {
                    lastError = llmUnavailable(
                        QStringLiteral("服务端错误（HTTP %1）").arg(result.status));
                    if (attempt < maxRetries)
                    {
                        QThread::msleep(static_cast<unsigned long>(30 * (attempt + 1)));
                        continue;
                    }
                    break;
                }
                lastError = llmUnavailable(
                    QStringLiteral("请求被拒绝（HTTP %1）").arg(result.status));
                break;
            }

            lastError = llmUnavailable(result.failure.isEmpty() ? QStringLiteral("网络错误")
                                                                : result.failure);
            if (attempt < maxRetries)
            {
                QThread::msleep(static_cast<unsigned long>(30 * (attempt + 1)));
                continue;
            }
            break;
        }
    }
    return lastError;
}

AppError OpenAiCompatibleEnhancer::enhanceTopic(const QString &topic,
                                                const QStringList &sourceCategories,
                                                TopicProfile *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("topic profile output is null"));
    *out = TopicProfile();
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));

    const QString systemPrompt = QStringLiteral(
        "你是学习知识发现系统的语义增强器。只输出一个 JSON 对象，不要输出解释、Markdown 或 URL，"
        "不要编造来源或证据。字段：primaryDomain(string)、direction(string)、specificField(string)、"
        "knowledgeTypes(string[])、relatedFields(string[])、synonyms(string[])、englishNames(string[])、"
        "abbreviations(string[])、broader(string[])、narrower(string[])、adjacent(string[])、"
        "basics(string[])、advanced(string[])、practical(string[])、confusable(string[])、"
        "confidence(0-1)。");
    QJsonObject req;
    req.insert(QStringLiteral("topic"), topic);
    QJsonArray cats;
    for (const QString &c : sourceCategories)
        cats.append(c);
    req.insert(QStringLiteral("sourceCategories"), cats);
    const QString userPrompt = QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact));

    QJsonObject obj;
    const AppError err = chatJson(systemPrompt, userPrompt, &obj);
    if (!err.isOk())
        return err;

    const QStringList knownKeys = {
        QStringLiteral("primaryDomain"), QStringLiteral("direction"), QStringLiteral("specificField"),
        QStringLiteral("knowledgeTypes"), QStringLiteral("relatedFields"), QStringLiteral("synonyms"),
        QStringLiteral("englishNames"), QStringLiteral("abbreviations"), QStringLiteral("broader"),
        QStringLiteral("narrower"), QStringLiteral("adjacent"), QStringLiteral("basics"),
        QStringLiteral("advanced"), QStringLiteral("practical"), QStringLiteral("confusable")};
    bool anyKnown = false;
    for (const QString &key : knownKeys)
    {
        if (obj.contains(key))
        {
            anyKnown = true;
            break;
        }
    }
    if (!anyKnown)
        return llmUnavailable(QStringLiteral("返回缺少主题画像字段"));
    if (anyStringFieldHasForbiddenUrl(obj, QStringList()))
        return llmUnavailable(QStringLiteral("输出包含未提供的 URL，已拒绝"));

    TopicProfile profile;
    profile.topic = topic;
    profile.primaryDomain = obj.value(QStringLiteral("primaryDomain")).toString().trimmed();
    profile.direction = obj.value(QStringLiteral("direction")).toString().trimmed();
    profile.specificField = obj.value(QStringLiteral("specificField")).toString().trimmed();
    profile.knowledgeTypes =
        boundedStringList(obj, QStringLiteral("knowledgeTypes"), 20, 80);
    profile.relatedFields =
        boundedStringList(obj, QStringLiteral("relatedFields"), 20, 80);
    profile.synonyms = boundedStringList(obj, QStringLiteral("synonyms"), 20, 80);
    profile.englishNames = boundedStringList(obj, QStringLiteral("englishNames"), 20, 80);
    profile.abbreviations = boundedStringList(obj, QStringLiteral("abbreviations"), 20, 40);
    profile.broader = boundedStringList(obj, QStringLiteral("broader"), 20, 80);
    profile.narrower = boundedStringList(obj, QStringLiteral("narrower"), 20, 80);
    profile.adjacent = boundedStringList(obj, QStringLiteral("adjacent"), 20, 80);
    profile.basics = boundedStringList(obj, QStringLiteral("basics"), 20, 80);
    profile.advanced = boundedStringList(obj, QStringLiteral("advanced"), 20, 80);
    profile.practical = boundedStringList(obj, QStringLiteral("practical"), 20, 80);
    profile.confusable = boundedStringList(obj, QStringLiteral("confusable"), 20, 80);
    double confidence = obj.value(QStringLiteral("confidence")).toDouble(0.35);
    if (!std::isfinite(confidence))
        confidence = 0.35;
    profile.confidence = qBound(0.0, confidence, 1.0);
    profile.generatedBy = QStringLiteral("llm");
    *out = profile;
    return AppError::ok();
}

AppError OpenAiCompatibleEnhancer::suggestDimensions(const TopicProfile &profile,
                                                     QList<DiscoveryDimension> *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("dimension output is null"));
    out->clear();
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));

    const QString systemPrompt = QStringLiteral(
        "你是学习知识发现系统的语义增强器。只输出一个 JSON 对象："
        "{\"dimensions\":[{\"key\":\"英文小写标识\",\"name\":\"维度名\",\"description\":\"说明\","
        "\"knowledgeType\":\"知识类型\",\"weight\":0.8,\"seedKeywords\":[\"示例词\"]}]}。"
        "不要重复已有维度，不要输出 URL、来源或证据。");
    QJsonObject req;
    req.insert(QStringLiteral("topic"), profile.topic);
    req.insert(QStringLiteral("primaryDomain"), profile.primaryDomain);
    const QString userPrompt = QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact));

    QJsonObject obj;
    const AppError err = chatJson(systemPrompt, userPrompt, &obj);
    if (!err.isOk())
        return err;
    if (!obj.value(QStringLiteral("dimensions")).isArray())
        return llmUnavailable(QStringLiteral("返回缺少 dimensions 数组"));

    QSet<QString> seen;
    const QJsonArray arr = obj.value(QStringLiteral("dimensions")).toArray();
    for (const QJsonValue &v : arr)
    {
        if (out->size() >= 10)
            break;
        const QJsonObject item = v.toObject();
        const QString key = item.value(QStringLiteral("key")).toString().trimmed().simplified();
        const QString name = item.value(QStringLiteral("name")).toString().trimmed().simplified();
        if (key.isEmpty() || name.isEmpty())
            continue;
        if (anyStringFieldHasForbiddenUrl(item, QStringList()))
            continue;
        const QString lowerKey = key.toLower();
        if (seen.contains(lowerKey))
            continue;
        seen.insert(lowerKey);

        DiscoveryDimension dim;
        dim.key = key.left(60);
        dim.name = name.left(80);
        dim.description = item.value(QStringLiteral("description")).toString().trimmed().left(300);
        dim.knowledgeType = item.value(QStringLiteral("knowledgeType")).toString().trimmed();
        if (dim.knowledgeType.isEmpty())
            dim.knowledgeType = dim.name;
        double weight = item.value(QStringLiteral("weight")).toDouble(0.8);
        if (!std::isfinite(weight) || weight <= 0.0)
            weight = 0.8;
        dim.weight = qBound(0.0, weight, 1.0);
        dim.seedKeywords =
            boundedStringList(item, QStringLiteral("seedKeywords"), 12, 60);
        dim.origin = QStringLiteral("llm");
        dim.appliesToRoot = false;
        out->append(dim);
    }
    return AppError::ok();
}

AppError OpenAiCompatibleEnhancer::suggestKeywords(const TopicProfile &profile,
                                                   const QList<ExpandedKeyword> &existing,
                                                   QList<ExpandedKeyword> *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("keyword output is null"));
    out->clear();
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));

    const QString systemPrompt = QStringLiteral(
        "你是学习知识发现系统的语义增强器。根据主题与已有词，补充 6-10 个真正值得学习的"
        "具体子主题/核心概念/方法/原理类关键词（优先中文，专有名词保留英文），"
        "不要只给同义词、缩写或泛泛的词，不要与已有词重复，不要编造无关内容。"
        "reason 不超过 8 个字。只输出一个 JSON 对象："
        "{\"keywords\":[{\"keyword\":\"关键词\",\"dimension\":\"维度key\","
        "\"relationToRoot\":\"synonym|broader|narrower|sibling|related|subtopic\","
        "\"knowledgeType\":\"知识类型\",\"priority\":0.45,\"reason\":\"原因\",\"language\":\"zh\"}]}。"
        "不要输出 URL、来源或证据。");
    QJsonObject req;
    req.insert(QStringLiteral("topic"), profile.topic);
    req.insert(QStringLiteral("primaryDomain"), profile.primaryDomain);
    req.insert(QStringLiteral("knowledgeTypes"), QJsonArray::fromStringList(profile.knowledgeTypes));
    QJsonArray existingArr;
    for (int i = 0; i < existing.size() && i < 80; ++i)
        existingArr.append(existing.at(i).keyword);
    req.insert(QStringLiteral("existingKeywords"), existingArr);
    const QString userPrompt = QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact));

    QJsonObject obj;
    const AppError err = chatJson(systemPrompt, userPrompt, &obj, 800);
    if (!err.isOk())
        return err;
    if (!obj.value(QStringLiteral("keywords")).isArray())
        return llmUnavailable(QStringLiteral("返回缺少 keywords 数组"));

    QSet<QString> seen;
    for (const ExpandedKeyword &kw : existing)
    {
        if (!kw.keyword.trimmed().isEmpty())
            seen.insert(kw.keyword.trimmed().toLower());
        if (!kw.normalizedKey.trimmed().isEmpty())
            seen.insert(kw.normalizedKey.trimmed().toLower());
    }

    const QJsonArray arr = obj.value(QStringLiteral("keywords")).toArray();
    for (const QJsonValue &v : arr)
    {
        if (out->size() >= 30)
            break;
        const QJsonObject item = v.toObject();
        const QString keyword = item.value(QStringLiteral("keyword")).toString().trimmed().simplified();
        if (keyword.isEmpty())
            continue;
        if (anyStringFieldHasForbiddenUrl(item, QStringList()))
            continue;
        const QString lower = keyword.toLower();
        if (seen.contains(lower))
            continue;
        seen.insert(lower);

        ExpandedKeyword outKw;
        outKw.keyword = keyword.left(80);
        outKw.dimension = item.value(QStringLiteral("dimension")).toString().trimmed();
        if (outKw.dimension.isEmpty())
            outKw.dimension = QStringLiteral("llm");
        outKw.knowledgeType = item.value(QStringLiteral("knowledgeType")).toString().trimmed();
        if (outKw.knowledgeType.isEmpty())
            outKw.knowledgeType = QStringLiteral("LLM 建议");
        KeywordRelationKind relation = domain::keywordRelationKindFromString(
            item.value(QStringLiteral("relationToRoot")).toString().trimmed());
        if (relation == KeywordRelationKind::Root)
            relation = KeywordRelationKind::Related;
        outKw.relationToRoot = relation;
        double priority = item.value(QStringLiteral("priority")).toDouble(0.3);
        if (!std::isfinite(priority) || priority <= 0.0)
            priority = 0.3;
        outKw.priority = qBound(0.0, priority, 1.0);
        outKw.reason = item.value(QStringLiteral("reason")).toString().trimmed().left(200);
        if (outKw.reason.isEmpty())
            outKw.reason = QStringLiteral("LLM 建议（未验证）");
        outKw.language = item.value(QStringLiteral("language")).toString().trimmed();
        if (outKw.language.isEmpty())
            outKw.language = QStringLiteral("zh");
        outKw.source = KeywordSource::Llm;
        outKw.validationStatus = KeywordValidationStatus::Unverified;
        out->append(outKw);
    }
    return AppError::ok();
}

AppError OpenAiCompatibleEnhancer::summarize(const QString &name,
                                             const QStringList &evidenceTexts,
                                             QString *summary) const
{
    if (!summary)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("summary output is null"));
    summary->clear();
    QStringList evidence;
    for (const QString &e : evidenceTexts)
    {
        if (!e.trimmed().isEmpty())
            evidence.append(e.trimmed().left(600));
    }
    if (evidence.isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("summarize requires at least one evidence text"));
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));

    const QString systemPrompt = QStringLiteral(
        "你是学习知识发现系统的摘要器。只能依据用户提供的证据文本总结，"
        "不得编造来源、URL 或证据中没有的事实。只输出一个 JSON 对象：{\"summary\":\"...\"}。");
    QJsonObject req;
    req.insert(QStringLiteral("name"), name);
    QJsonArray evArr;
    for (int i = 0; i < evidence.size() && i < 10; ++i)
        evArr.append(evidence.at(i));
    req.insert(QStringLiteral("evidence"), evArr);
    const QString userPrompt = QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact));

    QJsonObject obj;
    const AppError err = chatJson(systemPrompt, userPrompt, &obj);
    if (!err.isOk())
        return err;
    const QString text = obj.value(QStringLiteral("summary")).toString().trimmed();
    if (text.isEmpty())
        return llmUnavailable(QStringLiteral("返回缺少 summary 字段"));

    QStringList allowedLower;
    for (const QString &e : evidence)
        allowedLower.append(e.toLower());
    if (hasForbiddenUrl(text, allowedLower))
        return llmUnavailable(QStringLiteral("摘要包含未提供的 URL，已拒绝"));
    *summary = text.left(800);
    return AppError::ok();
}

AppError OpenAiCompatibleEnhancer::ping(QString *messageOut) const
{
    if (messageOut)
        messageOut->clear();
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));
    QJsonObject obj;
    const AppError err = chatJson(
        QStringLiteral("你是连接测试助手。只输出一个 JSON 对象：{\"ok\":true,\"message\":\"pong\"}。"),
        QStringLiteral("ping"), &obj);
    if (!err.isOk())
        return err;
    if (messageOut)
    {
        *messageOut = QStringLiteral("连接成功（模型：%1%2）")
                          .arg(m_config.model,
                               m_config.fallbackModel.trimmed().isEmpty()
                                   ? QString()
                                   : QStringLiteral("，备用：%1").arg(m_config.fallbackModel));
    }
    return AppError::ok();
}

namespace
{

QString squashForMatch(const QString &text)
{
    QString out;
    out.reserve(text.size());
    for (const QChar ch : text)
    {
        if (ch.isLetterOrNumber())
            out.append(ch.toLower());
    }
    return out;
}

/// 最长公共子串长度：用于宽松但仍有约束的「原文依据」校验。
/// 模型常把页面原句里的括号补充略去（如「RAII（资源获取即初始化）把…」写成「RAII 把…」），
/// 此时只要与页面有 >=8 个连续字符原样重合，就认为依据来自页面而非编造。
int longestCommonSubstringLength(const QString &a, const QString &b)
{
    if (a.isEmpty() || b.isEmpty())
        return 0;
    QVector<int> prev(b.size() + 1, 0);
    QVector<int> cur(b.size() + 1, 0);
    int best = 0;
    for (int i = 1; i <= a.size(); ++i)
    {
        for (int j = 1; j <= b.size(); ++j)
        {
            if (a.at(i - 1) == b.at(j - 1))
            {
                cur[j] = prev[j - 1] + 1;
                if (cur[j] > best)
                    best = cur[j];
            }
            else
            {
                cur[j] = 0;
            }
        }
        prev.swap(cur);
    }
    return best;
}

bool isResourceNoiseTitle(const QString &title)
{
    static const QSet<QString> kNoise = {
        QStringLiteral("navigationmenu"), QStringLiteral("repositorynavigation"),
        QStringLiteral("repositoryfilesnavigation"), QStringLiteral("footernavigation"),
        QStringLiteral("about"), QStringLiteral("latestcommit"), QStringLiteral("foldersandfiles"),
        QStringLiteral("features"), QStringLiteral("documentation"), QStringLiteral("contributions"),
        QStringLiteral("sponsorthisproject"), QStringLiteral("usedby"), QStringLiteral("contributors"),
        QStringLiteral("languages"), QStringLiteral("footer"), QStringLiteral("topics"),
        QStringLiteral("resources"), QStringLiteral("codeofconduct"), QStringLiteral("contributing"),
        QStringLiteral("stars"), QStringLiteral("watchers"), QStringLiteral("forks"),
        QStringLiteral("signin"), QStringLiteral("signup"), QStringLiteral("releases"),
        QStringLiteral("packages"), QStringLiteral("security"), QStringLiteral("insights"),
        QStringLiteral("actions"), QStringLiteral("projects"), QStringLiteral("wiki"),
        QStringLiteral("discussions"), QStringLiteral("issues"), QStringLiteral("pullrequests"),
        QStringLiteral("commits"), QStringLiteral("branches"), QStringLiteral("tags"),
        QStringLiteral("readme"), QStringLiteral("license"), QStringLiteral("activity"),
        QStringLiteral("customproperties"), QStringLiteral("settings"), QStringLiteral("more"),
        QStringLiteral("导航"), QStringLiteral("菜单"), QStringLiteral("登录"), QStringLiteral("注册"),
        QStringLiteral("首页"), QStringLiteral("目录"), QStringLiteral("相关推荐"),
        QStringLiteral("评论区"), QStringLiteral("分享"), QStringLiteral("上一篇"),
        QStringLiteral("下一篇"), QStringLiteral("参考文献"), QStringLiteral("外部链接"),
        QStringLiteral("参见"), QStringLiteral("另见")};
    QString key = title.trimmed().toLower();
    key.remove(QRegularExpression(QStringLiteral("[\\s\\p{P}\\p{S}]+")));
    return kNoise.contains(key);
}

QString clippedField(const QString &text, int maxLength)
{
    QString s = text.trimmed();
    s.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    if (s.size() > maxLength)
        s = s.left(maxLength - 1) + QStringLiteral("…");
    return s;
}

/// 保留换行的长文本裁剪：微课正文的「1. 2. 3.」分点与示例代码必须保留行结构，
/// 不能像 clippedField 那样把换行压成空格。
QString clippedLongText(const QString &text, int maxLength)
{
    QString s = text;
    s.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    s.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    s = s.trimmed();
    s.replace(QRegularExpression(QStringLiteral("\n{3,}")), QStringLiteral("\n\n"));
    if (s.size() > maxLength)
        s = s.left(maxLength - 1) + QStringLiteral("…");
    return s;
}

/// 宽松读取模型字段：模型可能把同一字段写成字符串、字符串数组或对象
/// （例如 pitfalls 返回 ["误区1","误区2"]、selfCheck 返回 {"question","answer"}）。
/// 统一转成保留换行的纯文本，避免整段内容因类型不符被静默丢弃。
QString jsonTextValue(const QJsonValue &value, int maxLength)
{
    if (value.isString())
        return clippedLongText(value.toString(), maxLength);
    if (value.isArray())
    {
        QStringList parts;
        for (const QJsonValue &item : value.toArray())
        {
            const QString t = item.isString() ? item.toString().trimmed()
                                              : jsonTextValue(item, maxLength);
            if (!t.isEmpty())
                parts.append(t);
        }
        return clippedLongText(parts.join(QLatin1Char('\n')), maxLength);
    }
    if (value.isObject())
    {
        const QJsonObject obj = value.toObject();
        const QString question = obj.value(QStringLiteral("question"))
                                     .toString(obj.value(QStringLiteral("问题")).toString())
                                     .trimmed();
        const QString answer = obj.value(QStringLiteral("answer"))
                                   .toString(obj.value(QStringLiteral("答案")).toString())
                                   .trimmed();
        if (!question.isEmpty() || !answer.isEmpty())
        {
            QStringList parts;
            if (!question.isEmpty())
                parts.append(QStringLiteral("问题：") + question);
            if (!answer.isEmpty())
                parts.append(QStringLiteral("参考答案：") + answer);
            return clippedLongText(parts.join(QLatin1Char('\n')), maxLength);
        }
        QStringList parts;
        for (auto it = obj.begin(); it != obj.end(); ++it)
        {
            const QString t = it.value().isString()
                                  ? it.value().toString().trimmed()
                                  : jsonTextValue(it.value(), maxLength);
            if (!t.isEmpty())
                parts.append(t);
        }
        return clippedLongText(parts.join(QLatin1Char('\n')), maxLength);
    }
    return QString();
}

} // namespace

AppError OpenAiCompatibleEnhancer::proofreadResource(
    const QString &parentTopic, const QString &pageTitle, const QString &pageText,
    QList<domain::ResourceKnowledgePoint> *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("proofread output is null"));
    out->clear();
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));

    const QString trimmedPage = pageText.trimmed();
    if (trimmedPage.size() < 60)
        return AppError::ok(); // 页面正文太短，交由规则抽取

    // parentTopic 为空 = 为根主题生成「学习总览」（导读微课）。
    const bool overviewMode = parentTopic.trimmed().isEmpty();
    const QString pageSnippet = trimmedPage.left(3500);
    const QString systemPrompt =
        overviewMode
            ? QStringLiteral(
                  "你是学习资料校对与课程设计助手。用户会给出一个学习主题和该主题下已整理的知识点清单摘要。"
                  "请为主题写一份学习总览（导读微课），帮助自学者先建立整体认识："
                  "content 分点讲解「是什么 / 包含哪些核心内容（列出 3-5 个模块）/ 建议的学习顺序」，"
                  "180-350 字；example 给一个能体现主题价值的入门示例并解释；"
                  "pitfalls 给初学者最容易踩的 1 个误区；selfCheck 给 1 个自测问题与参考答案"
                  "（格式「问题：……参考答案：……」）；summary 一句话概括主题，不超过 60 字；"
                  "title 用主题名；evidence 从摘要中原样摘录一句。"
                  "只输出一个 JSON 对象：{\"points\":[{\"title\":\"\",\"summary\":\"\",\"content\":\"\","
                  "\"example\":\"\",\"pitfalls\":\"\",\"selfCheck\":\"\",\"evidence\":\"\","
                  "\"knowledgeType\":\"\",\"confidence\":0.7}]}，points 只放 1 条。"
                  "不要输出 URL、Markdown 或解释。")
            : QStringLiteral(
                  "你是学习资料校对与课程设计助手。用户会给出一页网页的正文（可能夹带导航、页脚、"
                  "登录注册、仓库文件列表、标签等噪声）。请从正文中提炼 2-3 个真正值得学习的知识点，"
                  "过滤所有导航菜单、页脚、仓库界面套话、标签列表与评论套话。"
                  "每个知识点都要写成能让自学者不查资料就学会的微课，不要只给一句简介。字段："
                  "title（简短规范的名词短语，2-30 字，优先中文，专有名词保留英文）；"
                  "summary（一句话定义，不超过 60 字）；"
                  "content（分点讲解，180-350 字，按「是什么 / 为什么重要（解决什么问题）/ 核心原理或使用步骤」展开，"
                  "用 1. 2. 3. 编号或「是什么：」这样的分段，讲清概念而不是只作介绍）；"
                  "example（完整示例：优先用页面中的代码/命令，并逐句说明它在做什么；没有则写一个最小示例，不超过 200 字）；"
                  "pitfalls（1-2 条初学者常见误区或易错点，不超过 120 字）；"
                  "selfCheck（1 道检验理解的小题与参考答案，格式「问题：……参考答案：……」，不超过 150 字）；"
                  "evidence（从页面正文原样摘录的一句依据，10-80 字，不得改写）；"
                  "knowledgeType（概念/原理/方法/示例/工具/术语）；confidence（0-1）。"
                  "可以用通用知识把概念讲清楚，但不得编造页面里没有的具体数据或链接。"
                  "只输出一个 JSON 对象：{\"points\":[{\"title\":\"\",\"summary\":\"\",\"content\":\"\","
                  "\"example\":\"\",\"pitfalls\":\"\",\"selfCheck\":\"\",\"evidence\":\"\","
                  "\"knowledgeType\":\"\",\"confidence\":0.7}]}。"
                  "不要输出 URL、Markdown 或解释。");
    QJsonObject req;
    req.insert(QStringLiteral("topic"), parentTopic.trimmed());
    req.insert(QStringLiteral("pageTitle"), pageTitle.left(200));
    req.insert(QStringLiteral("pageText"), pageSnippet);
    const QString userPrompt = QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact));

    QJsonObject obj;
    const AppError err = chatJson(systemPrompt, userPrompt, &obj, overviewMode ? 1400 : 1800);
    if (!err.isOk())
        return err;
    if (!obj.value(QStringLiteral("points")).isArray())
    {
        return llmUnavailable(QStringLiteral("返回缺少 points 数组"));
    }

    QStringList allowedUrls;
    for (const QString &url : extractUrls(pageSnippet))
        allowedUrls.append(url.toLower());
    const QString squashedPage = squashForMatch(pageSnippet);
    const QString squashedParent = squashForMatch(parentTopic);

    QSet<QString> seenTitles;
    const QJsonArray arr = obj.value(QStringLiteral("points")).toArray();
    for (const QJsonValue &v : arr)
    {
        if (out->size() >= 8)
            break;
        if (!v.isObject())
            continue;
        const QJsonObject item = v.toObject();
        QString title = clippedField(item.value(QStringLiteral("title")).toString(), 40);
        if (overviewMode)
            title = parentTopic.trimmed().left(80);
        if (title.size() < 2 || isResourceNoiseTitle(title))
            continue;
        const QString titleKey = squashForMatch(title);
        if (titleKey.isEmpty() || (!overviewMode && titleKey == squashedParent)
            || seenTitles.contains(titleKey))
            continue;
        const QString summary = clippedField(item.value(QStringLiteral("summary")).toString(), 240);
        const QString content = jsonTextValue(item.value(QStringLiteral("content")), 2000);
        if (summary.isEmpty() || content.isEmpty())
            continue;
        const QString example = jsonTextValue(item.value(QStringLiteral("example")), 1000);
        const QString pitfalls = jsonTextValue(item.value(QStringLiteral("pitfalls")), 600);
        const QString selfCheck = jsonTextValue(item.value(QStringLiteral("selfCheck")), 700);
        QString evidence = item.value(QStringLiteral("evidence")).toString().trimmed().left(300);
        const QString knowledgeType =
            clippedField(item.value(QStringLiteral("knowledgeType")).toString(), 40);
        // 安全：不得编造页面中不存在的 URL。
        if (hasForbiddenUrl(title, allowedUrls) || hasForbiddenUrl(summary, allowedUrls)
            || hasForbiddenUrl(content, allowedUrls) || hasForbiddenUrl(example, allowedUrls)
            || hasForbiddenUrl(pitfalls, allowedUrls) || hasForbiddenUrl(selfCheck, allowedUrls)
            || hasForbiddenUrl(evidence, allowedUrls))
            continue;
        // 依据校验：evidence 必须是页面正文原样片段；否则至少标题必须出现在正文中。
        QString squashedEvidence = squashForMatch(evidence);
        bool evidenceOk = squashedEvidence.size() >= 6 && squashedPage.contains(squashedEvidence);
        if (!evidenceOk && squashedEvidence.size() >= 8
            && longestCommonSubstringLength(squashedEvidence, squashedPage)
                   >= qMin(8, squashedEvidence.size()))
        {
            evidenceOk = true;
        }
        if (!evidenceOk && titleKey.size() >= 2 && squashedPage.contains(titleKey))
        {
            evidence = title;
            evidenceOk = true;
        }
        if (!evidenceOk)
            continue;
        double confidence = item.value(QStringLiteral("confidence")).toDouble(0.6);
        if (!std::isfinite(confidence))
            confidence = 0.6;
        confidence = qBound(0.3, confidence, 0.95);

        domain::ResourceKnowledgePoint point;
        point.title = title;
        point.summary = summary;
        point.content = content;
        point.example = example;
        point.pitfalls = pitfalls;
        point.selfCheck = selfCheck;
        point.evidence = evidence;
        point.knowledgeType = knowledgeType;
        point.confidence = confidence;
        out->append(point);
        seenTitles.insert(titleKey);
        if (overviewMode)
            break;
    }
    return AppError::ok();
}

AppError OpenAiCompatibleEnhancer::generateLesson(const QString &parentTopic, const QString &name,
                                                  const QString &hintText,
                                                  domain::ResourceKnowledgePoint *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("lesson output is null"));
    *out = domain::ResourceKnowledgePoint();
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));
    const QString nodeName = name.trimmed();
    if (nodeName.isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lesson name is empty"));

    const QString systemPrompt = QStringLiteral(
        "你是课程设计专家，擅长把知识点写成自学者能独立读懂的微课。"
        "用户会给出所属主题、知识点名称和少量参考线索（线索可能为空或杂乱，可参考但不必照抄）。"
        "请为这个知识点写一节完整微课，必须让没学过的人读完就能理解并会用，不要只写简介。"
        "只输出一个 JSON 对象，字段："
        "summary（一句话定义，不超过 60 字）；"
        "content（分点讲解，300-600 字：先准确说明「是什么」，再说明「为什么重要/解决什么问题」，"
        "再讲「核心原理或使用步骤」并给出 1. 2. 3. 分点，必要时加入对比或类比帮助理解）；"
        "example（一个完整的具体示例：代码/命令/应用场景，并逐句解释它在演示什么，150-300 字）；"
        "pitfalls（1-2 条初学者常见误区，每条说明为什么错，80-150 字）；"
        "selfCheck（1 道检验理解的小题，附参考答案，格式「问题：……参考答案：……」，80-150 字）；"
        "knowledgeType（概念/原理/方法/示例/工具/术语）。"
        "讲解要准确、具体，可以结合通用知识，但不要编造不存在的 API 或事实；"
        "不要输出 URL、Markdown 代码围栏标记或额外解释。");
    QJsonObject req;
    req.insert(QStringLiteral("topic"), parentTopic.trimmed());
    req.insert(QStringLiteral("name"), nodeName.left(80));
    if (!hintText.trimmed().isEmpty())
        req.insert(QStringLiteral("hints"), hintText.trimmed().left(2500));
    const QString userPrompt = QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact));

    QJsonObject obj;
    const AppError err = chatJson(systemPrompt, userPrompt, &obj, 1600);
    if (!err.isOk())
        return err;

    QStringList allowedUrls;
    for (const QString &url : extractUrls(hintText))
        allowedUrls.append(url.toLower());
    if (anyStringFieldHasForbiddenUrl(obj, allowedUrls))
        return llmUnavailable(QStringLiteral("微课包含未提供的 URL，已拒绝"));

    const QString summary = clippedField(obj.value(QStringLiteral("summary")).toString(), 240);
    const QString content = jsonTextValue(obj.value(QStringLiteral("content")), 2000);
    if (summary.isEmpty() || content.size() < 60)
        return llmUnavailable(QStringLiteral("模型返回的微课内容过短或缺少字段"));
    const QString example = jsonTextValue(obj.value(QStringLiteral("example")), 1200);
    const QString pitfalls = jsonTextValue(obj.value(QStringLiteral("pitfalls")), 700);
    const QString selfCheck = jsonTextValue(obj.value(QStringLiteral("selfCheck")), 800);
    // 嵌套对象/数组里的字段也要做 URL 校验（anyStringFieldHasForbiddenUrl 只扫顶层）。
    if (hasForbiddenUrl(content, allowedUrls) || hasForbiddenUrl(example, allowedUrls)
        || hasForbiddenUrl(pitfalls, allowedUrls) || hasForbiddenUrl(selfCheck, allowedUrls))
        return llmUnavailable(QStringLiteral("微课包含未提供的 URL，已拒绝"));
    QString knowledgeType =
        clippedField(obj.value(QStringLiteral("knowledgeType")).toString(), 40);
    if (knowledgeType.isEmpty())
        knowledgeType = QStringLiteral("概念");

    out->title = nodeName.left(80);
    out->summary = summary;
    out->content = content;
    out->example = example;
    out->pitfalls = pitfalls;
    out->selfCheck = selfCheck;
    out->knowledgeType = knowledgeType;
    out->confidence = 0.75;
    return AppError::ok();
}

AppError OpenAiCompatibleEnhancer::generateStructuredLesson(
    const QString &parentTopic, const QString &name, const QString &strategyKey,
    const QStringList &moduleKeys, const QString &hintText,
    domain::StructuredLesson *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("structured lesson output is null"));
    *out = domain::StructuredLesson();
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));
    const QString nodeName = name.trimmed();
    if (nodeName.isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lesson name is empty"));

    const domain::TeachingStrategyProfile profile =
        domain::TeachingStrategyRegistry::instance().profile(
            domain::domainTemplateFrom(strategyKey));

    QStringList keys = moduleKeys;
    if (keys.isEmpty())
    {
        for (const domain::TeachingModuleSpec &spec : profile.modules)
            keys.append(domain::toString(spec.type));
    }
    QStringList validKeys;
    for (const QString &k : keys)
    {
        const domain::SectionType t = domain::sectionTypeFromString(k);
        if (domain::toString(t) != k)
            continue;
        if (!validKeys.contains(k))
            validKeys.append(k);
    }
    if (validKeys.isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("module keys are empty"));

    QString moduleLines;
    for (const QString &key : validKeys)
    {
        const domain::SectionType t = domain::sectionTypeFromString(key);
        moduleLines += QStringLiteral("- %1（%2）：%3\n")
                           .arg(key, domain::sectionTypeLabel(t), domain::moduleDirective(t));
    }

    const QString systemPrompt =
        QStringLiteral("你是课程设计专家，擅长把知识点写成自学者能独立读懂的微课。")
        + profile.llmGuidance
        + QStringLiteral("\n用户会给出所属主题、知识点名称和少量参考线索（线索可能为空或杂乱，"
                         "可参考但不必照抄）。请严格按下列教学模块生成内容：\n")
        + moduleLines
        + QStringLiteral("只输出一个 JSON 对象，不要 Markdown 代码围栏或额外解释，字段：\n"
                         "summary（一句话定义，不超过 60 字）；\n"
                         "modules（对象：键只能来自上面列出的模块键，值为该模块的完整中文内容）；\n"
                         "knowledgeType（概念/原理/方法/示例/工具/术语）。\n"
                         "内容要准确、具体，可结合通用知识，但不要编造不存在的 API 或事实；"
                         "不要输出任何 URL。");

    QJsonObject req;
    req.insert(QStringLiteral("topic"), parentTopic.trimmed());
    req.insert(QStringLiteral("name"), nodeName.left(80));
    req.insert(QStringLiteral("strategy"), profile.key);
    req.insert(QStringLiteral("modules"), QJsonArray::fromStringList(validKeys));
    if (!hintText.trimmed().isEmpty())
        req.insert(QStringLiteral("hints"), hintText.trimmed().left(2500));
    const QString userPrompt = QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact));

    QJsonObject obj;
    const AppError err = chatJson(systemPrompt, userPrompt, &obj, 2600);
    if (!err.isOk())
        return err;

    QStringList allowedUrls;
    for (const QString &url : extractUrls(hintText))
        allowedUrls.append(url.toLower());

    const QString summary = clippedField(obj.value(QStringLiteral("summary")).toString(), 240);
    if (hasForbiddenUrl(summary, allowedUrls))
        return llmUnavailable(QStringLiteral("结构化微课包含未提供的 URL，已拒绝"));

    QJsonObject modulesObj;
    if (obj.value(QStringLiteral("modules")).isObject())
        modulesObj = obj.value(QStringLiteral("modules")).toObject();

    domain::StructuredLesson result;
    result.summary = summary;
    result.knowledgeType = clippedField(obj.value(QStringLiteral("knowledgeType")).toString(), 40);
    int accepted = 0;
    for (const QString &key : validKeys)
    {
        const QJsonValue v = modulesObj.value(key);
        QString text;
        if (v.isString())
            text = v.toString().trimmed();
        else if (v.isObject())
            text = jsonTextValue(v, 2600).trimmed();
        if (text.isEmpty())
            continue;
        text = text.left(3000);
        if (hasForbiddenUrl(text, allowedUrls))
            return llmUnavailable(QStringLiteral("结构化微课包含未提供的 URL，已拒绝"));
        result.moduleContents.insert(key, text);
        ++accepted;
    }
    if (accepted == 0 && summary.isEmpty())
        return llmUnavailable(QStringLiteral("模型返回的结构化微课为空"));
    *out = result;
    return AppError::ok();
}

namespace
{

/// 从模型 JSON 中读取字符串数组，限制条目数与长度，防止一次性塞入海量列表。
QStringList readStageList(const QJsonObject &obj, const QString &key, int maxItems, int maxLen)
{
    QStringList out;
    const QJsonArray arr = obj.value(key).toArray();
    for (const QJsonValue &v : arr)
    {
        if (!v.isString())
            continue;
        const QString s = v.toString().trimmed().left(maxLen);
        if (!s.isEmpty() && !out.contains(s))
            out.append(s);
        if (out.size() >= maxItems)
            break;
    }
    return out;
}

} // namespace

AppError OpenAiCompatibleEnhancer::planCurriculumOutline(const QString &topic,
                                                          const QStringList &seedTexts,
                                                          QStringList *outModules,
                                                          int *outTokens) const
{
    if (!outModules)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("outline output is null"));
    outModules->clear();
    if (outTokens) *outTokens = 0;
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));
    const QString systemPrompt = QStringLiteral(
        "你是课程体系规划专家。根据主题与框架种子，规划 6-12 个专业课程模块，"
        "要求覆盖基础到进阶、理论与实践，分类必须是该主题自身的专业方向，"
        "禁止把通用维度直接当作模块，禁止写死任何其他主题的分类。"
        "只输出 JSON：{\"modules\":[\"模块名\", ...]}，不要解释。");
    QJsonObject req;
    req.insert(QStringLiteral("topic"), topic.left(120));
    req.insert(QStringLiteral("seeds"), QJsonArray::fromStringList(seedTexts.mid(0, 40)));
    QJsonObject obj;
    const AppError err = chatJson(systemPrompt,
                                  QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact)),
                                  &obj, 6000);
    if (!err.isOk()) return err;
    *outModules = readStageList(obj, QStringLiteral("modules"), 12, 60);
    if (outTokens) *outTokens = 6000;
    return outModules->isEmpty() ? llmUnavailable(QStringLiteral("大纲为空")) : AppError::ok();
}

AppError OpenAiCompatibleEnhancer::refineModule(const QString &moduleTitle,
                                                 const QStringList &evidenceTexts,
                                                 QStringList *outLessons, int *outTokens) const
{
    if (!outLessons)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("refine output is null"));
    outLessons->clear();
    if (outTokens) *outTokens = 0;
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));
    const QString systemPrompt = QStringLiteral(
        "你是课程设计专家。把一个模块细化为 3-8 节可独立学习的课时，按先修顺序排列，"
        "标题必须具体可学，不要空泛。只输出 JSON：{\"lessons\":[\"课时名\", ...]}。");
    QJsonObject req;
    req.insert(QStringLiteral("module"), moduleTitle.left(80));
    req.insert(QStringLiteral("evidence"), QJsonArray::fromStringList(evidenceTexts.mid(0, 20)));
    QJsonObject obj;
    const AppError err = chatJson(systemPrompt,
                                  QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact)),
                                  &obj, 3000);
    if (!err.isOk()) return err;
    *outLessons = readStageList(obj, QStringLiteral("lessons"), 8, 80);
    if (outTokens) *outTokens = 3000;
    return outLessons->isEmpty() ? llmUnavailable(QStringLiteral("课时细化为空")) : AppError::ok();
}

AppError OpenAiCompatibleEnhancer::expandSubtopics(const QString &lessonTitle,
                                                    const QStringList &evidenceTexts,
                                                    QStringList *outSubtopics, int *outTokens) const
{
    if (!outSubtopics)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("expand output is null"));
    outSubtopics->clear();
    if (outTokens) *outTokens = 0;
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));
    const QString systemPrompt = QStringLiteral(
        "你是知识工程师。列出一节课时中真正有独立学习价值的子知识点（3-8 个），"
        "不要重复父标题，不要空泛。只输出 JSON：{\"topics\":[\"知识点\", ...]}。");
    QJsonObject req;
    req.insert(QStringLiteral("lesson"), lessonTitle.left(80));
    req.insert(QStringLiteral("evidence"), QJsonArray::fromStringList(evidenceTexts.mid(0, 20)));
    QJsonObject obj;
    const AppError err = chatJson(systemPrompt,
                                  QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact)),
                                  &obj, 2000);
    if (!err.isOk()) return err;
    *outSubtopics = readStageList(obj, QStringLiteral("topics"), 8, 80);
    if (outTokens) *outTokens = 2000;
    return outSubtopics->isEmpty() ? AppError::ok() : AppError::ok();
}

AppError OpenAiCompatibleEnhancer::validateCurriculum(const QStringList &outline,
                                                       const QStringList &evidenceTexts,
                                                       QStringList *outGaps, int *outTokens) const
{
    if (!outGaps)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("validate output is null"));
    outGaps->clear();
    if (outTokens) *outTokens = 0;
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));
    const QString systemPrompt = QStringLiteral(
        "你是课程质量审查员。检查课程体系是否缺少核心领域、是否存在空洞分类、重复知识点、"
        "不合理父子关系、只有理论没有实践、只有基础没有进阶。"
        "只输出 JSON：{\"gaps\":[\"一句具体的缺口描述\", ...]}；没有缺口返回空数组。");
    QJsonObject req;
    req.insert(QStringLiteral("outline"), QJsonArray::fromStringList(outline.mid(0, 120)));
    req.insert(QStringLiteral("evidence"), QJsonArray::fromStringList(evidenceTexts.mid(0, 20)));
    QJsonObject obj;
    const AppError err = chatJson(systemPrompt,
                                  QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact)),
                                  &obj, 4000);
    if (!err.isOk()) return err;
    *outGaps = readStageList(obj, QStringLiteral("gaps"), 20, 160);
    if (outTokens) *outTokens = 4000;
    return AppError::ok();
}

AppError OpenAiCompatibleEnhancer::suggestRelations(
    const QList<SemanticNodeRef> &nodes, QList<SemanticRelationSuggestion> *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("relation output is null"));
    out->clear();
    if (!available())
        return llmUnavailable(QStringLiteral("未启用或配置不完整（默认关闭）"));

    QHash<qint64, SemanticNodeRef> nodeMap;
    QSet<qint64> allowedIds;
    QStringList allowedUrlContext;
    QJsonArray nodeArr;
    for (const SemanticNodeRef &n : nodes)
    {
        if (n.knowledgeId <= 0 || n.name.trimmed().isEmpty())
            continue;
        nodeMap.insert(n.knowledgeId, n);
        allowedIds.insert(n.knowledgeId);
        QJsonObject item;
        item.insert(QStringLiteral("id"), static_cast<qint64>(n.knowledgeId));
        item.insert(QStringLiteral("name"), n.name.trimmed().left(120));
        QJsonArray evArr;
        int count = 0;
        for (const QString &e : n.evidenceTexts)
        {
            if (e.trimmed().isEmpty())
                continue;
            allowedUrlContext.append(e.toLower());
            if (count < 5)
                evArr.append(e.trimmed().left(200));
            ++count;
        }
        item.insert(QStringLiteral("evidence"), evArr);
        nodeArr.append(item);
    }
    if (nodeMap.isEmpty())
        return AppError::ok();

    const QStringList typeNames = {
        QStringLiteral("prerequisite"), QStringLiteral("follow_up"), QStringLiteral("contains"),
        QStringLiteral("similar"), QStringLiteral("contrast"), QStringLiteral("applies_to"),
        QStringLiteral("is_a"), QStringLiteral("implements"), QStringLiteral("uses"),
        QStringLiteral("extends")};
    const QString systemPrompt = QStringLiteral(
        "你是学习知识发现系统的关系推理建议器。只能依据给定节点的名称与证据文本，"
        "建议节点之间的关系（仅建议，不是事实）。from/to 必须使用给定节点 id，"
        "sourceIds 必须引用给定节点 id，relationType 必须是以下之一：%1。"
        "不得编造 URL、来源或证据中没有的内容。只输出 JSON 对象："
        "{\"relations\":[{\"from\":1,\"to\":2,\"type\":\"is_a\",\"confidence\":0.7,"
        "\"reason\":\"依据\",\"sourceIds\":[1]}]}。")
                               .arg(typeNames.join(QStringLiteral("/")));
    QJsonObject req;
    req.insert(QStringLiteral("nodes"), nodeArr);
    const QString userPrompt = QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact));

    QJsonObject obj;
    const AppError err = chatJson(systemPrompt, userPrompt, &obj);
    if (!err.isOk())
        return err;
    if (!obj.value(QStringLiteral("relations")).isArray())
        return llmUnavailable(QStringLiteral("返回缺少 relations 数组"));

    QSet<QString> seen;
    const QJsonArray arr = obj.value(QStringLiteral("relations")).toArray();
    for (const QJsonValue &v : arr)
    {
        if (out->size() >= 100)
            break;
        if (!v.isObject())
            continue;
        const QJsonObject item = v.toObject();
        qint64 fromId = item.value(QStringLiteral("from")).toVariant().toLongLong();
        if (fromId == 0)
            fromId = item.value(QStringLiteral("fromKnowledgeId")).toVariant().toLongLong();
        qint64 toId = item.value(QStringLiteral("to")).toVariant().toLongLong();
        if (toId == 0)
            toId = item.value(QStringLiteral("toKnowledgeId")).toVariant().toLongLong();
        if (fromId == toId || !nodeMap.contains(fromId) || !nodeMap.contains(toId))
            continue;

        const QString typeText = item.value(QStringLiteral("type")).toString().trimmed().toLower();
        if (!typeNames.contains(typeText))
            continue;

        double confidence = item.value(QStringLiteral("confidence")).toDouble(0.0);
        if (!std::isfinite(confidence))
            continue;
        confidence = qBound(0.0, confidence, 1.0);

        const QString reason = item.value(QStringLiteral("reason")).toString().trimmed();
        if (hasForbiddenUrl(reason, allowedUrlContext))
            continue;

        const QJsonArray sourceArr = item.value(QStringLiteral("sourceIds")).toArray();
        if (sourceArr.isEmpty())
            continue;
        QStringList sourceIds;
        bool sourcesValid = true;
        for (const QJsonValue &sv : sourceArr)
        {
            const qint64 sid = sv.toVariant().toLongLong();
            if (!allowedIds.contains(sid))
            {
                sourcesValid = false;
                break;
            }
            sourceIds.append(QString::number(sid));
        }
        if (!sourcesValid || sourceIds.isEmpty())
            continue;

        const QString key = QStringLiteral("%1|%2|%3").arg(fromId).arg(toId).arg(typeText);
        if (seen.contains(key))
            continue;
        seen.insert(key);

        SemanticRelationSuggestion suggestion;
        suggestion.fromKnowledgeId = fromId;
        suggestion.toKnowledgeId = toId;
        suggestion.relationType = typeText;
        suggestion.confidence = confidence;
        suggestion.reason = reason.left(200);
        suggestion.sourceIds = sourceIds;
        out->append(suggestion);
    }
    return AppError::ok();
}

std::unique_ptr<domain::ISemanticEnhancer> createSemanticEnhancerFromEnvironment(QString *noteOut)
{
    OpenAiCompatibleEnhancer enhancer = OpenAiCompatibleEnhancer::fromEnvironment();
    if (enhancer.available())
    {
        if (noteOut)
            noteOut->clear();
        return std::make_unique<OpenAiCompatibleEnhancer>(std::move(enhancer));
    }
    QString note;
    OpenAiCompatibleEnhancer::configFromEnvironment(nullptr, &note);
    if (noteOut)
        *noteOut = note;
    return std::make_unique<NullSemanticEnhancer>();
}

} // namespace infra
} // namespace kf
