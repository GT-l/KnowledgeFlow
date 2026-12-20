#include "Infrastructure/LlmConfigStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QString>

#include "Domain/AppPaths.h"
#include "Infrastructure/OpenAiCompatibleEnhancer.h"

namespace kf
{
namespace infra
{

namespace
{

constexpr const char *kDefaultBaseUrl = "https://open.bigmodel.cn/api/paas/v4";
constexpr const char *kDefaultModel = "glm-4-flash-250414";
constexpr const char *kDefaultFallbackModel = "glm-4.7-flash";

QString envTrimmed(const char *name)
{
    return QString::fromUtf8(qgetenv(name)).trimmed();
}

bool envTruthy(const QByteArray &raw)
{
    const QString v = QString::fromLatin1(raw).trimmed().toLower();
    return v == QStringLiteral("1") || v == QStringLiteral("true") || v == QStringLiteral("yes")
           || v == QStringLiteral("on");
}

} // namespace

LlmSettings LlmConfigStore::defaults()
{
    LlmSettings s;
    s.config.enabled = false;
    s.config.baseUrl = QString::fromLatin1(kDefaultBaseUrl);
    s.config.model = QString::fromLatin1(kDefaultModel);
    s.config.fallbackModel = QString::fromLatin1(kDefaultFallbackModel);
    s.config.timeoutMs = 90000;
    s.config.maxRetries = 2;
    return s;
}

QString LlmConfigStore::configPath()
{
    return domain::AppPaths::dataDir() + QStringLiteral("/llm.json");
}

LlmSettings LlmConfigStore::load()
{
    LlmSettings s = defaults();
    QFile file(configPath());
    if (file.exists() && file.open(QIODevice::ReadOnly))
    {
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        file.close();
        if (doc.isObject())
        {
            const QJsonObject obj = doc.object();
            if (obj.contains(QStringLiteral("enabled")))
                s.config.enabled = obj.value(QStringLiteral("enabled")).toBool(false);
            const QString baseUrl = obj.value(QStringLiteral("baseUrl")).toString().trimmed();
            if (!baseUrl.isEmpty())
                s.config.baseUrl = baseUrl;
            const QString model = obj.value(QStringLiteral("model")).toString().trimmed();
            if (!model.isEmpty())
                s.config.model = model;
            if (obj.contains(QStringLiteral("fallbackModel")))
                s.config.fallbackModel =
                    obj.value(QStringLiteral("fallbackModel")).toString().trimmed();
            const int timeoutMs = obj.value(QStringLiteral("timeoutMs")).toInt(90000);
            s.config.timeoutMs = qBound(1000, timeoutMs, 120000);
            const int maxRetries = obj.value(QStringLiteral("maxRetries")).toInt(2);
            s.config.maxRetries = qBound(0, maxRetries, 5);
            // 安全约束：API Key 绝不从 llm.json 读取，仅来自环境变量。
            // 兼容处理：若历史版本曾把 Key 写入 llm.json，这里刻意忽略，并在下次 save() 时清除。
        }
    }

    // 环境变量覆盖（显式设置才覆盖，便于测试/CI 注入）。
    if (!envTrimmed("KF_LLM_ENABLED").isEmpty())
        s.config.enabled = envTruthy(qgetenv("KF_LLM_ENABLED"));
    const QString envBase = envTrimmed("KF_LLM_BASE_URL");
    if (!envBase.isEmpty())
        s.config.baseUrl = envBase;
    const QString envModel = envTrimmed("KF_LLM_MODEL");
    if (!envModel.isEmpty())
        s.config.model = envModel;
    if (!envTrimmed("KF_LLM_FALLBACK_MODEL").isEmpty())
        s.config.fallbackModel = envTrimmed("KF_LLM_FALLBACK_MODEL");
    const QString envKey = envTrimmed("KF_LLM_API_KEY");
    if (!envKey.isEmpty())
        s.apiKey = envKey;
    const QString envTimeout = envTrimmed("KF_LLM_TIMEOUT_MS");
    if (!envTimeout.isEmpty())
    {
        bool ok = false;
        const int v = envTimeout.toInt(&ok);
        if (ok)
            s.config.timeoutMs = qBound(1000, v, 120000);
    }
    const QString envRetries = envTrimmed("KF_LLM_MAX_RETRIES");
    if (!envRetries.isEmpty())
    {
        bool ok = false;
        const int v = envRetries.toInt(&ok);
        if (ok)
            s.config.maxRetries = qBound(0, v, 5);
    }
    return s;
}

bool LlmConfigStore::save(const LlmSettings &settings, QString *errorOut)
{
    if (errorOut)
        errorOut->clear();
    const QString dir = domain::AppPaths::dataDir();
    if (!QDir().mkpath(dir))
    {
        if (errorOut)
            *errorOut = QStringLiteral("无法创建数据目录：%1").arg(dir);
        return false;
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("enabled"), settings.config.enabled);
    obj.insert(QStringLiteral("baseUrl"), settings.config.baseUrl.trimmed());
    obj.insert(QStringLiteral("model"), settings.config.model.trimmed());
    obj.insert(QStringLiteral("fallbackModel"), settings.config.fallbackModel.trimmed());
    obj.insert(QStringLiteral("timeoutMs"), qBound(1000, settings.config.timeoutMs, 120000));
    obj.insert(QStringLiteral("maxRetries"), qBound(0, settings.config.maxRetries, 5));
    // 安全约束：API Key 绝不写入配置文件。显式移除历史遗留字段，完成迁移清理。
    obj.remove(QStringLiteral("apiKey"));

    QSaveFile file(configPath());
    if (!file.open(QIODevice::WriteOnly))
    {
        if (errorOut)
            *errorOut = QStringLiteral("无法写入配置文件：%1").arg(file.errorString());
        return false;
    }
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    if (!file.commit())
    {
        if (errorOut)
            *errorOut = QStringLiteral("保存配置失败：%1").arg(file.errorString());
        return false;
    }
    // 仅当前用户可读写（POSIX 生效；Windows 位于用户 APPDATA 目录）。
    QFile::setPermissions(configPath(), QFile::ReadOwner | QFile::WriteOwner);
    return true;
}

std::shared_ptr<OpenAiCompatibleEnhancer> LlmConfigStore::makeEnhancer(QString *noteOut)
{
    if (noteOut)
        noteOut->clear();
    const LlmSettings s = load();
    if (!s.config.enabled)
    {
        if (noteOut)
            *noteOut = QStringLiteral("AI 增强未启用（使用规则算法）");
        return nullptr;
    }
    if (s.apiKey.isEmpty() || s.config.baseUrl.trimmed().isEmpty()
        || s.config.model.trimmed().isEmpty())
    {
        if (noteOut)
            *noteOut = QStringLiteral("AI 增强配置不完整（缺少 API Key / Base URL / 模型）");
        return nullptr;
    }
    auto enhancer = std::make_shared<OpenAiCompatibleEnhancer>(s.config, s.apiKey);
    if (!enhancer->available())
    {
        if (noteOut)
            *noteOut = QStringLiteral("AI 增强配置无效（Base URL 需为 http/https 地址）");
        return nullptr;
    }
    return enhancer;
}

bool LlmConfigStore::hasEnvironmentApiKey()
{
    return !envTrimmed("KF_LLM_API_KEY").isEmpty();
}

} // namespace infra
} // namespace kf
