#pragma once

#include <QList>
#include <QString>

namespace kf
{
namespace domain
{

/**
 * @brief B07 掌握度证据（全部来自真实记录，不做加权幻想）。
 *
 * 关键区分：
 *  - 答题证据（quiz）衡量**理解**；
 *  - 复习证据（review）衡量**记忆保持**；
 *  - 学习时长/完成次数只是弱信号，不能单独证明掌握。
 */
struct MasteryEvidence
{
    qint64 knowledgeId = 0;
    qint64 subjectId = 0;
    QString knowledgeName;
    int importance = 2;

    int quizAttempts = 0;
    int quizCorrect = 0;
    int recentAttempts = 0;   ///< 最近 N 次（按时间倒序）
    int recentCorrect = 0;
    QList<int> quizResults;   ///< 按时间升序的 0/1（供按窗口重算近期表现）

    int reviewCount = 0;
    int reviewLapses = 0;
    double averageQuality = 0.0;

    int studyCount = 0;       ///< 已完成的学习记录数
    QString lastActivityAt;   ///< 最近一次答题/复习/学习（ISO 8601 UTC）
    int daysSinceLastActivity = -1; ///< -1 = 无任何记录
};

struct MasteryOptions
{
    double prior = 0.5;           ///< 无证据时的先验
    double priorWeight = 2.0;     ///< 贝叶斯收缩强度
    int minSamples = 3;           ///< 少于该答题数视为证据不足
    int recentWindow = 5;         ///< 近期表现窗口
    double quizWeight = 0.55;
    double recentWeight = 0.30;
    double reviewWeight = 0.15;
    int staleDays = 60;           ///< 超过该天数未活动开始衰减
    double recencyHalfLifeDays = 21.0;
    QString algorithm = QStringLiteral("b07-mastery");
    QString version = QStringLiteral("b07-mastery-v1");
};

struct MasteryComponent
{
    QString key;
    QString label;
    double value = 0.0;
    double weight = 0.0;
    double contribution = 0.0;
    QString note;
};

/**
 * @brief 一个知识点的掌握度估计。
 *
 * `uncertain` 只看**答题证据**是否足够：复习很多次也不代表理解，
 * 因此不会因为 reviewCount 高就把 uncertain 翻成 false。
 */
struct MasteryScore
{
    qint64 knowledgeId = 0;
    qint64 subjectId = 0;
    QString knowledgeName;

    double score = 0.5;        ///< [0,1]
    double confidence = 0.0;   ///< [0,1]
    bool uncertain = true;
    int sampleCount = 0;       ///< 答题 + 复习 + 学习完成次数

    int quizAttempts = 0;
    int quizCorrect = 0;
    int reviewCount = 0;
    int studyCount = 0;
    QString lastActivityAt;
    int daysSinceLastActivity = -1;

    QString level;             ///< 证据不足 / 薄弱 / 不稳 / 巩固 / 熟练 / 稳定
    QList<MasteryComponent> components;
    QString explanation;
    QString algorithm;
    QString algorithmVersion;
    QString computedAt;

    bool isWeak() const { return !uncertain && score < 0.55; }
};

struct MasteryResult
{
    qint64 subjectId = 0;
    QList<MasteryScore> scores;
    int uncertainCount = 0;
    int weakCount = 0;
    double averageScore = 0.0; ///< 仅在样本 >0 时有意义；无样本保持 0
    QString summary;
};

} // namespace domain
} // namespace kf
