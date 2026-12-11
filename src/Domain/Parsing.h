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
 */
struct DocumentSegment
{
    int index = 0;
    QString heading;
    QString text;
    int startOffset = -1;
    int endOffset = -1;
};

/**
 * @brief 已落库的片段（A07 需要片段 id 才能把术语证据回指到具体段落）。
 *
 * 偏移语义：
 *  - startOffset/endOffset：片段在**原始 HTML** 中的字符区间（A06 产出）。
 *  - 片段内容内部的字符偏移用于 A07 的术语证据定位。
 */
struct StoredSegment
{
    qint64 id = 0;
    qint64 resourceId = 0;
    int index = 0;
    QString heading;
    QString text;
    int startOffset = -1;
    int endOffset = -1;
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
