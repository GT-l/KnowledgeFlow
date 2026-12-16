#pragma once

#include <QHash>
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
    // E11-C：来源追溯字段（由具体 Provider 按 providerInfo 填写，用于后续发现结果落库与多来源比较）。
    QString providerId;
    QString sourceType;
    double credibility = 0.5;
};

/// E08：搜索来源给出的「更详细的关键词」候选；由用户勾选确认后才用于正式搜索。
struct KeywordSuggestion
{
    QString keyword;    ///< 候选关键词（维基 opensearch 返回的真实建议词）
    QString description;///< 可选描述（来源提供时填充，可能为空）
};

/// E10：按关键词命中的条目结构展开出的知识点候选（章节大纲 / 相关条目链接）。
struct KnowledgePointNode
{
    QString title;        ///< 知识点名称（章节标题或相关条目名）
    QString kind;         ///< "section"（条目章节大纲） / "link"（条目内链的相关条目）
    int level = 1;        ///< 章节层级（toclevel，1 起）；link 固定为 1
    QString parentTitle;  ///< 上级知识点标题（章节按层级归属；顶层章节与链接为空 = 挂在条目根下）
    QUrl url;             ///< 可抓取页面地址（章节为条目页地址，链接为对应条目页地址）
    QString description;  ///< 可选说明（如「章节」「相关条目」）
};

/// E10：关键词展开结果——根条目 + 待用户勾选确认的知识点清单（只读来源结构，不落库）。
struct KnowledgeExpansion
{
    QString entryTitle;               ///< 关键词命中的条目名（知识点树的根）
    QUrl entryUrl;                    ///< 根条目页面地址
    QList<KnowledgePointNode> points; ///< 章节大纲 + 相关链接（扁平，带层级与父标题）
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
    // E11-C：可选请求头（如 Accept / API Token）；仅由具体 Provider 按需设置，不得把密钥写入日志/错误。
    QHash<QString, QString> headers;
    // 明确允许的文本类 MIME；二进制/未知类型直接失败，不猜测内容。
    // E11-C：增加 XML/Atom（arXiv API 等公开学术来源）。
    QStringList allowedMimeTypes{
        QStringLiteral("text/html"),
        QStringLiteral("application/xhtml+xml"),
        QStringLiteral("text/plain"),
        QStringLiteral("application/json"),
        QStringLiteral("application/atom+xml"),
        QStringLiteral("application/xml"),
        QStringLiteral("text/xml")};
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

/// E11：搜索来源元数据（各 Provider 以数据值声明，不在业务层写死具体来源）。
struct ProviderInfo
{
    QString id;              ///< 稳定标识，如 "wikipedia"
    QString displayName;     ///< 界面展示名
    QString sourceType;      ///< encyclopedia / community / official_docs / academic / general_web / code_host / other
    QString baseUrl;         ///< 来源基址（文档/展示用）
    QString termsUrl;        ///< 使用条款 / API 说明地址
    double credibility = 0.5;///< 经验可信度权重（仅用于排序/估计，不是客观真值）
};

/// E11：来源能力声明（供查询规划与注册表筛选；不靠 if/else 猜来源能力）。
struct ProviderCapabilities
{
    bool keywordSearch = false; ///< 支持关键词搜索
    bool suggest = false;       ///< 支持关键词细化建议
    bool outline = false;       ///< 支持条目/目录结构展开
    bool fullText = false;      ///< 可抓取页面全文（走统一抓取→解析链路）
    bool requiresKey = false;   ///< 需要 API Key（Key 仅环境变量）
    QStringList languages;      ///< 支持的语言代码，如 {"zh"} / {"en"} / {"zh","en"}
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

    /// E11：以下三个虚函数均带默认实现，旧 Provider/Fake 无需修改即可编译与运行。
    virtual ProviderInfo providerInfo() const
    {
        return ProviderInfo{name(), name(), QStringLiteral("other"), QString(), QString(), 0.5};
    }

    virtual ProviderCapabilities capabilities() const { return ProviderCapabilities(); }

    /// 默认未实现健康检查：返回 NotFound，避免被误判为「健康」。具体来源在 E11-C 覆盖。
    virtual AppError healthCheck(CancellationToken, QString *detail) const
    {
        if (detail)
            detail->clear();
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("此搜索来源未提供健康检查"));
    }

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

    /// E10：按关键词命中的条目结构展开知识点候选（默认不支持，具体来源覆盖）。
    /// 章节大纲 + 相关条目链接，只读来源结构、不落库；调用方须让用户勾选确认后才抓取。
    virtual AppError expand(const SearchRequest &,
                            CancellationToken,
                            KnowledgeExpansion *out) const
    {
        if (out)
            *out = KnowledgeExpansion();
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("此搜索来源不支持条目结构展开知识点"));
    }
};

inline QString newAcquisitionTaskId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

} // namespace domain
} // namespace kf
