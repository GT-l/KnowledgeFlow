#pragma once

#include <QString>

namespace kf
{
namespace domain
{

/**
 * @brief A12 错题本条目。
 */
struct WrongQuestion
{
    qint64 questionId = 0;
    QString lastUserAnswer;
    bool isResolved = false;
    int wrongCount = 0;
    QString lastWrongAt;
};

/**
 * @brief 学习统计摘要。
 */
struct StatsSummary
{
    int totalQuestions = 0;         ///< 题库题目总数
    int totalAnswered = 0;          ///< 累计答对数
    int totalAttempts = 0;          ///< 累计答题尝试数
    double accuracy = 0.0;          ///< 正确率
    int wrongCount = 0;             ///< 错题数
    qint64 totalStudySeconds = 0;   ///< 学习总时长
    int plansCreated = 0;           ///< 创建过的学习计划数
    int activePlans = 0;            ///< 进行中的计划数
};

} // namespace domain
} // namespace kf
