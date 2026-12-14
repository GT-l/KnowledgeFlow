#pragma once

#include "Domain/Dedup.h"

namespace kf
{
namespace infra
{

/**
 * @brief B01 术语归一（纯函数，无状态）。
 *
 * 输入：任意术语/知识点名称文本。
 * 输出：NormalizedTerm（比较用 normalized + 是否命中别名 + 算法版本）。
 *
 * 规则（b01-norm-v1）：
 *  1. 全角 ASCII 与全角空格折半角；
 *  2. 英文大小写折叠；
 *  3. 标点/符号替换为空格，连续空白折叠；
 *  4. 可选别名映射（中文/英文同义词归到同一比较键），原文证据不受影响。
 *
 * 前置条件：输入非空；空输入返回空 normalized。
 * 复杂度：O(n)，n 为输入字符数。
 * 低置信度：别名表只覆盖已知同义词，未覆盖的近义表达交给文本相似度处理。
 */
class TermNormalizer
{
public:
    static QString version();
    static domain::NormalizedTerm normalize(const QString &text, bool aliasesEnabled = true);
    static QStringList tokens(const QString &normalizedText);

private:
    TermNormalizer() = delete;
};

} // namespace infra
} // namespace kf
