#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Relation.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/RelationExtractor.h"
#include "Infrastructure/RelationRepository.h"
#include "Infrastructure/ResourceRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief B03 知识关系抽取与人工审核编排。
 *
 * 产品纪律（PRD §3 + B03 提示词）：
 *  - 每条自动关系必须带证据、来源、置信度与审核状态；
 *  - **禁止仅凭共现推断确定依赖**：前置/后续只在片段出现显式线索词时生成，
 *    纯共现一律丢弃并在回执里说明；
 *  - 自动关系一律 pending，只有用户确认后才可进入严格学习依赖（B04）。
 */
class RelationService
{
public:
    explicit RelationService(infra::Database &db);

    /// 重新抽取并落库；返回当前所有 pending 关系（含此前未被审核的）。
    domain::AppError detect(qint64 subjectId, const domain::RelationOptions &options,
                            domain::RelationResult *out, int *newCount = nullptr);

    /// statusFilter < 0 表示全部状态。
    domain::AppError list(qint64 subjectId, int statusFilter,
                          QList<domain::KnowledgeRelation> *out);
    domain::AppError listEvidence(qint64 relationId,
                                  QList<domain::RelationEvidence> *out);
    domain::AppError accept(qint64 relationId);
    domain::AppError reject(qint64 relationId);

private:
    infra::Database &m_db;
    infra::KnowledgeRepository m_knowledge;
    infra::ResourceRepository m_resources;
    infra::RelationRepository m_repo;
    infra::RelationExtractor m_extractor;
};

} // namespace kf
} // namespace application
