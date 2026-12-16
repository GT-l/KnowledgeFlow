#include "Application/QueryPlanner.h"

#include <QHash>
#include <QStringList>

#include <algorithm>
#include <cmath>

#include "Infrastructure/TermNormalizer.h"

namespace kf
{
namespace application
{

namespace
{

bool containsCjk(const QString &text)
{
    for (const QChar ch : text)
    {
        const ushort code = ch.unicode();
        if ((code >= 0x3400 && code <= 0x4DBF) || (code >= 0x4E00 && code <= 0x9FFF) ||
            (code >= 0xF900 && code <= 0xFAFF))
            return true;
    }
    return false;
}

QString inferLanguage(const QString &text)
{
    return containsCjk(text) ? QStringLiteral("zh") : QStringLiteral("en");
}

QString normalizeKey(const QString &text)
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

double templatePriority(double keywordPriority, double dimWeight, double tplWeight)
{
    const double dimNorm = qBound(0.2, dimWeight / 1.3, 1.0);
    const double tplNorm = qBound(0.2, tplWeight / 1.2, 1.0);
    const double factor = 0.6 + 0.25 * dimNorm + 0.15 * tplNorm;
    return qBound(0.01, keywordPriority * factor, 0.99);
}

struct LocalCandidate
{
    QString text;
    QString language;
    QString dimension;
    QString intent;
    QString reason;
    double priority = 0.0;
};

struct QueryCandidate
{
    domain::PlannedQuery query;
    int order = 0;
};

} // namespace

domain::AppError QueryPlanner::plan(const domain::TopicUnderstandingResult &understanding,
                                    const QList<domain::QueryProviderTarget> &targets,
                                    const domain::DiscoveryConfig &config,
                                    QList<domain::PlannedQuery> *outPlan) const
{
    if (!outPlan)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null query plan output"));
    outPlan->clear();

    const QString topic = understanding.profile.topic.simplified().trimmed();
    if (topic.isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("empty topic for query planning"));
    if (config.maxQueriesPerNode <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("maxQueriesPerNode must be positive"));

    const int budget = qBound(1, config.maxQueriesPerNode, 100);

    // 目标来源：空 → 一个虚拟默认来源；非空但全部不支持关键词搜索 → 空计划（合法）。
    QList<domain::QueryProviderTarget> usableTargets;
    for (const domain::QueryProviderTarget &target : targets)
    {
        if (target.keywordSearch)
            usableTargets.append(target);
    }
    if (usableTargets.isEmpty())
    {
        if (!targets.isEmpty())
            return domain::AppError();
        domain::QueryProviderTarget fallback;
        fallback.keywordSearch = true;
        fallback.credibility = 0.5;
        usableTargets.append(fallback);
    }

    QHash<QString, const domain::DiscoveryDimension *> dimMap;
    for (const domain::DiscoveryDimension &dim : understanding.dimensions)
        dimMap.insert(dim.key, &dim);

    const QString topicNorm = normalizeKey(topic);
    const QString enTopic = englishTopicFor(understanding.profile);

    // 确保根主题关键词存在（缺失时自动补充）。
    QList<domain::ExpandedKeyword> keywords = understanding.keywords;
    int rootIndex = -1;
    for (int i = 0; i < keywords.size(); ++i)
    {
        const domain::ExpandedKeyword &kw = keywords.at(i);
        if (kw.normalizedKey == topicNorm || kw.relationToRoot == domain::KeywordRelationKind::Root)
        {
            rootIndex = i;
            break;
        }
    }
    if (rootIndex < 0)
    {
        domain::ExpandedKeyword root;
        root.keyword = topic;
        root.normalizedKey = topicNorm;
        root.dimension = QStringLiteral("core");
        root.knowledgeType = QStringLiteral("根主题");
        root.source = domain::KeywordSource::User;
        root.relationToRoot = domain::KeywordRelationKind::Root;
        root.recommendedQuery = topic;
        root.priority = 1.0;
        root.reason = QStringLiteral("根主题（自动补充）");
        root.validationStatus = domain::KeywordValidationStatus::Verified;
        root.language = inferLanguage(topic);
        keywords.prepend(root);
        rootIndex = 0;
    }

    QList<domain::PlannedQuery> selected;
    selected.reserve(keywords.size() * budget);

    for (int kwIndex = 0; kwIndex < keywords.size(); ++kwIndex)
    {
        const domain::ExpandedKeyword &kw = keywords.at(kwIndex);
        const bool isRoot = kwIndex == rootIndex ||
                            kw.relationToRoot == domain::KeywordRelationKind::Root ||
                            kw.normalizedKey == topicNorm;
        const double kwPriority = qBound(0.0, kw.priority, 1.0);

        QList<LocalCandidate> local;
        auto addLocal = [&local](const QString &text, const QString &language,
                                 const QString &dimension, const QString &intent,
                                 const QString &reason, double priority) {
            const QString clean = text.simplified().trimmed();
            if (clean.isEmpty() || clean.contains(QLatin1Char('{')) ||
                clean.contains(QLatin1Char('}')))
                return;
            LocalCandidate candidate;
            candidate.text = clean;
            candidate.language = language.isEmpty() ? inferLanguage(clean) : language;
            candidate.dimension = dimension;
            candidate.intent = intent.isEmpty() ? QStringLiteral("general") : intent;
            candidate.reason = reason;
            candidate.priority = qBound(0.01, round3(priority), 0.99);
            local.append(candidate);
        };

        if (isRoot)
        {
            // 根主题原始查询：中文主题只发 zh；非中文主题可作为中英文来源的通用查询。
            const QString rootLang = inferLanguage(topic);
            const double rawPriority = qBound(0.01, kwPriority, 0.99);
            addLocal(topic, rootLang, QStringLiteral("core"), QStringLiteral("topic"),
                     QStringLiteral("根主题查询"), rawPriority);
            if (rootLang == QStringLiteral("en"))
            {
                addLocal(topic, QStringLiteral("zh"), QStringLiteral("core"),
                         QStringLiteral("topic"), QStringLiteral("根主题查询"), rawPriority);
            }

            // 根主题维度查询：所有参与根查询的维度模板（中/英按模板语言生成）。
            for (const domain::DiscoveryDimension &dim : understanding.dimensions)
            {
                if (!dim.appliesToRoot)
                    continue;
                for (const domain::QueryTemplate &tpl : dim.queryTemplates)
                {
                    const QString lang = tpl.language.isEmpty() ? inferLanguage(tpl.text)
                                                                : tpl.language.toLower();
                    QString keywordForLang;
                    QString topicForLang;
                    QString keywordEn;
                    if (lang == QStringLiteral("en"))
                    {
                        if (enTopic.isEmpty())
                            continue;
                        keywordForLang = enTopic;
                        topicForLang = enTopic;
                        keywordEn = enTopic;
                    }
                    else
                    {
                        keywordForLang = topic;
                        topicForLang = topic;
                        keywordEn = enTopic;
                    }
                    bool missing = false;
                    const QString rendered = renderTemplate(tpl.text, keywordForLang, keywordEn,
                                                            topicForLang, enTopic, dim.name,
                                                            &missing);
                    if (rendered.isEmpty())
                        continue;
                    const double priority = templatePriority(kwPriority, dim.weight, tpl.weight);
                    addLocal(rendered, lang, dim.key, tpl.intent,
                             QStringLiteral("维度模板：%1").arg(dim.name), priority);
                }
            }
        }
        else
        {
            // 关键词推荐查询。
            const QString recommended = kw.recommendedQuery.simplified().trimmed();
            if (!recommended.isEmpty())
            {
                addLocal(recommended, inferLanguage(recommended), kw.dimension,
                         QStringLiteral("recommended"), QStringLiteral("关键词推荐查询"),
                         kwPriority * 0.9);
            }

            // 关键词所属维度的同语言模板查询。
            const domain::DiscoveryDimension *dimPtr = dimMap.value(kw.dimension, nullptr);
            if (dimPtr)
            {
                const QString kwLang = kw.language.isEmpty() ? inferLanguage(kw.keyword)
                                                             : kw.language.toLower();
                for (const domain::QueryTemplate &tpl : dimPtr->queryTemplates)
                {
                    const QString lang = tpl.language.isEmpty() ? inferLanguage(tpl.text)
                                                                : tpl.language.toLower();
                    if (lang != kwLang)
                        continue;
                    const QString topicForLang = (lang == QStringLiteral("en")) ? enTopic
                                                                                 : topic;
                    const QString keywordEn = (kwLang == QStringLiteral("en")) ? kw.keyword
                                                                                : QString();
                    bool missing = false;
                    const QString rendered = renderTemplate(tpl.text, kw.keyword, keywordEn,
                                                            topicForLang, enTopic, dimPtr->name,
                                                            &missing);
                    if (rendered.isEmpty())
                        continue;
                    const double priority = templatePriority(kwPriority, dimPtr->weight, tpl.weight);
                    addLocal(rendered, lang, dimPtr->key, tpl.intent,
                             QStringLiteral("维度模板：%1").arg(dimPtr->name), priority);
                }
            }
        }

        // 展开到各来源：按来源语言能力过滤，来源内按归一化查询文本去重。
        QList<QueryCandidate> candidates;
        QHash<QString, int> seen;
        int order = 0;
        for (const LocalCandidate &localCand : local)
        {
            for (const domain::QueryProviderTarget &target : usableTargets)
            {
                if (!target.languages.isEmpty() &&
                    !target.languages.contains(localCand.language))
                    continue;
                const QString normalizedQuery = normalizeKey(localCand.text);
                if (normalizedQuery.isEmpty())
                    continue;
                const QString dedupeKey = target.providerId + QLatin1Char('|') + normalizedQuery;
                const double credibility = qBound(0.0, target.credibility, 1.0);
                const double priority = qBound(
                    0.01, round3(localCand.priority * (0.9 + 0.1 * credibility)), 0.99);

                domain::PlannedQuery planned;
                planned.keyword = kw.keyword;
                planned.normalizedKeyword = kw.normalizedKey.isEmpty() ? normalizeKey(kw.keyword)
                                                                       : kw.normalizedKey;
                planned.queryText = localCand.text;
                planned.normalizedQuery = normalizedQuery;
                planned.language = localCand.language;
                planned.dimension = localCand.dimension;
                planned.intent = localCand.intent;
                planned.providerId = target.providerId;
                planned.sourceType = target.sourceType;
                planned.reason = target.providerId.isEmpty()
                                     ? localCand.reason
                                     : QStringLiteral("%1 → %2").arg(localCand.reason,
                                                                      target.providerId);
                planned.priority = priority;

                const auto it = seen.constFind(dedupeKey);
                if (it != seen.constEnd())
                {
                    QueryCandidate &existing = candidates[it.value()];
                    if (planned.priority > existing.query.priority + 1e-9)
                        existing.query = planned;
                    continue;
                }
                QueryCandidate candidate;
                candidate.query = planned;
                candidate.order = order++;
                seen.insert(dedupeKey, candidates.size());
                candidates.append(candidate);
            }
        }

        // 预算：按优先级选取；同优先级优先照顾当前选中数较少的来源（来源均衡）。
        QHash<QString, int> providerSelected;
        int selectedCount = 0;
        while (selectedCount < budget && !candidates.isEmpty())
        {
            int bestIdx = 0;
            for (int i = 1; i < candidates.size(); ++i)
            {
                const QueryCandidate &best = candidates.at(bestIdx);
                const QueryCandidate &cur = candidates.at(i);
                bool better = false;
                if (cur.query.priority > best.query.priority + 1e-9)
                {
                    better = true;
                }
                else if (qAbs(cur.query.priority - best.query.priority) <= 1e-9)
                {
                    const int bestCount = providerSelected.value(best.query.providerId, 0);
                    const int curCount = providerSelected.value(cur.query.providerId, 0);
                    if (curCount != bestCount)
                    {
                        better = curCount < bestCount;
                    }
                    else if (cur.query.providerId != best.query.providerId)
                    {
                        better = cur.query.providerId < best.query.providerId;
                    }
                    else if (cur.query.normalizedQuery != best.query.normalizedQuery)
                    {
                        better = cur.query.normalizedQuery < best.query.normalizedQuery;
                    }
                    else
                    {
                        better = cur.order < best.order;
                    }
                }
                if (better)
                    bestIdx = i;
            }
            const QueryCandidate chosen = candidates.takeAt(bestIdx);
            providerSelected[chosen.query.providerId] += 1;
            selected.append(chosen.query);
            ++selectedCount;
        }
    }

    // 全局确定性排序：优先级降序 → 来源 id → 查询文本 → 关键词。
    std::sort(selected.begin(), selected.end(),
              [](const domain::PlannedQuery &a, const domain::PlannedQuery &b) {
                  if (qAbs(a.priority - b.priority) > 1e-9)
                      return a.priority > b.priority;
                  if (a.providerId != b.providerId)
                      return a.providerId < b.providerId;
                  if (a.normalizedQuery != b.normalizedQuery)
                      return a.normalizedQuery < b.normalizedQuery;
                  if (a.normalizedKeyword != b.normalizedKeyword)
                      return a.normalizedKeyword < b.normalizedKeyword;
                  return a.dimension < b.dimension;
              });

    *outPlan = selected;
    return domain::AppError();
}

} // namespace application
} // namespace kf
