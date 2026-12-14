#include "TermCorpusBuilder.h"

#include <QHash>
#include <QSet>

#include <algorithm>

namespace kf
{
namespace infra
{

namespace
{

bool isChineseToken(const domain::TextToken &token)
{
    return token.language == domain::NlpLanguage::Chinese;
}

bool isLatinToken(const domain::TextToken &token)
{
    return token.language == domain::NlpLanguage::English;
}

bool isNumeric(const QString &text)
{
    for (const QChar ch : text)
    {
        if (!ch.isDigit())
            return false;
    }
    return !text.isEmpty();
}

/// FIX-05 F-35：判断 tokens[first..last] 是否能拼成一个合法组合词窗口。
/// 与原实现的内联判定等价（任一 token 非中文/停用词、或字符数越界 → 不再扩展）。
bool compoundWindowText(const QList<domain::TextToken> &tokens, int first, int last,
                        const domain::TermExtractionOptions &options,
                        QString *text, int *charCount)
{
    QString combined;
    int chars = 0;
    for (int k = first; k <= last; ++k)
    {
        const domain::TextToken &token = tokens.at(k);
        if (!isChineseToken(token) || token.stopWord)
            return false;
        combined.append(token.text);
        chars += token.charCount;
        if (chars > options.maxCompoundChars)
            return false;
    }
    if (chars < options.minTermLength || combined.isEmpty())
        return false;
    if (text)
        *text = combined;
    if (charCount)
        *charCount = chars;
    return true;
}

} // namespace

domain::TermStatistics TermCorpusBuilder::build(
    const QList<domain::TermDocument> &documents,
    const domain::TermExtractionOptions &options,
    const domain::IStopWordFilter *stopWords)
{
    domain::TermStatistics stats;
    stats.documentCount = documents.size();
    stats.documentTermCounts.reserve(documents.size());
    stats.documentSpans.reserve(documents.size());

    // ---- 第 1 步：词级候选术语 ----
    for (const domain::TermDocument &document : documents)
    {
        QHash<QString, int> counts;
        QList<domain::TermSpan> spans;

        for (const domain::TextToken &token : document.tokens)
        {
            if (token.stopWord || token.text.isEmpty())
                continue;
            if (isNumeric(token.text))
                continue;

            bool keep = false;
            if (isChineseToken(token))
                keep = token.charCount >= options.minTermLength;
            else if (isLatinToken(token))
                keep = token.charCount >= 2;
            if (!keep)
                continue;
            if (token.charCount > options.maxTermLength)
                continue;

            counts[token.text] += 1;
            domain::TermSpan span;
            span.term = token.text;
            span.start = token.start;
            span.length = token.length;
            span.compound = false;
            spans.append(span);
        }

        stats.documentTermCounts.append(counts);
        stats.documentSpans.append(spans);
    }

    // ---- 第 2 步：组合词发现 ----
    // 目的：兜住词典未覆盖的领域术语（例如「光量子纠缠」这类词典里没有的词）。
    // 规则（全部确定性）：
    //  (a) 窗口由连续的中文 token 组成，长度 2..maxCompoundLength 个 token，
    //      字符数不超过 maxCompoundChars；
    //  (b) 窗口内所有 token 都不是停用词；
    //  (c) 窗口至少包含一个**单字 token**——否则它只是词典词的普通短语，不算新词；
    //  (d) 语料出现次数 ≥ minCompoundCount，且分布在 ≥ minCompoundDocs 篇文档；
    //  (e) 极大性：若紧邻的更长窗口出现次数相同，说明本词只是长词的片段，丢弃；
    //  (f) 不是停用词。
    if (options.discoverCompounds && options.maxCompoundLength >= 2)
    {
        // FIX-05 F-35：改两趟扫描——
        //  第 1 趟只累计 windowCount / windowDocuments 两个哈希（**不驻留窗口对象**，
        //  旧实现把每个窗口都塞进 QList，内存与文档规模线性相乘）；
        //  第 2 趟按同一顺序重建窗口，只为通过门槛的候选生成 span。
        QHash<QString, int> windowCount;
        QHash<QString, QSet<int>> windowDocuments;

        for (int docIndex = 0; docIndex < documents.size(); ++docIndex)
        {
            const QList<domain::TextToken> &tokens = documents.at(docIndex).tokens;
            for (int i = 0; i < tokens.size(); ++i)
            {
                if (!isChineseToken(tokens.at(i)) || tokens.at(i).stopWord)
                    continue;
                for (int j = i + 1;
                     j < tokens.size() && j < i + options.maxCompoundLength; ++j)
                {
                    QString text;
                    if (!compoundWindowText(tokens, i, j, options, &text, nullptr))
                        break; // 与旧实现一致：窗口一旦越界/遇到非中文即停止扩展
                    windowCount[text] += 1;
                    windowDocuments[text].insert(docIndex);
                }
            }
        }

        for (int docIndex = 0; docIndex < documents.size(); ++docIndex)
        {
            const QList<domain::TextToken> &tokens = documents.at(docIndex).tokens;
            // 去重集合预置本已存在的词级 span，避免与词级发现重复（O(1) 查重）。
            QSet<QString> spanKeys;
            for (const domain::TermSpan &existing : stats.documentSpans.at(docIndex))
            {
                spanKeys.insert(QStringLiteral("%1@%2@%3")
                                    .arg(existing.term)
                                    .arg(existing.start)
                                    .arg(existing.length));
            }

            for (int i = 0; i < tokens.size(); ++i)
            {
                if (!isChineseToken(tokens.at(i)) || tokens.at(i).stopWord)
                    continue;
                for (int j = i + 1;
                     j < tokens.size() && j < i + options.maxCompoundLength; ++j)
                {
                    QString text;
                    if (!compoundWindowText(tokens, i, j, options, &text, nullptr))
                        break;

                    const int count = windowCount.value(text);
                    if (count < options.minCompoundCount)
                        continue;
                    if (windowDocuments.value(text).size() < options.minCompoundDocs)
                        continue;
                    if (stopWords && stopWords->isStopWord(text))
                        continue;

                    bool hasSingleCharacterToken = false;
                    for (int k = i; k <= j; ++k)
                    {
                        if (tokens.at(k).charCount == 1)
                        {
                            hasSingleCharacterToken = true;
                            break;
                        }
                    }
                    if (!hasSingleCharacterToken)
                        continue; // 全部由词典词拼成：属于普通短语，不是新术语

                    // 极大性检查：紧邻的更长窗口若次数相同，则本词只是它的片段
                    bool extended = false;
                    if (i > 0)
                    {
                        const domain::TextToken &left = tokens.at(i - 1);
                        if (isChineseToken(left) && !left.stopWord)
                        {
                            if (windowCount.value(left.text + text) == count)
                                extended = true;
                        }
                    }
                    if (!extended && j + 1 < tokens.size())
                    {
                        const domain::TextToken &right = tokens.at(j + 1);
                        if (isChineseToken(right) && !right.stopWord)
                        {
                            if (windowCount.value(text + right.text) == count)
                                extended = true;
                        }
                    }
                    if (extended)
                        continue;

                    const domain::TextToken &first = tokens.at(i);
                    const domain::TextToken &last = tokens.at(j);
                    domain::TermSpan span;
                    span.term = text;
                    span.start = first.start;
                    span.length = last.start + last.length - first.start;
                    span.compound = true;

                    const QString key = QStringLiteral("%1@%2@%3")
                                            .arg(span.term)
                                            .arg(span.start)
                                            .arg(span.length);
                    if (spanKeys.contains(key))
                        continue;
                    spanKeys.insert(key);

                    stats.documentTermCounts[docIndex][text] += 1;
                    stats.documentSpans[docIndex].append(span);
                }
            }
        }
    }

    // ---- 第 3 步：汇总 tf / df ----
    for (int docIndex = 0; docIndex < stats.documentTermCounts.size(); ++docIndex)
    {
        const QHash<QString, int> &counts = stats.documentTermCounts.at(docIndex);
        for (auto it = counts.constBegin(); it != counts.constEnd(); ++it)
        {
            stats.termFrequency[it.key()] += it.value();
            stats.documentFrequency[it.key()] += 1;
        }
    }

    // 跨度按起点排序，保证 TextRank 窗口与证据顺序稳定
    for (QList<domain::TermSpan> &spans : stats.documentSpans)
    {
        std::sort(spans.begin(), spans.end(),
                  [](const domain::TermSpan &a, const domain::TermSpan &b) {
                      if (a.start != b.start)
                          return a.start < b.start;
                      if (a.length != b.length)
                          return a.length < b.length;
                      return a.term < b.term;
                  });
    }

    return stats;
}

} // namespace infra
} // namespace kf
