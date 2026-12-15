#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace kf
{
namespace domain
{

/**
 * @brief C04 个性化学习路径的领域类型。
 *
 * 路径是「目标导向」的：用户选定若干目标知识点，系统沿严格依赖（B04 DAG）
 * 补齐前置、跳过已掌握（B07）、按拓扑序排出一条可解释的学习路线。
 *
 * 纪律：
 *  - 只使用 confirmed 或高可信规则边（复用 B04 准入），pending 关系不进路径；
 *  - 已掌握且非 uncertain 的节点**连同其整条上游**视为已具备，不重复学习；
 *  - 环如实报告并阻断（不给「排不出来还硬排」的假路径）；
 *  - 路径变化一律 preview 先看、apply 才落库、revoke 只标撤销不改历史。
 */

/// 路径步骤的进入原因：为什么要学这个知识点。
enum class PathStepReason
{
    Target = 0,      ///< 用户选的目标
    Prerequisite,    ///< 为补齐目标而补的前置
    SkippedMastered, ///< 已掌握，跳过（仍出现在清单里，标记为不学）
    OnCycle          ///< 位于环上，无法排序（阻断）
};

inline QString pathStepReasonToString(PathStepReason reason)
{
    switch (reason)
    {
    case PathStepReason::Target:          return QStringLiteral("target");
    case PathStepReason::Prerequisite:    return QStringLiteral("prerequisite");
    case PathStepReason::SkippedMastered: return QStringLiteral("skipped_mastered");
    case PathStepReason::OnCycle:         return QStringLiteral("on_cycle");
    }
    return QStringLiteral("prerequisite");
}

inline PathStepReason pathStepReasonFromString(const QString &text)
{
    if (text == QStringLiteral("target")) return PathStepReason::Target;
    if (text == QStringLiteral("skipped_mastered")) return PathStepReason::SkippedMastered;
    if (text == QStringLiteral("on_cycle")) return PathStepReason::OnCycle;
    return PathStepReason::Prerequisite;
}

inline QString pathStepReasonLabel(PathStepReason reason)
{
    switch (reason)
    {
    case PathStepReason::Target:          return QStringLiteral("目标");
    case PathStepReason::Prerequisite:    return QStringLiteral("补齐前置");
    case PathStepReason::SkippedMastered: return QStringLiteral("已掌握（跳过）");
    case PathStepReason::OnCycle:         return QStringLiteral("循环依赖（阻断）");
    }
    return QString();
}

struct PathStep
{
    qint64 knowledgeId = 0;
    QString name;
    int order = 0;                  ///< 从 1 起的学习顺序
    PathStepReason reason = PathStepReason::Prerequisite;
    int estimatedMinutes = 0;       ///< 来自 B05 有效估时
    double mastery = 0.5;           ///< 来自 B07（无记录为先验）
    bool masteryUncertain = true;
    bool skip = false;              ///< 已掌握或通过门：不排入学习，但保留在清单
    QString explain;                ///< 人话解释「为什么在这里」
};

struct PathOptions
{
    double masteredThreshold = 0.85; ///< ≥ 且非 uncertain 视为已掌握
    bool includePrerequisites = true;///< 关闭后只排目标本身（仍报被忽略的前置数）
    bool includeMastered = false;    ///< 打开后已掌握也保留为步骤（不 skip）
    int maxSteps = 200;              ///< 防异常数据撑爆界面；超出只计数
    QString algorithm = QStringLiteral("c04-learning-path");
    QString version = QStringLiteral("c04-learning-path-v1");
};

struct PathInput
{
    qint64 subjectId = 0;
    QString subjectName;
    QList<qint64> targetIds;
    QList<PathStep> knowledge;          ///< 主题内全部已确认知识点的基线信息
    QList<QPair<qint64, qint64>> edges; ///< (前置 id, 后续 id)，已过 B04 准入
    QList<qint64> cycleNodeIds;         ///< B04 检出的环上节点
};

enum class PathStatus
{
    Active = 0,
    Revoked
};

inline QString pathStatusToString(PathStatus status)
{
    return status == PathStatus::Active ? QStringLiteral("active") : QStringLiteral("revoked");
}

inline PathStatus pathStatusFromString(const QString &text)
{
    return text == QStringLiteral("revoked") ? PathStatus::Revoked : PathStatus::Active;
}

struct PathResult
{
    QList<PathStep> steps;             ///< 含 skip 步骤，order 已连续编号
    int targetCount = 0;
    int addedPrerequisites = 0;        ///< 为达标补齐的前置数
    int skippedMastered = 0;
    int cycleBlocked = 0;              ///< 因环无法排序的节点数
    int missingTargets = 0;            ///< 目标 id 不在主题内（如实报告，不静默丢）
    int truncated = 0;                 ///< 超过 maxSteps 被截断的步骤数
    bool hasCycle = false;
    QString summary;
    QStringList notes;
};

/// 一次已保存的路径（learning_paths）。
struct LearningPath
{
    qint64 id = 0;
    qint64 subjectId = 0;
    QString name;
    QString goal;
    QString targetIdsJson;
    PathStatus status = PathStatus::Active;
    int stepCount = 0;
    QString algorithm;
    QString algorithmVersion;
    QString summary;
    QString createdAt;
    QString revokedAt;
    QList<PathStep> steps;
};

/// 路径调整差异：apply 前展示，和历史一并留痕。
struct PathChange
{
    QString kind;      ///< added / removed / reordered / skipped
    qint64 knowledgeId = 0;
    QString name;
    int fromOrder = 0;
    int toOrder = 0;
    QString reason;
};

struct PathDiff
{
    QList<PathChange> changes;
    int added = 0;
    int removed = 0;
    int reordered = 0;
    QString summary;
};

} // namespace domain
} // namespace kf
