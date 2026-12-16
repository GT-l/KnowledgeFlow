#include <QtTest/QtTest>

#include <QFile>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/ImportService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Import.h"
#include "Domain/Parsing.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DeflateDecoder.h"
#include "Infrastructure/HtmlContentParser.h"
#include "Infrastructure/PdfDocumentParser.h"
#include "Infrastructure/PdfTextExtractor.h"
#include "Infrastructure/PlainTextParser.h"
#include "Infrastructure/ResourceRepository.h"

using namespace kf;

/**
 * @brief C02 各格式的章节 / 段落 / 页码定位与来源追溯。
 *
 * 验收口径：
 *  1. 章节层级不猜：Markdown 取 `#` 个数、HTML 取 h1–h6、PDF 只用书签；
 *  2. 页码必须落到片段上（resource_segments.page_number），段落不跨页；
 *  3. 偏移必须能切回入库正文；
 *  4. PDF 边界一律明确失败：加密 / 无文本层 / 损坏 / 不支持的过滤器 / 无 ToUnicode 的复合字体；
 *  5. 导入资料清洗后必须有内容哈希（C01 遗留缺口），内容重复要如实标注。
 */
class TestImportFormats : public QObject
{
    Q_OBJECT

public:
    /// qCompress = 4 字节大端长度 + zlib 流；PDF 的 FlateDecode 只要 zlib 流本身。
    static QByteArray zlibOf(const QByteArray &raw);

private slots:
    void initTestCase();

    void markdownHeadingLevelsAndSectionPath();
    void plainTextWithoutHeadingHasNoSection();
    void htmlHeadingLevelsAndSectionPath();
    void segmentOffsetsPointBackToSource();

    void deflateRoundTripAgainstQtCompress();
    void deflateRejectsGarbageAndRespectsLimit();

    void pdfUncompressedContentStream();
    void pdfFlateCompressedContentStream();
    void pdfMultiplePagesCarryPageNumbers();
    void pdfToUnicodeCMapMapping();
    void pdfEncryptedIsRejected();
    void pdfWithoutTextLayerIsRejected();
    void pdfMalformedIsRejected();
    void pdfUnsupportedFilterIsRejected();
    void pdfCompositeFontWithoutToUnicodeIsRejected();

    void pdfImportStoresPageNumbersAndSections();
    void pdfDisguisedAsTxtGoesThroughPdfPath();
    void importedTextKeepsContentHashAndDetectsDuplicates();

private:
    qint64 newSubject(const QString &name);
    QString writeFile(const QString &name, const QByteArray &bytes);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::ImportService> m_import;
};

namespace
{

/// 最小 PDF 构造器：无 xref（抽取器按对象扫描，不依赖 xref），可压缩内容流。
struct PdfBuilder
{
    QList<QByteArray> pageContents;
    QList<QByteArray> pageTitles;      ///< 与页一一对应的书签标题（可为空）
    bool compress = false;
    bool encrypted = false;
    bool unsupportedFilter = false;
    bool compositeFont = false;
    bool withToUnicode = false;
    QByteArray toUnicodeStream;

    QByteArray build() const
    {
        QByteArray out = "%PDF-1.4\n";
        int nextNum = 1;
        const int catalogNum = nextNum++;
        const int pagesNum = nextNum++;
        QList<int> pageNums;
        for (int i = 0; i < pageContents.size(); ++i)
            pageNums.append(nextNum++);
        QList<int> contentNums;
        for (int i = 0; i < pageContents.size(); ++i)
            contentNums.append(nextNum++);
        const int fontNum = nextNum++;
        const int toUnicodeNum = withToUnicode ? nextNum++ : -1;
        const int outlinesNum = pageTitles.isEmpty() ? -1 : nextNum++;
        QList<int> outlineNums;
        for (int i = 0; i < pageTitles.size(); ++i)
            outlineNums.append(nextNum++);
        const int encryptNum = encrypted ? nextNum++ : -1;

        const auto appendObj = [&out](int num, const QByteArray &body) {
            out += QByteArray::number(num) + " 0 obj\n" + body + "\nendobj\n";
        };

        QByteArray kids;
        for (int num : pageNums)
            kids += QByteArray::number(num) + " 0 R ";
        appendObj(catalogNum,
                  "<< /Type /Catalog /Pages " + QByteArray::number(pagesNum) + " 0 R"
                      + (outlinesNum > 0
                             ? " /Outlines " + QByteArray::number(outlinesNum) + " 0 R"
                             : QByteArray())
                      + " >>");
        appendObj(pagesNum,
                  "<< /Type /Pages /Kids [" + kids + "] /Count "
                      + QByteArray::number(pageNums.size()) + " >>");

        for (int i = 0; i < pageNums.size(); ++i)
        {
            appendObj(pageNums.at(i),
                      "<< /Type /Page /Parent " + QByteArray::number(pagesNum)
                          + " 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 "
                          + QByteArray::number(fontNum) + " 0 R >> >> /Contents "
                          + QByteArray::number(contentNums.at(i)) + " 0 R >>");
        }

        for (int i = 0; i < contentNums.size(); ++i)
        {
            QByteArray data = pageContents.at(i);
            QByteArray filter;
            if (unsupportedFilter)
                filter = " /Filter /LZWDecode";
            else if (compress)
            {
                data = TestImportFormats::zlibOf(data);
                filter = " /Filter /FlateDecode";
            }
            appendObj(contentNums.at(i),
                      "<< /Length " + QByteArray::number(data.size()) + filter
                          + " >>\nstream\n" + data + "\nendstream");
        }

        QByteArray fontBody = "<< /Type /Font /Subtype ";
        fontBody += compositeFont ? QByteArray("/Type0 /Encoding /Identity-H")
                                  : QByteArray("/Type1 /Encoding /WinAnsiEncoding");
        fontBody += " /BaseFont /Helvetica";
        if (toUnicodeNum > 0)
            fontBody += " /ToUnicode " + QByteArray::number(toUnicodeNum) + " 0 R";
        fontBody += " >>";
        appendObj(fontNum, fontBody);

        if (toUnicodeNum > 0)
        {
            const QByteArray data = toUnicodeStream;
            appendObj(toUnicodeNum,
                      "<< /Length " + QByteArray::number(data.size())
                          + " >>\nstream\n" + data + "\nendstream");
        }

        if (outlinesNum > 0)
        {
            appendObj(outlinesNum,
                      "<< /Type /Outlines /First " + QByteArray::number(outlineNums.first())
                          + " 0 R /Last " + QByteArray::number(outlineNums.last())
                          + " 0 R /Count " + QByteArray::number(outlineNums.size()) + " >>");
            for (int i = 0; i < outlineNums.size(); ++i)
            {
                QByteArray body = "<< /Title (" + pageTitles.at(i) + ") /Dest ["
                                  + QByteArray::number(pageNums.at(i)) + " 0 R /XYZ 0 0 0]";
                if (i + 1 < outlineNums.size())
                    body += " /Next " + QByteArray::number(outlineNums.at(i + 1)) + " 0 R";
                body += " >>";
                appendObj(outlineNums.at(i), body);
            }
        }

        if (encryptNum > 0)
            appendObj(encryptNum, "<< /Filter /Standard /V 2 /R 3 /O <00> /U <00> >>");

        out += "trailer\n<< /Root " + QByteArray::number(catalogNum) + " 0 R";
        if (encryptNum > 0)
            out += " /Encrypt " + QByteArray::number(encryptNum) + " 0 R";
        out += " >>\n%%EOF\n";
        return out;
    }
};

} // namespace

QByteArray TestImportFormats::zlibOf(const QByteArray &raw)
{
    // qCompress = 4 字节大端长度 + zlib 流；PDF 的 FlateDecode 只要 zlib 流本身。
    QByteArray compressed = qCompress(raw);
    return compressed.mid(4);
}

void TestImportFormats::initTestCase()
{
    QVERIFY(m_dir.isValid());
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-import-formats-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/formats.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 20);
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_import = std::make_unique<application::ImportService>(*m_db);
}

qint64 TestImportFormats::newSubject(const QString &name)
{
    qint64 id = 0;
    const domain::AppError err = m_subjects->create(name, QString(), QString(), &id);
    if (!err.isOk())
        return 0;
    return id;
}

QString TestImportFormats::writeFile(const QString &name, const QByteArray &bytes)
{
    const QString path = m_dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return QString();
    file.write(bytes);
    file.close();
    return path;
}

// ---------------------------------------------------------------- 章节层级

void TestImportFormats::markdownHeadingLevelsAndSectionPath()
{
    const QString text = QStringLiteral("# 第一章\n\n正文一\n\n## 1.1 小节\n\n正文二\n\n"
                                        "### 1.1.1 细节\n\n正文三\n\n## 1.2 小节\n\n正文四\n");
    infra::PlainTextParser parser;
    domain::CleanDocument doc;
    QVERIFY2(parser.parse(text, &doc).isOk(), "markdown 应解析成功");
    QCOMPARE(doc.segments.size(), 4);

    QCOMPARE(doc.segments.at(0).headingLevel, 1);
    QCOMPARE(doc.segments.at(0).sectionPath, QStringLiteral("第一章"));
    QCOMPARE(doc.segments.at(1).headingLevel, 2);
    QCOMPARE(doc.segments.at(1).sectionPath, QStringLiteral("第一章 > 1.1 小节"));
    QCOMPARE(doc.segments.at(2).headingLevel, 3);
    QCOMPARE(doc.segments.at(2).sectionPath,
             QStringLiteral("第一章 > 1.1 小节 > 1.1.1 细节"));
    // 同级新标题必须弹出旧栈，不能把 1.1 留在路径里。
    QCOMPARE(doc.segments.at(3).sectionPath, QStringLiteral("第一章 > 1.2 小节"));

    // 清洗后必须有内容哈希（C01 遗留缺口）。
    QVERIFY(!doc.contentHash.isEmpty());
}

void TestImportFormats::plainTextWithoutHeadingHasNoSection()
{
    const QString text = QStringLiteral("第一段\n\n第二段\n");
    infra::PlainTextParser parser;
    domain::CleanDocument doc;
    QVERIFY(parser.parse(text, &doc).isOk());
    QCOMPARE(doc.segments.size(), 2);
    for (const domain::DocumentSegment &segment : doc.segments)
    {
        QCOMPARE(segment.headingLevel, 0);
        QVERIFY(segment.sectionPath.isEmpty());
        QCOMPARE(segment.pageNo, 0); // 纯文本没有页码概念，不得写 0 冒充第 0 页之外的含义
    }
}

void TestImportFormats::htmlHeadingLevelsAndSectionPath()
{
    const QString html = QStringLiteral("<html><body><h1>总览</h1><p>介绍</p>"
                                        "<h2>细节</h2><p>说明</p></body></html>");
    infra::HtmlContentParser parser;
    domain::CleanDocument doc;
    QVERIFY2(parser.parse(html, &doc).isOk(), "html 应解析成功");
    QCOMPARE(doc.segments.size(), 4);

    QCOMPARE(doc.segments.at(0).heading, QStringLiteral("总览"));
    QCOMPARE(doc.segments.at(0).headingLevel, 1);
    QCOMPARE(doc.segments.at(0).sectionPath, QStringLiteral("总览"));

    // 正文段不自带 heading（既有语义不变），但必须带所在章节上下文。
    QVERIFY(doc.segments.at(1).heading.isEmpty());
    QCOMPARE(doc.segments.at(1).headingLevel, 1);
    QCOMPARE(doc.segments.at(1).sectionPath, QStringLiteral("总览"));

    QCOMPARE(doc.segments.at(2).headingLevel, 2);
    QCOMPARE(doc.segments.at(2).sectionPath, QStringLiteral("总览 > 细节"));
    QCOMPARE(doc.segments.at(3).sectionPath, QStringLiteral("总览 > 细节"));
}

void TestImportFormats::segmentOffsetsPointBackToSource()
{
    const QString text = QStringLiteral("# 标题\n\n第一段第一行\n第一段第二行\n\n第二段\n");
    infra::PlainTextParser parser;
    domain::CleanDocument doc;
    QVERIFY(parser.parse(text, &doc).isOk());
    QCOMPARE(doc.segments.size(), 2);
    for (const domain::DocumentSegment &segment : doc.segments)
    {
        QVERIFY(segment.startOffset >= 0);
        QVERIFY(segment.endOffset > segment.startOffset);
        QVERIFY(segment.endOffset <= doc.fullText.size());
        const QString slice = doc.fullText.mid(segment.startOffset,
                                               segment.endOffset - segment.startOffset);
        QVERIFY2(slice.contains(segment.text), qPrintable(slice));
    }
}

// ---------------------------------------------------------------- Deflate

void TestImportFormats::deflateRoundTripAgainstQtCompress()
{
    QByteArray raw;
    for (int i = 0; i < 5000; ++i)
        raw.append(static_cast<char>('a' + (i % 26)));
    raw.append("KnowledgeFlow 重复重复重复重复重复重复");

    const QByteArray zlib = zlibOf(raw);
    QByteArray out;
    const domain::AppError err = infra::DeflateDecoder::inflateZlib(zlib, 0, &out);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(out, raw);

    // 空内容也要能解（stored 块）。注意 qCompress 对空输入直接返回空数组并打警告，
    // 所以这里手工构造最小 zlib 流：头 78 01 + 末块 stored(空) 01 00 00 FF FF。
    const QByteArray emptyZlib = QByteArray::fromHex("7801010000ffff");
    QByteArray emptyOut;
    QVERIFY2(infra::DeflateDecoder::inflateZlib(emptyZlib, 0, &emptyOut).isOk(),
             "空 stored 块必须能解");
    QVERIFY(emptyOut.isEmpty());
}

void TestImportFormats::deflateRejectsGarbageAndRespectsLimit()
{
    QByteArray out;
    QVERIFY(!infra::DeflateDecoder::inflateZlib(QByteArray("not zlib at all"), 0, &out).isOk());
    QVERIFY(!infra::DeflateDecoder::inflateZlib(QByteArray(), 0, &out).isOk());

    // 解压炸弹：输出上限必须生效。
    QByteArray big;
    for (int i = 0; i < 100000; ++i)
        big.append('x');
    const domain::AppError err =
        infra::DeflateDecoder::inflateZlib(zlibOf(big), 1024, &out);
    QVERIFY(!err.isOk());
    QCOMPARE(err.code(), domain::ErrorCode::OutOfCapacity);
}

// ---------------------------------------------------------------- PDF 抽取

void TestImportFormats::pdfUncompressedContentStream()
{
    PdfBuilder builder;
    builder.pageContents.append("BT /F1 12 Tf 72 720 Td (Hello PDF) Tj ET");
    infra::PdfExtractResult result;
    const domain::AppError err = infra::PdfTextExtractor::extract(builder.build(), &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(result.pages.size(), 1);
    QCOMPARE(result.pages.first().pageNo, 1);
    QVERIFY2(result.pages.first().text.contains(QStringLiteral("Hello PDF")),
             qPrintable(result.pages.first().text));
    QCOMPARE(result.failure, infra::PdfFailure::None);
}

void TestImportFormats::pdfFlateCompressedContentStream()
{
    PdfBuilder builder;
    builder.compress = true;
    builder.pageContents.append("BT /F1 12 Tf 72 720 Td (Compressed page) Tj ET");
    infra::PdfExtractResult result;
    const domain::AppError err = infra::PdfTextExtractor::extract(builder.build(), &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QVERIFY(result.pages.first().text.contains(QStringLiteral("Compressed page")));
}

void TestImportFormats::pdfMultiplePagesCarryPageNumbers()
{
    PdfBuilder builder;
    builder.pageContents.append("BT /F1 12 Tf 72 720 Td (Page One) Tj ET");
    builder.pageContents.append("BT /F1 12 Tf 72 720 Td (Page Two) Tj ET");
    builder.pageContents.append("BT /F1 12 Tf 72 720 Td (Page Three) Tj ET");

    infra::PdfExtractResult result;
    QVERIFY(infra::PdfTextExtractor::extract(builder.build(), &result).isOk());
    QCOMPARE(result.pages.size(), 3);
    for (int i = 0; i < 3; ++i)
        QCOMPARE(result.pages.at(i).pageNo, i + 1);
    QVERIFY(result.pages.at(1).text.contains(QStringLiteral("Page Two")));

    // 解析器：段落不得跨页，每段都要带页码。
    QStringList parts;
    QList<infra::PdfPageSpan> spans;
    int offset = 0;
    for (const infra::PdfPageText &page : result.pages)
    {
        if (!parts.isEmpty())
            offset += 2;
        infra::PdfPageSpan span;
        span.pageNo = page.pageNo;
        span.startOffset = offset;
        span.endOffset = offset + page.text.size();
        spans.append(span);
        parts.append(page.text);
        offset = span.endOffset;
    }
    const QString combined = parts.join(QStringLiteral("\n\n"));

    infra::PdfDocumentParser parser(spans, {});
    domain::CleanDocument doc;
    QVERIFY2(parser.parse(combined, &doc).isOk(), "pdf 解析应成功");
    QCOMPARE(doc.segments.size(), 3);
    QCOMPARE(doc.segments.at(0).pageNo, 1);
    QCOMPARE(doc.segments.at(1).pageNo, 2);
    QCOMPARE(doc.segments.at(2).pageNo, 3);
    QVERIFY(!doc.contentHash.isEmpty());
}

void TestImportFormats::pdfToUnicodeCMapMapping()
{
    PdfBuilder builder;
    builder.withToUnicode = true;
    builder.toUnicodeStream =
        "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
        "1 begincodespacerange\n<00> <FF>\nendcodespacerange\n"
        "2 beginbfchar\n<41> <4E2D>\n<42> <6587>\nendbfchar\n"
        "endcmap\nend\nend\n";
    builder.pageContents.append("BT /F1 12 Tf 72 720 Td (\\101\\102) Tj ET");

    infra::PdfExtractResult result;
    const domain::AppError err = infra::PdfTextExtractor::extract(builder.build(), &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QVERIFY2(result.pages.first().text.contains(QStringLiteral("中文")),
             qPrintable(result.pages.first().text));
    QCOMPARE(result.unmappedGlyphs, 0);
}

void TestImportFormats::pdfEncryptedIsRejected()
{
    PdfBuilder builder;
    builder.encrypted = true;
    builder.pageContents.append("BT /F1 12 Tf 72 720 Td (Secret) Tj ET");

    infra::PdfExtractResult result;
    const domain::AppError err = infra::PdfTextExtractor::extract(builder.build(), &result);
    QVERIFY(!err.isOk());
    QCOMPARE(result.failure, infra::PdfFailure::Encrypted);
    QVERIFY(!result.message.isEmpty());
}

void TestImportFormats::pdfWithoutTextLayerIsRejected()
{
    PdfBuilder builder;
    builder.pageContents.append("0 0 100 100 re f"); // 只有图形，没有文本算子
    infra::PdfExtractResult result;
    const domain::AppError err = infra::PdfTextExtractor::extract(builder.build(), &result);
    QVERIFY(!err.isOk());
    QCOMPARE(result.failure, infra::PdfFailure::NoTextLayer);
}

void TestImportFormats::pdfMalformedIsRejected()
{
    infra::PdfExtractResult result;
    QVERIFY(!infra::PdfTextExtractor::extract(QByteArray("this is not a pdf"), &result).isOk());
    QCOMPARE(result.failure, infra::PdfFailure::Malformed);

    // 有 PDF 头但没有任何对象。
    infra::PdfExtractResult headerOnly;
    QVERIFY(!infra::PdfTextExtractor::extract(QByteArray("%PDF-1.4\n"), &headerOnly).isOk());
    QCOMPARE(headerOnly.failure, infra::PdfFailure::Malformed);
}

void TestImportFormats::pdfUnsupportedFilterIsRejected()
{
    PdfBuilder builder;
    builder.unsupportedFilter = true;
    builder.pageContents.append("BT /F1 12 Tf 72 720 Td (LZW) Tj ET");
    infra::PdfExtractResult result;
    const domain::AppError err = infra::PdfTextExtractor::extract(builder.build(), &result);
    QVERIFY(!err.isOk());
    QCOMPARE(result.failure, infra::PdfFailure::UnsupportedFeature);
    QVERIFY(result.message.contains(QStringLiteral("LZWDecode")));
}

void TestImportFormats::pdfCompositeFontWithoutToUnicodeIsRejected()
{
    PdfBuilder builder;
    builder.compositeFont = true;
    builder.pageContents.append("BT /F1 12 Tf 72 720 Td <00410042> Tj ET");
    infra::PdfExtractResult result;
    const domain::AppError err = infra::PdfTextExtractor::extract(builder.build(), &result);
    QVERIFY(!err.isOk());
    QCOMPARE(result.failure, infra::PdfFailure::UnsupportedFeature);
    QVERIFY(result.message.contains(QStringLiteral("ToUnicode")));
}

// ---------------------------------------------------------------- 导入链路

void TestImportFormats::pdfImportStoresPageNumbersAndSections()
{
    PdfBuilder builder;
    builder.pageTitles.append("Chapter One");
    builder.pageTitles.append("Chapter Two");
    builder.pageContents.append("BT /F1 12 Tf 72 720 Td (Chapter One) Tj 0 -20 Td "
                                "(Body of chapter one) Tj ET");
    builder.pageContents.append("BT /F1 12 Tf 72 720 Td (Chapter Two) Tj 0 -20 Td "
                                "(Body of chapter two) Tj ET");

    const QString path = writeFile(QStringLiteral("book.pdf"), builder.build());
    QVERIFY(!path.isEmpty());

    const qint64 subjectId = newSubject(QStringLiteral("PDF 导入"));
    QVERIFY(subjectId > 0);

    qint64 jobId = 0;
    QVERIFY2(m_import->enqueue(subjectId, path, &jobId).isOk(), "入队应成功");
    domain::ImportJob job;
    const domain::AppError runErr = m_import->run(jobId, &job);
    QVERIFY2(runErr.isOk(), qPrintable(runErr.message()));
    QCOMPARE(job.state, domain::ImportState::Completed);
    QCOMPARE(job.fileType, domain::ImportFileType::Pdf);
    QVERIFY(job.resourceId > 0);

    infra::ResourceRepository resources(*m_db);
    QList<domain::StoredSegment> segments;
    QVERIFY(resources.listSegments(job.resourceId, &segments).isOk());
    QCOMPARE(segments.size(), 2);

    QCOMPARE(segments.at(0).pageNo, 1);
    QCOMPARE(segments.at(0).heading, QStringLiteral("Chapter One"));
    QCOMPARE(segments.at(0).headingLevel, 1);
    QCOMPARE(segments.at(0).sectionPath, QStringLiteral("Chapter One"));

    QCOMPARE(segments.at(1).pageNo, 2);
    QCOMPARE(segments.at(1).heading, QStringLiteral("Chapter Two"));
    QCOMPARE(segments.at(1).sectionPath, QStringLiteral("Chapter Two"));
}

void TestImportFormats::pdfDisguisedAsTxtGoesThroughPdfPath()
{
    PdfBuilder builder;
    builder.pageContents.append("BT /F1 12 Tf 72 720 Td (Disguised) Tj ET");
    const QString path = writeFile(QStringLiteral("disguised.txt"), builder.build());
    QVERIFY(!path.isEmpty());

    const qint64 subjectId = newSubject(QStringLiteral("伪装扩展名"));
    QVERIFY(subjectId > 0);

    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &jobId).isOk());
    domain::ImportJob job;
    QVERIFY2(m_import->run(jobId, &job).isOk(), "PDF 必须按文件头识别并走 PDF 路径");
    QCOMPARE(job.fileType, domain::ImportFileType::Pdf);
    QCOMPARE(job.state, domain::ImportState::Completed);

    infra::ResourceRepository resources(*m_db);
    QList<domain::StoredSegment> segments;
    QVERIFY(resources.listSegments(job.resourceId, &segments).isOk());
    QVERIFY(!segments.isEmpty());
    QCOMPARE(segments.first().pageNo, 1);
}

void TestImportFormats::importedTextKeepsContentHashAndDetectsDuplicates()
{
    const qint64 subjectId = newSubject(QStringLiteral("哈希与去重"));
    QVERIFY(subjectId > 0);

    const QByteArray contentA = "First document body\n\nSecond paragraph of first document\n";
    const QByteArray contentB = "Totally different body\n\nAnother paragraph here\n";

    const QString pathA = writeFile(QStringLiteral("a.txt"), contentA);
    const QString pathB = writeFile(QStringLiteral("b.txt"), contentB);
    const QString pathA2 = writeFile(QStringLiteral("a-copy.txt"), contentA);
    QVERIFY(!pathA.isEmpty() && !pathB.isEmpty() && !pathA2.isEmpty());

    qint64 jobA = 0;
    QVERIFY(m_import->enqueue(subjectId, pathA, &jobA).isOk());
    domain::ImportJob job;
    QVERIFY(m_import->run(jobA, &job).isOk());
    QVERIFY(job.resourceId > 0);
    QVERIFY(!job.duplicate);

    // 清洗后 content_hash 必须非空（C01 遗留：文本解析器不写哈希会让去重失效）。
    QSqlQuery q(m_db->connection());
    QVERIFY(q.prepare(QStringLiteral("SELECT content_hash,status FROM resources WHERE id=:id")));
    q.bindValue(QStringLiteral(":id"), job.resourceId);
    QVERIFY(q.exec());
    QVERIFY(q.next());
    QVERIFY2(!q.value(0).toString().isEmpty(), "清洗后内容哈希不能为空");
    QCOMPARE(q.value(1).toString(), QStringLiteral("cleaned"));
    q.finish();

    // 不同内容：互不干扰。
    qint64 jobB = 0;
    QVERIFY(m_import->enqueue(subjectId, pathB, &jobB).isOk());
    domain::ImportJob jobBResult;
    QVERIFY(m_import->run(jobB, &jobBResult).isOk());
    QVERIFY(!jobBResult.duplicate);

    // 相同内容、不同路径：必须如实标注重复，不伪装成新导入。
    qint64 jobA2 = 0;
    QVERIFY(m_import->enqueue(subjectId, pathA2, &jobA2).isOk());
    domain::ImportJob duplicateJob;
    QVERIFY(m_import->run(jobA2, &duplicateJob).isOk());
    QVERIFY2(duplicateJob.duplicate, "相同内容必须标注重复");
    QCOMPARE(duplicateJob.state, domain::ImportState::Completed);
}

QTEST_MAIN(TestImportFormats)
#include "test_import_formats.moc"
