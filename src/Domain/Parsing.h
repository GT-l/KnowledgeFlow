#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"

namespace kf
{
namespace domain
{

/**
 * @brief A06 清洗后的内容片段；偏移量指向原始 HTML 字符位置，用于来源定位。
 *
 * C02 追加的定位字段：
 *  - headingLevel：0 = 该段没有所属标题；1..6 = 标题层级（Markdown `#` 个数 / HTML h1–h6）；
 *  - sectionPath：从根标题到当前标题的完整路径，用 " > " 连接（无标题时为空）；
 *  - pageNo：0 = 该格式没有页码概念（TXT/Markdown/HTML）；>=1 为 PDF 页码（从 1 起）。
 *
 * 三者都只描述「这段文字在哪」，不参与任何算法判定；解析器拿不到就留 0/空，绝不编造。
 */
struct DocumentSegment
{
    int index = 0;
    QString heading;
    int headingLevel = 0;
    QString sectionPath;
    QString text;
    int startOffset = -1;
    int endOffset = -1;
    int pageNo = 0;
};

/**
 * @brief 已落库的片段（A07 需要片段 id 才能把术语证据回指到具体段落）。
 *
 * 偏移语义：
 *  - startOffset/endOffset：片段在**原始 HTML** 中的字符区间（A06 产出）；
 *    对本地导入的资料，指向 `resources.content`（解码/抽取后的正文）。
 *  - 片段内容内部的字符偏移用于 A07 的术语证据定位。
 *  - pageNo/headingLevel/sectionPath 语义同 DocumentSegment，用于「证据在第几页第几节」。
 */
struct StoredSegment
{
    qint64 id = 0;
    qint64 resourceId = 0;
    int index = 0;
    QString heading;
    int headingLevel = 0;
    QString sectionPath;
    QString text;
    int startOffset = -1;
    int endOffset = -1;
    int pageNo = 0;
};

struct CleanDocument
{
    qint64 resourceId = 0;
    QString title;
    QString language;
    QString fullText;
    QString contentHash;
    QList<DocumentSegment> segments;
};

/**
 * @brief HTML 正文解析器接口（A06）。
 *
 * 输出必须是「已清洗内容」，不得把脚本/导航/空内容伪装成正文。
 */
class IDocumentParser
{
public:
    virtual ~IDocumentParser() = default;
    virtual QString name() const = 0;
    virtual AppError parse(const QString &html, CleanDocument *out) const = 0;
};

} // namespace domain
} // namespace kf
