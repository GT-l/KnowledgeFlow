#include "TermCorpusBuilder.h"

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

/// 组合词窗口：(文档序号, 起始 token, 结束 token, 拼接文本)
struct CompoundWindow
{
    int documentIndex = 0;
    int firstToken = 0;
    int lastToken = 0;
    QString text;
};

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
        QList<CompoundWindow> windows;
        QHash<QString, int> windowCount;
        QHash<QString, QSet<int>> windowDocuments;

        for (int docIndex = 0; docIndex < documents.size(); ++docIndex)
        {
            const QList<domain::TextToken> &tokens = documents.at(docIndex).tokens;
            for (int i = 0; i < tokens.size(); ++i)
            {
                if (!isChineseToken(tokens.at(i)) || tokens.at(i).stopWord)
                    continue;
                QString text;
                int charCount = 0;
                for (int j = i; j < tokens.size() && j < i + options.maxCompoundLength; ++j)
                {
                    const domain::TextToken &token = tokens.at(j);
                    if (!isChineseToken(token) || token.stopWord)
                        break;
                    text.append(token.text);
                    charCount += token.charCount;
                    if (charCount > options.maxCompoundChars)
                        break;
                    if (j == i)
                        continue; // 窗口至少两个 token
                    if (charCount < options.minTermLength)
                        continue;

                    CompoundWindow window;
                    window.documentIndex = docIndex;
                    window.firstToken = i;
                    window.lastToken = j;
                    window.text = text;
                    windows.append(window);
                    windowCount[text] += 1;
                    windowDocuments[text].insert(docIndex);
                }
            }
        }

        for (const CompoundWindow &window : windows)
        {
            const QString &text = window.text;
            const int count = windowCount.value(text);
            if (count < options.minCompoundCount)
                continue;
            if (windowDocuments.value(text).size() < options.minCompoundDocs)
                continue;
            if (stopWords && stopWords->isStopWord(text))
                continue;

            const QList<domain::TextToken> &tokens =
                documents.at(window.documentIndex).tokens;

            bool hasSingleCharacterToken = false;
            for (int k = window.firstToken; k <= window.lastToken; ++k)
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
            if (window.firstToken > 0)
            {
                const domain::TextToken &left = tokens.at(window.firstToken - 1);
                if (isChineseToken(left) && !left.stopWord)
                {
                    const QString extendedText = left.text + text;
                    if (windowCount.value(extendedText) == count)
                        extended = true;
                }
            }
            if (!extended && window.lastToken + 1 < tokens.size())
            {
                const domain::TextToken &right = tokens.at(window.lastToken + 1);
                if (isChineseToken(right) && !right.stopWord)
                {
                    const QString extendedText = text + right.text;
                    if (windowCount.value(extendedText) == count)
                        extended = true;
                }
            }
            if (extended)
                continue;

            const domain::TextToken &first = tokens.at(window.firstToken);
            const domain::TextToken &last = tokens.at(window.lastToken);
            domain::TermSpan span;
            span.term = text;
            span.start = first.start;
            span.length = last.start + last.length - first.start;
            span.compound = true;

            bool duplicate = false;
            for (const domain::TermSpan &existing : stats.documentSpans.at(window.documentIndex))
            {
                if (existing.term == span.term && existing.start == span.start
                    && existing.length == span.length)
                {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate)
                continue;

            stats.documentTermCounts[window.documentIndex][text] += 1;
            stats.documentSpans[window.documentIndex].append(span);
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
