#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QUuid>

#include <functional>

#include "Domain/AppError.h"
#include "Domain/CancellationToken.h"

namespace kf
{
namespace domain
{

/**
 * @brief 采集阶段（ARCHITECTURE §10：queued / running / progress /
 *        completed / failed / cancelled）。
 */
enum class AcquisitionStage
{
    Queued,
    Running,
    Progress,
    Completed,
    Failed,
    Cancelled
};

struct SearchRequest
{
    qint64 subjectId = 0;
    QString keyword;
    QString language;
    int maxResults = 10;
};

struct SearchResultItem
{
    QString title;
    QUrl url;
    QString sourceName;
    QString author;
    QString publishedAt;
    QString snippet;
};

/// E08：搜索来源给出的「更详细的关键词」候选；由用户勾选确认后才用于正式搜索。
struct KeywordSuggestion
{
    QString keyword;    ///< 候选关键词（维基 opensearch 返回的真实建议词）
    QString description;///< 可选描述（来源提供时填充，可能为空）
};

struct AcquisitionProgress
{
    QString taskId;
    qint64 subjectId = 0;
    AcquisitionStage stage = AcquisitionStage::Queued;
    int current = 0;
    int total = 0;
    QString url;
    QString message;
};

struct HttpFetchOptions
{
    int timeoutMs = 15000;
    qint64 maxBytes = 2 * 1024 * 1024;
    QString userAgent = QStringLiteral("KnowledgeFlow/0.1 (personal learning tool)");
    // 明确允许的文本类 MIME；二进制/未知类型直接失败，不猜测内容。
    QStringList allowedMimeTypes{
        QStringLiteral("text/html"),
        QStringLiteral("application/xhtml+xml"),
        QStringLiteral("text/plain"),
        QStringLiteral("application/json")};
};

struct RetryOptions
{
    int maxRetries = 2;          // 额外重试次数；总尝试 = maxRetries + 1
    int retryDelayMs = 500;
    int minIntervalMs = 800;     // 相邻条目启动间隔，作为访问频率上限
};

struct AcquisitionOptions
{
    HttpFetchOptions http;
    RetryOptions retry;
    int maxResults = 10;
};

struct ResourceRecord
{
    qint64 id = 0;
    qint64 subjectId = 0;
    QString title;
    QString url;
    QString sourceName;
    QString author;
    QString publishedAt;
    QString fetchedAt;
    QString content;
    QString contentHash;
    QString language;
    QString status = QStringLiteral("raw");
    QString errorMessage;
};

/**
 * @brief 可插拔搜索来源接口（ARCHITECTURE §4/§8）。
 *
 * 实现不得把 API Key 写入源码；需要凭据时必须从配置读取并在日志中脱敏。
 * 本接口是同步的，调用方必须在工作线程中执行，不得在 UI 线程直接调用。
 */
class ISearchProvider
{
public:
    virtual ~ISearchProvider() = default;
    virtual QString name() const = 0;
    virtual AppError search(const SearchRequest &request,
                            CancellationToken token,
                            QList<SearchResultItem> *out) const = 0;

    /// E08：按输入词给出更详细的关键词候选（默认不支持，具体来源覆盖）。
    /// 只做建议、不落库；调用方须让用户确认后才用候选词正式搜索。
    virtual AppError suggest(const SearchRequest &,
                             CancellationToken,
                             QList<KeywordSuggestion> *out) const
    {
        if (out)
            out->clear();
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("此搜索来源不支持关键词细化建议"));
    }
};

inline QString newAcquisitionTaskId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

} // namespace domain
} // namespace kf
