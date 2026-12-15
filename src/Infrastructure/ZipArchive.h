#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include "Domain/AppError.h"

namespace kf
{
namespace infra
{

/**
 * @brief C03 零依赖 ZIP 容器读取器（DOCX / EPUB 都是 ZIP）。
 *
 * 只做「打开中央目录 + 按名字读条目」，不写 ZIP、不递归目录、不处理 ZIP64。
 * 与 PDF 抽取器同一原则：拿不到就明确失败，不返回残缺内容冒充成功。
 *
 * 口径：
 *  - 以 **中央目录** 为准（本地头的名称/大小可能被 data descriptor 置 0）；
 *  - 支持压缩方法 0（stored）与 8（raw DEFLATE）；其余明确 UnsupportedCompression；
 *  - general purpose flag 的加密位一律明确拒绝（本项目不解密）；
 *  - 解压上限 64 MB，防解压炸弹；超 20 MB 的原始包已在导入层拦截。
 */
class ZipArchive
{
public:
    enum class Failure
    {
        None,
        Malformed,              ///< 不是 ZIP / 结构损坏 / ZIP64
        Encrypted,              ///< 条目加密
        UnsupportedCompression, ///< 压缩方法不支持（如 bzip2 / LZMA）
        EntryNotFound,          ///< 指定条目不存在
        TooLarge                ///< 解压后超过上限
    };

    /// 打开 ZIP：解析 EOCD 与中央目录。失败原因见 failure()。
    static domain::AppError open(const QByteArray &bytes, ZipArchive *out);

    /// 按 **区分大小写** 的完整路径读条目内容（如 "word/document.xml"）。
    domain::AppError readFile(const QString &name, QByteArray *out);

    QStringList fileNames() const;
    bool contains(const QString &name) const;

    Failure failure() const { return m_failure; }
    QString failureMessage() const { return m_failureMessage; }

private:
    struct Entry
    {
        QString name;
        quint16 method = 0;
        quint16 flags = 0;
        quint32 compressedSize = 0;
        quint32 uncompressedSize = 0;
        quint32 localOffset = 0;
        bool isDirectory = false;
    };

    QByteArray m_bytes;
    QList<Entry> m_entries;
    Failure m_failure = Failure::None;
    QString m_failureMessage;

    domain::AppError fail(Failure kind, const QString &message);
    const Entry *find(const QString &name) const;
};

} // namespace infra
} // namespace kf
