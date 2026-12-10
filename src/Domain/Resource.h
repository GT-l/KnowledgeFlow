#pragma once

#include <QString>
#include <QtGlobal>

namespace kf
{
namespace domain
{

/// 资料状态（PRD §4：原始采集/已清洗/待审核/已确认/已弃用/采集失败）。
enum class ResourceStatus
{
    Raw,          ///< 原始采集（A05 采集完成，未清洗）
    Cleaned,      ///< 已清洗（A06）
    PendingReview,
    Confirmed,
    Deprecated,
    Failed        ///< 采集失败（error_message 记录原因，不伪造成功）
};

inline QString resourceStatusToString(ResourceStatus s)
{
    switch (s)
    {
    case ResourceStatus::Raw:          return QStringLiteral("raw");
    case ResourceStatus::Cleaned:      return QStringLiteral("cleaned");
    case ResourceStatus::PendingReview:return QStringLiteral("pending_review");
    case ResourceStatus::Confirmed:    return QStringLiteral("confirmed");
    case ResourceStatus::Deprecated:   return QStringLiteral("deprecated");
    case ResourceStatus::Failed:       return QStringLiteral("failed");
    }
    return QStringLiteral("raw");
}

inline ResourceStatus resourceStatusFromString(const QString &s, bool *ok = nullptr)
{
    if (ok) *ok = true;
    if (s == QLatin1String("raw"))            return ResourceStatus::Raw;
    if (s == QLatin1String("cleaned"))        return ResourceStatus::Cleaned;
    if (s == QLatin1String("pending_review")) return ResourceStatus::PendingReview;
    if (s == QLatin1String("confirmed"))      return ResourceStatus::Confirmed;
    if (s == QLatin1String("deprecated"))     return ResourceStatus::Deprecated;
    if (s == QLatin1String("failed"))         return ResourceStatus::Failed;
    if (ok) *ok = false;
    return ResourceStatus::Raw;
}

/// 资料实体（ARCHITECTURE §6 resources 表）。来源信息必须完整（PRD §4 可信度）。
struct Resource
{
    qint64 id = 0;
    qint64 subjectId = 0;
    QString title;
    QString url;
    QString sourceName;
    QString author;
    QString publishedAt;   ///< 可获取时才有（ISO 8601 UTC）；空表示未知
    QString fetchedAt;
    QString content;       ///< 原始内容（A05=HTML；A06 起另有清洗产物）
    QString contentHash;   ///< SHA-256（原始字节），用于去重辅助
    QString language;
    ResourceStatus status = ResourceStatus::Raw;
    QString errorMessage;  ///< status == Failed 时的原因
    QString createdAt;
    QString updatedAt;
};

} // namespace domain
} // namespace kf
