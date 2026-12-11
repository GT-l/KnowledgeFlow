#pragma once

#include <QList>

#include "Domain/Nlp.h"

namespace kf
{
namespace infra
{

/**
 * @brief A07 语料构建：把分词后的文档变成可打分的术语统计。
 *
 * 步骤：
 *  1. 逐文档抽取**词级候选术语**（中文 ≥ minTermLength 字、英文 ≥ 2 字符，
 *     排除停用词与纯数字），记录频次与出现跨度。
 *  2. **组合词发现**：在词典未覆盖的领域里，把相邻的中文 token 组合起来
 *     （最长 maxCompoundLength 个 token），语料中共现次数 ≥ minCompoundCount
 *     才成为候选术语。这是无词典环境下兜住领域概念的关键一步。
 *  3. 汇总语料级词频（tf）与文档频次（df）。
 *
 * 全过程确定性：相同输入必然得到相同输出（ACCEPTANCE_TESTS「关键词提取结果可重复」）。
 */
class TermCorpusBuilder
{
public:
    static domain::TermStatistics build(const QList<domain::TermDocument> &documents,
                                        const domain::TermExtractionOptions &options,
                                        const domain::IStopWordFilter *stopWords = nullptr);
};

} // namespace infra
} // namespace kf
