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
 * 规则（b01-norm-v2）：
 *  1. 全角 ASCII 与全角空格折半角；
 *  2. 英文大小写折叠；
 *  3. **保留有语义的符号**（至少 + # . /）：C++ / C# / .NET / A+B 里的符号是术语身份的一部分，
 *     折叠成空格会让「C++」与「C」归一成同一个键，产生满分「可能重复」建议；
 *     只有「贴在词上」的符号才保留（句末句号等纯标点仍折叠为空格）；
 *  4. 其余标点折叠为空格，连续空白折叠；
 *  5. 可选别名映射（中文/英文同义词归到同一比较键），原文证据不受影响；
 *     整串未命中别名时再按词元命中（多词术语如「C++ 并发」只有部分词需要归一）。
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

    /// FIX-02 F-07：有语义符号集合（+ # . /）——归一化时必须保留，不能折叠成空格。
    static bool isMeaningfulSymbol(QChar ch);

    /// FIX-02 F-07：归一文本中「带符号词元」的集合（已排序，与出现顺序无关）。
    /// 两侧集合不一致说明指向不同技术实体，相似度必须降权。
    static QStringList symbolSignature(const QString &normalizedText);

private:
    TermNormalizer() = delete;
};

} // namespace infra
} // namespace kf
