#include "Infrastructure/FileTypeDetector.h"

#include <QFileInfo>

namespace kf
{
namespace infra
{

namespace
{

domain::ImportFileType typeFromExtension(const QString &suffix)
{
    const QString lower = suffix.toLower();
    if (lower == QStringLiteral("txt") || lower == QStringLiteral("text"))
        return domain::ImportFileType::PlainText;
    if (lower == QStringLiteral("md") || lower == QStringLiteral("markdown"))
        return domain::ImportFileType::Markdown;
    if (lower == QStringLiteral("html") || lower == QStringLiteral("htm"))
        return domain::ImportFileType::Html;
    if (lower == QStringLiteral("pdf"))
        return domain::ImportFileType::Pdf;
    if (lower == QStringLiteral("docx"))
        return domain::ImportFileType::Docx;
    if (lower == QStringLiteral("epub"))
        return domain::ImportFileType::Epub;
    return domain::ImportFileType::Unknown;
}

bool startsWith(const QByteArray &data, const char *magic, int length)
{
    return data.size() >= length && data.startsWith(QByteArray(magic, length));
}

} // namespace

DetectedFileType FileTypeDetector::detect(const QString &fileName, const QByteArray &head)
{
    DetectedFileType result;
    const QFileInfo info(fileName);
    const domain::ImportFileType byExtension = typeFromExtension(info.suffix());

    // ---- 1) 魔数：优先级最高 ----
    domain::ImportFileType byMagic = domain::ImportFileType::Unknown;
    QString magicReason;
    if (startsWith(head, "%PDF-", 5))
    {
        byMagic = domain::ImportFileType::Pdf;
        magicReason = QStringLiteral("文件头为 %PDF-（PDF）");
    }
    else if (startsWith(head, "PK\x03\x04", 4))
    {
        // ZIP 容器：DOCX / EPUB 都是 ZIP，靠扩展名区分（两者都还没支持）。
        byMagic = byExtension == domain::ImportFileType::Epub ? domain::ImportFileType::Epub
                                                              : domain::ImportFileType::Docx;
        magicReason = QStringLiteral("文件头为 PK\\x03\\x04（ZIP 容器）");
    }
    else
    {
        const QString trimmed = QString::fromLatin1(head.left(256)).trimmed().toLower();
        if (trimmed.startsWith(QStringLiteral("<!doctype html"))
            || trimmed.startsWith(QStringLiteral("<html")))
        {
            byMagic = domain::ImportFileType::Html;
            magicReason = QStringLiteral("文件头为 HTML 文档声明");
        }
    }

    if (byMagic != domain::ImportFileType::Unknown)
    {
        result.type = byMagic;
        result.extensionMismatch = byExtension != domain::ImportFileType::Unknown
                                   && byExtension != byMagic;
        result.reason = result.extensionMismatch
                            ? QStringLiteral("%1，与扩展名 .%2 不一致（按文件头识别）")
                                  .arg(magicReason, info.suffix())
                            : magicReason;
        return result;
    }

    // ---- 2) 二进制：无 BOM 且含 NUL ----
    const bool hasUtf16Bom = startsWith(head, "\xFF\xFE", 2) || startsWith(head, "\xFE\xFF", 2);
    if (!hasUtf16Bom && head.contains('\0'))
    {
        result.type = domain::ImportFileType::Unknown;
        result.binary = true;
        result.reason = QStringLiteral("文件含 NUL 字节且无 BOM，按二进制处理");
        return result;
    }

    // ---- 3) 扩展名 ----
    result.type = byExtension;
    result.reason = byExtension == domain::ImportFileType::Unknown
                        ? QStringLiteral("无法识别扩展名 .%1").arg(info.suffix())
                        : QStringLiteral("按扩展名 .%1 识别").arg(info.suffix());
    return result;
}

bool FileTypeDetector::isSupportedForImport(domain::ImportFileType type)
{
    // C02 起支持 PDF（未加密 + 有文本层）；C03 起支持 DOCX / EPUB。
    // DOCX/EPUB 都是 ZIP 容器，靠扩展名区分（两者魔数相同），解析时按内部结构
    // 严格校验：伪装扩展名会在抽取阶段明确失败，不会把一种格式当另一种导入。
    return type == domain::ImportFileType::PlainText
           || type == domain::ImportFileType::Markdown
           || type == domain::ImportFileType::Html
           || type == domain::ImportFileType::Pdf
           || type == domain::ImportFileType::Docx
           || type == domain::ImportFileType::Epub;
}

} // namespace infra
} // namespace kf
