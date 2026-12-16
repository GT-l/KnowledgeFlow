#pragma once

#include <QHash>
#include <QMutex>
#include <QString>

#include "Domain/Acquisition.h"
#include "Domain/AppError.h"

namespace kf
{
namespace infra
{

/**
 * @brief E11-C 轻量 robots.txt 缓存（仅 http/https GET）。
 *
 * 口径（D-E11-7 / D-E11-5）：
 *  - 按 scheme+host+port 缓存每个站点的 robots.txt 判定；
 *  - 仅识别 `User-agent: *` 分组中的 `Allow` / `Disallow`，按最长匹配（同长度 Allow 优先）；
 *  - robots.txt 404/410 视为无声明（允许）；其它网络/HTTP 错误按保守策略拒绝并记录原因；
 *  - 不绕过任何 Disallow；仅为通用网页/官方文档抓取提供判定，不用于已获公开 API 授权的来源查询。
 */
class RobotsTxtCache
{
public:
    explicit RobotsTxtCache(domain::AcquisitionOptions options = {});

    /// 判定 url 是否允许抓取；返回 ok 表示判定完成（allowed/reason 给出结果与依据）。
    /// 非 http/https → InvalidArgument；取消 → UserCancelled。
    domain::AppError check(const QUrl &url, domain::CancellationToken token, bool *allowed,
                           QString *reason = nullptr) const;

    void clearCache() const;

private:
    struct Rule
    {
        bool allow = false;
        int length = 0;
        QString prefix;
    };

    struct Entry
    {
        bool allowAll = false;
        bool conservativeBlock = false;
        QString blockReason;
        QList<Rule> rules;
    };

    static QList<Rule> parseRules(const QString &text);

    domain::AcquisitionOptions m_options;
    mutable QMutex m_mutex;
    mutable QHash<QString, Entry> m_cache;
};

} // namespace infra
} // namespace kf
