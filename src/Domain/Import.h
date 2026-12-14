#pragma once

#include <QString>
#include <QtGlobal>

namespace kf
{
namespace domain
{

/**
 * @brief C01 导入任务状态机：queued → running → completed | failed | cancelled。
 *
 * 只有 queued 可以执行；failed / cancelled 可以 retry（回到 queued，attempts+1）；
 * completed 是终态。取消只对 queued / running 有效。
 */
enum class ImportState
{
    Queued = 0,
    Running,
    Completed,
    Failed,
    Cancelled
};

inline QString importStateToString(ImportState state)
{
    switch (state)
    {
    case ImportState::Queued:    return QStringLiteral("queued");
    case ImportState::Running:   return QStringLiteral("running");
    case ImportState::Completed: return QStringLiteral("completed");
    case ImportState::Failed:    return QStringLiteral("failed");
    case ImportState::Cancelled: return QStringLiteral("cancelled");
    }
    return QStringLiteral("queued");
}

inline ImportState importStateFromString(const QString &text)
{
    if (text == QStringLiteral("running"))   return ImportState::Running;
    if (text == QStringLiteral("completed")) return ImportState::Completed;
    if (text == QStringLiteral("failed"))    return ImportState::Failed;
    if (text == QStringLiteral("cancelled")) return ImportState::Cancelled;
    return ImportState::Queued;
}

/// 文件类型。**魔数优先于扩展名**：伪装扩展名不得把二进制当文本导入。
enum class ImportFileType
{
    Unknown = 0,
    PlainText,
    Markdown,
    Html,
    Pdf,
    Docx,
    Epub
};

inline QString importFileTypeToString(ImportFileType type)
{
    switch (type)
    {
    case ImportFileType::PlainText: return QStringLiteral("txt");
    case ImportFileType::Markdown:  return QStringLiteral("markdown");
    case ImportFileType::Html:      return QStringLiteral("html");
    case ImportFileType::Pdf:       return QStringLiteral("pdf");
    case ImportFileType::Docx:      return QStringLiteral("docx");
    case ImportFileType::Epub:      return QStringLiteral("epub");
    case ImportFileType::Unknown:   break;
    }
    return QStringLiteral("unknown");
}

inline ImportFileType importFileTypeFromString(const QString &text)
{
    if (text == QStringLiteral("txt"))      return ImportFileType::PlainText;
    if (text == QStringLiteral("markdown")) return ImportFileType::Markdown;
    if (text == QStringLiteral("html"))     return ImportFileType::Html;
    if (text == QStringLiteral("pdf"))      return ImportFileType::Pdf;
    if (text == QStringLiteral("docx"))     return ImportFileType::Docx;
    if (text == QStringLiteral("epub"))     return ImportFileType::Epub;
    return ImportFileType::Unknown;
}

/// 失败原因分类（必须落库，界面才能告诉用户「到底为什么没导进来」）。
enum class ImportError
{
    None = 0,
    FileNotFound,          ///< 路径不存在
    PermissionDenied,      ///< 无读取权限
    TooLarge,              ///< 超过单文件上限
    UnsupportedFormat,     ///< 类型不支持（含伪装扩展名、二进制内容）
    EncodingUnsupported,   ///< 编码无法识别/解码失败
    Encrypted,             ///< C02：PDF 加密（本项目不解密，明确拒绝）
    NoTextLayer,           ///< C02：PDF 没有文本层（扫描件/纯图片），抽不出正文
    ParseFailed,           ///< 解析器报错或产出空正文
    Duplicate,             ///< 路径或内容重复
    Cancelled,             ///< 用户取消
    DatabaseError
};

inline QString importErrorToString(ImportError error)
{
    switch (error)
    {
    case ImportError::None:                return QStringLiteral("none");
    case ImportError::FileNotFound:        return QStringLiteral("file_not_found");
    case ImportError::PermissionDenied:    return QStringLiteral("permission_denied");
    case ImportError::TooLarge:            return QStringLiteral("too_large");
    case ImportError::UnsupportedFormat:   return QStringLiteral("unsupported_format");
    case ImportError::EncodingUnsupported: return QStringLiteral("encoding_unsupported");
    case ImportError::Encrypted:           return QStringLiteral("encrypted");
    case ImportError::NoTextLayer:         return QStringLiteral("no_text_layer");
    case ImportError::ParseFailed:         return QStringLiteral("parse_failed");
    case ImportError::Duplicate:           return QStringLiteral("duplicate");
    case ImportError::Cancelled:           return QStringLiteral("cancelled");
    case ImportError::DatabaseError:       return QStringLiteral("database_error");
    }
    return QStringLiteral("none");
}

inline ImportError importErrorFromString(const QString &text)
{
    if (text == QStringLiteral("file_not_found"))        return ImportError::FileNotFound;
    if (text == QStringLiteral("permission_denied"))     return ImportError::PermissionDenied;
    if (text == QStringLiteral("too_large"))             return ImportError::TooLarge;
    if (text == QStringLiteral("unsupported_format"))    return ImportError::UnsupportedFormat;
    if (text == QStringLiteral("encoding_unsupported"))  return ImportError::EncodingUnsupported;
    if (text == QStringLiteral("encrypted"))             return ImportError::Encrypted;
    if (text == QStringLiteral("no_text_layer"))         return ImportError::NoTextLayer;
    if (text == QStringLiteral("parse_failed"))          return ImportError::ParseFailed;
    if (text == QStringLiteral("duplicate"))             return ImportError::Duplicate;
    if (text == QStringLiteral("cancelled"))             return ImportError::Cancelled;
    if (text == QStringLiteral("database_error"))        return ImportError::DatabaseError;
    return ImportError::None;
}

/// 一次导入任务（schema v16 `import_jobs`）。
struct ImportJob
{
    qint64 id = 0;
    qint64 subjectId = 0;
    QString filePath;
    QString fileName;
    ImportFileType fileType = ImportFileType::Unknown;
    ImportState state = ImportState::Queued;
    ImportError errorCode = ImportError::None;
    QString errorMessage;
    qint64 resourceId = 0;      ///< 成功导入后的资料 id（重复导入时指向已有资料或为 0）
    bool duplicate = false;     ///< 内容/路径重复：算完成，但明确标注
    int attempts = 0;
    qint64 bytes = 0;
    QString createdAt;
    QString updatedAt;
};

} // namespace domain
} // namespace kf
