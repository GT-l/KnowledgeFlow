#pragma once

#include <QByteArray>
#include <QString>

#include "Domain/Import.h"

namespace kf
{
namespace infra
{

/**
 * @brief C01 本地文件类型识别（魔数优先于扩展名）。
 *
 * 伪装扩展名（把 PDF 改名成 .txt）必须被识破：把二进制当文本导入会污染知识库，
 * 而且失败发生在更晚、更难排查的环节。
 */
struct DetectedFileType
{
    domain::ImportFileType type = domain::ImportFileType::Unknown;
    bool extensionMismatch = false; ///< 魔数与扩展名不一致
    bool binary = false;            ///< 含 NUL 且无 BOM：按二进制处理
    QString reason;                 ///< 人话解释（含识别依据）
};

class FileTypeDetector
{
public:
    /// @param head 文件开头若干字节（建议 ≥ 512）。
    static DetectedFileType detect(const QString &fileName, const QByteArray &head);

    /// C01 已支持直接导入的类型（TXT / Markdown / HTML）。
    static bool isSupportedForImport(domain::ImportFileType type);
};

} // namespace infra
} // namespace kf
