#pragma once

#include <QString>

namespace kf
{
namespace domain
{

/**
 * @brief A10 学习会话状态。
 */
enum class StudySessionState
{
    Idle = 0,
    Studying,
    Paused,
    Completed
};

inline QString studySessionStateToString(StudySessionState s)
{
    switch (s)
    {
    case StudySessionState::Idle:      return QStringLiteral("idle");
    case StudySessionState::Studying:  return QStringLiteral("studying");
    case StudySessionState::Paused:    return QStringLiteral("paused");
    case StudySessionState::Completed: return QStringLiteral("completed");
    }
    return QString();
}

/**
 * @brief 一条学习记录（study_records 的领域镜像）。
 *
 * 每次"开始学习"创建一条记录，完成时回填 completed_at/duration_seconds。
 */
struct StudyRecord
{
    qint64 id = 0;
    qint64 knowledgeId = 0;
    qint64 taskId = 0;
    QString startedAt;          ///< ISO 8601 UTC
    QString completedAt;        ///< ISO 8601 UTC；为空表示未完成
    int durationSeconds = 0;    ///< 实际耗时（秒）
    QString result;             ///< 用户填写的学习笔记/体会（可空）
};

/**
 * @brief 学习摘要（用于统计）。
 */
struct LearningSummary
{
    int totalRecords = 0;
    int completedRecords = 0;
    qint64 totalDurationSeconds = 0;
    double avgDurationSeconds = 0.0;
};

} // namespace domain
} // namespace kf
