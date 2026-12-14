#pragma once

#include <QDate>
#include <QList>
#include <QString>

namespace kf
{
namespace domain
{

/**
 * @brief B06 SM-2 复习状态（review_states 的领域镜像）。
 *
 * 只表达**记忆调度**：下一次什么时候该复习。它不代表「学会了」——
 * 理解能力由 B07 掌握度模型单独估计，两者不得混为一谈。
 */
struct ReviewState
{
    qint64 knowledgeId = 0;
    qint64 subjectId = 0;
    int repetition = 0;        ///< 连续成功次数（失败清零）
    int intervalDays = 0;      ///< 当前间隔（天）；0 = 从未复习
    double easeFactor = 2.5;   ///< SM-2 EF，下限 1.3
    QString dueDate;           ///< 下次到期日（yyyy-MM-dd）
    QString lastReviewedAt;    ///< 上次复习时间（ISO 8601 UTC）
    int lapses = 0;            ///< 遗忘次数（quality < 3）
    QString algorithm;
    QString algorithmVersion;
    QString updatedAt;
};

/**
 * @brief SM-2 参数（可配置，但默认值就是经典 SM-2）。
 */
struct Sm2Options
{
    double initialEase = 2.5;
    double minEase = 1.3;
    int firstIntervalDays = 1;
    int secondIntervalDays = 6;
    int maxIntervalDays = 365;
    QString algorithm = QStringLiteral("b06-sm2");
    QString version = QStringLiteral("b06-sm2-v1");
};

/**
 * @brief 一次评分的结果（含前后对比，供界面解释「为什么下次是 6 天后」）。
 */
struct Sm2Outcome
{
    ReviewState state;
    int intervalBefore = 0;
    int intervalAfter = 0;
    double easeBefore = 2.5;
    double easeAfter = 2.5;
    bool reset = false;        ///< quality < 3 → repetition 清零
    QString explanation;
};

/**
 * @brief 到期队列中的一项（复习页/计划页消费）。
 */
struct ReviewQueueItem
{
    qint64 knowledgeId = 0;
    qint64 subjectId = 0;
    QString knowledgeName;
    QString dueDate;
    int intervalDays = 0;
    int overdueDays = 0;       ///< 相对查询日期已逾期天数（0 = 今天到期）
    double easeFactor = 2.5;
    int importance = 2;
    int estimatedMinutes = 15;
};

/**
 * @brief 复习统计（只统计真实记录，样本为 0 时不要说「平均 EF 2.5」）。
 */
struct ReviewStats
{
    int stateCount = 0;
    int dueCount = 0;
    int reviewCount = 0;
    int lapseCount = 0;
    double averageEase = 0.0;
    double averageIntervalDays = 0.0;
};

} // namespace domain
} // namespace kf
