#pragma once

#include <QDate>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

#include "Domain/Review.h"
#include "Domain/StudyPlan.h"

namespace kf
{
namespace domain
{

/**
 * @brief B08 自适应计划的输入知识点（已包含 B05 有效估时与 B07 掌握度）。
 */
struct AdaptiveKnowledge
{
    qint64 id = 0;
    QString name;
    int minutes = 15;
    int difficulty = 2;
    int importance = 2;
    double mastery = 0.5;      ///< 无记录时 0.5（先验）
    bool masteryUncertain = true;
};

/**
 * @brief 重排前后的差异条目（预览与历史记录共用）。
 */
enum class PlanChangeKind
{
    Added = 0,
    Removed,
    Moved,
    KeptCompleted,
    KeptLocked,
    Unchanged
};

inline QString planChangeKindLabel(PlanChangeKind kind)
{
    switch (kind)
    {
    case PlanChangeKind::Added:         return QStringLiteral("新增");
    case PlanChangeKind::Removed:       return QStringLiteral("移除");
    case PlanChangeKind::Moved:         return QStringLiteral("改期");
    case PlanChangeKind::KeptCompleted: return QStringLiteral("保留已完成");
    case PlanChangeKind::KeptLocked:    return QStringLiteral("保留锁定");
    case PlanChangeKind::Unchanged:     return QStringLiteral("不变");
    }
    return QString();
}

struct PlanChange
{
    PlanChangeKind kind = PlanChangeKind::Added;
    qint64 taskId = 0;
    qint64 knowledgeId = 0;
    QString knowledgeName;
    QDate fromDate;
    QDate toDate;
    int minutes = 0;
    QString reason;
};

struct PlanDiff
{
    QList<PlanChange> changes;
    int added = 0;
    int removed = 0;
    int moved = 0;
    int keptCompleted = 0;
    int keptLocked = 0;
    int unchanged = 0;
    int newMinutes = 0;
    int reviewMinutes = 0;
    QSet<QDate> overloadedDates; ///< 复习无法塞进当日预算而被硬排的日期
    QString summary;
};

struct AdaptivePlanOptions
{
    bool respectDependencies = true;
    bool scheduleReviews = true;
    bool skipMastered = true;
    double masteredThreshold = 0.85;
    int maxNewPerDay = 0;      ///< 0 = 沿用计划配置
    int maxReviewsPerDay = 0;  ///< 0 = 不限制
    QString algorithm = QStringLiteral("b08-adaptive");
    QString version = QStringLiteral("b08-adaptive-v1");
};

struct AdaptivePlanInput
{
    qint64 subjectId = 0;
    QString subjectName;
    PlanConfig config;
    QList<DailyTask> existingTasks;
    QList<AdaptiveKnowledge> knowledge;
    QList<ReviewQueueItem> dueReviews;
    QHash<qint64, QList<qint64>> prerequisites; ///< 节点 → 必须先学的节点
    QSet<qint64> cycleNodes;                   ///< 处于循环依赖、需先修复的节点
};

struct AdaptivePlanResult
{
    QList<DailyTask> tasks; ///< 待写入的新任务（不含已完成/锁定任务）
    PlanDiff diff;
    int scheduledNew = 0;
    int scheduledReviews = 0;
    int unscheduledNew = 0;
    int unscheduledReviews = 0;
    int blockedByDependency = 0;
    int blockedByCycle = 0;
    int skippedMastered = 0;
    QString summary;
};

/**
 * @brief 一次重排的历史记录（plan_revisions）。
 */
struct PlanRevision
{
    qint64 id = 0;
    qint64 planId = 0;
    int added = 0;
    int removed = 0;
    int moved = 0;
    int keptCompleted = 0;
    int keptLocked = 0;
    QString summary;
    QString algorithm;
    QString algorithmVersion;
    QString createdAt;
};

} // namespace domain
} // namespace kf
