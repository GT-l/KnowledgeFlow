#include "RuleTokenizer.h"

#include <algorithm>

#include "Infrastructure/ChineseLexicon.h"
#include "Infrastructure/LanguageDetector.h"

namespace kf
{
namespace infra
{

namespace
{

/// 全角 ASCII（U+FF01..U+FF5E）折叠为半角；逐字符一一对应，不改变长度。
QChar foldFullWidth(QChar ch)
{
    const ushort u = ch.unicode();
    if (u >= 0xFF01 && u <= 0xFF5E)
        return QChar(static_cast<ushort>(u - 0xFEE0));
    if (u == 0x3000)
        return QChar(static_cast<ushort>(' '));
    return ch;
}

bool isLatinWordChar(QChar ch)
{
    return ch.isLetter() || ch.isDigit() || ch == QLatin1Char('_');
}

} // namespace

RuleTokenizer::RuleTokenizer(const StopWordList &stopWords)
    : m_stopWords(stopWords)
{
}

QString RuleTokenizer::name() const
{
    return QStringLiteral("rule-tokenizer");
}

QString RuleTokenizer::version() const
{
    return QStringLiteral("1.0.0");
}

QList<domain::TextToken> RuleTokenizer::tokenize(const QString &text) const
{
    QList<domain::TextToken> tokens;
    const int n = text.size();
    int i = 0;

    while (i < n)
    {
        const QChar ch = text.at(i);

        if (ch.isSpace())
        {
            ++i;
            continue;
        }

        if (LanguageDetector::isCjkChar(ch))
        {
            const int start = i;
            while (i < n && LanguageDetector::isCjkChar(text.at(i)))
                ++i;
            segmentChinese(text.mid(start, i - start), start, &tokens);
            continue;
        }

        if (ch.isLetter())
        {
            int j = i;
            while (j < n && isLatinWordChar(text.at(j)))
                ++j;
            // 技术记号：std::vector / example.com / C++ / C#
            for (;;)
            {
                if (j + 1 < n && text.at(j) == QLatin1Char(':')
                    && text.at(j + 1) == QLatin1Char(':')
                    && j + 2 < n && text.at(j + 2).isLetter())
                {
                    j += 3;
                    while (j < n && isLatinWordChar(text.at(j)))
                        ++j;
                    continue;
                }
                if (j + 1 < n && text.at(j) == QLatin1Char('.')
                    && text.at(j + 1).isLetter())
                {
                    ++j;
                    while (j < n && isLatinWordChar(text.at(j)))
                        ++j;
                    continue;
                }
                if (j + 1 < n && text.at(j) == QLatin1Char('+')
                    && text.at(j + 1) == QLatin1Char('+'))
                {
                    j += 2;
                    continue;
                }
                if (j < n && text.at(j) == QLatin1Char('#'))
                {
                    ++j;
                    continue;
                }
                break;
            }
            const QString surface = text.mid(i, j - i);
            QString folded;
            folded.reserve(surface.size());
            for (const QChar c : surface)
                folded.append(foldFullWidth(c));

            domain::TextToken token;
            token.text = folded.toLower();
            token.surface = surface;
            token.start = i;
            token.length = j - i;
            token.charCount = token.text.size();
            token.language = domain::NlpLanguage::English;
            token.stopWord = m_stopWords.isStopWord(token.text);
            tokens.append(token);
            i = j;
            continue;
        }

        if (ch.isDigit())
        {
            const int start = i;
            while (i < n && (text.at(i).isDigit() || text.at(i) == QLatin1Char('.')))
                ++i;
            domain::TextToken token;
            token.text = text.mid(start, i - start);
            token.surface = token.text;
            token.start = start;
            token.length = i - start;
            token.charCount = token.text.size();
            token.language = domain::NlpLanguage::Unknown;
            token.stopWord = true; // 纯数字不作为术语候选
            tokens.append(token);
            continue;
        }

        ++i;
    }

    return tokens;
}

QStringList RuleTokenizer::forwardMatch(const QString &run) const
{
    const ChineseLexicon &lexicon = ChineseLexicon::instance();
    const int maxLen = qMin(lexicon.maxWordLength(), 6);

    QStringList words;
    int i = 0;
    while (i < run.size())
    {
        int matched = 0;
        const int limit = qMin(maxLen, run.size() - i);
        for (int len = limit; len >= 2; --len)
        {
            if (lexicon.contains(run.mid(i, len)))
            {
                matched = len;
                break;
            }
        }
        if (matched == 0)
            matched = 1; // 词典未覆盖：退化为单字，交给语料层组合词发现兜底
        words.append(run.mid(i, matched));
        i += matched;
    }
    return words;
}

QStringList RuleTokenizer::backwardMatch(const QString &run) const
{
    const ChineseLexicon &lexicon = ChineseLexicon::instance();
    const int maxLen = qMin(lexicon.maxWordLength(), 6);

    QStringList words;
    int end = run.size();
    while (end > 0)
    {
        int matched = 0;
        const int limit = qMin(maxLen, end);
        for (int len = limit; len >= 2; --len)
        {
            if (lexicon.contains(run.mid(end - len, len)))
            {
                matched = len;
                break;
            }
        }
        if (matched == 0)
            matched = 1;
        words.prepend(run.mid(end - matched, matched));
        end -= matched;
    }
    return words;
}

void RuleTokenizer::segmentChinese(const QString &run, int runStart,
                                   QList<domain::TextToken> *tokens) const
{
    if (run.isEmpty())
        return;

    const QStringList forward = forwardMatch(run);
    const QStringList backward = backwardMatch(run);
    // 经典双向规则：词数少者胜；词数相同取正向结果。
    const QStringList chosen = (backward.size() < forward.size()) ? backward : forward;

    int pos = 0;
    for (const QString &word : chosen)
    {
        if (word.isEmpty())
            continue;
        const int idx = run.indexOf(word, pos);
        const int start = (idx < 0) ? pos : idx;
        domain::TextToken token;
        token.text = word;
        token.surface = word;
        token.start = runStart + start;
        token.length = word.size();
        token.charCount = word.size();
        token.language = domain::NlpLanguage::Chinese;
        token.stopWord = m_stopWords.isStopWord(word);
        tokens->append(token);
        pos = start + word.size();
    }
}

} // namespace infra
} // namespace kf
