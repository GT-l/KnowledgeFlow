#include "Application/AcquisitionService.h"

#include "Application/BuildKnowledgeCandidatesUseCase.h"
#include "Application/CollectResourcesUseCase.h"
#include "Application/ParseResourcesUseCase.h"
#include "Application/SubjectGuard.h"
#include "Infrastructure/HtmlContentParser.h"
#include "Infrastructure/PlainTextParser.h"
#include "Infrastructure/SubjectAccess.h"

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

} // namespace

AcquisitionService::AcquisitionService(infra::Database &db,
                                       const QString &endpoint,
                                       const QString &wikiBaseUrl,
                                       domain::AcquisitionOptions options)
    : m_db(db)
    , m_options(std::move(options))
    , m_provider(m_options, resolveEndpoint(endpoint), resolveWikiBaseUrl(wikiBaseUrl))
    , m_resources(db)
    , m_knowledge(db)
    , m_stopWords()
    , m_tokenizer(m_stopWords)
    , m_extractor()
{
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

    QList<domain::KeywordSuggestion> suggestions;
    const domain::AppError suggestError =
        m_provider.suggest(request, domain::CancellationToken(), &suggestions);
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

    QList<domain::SearchResultItem> hits;
    const domain::AppError searchError =
        m_provider.search(request, domain::CancellationToken(), &hits);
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
    CollectResourcesUseCase collectUseCase(m_provider, m_resources, m_options);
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

} // namespace application
} // namespace kf
