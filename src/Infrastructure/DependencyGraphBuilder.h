#pragma once

#include <QList>

#include "Domain/DependencyGraph.h"
#include "Domain/Knowledge.h"
#include "Domain/Relation.h"

namespace kf
{
namespace infra
{

/**
 * @brief B04 依赖图构建器（纯计算，不碰数据库）。
 *
 * 输入：某主题的知识点全集 + 该主题的关系全集；
 * 输出：严格学习依赖 DAG + 环解释 + 孤立节点 + 多前置节点 + 全部降级计数。
 *
 * 准入纪律（D45）：
 *  - 只有 `review_status='confirmed'` 或「确定性规则且置信度 ≥ ruleConfidenceFloor」
 *    的关系可以进入学习顺序；自动抽取仍 pending 的关系一律不算依赖。
 *  - 只接受表达学习先后的三类关系（前置/后续/包含），相似/对比/应用一律忽略并计数。
 *  - 前置/后续在入图时统一归一为「先学 → 后学」；后续关系方向取反。
 *  - 已归档知识点不参与图（不再学习），但计数留痕。
 *
 * 确定性：所有输出按 id 排序、拓扑排序在同层内按 id 升序推进，
 * 同一输入任意顺序都得到逐字节相同的结果。
 */
class DependencyGraphBuilder
{
public:
    explicit DependencyGraphBuilder(const domain::DependencyOptions &options = domain::DependencyOptions{});

    domain::DependencyGraph build(qint64 subjectId,
                                  const QList<domain::KnowledgeNode> &nodes,
                                  const QList<domain::KnowledgeRelation> &relations) const;

    const domain::DependencyOptions &options() const { return m_options; }

private:
    domain::DependencyOptions m_options;
};

} // namespace infra
} // namespace kf
