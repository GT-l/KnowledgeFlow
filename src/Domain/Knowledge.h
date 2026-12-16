#pragma once

#include <QString>
#include <QStringList>

namespace kf
{
namespace domain
{

/**
 * @brief A08 知识点人工审核状态（PRD §4）。
 *
 * 与数据库 review_status CHECK 约束一致：
 * candidate / confirmed / merged / archived。
 */
enum class KnowledgeReviewStatus
{
    Candidate = 0,
    Confirmed,
    Merged,
    Archived
};

inline QString knowledgeReviewStatusToString(KnowledgeReviewStatus status)
{
    switch (status)
    {
    case KnowledgeReviewStatus::Candidate: return QStringLiteral("candidate");
    case KnowledgeReviewStatus::Confirmed: return QStringLiteral("confirmed");
    case KnowledgeReviewStatus::Merged:    return QStringLiteral("merged");
    case KnowledgeReviewStatus::Archived:  return QStringLiteral("archived");
    }
    return QString();
}

inline KnowledgeReviewStatus knowledgeReviewStatusFromString(const QString &text)
{
    if (text == QStringLiteral("confirmed")) return KnowledgeReviewStatus::Confirmed;
    if (text == QStringLiteral("merged"))    return KnowledgeReviewStatus::Merged;
    if (text == QStringLiteral("archived"))  return KnowledgeReviewStatus::Archived;
    return KnowledgeReviewStatus::Candidate;
}

inline QString knowledgeReviewStatusLabel(KnowledgeReviewStatus status)
{
    switch (status)
    {
    case KnowledgeReviewStatus::Candidate: return QStringLiteral("候选");
    case KnowledgeReviewStatus::Confirmed: return QStringLiteral("已确认");
    case KnowledgeReviewStatus::Merged:    return QStringLiteral("已合并");
    case KnowledgeReviewStatus::Archived:  return QStringLiteral("已归档");
    }
    return QStringLiteral("候选");
}

/**
 * @brief 知识点（knowledge_points 的领域镜像）。
 *
 * A07 算法产出 source_type='auto' + review_status='candidate'；
 * A08 用户确认后 source_type='user' + review_status='confirmed'，
 * 后续算法重跑不得覆盖（KnowledgeRepository::upsertCandidate 保护）。
 */
struct KnowledgeNode
{
    qint64 id = 0;
    qint64 subjectId = 0;
    qint64 parentId = 0;          ///< 0 = 根节点
    QString name;
    QString description;          ///< 简介/定义
    QString content;              ///< 详细内容（用户编辑）
    int difficulty = 2;           ///< 1–5
    int estimatedMinutes = 20;
    int importance = 2;           ///< 1–3
    KnowledgeReviewStatus reviewStatus = KnowledgeReviewStatus::Candidate;
    QStringList keywords;
    QString algorithm;            ///< 算法名（人工创建为空）
    QString algorithmVersion;
    double score = 0.0;
    double confidence = 0.0;
    QString sourceType;           ///< auto / rule / user
    int sortOrder = 0;            ///< 同级排序
    qint64 mergedIntoId = 0;      ///< 合并去向；0 表示未合并
    QString createdAt;
    QString updatedAt;
    QString reviewedAt;           ///< 人工审核时间（ISO 8601 UTC）；空 = 未经人工审核
    QString reviewedBy;           ///< 人工审核者标识（如 "user"）；空 = 未经人工审核
    QString contentOrigin;        ///< E11-F（v21）：内容来源（''/source_quote/system_summary/model_generated/unverified）
};

/**
 * @brief 新建知识点的输入（FIX-04 F-30）。
 *
 * 旧实现的新建入口只接受名称/简介/内容，界面上的难度、预计时长、重要性、
 * 父节点被仓储写死成 2/20/2/NULL——用户填了也不生效。新建统一走这份草稿。
 */
struct KnowledgeDraft
{
    qint64 subjectId = 0;
    QString name;
    QString description;
    QString content;
    qint64 parentId = 0;            ///< 0 = 根节点
    int difficulty = 2;             ///< 1–5
    int estimatedMinutes = 20;      ///< 1–1440
    int importance = 2;             ///< 1–3

    /// 取值范围校验（与 schema CHECK 约束一致，Application 层先拦一遍）。
    bool hasValidMetrics() const
    {
        return difficulty >= 1 && difficulty <= 5 && estimatedMinutes >= 1
               && estimatedMinutes <= 1440 && importance >= 1 && importance <= 3;
    }
};

/**
 * @brief 一条来源证据（带资料/片段上下文，供"来源查看"展示）。
 */
struct KnowledgeEvidence
{
    qint64 id = 0;
    qint64 knowledgeId = 0;
    qint64 resourceId = 0;
    qint64 segmentId = 0;         ///< 0 = 标题级证据
    QString resourceTitle;
    QString resourceUrl;
    QString segmentHeading;
    QString evidenceText;
    int evidenceStart = -1;       ///< 片段清洗文本内偏移
    int evidenceEnd = -1;
    QString relationType;
    double weight = 0.0;
    QString algorithm;
};

} // namespace domain
} // namespace kf
