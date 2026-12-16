#pragma once

#include <QHash>
#include <QJsonDocument>
#include <QMutex>
#include <QString>

#include "Domain/Acquisition.h"
#include "Domain/AppError.h"
#include "Infrastructure/HttpFetcher.h"

namespace kf
{
namespace infra
{

/**
 * @brief E11-C 搜索来源共用的 HTTP 客户端。
 *
 * 在 HttpFetcher 之上提供：
 *  - 每来源独立限流（同一 Provider 实例内相邻请求至少间隔 retry.minIntervalMs）；
 *  - 有限重试（仅 429 / 5xx，按 retry.maxRetries 与 retry.retryDelayMs；4xx 不重试）；
 *  - 取消检查（请求前、等待期间、重试间隔均响应 CancellationToken）；
 *  - JSON / XML(Atom) 内容类型校验（不猜内容，错误如实返回 ParseError）。
 *
 * 不使用全局状态；超时/大小上限/MIME 白名单沿用 HttpFetchOptions。
 */
class ProviderHttpClient
{
public:
    explicit ProviderHttpClient(domain::AcquisitionOptions options = {});

    /// 单次请求入口（含重试与限流）；extraHeaders 仅覆盖本次请求头（如 Accept / Authorization）。
    domain::AppError fetch(const QUrl &url, domain::CancellationToken token, FetchedContent *out,
                           const QHash<QString, QString> &extraHeaders = {}) const;

    /// 取回并解析 JSON 对象（内容类型必须为 application/json）。
    domain::AppError fetchJson(const QUrl &url, domain::CancellationToken token,
                               QJsonDocument *out,
                               const QHash<QString, QString> &extraHeaders = {}) const;

    /// 取回 XML/Atom 文本（内容类型必须为 application/atom+xml、application/xml 或 text/xml）。
    domain::AppError fetchXmlText(const QString &sourceLabel, const QUrl &url,
                                  domain::CancellationToken token, QString *outXml) const;

    const domain::AcquisitionOptions &options() const { return m_options; }

private:
    domain::AppError waitForSlot(domain::CancellationToken token) const;

    domain::AcquisitionOptions m_options;
    mutable qint64 m_lastRequestMs = 0;
    mutable QMutex m_throttle;
};

/// 去掉 HTML 标签并解码常见实体，返回折叠空白后的纯文本（用于搜索摘要/标题展示）。
QString cleanProviderText(const QString &raw);

/// Unix 秒 → UTC ISO-8601 字符串；非法/负数返回空。
QString isoFromUnixSeconds(qint64 seconds);

} // namespace infra
} // namespace kf
