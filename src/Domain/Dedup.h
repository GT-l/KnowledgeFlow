#pragma once

#include <QString>
#include <QStringList>

namespace kf
{
namespace domain
{

/**
 * @brief B01 重复审核状态。
 *
 * suggested = 算法发现的「可能重复」，不是确定结论；
 * confirmed = 用户确认重复（随后执行合并）；
 * rejected  = 用户判定不重复，算法不得再次建议同一对；
 * merged    = 已按该建议完成合并，记录去向作为历史。
 */
enum class DuplicateStatus
{
    Suggested = 0,
    Confirmed,
    Rejected,
    Merged
};

inline QString duplicateStatusToString(DuplicateStatus status)
{
    switch (status)
    {
    case DuplicateStatus::Suggested: return QStringLiteral("suggested");
    case DuplicateStatus::Confirmed: return QStringLiteral("confirmed");
    case DuplicateStatus::Rejected:  return QStringLiteral("rejected");
    case DuplicateStatus::Merged:    return QStringLiteral("merged");
    }
    return QString();
}

inline DuplicateStatus duplicateStatusFromString(const QString &text)
{
    if (text == QStringLiteral("confirmed")) return DuplicateStatus::Confirmed;
    if (text == QStringLiteral("rejected"))  return DuplicateStatus::Rejected;
    if (text == QStringLiteral("merged"))    return DuplicateStatus::Merged;
    return DuplicateStatus::Suggested;
}

inline QString duplicateStatusLabel(DuplicateStatus status)
{
    switch (status)
    {
    case DuplicateStatus::Suggested: return QStringLiteral("可能重复");
    case DuplicateStatus::Confirmed: return QStringLiteral("确认重复");
    case DuplicateStatus::Rejected:  return QStringLiteral("已排除");
    case DuplicateStatus::Merged:    return QStringLiteral("已合并");
    }
    return QStringLiteral("可能重复");
}

/// B01 去重参数（全部显式记录到候选，便于复现）。
struct DedupOptions
{
    double suggestThreshold = 0.72;    ///< 相似度达到该值才产生「可能重复」
    bool aliasesEnabled = true;        ///< 是否启用术语别名归一（互斥锁/Mutex 等）
    /// FIX-04 F-20：单个知识点最多保留多少条建议（source/target 双向计数——
    /// 一条建议同时占用两端节点的额度，任一端达上限即不再追加）。
    int maxCandidatesPerSource = 3;
    int maxCandidates = 100;           ///< 单次检测最多返回多少条建议
};

/// 术语归一结果：normalized 用于比较，原文证据不改动。
struct NormalizedTerm
{
    QString normalized;
    bool aliasApplied = false;
    QString algorithmVersion;
};

/// 文本相似度结果：score ∈ [0,1]，reason 说明命中方式。
struct SimilarityResult
{
    double score = 0.0;
    QString reason;
};

/// 一条持久化重复候选（含来源、算法版本与人工审核状态）。
struct DuplicateCandidate
{
    qint64 id = 0;
    qint64 subjectId = 0;
    qint64 sourceId = 0;
    qint64 targetId = 0;
    double score = 0.0;
    QString reason;
    QString algorithm;
    QString algorithmVersion;
    DuplicateStatus status = DuplicateStatus::Suggested;
    qint64 mergedIntoId = 0;
    QString createdAt;
    QString reviewedAt;
};

} // namespace domain
} // namespace kf
