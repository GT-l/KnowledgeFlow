#include "Application/ImportService.h"

#include <QFile>
#include <QFileInfo>
#include <QStringDecoder>
#include <QStringList>

#include "Application/ParseResourcesUseCase.h"
#include "Application/SubjectGuard.h"
#include "Infrastructure/DocxTextExtractor.h"
#include "Infrastructure/EpubTextExtractor.h"
#include "Infrastructure/FileTypeDetector.h"
#include "Infrastructure/HtmlContentParser.h"
#include "Infrastructure/MarkupDocumentParser.h"
#include "Infrastructure/PdfDocumentParser.h"
#include "Infrastructure/PdfTextExtractor.h"
#include "Infrastructure/PlainTextParser.h"
#include "Infrastructure/ZipArchive.h"

namespace kf
{
namespace application
{

namespace
{

constexpr int kHeadBytes = 512;

domain::AppError jobError(domain::ErrorCode code, const QString &message)
{
    return domain::AppError(code, message);
}

/// 解码：只认带 BOM 的 UTF-16 与 UTF-8；其余一律「编码不支持」，不猜。
domain::AppError decodeBytes(const QByteArray &bytes, QString *out)
{
    if (bytes.startsWith(QByteArray("\xEF\xBB\xBF", 3)))
    {
        QStringDecoder decoder(QStringDecoder::Utf8);
        *out = decoder.decode(bytes.mid(3));
        return decoder.hasError()
                   ? jobError(domain::ErrorCode::ParseError, QStringLiteral("UTF-8 解码失败"))
                   : domain::AppError::ok();
    }
    if (bytes.startsWith(QByteArray("\xFF\xFE", 2)))
    {
        QStringDecoder decoder(QStringDecoder::Utf16LE);
        *out = decoder.decode(bytes.mid(2));
        return decoder.hasError()
                   ? jobError(domain::ErrorCode::ParseError, QStringLiteral("UTF-16LE 解码失败"))
                   : domain::AppError::ok();
    }
    if (bytes.startsWith(QByteArray("\xFE\xFF", 2)))
    {
        QStringDecoder decoder(QStringDecoder::Utf16BE);
        *out = decoder.decode(bytes.mid(2));
        return decoder.hasError()
                   ? jobError(domain::ErrorCode::ParseError, QStringLiteral("UTF-16BE 解码失败"))
                   : domain::AppError::ok();
    }
    QStringDecoder decoder(QStringDecoder::Utf8);
    *out = decoder.decode(bytes);
    return decoder.hasError()
               ? jobError(domain::ErrorCode::ParseError, QStringLiteral("非 UTF-8 且无 BOM"))
               : domain::AppError::ok();
}

} // namespace

ImportService::ImportService(infra::Database &db)
    : m_db(db), m_jobs(db), m_resources(db)
{
}

domain::AppError ImportService::enqueue(qint64 subjectId, const QString &filePath,
                                        qint64 *outJobId)
{
    if (outJobId)
        *outJobId = 0;
    if (subjectId <= 0 || filePath.trimmed().isEmpty())
        return jobError(domain::ErrorCode::InvalidArgument,
                        QStringLiteral("enqueue: subject and path required"));

    const domain::AppError writable = guard::requireWritableSubject(m_db, subjectId);
    if (!writable.isOk())
        return writable;

    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile())
        return jobError(domain::ErrorCode::NotFound,
                        QStringLiteral("文件不存在：%1").arg(filePath));
    if (!info.isReadable())
        return jobError(domain::ErrorCode::PermissionDenied,
                        QStringLiteral("没有读取权限：%1").arg(filePath));
    if (info.size() > maxFileBytes())
        return jobError(domain::ErrorCode::OutOfCapacity,
                        QStringLiteral("文件超过 %1 MB 上限：%2")
                            .arg(maxFileBytes() / (1024 * 1024))
                            .arg(filePath));

    domain::ImportJob job;
    job.subjectId = subjectId;
    job.filePath = info.absoluteFilePath();
    job.fileName = info.fileName();
    job.state = domain::ImportState::Queued;
    return m_jobs.insert(job, outJobId);
}

domain::AppError ImportService::fail(domain::ImportJob &job, domain::ImportError error,
                                     const QString &message)
{
    job.state = domain::ImportState::Failed;
    job.errorCode = error;
    job.errorMessage = message;
    const domain::AppError saved = m_jobs.update(job);
    if (!saved.isOk())
        return saved;

    switch (error)
    {
    case domain::ImportError::FileNotFound:
        return jobError(domain::ErrorCode::NotFound, message);
    case domain::ImportError::PermissionDenied:
        return jobError(domain::ErrorCode::PermissionDenied, message);
    case domain::ImportError::TooLarge:
        return jobError(domain::ErrorCode::OutOfCapacity, message);
    case domain::ImportError::UnsupportedFormat:
    case domain::ImportError::EncodingUnsupported:
    case domain::ImportError::Encrypted:
    case domain::ImportError::NoTextLayer:
    case domain::ImportError::ParseFailed:
        return jobError(domain::ErrorCode::ParseError, message);
    case domain::ImportError::Duplicate:
        return jobError(domain::ErrorCode::AlreadyExists, message);
    case domain::ImportError::Cancelled:
        return jobError(domain::ErrorCode::UserCancelled, message);
    case domain::ImportError::DatabaseError:
        return jobError(domain::ErrorCode::DatabaseError, message);
    case domain::ImportError::None:
        break;
    }
    return domain::AppError::ok();
}

domain::AppError ImportService::run(qint64 jobId, domain::ImportJob *out)
{
    domain::ImportJob job;
    const domain::AppError found = m_jobs.find(jobId, &job);
    if (!found.isOk())
        return found;
    if (job.state != domain::ImportState::Queued)
        return jobError(domain::ErrorCode::InvalidArgument,
                        QStringLiteral("只有排队中的任务可以执行（当前 %1）")
                            .arg(domain::importStateToString(job.state)));

    const domain::AppError writable = guard::requireWritableSubject(m_db, job.subjectId);
    if (!writable.isOk())
        return writable;

    job.state = domain::ImportState::Running;
    job.errorCode = domain::ImportError::None;
    job.errorMessage.clear();
    job.attempts += 1;
    if (const domain::AppError saved = m_jobs.update(job); !saved.isOk())
        return saved;

    QFile file(job.filePath);
    if (!file.exists())
        return fail(job, domain::ImportError::FileNotFound,
                    QStringLiteral("文件已不存在：%1").arg(job.filePath));
    if (!file.open(QIODevice::ReadOnly))
        return fail(job, domain::ImportError::PermissionDenied,
                    QStringLiteral("无法打开文件：%1（%2）").arg(job.filePath, file.errorString()));
    const qint64 size = file.size();
    job.bytes = size;
    if (size > maxFileBytes())
        return fail(job, domain::ImportError::TooLarge,
                    QStringLiteral("文件超过 %1 MB 上限").arg(maxFileBytes() / (1024 * 1024)));
    const QByteArray bytes = file.readAll();
    file.close();
    if (bytes.isEmpty())
        return fail(job, domain::ImportError::ParseFailed, QStringLiteral("文件为空"));

    const infra::DetectedFileType detected =
        infra::FileTypeDetector::detect(job.fileName, bytes.left(kHeadBytes));
    job.fileType = detected.type;
    if (!infra::FileTypeDetector::isSupportedForImport(detected.type))
    {
        return fail(job, domain::ImportError::UnsupportedFormat,
                    QStringLiteral("不支持的格式（%1）：%2%3")
                        .arg(domain::importFileTypeToString(detected.type), detected.reason,
                             detected.extensionMismatch
                                 ? QStringLiteral("；扩展名与文件头不一致，按文件头处理")
                                 : QString()));
    }

    QString text;
    QList<infra::PdfPageSpan> pageSpans;
    QList<infra::PdfOutlineAnchor> outlineAnchors;
    QList<infra::MarkupAnchor> markupAnchors;
    int unmappedGlyphs = 0;
    int skippedImages = 0;
    int skippedTables = 0;

    if (job.fileType == domain::ImportFileType::Docx
        || job.fileType == domain::ImportFileType::Epub)
    {
        // C03：DOCX / EPUB 都是 ZIP 容器，按内部结构抽取正文 + 章节锚点。
        // 失败分类按错误类型落库：加密 / 结构损坏 / 不支持压缩 / 无文本。
        infra::MarkupExtractResult extracted;
        infra::ZipArchive::Failure zipFailure = infra::ZipArchive::Failure::None;
        const domain::AppError extractErr =
            job.fileType == domain::ImportFileType::Docx
                ? infra::DocxTextExtractor::extract(bytes, &extracted, &zipFailure)
                : infra::EpubTextExtractor::extract(bytes, &extracted, &zipFailure);
        if (!extractErr.isOk())
        {
            domain::ImportError kind = domain::ImportError::ParseFailed;
            switch (zipFailure)
            {
            case infra::ZipArchive::Failure::Encrypted:
                kind = domain::ImportError::Encrypted;
                break;
            case infra::ZipArchive::Failure::UnsupportedCompression:
                kind = domain::ImportError::UnsupportedFormat;
                break;
            case infra::ZipArchive::Failure::EntryNotFound:
            case infra::ZipArchive::Failure::Malformed:
            case infra::ZipArchive::Failure::TooLarge:
            case infra::ZipArchive::Failure::None:
                kind = domain::ImportError::ParseFailed;
                break;
            }
            return fail(job, kind, extractErr.message());
        }
        text = extracted.text;
        markupAnchors = extracted.anchors;
        skippedImages = extracted.skippedImages;
        skippedTables = extracted.skippedTables;
    }
    else if (job.fileType == domain::ImportFileType::Pdf)
    {
        // C02：PDF 走字节抽取，不走文本解码。抽取失败必须分类落库，不猜、不返回空内容。
        infra::PdfExtractResult extracted;
        const domain::AppError extractedErr = infra::PdfTextExtractor::extract(bytes, &extracted);
        if (!extractedErr.isOk())
        {
            domain::ImportError kind = domain::ImportError::ParseFailed;
            switch (extracted.failure)
            {
            case infra::PdfFailure::Encrypted:
                kind = domain::ImportError::Encrypted;
                break;
            case infra::PdfFailure::NoTextLayer:
                kind = domain::ImportError::NoTextLayer;
                break;
            case infra::PdfFailure::UnsupportedFeature:
                kind = domain::ImportError::UnsupportedFormat;
                break;
            case infra::PdfFailure::Malformed:
            case infra::PdfFailure::None:
                kind = domain::ImportError::ParseFailed;
                break;
            }
            return fail(job, kind,
                        extracted.message.isEmpty() ? extractedErr.message() : extracted.message);
        }

        // 逐页拼接正文，并记录每页在拼接结果中的区间（段落偏移 + 页码都要能回指）。
        QStringList parts;
        int offset = 0;
        for (const infra::PdfPageText &page : extracted.pages)
        {
            if (page.text.isEmpty())
                continue;
            if (!parts.isEmpty())
                offset += 2; // 页之间用空行分隔
            infra::PdfPageSpan span;
            span.pageNo = page.pageNo;
            span.startOffset = offset;
            span.endOffset = offset + page.text.size();
            pageSpans.append(span);
            parts.append(page.text);
            offset = span.endOffset;
        }
        text = parts.join(QStringLiteral("\n\n"));
        unmappedGlyphs = extracted.unmappedGlyphs;

        // 书签只在能定位到正文时成为章节；定位不到就丢弃，绝不按位置猜。
        for (const infra::PdfOutlineEntry &entry : extracted.outline)
        {
            if (entry.pageNo <= 0 || entry.title.isEmpty())
                continue;
            int pageStart = -1;
            for (const infra::PdfPageSpan &span : pageSpans)
            {
                if (span.pageNo == entry.pageNo)
                {
                    pageStart = span.startOffset;
                    break;
                }
            }
            if (pageStart < 0)
                continue;
            // 注意：外层已有同名的 AppError found（MSVC C4456 局部遮蔽告警，
            // 本地 GCC 门禁未开 -Wshadow 拦不住），这里改用 titleOffset。
            const int titleOffset = text.indexOf(entry.title, pageStart);
            if (titleOffset < 0)
                continue;
            infra::PdfOutlineAnchor anchor;
            anchor.offset = titleOffset;
            anchor.level = entry.level;
            anchor.title = entry.title;
            outlineAnchors.append(anchor);
        }

        if (text.trimmed().isEmpty())
            return fail(job, domain::ImportError::NoTextLayer,
                        QStringLiteral("PDF 抽取结果为空（没有文本层）"));
    }
    else
    {
        const domain::AppError decoded = decodeBytes(bytes, &text);
        if (!decoded.isOk())
            return fail(job, domain::ImportError::EncodingUnsupported,
                        QStringLiteral("编码不支持：%1（只接受 UTF-8 / 带 BOM 的 UTF-16）")
                            .arg(decoded.message()));
        if (text.trimmed().isEmpty())
            return fail(job, domain::ImportError::ParseFailed, QStringLiteral("解码后正文为空"));
    }

    domain::ResourceRecord record;
    record.subjectId = job.subjectId;
    record.title = job.fileName;
    record.url = QStringLiteral("file://") + job.filePath;
    record.sourceName = QStringLiteral("本地文件");
    record.fetchedAt = infra::Database::nowIsoUtc();
    record.content = text;
    record.status = QStringLiteral("raw");

    qint64 resourceId = 0;
    const domain::AppError saved = m_resources.save(record, &resourceId);
    if (saved.code() == domain::ErrorCode::AlreadyExists)
    {
        // 路径或内容重复：算完成，但必须明确标注「重复」，不能伪装成新导入。
        job.state = domain::ImportState::Completed;
        job.duplicate = true;
        job.errorCode = domain::ImportError::Duplicate;
        domain::ResourceRecord existing;
        if (m_resources.findByUrl(job.subjectId, record.url, &existing).isOk())
        {
            job.resourceId = existing.id;
            job.errorMessage = QStringLiteral("重复导入：主题内已存在同一路径的资料 #%1")
                                   .arg(existing.id);
        }
        else
        {
            job.errorMessage = QStringLiteral("重复导入：主题内已存在相同内容的资料");
        }
        if (const domain::AppError updated = m_jobs.update(job); !updated.isOk())
            return updated;
        if (out)
            *out = job;
        return domain::AppError::ok();
    }
    if (!saved.isOk())
        return fail(job, domain::ImportError::DatabaseError, saved.message());

    // ---- 复用 A06 清洗/分段落库（不另写一套管线） ----
    infra::HtmlContentParser htmlParser;
    infra::PlainTextParser textParser;
    infra::PdfDocumentParser pdfParser(pageSpans, outlineAnchors);
    infra::MarkupDocumentParser markupParser(markupAnchors);
    const domain::IDocumentParser &parser =
        job.fileType == domain::ImportFileType::Pdf
            ? static_cast<const domain::IDocumentParser &>(pdfParser)
            : (job.fileType == domain::ImportFileType::Docx
                   || job.fileType == domain::ImportFileType::Epub
                   ? static_cast<const domain::IDocumentParser &>(markupParser)
                   : (job.fileType == domain::ImportFileType::Html
                          ? static_cast<const domain::IDocumentParser &>(htmlParser)
                          : static_cast<const domain::IDocumentParser &>(textParser)));

    ParseResourcesUseCase useCase(parser, m_resources);
    ParseResourcesUseCase::Result result;
    domain::CleanDocument document;
    const domain::AppError parsed = useCase.parseOne(resourceId, &document, &result);
    if (!parsed.isOk() || result.failed > 0)
    {
        return fail(job, domain::ImportError::ParseFailed,
                    parsed.isOk() ? result.errors.join(QStringLiteral("; "))
                                  : parsed.message());
    }

    job.state = domain::ImportState::Completed;
    job.resourceId = resourceId;
    job.errorCode = domain::ImportError::None;
    job.duplicate = result.skipped > 0; // 清洗阶段发现内容重复
    job.errorMessage = job.duplicate
                           ? QStringLiteral("内容与主题内已有资料重复，未重复落库")
                           : QString();
    if (!job.duplicate)
    {
        // 抽取局限如实标注，不假装「完全干净」。
        QStringList notes;
        if (unmappedGlyphs > 0)
            notes.append(QStringLiteral("%1 个字符无法映射，已用替换符标记").arg(unmappedGlyphs));
        if (skippedImages > 0)
            notes.append(QStringLiteral("跳过 %1 张图片（不做 OCR，图片内文字未抽取）")
                             .arg(skippedImages));
        if (skippedTables > 0)
            notes.append(QStringLiteral("含 %1 个表格（单元格文字已抽取，表格结构未保留）")
                             .arg(skippedTables));
        if (detected.extensionMismatch)
            notes.append(detected.reason); // 按文件头识别，扩展名不一致：如实告知
        if (!notes.isEmpty())
            job.errorMessage = notes.join(QStringLiteral("；"));
    }
    if (const domain::AppError updated = m_jobs.update(job); !updated.isOk())
        return updated;
    if (out)
        *out = job;
    return domain::AppError::ok();
}

domain::AppError ImportService::cancel(qint64 jobId)
{
    domain::ImportJob job;
    const domain::AppError found = m_jobs.find(jobId, &job);
    if (!found.isOk())
        return found;
    if (job.state != domain::ImportState::Queued && job.state != domain::ImportState::Running)
        return jobError(domain::ErrorCode::InvalidArgument,
                        QStringLiteral("只有排队中或执行中的任务可以取消（当前 %1）")
                            .arg(domain::importStateToString(job.state)));
    job.state = domain::ImportState::Cancelled;
    job.errorCode = domain::ImportError::Cancelled;
    job.errorMessage = QStringLiteral("用户取消");
    return m_jobs.update(job);
}

domain::AppError ImportService::retry(qint64 jobId)
{
    domain::ImportJob job;
    const domain::AppError found = m_jobs.find(jobId, &job);
    if (!found.isOk())
        return found;
    if (job.state != domain::ImportState::Failed && job.state != domain::ImportState::Cancelled)
        return jobError(domain::ErrorCode::InvalidArgument,
                        QStringLiteral("只有失败或已取消的任务可以重试（当前 %1）")
                            .arg(domain::importStateToString(job.state)));
    job.state = domain::ImportState::Queued;
    job.errorCode = domain::ImportError::None;
    job.errorMessage.clear();
    job.resourceId = 0;
    job.duplicate = false;
    return m_jobs.update(job);
}

domain::AppError ImportService::find(qint64 jobId, domain::ImportJob *out)
{
    return m_jobs.find(jobId, out);
}

domain::AppError ImportService::list(qint64 subjectId, QList<domain::ImportJob> *out)
{
    return m_jobs.listBySubject(subjectId, out);
}

} // namespace application
} // namespace kf
