#pragma once

#include "Domain/AppError.h"
#include "Domain/Discovery.h"
#include "Domain/Llm.h"
#include "Infrastructure/DomainProfileStore.h"

namespace kf
{
namespace application
{

/**
 * @brief E11-B 主题语义理解与专业关键词扩展服务（纯规则 + 数据驱动领域包 + 可选 LLM 增强）。
 *
 * 输入：根主题 + 来源结构线索（分类/章节/相关术语/搜索建议，可空）+ 是否启用 LLM。
 * 输出：TopicProfile（领域/方向/知识类型/同义词/上下位/相邻/基础进阶实践/易混淆/置信度）
 *       + DiscoveryDimension 列表（通用 12 维度 + 领域包维度 + 来源结构派生维度）
 *       + ExpandedKeyword 列表（去重，带来源/原因/优先级/与主题关系/验证状态/推荐查询）。
 *
 * 约束：
 *  - 不依赖网络；所有领域数据来自 DomainProfileStore（数据文件），业务代码无领域 if/else；
 *  - 无法推断的字段留空并给出低置信度，不编造；规则/领域包/来源/LLM 生成的词一律 unverified；
 *  - 关键词的 relationToRoot 只表达与根主题的语义关系，不等同于知识树父子关系；
 *  - LLM 增强默认关闭，仅当注入的 ISemanticEnhancer available() 且请求启用时调用；
 *    失败自动回落到规则结果并记录 warning。
 */
class TopicUnderstandingService
{
public:
    explicit TopicUnderstandingService(const infra::DomainProfileStore &profiles,
                                       const domain::ISemanticEnhancer *enhancer = nullptr);

    /// out 为空或 topic 为空 → InvalidArgument（out 会被清空）；
    /// 正常路径返回 ok，warnings 中记录降级/回退/上限说明。
    domain::AppError analyze(const domain::TopicUnderstandingRequest &request,
                             domain::TopicUnderstandingResult *out) const;

private:
    const infra::DomainProfileStore &m_profiles;
    const domain::ISemanticEnhancer *m_enhancer;
};

} // namespace application
} // namespace kf
