#include "StopWordList.h"

#include <QRegularExpression>

#include <algorithm>

namespace kf
{
namespace infra
{

namespace
{

const char *const kStopWordsData = R"STOP(
的 了 是 在 和 与 或 也 就 都 而 及 其 中 对 为 以 于 这 那 我 你 他 她 它 们 不 没 有 会 能 可 要 说 被 把 让 给 从 到 向 用 做 来 去 上 下 里 外 个 些 种 样 时 年 月 日 天 前 后 大 小 多 少 高 低 长 短 新 旧 好 坏 一 二 三 四 五 六 七 八 九 十 各 每 该 本 第 之 且 但 却 只 更 最 很 太 已 未 别 再 又 并 则 即 者 所 因 故 如 若 呢 吗 吧 啊 呀 哦 嗯 哈 等 般 似 另
因为 所以 但是 而且 如果 虽然 由于 对于 关于 通过 进行 可以 需要 应该 可能 已经 正在 主要 重要 基本 各种 不同 相同 一些 这些 那些 什么 怎么 因此 然后 不过 并且 或者 而言 来说 一个 一种 一般 我们 他们 它们 你们 自己 没有 不是 就是 还有 以及 等等 之后 之前 之间 以上 以下 左右 例如 比如 根据 按照 随着 作为 成为 称为 一样 一直 一定 十分 非常 比较 特别 尤其 实际上 事实上 通常 往往 有时 偶尔 经常 从来 曾经 或许 也许 大概 差不多 几乎 完全 整个 所有 全部 每个 各个 许多 很多 不少 大量 少量 部分 其他 此外 另外 首先 其次 最后 再次 总之 因而 于是 从而 进而 甚至 越来越 相当 有点 稍微 略微 极端 进一步 也就是说 换句话说 也就是说
a an the and or but if then else of in on at to for from by with without within into onto over under again further once here there when where why how all any both each few more most other some such no nor not only own same so than too very can will just should now is are was were be been being have has had having do does did doing i me my myself we our ours ourselves you your yours he him his she her hers it its they them their theirs what which who whom this that these those as because until while about against between through during before after above below up down out off s t don didn doesn isn aren wasn weren won wouldn couldn shouldn must let also may might must upon whether either neither via etc eg ie
)STOP";

} // namespace

StopWordList::StopWordList()
{
    const QStringList raw = QString::fromUtf8(kStopWordsData)
                                .split(QRegularExpression(QStringLiteral(R"([\s]+)")),
                                      Qt::SkipEmptyParts);
    m_wordList.reserve(raw.size());
    for (const QString &word : raw)
    {
        const QString normalized = word.toLower();
        if (normalized.isEmpty() || m_words.contains(normalized))
            continue;
        m_words.insert(normalized, true);
        m_wordList.append(normalized);
    }
    std::sort(m_wordList.begin(), m_wordList.end());
}

bool StopWordList::isStopWord(const QString &token) const
{
    if (token.isEmpty())
        return true;
    return m_words.contains(token.toLower());
}

int StopWordList::size() const
{
    return m_wordList.size();
}

const QStringList &StopWordList::words() const
{
    return m_wordList;
}

} // namespace infra
} // namespace kf
