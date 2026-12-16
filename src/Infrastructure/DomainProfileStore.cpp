#include "Infrastructure/DomainProfileStore.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QResource>

#include <algorithm>

#include "Domain/AppPaths.h"
#include "Infrastructure/TermNormalizer.h"

static void kfInitKnowledgeFlowResources()
{
    Q_INIT_RESOURCE(kf_resources);
}

namespace kf
{
namespace infra
{

namespace
{

const char *const kSchema = "kf.discovery.domain-profiles";

struct ParsedPayload
{
    QString version;
    QList<domain::DiscoveryDimension> genericDimensions;
    QList<domain::DomainProfile> profiles;
    QStringList warnings;
};

QString readString(const QJsonObject &obj, const QString &key)
{
    return obj.value(key).toString().trimmed();
}

QStringList readStringList(const QJsonObject &obj, const QString &key)
{
    QStringList out;
    const QJsonValue value = obj.value(key);
    if (!value.isArray())
        return out;
    const QJsonArray array = value.toArray();
    for (const QJsonValue &item : array)
    {
        if (!item.isString())
            continue;
        const QString text = item.toString().trimmed();
        if (!text.isEmpty())
            out.append(text);
    }
    return out;
}

double readPositiveDouble(const QJsonObject &obj, const QString &key, double fallback)
{
    if (!obj.contains(key))
        return fallback;
    const QJsonValue value = obj.value(key);
    if (!value.isDouble())
        return fallback;
    const double number = value.toDouble();
    return number > 0.0 ? number : fallback;
}

QString normalizeKey(const QString &text)
{
    return TermNormalizer::normalize(text, false).normalized;
}

bool parseDimension(const QJsonObject &obj, const QString &origin,
                    QStringList *warnings, domain::DiscoveryDimension *out)
{
    const QString key = readString(obj, QStringLiteral("key"));
    const QString name = readString(obj, QStringLiteral("name"));
    if (key.isEmpty() || name.isEmpty())
    {
        if (warnings)
            warnings->append(QStringLiteral("维度缺少 key/name，已跳过"));
        return false;
    }

    domain::DiscoveryDimension dim;
    dim.key = key;
    dim.name = name;
    dim.description = readString(obj, QStringLiteral("description"));
    dim.weight = readPositiveDouble(obj, QStringLiteral("weight"), 1.0);
    dim.origin = origin;
    dim.knowledgeType = readString(obj, QStringLiteral("knowledgeType"));
    dim.seedKeywords = readStringList(obj, QStringLiteral("keywords"));
    dim.appliesToRoot = obj.contains(QStringLiteral("root")) ? obj.value(QStringLiteral("root")).toBool(true)
                                                             : true;

    const QJsonValue templatesValue = obj.value(QStringLiteral("queryTemplates"));
    if (templatesValue.isArray())
    {
        const QJsonArray templates = templatesValue.toArray();
        for (const QJsonValue &item : templates)
        {
            if (!item.isObject())
                continue;
            const QJsonObject tObj = item.toObject();
            domain::QueryTemplate tpl;
            tpl.text = readString(tObj, QStringLiteral("text"));
            if (tpl.text.isEmpty())
            {
                if (warnings)
                    warnings->append(QStringLiteral("维度 %1 存在空查询模板，已跳过").arg(key));
                continue;
            }
            tpl.language = readString(tObj, QStringLiteral("language")).toLower();
            tpl.intent = readString(tObj, QStringLiteral("intent"));
            if (tpl.intent.isEmpty())
                tpl.intent = QStringLiteral("general");
            tpl.weight = readPositiveDouble(tObj, QStringLiteral("weight"), 1.0);
            dim.queryTemplates.append(tpl);
        }
    }

    *out = dim;
    return true;
}

const domain::DiscoveryDimension *findDimension(const QList<domain::DiscoveryDimension> &dims,
                                                const QString &key)
{
    for (const domain::DiscoveryDimension &dim : dims)
    {
        if (dim.key == key)
            return &dim;
    }
    return nullptr;
}

/// 补齐 pack 维度的查询模板：同 key 继承通用模板；否则继承 definition（或首个通用维度）。
void resolvePackTemplates(const QList<domain::DiscoveryDimension> &genericDims,
                          domain::DiscoveryDimension *dim)
{
    if (!dim->queryTemplates.isEmpty() || genericDims.isEmpty())
        return;
    const domain::DiscoveryDimension *sameKey = findDimension(genericDims, dim->key);
    if (sameKey && !sameKey->queryTemplates.isEmpty())
    {
        dim->queryTemplates = sameKey->queryTemplates;
        return;
    }
    const domain::DiscoveryDimension *fallback = findDimension(genericDims, QStringLiteral("definition"));
    if (!fallback)
        fallback = &genericDims.first();
    dim->queryTemplates = fallback->queryTemplates;
}

bool parseProfile(const QJsonObject &obj, const QList<domain::DiscoveryDimension> &genericDims,
                  QStringList *warnings, domain::DomainProfile *out)
{
    const QString id = readString(obj, QStringLiteral("id"));
    const QString name = readString(obj, QStringLiteral("name"));
    if (id.isEmpty() || name.isEmpty())
    {
        if (warnings)
            warnings->append(QStringLiteral("领域包缺少 id/name，已跳过"));
        return false;
    }

    domain::DomainProfile profile;
    profile.id = id;
    profile.name = name;
    profile.primaryDomain = readString(obj, QStringLiteral("primaryDomain"));
    profile.direction = readString(obj, QStringLiteral("direction"));
    profile.specificField = readString(obj, QStringLiteral("specificField"));
    profile.aliases = readStringList(obj, QStringLiteral("aliases"));
    profile.knowledgeTypes = readStringList(obj, QStringLiteral("knowledgeTypes"));
    profile.relatedFields = readStringList(obj, QStringLiteral("relatedFields"));
    profile.synonyms = readStringList(obj, QStringLiteral("synonyms"));
    profile.englishNames = readStringList(obj, QStringLiteral("englishNames"));
    profile.abbreviations = readStringList(obj, QStringLiteral("abbreviations"));
    profile.broader = readStringList(obj, QStringLiteral("broader"));
    profile.narrower = readStringList(obj, QStringLiteral("narrower"));
    profile.adjacent = readStringList(obj, QStringLiteral("adjacent"));
    profile.basics = readStringList(obj, QStringLiteral("basics"));
    profile.advanced = readStringList(obj, QStringLiteral("advanced"));
    profile.practical = readStringList(obj, QStringLiteral("practical"));
    profile.confusable = readStringList(obj, QStringLiteral("confusable"));

    const QJsonValue dimsValue = obj.value(QStringLiteral("dimensions"));
    if (dimsValue.isArray())
    {
        const QJsonArray dimsArray = dimsValue.toArray();
        for (const QJsonValue &item : dimsArray)
        {
            if (!item.isObject())
                continue;
            domain::DiscoveryDimension dim;
            if (!parseDimension(item.toObject(), QStringLiteral("domain-pack"), warnings, &dim))
                continue;
            resolvePackTemplates(genericDims, &dim);
            bool replaced = false;
            for (domain::DiscoveryDimension &existing : profile.dimensions)
            {
                if (existing.key == dim.key)
                {
                    existing = dim;
                    replaced = true;
                    break;
                }
            }
            if (!replaced)
                profile.dimensions.append(dim);
        }
    }

    *out = profile;
    return true;
}

bool parsePayload(const QByteArray &json, ParsedPayload *out, QString *error)
{
    if (error)
        error->clear();
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
    {
        if (error)
            *error = QStringLiteral("JSON 解析失败：%1").arg(parseError.errorString());
        return false;
    }
    const QJsonObject root = doc.object();
    const QString schema = readString(root, QStringLiteral("schema"));
    if (!schema.isEmpty() && schema != QString::fromLatin1(kSchema))
    {
        if (error)
            *error = QStringLiteral("不支持的领域包 schema：%1").arg(schema);
        return false;
    }

    ParsedPayload payload;
    payload.version = readString(root, QStringLiteral("version"));

    const QJsonValue genericValue = root.value(QStringLiteral("generic"));
    if (genericValue.isObject())
    {
        const QJsonObject generic = genericValue.toObject();
        const QJsonValue dimsValue = generic.value(QStringLiteral("dimensions"));
        if (dimsValue.isArray())
        {
            const QJsonArray dimsArray = dimsValue.toArray();
            for (const QJsonValue &item : dimsArray)
            {
                if (!item.isObject())
                    continue;
                domain::DiscoveryDimension dim;
                if (!parseDimension(item.toObject(), QStringLiteral("generic"), &payload.warnings, &dim))
                    continue;
                bool replaced = false;
                for (domain::DiscoveryDimension &existing : payload.genericDimensions)
                {
                    if (existing.key == dim.key)
                    {
                        existing = dim;
                        replaced = true;
                        break;
                    }
                }
                if (!replaced)
                    payload.genericDimensions.append(dim);
            }
        }
    }

    const QJsonValue profilesValue = root.value(QStringLiteral("profiles"));
    if (profilesValue.isArray())
    {
        const QJsonArray profilesArray = profilesValue.toArray();
        for (const QJsonValue &item : profilesArray)
        {
            if (!item.isObject())
                continue;
            domain::DomainProfile profile;
            if (!parseProfile(item.toObject(), payload.genericDimensions, &payload.warnings, &profile))
                continue;
            payload.profiles.append(profile);
        }
    }

    *out = payload;
    return true;
}

bool readFileBytes(const QString &path, QByteArray *out)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    *out = file.readAll();
    return true;
}

bool isAsciiAlphaNum(QChar ch)
{
    const ushort code = ch.unicode();
    if (code >= 'a' && code <= 'z')
        return true;
    if (code >= 'A' && code <= 'Z')
        return true;
    return code >= '0' && code <= '9';
}

/// 通用边界匹配：返回分数（0=不匹配），分数越高越匹配。
int matchScore(const QString &topicNorm, const QString &candidateNorm)
{
    if (topicNorm.isEmpty() || candidateNorm.isEmpty())
        return 0;
    if (topicNorm == candidateNorm)
        return 300 + candidateNorm.size();

    const int len = candidateNorm.size();
    if (topicNorm.startsWith(candidateNorm))
    {
        const int next = len;
        if (next >= topicNorm.size() || !isAsciiAlphaNum(topicNorm.at(next)))
            return 200 + len;
    }

    int from = 0;
    while (from <= topicNorm.size() - len)
    {
        const int pos = topicNorm.indexOf(candidateNorm, from);
        if (pos < 0)
            break;
        const bool beforeOk = pos == 0 || !isAsciiAlphaNum(topicNorm.at(pos - 1));
        const int after = pos + len;
        const bool afterOk = after >= topicNorm.size() || !isAsciiAlphaNum(topicNorm.at(after));
        if (beforeOk && afterOk)
            return 100 + len;
        from = pos + 1;
    }
    return 0;
}

} // namespace

DomainProfileStore::DomainProfileStore(const QString &userProfilesPath)
{
    kfInitKnowledgeFlowResources();
    if (userProfilesPath.isEmpty())
        m_userPath = QDir(domain::AppPaths::dataDir()).filePath(QStringLiteral("discovery/domain_profiles.json"));
    else
        m_userPath = userProfilesPath;
    reload();
}

QString DomainProfileStore::builtInResourcePath()
{
    return QStringLiteral(":/discovery/domain_profiles.json");
}

domain::AppError DomainProfileStore::reload()
{
    m_version.clear();
    m_genericDimensions.clear();
    m_profiles.clear();
    m_warnings.clear();
    m_userOverrideLoaded = false;
    m_loadError = domain::AppError();

    QByteArray builtInBytes;
    if (!readFileBytes(builtInResourcePath(), &builtInBytes))
    {
        m_loadError = domain::AppError(domain::ErrorCode::FileSystemError,
                                       QStringLiteral("内置领域包资源缺失：%1").arg(builtInResourcePath()));
        return m_loadError;
    }

    ParsedPayload builtIn;
    QString error;
    if (!parsePayload(builtInBytes, &builtIn, &error))
    {
        m_loadError = domain::AppError(domain::ErrorCode::ParseError,
                                       QStringLiteral("内置领域包解析失败：%1").arg(error));
        return m_loadError;
    }
    if (builtIn.genericDimensions.isEmpty())
    {
        m_loadError = domain::AppError(domain::ErrorCode::ParseError,
                                       QStringLiteral("内置领域包缺少通用维度模板"));
        return m_loadError;
    }

    m_version = builtIn.version;
    m_genericDimensions = builtIn.genericDimensions;
    m_profiles = builtIn.profiles;
    m_warnings.append(builtIn.warnings);

    // 用户覆盖/扩展：文件不存在属于正常情况；文件存在但格式错误只记 warning，保持内置可用。
    if (!m_userPath.isEmpty() && QFile::exists(m_userPath))
    {
        QByteArray userBytes;
        if (!readFileBytes(m_userPath, &userBytes))
        {
            m_warnings.append(QStringLiteral("用户领域配置不可读：%1").arg(m_userPath));
        }
        else
        {
            ParsedPayload userPayload;
            QString userError;
            if (!parsePayload(userBytes, &userPayload, &userError))
            {
                m_warnings.append(QStringLiteral("用户领域配置加载失败（已忽略）：%1").arg(userError));
            }
            else
            {
                m_userOverrideLoaded = true;
                m_warnings.append(userPayload.warnings);
                if (!userPayload.version.isEmpty())
                    m_version = userPayload.version;

                for (const domain::DiscoveryDimension &dim : userPayload.genericDimensions)
                {
                    bool replaced = false;
                    for (domain::DiscoveryDimension &existing : m_genericDimensions)
                    {
                        if (existing.key == dim.key)
                        {
                            existing = dim;
                            replaced = true;
                            break;
                        }
                    }
                    if (!replaced)
                        m_genericDimensions.append(dim);
                }

                for (const domain::DomainProfile &profile : userPayload.profiles)
                {
                    domain::DomainProfile resolved = profile;
                    for (domain::DiscoveryDimension &dim : resolved.dimensions)
                        resolvePackTemplates(m_genericDimensions, &dim);
                    bool replaced = false;
                    for (domain::DomainProfile &existing : m_profiles)
                    {
                        if (existing.id == resolved.id)
                        {
                            existing = resolved;
                            replaced = true;
                            break;
                        }
                    }
                    if (!replaced)
                        m_profiles.append(resolved);
                }
            }
        }
    }
    return domain::AppError();
}

const domain::DomainProfile *DomainProfileStore::match(const QString &topic) const
{
    const QString topicNorm = normalizeKey(topic);
    if (topicNorm.isEmpty())
        return nullptr;

    const domain::DomainProfile *best = nullptr;
    int bestScore = 0;

    for (const domain::DomainProfile &profile : m_profiles)
    {
        QStringList candidates;
        candidates.append(profile.id);
        candidates.append(profile.name);
        candidates.append(profile.aliases);
        candidates.append(profile.englishNames);

        int profileBest = 0;
        for (const QString &candidate : candidates)
        {
            const int score = matchScore(topicNorm, normalizeKey(candidate));
            if (score > profileBest)
                profileBest = score;
        }
        if (profileBest > bestScore)
        {
            bestScore = profileBest;
            best = &profile;
        }
    }
    return best;
}

} // namespace infra
} // namespace kf
