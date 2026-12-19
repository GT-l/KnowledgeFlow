#pragma once

#include <QDate>
#include <QList>
#include <QString>

namespace kf
{
namespace domain
{

/**
 * @brief A09 学习计划状态（PRD §7 + study_plans.status CHECK 约束）。
 */
enum class PlanStatus
{
    Active = 0,
    Finished,
    Cancelled
};

inline QString planStatusToString(PlanStatus status)
{
    switch (status)
    {
    case PlanStatus::Active:    return QStringLiteral("active");
    case PlanStatus::Finished:  return QStringLiteral("finished");
    case PlanStatus::Cancelled: return QStringLiteral("cancelled");
    }
    return QString();
}

inline PlanStatus planStatusFromString(const QString &text)
{
    if (text == QStringLiteral("finished"))  return PlanStatus::Finished;
    if (text == QStringLiteral("cancelled")) return PlanStatus::Cancelled;
    return PlanStatus::Active;
}

/// @brief 每日任务类型（daily_tasks.task_type CHECK 约束；v24 起扩为 5 类）。
enum class TaskType
{
    New = 0,      ///< 新课时/新知识学习
    Practice,     ///< 课后练习（已学课时的针对性练习）
    Quiz,         ///< 阶段测试
    Review,       ///< 间隔复习
    Summary       ///< 每日总结（E12-H 闭环生成）
};

inline QString taskTypeToString(TaskType type)
{
    switch (type)
    {
    case TaskType::New:      return QStringLiteral("new");
    case TaskType::Practice: return QStringLiteral("practice");
    case TaskType::Quiz:     return QStringLiteral("quiz");
    case TaskType::Review:   return QStringLiteral("review");
    case TaskType::Summary:  return QStringLiteral("summary");
    }
    return QString();
}

inline TaskType taskTypeFromString(const QString &text)
{
    if (text == QStringLiteral("practice")) return TaskType::Practice;
    if (text == QStringLiteral("quiz"))     return TaskType::Quiz;
    if (text == QStringLiteral("review"))   return TaskType::Review;
    if (text == QStringLiteral("summary"))  return TaskType::Summary;
    return TaskType::New;
}

/**
 * @brief A09 每日任务状态（daily_tasks.status CHECK 约束）。
 */
enum class TaskStatus
{
    Pending = 0,
    InProgress,
    Completed,
    Skipped
};

inline QString taskStatusToString(TaskStatus status)
{
    switch (status)
    {
    case TaskStatus::Pending:     return QStringLiteral("pending");
    case TaskStatus::InProgress:  return QStringLiteral("in_progress");
    case TaskStatus::Completed:   return QStringLiteral("completed");
    case TaskStatus::Skipped:     return QStringLiteral("skipped");
    }
    return QString();
}

inline TaskStatus taskStatusFromString(const QString &text)
{
    if (text == QStringLiteral("in_progress")) return TaskStatus::InProgress;
    if (text == QStringLiteral("completed"))   return TaskStatus::Completed;
    if (text == QStringLiteral("skipped"))     return TaskStatus::Skipped;
    return TaskStatus::Pending;
}

/**
 * @brief 学习计划配置（用户输入 → Service 层消费）。
 *
 * PRD §7 用户设置项：
 *  - startDate / endDate 或学习天数
 *  - dailyMinutes：每日可用分钟数
 *  - reviewRatio：每日复习时间比例（默认 0.3）
 *  - allowedWeekdays：每周学习日（按 Qt::dayOfWeek：1=周一 … 7=周日；默认周一至周五）
 *  - allowWeekend：是否允许周末学习（覆盖 allowedWeekdays 中的 Sat/Sun）
 *  - maxNewPerDay：每日新知识点上限（0=不限制）
 */
struct PlanConfig
{
    qint64 subjectId = 0;
    QDate startDate;
    QDate endDate;          ///< 与 days 二选一；endDate 优先
    int days = 0;           ///< 学习天数（startDate + days - 1 = endDate）
    int dailyMinutes = 45;
    double reviewRatio = 0.3;
    QList<int> allowedWeekdays; ///< 默认 [1,2,3,4,5]（周一至周五，Qt::dayOfWeek 取值）
    bool allowWeekend = false;
    int maxNewPerDay = 0;        ///< 0 = 不限制

    /// 解析后的实际学习日列表（由 Service 填充）。
    QList<QDate> resolvedDates() const;
};

/**
 * @brief 一条每日任务（daily_tasks 的领域镜像）。
 */
struct DailyTask
{
    qint64 id = 0;
    qint64 planId = 0;
    QDate date;
    TaskType taskType = TaskType::New;
    qint64 knowledgeId = 0;
    /// E12-E：任务指向的真实课时（0 = 兼容旧主题的知识点任务）。
    qint64 lessonId = 0;
    int estimatedMinutes = 15;
    TaskStatus status = TaskStatus::Pending;
    int sortOrder = 0;
    bool lockedByUser = false;
};

/**
 * @brief 学习计划（study_plans 的领域镜像）。
 */
struct StudyPlan
{
    qint64 id = 0;
    qint64 subjectId = 0;
    QDate startDate;
    QDate endDate;
    int dailyMinutes = 45;
    double reviewRatio = 0.3;
    PlanStatus status = PlanStatus::Active;
    QString createdAt;
    // ---- 用户设置（schema v5 起持久化，重新生成计划时必须读回，禁止硬编码覆盖）----
    QList<int> allowedWeekdays;  ///< 每周学习日（Qt::dayOfWeek：1=周一 … 7=周日；默认周一至周五）
    bool allowWeekend = false;   ///< 是否允许周末学习
    int maxNewPerDay = 0;        ///< 每日新知识点上限（0=不限制）
};

/**
 * @brief 计划生成结果（Service 返回值，供 UI 展示）。
 *
 * PRD §7 要求：
 *  - 容量不足时给出预计延长天数或需要增加的每日时长
 *  - 超载的日期需要明确标记
 */
struct PlanGenerationResult
{
    qint64 planId = 0;
    QList<DailyTask> tasks;
    int totalKnowledgePoints = 0;
    int scheduledCount = 0;         ///< 本次成功分配的新知识任务数
    int skippedCount = 0;           ///< 本次因容量限制未能分配的知识点数（恒 >= 0）
    int extendedDays = 0;           ///< 预计需要延长的天数
    int dailyMinutesNeeded = 0;     ///< 若不延长则需要的每日分钟数
    int preservedCompletedCount = 0; ///< 重新生成时保留下来的已完成任务数
    QList<QDate> overloadedDates;   ///< 超载日期列表
    bool hasOverload = false;
    QString errorMessage;           ///< 无知识点等提示

    // ---- E12-E：以课时为单位的课程排课回执（旧主题回退路径均为 0/false）----
    bool usedCurriculum = false;    ///< 是否走了课时级排课（主题有 ready 课时）
    int newTaskCount = 0;
    int practiceTaskCount = 0;
    int quizTaskCount = 0;
    int reviewTaskCount = 0;
    int summaryTaskCount = 0;
    int rescheduledCount = 0;       ///< 因过期/未完成而顺延到今天的任务数
    QString algorithm;              ///< 本次排课算法标识（可追溯）
};

} // namespace domain
} // namespace kf
