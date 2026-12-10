#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

#include "Domain/Acquisition.h"
#include "Domain/AppError.h"

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::CancellationToken;

/**
 * @brief 单次 HTTP GET 结果。失败时 status/正文可能不完整，调用方必须检查错误。
 */
struct FetchedContent
{
    QByteArray raw;
    QString text;
    QString mimeType;
    QString charset;
    QString effectiveUrl;
    int status = 0;
};

/**
 * @brief A05 HTTP 抓取器。
 *
 * 约定：
 *  - 不使用阻塞式 API；QNetworkAccessManager 为函数局部对象，随调用线程创建/销毁。
 *  - 明确超时、取消、重定向策略、HTTP 状态、内容类型和单页大小上限。
 *  - 非 UTF-8 页面不做猜测解码：明确返回 ParseError（PRD/验收允许「明确失败」）。
 *  - 空正文返回 InvalidArgument，不得被上层保存为成功内容。
 */
class HttpFetcher
{
public:
    explicit HttpFetcher(domain::HttpFetchOptions options = {});

    AppError fetch(const QUrl &url, CancellationToken token, FetchedContent *out) const;

    /// 429/5xx 可重试；403/404 等明确拒绝不重试（不绕过访问限制）。
    static bool isRetryableStatus(int status);

private:
    domain::HttpFetchOptions m_options;
};

} // namespace infra
} // namespace kf
