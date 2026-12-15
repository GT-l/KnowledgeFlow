#include <QtTest/QtTest>

#include <QFile>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/ImportService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Parsing.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DeflateDecoder.h"
#include "Infrastructure/DocxTextExtractor.h"
#include "Infrastructure/EpubTextExtractor.h"
#include "Infrastructure/FileTypeDetector.h"
#include "Infrastructure/ZipArchive.h"

using namespace kf;

namespace
{

void appendLe16(QByteArray &b, quint16 value)
{
    b.append(static_cast<char>(value & 0xFF));
    b.append(static_cast<char>((value >> 8) & 0xFF));
}

void appendLe32(QByteArray &b, quint32 value)
{
    for (int i = 0; i < 4; ++i)
        b.append(static_cast<char>((value >> (8 * i)) & 0xFF));
}

struct ZipSpec
{
    QString name;
    QByteArray data;
    bool deflate = false;
    bool encrypted = false;
};

/// 最小 ZIP 构造器：本地头 + 中央目录 + EOCD。CRC 填 0（本项目抽取器不校验 CRC）。
QByteArray makeZip(const QList<ZipSpec> &specs)
{
    QByteArray local;
    QByteArray central;
    int offset = 0;
    for (const ZipSpec &spec : specs)
    {
        const QByteArray name = spec.name.toUtf8();
        const quint16 method = spec.deflate ? 8 : 0;
        const quint16 flags = spec.encrypted ? 0x0001 : 0;
        // qCompress = 4 字节长度 + 2 字节 zlib 头 + raw deflate + 4 字节校验；
        // ZIP 条目存的是 raw deflate（无 zlib 头），故从偏移 6 开始。
        const QByteArray payload = spec.deflate ? qCompress(spec.data).mid(6) : spec.data;

        appendLe32(local, 0x04034b50);
        appendLe16(local, 20);
        appendLe16(local, flags);
        appendLe16(local, method);
        appendLe16(local, 0);
        appendLe16(local, 0);
        appendLe32(local, 0);
        appendLe32(local, static_cast<quint32>(payload.size()));
        appendLe32(local, static_cast<quint32>(spec.data.size()));
        appendLe16(local, static_cast<quint16>(name.size()));
        appendLe16(local, 0);
        local.append(name);
        local.append(payload);

        appendLe32(central, 0x02014b50);
        appendLe16(central, 20);
        appendLe16(central, 20);
        appendLe16(central, flags);
        appendLe16(central, method);
        appendLe16(central, 0);
        appendLe16(central, 0);
        appendLe32(central, 0);
        appendLe32(central, static_cast<quint32>(payload.size()));
        appendLe32(central, static_cast<quint32>(spec.data.size()));
        appendLe16(central, static_cast<quint16>(name.size()));
        appendLe16(central, 0);
        appendLe16(central, 0);
        appendLe16(central, 0);
        appendLe16(central, 0);
        appendLe32(central, 0);
        appendLe32(central, static_cast<quint32>(offset));
        central.append(name);

        offset += 30 + name.size() + payload.size();
    }

    QByteArray eocd;
    appendLe32(eocd, 0x06054b50);
    appendLe16(eocd, 0);
    appendLe16(eocd, 0);
    appendLe16(eocd, static_cast<quint16>(specs.size()));
    appendLe16(eocd, static_cast<quint16>(specs.size()));
    appendLe32(eocd, static_cast<quint32>(central.size()));
    appendLe32(eocd, static_cast<quint32>(offset));
    appendLe16(eocd, 0);
    return local + central + eocd;
}

QByteArray docxZip(const QString &bodyXml, bool deflate = false)
{
    const QString xml =
        QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                       "<w:document xmlns:w=\"http://schemas.openxmlformats.org/"
                       "wordprocessingml/2006/main\"><w:body>%1</w:body></w:document>")
            .arg(bodyXml);
    return makeZip({ZipSpec{QStringLiteral("word/document.xml"), xml.toUtf8(), deflate, false}});
}

QString paragraph(const QString &text)
{
    return QStringLiteral("<w:p><w:r><w:t>%1</w:t></w:r></w:p>").arg(text);
}

QString heading(const QString &text, int level)
{
    return QStringLiteral("<w:p><w:pPr><w:pStyle w:val=\"Heading%1\"/></w:pPr>"
                          "<w:r><w:t>%2</w:t></w:r></w:p>")
        .arg(level)
        .arg(text);
}

QByteArray epubZip(const QList<QPair<QString, QByteArray>> &files, bool deflate = false)
{
    QList<ZipSpec> specs;
    specs.append(ZipSpec{QStringLiteral("META-INF/container.xml"),
                         "<?xml version=\"1.0\"?><container version=\"1.0\" "
                         "xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
                         "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" "
                         "media-type=\"application/oebps-package+xml\"/></rootfiles></container>",
                         deflate, false});
    for (const auto &file : files)
        specs.append(ZipSpec{file.first, file.second, deflate, false});
    return makeZip(specs);
}

QByteArray simpleOpf(const QStringList &hrefs)
{
    QString manifest;
    QString spine;
    for (int i = 0; i < hrefs.size(); ++i)
    {
        manifest += QStringLiteral("<item id=\"c%1\" href=\"%2\" "
                                   "media-type=\"application/xhtml+xml\"/>")
                        .arg(i)
                        .arg(hrefs.at(i));
        spine += QStringLiteral("<itemref idref=\"c%1\"/>").arg(i);
    }
    return QStringLiteral("<?xml version=\"1.0\"?><package "
                          "xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\">"
                          "<manifest>%1</manifest><spine>%2</spine></package>")
        .arg(manifest, spine)
        .toUtf8();
}

QByteArray xhtml(const QString &title, const QString &body)
{
    return QStringLiteral("<?xml version=\"1.0\"?><html "
                          "xmlns=\"http://www.w3.org/1999/xhtml\"><body>"
                          "<h1>%1</h1><p>%2</p></body></html>")
        .arg(title, body)
        .toUtf8();
}

} // namespace

class TestImportDocs : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void zipReadsStoredAndDeflateEntries();
    void zipRejectsEncryptedAndMissingEntries();
    void zipRejectsGarbage();
    void deflateRawRoundTrip();

    void docxHeadingLevelsAndAnchors();
    void docxOutlineLvlFallback();
    void docxTableTextAndImageCount();
    void docxMissingDocumentXmlFails();
    void docxEmptyDocumentFails();

    void epubSpineOrderAndChapterAnchors();
    void epubImageCount();
    void epubMissingContainerFails();
    void epubNoSpineFails();

    void importDocxStoresSectionsAndHash();
    void importEpubStoresSectionsAndHash();
    void importDisguisedExtensionIsDetectedByMagic();
    void importEncryptedDocxClassifiedAsEncrypted();

private:
    qint64 newSubject(const QString &name);
    QString writeFile(const QString &name, const QByteArray &bytes);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::ImportService> m_import;
};

void TestImportDocs::initTestCase()
{
    QVERIFY(m_dir.isValid());
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-import-docs-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/docs.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 19);
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_import = std::make_unique<application::ImportService>(*m_db);
}

qint64 TestImportDocs::newSubject(const QString &name)
{
    qint64 id = 0;
    if (!m_subjects->create(name, QString(), QString(), &id).isOk())
        return 0;
    return id;
}

QString TestImportDocs::writeFile(const QString &name, const QByteArray &bytes)
{
    const QString path = m_dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return QString();
    file.write(bytes);
    file.close();
    return path;
}

void TestImportDocs::zipReadsStoredAndDeflateEntries()
{
    const QByteArray stored = "stored content here";
    const QByteArray deflated = QByteArray(200, 'x') + "tail";
    const QByteArray zip = makeZip({ZipSpec{QStringLiteral("a.txt"), stored, false, false},
                                    ZipSpec{QStringLiteral("dir/b.txt"), deflated, true, false}});

    infra::ZipArchive archive;
    QVERIFY(infra::ZipArchive::open(zip, &archive).isOk());
    QCOMPARE(archive.fileNames().size(), 2);
    QVERIFY(archive.contains(QStringLiteral("dir/b.txt")));

    QByteArray out;
    QVERIFY(archive.readFile(QStringLiteral("a.txt"), &out).isOk());
    QCOMPARE(out, stored);
    QVERIFY(archive.readFile(QStringLiteral("dir/b.txt"), &out).isOk());
    QCOMPARE(out, deflated);
}

void TestImportDocs::zipRejectsEncryptedAndMissingEntries()
{
    const QByteArray zip = makeZip(
        {ZipSpec{QStringLiteral("secret.txt"), "hello", false, true}});
    infra::ZipArchive archive;
    QVERIFY(infra::ZipArchive::open(zip, &archive).isOk());

    QByteArray out;
    const domain::AppError encrypted = archive.readFile(QStringLiteral("secret.txt"), &out);
    QVERIFY(!encrypted.isOk());
    QCOMPARE(archive.failure(), infra::ZipArchive::Failure::Encrypted);

    const domain::AppError missing = archive.readFile(QStringLiteral("none.txt"), &out);
    QVERIFY(!missing.isOk());
    QCOMPARE(archive.failure(), infra::ZipArchive::Failure::EntryNotFound);
}

void TestImportDocs::zipRejectsGarbage()
{
    infra::ZipArchive archive;
    QVERIFY(!infra::ZipArchive::open(QByteArray("not a zip at all"), &archive).isOk());
    QCOMPARE(archive.failure(), infra::ZipArchive::Failure::Malformed);
}

void TestImportDocs::deflateRawRoundTrip()
{
    const QByteArray raw = QByteArray(500, 'a') + "end";
    const QByteArray compressed = qCompress(raw).mid(6); // raw DEFLATE：去掉 4 字节长度 + 2 字节 zlib 头
    QByteArray out;
    QVERIFY(infra::DeflateDecoder::inflateRaw(compressed, 4096, &out).isOk());
    QCOMPARE(out, raw);

    QByteArray limited;
    QVERIFY(!infra::DeflateDecoder::inflateRaw(compressed, 10, &limited).isOk());
    // 解码器边解边写，超限时中止：已写入部分，但绝不超过上限（与 inflateZlib 同口径）。
    QVERIFY(limited.size() <= 10);
}

void TestImportDocs::docxHeadingLevelsAndAnchors()
{
    const QByteArray zip = docxZip(heading(QStringLiteral("第一章 基础"), 1)
                                   + paragraph(QStringLiteral("这是正文段落。"))
                                   + heading(QStringLiteral("1.1 概念"), 2)
                                   + paragraph(QStringLiteral("概念说明。")));
    infra::MarkupExtractResult result;
    QVERIFY(infra::DocxTextExtractor::extract(zip, &result).isOk());
    QCOMPARE(result.anchors.size(), 2);
    QCOMPARE(result.anchors.at(0).level, 1);
    QCOMPARE(result.anchors.at(0).title, QStringLiteral("第一章 基础"));
    QCOMPARE(result.anchors.at(1).level, 2);
    QVERIFY(result.anchors.at(1).offset > result.anchors.at(0).offset);
    QVERIFY(result.text.contains(QStringLiteral("这是正文段落。")));
}

void TestImportDocs::docxOutlineLvlFallback()
{
    const QString body =
        QStringLiteral("<w:p><w:pPr><w:outlineLvl w:val=\"0\"/></w:pPr>"
                       "<w:r><w:t>大纲一级</w:t></w:r></w:p>")
        + paragraph(QStringLiteral("段落。"));
    infra::MarkupExtractResult result;
    QVERIFY(infra::DocxTextExtractor::extract(docxZip(body), &result).isOk());
    QCOMPARE(result.anchors.size(), 1);
    QCOMPARE(result.anchors.first().level, 1); // outlineLvl 0 基 → 层级 1
}

void TestImportDocs::docxTableTextAndImageCount()
{
    const QString body =
        paragraph(QStringLiteral("表前段落"))
        + QStringLiteral("<w:tbl><w:tr><w:tc><w:p><w:r><w:t>单元格文字</w:t></w:r>"
                         "</w:p></w:tc></w:tr></w:tbl>")
        + QStringLiteral("<w:p><w:r><w:drawing/></w:r></w:p>");
    infra::MarkupExtractResult result;
    QVERIFY(infra::DocxTextExtractor::extract(docxZip(body), &result).isOk());
    QVERIFY(result.text.contains(QStringLiteral("单元格文字"))); // 表格单元格文字抽取
    QCOMPARE(result.skippedTables, 1);
    QCOMPARE(result.skippedImages, 1);
}

void TestImportDocs::docxMissingDocumentXmlFails()
{
    const QByteArray zip = makeZip(
        {ZipSpec{QStringLiteral("word/other.xml"), "<x/>", false, false}});
    infra::MarkupExtractResult result;
    infra::ZipArchive::Failure failure = infra::ZipArchive::Failure::None;
    QVERIFY(!infra::DocxTextExtractor::extract(zip, &result, &failure).isOk());
    QCOMPARE(failure, infra::ZipArchive::Failure::EntryNotFound);
}

void TestImportDocs::docxEmptyDocumentFails()
{
    infra::MarkupExtractResult result;
    QVERIFY(!infra::DocxTextExtractor::extract(docxZip(QStringLiteral("")), &result).isOk());
}

void TestImportDocs::epubSpineOrderAndChapterAnchors()
{
    const QByteArray zip = epubZip(
        {{QStringLiteral("OEBPS/content.opf"), simpleOpf({"c1.xhtml", "c2.xhtml"})},
         {QStringLiteral("OEBPS/c1.xhtml"), xhtml(QStringLiteral("第二章"), QStringLiteral("先读的内容"))},
         {QStringLiteral("OEBPS/c2.xhtml"), xhtml(QStringLiteral("第一章"), QStringLiteral("后读的内容"))}});
    infra::MarkupExtractResult result;
    QVERIFY(infra::EpubTextExtractor::extract(zip, &result).isOk());
    QVERIFY(result.text.indexOf(QStringLiteral("先读的内容"))
            < result.text.indexOf(QStringLiteral("后读的内容"))); // 严格按 spine 顺序
    QCOMPARE(result.anchors.size(), 2);
    QCOMPARE(result.anchors.at(0).title, QStringLiteral("第二章"));
    QVERIFY(result.anchors.at(1).offset > result.anchors.at(0).offset);
}

void TestImportDocs::epubImageCount()
{
    const QByteArray html =
        "<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><body>"
        "<p>文字</p><img src=\"a.png\"/><svg/></body></html>";
    const QByteArray zip = epubZip(
        {{QStringLiteral("OEBPS/content.opf"), simpleOpf({"c.xhtml"})},
         {QStringLiteral("OEBPS/c.xhtml"), html}});
    infra::MarkupExtractResult result;
    QVERIFY(infra::EpubTextExtractor::extract(zip, &result).isOk());
    QCOMPARE(result.skippedImages, 2);
}

void TestImportDocs::epubMissingContainerFails()
{
    const QByteArray zip = makeZip(
        {ZipSpec{QStringLiteral("OEBPS/content.opf"), "<package/>", false, false}});
    infra::MarkupExtractResult result;
    infra::ZipArchive::Failure failure = infra::ZipArchive::Failure::None;
    QVERIFY(!infra::EpubTextExtractor::extract(zip, &result, &failure).isOk());
    QCOMPARE(failure, infra::ZipArchive::Failure::EntryNotFound);
}

void TestImportDocs::epubNoSpineFails()
{
    const QByteArray zip = epubZip(
        {{QStringLiteral("OEBPS/content.opf"),
          "<?xml version=\"1.0\"?><package "
          "xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\"><manifest/></package>"}});
    infra::MarkupExtractResult result;
    QVERIFY(!infra::EpubTextExtractor::extract(zip, &result).isOk());
}

void TestImportDocs::importDocxStoresSectionsAndHash()
{
    const qint64 subjectId = newSubject(QStringLiteral("DOCX 导入"));
    QVERIFY(subjectId > 0);
    const QByteArray zip = docxZip(heading(QStringLiteral("导入章节"), 1)
                                   + paragraph(QStringLiteral("导入的正文内容")));
    const QString path = writeFile(QStringLiteral("chapter.docx"), zip);
    QVERIFY(!path.isEmpty());

    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &jobId).isOk());
    domain::ImportJob job;
    QVERIFY(m_import->run(jobId, &job).isOk());
    QCOMPARE(job.state, domain::ImportState::Completed);
    QCOMPARE(job.fileType, domain::ImportFileType::Docx);
    QVERIFY(job.resourceId > 0);

    QSqlQuery q(m_db->connection());
    QVERIFY(q.prepare(QStringLiteral("SELECT heading_level,section_path FROM "
                                     "resource_segments WHERE resource_id=:rid "
                                     "ORDER BY segment_index")));
    q.bindValue(QStringLiteral(":rid"), job.resourceId);
    QVERIFY(q.exec());
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);
    QCOMPARE(q.value(1).toString(), QStringLiteral("导入章节"));
    q.finish();

    QVERIFY(q.exec(QStringLiteral("SELECT content_hash FROM resources WHERE id=%1").arg(job.resourceId)));
    QVERIFY(q.next());
    QVERIFY2(!q.value(0).toString().isEmpty(), "清洗后内容哈希不能为空");
    q.finish();
}

void TestImportDocs::importEpubStoresSectionsAndHash()
{
    const qint64 subjectId = newSubject(QStringLiteral("EPUB 导入"));
    QVERIFY(subjectId > 0);
    const QByteArray zip = epubZip(
        {{QStringLiteral("OEBPS/content.opf"), simpleOpf({"c1.xhtml"})},
         {QStringLiteral("OEBPS/c1.xhtml"), xhtml(QStringLiteral("EPUB 章"), QStringLiteral("epub 正文"))}});
    const QString path = writeFile(QStringLiteral("book.epub"), zip);
    QVERIFY(!path.isEmpty());

    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &jobId).isOk());
    domain::ImportJob job;
    QVERIFY(m_import->run(jobId, &job).isOk());
    QCOMPARE(job.state, domain::ImportState::Completed);
    QCOMPARE(job.fileType, domain::ImportFileType::Epub);

    QSqlQuery q(m_db->connection());
    QVERIFY(q.exec(QStringLiteral("SELECT heading_level,section_path FROM "
                                  "resource_segments WHERE resource_id=%1 ORDER BY segment_index")
                       .arg(job.resourceId)));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);
    QCOMPARE(q.value(1).toString(), QStringLiteral("EPUB 章"));
    q.finish();
}

void TestImportDocs::importDisguisedExtensionIsDetectedByMagic()
{
    const qint64 subjectId = newSubject(QStringLiteral("伪装扩展名"));
    QVERIFY(subjectId > 0);
    // DOCX（ZIP）伪装成 .txt：魔数识别为 ZIP → 按扩展名 .docx 之外的 PDF/文本都识别不到，
    // 实际 FileTypeDetector 对 PK 头按扩展名判 Docx/Epub；改名 .txt 时 byExtension 为 txt、
    // byMagic 为 Docx（默认），扩展名不一致但类型仍是 Docx → 走 DOCX 解析。
    const QByteArray zip = docxZip(paragraph(QStringLiteral("伪装内容")));
    const QString path = writeFile(QStringLiteral("disguised.txt"), zip);
    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &jobId).isOk());
    domain::ImportJob job;
    QVERIFY(m_import->run(jobId, &job).isOk());
    QCOMPARE(job.fileType, domain::ImportFileType::Docx);
    QVERIFY(job.errorMessage.contains(QStringLiteral("不一致")));
}

void TestImportDocs::importEncryptedDocxClassifiedAsEncrypted()
{
    const qint64 subjectId = newSubject(QStringLiteral("加密 DOCX"));
    QVERIFY(subjectId > 0);
    const QByteArray zip = makeZip(
        {ZipSpec{QStringLiteral("word/document.xml"),
                 docxZip(paragraph(QStringLiteral("内容"))), false, true}});
    const QString path = writeFile(QStringLiteral("encrypted.docx"), zip);
    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &jobId).isOk());
    QVERIFY(!m_import->run(jobId).isOk());

    // run 的失败路径只落库、不回填 out；回查任务确认失败原因已分类落库。
    domain::ImportJob job;
    QVERIFY(m_import->find(jobId, &job).isOk());
    QCOMPARE(job.state, domain::ImportState::Failed);
    QCOMPARE(job.errorCode, domain::ImportError::Encrypted);
}

QTEST_GUILESS_MAIN(TestImportDocs)
#include "test_import_docs.moc"
