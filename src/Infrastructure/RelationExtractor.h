#pragma once

#include <QList>

#include "Domain/Knowledge.h"
#include "Domain/Parsing.h"
#include "Domain/Relation.h"

namespace kf
{
namespace infra
{

/**
 * @brief B03 知识关系抽取（`b03-relation-v1`）。
 *
 * 产品纪律（PRD §3「不承诺」）：
 *  **禁止仅凭共现推断确定依赖。** 前置/后续关系必须有显式线索词
 *  （基础 / 前提 / 前置 / 依赖 / 建立在 / 先学 / 后续 / 进阶 …），
 *  只有共现而无线索的候选一律丢弃，并在回执里计入 `droppedNoDependencyCue`。
 *
 * 规则（全部确定性、可复现）：
 *  - contains：名称 A 严格包含名称 B（A 更长且 B 长度 ≥ 2），证据为名称包含本身；
 *  - prerequisite：同一片段内 A 先于 B，且 A..B 的窗口含前置线索；
 *  - follow_up：同一片段内 A 先于 B，窗口含后续线索（B 是 A 的后续）；
 *    与 prerequisite 共用「依赖对」去重，同一对不会同时存两条反向边；
 *  - similar：名称相似度 ≥ similarThreshold，且（同片段共现 或 名称高度相似）；
 *  - contrast：同片段共现且窗口含对比线索；
 *  - applies_to：A 紧接应用线索（应用于 / 用于 / 实践 / 案例 …），表示方法 → 场景。
 *
 * 证据：除 contains 外，每条关系必须带至少一条片段证据
 * （resourceId / segmentId / 原文 / 片段内偏移 / 命中线索词）；无线索不生成关系。
 */
class RelationExtractor
{
public:
    static QString algorithmName();
    static QString algorithmVersion();

    /// segments 应为该主题 status='cleaned' 的资料片段（按 resourceId+index 稳定排序）。
    domain::RelationResult extract(const QList<domain::KnowledgeNode> &nodes,
                                   const QList<domain::StoredSegment> &segments,
                                   const domain::RelationOptions &options) const;
};

} // namespace infra
} // namespace kf
