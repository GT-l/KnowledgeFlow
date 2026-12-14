#include "Infrastructure/KnowledgeVectorizer.h"

#include <QSet>

#include <algorithm>
#include <cmath>

#include "Infrastructure/LanguageDetector.h"

namespace kf
{
namespace infra
{

namespace
{

constexpr int kMaxFeaturesPerDocument = 200;
constexpr int kMaxContentChars = 1200;
constexpr int kMaxDescriptionChars = 300;

/// 参与建向量的 token：非停用词、至少 2 个字符、不是纯数字。
bool isUsableToken(const domain::TextToken &token, const domain::IStopWordFilter &stopWords)
{
    if (token.stopWord || stopWords.isStopWord(token.text))
        return false;
    if (token.text.size() < 2)
        return false;
    bool allDigits = true;
    for (const QChar ch : token.text)
    {
        if (!ch.isDigit())
        {
            allDigits = false;
            break;
        }
    }
    return !allDigits;
}

QString languageTag(domain::NlpLanguage language)
{
    switch (language)
    {
    case domain::NlpLanguage::Chinese: return QStringLiteral("zh");
    case domain::NlpLanguage::English: return QStringLiteral("en");
    case domain::NlpLanguage::Mixed:   return QStringLiteral("mixed");
    case domain::NlpLanguage::Unknown: break;
    }
    return QStringLiteral("unknown");
}

/// 按 tf 保留前 N 个特征（平局按词形，保证可复现）。
QHash<QString, int> topFeatures(const QHash<QString, int> &counts, int limit)
{
    if (counts.size() <= limit)
        return counts;

    QList<QPair<QString, int>> items;
    items.reserve(counts.size());
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        items.append({it.key(), it.value()});
    std::sort(items.begin(), items.end(),
              [](const QPair<QString, int> &a, const QPair<QString, int> &b) {
                  if (a.second != b.second)
                      return a.second > b.second;
                  return a.first < b.first;
              });
    items.resize(limit);

    QHash<QString, int> limited;
    limited.reserve(items.size());
    for (const auto &item : items)
        limited.insert(item.first, item.second);
    return limited;
}

} // namespace

KnowledgeVectorizer::KnowledgeVectorizer(const domain::ITokenizer &tokenizer,
                                         const domain::IStopWordFilter &stopWords)
    : m_tokenizer(tokenizer), m_stopWords(stopWords)
{
}

QString KnowledgeVectorizer::algorithmName()
{
    return QStringLiteral("b02-tfidf");
}

QString KnowledgeVectorizer::algorithmVersion()
{
    return QStringLiteral("b02-vec-v1");
}

QList<domain::DocumentVector> KnowledgeVectorizer::build(
    const QList<domain::KnowledgeNode> &nodes, QStringList *notes) const
{
    QList<domain::DocumentVector> vectors;
    vectors.reserve(nodes.size());

    // 第一趟：逐文档统计 tf（名称重复一次，提升名称权重）。
    QList<QHash<QString, int>> counts;
    counts.reserve(nodes.size());
    QList<QString> languages;
    languages.reserve(nodes.size());

    for (const domain::KnowledgeNode &node : nodes)
    {
        QString text = node.name;
        text += QLatin1Char(' ');
        text += node.name;
        if (!node.keywords.isEmpty())
        {
            text += QLatin1Char(' ');
            text += node.keywords.join(QLatin1Char(' '));
        }
        if (!node.description.isEmpty())
        {
            text += QLatin1Char(' ');
            text += node.description.left(kMaxDescriptionChars);
        }
        if (!node.content.isEmpty())
        {
            text += QLatin1Char(' ');
            text += node.content.left(kMaxContentChars);
        }

        QHash<QString, int> tf;
        int usable = 0;
        const QList<domain::TextToken> tokens = m_tokenizer.tokenize(text);
        for (const domain::TextToken &token : tokens)
        {
            if (!isUsableToken(token, m_stopWords))
                continue;
            tf[token.text] += 1;
            ++usable;
        }

        counts.append(topFeatures(tf, kMaxFeaturesPerDocument));
        languages.append(languageTag(LanguageDetector::detect(text)));
        vectors.append(domain::DocumentVector{});
        vectors.last().knowledgeId = node.id;
        vectors.last().language = languages.last();
        vectors.last().tokenCount = usable;
    }

    // 第二趟：文档频次与 idf。
    QHash<QString, int> documentFrequency;
    for (const QHash<QString, int> &tf : counts)
    {
        for (auto it = tf.cbegin(); it != tf.cend(); ++it)
            documentFrequency[it.key()] += 1;
    }
    const int documentCount = counts.size();

    int sparse = 0;
    for (int i = 0; i < counts.size(); ++i)
    {
        domain::DocumentVector &vec = vectors[i];
        const QHash<QString, int> &tf = counts.at(i);
        if (tf.size() < 3)
        {
            ++sparse;
            continue; // 空向量：有效特征不足
        }

        double squareSum = 0.0;
        for (auto it = tf.cbegin(); it != tf.cend(); ++it)
        {
            const int df = documentFrequency.value(it.key(), 0);
            const double idf = std::log(static_cast<double>(documentCount + 1)
                                        / static_cast<double>(df + 1)) + 1.0;
            const double weight = (1.0 + std::log(static_cast<double>(it.value()))) * idf;
            vec.weights.insert(it.key(), weight);
            squareSum += weight * weight;
        }
        const double norm = std::sqrt(squareSum);
        if (norm <= 0.0)
        {
            vec.weights.clear();
            ++sparse;
            continue;
        }
        // 真正做 L2 归一：weights 的范数恒为 1，余弦简化为点积。
        for (auto it = vec.weights.begin(); it != vec.weights.end(); ++it)
            it.value() /= norm;
        vec.norm = 1.0;
    }

    if (notes && sparse > 0)
    {
        notes->append(QStringLiteral("%1 个知识点的有效文本特征不足（< 3），未参与聚类")
                          .arg(sparse));
    }
    return vectors;
}

double KnowledgeVectorizer::cosine(const domain::DocumentVector &a,
                                   const domain::DocumentVector &b)
{
    return cosine(a.weights, a.norm, b.weights, b.norm);
}

double KnowledgeVectorizer::cosine(const QHash<QString, double> &a, double normA,
                                   const QHash<QString, double> &b, double normB)
{
    if (normA <= 0.0 || normB <= 0.0)
        return 0.0;

    // 遍历较小的一侧，避免长向量做无谓查找。
    const QHash<QString, double> &small = a.size() <= b.size() ? a : b;
    const QHash<QString, double> &large = a.size() <= b.size() ? b : a;
    double dot = 0.0;
    for (auto it = small.cbegin(); it != small.cend(); ++it)
    {
        const auto hit = large.constFind(it.key());
        if (hit != large.constEnd())
            dot += it.value() * hit.value();
    }
    if (dot <= 0.0)
        return 0.0;
    return std::min(1.0, dot / (normA * normB));
}

} // namespace infra
} // namespace kf
