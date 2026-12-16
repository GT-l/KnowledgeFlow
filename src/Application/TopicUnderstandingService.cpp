#include "Application/TopicUnderstandingService.h"

#include <QHash>
#include <QSet>
#include <QStringList>

#include <cmath>

#include "Infrastructure/TermNormalizer.h"

namespace kf
{
namespace application
{

namespace
{

const char *const kAlgorithmVersion = "e11-topic-v1";
const int kMaxKeywords = 160;
const double kPackConfidence = 0.72;
const double kNoPackConfidence = 0.25;
const double kLlmConfidenceBonus = 0.08;

bool isCjkChar(QChar ch)
{
    const ushort code = ch.unicode();
    return (code >= 0x3400 && code <= 0x4DBF) || (code >= 0x4E00 && code <= 0x9FFF) ||
           (code >= 0xF900 && code <= 0xFAFF);
}

bool containsCjk(const QString &text)
{
    for (const QChar ch : text)
    {
        if (isCjkChar(ch))
            return true;
    }
    return false;
}

QString inferLanguage(const QString &text)
{
    return containsCjk(text) ? QStringLiteral("zh") : QStringLiteral("en");
}

QString normalizedKeyFor(const QString &text)
{
    return infra::TermNormalizer::normalize(text, false).normalized;
}

double round3(double value)
{
    return std::round(qBound(0.0, value, 1.0) * 1000.0) / 1000.0;
}

QString englishTopicFor(const domain::TopicProfile &profile)
{
    for (const QString &name : profile.englishNames)
    {
        const QString clean = name.simplified().trimmed();
        if (!clean.isEmpty() && !containsCjk(clean))
            return clean;
    }
    if (!containsCjk(profile.topic))
        return profile.topic.trimmed();
    return QString();
}

int findDimensionIndex(const QList<domain::DiscoveryDimension> &dims, const QString &key)
{
    for (int i = 0; i < dims.size(); ++i)
    {
        if (dims.at(i).key == key)
            return i;
    }
    return -1;
}

QString findDimensionKeyByDisplayName(const QList<domain::DiscoveryDimension> &dims,
                                      const QString &name)
{
    const QString key = normalizedKeyFor(name);
    if (key.isEmpty())
        return QString();
    for (const domain::DiscoveryDimension &dim : dims)
    {
        if (normalizedKeyFor(dim.name) == key)
            return dim.key;
    }
    return QString();
}

QString uniqueSourceDimensionKey(const QList<domain::DiscoveryDimension> &dims,
                                 const QString &base)
{
    QString key = base;
    int suffix = 2;
    while (findDimensionIndex(dims, key) >= 0)
    {
        key = QStringLiteral("%1-%2").arg(base).arg(suffix++);
    }
    return key;
}

QList<domain::QueryTemplate> baseQueryTemplates(const QList<domain::DiscoveryDimension> &dims)
{
    const int defIdx = findDimensionIndex(dims, QStringLiteral("definition"));
    if (defIdx >= 0)
        return dims.at(defIdx).queryTemplates;
    if (!dims.isEmpty())
        return dims.first().queryTemplates;
    return {};
}

/// 模板渲染；任一占位符缺值或残留未解析花括号 → 返回空串（丢弃该查询，防止无效搜索）。
QString renderTemplate(const QString &text, const QString &keyword, const QString &keywordEn,
                       const QString &topic, const QString &topicEn, const QString &dimension,
                       bool *missing)
{
    QString out = text;
    auto replaceToken = [&out, missing](const QString &token, const QString &value) {
        if (!out.contains(token))
            return;
        if (value.isEmpty())
        {
            *missing = true;
            return;
        }
        out.replace(token, value);
    };

    replaceToken(QStringLiteral("{keyword}"), keyword);
    replaceToken(QStringLiteral("{keyword_en}"), keywordEn);
    replaceToken(QStringLiteral("{topic}"), topic);
    replaceToken(QStringLiteral("{topic_en}"), topicEn);
    replaceToken(QStringLiteral("{dimension}"), dimension);
    if (*missing)
        return QString();
    out = out.simplified();
    if (out.contains(QLatin1Char('{')) || out.contains(QLatin1Char('}')))
        return QString();
    return out;
}

QString recommendQueryFor(const domain::ExpandedKeyword &keyword,
                          const QList<domain::DiscoveryDimension> &dims,
                          const domain::TopicProfile &profile, const QString &enTopic)
{
    const int dimIdx = findDimensionIndex(dims, keyword.dimension);
    if (dimIdx < 0)
        return keyword.keyword;
    const domain::DiscoveryDimension &dim = dims.at(dimIdx);
    const QString keywordLang = keyword.language.isEmpty() ? inferLanguage(keyword.keyword)
                                                           : keyword.language;
    for (const domain::QueryTemplate &tpl : dim.queryTemplates)
    {
        const QString lang = tpl.language.isEmpty() ? inferLanguage(tpl.text) : tpl.language.toLower();
        if (!keywordLang.isEmpty() && lang != keywordLang)
            continue;
        const QString topicForLang = (lang == QStringLiteral("en")) ? enTopic : profile.topic;
        const QString keywordEn = (keywordLang == QStringLiteral("en")) ? keyword.keyword : QString();
        bool missing = false;
        const QString rendered = renderTemplate(tpl.text, keyword.keyword, keywordEn, topicForLang,
                                                enTopic, dim.name, &missing);
        if (!rendered.isEmpty())
            return rendered;
    }
    return keyword.keyword;
}

double relationFactor(domain::KeywordRelationKind relation)
{
    switch (relation)
    {
    case domain::KeywordRelationKind::Root:     return 1.0;
    case domain::KeywordRelationKind::Synonym:  return 1.0;
    case domain::KeywordRelationKind::Subtopic: return 0.92;
    case domain::KeywordRelationKind::Narrower: return 0.88;
    case domain::KeywordRelationKind::Broader:  return 0.8;
    case domain::KeywordRelationKind::Sibling:  return 0.72;
    case domain::KeywordRelationKind::Related:  return 0.62;
    }
    return 0.6;
}

double sourceFactor(domain::KeywordSource source)
{
    switch (source)
    {
    case domain::KeywordSource::Template:        return 0.75;
    case domain::KeywordSource::DomainPack:      return 1.0;
    case domain::KeywordSource::SourceStructure: return 0.85;
    case domain::KeywordSource::User:            return 1.0;
    case domain::KeywordSource::Llm:             return 0.55;
    }
    return 0.7;
}

double keywordPriority(domain::KeywordRelationKind relation, domain::KeywordSource source,
                       const QList<domain::DiscoveryDimension> &dims, const QString &dimensionKey)
{
    double dimFactor = 1.0;
    const int dimIdx = findDimensionIndex(dims, dimensionKey);
    if (dimIdx >= 0)
        dimFactor = qBound(0.6, dims.at(dimIdx).weight / 1.2, 1.1);
    const double raw = 0.85 * relationFactor(relation) * sourceFactor(source) * dimFactor;
    return std::round(qBound(0.05, raw, 0.95) * 1000.0) / 1000.0;
}

/// 追加不重复值（按归一键比较），返回实际追加的原文值。
QStringList appendNewUnique(QStringList *target, const QStringList &incoming)
{
    QStringList added;
    QSet<QString> existing;
    for (const QString &value : *target)
    {
        const QString key = normalizedKeyFor(value);
        if (!key.isEmpty())
            existing.insert(key);
    }
    for (const QString &raw : incoming)
    {
        const QString clean = raw.simplified().trimmed();
        if (clean.isEmpty())
            continue;
        const QString key = normalizedKeyFor(clean);
        if (key.isEmpty() || existing.contains(key))
            continue;
        existing.insert(key);
        target->append(clean);
        added.append(clean);
    }
    return added;
}

struct KeywordContext
{
    const domain::TopicProfile *profile = nullptr;
    QString enTopic;
    const QList<domain::DiscoveryDimension> *dimensions = nullptr;
    QHash<QString, int> *index = nullptr;
    QList<domain::ExpandedKeyword> *keywords = nullptr;
    QStringList *warnings = nullptr;
    bool limitWarned = false;
};

void addKeyword(KeywordContext &ctx, const QString &rawKeyword, const QString &dimensionKey,
                const QString &knowledgeType, domain::KeywordSource source,
                domain::KeywordRelationKind relation, const QString &reason,
                domain::KeywordValidationStatus status, double priority, bool rootKeyword = false)
{
    const QString clean = rawKeyword.simplified().trimmed();
    if (clean.isEmpty())
        return;
    const QString key = normalizedKeyFor(clean);
    if (key.isEmpty())
        return;

    domain::ExpandedKeyword keyword;
    keyword.keyword = clean;
    keyword.normalizedKey = key;
    keyword.dimension = dimensionKey;
    keyword.knowledgeType = knowledgeType;
    keyword.source = source;
    keyword.relationToRoot = relation;
    keyword.language = inferLanguage(clean);
    keyword.priority = round3(priority);
    keyword.reason = reason;
    keyword.validationStatus = status;

    if (rootKeyword)
    {
        keyword.recommendedQuery = clean;
    }
    else
    {
        const int dimIdx = findDimensionIndex(*ctx.dimensions, dimensionKey);
        if (keyword.knowledgeType.isEmpty() && dimIdx >= 0)
            keyword.knowledgeType = ctx.dimensions->at(dimIdx).knowledgeType;
        if (keyword.knowledgeType.isEmpty() && dimIdx >= 0)
            keyword.knowledgeType = ctx.dimensions->at(dimIdx).name;
        if (keyword.knowledgeType.isEmpty())
            keyword.knowledgeType = QStringLiteral("概念");
        keyword.recommendedQuery = recommendQueryFor(keyword, *ctx.dimensions, *ctx.profile, ctx.enTopic);
    }

    const auto existingIt = ctx.index->constFind(key);
    if (existingIt != ctx.index->constEnd())
    {
        const int idx = existingIt.value();
        if (keyword.priority > ctx.keywords->at(idx).priority + 1e-9)
            (*ctx.keywords)[idx] = keyword;
        return;
    }

    if (ctx.keywords->size() >= kMaxKeywords)
    {
        if (!ctx.limitWarned && ctx.warnings)
        {
            ctx.warnings->append(QStringLiteral("关键词数量达到上限 %1，后续候选已忽略").arg(kMaxKeywords));
            ctx.limitWarned = true;
        }
        return;
    }

    ctx.keywords->append(keyword);
    ctx.index->insert(key, ctx.keywords->size() - 1);
}

QString cleanedKnowledgeType(const domain::DiscoveryDimension &dim)
{
    return dim.knowledgeType.trimmed().isEmpty() ? dim.name : dim.knowledgeType.trimmed();
}

} // namespace

TopicUnderstandingService::TopicUnderstandingService(const infra::DomainProfileStore &profiles,
                                                   const domain::ISemanticEnhancer *enhancer)
    : m_profiles(profiles)
    , m_enhancer(enhancer)
{
}

domain::AppError TopicUnderstandingService::analyze(const domain::TopicUnderstandingRequest &request,
                                                    domain::TopicUnderstandingResult *out) const
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null topic understanding output"));
    *out = domain::TopicUnderstandingResult();

    const QString topic = request.topic.simplified().trimmed();
    if (topic.isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("empty topic for topic understanding"));

    out->warnings = m_profiles.warnings();

    // ---- 1. 规则基线：领域包命中或退回通用模板 ----
    const domain::DomainProfile *pack = m_profiles.match(topic);
    domain::TopicProfile &profile = out->profile;
    profile.topic = topic;
    profile.algorithmVersion = QString::fromLatin1(kAlgorithmVersion);
    profile.generatedBy = QStringLiteral("rule-v1");
    if (pack)
    {
        profile.primaryDomain = pack->primaryDomain;
        profile.direction = pack->direction;
        profile.specificField = pack->specificField;
        profile.knowledgeTypes = pack->knowledgeTypes;
        profile.relatedFields = pack->relatedFields;
        profile.synonyms = pack->synonyms;
        profile.englishNames = pack->englishNames;
        profile.abbreviations = pack->abbreviations;
        profile.broader = pack->broader;
        profile.narrower = pack->narrower;
        profile.adjacent = pack->adjacent;
        profile.basics = pack->basics;
        profile.advanced = pack->advanced;
        profile.practical = pack->practical;
        profile.confusable = pack->confusable;
        profile.domainPackId = pack->id;
        profile.confidence = kPackConfidence;
    }
    else
    {
        // 未匹配领域：领域/方向/细分方向留空，不编造；维度退回通用模板。
        profile.confidence = kNoPackConfidence;
    }

    // ---- 2. 维度：通用模板 + 领域包维度（同 key 覆盖，新 key 追加）----
    out->dimensions = m_profiles.genericDimensions();
    if (pack)
    {
        for (const domain::DiscoveryDimension &packDim : pack->dimensions)
        {
            const int idx = findDimensionIndex(out->dimensions, packDim.key);
            if (idx < 0)
            {
                out->dimensions.append(packDim);
                continue;
            }
            domain::DiscoveryDimension merged = packDim;
            const domain::DiscoveryDimension &base = out->dimensions.at(idx);
            if (merged.description.isEmpty())
                merged.description = base.description;
            if (merged.queryTemplates.isEmpty())
                merged.queryTemplates = base.queryTemplates;
            if (merged.knowledgeType.isEmpty())
                merged.knowledgeType = base.knowledgeType;
            merged.origin = QStringLiteral("domain-pack");
            out->dimensions[idx] = merged;
        }
    }

    // ---- 3. 来源结构分类启发式：分类/标签补充知识类型 ----
    for (const QString &rawCategory : request.sourceHints.categories)
    {
        const QString clean = rawCategory.simplified().trimmed();
        if (clean.isEmpty())
            continue;
        const QString key = normalizedKeyFor(clean);
        bool exists = false;
        for (const QString &existing : profile.knowledgeTypes)
        {
            if (normalizedKeyFor(existing) == key)
            {
                exists = true;
                break;
            }
        }
        if (!exists)
            profile.knowledgeTypes.append(clean);
    }

    // ---- 4. 关键词扩展 ----
    KeywordContext ctx;
    ctx.profile = &profile;
    ctx.enTopic = englishTopicFor(profile);
    ctx.dimensions = &out->dimensions;
    ctx.keywords = &out->keywords;
    ctx.warnings = &out->warnings;
    QHash<QString, int> keywordIndex;
    ctx.index = &keywordIndex;

    // 4.1 根主题（用户输入，priority=1.0，唯一 verified 项）
    addKeyword(ctx, topic, QStringLiteral("core"), QStringLiteral("根主题"),
               domain::KeywordSource::User, domain::KeywordRelationKind::Root,
               QStringLiteral("根主题（用户输入）"), domain::KeywordValidationStatus::Verified,
               1.0, true);

    // 4.2 领域包画像字段扩展
    if (pack)
    {
        auto addFieldList = [&](const QStringList &values, const QString &dimKey,
                                const QString &knowledgeType, domain::KeywordRelationKind relation,
                                const QString &reason) {
            for (const QString &value : values)
            {
                const double priority = keywordPriority(relation, domain::KeywordSource::DomainPack,
                                                        out->dimensions, dimKey);
                addKeyword(ctx, value, dimKey, knowledgeType, domain::KeywordSource::DomainPack,
                           relation, reason, domain::KeywordValidationStatus::Unverified, priority);
            }
        };

        addFieldList(profile.synonyms, QStringLiteral("definition"), QStringLiteral("术语"),
                     domain::KeywordRelationKind::Synonym, QStringLiteral("领域包同义词"));
        addFieldList(profile.abbreviations, QStringLiteral("definition"), QStringLiteral("术语"),
                     domain::KeywordRelationKind::Synonym, QStringLiteral("领域包缩写"));
        addFieldList(profile.englishNames, QStringLiteral("definition"), QStringLiteral("术语"),
                     domain::KeywordRelationKind::Synonym, QStringLiteral("领域包英文名"));
        addFieldList(profile.broader, QStringLiteral("classification"), QStringLiteral("上位概念"),
                     domain::KeywordRelationKind::Broader, QStringLiteral("领域包上位概念（更宽泛）"));
        addFieldList(profile.narrower, QStringLiteral("classification"), QStringLiteral("下位概念"),
                     domain::KeywordRelationKind::Narrower, QStringLiteral("领域包下位概念（更具体）"));
        addFieldList(profile.adjacent, QStringLiteral("comparison"), QStringLiteral("相邻概念"),
                     domain::KeywordRelationKind::Sibling, QStringLiteral("领域包相邻/并列概念"));
        addFieldList(profile.basics, QStringLiteral("definition"), QStringLiteral("基础子主题"),
                     domain::KeywordRelationKind::Subtopic, QStringLiteral("领域包基础子主题"));
        addFieldList(profile.advanced, QStringLiteral("advanced"), QStringLiteral("进阶子主题"),
                     domain::KeywordRelationKind::Subtopic, QStringLiteral("领域包进阶子主题"));
        addFieldList(profile.practical, QStringLiteral("practice"), QStringLiteral("实践子主题"),
                     domain::KeywordRelationKind::Subtopic, QStringLiteral("领域包实践子主题"));
        addFieldList(profile.confusable, QStringLiteral("comparison"), QStringLiteral("易混淆概念"),
                     domain::KeywordRelationKind::Related,
                     QStringLiteral("领域包易混淆概念（仅相关，不自动挂树）"));
    }

    // 4.3 维度示例词（领域包/用户覆盖的维度数据）
    for (const domain::DiscoveryDimension &dim : out->dimensions)
    {
        for (const QString &seed : dim.seedKeywords)
        {
            const double priority = keywordPriority(domain::KeywordRelationKind::Subtopic,
                                                    domain::KeywordSource::DomainPack,
                                                    out->dimensions, dim.key);
            addKeyword(ctx, seed, dim.key, cleanedKnowledgeType(dim),
                       domain::KeywordSource::DomainPack, domain::KeywordRelationKind::Subtopic,
                       QStringLiteral("领域包维度示例词：%1").arg(dim.name),
                       domain::KeywordValidationStatus::Unverified, priority);
        }
    }

    // 4.4 来源结构派生维度与关键词（章节标题/关联术语/搜索建议）
    const QList<domain::QueryTemplate> sourceTemplates = baseQueryTemplates(out->dimensions);

    auto ensureSourceDimension = [&](const QString &key, const QString &name,
                                     const QString &description, const QString &knowledgeType,
                                     double weight) -> QString {
        const int existing = findDimensionIndex(out->dimensions, key);
        if (existing >= 0)
            return key;
        domain::DiscoveryDimension dim;
        dim.key = key;
        dim.name = name;
        dim.description = description;
        dim.weight = weight;
        dim.origin = QStringLiteral("source-derived");
        dim.knowledgeType = knowledgeType;
        dim.queryTemplates = sourceTemplates;
        dim.appliesToRoot = false;
        out->dimensions.append(dim);
        return key;
    };

    for (const QString &rawTitle : request.sourceHints.sectionTitles)
    {
        const QString clean = rawTitle.simplified().trimmed();
        if (clean.isEmpty())
            continue;
        QString dimKey = findDimensionKeyByDisplayName(out->dimensions, clean);
        if (dimKey.isEmpty())
        {
            const QString normalized = normalizedKeyFor(clean);
            const QString base = QStringLiteral("source-") +
                                 QString(normalized).replace(QLatin1Char(' '), QLatin1Char('-'));
            dimKey = uniqueSourceDimensionKey(out->dimensions, base);
            ensureSourceDimension(dimKey, clean, QStringLiteral("来源章节/目录结构派生维度"), clean, 0.9);
        }
        const int dimIdx = findDimensionIndex(out->dimensions, dimKey);
        const QString kType = dimIdx >= 0 ? cleanedKnowledgeType(out->dimensions.at(dimIdx)) : clean;
        const double priority = keywordPriority(domain::KeywordRelationKind::Subtopic,
                                                domain::KeywordSource::SourceStructure,
                                                out->dimensions, dimKey);
        addKeyword(ctx, clean, dimKey, kType, domain::KeywordSource::SourceStructure,
                   domain::KeywordRelationKind::Subtopic, QStringLiteral("来源章节/目录结构"),
                   domain::KeywordValidationStatus::Unverified, priority);
    }

    bool hasRelated = false;
    for (const QString &term : request.sourceHints.relatedTerms)
    {
        if (!term.simplified().trimmed().isEmpty())
        {
            hasRelated = true;
            break;
        }
    }
    if (hasRelated)
    {
        const QString dimKey = ensureSourceDimension(QStringLiteral("source-related"),
                                                     QStringLiteral("来源关联术语"),
                                                     QStringLiteral("来源内链/相关条目/摘要中的术语"),
                                                     QStringLiteral("关联术语"), 0.85);
        for (const QString &term : request.sourceHints.relatedTerms)
        {
            const double priority = keywordPriority(domain::KeywordRelationKind::Related,
                                                    domain::KeywordSource::SourceStructure,
                                                    out->dimensions, dimKey);
            addKeyword(ctx, term, dimKey, QStringLiteral("关联术语"),
                       domain::KeywordSource::SourceStructure, domain::KeywordRelationKind::Related,
                       QStringLiteral("来源关联术语（未验证与主题的相关性）"),
                       domain::KeywordValidationStatus::Unverified, priority);
        }
    }

    bool hasSuggestions = false;
    for (const QString &term : request.sourceHints.suggestionTerms)
    {
        if (!term.simplified().trimmed().isEmpty())
        {
            hasSuggestions = true;
            break;
        }
    }
    if (hasSuggestions)
    {
        const QString dimKey = ensureSourceDimension(QStringLiteral("source-suggestion"),
                                                     QStringLiteral("来源搜索建议"),
                                                     QStringLiteral("来源关键词建议（未验证）"),
                                                     QStringLiteral("搜索建议"), 0.8);
        for (const QString &term : request.sourceHints.suggestionTerms)
        {
            const double priority = keywordPriority(domain::KeywordRelationKind::Related,
                                                    domain::KeywordSource::SourceStructure,
                                                    out->dimensions, dimKey);
            addKeyword(ctx, term, dimKey, QStringLiteral("搜索建议"),
                       domain::KeywordSource::SourceStructure, domain::KeywordRelationKind::Related,
                       QStringLiteral("来源关键词建议（未验证）"),
                       domain::KeywordValidationStatus::Unverified, priority);
        }
    }

    // ---- 5. 可选 LLM 增强（独立于主流程；失败/不可用自动回落规则结果）----
    bool llmApplied = false;
    if (request.llmEnhanced && m_enhancer)
    {
        if (!m_enhancer->available())
        {
            out->warnings.append(QStringLiteral("LLM 增强未启用（未配置），已使用规则结果"));
        }
        else
        {
            // 5.1 主题画像增强（只补缺，不覆盖领域包已识别字段）
            domain::TopicProfile llmProfile;
            domain::AppError llmError = m_enhancer->enhanceTopic(
                topic, request.sourceHints.categories, &llmProfile);
            if (!llmError.isOk())
            {
                out->warnings.append(QStringLiteral("LLM 主题增强失败（%1），已回退规则结果")
                                         .arg(llmError.message()));
            }
            else
            {
                if (profile.primaryDomain.isEmpty() && !llmProfile.primaryDomain.trimmed().isEmpty())
                {
                    profile.primaryDomain = llmProfile.primaryDomain.trimmed();
                    llmApplied = true;
                }
                if (profile.direction.isEmpty() && !llmProfile.direction.trimmed().isEmpty())
                {
                    profile.direction = llmProfile.direction.trimmed();
                    llmApplied = true;
                }
                if (profile.specificField.isEmpty() && !llmProfile.specificField.trimmed().isEmpty())
                {
                    profile.specificField = llmProfile.specificField.trimmed();
                    llmApplied = true;
                }

                const QStringList addedKnowledgeTypes =
                    appendNewUnique(&profile.knowledgeTypes, llmProfile.knowledgeTypes);
                if (!addedKnowledgeTypes.isEmpty())
                    llmApplied = true;
                const QStringList addedRelatedFields =
                    appendNewUnique(&profile.relatedFields, llmProfile.relatedFields);
                if (!addedRelatedFields.isEmpty())
                    llmApplied = true;

                auto mergeLlmField = [&](QStringList *target, const QStringList &incoming,
                                         const QString &dimKey, const QString &knowledgeType,
                                         domain::KeywordRelationKind relation,
                                         const QString &reason) {
                    const QStringList added = appendNewUnique(target, incoming);
                    for (const QString &value : added)
                    {
                        const double priority = keywordPriority(relation, domain::KeywordSource::Llm,
                                                                out->dimensions, dimKey);
                        addKeyword(ctx, value, dimKey, knowledgeType, domain::KeywordSource::Llm,
                                   relation, reason, domain::KeywordValidationStatus::Unverified,
                                   priority);
                        llmApplied = true;
                    }
                };

                mergeLlmField(&profile.synonyms, llmProfile.synonyms, QStringLiteral("definition"),
                              QStringLiteral("术语"), domain::KeywordRelationKind::Synonym,
                              QStringLiteral("LLM 建议同义词（未验证）"));
                mergeLlmField(&profile.englishNames, llmProfile.englishNames,
                              QStringLiteral("definition"), QStringLiteral("术语"),
                              domain::KeywordRelationKind::Synonym,
                              QStringLiteral("LLM 建议英文名（未验证）"));
                mergeLlmField(&profile.abbreviations, llmProfile.abbreviations,
                              QStringLiteral("definition"), QStringLiteral("术语"),
                              domain::KeywordRelationKind::Synonym,
                              QStringLiteral("LLM 建议缩写（未验证）"));
                mergeLlmField(&profile.broader, llmProfile.broader,
                              QStringLiteral("classification"), QStringLiteral("上位概念"),
                              domain::KeywordRelationKind::Broader,
                              QStringLiteral("LLM 建议上位概念（未验证）"));
                mergeLlmField(&profile.narrower, llmProfile.narrower,
                              QStringLiteral("classification"), QStringLiteral("下位概念"),
                              domain::KeywordRelationKind::Narrower,
                              QStringLiteral("LLM 建议下位概念（未验证）"));
                mergeLlmField(&profile.adjacent, llmProfile.adjacent, QStringLiteral("comparison"),
                              QStringLiteral("相邻概念"), domain::KeywordRelationKind::Sibling,
                              QStringLiteral("LLM 建议相邻概念（未验证）"));
                mergeLlmField(&profile.basics, llmProfile.basics, QStringLiteral("definition"),
                              QStringLiteral("基础子主题"), domain::KeywordRelationKind::Subtopic,
                              QStringLiteral("LLM 建议基础子主题（未验证）"));
                mergeLlmField(&profile.advanced, llmProfile.advanced, QStringLiteral("advanced"),
                              QStringLiteral("进阶子主题"), domain::KeywordRelationKind::Subtopic,
                              QStringLiteral("LLM 建议进阶子主题（未验证）"));
                mergeLlmField(&profile.practical, llmProfile.practical, QStringLiteral("practice"),
                              QStringLiteral("实践子主题"), domain::KeywordRelationKind::Subtopic,
                              QStringLiteral("LLM 建议实践子主题（未验证）"));
                mergeLlmField(&profile.confusable, llmProfile.confusable,
                              QStringLiteral("comparison"), QStringLiteral("易混淆概念"),
                              domain::KeywordRelationKind::Related,
                              QStringLiteral("LLM 建议易混淆概念（未验证）"));
            }

            // 5.2 维度建议（不得覆盖已有通用/领域包维度）
            QList<domain::DiscoveryDimension> llmDims;
            llmError = m_enhancer->suggestDimensions(profile, &llmDims);
            if (!llmError.isOk())
            {
                out->warnings.append(QStringLiteral("LLM 维度建议失败（%1），已忽略")
                                         .arg(llmError.message()));
            }
            else
            {
                for (domain::DiscoveryDimension dim : llmDims)
                {
                    dim.key = dim.key.simplified().trimmed();
                    dim.name = dim.name.simplified().trimmed();
                    if (dim.key.isEmpty() || dim.name.isEmpty())
                        continue;
                    if (findDimensionIndex(out->dimensions, dim.key) >= 0)
                        continue;
                    dim.origin = QStringLiteral("llm");
                    dim.appliesToRoot = false;
                    if (dim.weight <= 0.0)
                        dim.weight = 0.8;
                    if (dim.queryTemplates.isEmpty())
                        dim.queryTemplates = sourceTemplates;
                    if (dim.knowledgeType.trimmed().isEmpty())
                        dim.knowledgeType = dim.name;
                    const QStringList seeds = dim.seedKeywords;
                    dim.seedKeywords.clear();
                    out->dimensions.append(dim);
                    llmApplied = true;
                    for (const QString &seed : seeds)
                    {
                        const double priority = keywordPriority(
                            domain::KeywordRelationKind::Subtopic, domain::KeywordSource::Llm,
                            out->dimensions, dim.key);
                        addKeyword(ctx, seed, dim.key, dim.knowledgeType, domain::KeywordSource::Llm,
                                   domain::KeywordRelationKind::Subtopic,
                                   QStringLiteral("LLM 建议维度示例词（未验证）"),
                                   domain::KeywordValidationStatus::Unverified, priority);
                    }
                }
            }

            // 5.3 关键词建议（强制 source=llm / unverified；优先级低于规则与领域包词）
            QList<domain::ExpandedKeyword> llmKeywords;
            llmError = m_enhancer->suggestKeywords(profile, out->keywords, &llmKeywords);
            if (!llmError.isOk())
            {
                out->warnings.append(QStringLiteral("LLM 关键词建议失败（%1），已忽略")
                                         .arg(llmError.message()));
            }
            else
            {
                for (const domain::ExpandedKeyword &raw : llmKeywords)
                {
                    const QString clean = raw.keyword.simplified().trimmed();
                    if (clean.isEmpty())
                        continue;
                    domain::KeywordRelationKind relation = raw.relationToRoot;
                    if (relation == domain::KeywordRelationKind::Root)
                        relation = domain::KeywordRelationKind::Related;
                    QString dimKey = raw.dimension.simplified().trimmed();
                    if (dimKey.isEmpty())
                        dimKey = QStringLiteral("llm");
                    if (findDimensionIndex(out->dimensions, dimKey) < 0)
                    {
                        domain::DiscoveryDimension dim;
                        dim.key = dimKey;
                        dim.name = raw.dimension.trimmed().isEmpty() ? QStringLiteral("LLM 建议")
                                                                     : raw.dimension.trimmed();
                        dim.description = QStringLiteral("LLM 建议维度（未验证）");
                        dim.weight = 0.8;
                        dim.origin = QStringLiteral("llm");
                        dim.knowledgeType = raw.knowledgeType.trimmed().isEmpty()
                                                ? QStringLiteral("LLM 建议")
                                                : raw.knowledgeType.trimmed();
                        dim.queryTemplates = sourceTemplates;
                        dim.appliesToRoot = false;
                        out->dimensions.append(dim);
                    }
                    QString reason = raw.reason.simplified().trimmed();
                    reason = reason.isEmpty() ? QStringLiteral("LLM 建议（未验证）")
                                              : QStringLiteral("LLM 建议（未验证）：%1").arg(reason);
                    const QString kType = raw.knowledgeType.simplified().trimmed().isEmpty()
                                              ? QStringLiteral("LLM 建议")
                                              : raw.knowledgeType.simplified().trimmed();
                    double priority = keywordPriority(relation, domain::KeywordSource::Llm,
                                                      out->dimensions, dimKey);
                    priority = qMin(priority, 0.5);
                    addKeyword(ctx, clean, dimKey, kType, domain::KeywordSource::Llm, relation,
                               reason, domain::KeywordValidationStatus::Unverified, priority);
                    llmApplied = true;
                }
            }
        }
    }

    if (llmApplied)
    {
        profile.generatedBy = QStringLiteral("llm+rule-v1");
        profile.confidence = round3(qMin(0.95, profile.confidence + kLlmConfidenceBonus));
    }

    return domain::AppError();
}

} // namespace application
} // namespace kf
