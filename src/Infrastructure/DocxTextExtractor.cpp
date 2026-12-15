#include "Infrastructure/DocxTextExtractor.h"

#include <QXmlStreamReader>

namespace kf
{
namespace infra
{

namespace
{

/// 把段落样式名映射为标题层级 1..6；非标题返回 0。
/// 兼容英文 Heading1..6、中文「标题 1..6」、以及带空格的变体。
int headingLevelOf(const QString &style)
{
    const QString s = style.trimmed();
    auto digitOfPrefix = [](const QString &text, const QString &prefix) -> int {
        if (!text.startsWith(prefix, Qt::CaseInsensitive))
            return 0;
        const QString rest = text.mid(prefix.size()).trimmed();
        if (rest.isEmpty() || rest.size() > 1)
            return 0;
        const int level = rest.at(0).digitValue();
        return level >= 1 && level <= 6 ? level : 0;
    };
    if (int level = digitOfPrefix(s, QStringLiteral("Heading")); level)
        return level;
    if (int level = digitOfPrefix(s, QStringLiteral("heading ")); level)
        return level;
    if (int level = digitOfPrefix(s, QStringLiteral("标题")); level)
        return level;
    if (int level = digitOfPrefix(s, QStringLiteral("标题 ")); level)
        return level;
    return 0;
}

/// 解析 document.xml：输出段落文本流与标题锚点。
domain::AppError parseDocumentXml(const QByteArray &xml, MarkupExtractResult *out)
{
    QXmlStreamReader reader(xml);
    int paragraphLevel = 0; // 当前 w:p 解析到的标题层级（pStyle 或 outlineLvl）
    bool inParagraph = false;
    bool inText = false;
    QString textBuffer;
    int skippedImages = 0;
    int skippedTables = 0;

    const auto appendParagraph = [&](const QString &paragraphText) {
        const QString trimmed = paragraphText.trimmed();
        if (trimmed.isEmpty())
            return;
        const int startOffset = out->text.isEmpty() ? 0 : out->text.size() + 2;
        if (!out->text.isEmpty())
            out->text.append(QStringLiteral("\n\n"));
        out->text.append(trimmed);
        if (paragraphLevel > 0)
        {
            MarkupAnchor anchor;
            anchor.offset = startOffset;
            anchor.level = paragraphLevel;
            anchor.title = trimmed;
            out->anchors.append(anchor);
        }
    };

    while (!reader.atEnd())
    {
        reader.readNext();
        if (reader.isStartElement())
        {
            const QStringView name = reader.name();
            if (name == QStringLiteral("p"))
            {
                inParagraph = true;
                paragraphLevel = 0;
                textBuffer.clear();
            }
            else if (inParagraph && name == QStringLiteral("pStyle"))
            {
                const int level = headingLevelOf(reader.attributes()
                                                     .value(QStringLiteral("w:val")).toString());
                if (level > 0)
                    paragraphLevel = level;
            }
            else if (inParagraph && name == QStringLiteral("outlineLvl"))
            {
                const int level = reader.attributes()
                                      .value(QStringLiteral("w:val")).toString().toInt();
                // outlineLvl 是 0 基（0 = 一级标题），转成 1..6。
                if (level >= 0 && level <= 5 && paragraphLevel == 0)
                    paragraphLevel = level + 1;
            }
            else if (inParagraph && name == QStringLiteral("t"))
            {
                inText = true;
            }
            else if (inParagraph && (name == QStringLiteral("drawing")
                                     || name == QStringLiteral("pict")))
            {
                ++skippedImages;
            }
            else if (!inParagraph && name == QStringLiteral("tbl"))
            {
                ++skippedTables;
            }
        }
        else if (reader.isCharacters() && inText)
        {
            textBuffer.append(reader.text());
        }
        else if (reader.isEndElement())
        {
            const QStringView name = reader.name();
            if (name == QStringLiteral("t"))
                inText = false;
            else if (name == QStringLiteral("p"))
            {
                appendParagraph(textBuffer);
                inParagraph = false;
                paragraphLevel = 0;
                textBuffer.clear();
            }
        }
    }

    if (reader.hasError())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("document.xml 解析失败：%1")
                                    .arg(reader.errorString()));
    }

    out->skippedImages = skippedImages;
    out->skippedTables = skippedTables;
    if (out->text.trimmed().isEmpty())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("DOCX 主文档没有可抽取的文本（可能是扫描件或空文档）"));
    }
    return domain::AppError::ok();
}

} // namespace

domain::AppError DocxTextExtractor::extract(const QByteArray &zipBytes,
                                            MarkupExtractResult *out,
                                            ZipArchive::Failure *outFailure)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("DocxTextExtractor::extract: out is null"));
    *out = MarkupExtractResult();

    ZipArchive archive;
    const domain::AppError opened = ZipArchive::open(zipBytes, &archive);
    if (outFailure)
        *outFailure = archive.failure();
    if (!opened.isOk())
        return opened;

    QByteArray documentXml;
    const domain::AppError read = archive.readFile(QStringLiteral("word/document.xml"),
                                                   &documentXml);
    if (outFailure)
        *outFailure = archive.failure();
    if (!read.isOk())
        return read;

    return parseDocumentXml(documentXml, out);
}

} // namespace infra
} // namespace kf
