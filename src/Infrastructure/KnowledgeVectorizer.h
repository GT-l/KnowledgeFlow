#pragma once

#include <QList>
#include <QString>

#include "Domain/Classification.h"
#include "Domain/Knowledge.h"
#include "Domain/Nlp.h"

namespace kf
{
namespace infra
{

/**
 * @brief B02 知识点文档向量化（TF-IDF，`b02-vec-v1`）。
 *
 * 文本来源（按权重顺序拼接）：
 *   名称（重复一次以提升权重） + 关键词 + 简介 + 详细内容（截断 1200 字）。
 *
 * 算法：
 *  - 分词复用 A07 `ITokenizer`，停用词复用 `IStopWordFilter`（同一份语料口径）；
 *  - 词形归一由分词器完成（英文小写、全角折叠），本类不改写原文；
 *  - tf 采用 `1 + log(count)`，idf 采用 `log((N+1)/(df+1)) + 1`（平滑，避免除零）；
 *  - 每文档最多保留 tf 最高的 200 个特征，再算 df/idf，控制稀疏规模；
 *  - 最终向量做 L2 归一，余弦相似度退化为点积。
 *
 * 降级：文本为空 / 全部是停用词 / 有效特征 < 3 的文档返回空向量，
 * 由调用方计入 skippedSparse 并在 notes 里说明，不得静默丢弃。
 */
class KnowledgeVectorizer
{
public:
    KnowledgeVectorizer(const domain::ITokenizer &tokenizer,
                        const domain::IStopWordFilter &stopWords);

    static QString algorithmName();
    static QString algorithmVersion();

    /// 返回与 nodes 一一对应的向量（空向量表示该文档不可用）。
    QList<domain::DocumentVector> build(const QList<domain::KnowledgeNode> &nodes,
                                        QStringList *notes = nullptr) const;

    /// 两向量余弦（空向量返回 0；调用方保证已归一）。
    static double cosine(const domain::DocumentVector &a, const domain::DocumentVector &b);

    /// 稀疏向量之间的余弦（供簇质心比较，不要求归一）。
    static double cosine(const QHash<QString, double> &a, double normA,
                         const QHash<QString, double> &b, double normB);

private:
    const domain::ITokenizer &m_tokenizer;
    const domain::IStopWordFilter &m_stopWords;
};

} // namespace infra
} // namespace kf
