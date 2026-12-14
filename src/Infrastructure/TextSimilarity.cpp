#include "TextSimilarity.h"

#include <QSet>
#include <QStringList>

#include "Infrastructure/TermNormalizer.h"

namespace kf
{
namespace infra
{

namespace
{

/// FIX-02 F-07：两侧符号记号不一致时的相似度折减系数。
/// 取 0.5 的理由：记号（C++ / C# / .NET）是术语身份的一部分，
/// 记号不同即不是同一个术语；折减后必然低于默认阈值 0.72（DedupOptions::suggestThreshold）。
constexpr double kSymbolMismatchFactor = 0.5;

QSet<QString> charBigrams(const QString &text)
{
    QSet<QString> grams;
    const QString compact = text;
    if (compact.isEmpty())
        return grams;
    if (compact.size() == 1)
    {
        grams.insert(compact);
        return grams;
    }
    for (int i = 0; i < compact.size() - 1; ++i)
        grams.insert(compact.mid(i, 2));
    return grams;
}

double dice(const QSet<QString> &a, const QSet<QString> &b)
{
    if (a.isEmpty() || b.isEmpty())
        return 0.0;
    int shared = 0;
    for (const QString &item : a)
        if (b.contains(item))
            ++shared;
    return static_cast<double>(2 * shared) / static_cast<double>(a.size() + b.size());
}

double jaccard(const QStringList &a, const QStringList &b)
{
    if (a.isEmpty() || b.isEmpty())
        return 0.0;
    QSet<QString> setA;
    QSet<QString> setB;
    for (const QString &item : a)
        setA.insert(item);
    for (const QString &item : b)
        setB.insert(item);
    int shared = 0;
    for (const QString &item : setA)
        if (setB.contains(item))
            ++shared;
    const int total = setA.size() + setB.size() - shared;
    return total > 0 ? static_cast<double>(shared) / static_cast<double>(total) : 0.0;
}

} // namespace

QString TextSimilarity::version()
{
    return QStringLiteral("b01-sim-v2");
}

domain::SimilarityResult TextSimilarity::score(const QString &left, const QString &right,
                                               bool aliasesEnabled)
{
    domain::SimilarityResult result;
    const domain::NormalizedTerm normLeft = TermNormalizer::normalize(left, aliasesEnabled);
    const domain::NormalizedTerm normRight = TermNormalizer::normalize(right, aliasesEnabled);
    if (normLeft.normalized.isEmpty() || normRight.normalized.isEmpty())
    {
        result.reason = QStringLiteral("empty-input");
        return result;
    }
    if (normLeft.normalized == normRight.normalized)
    {
        result.score = 1.0;
        result.reason = (normLeft.aliasApplied || normRight.aliasApplied)
                            ? QStringLiteral("alias-exact") : QStringLiteral("normalized-exact");
        return result;
    }

    // 二元组比较去掉空格，避免中文长词与英文多词因分词方式不同而失真。
    QString compactLeft = normLeft.normalized;
    QString compactRight = normRight.normalized;
    compactLeft.remove(QLatin1Char(' '));
    compactRight.remove(QLatin1Char(' '));
    const double grams = dice(charBigrams(compactLeft), charBigrams(compactRight));
    const double tokensScore = jaccard(TermNormalizer::tokens(normLeft.normalized),
                                       TermNormalizer::tokens(normRight.normalized));

    if (grams >= tokensScore)
    {
        result.score = grams;
        result.reason = QStringLiteral("char-bigram-dice");
    }
    else
    {
        result.score = tokensScore;
        result.reason = QStringLiteral("token-jaccard");
    }

    // FIX-02 F-07：带符号的技术记号（C++ / C# / .NET / A+B）是术语身份的一部分。
    // 两侧记号集合不一致（如 C++ 与 C、C# 与 C、.NET 与 NET）说明指向不同技术实体，
    // 相似度按系数折减，使其低于默认阈值 0.72，
    // 不再生成满分「可能重复」建议，诱导用户合并语义不同的知识点。
    if (TermNormalizer::symbolSignature(normLeft.normalized)
        != TermNormalizer::symbolSignature(normRight.normalized))
    {
        result.score *= kSymbolMismatchFactor;
        result.reason = QStringLiteral("symbol-mismatch");
    }
    return result;
}

double TextSimilarity::scoreValue(const QString &left, const QString &right, bool aliasesEnabled)
{
    return score(left, right, aliasesEnabled).score;
}

} // namespace infra
} // namespace kf
