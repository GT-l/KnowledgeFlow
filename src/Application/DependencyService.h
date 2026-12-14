#pragma once

#include <QList>

#include "Application/RelationService.h"
#include "Domain/AppError.h"
#include "Domain/DependencyGraph.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DependencyGraphBuilder.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/RelationRepository.h"
#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief B04 知识依赖图与 DAG 编排。
 *
 * 职责边界：
 *  - 取数与准入判定：主题存在性、知识点全集、关系全集（准入规则在
 *    `DependencyGraphBuilder` 里，纯计算、可单测）；
 *  - 修复入口：环上建议排除的关系可以一键排除；若该关系已被用户确认，
 *    先「取消确认」再「排除」（B03 的保护语义不允许直接改动 confirmed 关系）。
 *
 * 产品纪律：本服务**只读**知识树——依赖图不是新的数据源，而是既有关系的视图。
 * 因此不写任何缓存表，也不提供「自动删关系」的隐式行为：修复必须由用户点。
 */
class DependencyService
{
public:
    explicit DependencyService(infra::Database &db);

    domain::AppError build(qint64 subjectId, const domain::DependencyOptions &options,
                           domain::DependencyGraph *out);

    /**
     * @param withdrawnFirst 出参：是否因为该关系已确认而先做了取消确认。
     */
    domain::AppError excludeRelation(qint64 relationId, bool *withdrawnFirst = nullptr);

private:
    infra::SubjectRepository m_subjects;
    infra::KnowledgeRepository m_knowledge;
    infra::RelationRepository m_relations;
    RelationService m_relationService;
};

} // namespace kf
} // namespace application
