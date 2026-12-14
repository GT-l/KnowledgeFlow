#pragma once

#include <QString>
#include <QtGlobal>

namespace kf
{
namespace domain
{

/**
 * @brief C00 跨主题引用（schema v15 `cross_subject_refs`）。
 *
 * 主题隔离是硬约束：引用只能由用户**显式**建立并写明理由，
 * 默认关闭（`app.cross_subject_refs_enabled`）；算法不得悄悄产生引用。
 */
enum class CrossRefStatus
{
    Pending = 0,
    Confirmed,
    Rejected
};

inline QString crossRefStatusToString(CrossRefStatus status)
{
    switch (status)
    {
    case CrossRefStatus::Pending:   return QStringLiteral("pending");
    case CrossRefStatus::Confirmed: return QStringLiteral("confirmed");
    case CrossRefStatus::Rejected:  return QStringLiteral("rejected");
    }
    return QStringLiteral("pending");
}

inline CrossRefStatus crossRefStatusFromString(const QString &text)
{
    if (text == QStringLiteral("confirmed")) return CrossRefStatus::Confirmed;
    if (text == QStringLiteral("rejected"))  return CrossRefStatus::Rejected;
    return CrossRefStatus::Pending;
}

/// 一条跨主题引用：`from` 主题引用 `to` 主题下的一个知识点。
struct CrossSubjectRef
{
    qint64 id = 0;
    qint64 fromSubjectId = 0;
    qint64 toSubjectId = 0;
    qint64 knowledgeId = 0;
    QString knowledgeName;
    QString reason;
    CrossRefStatus status = CrossRefStatus::Pending;
    QString createdAt;
    QString reviewedAt;
};

} // namespace domain
} // namespace kf
