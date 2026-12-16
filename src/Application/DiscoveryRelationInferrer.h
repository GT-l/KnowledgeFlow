#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/Knowledge.h"
#include "Domain/Relation.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/RelationRepository.h"

namespace kf
{
namespace application
{

/// 关系推理的输入文档（清洗后的正文/摘要；resourceId/segmentId 用于证据回指，可 0）。
struct RelationDocument
{
    qint64 resourceId = 0;
    qint64 segmentId = 0;
    QString text;
};

struct RelationInferOptions
{
    double minConfidence = 0.55;
    int maxRelations = 200;
    int maxEvidencePerRelation = 3;
    int maxEvidenceLength = 160;
};

struct RelationInferStats
{
    int examinedPairs = 0;
    int emitted = 0;
    int droppedNoCue = 0;       ///< 共现但没有显式关系线索（不生成前置/关系）
    int droppedLowConfidence = 0;
    int droppedNoEvidence = 0;
};

/**
 * @brief E11-F 发现关系推理器（规则 + 线索词 + 证据锚点；不调用 LLM）。
 *
 * 规则：
 *  - 仅在**同一句**内同时出现两个知识点名称、且存在显式线索词时生成关系；
 *    共现但没有线索词不生成任何关系（尤其是前置关系必须有显式线索，禁止共现推断）；
 *  - 线索词中英双语，按优先级 IsA > Implements > Extends > Prerequisite > Contains >
 *    Uses > Contrast > AppliesTo > Similar 取每句首个命中类型；
 *  - 方向：除 Similar/Contrast 对称（按 id 小→大定向）外，句中先出现者为 source；
 *    前置语义以「A 是 B 的前置/前提」「A prerequisite B」为准（A 先出现 → A 是 B 的前置）；
 *  - 名称包含（A 名称包含 B，A≠B）额外生成 Contains（置信度 0.62，证据文本注明名称包含）；
 *  - 每条关系必须携带至少一条证据（句子原文 + 偏移 + 线索词，或名称包含说明）；
 *  - 一律 source_type='auto' + review_status='pending'，只产出候选，绝不自动确认；
 *  - 旧别名：related_to → Similar、contrasts_with → Contrast、application_of → AppliesTo
 *    （写入时使用现有字符串值，不迁移旧行）。
 */
class DiscoveryRelationInferrer
{
public:
    explicit DiscoveryRelationInferrer(infra::Database &db);

    static QString algorithmVersion();

    /// 纯推理（不落库）。outRelations 为空 → InvalidArgument；subjectId<=0 → InvalidArgument。
    domain::AppError infer(qint64 subjectId, const QList<domain::KnowledgeNode> &nodes,
                           const QList<RelationDocument> &documents,
                           const RelationInferOptions &options,
                           QList<domain::KnowledgeRelation> *outRelations,
                           RelationInferStats *outStats) const;

    /// 推理并落库（RelationRepository::upsert：保护已确认/用户关系，待审可更新）。
    domain::AppError inferAndPersist(qint64 subjectId, const QList<domain::KnowledgeNode> &nodes,
                                     const QList<RelationDocument> &documents,
                                     const RelationInferOptions &options,
                                     QList<domain::KnowledgeRelation> *outRelations,
                                     RelationInferStats *outStats,
                                     infra::RelationRepository::UpsertStat *outUpsert = nullptr);

private:
    infra::Database &m_db;
};

} // namespace application
} // namespace kf
