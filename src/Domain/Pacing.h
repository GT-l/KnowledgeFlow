#pragma once

#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

namespace kf
{
namespace domain
{

/**
 * @brief B12 学习状态（`docs/ALGO_ADAPTIVE_PACING_V1.md` §2.3）。
 *
 * 判定全部是透明公式 + 阈值，没有模型权重：任何一个结论都必须能指着
 * `signals` 里的原始数字说明「为什么」。
 */
enum class PacingState
{
    Normal = 0,
    Struggle,        ///< 学习吃力（难度/容量超出现有能力）
    BurnoutRisk,     ///< 倦怠风险（完成率下滑 + 会话萎缩/间隔拉大）
    Overloaded,      ///< 计划超载（单任务不吃力，是排量问题）
    InsufficientData ///< 样本不足：一律不调整
};

inline QString pacingStateToString(PacingState state)
{
    switch (state)
    {
    case PacingState::Normal:           return QStringLiteral("normal");
    case PacingState::Struggle:         return QStringLiteral("struggle");
    case PacingState::BurnoutRisk:      return QStringLiteral("burnout_risk");
    case PacingState::Overloaded:       return QStringLiteral("overloaded");
    case PacingState::InsufficientData: return QStringLiteral("insufficient_data");
    }
    return QString();
}

inline PacingState pacingStateFromString(const QString &text)
{
    if (text == QStringLiteral("struggle"))          return PacingState::Struggle;
    if (text == QStringLiteral("burnout_risk"))      return PacingState::BurnoutRisk;
    if (text == QStringLiteral("overloaded"))        return PacingState::Overloaded;
    if (text == QStringLiteral("insufficient_data")) return PacingState::InsufficientData;
    return PacingState::Normal;
}

inline QString pacingStateLabel(PacingState state)
{
    switch (state)
    {
    case PacingState::Normal:           return QStringLiteral("正常");
    case PacingState::Struggle:         return QStringLiteral("学习吃力");
    case PacingState::BurnoutRisk:      return QStringLiteral("倦怠风险");
    case PacingState::Overloaded:       return QStringLiteral("计划超载");
    case PacingState::InsufficientData: return QStringLiteral("数据不足");
    }
    return QString();
}

/**
 * @brief 一条信号（S1–S7）的原始观测值。
 *
 * `insufficient = true` 表示该信号样本不足：它**不参与判定**，但必须出现在
 * 输出里，否则用户无法区分「没触发」与「没数据」。
 */
struct PacingSignal
{
    QString id;                 ///< S1..S7
    QString label;
    bool triggered = false;
    bool insufficient = false;
    double value = 0.0;         ///< 实际观测值
    double threshold = 0.0;     ///< 阈值（方向见 label/note）
    int sampleCount = 0;
    int minSamples = 0;
    QString note;               ///< 人话解释（含数字）
};

/**
 * @brief 知识点简化建议（S3 反复错误触发者）。
 *
 * **只产生建议，不改知识点**：拆分必须由用户在界面确认（产品约束：自动建议 ≠ 用户确认）。
 */
struct PacingSplitSuggestion
{
    qint64 knowledgeId = 0;
    QString knowledgeName;
    int estimatedMinutes = 0;
    int chunkCount = 0;
    int proposedChunkMinutes = 0;   ///< 每段分钟（≤10）
    QString reason;
};

/**
 * @brief 调量建议（映射表写死在 `ALGO_ADAPTIVE_PACING_V1.md` §2.4）。
 */
struct PacingAdjustment
{
    double dailyMinutesFactor = 1.0;   ///< ∈ [0.5, 1.0]，只降不升
    int maxNewPointsPerDay = 0;        ///< 0 = 不变
    double reviewRatioDelta = 0.0;     ///< 建议复习占比上调
    QList<PacingSplitSuggestion> splitSuggestions;
    bool empty() const
    {
        return qFuzzyCompare(dailyMinutesFactor, 1.0) && maxNewPointsPerDay == 0
               && qFuzzyCompare(reviewRatioDelta + 1.0, 1.0) && splitSuggestions.isEmpty();
    }
};

/**
 * @brief 一次评估结果（可持久化、可复查）。
 */
struct PacingAssessment
{
    qint64 id = 0;
    qint64 subjectId = 0;
    QDate windowStart;
    QDate windowEnd;

    PacingState state = PacingState::InsufficientData;
    QList<PacingState> secondaryStates;
    double confidence = 0.0;
    bool lowConfidence = false;

    /// 全部信号（含未触发与样本不足的）。字段名不用 `signals`：那是 Qt 的关键字宏。
    QList<PacingSignal> evidence;
    PacingAdjustment adjustment;
    QStringList explanation;

    QString algorithm;
    QString algorithmVersion;
    QString createdAt;
};

/**
 * @brief 评估参数（默认值即算法文档 §2.6；进 user_settings 后仍走这里消费）。
 */
struct PacingOptions
{
    int windowDays = 14;
    double overrunRatio = 1.4;        ///< S1
    int overrunMinSamples = 5;
    double accuracyDrop = 0.15;       ///< S2
    double accuracyFloor = 0.6;
    double defaultBaselineAccuracy = 0.70;
    int accuracyMinSamples = 10;
    int repeatFailures = 3;           ///< S3
    double completionFloor = 0.5;     ///< S4
    int completionMinDays = 5;
    double sessionRatio = 0.5;        ///< S5
    int sessionMinSamples = 5;
    int gapDays = 2;                  ///< S6
    double overloadRatio = 0.6;       ///< S7
    double factorStruggle = 0.7;
    double factorBurnout = 0.6;
    double minConfidence = 0.5;
    QString algorithm = QStringLiteral("b12-pacing");
    QString version = QStringLiteral("b12-pacing-v1");
};

} // namespace domain
} // namespace kf
