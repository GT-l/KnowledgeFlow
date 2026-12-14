#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace kf
{
namespace domain
{

/**
 * @brief B05 难度与工作量评估的数据事实。
 *
 * 全部字段都可由库里已有数据直接数出来（知识点文本、关键词、证据、前置关系、
 * 子节点、题目），不引入「拍脑袋」的隐藏输入；这也让评估结果可复现、可解释。
 */
struct EffortFacts
{
    qint64 knowledgeId = 0;
    qint64 subjectId = 0;
    QString name;
    QString description;
    QString content;
    QString keywords;              ///< 逗号分隔原文（空串 = 无关键词）
    int keywordCount = 0;
    int evidenceCount = 0;         ///< knowledge_sources 行数
    int prerequisiteCount = 0;     ///< 已确认的 prerequisite 关系数（指向本知识点）
    int childCount = 0;            ///< 未合并子节点数
    int questionCount = 0;         ///< 已审核/待审核题目数（draft 不算）

    int textLength() const
    {
        return name.size() + description.size() + content.size();
    }
};

/**
 * @brief 可配置特征权重。
 *
 * 权重**不要求**加起来等于 1：Estimator 会先归一化，避免用户填 1/1/1 时
 * 总分越界。全部为 0 视为非法配置（会退回默认权重），不做静默除零。
 */
struct EffortWeights
{
    double length = 0.32;    ///< 文本量
    double terms = 0.18;     ///< 关键词数
    double evidence = 0.14;  ///< 来源证据数
    double prereq = 0.16;    ///< 前置依赖数
    double breadth = 0.10;   ///< 子知识点数
    double quiz = 0.10;      ///< 关联题目数

    double total() const
    {
        return length + terms + evidence + prereq + breadth + quiz;
    }
    bool isValid() const { return total() > 0.0; }
};

/**
 * @brief 估时模型参数（B05）。
 *
 * 公式刻意保持线性 + 单调：分数升高 → 难度单调不降、分钟单调不减。
 * 这样「为什么这个知识点更难」可以逐项解释，而不是黑箱。
 */
struct EffortOptions
{
    EffortWeights weights;
    int baseMinutes = 8;          ///< 固定阅读起步时间
    int minutesPerScore = 52;     ///< 分数 0→1 对应增加的分钟
    int minutesPerPrerequisite = 4; ///< 每个前置额外增加的复习时间
    int prerequisiteBonusCap = 20;  ///< 前置加时上限
    int minMinutes = 5;
    int maxMinutes = 180;

    // 数据缺口对置信度的扣减（扣得越多，越应该提示用户补资料）
    double missingContentPenalty = 0.35; ///< 正文 < 80 字
    double noEvidencePenalty = 0.25;
    double noKeywordPenalty = 0.15;

    QString algorithm = QStringLiteral("b05-effort");
    QString version = QStringLiteral("b05-effort-v1");
};

/**
 * @brief 单个特征的评分明细（供界面展开「评分组成」）。
 */
struct EffortFeature
{
    QString key;
    QString label;
    double raw = 0.0;
    double normalized = 0.0;
    double weight = 0.0;
    double contribution = 0.0;
};

/**
 * @brief 一个知识点的难度/工作量评估结果。
 *
 * 关键口径（B05 验收要求）：
 *  - 算法值与人工值**同时保存**：user* 为空时 effective* 取算法值；
 *  - 人工覆盖不得改写 algorithm*，也不得把 confidence 伪造成 1.0；
 *  - confidence/uncertainty 由数据缺口决定，样本不足必须显式 uncertain。
 */
struct EffortEstimate
{
    qint64 knowledgeId = 0;
    qint64 subjectId = 0;
    QString knowledgeName;

    int textLength = 0;
    int keywordCount = 0;
    int evidenceCount = 0;
    int prerequisiteCount = 0;
    int childCount = 0;
    int questionCount = 0;

    double score = 0.0;            ///< [0,1] 特征加权分
    int algorithmDifficulty = 2;   ///< 1–5
    int algorithmMinutes = 20;
    double confidence = 0.0;       ///< [0,1]，1 - uncertainty
    double uncertainty = 0.0;

    int userDifficulty = 0;        ///< 0 = 未覆盖
    int userMinutes = 0;           ///< 0 = 未覆盖

    QList<EffortFeature> features;
    QStringList dataGaps;          ///< 人类可读的数据缺口
    QString explanation;
    QString algorithm;
    QString algorithmVersion;
    QString updatedAt;

    bool hasUserOverride() const { return userDifficulty > 0 || userMinutes > 0; }

    /// 界面与计划消费的最终值：人工优先，算法兜底。
    int effectiveDifficulty() const
    {
        return userDifficulty > 0 ? userDifficulty : algorithmDifficulty;
    }
    int effectiveMinutes() const
    {
        return userMinutes > 0 ? userMinutes : algorithmMinutes;
    }
    bool isUncertain() const { return uncertainty > 0.25; }
};

/**
 * @brief 一次批量评估的回执。
 */
struct EffortResult
{
    qint64 subjectId = 0;
    QList<EffortEstimate> estimates;
    int userOverriddenCount = 0;
    int uncertainCount = 0;
    int skippedNoText = 0;         ///< 无名称/正文，仍评估但计入缺口（用于摘要）
    QString summary;
};

} // namespace domain
} // namespace kf
