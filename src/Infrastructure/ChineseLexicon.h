#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

namespace kf
{
namespace infra
{

/**
 * @brief A07 内置中文词典（零第三方依赖）。
 *
 * 用途：给无词典的规则分词器提供「最大匹配」的基础词条，
 * 使中文分词结果可复现、可解释（选型依据见 docs/decisions/0005-中文分词选型.md）。
 *
 * 说明：
 *  - 本词典是**工程辅助词表**，不是通用语言学词典，覆盖通用书面语与常见技术词汇。
 *  - 词典之外的领域术语由「组合词发现」（TermCorpusBuilder）在语料层兜底，
 *    因此词典缺失不会导致领域概念完全丢失。
 */
class ChineseLexicon
{
public:
    static const ChineseLexicon &instance();

    bool contains(const QString &word) const;
    /// 词典中最长词条的字符数（用于最大匹配的长度上限）。
    int maxWordLength() const;
    int size() const;
    const QStringList &words() const;

private:
    ChineseLexicon();

    QHash<QString, bool> m_words;
    QStringList m_wordList;
    int m_maxWordLength = 1;
};

} // namespace infra
} // namespace kf
