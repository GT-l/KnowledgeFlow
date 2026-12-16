#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace kf
{
namespace domain
{

/**
 * @brief B03 知识关系类型。
 *
 * 方向约定（避免同一条语义被记成两条边）：
 *  - prerequisite：source 是 target 的前置（先学 source，再学 target）；
 *  - followUp：source 是 target 的后续（与 prerequisite 反向，二者不并存）；
 *  - contains：source 在概念上包含 target（如「数据库索引」包含「B+ 树索引」）；
 *  - similar：语义相近但不应合并（B01 的「可能重复」才是应合并的那一类）；
 *  - contrast：常被对比/易混淆的两个概念；
 *  - appliesTo：source 是方法/技能，应用于 target 这个场景/领域。
 *
 * similar 与 contrast 是对称的，落库时统一按 id 小→大定向，防止 A→B 与 B→A 各存一条。
 */
enum class RelationType
{
    Prerequisite = 0,
    FollowUp,
    Contains,
    Similar,
    Contrast,
    AppliesTo,
    // E11-F：发现/知识分类关系扩展（追加在末尾，不改变既有枚举数值/字符串）。
    IsA,
    Implements,
    Uses,
    Extends
};

inline QString relationTypeToString(RelationType type)
{
    switch (type)
    {
    case RelationType::Prerequisite: return QStringLiteral("prerequisite");
    case RelationType::FollowUp:     return QStringLiteral("follow_up");
    case RelationType::Contains:     return QStringLiteral("contains");
    case RelationType::Similar:      return QStringLiteral("similar");
    case RelationType::Contrast:     return QStringLiteral("contrast");
    case RelationType::AppliesTo:    return QStringLiteral("applies_to");
    case RelationType::IsA:          return QStringLiteral("is_a");
    case RelationType::Implements:   return QStringLiteral("implements");
    case RelationType::Uses:         return QStringLiteral("uses");
    case RelationType::Extends:      return QStringLiteral("extends");
    }
    return QString();
}

inline RelationType relationTypeFromString(const QString &text)
{
    if (text == QStringLiteral("follow_up")) return RelationType::FollowUp;
    if (text == QStringLiteral("contains"))  return RelationType::Contains;
    if (text == QStringLiteral("similar"))   return RelationType::Similar;
    if (text == QStringLiteral("contrast"))  return RelationType::Contrast;
    if (text == QStringLiteral("applies_to")) return RelationType::AppliesTo;
    // E11-F：新增关系值与旧别名（别名映射到既有类型，不迁移旧行）。
    if (text == QStringLiteral("is_a")) return RelationType::IsA;
    if (text == QStringLiteral("implements")) return RelationType::Implements;
    if (text == QStringLiteral("uses")) return RelationType::Uses;
    if (text == QStringLiteral("extends")) return RelationType::Extends;
    if (text == QStringLiteral("related_to")) return RelationType::Similar;
    if (text == QStringLiteral("contrasts_with")) return RelationType::Contrast;
    if (text == QStringLiteral("application_of")) return RelationType::AppliesTo;
    return RelationType::Prerequisite;
}

inline QString relationTypeLabel(RelationType type)
{
    switch (type)
    {
    case RelationType::Prerequisite: return QStringLiteral("前置");
    case RelationType::FollowUp:     return QStringLiteral("后续");
    case RelationType::Contains:     return QStringLiteral("包含");
    case RelationType::Similar:      return QStringLiteral("相似");
    case RelationType::Contrast:     return QStringLiteral("对比");
    case RelationType::AppliesTo:    return QStringLiteral("应用");
    case RelationType::IsA:          return QStringLiteral("是一种");
    case RelationType::Implements:   return QStringLiteral("实现");
    case RelationType::Uses:         return QStringLiteral("使用");
    case RelationType::Extends:      return QStringLiteral("扩展");
    }
    return QString();
}

/// 对称关系落库时需要对 (min,max) 定向。
inline bool relationTypeIsSymmetric(RelationType type)
{
    return type == RelationType::Similar || type == RelationType::Contrast;
}

/**
 * @brief B03 关系审核状态（与 knowledge_relations.review_status 一致）。
 *
 * pending   = 算法候选，尚未进入严格学习依赖（B04 只认 confirmed 或高可信规则）；
 * confirmed = 用户确认；
 * rejected  = 用户排除，算法不得再提同一条。
 */
enum class RelationReviewStatus
{
    Pending = 0,
    Confirmed,
    Rejected
};

inline QString relationReviewStatusToString(RelationReviewStatus status)
{
    switch (status)
    {
    case RelationReviewStatus::Pending:   return QStringLiteral("pending");
    case RelationReviewStatus::Confirmed: return QStringLiteral("confirmed");
    case RelationReviewStatus::Rejected:  return QStringLiteral("rejected");
    }
    return QString();
}

inline RelationReviewStatus relationReviewStatusFromString(const QString &text)
{
    if (text == QStringLiteral("confirmed")) return RelationReviewStatus::Confirmed;
    if (text == QStringLiteral("rejected"))  return RelationReviewStatus::Rejected;
    return RelationReviewStatus::Pending;
}

inline QString relationReviewStatusLabel(RelationReviewStatus status)
{
    switch (status)
    {
    case RelationReviewStatus::Pending:   return QStringLiteral("待确认");
    case RelationReviewStatus::Confirmed: return QStringLiteral("已确认");
    case RelationReviewStatus::Rejected:  return QStringLiteral("已排除");
    }
    return QStringLiteral("待确认");
}

/// 关系证据：必须能回到具体资料片段（contains 的「名称包含」除外）。
struct RelationEvidence
{
    qint64 id = 0;
    qint64 relationId = 0;
    qint64 resourceId = 0;      ///< 0 = 非片段证据（如名称包含）
    qint64 segmentId = 0;
    QString text;               ///< 证据原文（截断到 160 字）
    int start = -1;             ///< 片段文本内偏移
    int end = -1;
    QString cue;                ///< 命中的线索词（可解释性）
    double weight = 0.0;
};

/**
 * @brief 一条知识关系（knowledge_relations 的领域镜像）。
 *
 * sourceType：auto = 算法，rule = 确定性规则，user = 用户手工建立。
 * 自动产出一律 sourceType='auto' + reviewStatus='pending'，**不得**冒充用户结论。
 */
struct KnowledgeRelation
{
    qint64 id = 0;
    qint64 subjectId = 0;
    qint64 sourceId = 0;
    qint64 targetId = 0;
    QString sourceName;         ///< 查询回填
    QString targetName;         ///< 查询回填
    RelationType type = RelationType::Prerequisite;
    double confidence = 0.0;
    QString reason;
    QString algorithm;
    QString algorithmVersion;
    QString sourceType;         ///< auto / rule / user
    RelationReviewStatus reviewStatus = RelationReviewStatus::Pending;
    QString createdAt;
    QString reviewedAt;
    QList<RelationEvidence> evidence;  ///< detect 时填充；list 时为空（用 listEvidence 单独取）
};

/**
 * @brief B03 抽取参数（全部显式记录到候选，便于复现）。
 */
struct RelationOptions
{
    /// 低于该置信度的关系不落库。
    double minConfidence = 0.45;
    /// 名称相似度达到该值才考虑 similar（低于 B01 的 0.72：B01 找「应合并」，
    /// B03 找「相关但不同」，本就不该共用阈值）。
    double similarThreshold = 0.55;
    /// 同片段内两次提及的最大间距（字符），超过则不算「同一处讨论」。
    int maxMentionGap = 60;
    int maxRelations = 200;
    int maxPerSource = 8;
    int maxEvidencePerRelation = 3;
    /// 线索词与提及之间的窗口半径（字符）。
    int cueWindow = 24;
    QString algorithm = QStringLiteral("b03-relation");
    QString algorithmVersion = QStringLiteral("b03-relation-v1");
};

/**
 * @brief 一次抽取的完整回执（含被拒绝的原因计数，禁止静默）。
 */
struct RelationResult
{
    QList<KnowledgeRelation> relations;
    int consideredNodes = 0;         ///< 参与抽取的知识点数
    int examinedSegments = 0;        ///< 扫描的 cleaned 片段数
    int droppedLowConfidence = 0;
    int droppedNoDependencyCue = 0;  ///< 只有共现、没有依赖线索 → 明确拒绝生成前置/后续
    int droppedCrossSubject = 0;     ///< 跨主题提及（不应出现，出现即防御性丢弃）
    QStringList notes;
};

} // namespace domain
} // namespace kf
