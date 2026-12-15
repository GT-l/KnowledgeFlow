#include "Infrastructure/EpubTextExtractor.h"

#include <QFileInfo>
#include <QXmlStreamReader>

namespace kf
{
namespace infra
{

namespace
{

/// 解析 container.xml，取 <rootfile full-path="...">。
QString rootOpfPath(const QByteArray &xml)
{
    QXmlStreamReader reader(xml);
    while (!reader.atEnd())
    {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == QStringLiteral("rootfile"))
        {
            const QString path = reader.attributes()
                                     .value(QStringLiteral("full-path")).toString();
            if (!path.isEmpty())
                return path;
        }
    }
    return QString();
}

struct SpineDoc
{
    QString href;
};

/// 解析 OPF：manifest 建立 id→href，spine 按 itemref 顺序产出文档路径。
QList<SpineDoc> readSpine(const QByteArray &opfBytes, const QString &opfPath)
{
    QXmlStreamReader reader(opfBytes);
    QHash<QString, QString> manifest; // id → href
    QStringList order;                // spine 的 idref 顺序

    bool inManifest = false;
    bool inSpine = false;
    while (!reader.atEnd())
    {
        reader.readNext();
        if (reader.isStartElement())
        {
            const QStringView name = reader.name();
            if (name == QStringLiteral("manifest"))
                inManifest = true;
            else if (name == QStringLiteral("spine"))
                inSpine = true;
            else if (inManifest && name == QStringLiteral("item"))
            {
                const QString id = reader.attributes().value(QStringLiteral("id")).toString();
                const QString href = reader.attributes().value(QStringLiteral("href")).toString();
                if (!id.isEmpty() && !href.isEmpty())
                    manifest.insert(id, href);
            }
            else if (inSpine && name == QStringLiteral("itemref"))
            {
                const QString idref = reader.attributes().value(QStringLiteral("idref")).toString();
                if (!idref.isEmpty())
                    order.append(idref);
            }
        }
        else if (reader.isEndElement())
        {
            if (reader.name() == QStringLiteral("manifest"))
                inManifest = false;
            else if (reader.name() == QStringLiteral("spine"))
                inSpine = false;
        }
    }

    QList<SpineDoc> docs;
    const QString baseDir = QFileInfo(opfPath).path();
    for (const QString &idref : order)
    {
        const QString href = manifest.value(idref);
        if (href.isEmpty())
            continue;
        const QString full = (baseDir.isEmpty() || baseDir == QStringLiteral("."))
                                 ? href
                                 : baseDir + QStringLiteral("/") + href;
        docs.append(SpineDoc{full});
    }
    return docs;
}

struct ParsedPara
{
    QString text;
    int level = 0; ///< >0 表示标题（h1..h6）
};

/// 把一个 XHTML 文档的段落抽成结构化列表；heading 只取 h1..h6，图片计数。
QList<ParsedPara> parseXhtml(const QByteArray &html, int *skippedImages)
{
    QXmlStreamReader reader(html);
    bool inHeading = false;
    bool inParagraph = false;
    int headingLevel = 0;
    QString buffer;
    QList<ParsedPara> paragraphs;

    const auto flush = [&](int level) {
        const QString trimmed = buffer.trimmed();
        if (!trimmed.isEmpty())
            paragraphs.append(ParsedPara{trimmed, level});
        buffer.clear();
    };

    while (!reader.atEnd())
    {
        reader.readNext();
        if (reader.isStartElement())
        {
            const QStringView name = reader.name();
            const QString tag = name.toString();
            if (tag.size() == 2 && tag.at(0) == QLatin1Char('h') && tag.at(1).isDigit())
            {
                flush(0);
                inHeading = true;
                headingLevel = tag.at(1).digitValue();
                if (headingLevel < 1 || headingLevel > 6)
                    headingLevel = 0;
            }
            else if (tag == QStringLiteral("p"))
            {
                flush(0);
                inParagraph = true;
            }
            else if (tag == QStringLiteral("img") || tag == QStringLiteral("svg"))
            {
                if (skippedImages)
                    ++(*skippedImages);
            }
        }
        else if (reader.isCharacters())
        {
            if (inHeading || inParagraph)
                buffer.append(reader.text());
        }
        else if (reader.isEndElement())
        {
            const QString tag = reader.name().toString();
            if (tag.size() == 2 && tag.at(0) == QLatin1Char('h') && tag.at(1).isDigit())
            {
                flush(headingLevel);
                inHeading = false;
            }
            else if (tag == QStringLiteral("p"))
            {
                flush(0);
                inParagraph = false;
            }
        }
    }
    flush(0);
    return paragraphs;
}

} // namespace

domain::AppError EpubTextExtractor::extract(const QByteArray &zipBytes,
                                            MarkupExtractResult *out,
                                            ZipArchive::Failure *outFailure)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("EpubTextExtractor::extract: out is null"));
    *out = MarkupExtractResult();

    ZipArchive archive;
    const domain::AppError opened = ZipArchive::open(zipBytes, &archive);
    if (outFailure)
        *outFailure = archive.failure();
    if (!opened.isOk())
        return opened;

    QByteArray containerXml;
    const domain::AppError readContainer =
        archive.readFile(QStringLiteral("META-INF/container.xml"), &containerXml);
    if (outFailure)
        *outFailure = archive.failure();
    if (!readContainer.isOk())
        return readContainer;

    const QString opfPath = rootOpfPath(containerXml);
    if (opfPath.isEmpty())
    {
        if (outFailure)
            *outFailure = ZipArchive::Failure::Malformed;
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("EPUB container.xml 没有 rootfile"));
    }

    QByteArray opfBytes;
    const domain::AppError readOpf = archive.readFile(opfPath, &opfBytes);
    if (outFailure)
        *outFailure = archive.failure();
    if (!readOpf.isOk())
        return readOpf;

    const QList<SpineDoc> docs = readSpine(opfBytes, opfPath);
    if (docs.isEmpty())
    {
        if (outFailure)
            *outFailure = ZipArchive::Failure::Malformed;
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("EPUB OPF 没有可读的 spine 文档"));
    }

    int skippedImages = 0;
    for (const SpineDoc &doc : docs)
    {
        QByteArray html;
        if (!archive.readFile(doc.href, &html).isOk())
            continue; // spine 指向缺失文件：跳过该章，不伪造内容
        const QList<ParsedPara> paragraphs = parseXhtml(html, &skippedImages);
        for (const ParsedPara &para : paragraphs)
        {
            const int startOffset = out->text.isEmpty() ? 0 : out->text.size() + 2;
            if (!out->text.isEmpty())
                out->text.append(QStringLiteral("\n\n"));
            out->text.append(para.text);
            if (para.level > 0)
                out->anchors.append(MarkupAnchor{startOffset, para.level, para.text});
        }
    }

    out->skippedImages = skippedImages;
    if (out->text.trimmed().isEmpty())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("EPUB 所有 spine 文档都没有可抽取文本"));
    }
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
