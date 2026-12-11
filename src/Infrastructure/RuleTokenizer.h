#pragma once

#include <QList>
#include <QString>

#include "Domain/Nlp.h"
#include "Infrastructure/StopWordList.h"

namespace kf
{
namespace infra
{

/**
 * @brief A07 规则分词器（零第三方依赖、完全可复现）。
 *
 * 算法：
 *  - 中文：内置词典 + **双向最大匹配**（正向/反向各切一次，
 *    取词数较少者；词数相同时取正向结果）。
 *  - 英文/数字：字母数字扫描器，保留 std::vector、C++、C#、example.com
 *    这类技术记号，全角字母折叠为半角。
 *  - 标点与空白是分隔符，不产出 token。
 *
 * 偏移保证：token 的 start/length 直接对应**原始字符串**的位置
 * （不做会改变长度的 Unicode 归一化，全角折叠在词形层面完成）。
 *
 * 局限（文档见 docs/ALGO_NLP_TERM_EXTRACTION_V1.md）：
 *  - 无词典的领域新词会被切碎，由语料层的「组合词发现」兜底。
 *  - 不做语义消歧，同形异义词无法区分。
 */
class RuleTokenizer : public domain::ITokenizer
{
public:
    explicit RuleTokenizer(const StopWordList &stopWords);

    QList<domain::TextToken> tokenize(const QString &text) const override;
    QString name() const override;
    QString version() const override;

private:
    void segmentChinese(const QString &run, int runStart,
                        QList<domain::TextToken> *tokens) const;
    QStringList forwardMatch(const QString &run) const;
    QStringList backwardMatch(const QString &run) const;

    const StopWordList &m_stopWords;
};

} // namespace infra
} // namespace kf
