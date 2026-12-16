#include "Application/SearchFusion.h"

#include <QCryptographicHash>
#include <QHash>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

#include "Infrastructure/TermNormalizer.h"
#include "Infrastructure/TextSimilarity.h"

namespace kf
{
namespace application
{

namespace
{

const QString kGroupPrefix = QStringLiteral("url:");

bool isTrackingParam(const QString &rawKey)
{
    const QString key = rawKey.trimmed().toLower();
    if (key.isEmpty())
        return true;
    if (key.startsWith(QStringLiteral("utm_")))
        return true;
    static const QSet<QString> kTrackingKeys = {
        QStringLiteral("gclid"),    QStringLiteral("gclsrc"),  QStringLiteral("dclid"),
        QStringLiteral("fbclid"),   QStringLiteral("msclkid"), QStringLiteral("yclid"),
        QStringLiteral("mc_cid"),   QStringLiteral("mc_eid"),  QStringLiteral("igshid"),
        QStringLiteral("spm"),      QStringLiteral("ref"),     QStringLiteral("ref_src"),
        QStringLiteral("ref_url"),  QStringLiteral("_hsenc"),  QStringLiteral("_hsmi"),
    };
    return kTrackingKeys.contains(key);
}

struct TitleKey
{
    QString key;
    bool aliasApplied = false;
};

TitleKey makeTitleKey(const QString &title, bool aliasesEnabled)
{
    TitleKey out;
    const domain::NormalizedTerm term =
        infra::TermNormalizer::normalize(title, aliasesEnabled);
    out.key = term.normalized;
    out.aliasApplied = term.aliasApplied;
    return out;
}

/// 组/既有结果的相似度判定辅助索引。
struct ExistingIndex
{
    struct Entry
    {
        domain::DiscoveryResultRecord record;
        QString normalizedUrl;
        QString groupKey;
        QString titleKey;
        QString contentTextNorm;
        bool titleAliasApplied = false;
    };

    QList<Entry> entries;
    QHash<QString, int> byUrl;
    QHash<QString, int> byHash;
    QHash<QString, int> byTitleKey;
};

QString normalizedComparableText(const QString &text)
{
    // 相似度比较前先做术语归一（不改原文证据），并只保留非空文本。
    return infra::TermNormalizer::normalize(text, false).normalized;
}

struct MatchResult
{
    int index = -1;
    domain::DiscoveryResultStatus status = domain::DiscoveryResultStatus::New;
    bool synonym = false;
};

struct Prepared
{
    domain::FusionInput input;
    domain::DiscoveryResultRecord record;
    QString normalizedUrl;
    QString normalizedTitle;
    QString titleKey;
    bool titleAliasApplied = false;
    QString contentHash;
    QString comparableContent;
    bool validUrl = false;
};

Prepared prepare(const domain::FusionInput &input, const domain::FusionOptions &options)
{
    Prepared p;
    p.input = input;
    p.normalizedUrl = SearchFusion::normalizeUrl(input.url);
    p.validUrl = !p.normalizedUrl.isEmpty();
    const TitleKey title = makeTitleKey(input.title, options.aliasesEnabled);
    p.titleKey = title.key;
    p.titleAliasApplied = title.aliasApplied;
    p.normalizedTitle = SearchFusion::normalizeTitle(input.title, options.aliasesEnabled);
    const QString contentSource =
        input.contentText.trimmed().isEmpty() ? input.snippet : input.contentText;
    p.contentHash = SearchFusion::contentHash(contentSource);
    p.comparableContent = normalizedComparableText(contentSource);

    domain::DiscoveryResultRecord &r = p.record;
    r.taskId = input.taskId;
    r.nodeId = input.nodeId;
    r.queryId = input.queryId;
    r.provider = input.provider;
    r.sourceName = input.sourceName.trimmed().isEmpty() ? input.provider : input.sourceName;
    r.sourceType = domain::sourceTypeFromString(input.sourceType);
    r.credibility = input.credibility;
    r.title = input.title;
    r.normalizedTitle = p.normalizedTitle;
    r.url = input.url;
    r.normalizedUrl = p.normalizedUrl;
    r.snippet = input.snippet;
    r.language = input.language;
    r.publishedAt = input.publishedAt;
    r.contentHash = p.contentHash;
    r.collectionStatus = domain::DiscoveryResultStatus::New;
    return p;
}

bool contentSimilar(const QString &left, const QString &right, const domain::FusionOptions &options)
{
    if (options.minContentSimilarChars <= 0)
        return false;
    if (left.size() < options.minContentSimilarChars ||
        right.size() < options.minContentSimilarChars)
    {
        return false;
    }
    return infra::TextSimilarity::scoreValue(left, right, options.aliasesEnabled)
           >= options.similarThreshold;
}

bool titleSimilar(const QString &leftRaw, const QString &leftNorm,
                  const QString &rightRaw, const QString &rightNorm,
                  const domain::FusionOptions &options)
{
    if (leftNorm.isEmpty() || rightNorm.isEmpty())
        return false;
    return infra::TextSimilarity::scoreValue(leftRaw, rightRaw, options.aliasesEnabled)
           >= options.similarThreshold;
}

bool anySimilar(const Prepared &p, const QString &otherTitle,
                const QString &otherNormalizedTitle, const QString &otherComparableContent,
                const domain::FusionOptions &options)
{
    if (options.matchSimilarTitles &&
        titleSimilar(p.input.title, p.normalizedTitle, otherTitle, otherNormalizedTitle, options))
    {
        return true;
    }
    if (options.matchSimilarContent &&
        contentSimilar(p.comparableContent, otherComparableContent, options))
    {
        return true;
    }
    return false;
}

void fillEvidence(const Prepared &p, domain::FusedEvidence *evidence,
                  domain::DiscoveryResultStatus status)
{
    evidence->nodeId = p.input.nodeId;
    evidence->queryId = p.input.queryId;
    evidence->provider = p.input.provider;
    evidence->sourceName = p.record.sourceName;
    evidence->sourceType = p.input.sourceType.trimmed().isEmpty() ? QStringLiteral("other")
                                                                 : p.input.sourceType;
    evidence->credibility = p.input.credibility;
    evidence->url = p.input.url;
    evidence->normalizedUrl = p.normalizedUrl;
    evidence->title = p.input.title;
    evidence->snippet = p.input.snippet;
    evidence->language = p.input.language;
    evidence->publishedAt = p.input.publishedAt;
    evidence->queryKeyword = p.input.queryKeyword;
    evidence->dimension = p.input.dimension;
    evidence->status = status;
}

} // namespace

QString SearchFusion::algorithmVersion()
{
    return QStringLiteral("e11-fusion-v1");
}

QString SearchFusion::normalizeUrl(const QString &rawUrl)
{
    const QString trimmed = rawUrl.trimmed();
    if (trimmed.isEmpty())
        return QString();

    QUrl url(trimmed);
    if (!url.isValid())
        return QString();

    const QString scheme = url.scheme().toLower();
    if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https"))
        return QString();

    const QString host = url.host().toLower();
    if (host.isEmpty())
        return QString();

    url.setScheme(scheme);
    url.setHost(host);
    if ((scheme == QStringLiteral("http") && url.port() == 80) ||
        (scheme == QStringLiteral("https") && url.port() == 443))
    {
        url.setPort(-1);
    }
    url.setFragment(QString());

    QString path = url.path();
    if (path.isEmpty())
        path = QStringLiteral("/");
    while (path.size() > 1 && path.endsWith(QLatin1Char('/')))
        path.chop(1);
    url.setPath(path);

    const QUrlQuery original(url);
    QList<QPair<QString, QString>> kept;
    const QList<QPair<QString, QString>> items = original.queryItems(QUrl::FullyDecoded);
    for (const auto &item : items)
    {
        if (isTrackingParam(item.first))
            continue;
        kept.append(item);
    }
    std::sort(kept.begin(), kept.end(),
              [](const QPair<QString, QString> &a, const QPair<QString, QString> &b) {
                  if (a.first != b.first)
                      return a.first < b.first;
                  return a.second < b.second;
              });
    QUrlQuery normalizedQuery;
    for (const auto &item : kept)
        normalizedQuery.addQueryItem(item.first, item.second);
    url.setQuery(normalizedQuery);

    return url.toString(QUrl::FullyEncoded);
}

QString SearchFusion::normalizeTitle(const QString &title, bool aliasesEnabled)
{
    return infra::TermNormalizer::normalize(title, aliasesEnabled).normalized;
}

QString SearchFusion::contentHash(const QString &content)
{
    QString text = content;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    text.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    text = text.trimmed();
    if (text.isEmpty())
        return QString();
    return QString::fromLatin1(
        QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
}

domain::FusionInput SearchFusion::makeInput(const domain::SearchResultItem &item, qint64 taskId,
                                            qint64 nodeId, qint64 queryId,
                                            const QString &language, const QString &queryKeyword,
                                            const QString &dimension)
{
    domain::FusionInput input;
    input.taskId = taskId;
    input.nodeId = nodeId;
    input.queryId = queryId;
    input.provider = item.providerId;
    input.sourceName = item.sourceName.trimmed().isEmpty() ? item.providerId : item.sourceName;
    input.sourceType = item.sourceType.trimmed().isEmpty() ? QStringLiteral("other")
                                                           : item.sourceType;
    input.credibility = item.credibility;
    input.title = item.title;
    input.url = item.url.toString();
    input.snippet = item.snippet;
    input.language = language;
    input.publishedAt = item.publishedAt;
    input.queryKeyword = queryKeyword;
    input.dimension = dimension;
    return input;
}

domain::AppError SearchFusion::fuse(const QList<domain::FusionInput> &inputs,
                                    domain::FusionOutcome *out)
{
    return fuse(inputs, QList<domain::DiscoveryResultRecord>(), domain::FusionOptions(), out);
}

domain::AppError SearchFusion::fuse(const QList<domain::FusionInput> &inputs,
                                    const QList<domain::DiscoveryResultRecord> &existingResults,
                                    const domain::FusionOptions &options,
                                    domain::FusionOutcome *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("fusion output must not be null"));
    if (options.similarThreshold <= 0.0 || options.similarThreshold > 1.0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("fusion similarThreshold must be in (0, 1]"));
    if (options.minContentSimilarChars < 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("fusion minContentSimilarChars must be >= 0"));

    *out = domain::FusionOutcome();
    out->stats.inputCount = inputs.size();
    if (inputs.isEmpty())
        return domain::AppError::ok();

    // 已落库结果索引：URL / 哈希 / 归一标题 + 原始记录（供相似度比较）。
    ExistingIndex existing;
    for (const domain::DiscoveryResultRecord &record : existingResults)
    {
        const QString normalizedUrl = record.normalizedUrl.trimmed().isEmpty()
                                          ? normalizeUrl(record.url)
                                          : record.normalizedUrl.trimmed();
        if (normalizedUrl.isEmpty())
            continue;
        ExistingIndex::Entry entry;
        entry.record = record;
        entry.normalizedUrl = normalizedUrl;
        entry.groupKey = record.dedupGroupKey.trimmed().isEmpty()
                             ? kGroupPrefix + normalizedUrl
                             : record.dedupGroupKey.trimmed();
        const TitleKey title = makeTitleKey(record.title, options.aliasesEnabled);
        entry.titleKey = title.key;
        entry.titleAliasApplied = title.aliasApplied;
        const QString contentSource = record.snippet;
        entry.contentTextNorm = normalizedComparableText(contentSource);
        const int index = existing.entries.size();
        existing.entries.append(entry);
        if (!existing.byUrl.contains(normalizedUrl))
            existing.byUrl.insert(normalizedUrl, index);
        const QString hash = record.contentHash.trimmed();
        if (!hash.isEmpty() && !existing.byHash.contains(hash))
            existing.byHash.insert(hash, index);
        if (!entry.titleKey.isEmpty() && !existing.byTitleKey.contains(entry.titleKey))
            existing.byTitleKey.insert(entry.titleKey, index);
    }

    auto matchExisting = [&](const Prepared &p) -> MatchResult {
        MatchResult match;
        auto urlIt = existing.byUrl.constFind(p.normalizedUrl);
        if (urlIt != existing.byUrl.constEnd())
        {
            match.index = urlIt.value();
            match.status = domain::DiscoveryResultStatus::DuplicateUrl;
            return match;
        }
        if (!p.contentHash.isEmpty())
        {
            auto hashIt = existing.byHash.constFind(p.contentHash);
            if (hashIt != existing.byHash.constEnd())
            {
                match.index = hashIt.value();
                match.status = domain::DiscoveryResultStatus::DuplicateHash;
                return match;
            }
        }
        if (!p.titleKey.isEmpty())
        {
            auto titleIt = existing.byTitleKey.constFind(p.titleKey);
            if (titleIt != existing.byTitleKey.constEnd())
            {
                match.index = titleIt.value();
                match.status = domain::DiscoveryResultStatus::DuplicateSimilar;
                match.synonym = p.titleAliasApplied ||
                                existing.entries.at(titleIt.value()).titleAliasApplied;
                return match;
            }
        }
        for (int i = 0; i < existing.entries.size(); ++i)
        {
            const ExistingIndex::Entry &entry = existing.entries.at(i);
            const QString otherNormTitle =
                normalizeTitle(entry.record.title, options.aliasesEnabled);
            if (anySimilar(p, entry.record.title, otherNormTitle, entry.contentTextNorm, options))
            {
                match.index = i;
                match.status = domain::DiscoveryResultStatus::DuplicateSimilar;
                return match;
            }
        }
        return match;
    };

    QHash<QString, int> groupByUrl;
    QHash<QString, int> groupByHash;
    QHash<QString, int> groupByTitleKey;
    QList<domain::FusedResult> groups;

    auto matchGroup = [&](const Prepared &p) -> MatchResult {
        MatchResult match;
        auto urlIt = groupByUrl.constFind(p.normalizedUrl);
        if (urlIt != groupByUrl.constEnd())
        {
            match.index = urlIt.value();
            match.status = domain::DiscoveryResultStatus::DuplicateUrl;
            return match;
        }
        if (!p.contentHash.isEmpty())
        {
            auto hashIt = groupByHash.constFind(p.contentHash);
            if (hashIt != groupByHash.constEnd())
            {
                match.index = hashIt.value();
                match.status = domain::DiscoveryResultStatus::DuplicateHash;
                return match;
            }
        }
        if (!p.titleKey.isEmpty())
        {
            auto titleIt = groupByTitleKey.constFind(p.titleKey);
            if (titleIt != groupByTitleKey.constEnd())
            {
                match.index = titleIt.value();
                match.status = domain::DiscoveryResultStatus::DuplicateSimilar;
                const domain::FusedResult &group = groups.at(match.index);
                const domain::FusedEvidence &primary = group.evidences.at(group.primaryIndex);
                match.synonym = p.titleAliasApplied ||
                                makeTitleKey(primary.title, options.aliasesEnabled).aliasApplied;
                return match;
            }
        }
        for (int i = 0; i < groups.size(); ++i)
        {
            const domain::FusedResult &group = groups.at(i);
            const domain::FusedEvidence &primary = group.evidences.at(group.primaryIndex);
            const QString otherNormTitle =
                normalizeTitle(primary.title, options.aliasesEnabled);
            if (anySimilar(p, primary.title, otherNormTitle,
                           normalizedComparableText(primary.snippet), options))
            {
                match.index = i;
                match.status = domain::DiscoveryResultStatus::DuplicateSimilar;
                return match;
            }
        }
        return match;
    };

    for (const domain::FusionInput &input : inputs)
    {
        Prepared p = prepare(input, options);
        if (!p.validUrl)
        {
            // 无法归一为 http(s) URL：保留去空白后的原值以便落库追溯，但不参与判重分组。
            p.record.normalizedUrl = input.url.trimmed();
            p.record.collectionStatus = domain::DiscoveryResultStatus::Skipped;
            p.record.dedupGroupKey.clear();
            if (p.record.errorMessage.trimmed().isEmpty())
                p.record.errorMessage = QStringLiteral("invalid url");
            out->records.append(p.record);
            ++out->stats.skippedCount;
            continue;
        }

        // 1) 先与已落库结果判重：只标记 duplicate_*，不新建组。
        const MatchResult existingMatch = matchExisting(p);
        if (existingMatch.index >= 0)
        {
            const ExistingIndex::Entry &entry = existing.entries.at(existingMatch.index);
            p.record.collectionStatus = existingMatch.status;
            p.record.dedupGroupKey = entry.groupKey;
            if (p.record.contentHash.trimmed().isEmpty())
                p.record.contentHash = entry.record.contentHash;
            out->records.append(p.record);
            ++out->stats.existingDuplicateCount;
            if (existingMatch.status == domain::DiscoveryResultStatus::DuplicateUrl)
                ++out->stats.duplicateUrlCount;
            else if (existingMatch.status == domain::DiscoveryResultStatus::DuplicateHash)
                ++out->stats.duplicateHashCount;
            else
                ++out->stats.duplicateSimilarCount;
            if (existingMatch.synonym)
                ++out->stats.synonymMergedCount;
            continue;
        }

        // 2) 批内判重：URL → 哈希 → 同义/同形标题 → 相似度；命中则合并证据。
        const MatchResult groupMatch = matchGroup(p);
        if (groupMatch.index >= 0)
        {
            domain::FusedResult &group = groups[groupMatch.index];
            p.record.collectionStatus = groupMatch.status;
            p.record.dedupGroupKey = group.dedupGroupKey;
            domain::FusedEvidence evidence;
            fillEvidence(p, &evidence, groupMatch.status);
            group.evidences.append(evidence);
            out->records.append(p.record);
            if (input.credibility > group.credibility)
            {
                group.credibility = input.credibility;
                group.sourceType = evidence.sourceType;
            }
            if (group.contentHash.isEmpty() && !p.contentHash.isEmpty())
            {
                group.contentHash = p.contentHash;
                if (!groupByHash.contains(p.contentHash))
                    groupByHash.insert(p.contentHash, groupMatch.index);
            }
            if (groupMatch.status == domain::DiscoveryResultStatus::DuplicateUrl)
                ++out->stats.duplicateUrlCount;
            else if (groupMatch.status == domain::DiscoveryResultStatus::DuplicateHash)
                ++out->stats.duplicateHashCount;
            else
                ++out->stats.duplicateSimilarCount;
            if (groupMatch.synonym)
                ++out->stats.synonymMergedCount;
            continue;
        }

        // 3) 新唯一组：建立代表组与首条证据。
        domain::FusedResult group;
        group.dedupGroupKey = kGroupPrefix + p.normalizedUrl;
        group.url = p.record.url;
        group.normalizedUrl = p.normalizedUrl;
        group.title = p.record.title;
        group.normalizedTitle = p.normalizedTitle;
        group.snippet = p.record.snippet;
        group.language = p.record.language;
        group.publishedAt = p.record.publishedAt;
        group.contentHash = p.contentHash;
        group.sourceType = p.input.sourceType.trimmed().isEmpty() ? QStringLiteral("other")
                                                                  : p.input.sourceType;
        group.credibility = p.record.credibility;
        group.primaryIndex = 0;
        domain::FusedEvidence primaryEvidence;
        fillEvidence(p, &primaryEvidence, domain::DiscoveryResultStatus::New);
        group.evidences.append(primaryEvidence);

        const int groupIndex = groups.size();
        groups.append(group);
        p.record.collectionStatus = domain::DiscoveryResultStatus::New;
        p.record.dedupGroupKey = group.dedupGroupKey;
        out->records.append(p.record);
        ++out->stats.uniqueCount;

        groupByUrl.insert(p.normalizedUrl, groupIndex);
        if (!p.contentHash.isEmpty() && !groupByHash.contains(p.contentHash))
            groupByHash.insert(p.contentHash, groupIndex);
        if (!p.titleKey.isEmpty() && !groupByTitleKey.contains(p.titleKey))
            groupByTitleKey.insert(p.titleKey, groupIndex);
    }

    for (const domain::FusedResult &group : groups)
    {
        if (group.evidences.size() > 1)
            ++out->stats.multiSourceGroupCount;
    }
    out->groups = groups;
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
