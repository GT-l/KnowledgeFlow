#pragma once

#include <QStringList>

#include "Domain/AppError.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

struct TreeBuildOptions
{
    bool mergeNormalizedNames = true;   ///< 归一名称相同（大小写/全半角/别名）的候选合并
    bool assignParents = true;          ///< 按发现节点父子关系写 parent_id（仅自动候选）
};

/// 知识树构建统计（禁止静默：每类跳过都计数）。
struct TreeBuildStats
{
    int examinedNodes = 0;
    int created = 0;
    int updated = 0;
    int protectedCount = 0;   ///< 命中用户已确认/已合并/已归档，未改动
    int mergedDuplicates = 0; ///< 归一名称相同而被归并（不新建知识点）
    int parentAssigned = 0;
    QStringList notes;
};

/**
 * @brief E11-F 知识树构建器（发现结果 → 候选知识点树）。
 *
 * 职责：
 *  - 读取任务的 discovery_nodes（depth ASC），为每个节点 upsert 候选知识点
 *    （review_status='candidate'、source_type='auto'，绝不自动确认）；
 *  - 父子关系只来自发现节点的 parent_node_id（目录/包含/分类层级），
 *    相关链接/并列/相似概念不会挂成父子；
 *  - 归一名称相同（TermNormalizer，不启别名表）的候选合并到同一知识点，节点回指同一 id；
 *  - 难度/重要性/时长按显式规则估计并写入（difficulty=1+min(depth,4)，
 *    importance=priority≥0.9→3 / ≥0.6→2 / 其他 1，estimatedMinutes=15+5*depth 限制在
 *    [10,120]），content_origin='system_summary'；
 *  - 用户数据保护：upsertCandidate 命中 confirmed/merged/archived 时只回填节点
 *    knowledge_id 不改内容；parent_id 仅在自动候选且当前为空时补挂，不覆盖用户手调层级。
 */
class KnowledgeTreeBuilder
{
public:
    explicit KnowledgeTreeBuilder(infra::Database &db);

    static QString algorithmVersion();

    /// 按任务构建知识树；taskId<=0 / subjectId<=0 → InvalidArgument；任务不存在/主题不匹配 → NotFound。
    domain::AppError build(qint64 subjectId, qint64 taskId, const TreeBuildOptions &options,
                           TreeBuildStats *outStats);

private:
    infra::Database &m_db;
};

} // namespace application
} // namespace kf
