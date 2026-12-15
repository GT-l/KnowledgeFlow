#include <QtTest/QtTest>

#include <QFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/BuildKnowledgeCandidatesUseCase.h"
#include "Application/ImportService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Import.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/FileTypeDetector.h"
#include "Infrastructure/HybridTermExtractor.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/ResourceRepository.h"
#include "Infrastructure/RuleTokenizer.h"
#include "Infrastructure/StopWordList.h"

using namespace kf;

/**
 * @brief C01 本地文件导入框架。
 *
 * 验收口径：
 *  1. 类型识别魔数优先：伪装扩展名不得把二进制当文本导入；
 *  2. 状态机明确：queued → running → completed/failed/cancelled，取消与重试各有边界；
 *  3. 失败原因**落库**且分类可读（不支持格式 / 编码不支持 / 解析失败 / 权限不足 / 超大）；
 *  4. 重复导入如实标注「重复」，不伪装成新导入；
 *  5. 导入产物走 A06 清洗落库，可被 A07 候选提取直接消费（不另写管线）。
 */
class TestImport : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void detectsTextMarkdownHtmlByExtension();
    void magicBeatsExtension();
    void disguisedPdfFailsWithUnsupportedFormat();
    void binaryContentIsRejected();
    void enqueueValidatesInput();
    void queueStateMachine();
    void cancelAndRetry();
    void failureReasonIsPersisted();
    void unsupportedEncodingIsExplicit();
    void duplicateImportIsMarkedNotFaked();
    void importedContentFeedsA07();

private:
    qint64 newSubject(const QString &name);
    QString writeFile(const QString &name, const QByteArray &bytes);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::ImportService> m_import;
};

void TestImport::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-import-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/import.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 18);
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_import = std::make_unique<application::ImportService>(*m_db);
}

qint64 TestImport::newSubject(const QString &name)
{
    qint64 id = 0;
    const domain::AppError err = m_subjects->create(name, QString(), QString(), &id);
    return err.isOk() ? id : 0;
}

QString TestImport::writeFile(const QString &name, const QByteArray &bytes)
{
    const QString path = m_dir.path() + QStringLiteral("/") + name;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return QString();
    file.write(bytes);
    file.close();
    return path;
}

void TestImport::detectsTextMarkdownHtmlByExtension()
{
    using infra::FileTypeDetector;
    QCOMPARE(FileTypeDetector::detect(QStringLiteral("a.txt"), QByteArray("plain")).type,
             domain::ImportFileType::PlainText);
    QCOMPARE(FileTypeDetector::detect(QStringLiteral("a.md"), QByteArray("# title")).type,
             domain::ImportFileType::Markdown);
    QCOMPARE(FileTypeDetector::detect(QStringLiteral("a.html"), QByteArray("<p>x</p>")).type,
             domain::ImportFileType::Html);
    QCOMPARE(FileTypeDetector::detect(QStringLiteral("a.bin"), QByteArray("plain")).type,
             domain::ImportFileType::Unknown);
    QVERIFY(FileTypeDetector::isSupportedForImport(domain::ImportFileType::PlainText));
    // C02 起 PDF 可导入（未加密 + 有文本层）；C03 起 DOCX / EPUB 也可导入。
    // 「不支持格式」的验收改由 Unknown / 二进制内容承担（见 binaryContentIsRejected）。
    QVERIFY(FileTypeDetector::isSupportedForImport(domain::ImportFileType::Pdf));
    QVERIFY(FileTypeDetector::isSupportedForImport(domain::ImportFileType::Docx));
    QVERIFY(FileTypeDetector::isSupportedForImport(domain::ImportFileType::Epub));
    QVERIFY(!FileTypeDetector::isSupportedForImport(domain::ImportFileType::Unknown));
}

void TestImport::magicBeatsExtension()
{
    using infra::FileTypeDetector;
    const infra::DetectedFileType pdf =
        FileTypeDetector::detect(QStringLiteral("disguised.txt"), QByteArray("%PDF-1.7\n..."));
    QCOMPARE(pdf.type, domain::ImportFileType::Pdf);
    QVERIFY2(pdf.extensionMismatch, "扩展名与文件头不一致必须被标记");
    QVERIFY(pdf.reason.contains(QStringLiteral("不一致")));

    const infra::DetectedFileType docx =
        FileTypeDetector::detect(QStringLiteral("fake.md"), QByteArray("PK\x03\x04zip"));
    QCOMPARE(docx.type, domain::ImportFileType::Docx);

    const infra::DetectedFileType html =
        FileTypeDetector::detect(QStringLiteral("page.txt"), QByteArray("<!DOCTYPE html><html>"));
    QCOMPARE(html.type, domain::ImportFileType::Html);
}

void TestImport::disguisedPdfFailsWithUnsupportedFormat()
{
    // C02 起 PDF 走抽取链路：这里的内容只有文件头、没有任何对象，必须按「结构损坏」失败，
    // 关键点是**绝不按 .txt 把二进制当文本导进知识库**。
    const qint64 subjectId = newSubject(QStringLiteral("C01 伪装扩展名"));
    QVERIFY(subjectId > 0);
    const QString path = writeFile(QStringLiteral("disguised.txt"), QByteArray("%PDF-1.7\nbinary"));
    QVERIFY(!path.isEmpty());

    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &jobId).isOk());
    const domain::AppError err = m_import->run(jobId);
    QCOMPARE(err.code(), domain::ErrorCode::ParseError);

    domain::ImportJob job;
    QVERIFY(m_import->find(jobId, &job).isOk());
    QCOMPARE(job.state, domain::ImportState::Failed);
    QCOMPARE(job.fileType, domain::ImportFileType::Pdf); // 按文件头，不按 .txt
    QCOMPARE(job.errorCode, domain::ImportError::ParseFailed);
    QCOMPARE(job.resourceId, 0LL);
}

void TestImport::binaryContentIsRejected()
{
    const qint64 subjectId = newSubject(QStringLiteral("C01 二进制"));
    QVERIFY(subjectId > 0);
    const QString path = writeFile(QStringLiteral("blob.txt"),
                                   QByteArray("abc\0def", 7));
    QVERIFY(!path.isEmpty());

    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &jobId).isOk());
    QVERIFY(!m_import->run(jobId).isOk());

    domain::ImportJob job;
    QVERIFY(m_import->find(jobId, &job).isOk());
    QCOMPARE(job.errorCode, domain::ImportError::UnsupportedFormat);
    QVERIFY(job.errorMessage.contains(QStringLiteral("二进制")));
}

void TestImport::enqueueValidatesInput()
{
    const qint64 subjectId = newSubject(QStringLiteral("C01 入队校验"));
    QVERIFY(subjectId > 0);
    qint64 jobId = 0;

    QCOMPARE(m_import->enqueue(subjectId, QString(), &jobId).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_import->enqueue(0, QStringLiteral("x.txt"), &jobId).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_import->enqueue(subjectId, m_dir.path() + QStringLiteral("/missing.txt"), &jobId)
                 .code(),
             domain::ErrorCode::NotFound);
    QCOMPARE(jobId, 0LL);

    // 归档主题只读：导入也是写操作。
    QVERIFY(m_subjects->archive(subjectId).isOk());
    const QString path = writeFile(QStringLiteral("archived.txt"), QByteArray("内容"));
    QCOMPARE(m_import->enqueue(subjectId, path, &jobId).code(),
             domain::ErrorCode::PermissionDenied);
    QVERIFY(m_subjects->resume(subjectId).isOk());
}

void TestImport::queueStateMachine()
{
    const qint64 subjectId = newSubject(QStringLiteral("C01 状态机"));
    QVERIFY(subjectId > 0);
    const QString path = writeFile(QStringLiteral("state.md"),
                                   QByteArray("# 标题\n\n第一段内容。\n\n第二段内容。\n"));
    QVERIFY(!path.isEmpty());

    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &jobId).isOk());
    domain::ImportJob job;
    QVERIFY(m_import->find(jobId, &job).isOk());
    QCOMPARE(job.state, domain::ImportState::Queued);
    QCOMPARE(job.attempts, 0);

    domain::ImportJob finished;
    QVERIFY2(m_import->run(jobId, &finished).isOk(), qPrintable(finished.errorMessage));
    QCOMPARE(finished.state, domain::ImportState::Completed);
    QCOMPARE(finished.attempts, 1);
    QVERIFY(finished.resourceId > 0);
    QCOMPARE(finished.fileType, domain::ImportFileType::Markdown);

    // 终态不可重复执行、不可取消、不可重试。
    QCOMPARE(m_import->run(jobId).code(), domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_import->cancel(jobId).code(), domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_import->retry(jobId).code(), domain::ErrorCode::InvalidArgument);
}

void TestImport::cancelAndRetry()
{
    const qint64 subjectId = newSubject(QStringLiteral("C01 取消重试"));
    QVERIFY(subjectId > 0);
    const QString path = writeFile(QStringLiteral("retry.txt"), QByteArray("可重试的正文内容。"));

    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &jobId).isOk());
    QVERIFY(m_import->cancel(jobId).isOk());

    domain::ImportJob job;
    QVERIFY(m_import->find(jobId, &job).isOk());
    QCOMPARE(job.state, domain::ImportState::Cancelled);
    QCOMPARE(job.errorCode, domain::ImportError::Cancelled);
    QCOMPARE(m_import->run(jobId).code(), domain::ErrorCode::InvalidArgument);

    QVERIFY(m_import->retry(jobId).isOk());
    QVERIFY(m_import->find(jobId, &job).isOk());
    QCOMPARE(job.state, domain::ImportState::Queued);
    QCOMPARE(job.errorCode, domain::ImportError::None);

    QVERIFY(m_import->run(jobId).isOk());
    QVERIFY(m_import->find(jobId, &job).isOk());
    QCOMPARE(job.state, domain::ImportState::Completed);
    QCOMPARE(job.attempts, 1); // 取消的那次没有真正执行
}

void TestImport::failureReasonIsPersisted()
{
    const qint64 subjectId = newSubject(QStringLiteral("C01 失败原因"));
    QVERIFY(subjectId > 0);
    const QString path = writeFile(QStringLiteral("empty.txt"), QByteArray("   \n\t\n"));

    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &jobId).isOk());
    QVERIFY(!m_import->run(jobId).isOk());

    QList<domain::ImportJob> jobs;
    QVERIFY(m_import->list(subjectId, &jobs).isOk());
    QCOMPARE(jobs.size(), 1);
    QCOMPARE(jobs.first().state, domain::ImportState::Failed);
    QVERIFY2(!jobs.first().errorMessage.isEmpty(), "失败原因必须落库，不能只存在于返回值里");

    // 重开服务实例仍能读到同一原因（证明是落库而不是内存态）。
    application::ImportService reopened(*m_db);
    domain::ImportJob job;
    QVERIFY(reopened.find(jobId, &job).isOk());
    QCOMPARE(job.errorCode, jobs.first().errorCode);
    QCOMPARE(job.errorMessage, jobs.first().errorMessage);
}

void TestImport::unsupportedEncodingIsExplicit()
{
    const qint64 subjectId = newSubject(QStringLiteral("C01 编码"));
    QVERIFY(subjectId > 0);
    // GBK 字节序列（非 UTF-8、无 BOM）：必须明确报「编码不支持」，不得乱码入库。
    const QString path = writeFile(QStringLiteral("gbk.txt"),
                                   QByteArray("\xD6\xD0\xCE\xC4", 4));

    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &jobId).isOk());
    QVERIFY(!m_import->run(jobId).isOk());

    domain::ImportJob job;
    QVERIFY(m_import->find(jobId, &job).isOk());
    QCOMPARE(job.errorCode, domain::ImportError::EncodingUnsupported);
    QVERIFY(job.errorMessage.contains(QStringLiteral("UTF-8")));
}

void TestImport::duplicateImportIsMarkedNotFaked()
{
    const qint64 subjectId = newSubject(QStringLiteral("C01 重复导入"));
    QVERIFY(subjectId > 0);
    const QString path = writeFile(QStringLiteral("dup.txt"),
                                   QByteArray("重复导入验证正文，包含若干可提取的术语。"));

    qint64 first = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &first).isOk());
    domain::ImportJob firstJob;
    QVERIFY(m_import->run(first, &firstJob).isOk());
    QVERIFY(firstJob.resourceId > 0);
    QVERIFY(!firstJob.duplicate);

    qint64 second = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &second).isOk());
    domain::ImportJob secondJob;
    QVERIFY(m_import->run(second, &secondJob).isOk());
    QCOMPARE(secondJob.state, domain::ImportState::Completed);
    QVERIFY2(secondJob.duplicate, "重复导入必须如实标注，不能伪装成新资料");
    QCOMPARE(secondJob.errorCode, domain::ImportError::Duplicate);
    QCOMPARE(secondJob.resourceId, firstJob.resourceId);

    QSqlQuery q(m_db->connection());
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM resources WHERE subject_id = %1")
                       .arg(subjectId)));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1); // 仍然只有一条资料
    q.finish();
}

void TestImport::importedContentFeedsA07()
{
    const qint64 subjectId = newSubject(QStringLiteral("C01 供 A07 消费"));
    QVERIFY(subjectId > 0);
    const QString path = writeFile(
        QStringLiteral("a07.md"),
        QByteArray("# 互斥锁\n\n线程同步依赖互斥锁保护共享数据，避免数据竞争。\n\n"
                   "互斥锁通过锁定机制保护共享数据，避免数据竞争。\n"));

    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(subjectId, path, &jobId).isOk());
    domain::ImportJob job;
    QVERIFY(m_import->run(jobId, &job).isOk());
    QVERIFY(job.resourceId > 0);

    // A06 已把资源清洗并分段落库。
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT status, title FROM resources WHERE id = ?"));
    q.addBindValue(job.resourceId);
    QVERIFY(q.exec());
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("cleaned"));
    QVERIFY(!q.value(1).toString().isEmpty());
    q.finish();
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM resource_segments WHERE resource_id = %1")
                       .arg(job.resourceId)));
    QVERIFY(q.next());
    QVERIFY2(q.value(0).toInt() > 0, "导入产物必须带段落（A07 的证据要回指段落）");
    q.finish();

    // A07 候选提取可以直接消费。
    infra::StopWordList stopWords;
    infra::RuleTokenizer tokenizer(stopWords);
    infra::HybridTermExtractor extractor;
    infra::ResourceRepository resources(*m_db);
    infra::KnowledgeRepository knowledge(*m_db);
    application::BuildKnowledgeCandidatesUseCase useCase(tokenizer, stopWords, resources,
                                                         knowledge, extractor);
    application::BuildKnowledgeCandidatesUseCase::Options options;
    options.extraction.minTermFrequency = 2;
    domain::CandidateBuildResult result;
    QVERIFY2(useCase.build(subjectId, options, domain::CancellationToken(), &result).isOk(),
             qPrintable(result.errors.join(QStringLiteral("; "))));
    QVERIFY2(result.created > 0, "导入的正文必须能被 A07 提取出候选知识点");
}

QTEST_GUILESS_MAIN(TestImport)
#include "test_import.moc"
