#pragma once

#include <QHash>
#include <QString>

#include "Domain/Nlp.h"

namespace kf
{
namespace infra
{

/**
 * @brief A07 中英文停用词表（零第三方依赖，内置词表）。
 *
 * 约定：
 *  - 中文按「词」过滤（含单字虚词与多字功能词）。
 *  - 英文大小写不敏感。
 *  - 停用词只影响**术语候选**，不会从分词输出中抹除——
 *    分词结果保留 stopWord 标记，便于解释与调试。
 */
class StopWordList : public domain::IStopWordFilter
{
public:
    StopWordList();

    bool isStopWord(const QString &token) const override;

    int size() const;
    const QStringList &words() const;

private:
    QHash<QString, bool> m_words;
    QStringList m_wordList;
};

} // namespace infra
} // namespace kf
