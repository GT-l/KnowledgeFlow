#include "Application/AcquisitionService.h"

#include <QHash>
#include <QSet>

#include <memory>

#include "Application/BuildKnowledgeCandidatesUseCase.h"
#include "Application/CollectResourcesUseCase.h"
#include "Application/ParseResourcesUseCase.h"
#include "Application/SubjectGuard.h"
#include "Infrastructure/HtmlContentParser.h"
#include "Infrastructure/PlainTextParser.h"
#include "Infrastructure/SubjectAccess.h"
#include "Infrastructure/WikipediaSearchProvider.h"

namespace kf
{
namespace application
{

namespace
{

QString resolveEndpoint(const QString &endpoint)
{
    const QString trimmed = endpoint.trimmed();
    return trimmed.isEmpty() ? QStringLiteral("https://zh.wikipedia.org/w/api.php") : trimmed;
}

QString resolveWikiBaseUrl(const QString &baseUrl)
{
    const QString trimmed = baseUrl.trimmed();
    return trimmed.isEmpty() ? QStringLiteral("https://zh.wikipedia.org/wiki") : trimmed;
}

/// 抓取结果由 A05 只保存解码后的文本，不存 MIME；按内容形态选择 A06 解析器。
bool looksLikeHtml(const QString &content)
{
    const QString head = content.trimmed().left(512).toLower();
    return head.startsWith(QLatin1Char('<')) || head.contains(QStringLiteral("<html"))
           || head.contains(QStringLiteral("<body")) || head.contains(QStringLiteral("<!doctype"));
}

/// E10：摘要片段限长（与 BuildKnowledgeCandidatesUseCase 的 snippet 口径一致）。
QString boundedSnippet(const QString &text, int maxChars = 160)
{
    const QString simplified = text.simplified();
    if (simplified.size() <= maxChars)
        return simplified;
    return simplified.left(maxChars) + QStringLiteral("…");
}

/// E10：构造一条结构证据（章节标题 / 正文片段 / 标题级证据）。
domain::CandidateEvidence structureEvidence(qint64 resourceId,
                                            const domain::StoredSegment *segment,
                                            const QString &fallbackText,
                                            const QString &relationType)
{
    domain::CandidateEvidence evidence;
    evidence.resourceId = resourceId;
    evidence.segmentId = segment ? segment->id : 0;
    const QString raw = segment
                            ? (segment->heading.isEmpty() ? segment->text : segment->heading)
                            : fallbackText;
    evidence.evidenceText = boundedSnippet(raw);
    evidence.evidenceStart = 0;
    evidence.evidenceEnd = evidence.evidenceText.size();
    evidence.weight = 1.0;
    evidence.relationType = relationType;
    return evidence;
}

/// E10：页面第一条正文（非标题）片段文本；找不到返回空。
QString firstContentText(const QList<domain::StoredSegment> &segments)
{
    for (const domain::StoredSegment &segment : segments)
    {
        if (segment.heading.trimmed().isEmpty() && !segment.text.trimmed().isEmpty())
            return segment.text;
    }
    return QString();
}

/// E10：页面级证据——标题级证据 + 前两条正文片段（给根条目与相关条目节点用）。
QList<domain::CandidateEvidence> pageEvidence(qint64 resourceId, const QString &title,
                                              const QList<domain::StoredSegment> &segments,
                                              const QString &relationType)
{
    QList<domain::CandidateEvidence> evidence;
    if (resourceId <= 0)
        return evidence;
    evidence.append(structureEvidence(resourceId, nullptr, title, relationType));
    int contentCount = 0;
    for (const domain::StoredSegment &segment : segments)
    {
        if (!segment.heading.trimmed().isEmpty() || segment.text.trimmed().isEmpty())
            continue;
        evidence.append(structureEvidence(resourceId, &segment, segment.text, relationType));
        if (++contentCount >= 2)
            break;
    }
    return evidence;
}

} // namespace

AcquisitionService::AcquisitionService(infra::Database &db,
                                       const QString &endpoint,
                                       const QString &wikiBaseUrl,
                                       domain::AcquisitionOptions options)
    : m_db(db)
    , m_options(std::move(options))
    , m_resources(db)
    , m_knowledge(db)
    , m_stopWords()
    , m_tokenizer(m_stopWords)
    , m_extractor()
{
    m_defaultProviderId = QStringLiteral("wikipedia");
    m_registry.addProvider(std::make_shared<infra::WikipediaSearchProvider>(
        m_options, resolveEndpoint(endpoint), resolveWikiBaseUrl(wikiBaseUrl)));
}

AcquisitionService::AcquisitionService(infra::Database &db, const ProviderRegistry &registry,
                                       const QString &defaultProviderId,
                                       domain::AcquisitionOptions options)
    : m_db(db)
    , m_options(std::move(options))
    , m_registry(registry)
    , m_defaultProviderId(defaultProviderId.trimmed().isEmpty()
                              ? QStringLiteral("wikipedia")
                              : defaultProviderId.trimmed())
    , m_resources(db)
    , m_knowledge(db)
    , m_stopWords()
    , m_tokenizer(m_stopWords)
    , m_extractor()
{
}

const domain::ISearchProvider *AcquisitionService::defaultProvider() const
{
    const std::shared_ptr<domain::ISearchProvider> provider = m_registry.find(m_defaultProviderId);
    return provider.get();
}

domain::AppError AcquisitionService::suggestKeywords(qint64 subjectId, const QString &keyword,
                                                     int maxSuggestions,
                                                     QList<domain::KeywordSuggestion> *out)
{
    if (out)
        out->clear();
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null keyword suggestion output"));
    }
    if (subjectId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subjectId must be positive"));
    }
    if (keyword.trimmed().isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("请输入要细化的关键词"));
    }
    if (maxSuggestions < 1 || maxSuggestions > 50)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("maxSuggestions must be between 1 and 50"));
    }

    const domain::AppError writable = guard::requireWritableSubject(m_db, subjectId);
    if (!writable.isOk())
        return writable;

    domain::SearchRequest request;
    request.subjectId = subjectId;
    request.keyword = keyword.trimmed();
    request.language = QStringLiteral("zh");
    request.maxResults = maxSuggestions;

    const domain::ISearchProvider *provider = defaultProvider();
    if (!provider)
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("默认搜索来源未注册：%1").arg(m_defaultProviderId));
    }

    QList<domain::KeywordSuggestion> suggestions;
    const domain::AppError suggestError =
        provider->suggest(request, domain::CancellationToken(), &suggestions);
    if (!suggestError.isOk())
        return suggestError;

    *out = suggestions;
    return domain::AppError::ok();
}

domain::AppError AcquisitionService::search(qint64 subjectId, const QString &keyword,
                                            int maxResults,
                                            QList<domain::SearchResultItem> *out)
{
    if (out)
        out->clear();
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null search result output"));
    }
    if (subjectId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subjectId must be positive"));
    }
    if (keyword.trimmed().isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("请输入搜索关键词"));
    }
    if (maxResults < 1 || maxResults > 50)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("maxResults must be between 1 and 50"));
    }

    const domain::AppError writable = guard::requireWritableSubject(m_db, subjectId);
    if (!writable.isOk())
        return writable;

    domain::SearchRequest request;
    request.subjectId = subjectId;
    request.keyword = keyword.trimmed();
    request.language = QStringLiteral("zh");
    request.maxResults = maxResults;

    const domain::ISearchProvider *provider = defaultProvider();
    if (!provider)
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("默认搜索来源未注册：%1").arg(m_defaultProviderId));
    }

    QList<domain::SearchResultItem> hits;
    const domain::AppError searchError =
        provider->search(request, domain::CancellationToken(), &hits);
    if (!searchError.isOk())
        return searchError;

    // 只接受 http/https 条目；其它协议不会被抓取，也不交给界面假装可选。
    QList<domain::SearchResultItem> usable;
    usable.reserve(hits.size());
    for (const domain::SearchResultItem &hit : hits)
    {
        if (hit.url.isEmpty())
            continue;
        if (hit.url.scheme() != QStringLiteral("http") &&
            hit.url.scheme() != QStringLiteral("https"))
            continue;
        usable.append(hit);
    }
    if (usable.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("搜索结果中没有可抓取的 http/https 条目"));
    }
    *out = usable;
    return domain::AppError::ok();
}

domain::AppError AcquisitionService::searchMulti(qint64 subjectId, const QString &keyword,
                                                 const QString &language,
                                                 int maxResultsPerProvider,
                                                 const QStringList &providerIds,
                                                 domain::CancellationToken token,
                                                 MultiSearchResult *out)
{
    if (out)
        *out = MultiSearchResult();
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null multi search result"));
    }
    if (subjectId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subjectId must be positive"));
    }
    const QString cleanKeyword = keyword.trimmed();
    if (cleanKeyword.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("请输入搜索关键词"));
    }
    if (maxResultsPerProvider < 1 || maxResultsPerProvider > 50)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("maxResultsPerProvider must be between 1 and 50"));
    }

    const domain::AppError writable = guard::requireWritableSubject(m_db, subjectId);
    if (!writable.isOk())
        return writable;

    const QString cleanLanguage = language.trimmed().toLower();

    struct Candidate
    {
        std::shared_ptr<domain::ISearchProvider> provider;
        QString providerId;
        QString displayName;
        domain::AppError preError;
        bool hasPreError = false;
    };
    QList<Candidate> candidates;
    if (!providerIds.isEmpty())
    {
        for (const QString &rawId : providerIds)
        {
            const QString id = rawId.trimmed();
            if (id.isEmpty())
                continue;
            Candidate candidate;
            candidate.providerId = id;
            candidate.displayName = id;
            std::shared_ptr<domain::ISearchProvider> provider = m_registry.find(id);
            if (!provider)
            {
                candidate.preError = domain::AppError(
                    domain::ErrorCode::NotFound,
                    QStringLiteral("未注册的搜索来源：%1").arg(id));
                candidate.hasPreError = true;
            }
            else
            {
                const domain::ProviderInfo info = provider->providerInfo();
                if (info.displayName.trimmed().isEmpty() == false)
                    candidate.displayName = info.displayName.trimmed();
                if (!provider->capabilities().keywordSearch)
                {
                    candidate.preError = domain::AppError(
                        domain::ErrorCode::NotFound,
                        QStringLiteral("搜索来源不支持关键词搜索：%1").arg(id));
                    candidate.hasPreError = true;
                }
                else
                {
                    candidate.provider = provider;
                }
            }
            candidates.append(candidate);
        }
    }
    else
    {
        const QList<std::shared_ptr<domain::ISearchProvider>> providers =
            m_registry.keywordSearchProviders(cleanLanguage);
        for (const auto &provider : providers)
        {
            const domain::ProviderInfo info = provider->providerInfo();
            Candidate candidate;
            candidate.provider = provider;
            candidate.providerId = info.id.trimmed().isEmpty() ? provider->name() : info.id.trimmed();
            candidate.displayName = info.displayName.trimmed().isEmpty()
                                        ? candidate.providerId
                                        : info.displayName.trimmed();
            candidates.append(candidate);
        }
    }

    if (candidates.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("没有可用的多来源搜索来源"));
    }

    domain::AppError firstError;
    bool hasFirstError = false;
    for (const Candidate &candidate : candidates)
    {
        if (token.isCancelled())
        {
            return domain::AppError(domain::ErrorCode::UserCancelled,
                                    QStringLiteral("multi-source search cancelled"));
        }
        ProviderOutcome outcome;
        outcome.providerId = candidate.providerId;
        outcome.displayName = candidate.displayName;
        if (candidate.hasPreError)
        {
            outcome.error = candidate.preError;
            out->outcomes.append(outcome);
            ++out->failedProviders;
            if (!hasFirstError)
            {
                firstError = candidate.preError;
                hasFirstError = true;
            }
            continue;
        }

        const std::shared_ptr<domain::ISearchProvider> &provider = candidate.provider;
        const domain::ProviderInfo info = provider->providerInfo();

        domain::SearchRequest request;
        request.subjectId = subjectId;
        request.keyword = cleanKeyword;
        request.language = cleanLanguage;
        request.maxResults = maxResultsPerProvider;

        QList<domain::SearchResultItem> hits;
        const domain::AppError err = provider->search(request, token, &hits);
        if (!err.isOk())
        {
            outcome.error = err;
            out->outcomes.append(outcome);
            ++out->failedProviders;
            if (err.code() == domain::ErrorCode::UserCancelled)
                return err;
            if (!hasFirstError)
            {
                firstError = err;
                hasFirstError = true;
            }
            continue;
        }

        int added = 0;
        for (const domain::SearchResultItem &hit : hits)
        {
            if (added >= maxResultsPerProvider)
                break;
            if (!hit.url.isValid() || (hit.url.scheme() != QStringLiteral("http") &&
                                       hit.url.scheme() != QStringLiteral("https")))
            {
                continue;
            }
            domain::SearchResultItem item = hit;
            if (item.providerId.isEmpty())
                item.providerId = outcome.providerId;
            if (item.sourceType.isEmpty())
                item.sourceType = info.sourceType;
            if (item.sourceName.isEmpty())
                item.sourceName = outcome.displayName;
            item.credibility = info.credibility;
            out->items.append(item);
            ++added;
        }
        outcome.resultCount = added;
        out->outcomes.append(outcome);
        ++out->successProviders;
    }

    if (out->successProviders == 0)
    {
        if (hasFirstError)
            return firstError;
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("多来源搜索没有成功来源"));
    }
    return domain::AppError::ok();
}

domain::AppError AcquisitionService::collectSelected(
    qint64 subjectId, const QList<domain::SearchResultItem> &items,
    domain::CancellationToken token, Result *out)
{
    if (out)
        *out = Result();
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null acquisition result"));
    }
    if (subjectId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subjectId must be positive"));
    }

    const domain::AppError writable = guard::requireWritableSubject(m_db, subjectId);
    if (!writable.isOk())
        return writable;
    if (items.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("请至少选择一篇要抓取的文章"));
    }

    out->selected = items.size();

    // ---- 1. A05 抓取落库（复用，不重写） ----
    const domain::ISearchProvider *provider = defaultProvider();
    if (!provider)
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("默认搜索来源未注册：%1").arg(m_defaultProviderId));
    }

    CollectResourcesUseCase collectUseCase(*provider, m_resources, m_options);
    CollectResourcesUseCase::Result collectResult;
    const domain::AppError collectError =
        collectUseCase.collectItems(subjectId, QString(), items, token, nullptr, &collectResult);
    out->saved = collectResult.saved;
    out->skipped = collectResult.skipped;
    out->failed = collectResult.failed;
    out->resourceIds = collectResult.resourceIds;
    out->errors = collectResult.errors;
    if (!collectError.isOk())
        return collectError;

    // ---- 2. A06 清洗解析：按内容形态选 HTML 或纯文本解析器 ----
    infra::HtmlContentParser htmlParser;
    infra::PlainTextParser textParser;
    ParseResourcesUseCase htmlParse(htmlParser, m_resources);
    ParseResourcesUseCase textParse(textParser, m_resources);

    for (qint64 resourceId : collectResult.resourceIds)
    {
        if (token.isCancelled())
        {
            const domain::AppError cancelled(domain::ErrorCode::UserCancelled,
                                             QStringLiteral("acquisition cancelled"));
            out->errors.append(cancelled.message());
            return cancelled;
        }

        domain::ResourceRecord record;
        const domain::AppError findError = m_resources.findById(resourceId, &record);
        if (!findError.isOk())
        {
            ++out->parseFailed;
            out->errors.append(QStringLiteral("资料 #%1：%2")
                                   .arg(resourceId)
                                   .arg(findError.message()));
            continue;
        }

        ParseResourcesUseCase::Result parseResult;
        domain::CleanDocument document;
        ParseResourcesUseCase &useCase = looksLikeHtml(record.content) ? htmlParse : textParse;
        const domain::AppError parseError = useCase.parseOne(resourceId, &document, &parseResult);
        out->parsed += parseResult.parsed;
        out->parseSkipped += parseResult.skipped;
        out->parseFailed += parseResult.failed;
        out->errors.append(parseResult.errors);
        if (!parseError.isOk() && parseResult.errors.isEmpty())
        {
            ++out->parseFailed;
            out->errors.append(QStringLiteral("资料 #%1：%2")
                                   .arg(resourceId)
                                   .arg(parseError.message()));
        }
    }

    // ---- 3. A07 候选知识点：同一主题已清洗资料统一重算（幂等、不覆盖用户确认） ----
    BuildKnowledgeCandidatesUseCase buildUseCase(m_tokenizer, m_stopWords, m_resources,
                                                 m_knowledge, m_extractor);
    BuildKnowledgeCandidatesUseCase::Options buildOptions;
    domain::CandidateBuildResult buildResult;
    const domain::AppError buildError =
        buildUseCase.build(subjectId, buildOptions, token, &buildResult);
    out->candidatesCreated = buildResult.created;
    out->candidatesUpdated = buildResult.updated;
    out->candidatesSkipped = buildResult.skipped;
    out->candidatesFailed = buildResult.failed;
    out->errors.append(buildResult.errors);
    if (!buildError.isOk())
        return buildError;

    return domain::AppError::ok();
}

domain::AppError AcquisitionService::expandKnowledgePoints(qint64 subjectId, const QString &keyword,
                                                          domain::KnowledgeExpansion *out)
{
    if (out)
        *out = domain::KnowledgeExpansion();
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null knowledge expansion output"));
    }
    if (subjectId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subjectId must be positive"));
    }
    if (keyword.trimmed().isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("请输入要展开成知识点的关键词"));
    }

    const domain::AppError writable = guard::requireWritableSubject(m_db, subjectId);
    if (!writable.isOk())
        return writable;

    domain::SearchRequest request;
    request.subjectId = subjectId;
    request.keyword = keyword.trimmed();
    request.language = QStringLiteral("zh");
    request.maxResults = 100;

    const domain::ISearchProvider *provider = defaultProvider();
    if (!provider)
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("默认搜索来源未注册：%1").arg(m_defaultProviderId));
    }

    domain::KnowledgeExpansion expansion;
    const domain::AppError expandError =
        provider->expand(request, domain::CancellationToken(), &expansion);
    if (!expandError.isOk())
        return expandError;
    if (expansion.entryTitle.trimmed().isEmpty() || expansion.points.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("条目没有可展开的知识点：%1").arg(request.keyword));
    }

    *out = expansion;
    return domain::AppError::ok();
}

domain::AppError AcquisitionService::collectExpanded(qint64 subjectId,
                                                     const domain::KnowledgeExpansion &expansion,
                                                     const QStringList &selectedTitles,
                                                     domain::CancellationToken token,
                                                     Result *out)
{
    if (out)
        *out = Result();
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null acquisition result"));
    }
    if (subjectId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subjectId must be positive"));
    }
    if (expansion.entryTitle.trimmed().isEmpty() || expansion.entryUrl.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("知识点展开结果为空，请先点「展开知识点」"));
    }
    if (selectedTitles.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("请至少勾选一个要抓取的知识点"));
    }

    const domain::AppError writable = guard::requireWritableSubject(m_db, subjectId);
    if (!writable.isOk())
        return writable;

    // 所选知识点必须来自本次展开结果：拒绝界面传入任意标题绕过展开结构。
    QSet<QString> availableTitles;
    for (const domain::KnowledgePointNode &point : expansion.points)
        availableTitles.insert(point.title);
    QSet<QString> selectedSet;
    for (const QString &raw : selectedTitles)
    {
        const QString title = raw.trimmed();
        if (title.isEmpty() || selectedSet.contains(title))
            continue;
        if (!availableTitles.contains(title))
        {
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("所选知识点不在本次展开结果中：%1").arg(title));
        }
        selectedSet.insert(title);
    }
    if (selectedSet.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("请至少勾选一个要抓取的知识点"));
    }

    QSet<QString> selectedLinkTitles;
    for (const domain::KnowledgePointNode &point : expansion.points)
    {
        if (point.kind == QStringLiteral("link") && selectedSet.contains(point.title))
            selectedLinkTitles.insert(point.title);
    }
    if (selectedLinkTitles.size() > 49)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("一次最多抓取 49 个相关条目（加上根条目共 50 篇），"
                                               "请减少勾选"));
    }

    // ---- 1. 抓取：根条目 + 所选相关条目（章节不另抓页面，证据来自根条目正文） ----
    QList<domain::SearchResultItem> items;
    auto appendItem = [&items](const QString &title, const QUrl &url) {
        domain::SearchResultItem item;
        item.title = title;
        item.url = url;
        item.sourceName = QStringLiteral("Wikipedia");
        items.append(item);
    };
    appendItem(expansion.entryTitle, expansion.entryUrl);
    for (const domain::KnowledgePointNode &point : expansion.points)
    {
        if (point.kind != QStringLiteral("link") || !selectedLinkTitles.contains(point.title))
            continue;
        if (point.url.isEmpty())
            continue;
        appendItem(point.title, point.url);
    }
    out->selected = items.size();

    const domain::ISearchProvider *provider = defaultProvider();
    if (!provider)
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("默认搜索来源未注册：%1").arg(m_defaultProviderId));
    }

    CollectResourcesUseCase collectUseCase(*provider, m_resources, m_options);
    CollectResourcesUseCase::Result collectResult;
    const domain::AppError collectError =
        collectUseCase.collectItems(subjectId, QString(), items, token, nullptr, &collectResult);
    out->saved = collectResult.saved;
    out->skipped = collectResult.skipped;
    out->failed = collectResult.failed;
    out->resourceIds = collectResult.resourceIds;
    out->errors = collectResult.errors;
    if (!collectError.isOk())
        return collectError;

    // ---- 2. 解析：按 URL 定位每页资料（含此前已采集被跳过的），尚未清洗的走 A06 ----
    infra::HtmlContentParser htmlParser;
    infra::PlainTextParser textParser;
    ParseResourcesUseCase htmlParse(htmlParser, m_resources);
    ParseResourcesUseCase textParse(textParser, m_resources);

    QHash<QString, qint64> resourceIdByTitle;
    QHash<qint64, QList<domain::StoredSegment>> segmentsByResource;
    for (const domain::SearchResultItem &item : items)
    {
        if (token.isCancelled())
        {
            const domain::AppError cancelled(domain::ErrorCode::UserCancelled,
                                             QStringLiteral("acquisition cancelled"));
            out->errors.append(cancelled.message());
            return cancelled;
        }
        domain::ResourceRecord record;
        const domain::AppError findError =
            m_resources.findByUrl(subjectId, item.url.toString(), &record);
        if (!findError.isOk() || record.id <= 0)
            continue; // 抓取失败原因已在 collectResult.errors 中，不重复编造

        ParseResourcesUseCase::Result parseResult;
        domain::CleanDocument document;
        ParseResourcesUseCase &useCase = looksLikeHtml(record.content) ? htmlParse : textParse;
        const domain::AppError parseError = useCase.parseOne(record.id, &document, &parseResult);
        out->parsed += parseResult.parsed;
        out->parseSkipped += parseResult.skipped;
        out->parseFailed += parseResult.failed;
        out->errors.append(parseResult.errors);
        if (!parseError.isOk() && parseResult.errors.isEmpty())
        {
            ++out->parseFailed;
            out->errors.append(QStringLiteral("资料 #%1：%2")
                                   .arg(record.id)
                                   .arg(parseError.message()));
            continue;
        }
        if (record.status == QStringLiteral("cleaned")
            || !record.content.trimmed().isEmpty())
        {
            resourceIdByTitle.insert(item.title, record.id);
            QList<domain::StoredSegment> segments;
            if (m_resources.listSegments(record.id, &segments).isOk())
                segmentsByResource.insert(record.id, segments);
        }
    }

    const qint64 entryResourceId = resourceIdByTitle.value(expansion.entryTitle, 0);
    if (entryResourceId <= 0)
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("根条目「%1」未能抓取落库，无法生成知识点树")
                                    .arg(expansion.entryTitle));
    }

    // ---- 3. 按条目结构生成候选知识点树：根条目 → 章节 / 相关条目（parent_id 关联） ----
    // 注意：这里只落「条目结构候选」，不跑扁平词频候选（A07），避免术语把知识树打散。
    const QString algorithm = QStringLiteral("expansion-outline");
    const QString algorithmVersion = QStringLiteral("v1");
    auto upsertNode = [&](const QString &name, qint64 parentId, const QString &summary,
                          const QList<domain::CandidateEvidence> &evidence,
                          qint64 *nodeId) -> domain::AppError {
        domain::KnowledgeCandidate candidate;
        candidate.name = name;
        candidate.summary = summary;
        candidate.score = 1.0;
        candidate.confidence = 0.8;
        candidate.algorithm = algorithm;
        candidate.algorithmVersion = algorithmVersion;
        candidate.parentId = parentId;
        candidate.evidence = evidence;
        infra::KnowledgeRepository::UpsertOutcome outcome =
            infra::KnowledgeRepository::UpsertOutcome::Created;
        qint64 id = 0;
        const domain::AppError saveError =
            m_knowledge.upsertCandidate(subjectId, candidate, &outcome, &id);
        if (!saveError.isOk())
        {
            ++out->candidatesFailed;
            out->errors.append(saveError.message());
            return saveError;
        }
        switch (outcome)
        {
        case infra::KnowledgeRepository::UpsertOutcome::Created:
            ++out->candidatesCreated;
            break;
        case infra::KnowledgeRepository::UpsertOutcome::Updated:
            ++out->candidatesUpdated;
            break;
        case infra::KnowledgeRepository::UpsertOutcome::Protected:
            ++out->candidatesSkipped;
            break;
        }
        if (nodeId)
            *nodeId = id;
        return domain::AppError::ok();
    };

    const QList<domain::StoredSegment> entrySegments = segmentsByResource.value(entryResourceId);
    const QString entryBody = firstContentText(entrySegments);
    qint64 rootId = 0;
    const domain::AppError rootError = upsertNode(
        expansion.entryTitle, 0,
        entryBody.isEmpty() ? QStringLiteral("维基百科条目「%1」").arg(expansion.entryTitle)
                            : boundedSnippet(entryBody),
        pageEvidence(entryResourceId, expansion.entryTitle, entrySegments,
                     QStringLiteral("entry")),
        &rootId);
    if (!rootError.isOk())
        return rootError;

    QHash<QString, qint64> sectionIdByTitle;
    for (const domain::KnowledgePointNode &point : expansion.points)
    {
        if (token.isCancelled())
        {
            const domain::AppError cancelled(domain::ErrorCode::UserCancelled,
                                             QStringLiteral("acquisition cancelled"));
            out->errors.append(cancelled.message());
            return cancelled;
        }
        if (!selectedSet.contains(point.title))
            continue;
        // 与根条目同名（如条目里出现同名章节）不重复建节点，避免自环。
        if (point.title.compare(expansion.entryTitle, Qt::CaseInsensitive) == 0)
            continue;

        if (point.kind == QStringLiteral("section"))
        {
            const domain::StoredSegment *headingSegment = nullptr;
            int headingIndex = -1;
            for (int i = 0; i < entrySegments.size(); ++i)
            {
                const domain::StoredSegment &seg = entrySegments.at(i);
                if (!seg.heading.isEmpty() && seg.heading.trimmed() == point.title)
                {
                    headingSegment = &entrySegments.at(i);
                    headingIndex = i;
                    break;
                }
            }
            QList<domain::CandidateEvidence> evidence;
            QString summary;
            if (headingSegment)
            {
                evidence.append(structureEvidence(entryResourceId, headingSegment, point.title,
                                                  QStringLiteral("section-heading")));
                for (int i = headingIndex + 1; i < entrySegments.size(); ++i)
                {
                    const domain::StoredSegment &nextSeg = entrySegments.at(i);
                    if (!nextSeg.heading.isEmpty())
                        break;
                    if (nextSeg.text.trimmed().isEmpty())
                        continue;
                    evidence.append(structureEvidence(entryResourceId, &nextSeg, nextSeg.text,
                                                      QStringLiteral("section-body")));
                    summary = boundedSnippet(nextSeg.text);
                    break;
                }
            }
            if (evidence.isEmpty())
            {
                // 解析后的 HTML 里找不到同名标题段时，退回「章节大纲」标题级证据（不编造正文）。
                evidence.append(structureEvidence(entryResourceId, nullptr, point.title,
                                                  QStringLiteral("section-outline")));
            }
            if (summary.isEmpty())
            {
                summary = QStringLiteral("维基百科条目「%1」的章节：%2")
                              .arg(expansion.entryTitle, point.title);
            }

            qint64 parentId = rootId;
            if (!point.parentTitle.isEmpty() && sectionIdByTitle.contains(point.parentTitle))
                parentId = sectionIdByTitle.value(point.parentTitle);

            qint64 nodeId = 0;
            const domain::AppError nodeError =
                upsertNode(point.title, parentId, summary, evidence, &nodeId);
            if (!nodeError.isOk())
                return nodeError;
            sectionIdByTitle.insert(point.title, nodeId);
        }
        else if (point.kind == QStringLiteral("link"))
        {
            const qint64 linkResourceId = resourceIdByTitle.value(point.title, 0);
            if (linkResourceId <= 0)
                continue; // 该相关条目抓取失败：原因已记录，跳过节点、不伪造证据

            const QList<domain::StoredSegment> linkSegments =
                segmentsByResource.value(linkResourceId);
            const QString linkBody = firstContentText(linkSegments);
            const QString summary =
                linkBody.isEmpty() ? QStringLiteral("维基百科相关条目：%1").arg(point.title)
                                   : boundedSnippet(linkBody);
            const QList<domain::CandidateEvidence> evidence =
                pageEvidence(linkResourceId, point.title, linkSegments, QStringLiteral("link"));
            qint64 nodeId = 0;
            const domain::AppError nodeError = upsertNode(point.title, rootId, summary, evidence,
                                                          &nodeId);
            if (!nodeError.isOk())
                return nodeError;
        }
    }

    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
