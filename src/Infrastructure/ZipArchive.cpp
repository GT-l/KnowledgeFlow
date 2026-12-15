#include "Infrastructure/ZipArchive.h"

#include <QtEndian>

#include "Infrastructure/DeflateDecoder.h"

namespace kf
{
namespace infra
{

namespace
{

constexpr quint32 kLocalHeaderSig = 0x04034b50;
constexpr quint32 kCentralHeaderSig = 0x02014b50;
constexpr quint32 kEocdSig = 0x06054b50;
constexpr quint16 kFlagEncrypted = 0x0001;
constexpr quint16 kMethodStored = 0;
constexpr quint16 kMethodDeflate = 8;
constexpr int kEocdMinSize = 22;
constexpr int kCommentMaxSize = 65535;

quint16 le16(const QByteArray &b, int offset)
{
    return qFromLittleEndian<quint16>(
        reinterpret_cast<const uchar *>(b.constData() + offset));
}

quint32 le32(const QByteArray &b, int offset)
{
    return qFromLittleEndian<quint32>(
        reinterpret_cast<const uchar *>(b.constData() + offset));
}

/// 从尾部倒查 EOCD：注释最长 65535 字节，签名可能在倒数第 22..65557 字节处。
int findEocd(const QByteArray &bytes)
{
    const int lowest = qMax(0, bytes.size() - kEocdMinSize - kCommentMaxSize);
    for (int pos = bytes.size() - kEocdMinSize; pos >= lowest; --pos)
    {
        if (pos >= 0 && static_cast<int>(bytes.size()) - pos >= kEocdMinSize
            && le32(bytes, pos) == kEocdSig)
            return pos;
    }
    return -1;
}

} // namespace

domain::AppError ZipArchive::fail(Failure kind, const QString &message)
{
    m_failure = kind;
    m_failureMessage = message;
    return domain::AppError(domain::ErrorCode::ParseError, message);
}

const ZipArchive::Entry *ZipArchive::find(const QString &name) const
{
    for (const Entry &entry : m_entries)
    {
        if (!entry.isDirectory && entry.name == name)
            return &entry;
    }
    return nullptr;
}

domain::AppError ZipArchive::open(const QByteArray &bytes, ZipArchive *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("ZipArchive::open: out is null"));
    out->m_failure = Failure::None;
    out->m_failureMessage.clear();
    out->m_bytes = bytes;
    out->m_entries.clear();

    const int eocd = findEocd(bytes);
    if (eocd < 0)
        return out->fail(Failure::Malformed, QStringLiteral("不是有效的 ZIP（找不到结束记录）"));

    const quint16 entriesOnDisk = le16(bytes, eocd + 8);
    const quint16 totalEntries = le16(bytes, eocd + 10);
    const quint32 centralSize = le32(bytes, eocd + 12);
    const quint32 centralOffset = le32(bytes, eocd + 16);

    // ZIP64 标记：条目数或偏移溢出，本项目明确不支持（20 MB 上限内极少出现）。
    if (totalEntries == 0xFFFF || centralOffset == 0xFFFFFFFF || centralSize == 0xFFFFFFFF)
        return out->fail(Failure::Malformed, QStringLiteral("不支持 ZIP64 容器"));
    if (entriesOnDisk != totalEntries)
        return out->fail(Failure::Malformed, QStringLiteral("ZIP 分卷不支持（条目跨盘）"));
    if (static_cast<qint64>(centralOffset) + centralSize > eocd)
        return out->fail(Failure::Malformed, QStringLiteral("ZIP 中央目录位置非法"));

    int pos = static_cast<int>(centralOffset);
    for (quint16 i = 0; i < totalEntries; ++i)
    {
        if (pos < 0 || pos + 46 > bytes.size())
            return out->fail(Failure::Malformed, QStringLiteral("ZIP 中央目录被截断"));
        if (le32(bytes, pos) != kCentralHeaderSig)
            return out->fail(Failure::Malformed, QStringLiteral("ZIP 中央目录签名损坏"));

        const quint16 flags = le16(bytes, pos + 8);
        const quint16 method = le16(bytes, pos + 10);
        const quint32 compressedSize = le32(bytes, pos + 20);
        const quint32 uncompressedSize = le32(bytes, pos + 24);
        const quint16 nameLen = le16(bytes, pos + 28);
        const quint16 extraLen = le16(bytes, pos + 30);
        const quint16 commentLen = le16(bytes, pos + 32);
        const quint32 localOffset = le32(bytes, pos + 42);
        const qint64 next = static_cast<qint64>(pos) + 46 + nameLen + extraLen + commentLen;
        if (next > bytes.size())
            return out->fail(Failure::Malformed, QStringLiteral("ZIP 中央目录条目名越界"));

        Entry entry;
        entry.flags = flags;
        entry.method = method;
        entry.compressedSize = compressedSize;
        entry.uncompressedSize = uncompressedSize;
        entry.localOffset = localOffset;
        entry.name = QString::fromUtf8(bytes.constData() + pos + 46, nameLen);
        entry.isDirectory = entry.name.endsWith(QLatin1Char('/'));
        out->m_entries.append(entry);
        pos = static_cast<int>(next);
    }

    return domain::AppError::ok();
}

QStringList ZipArchive::fileNames() const
{
    QStringList names;
    for (const Entry &entry : m_entries)
    {
        if (!entry.isDirectory)
            names.append(entry.name);
    }
    return names;
}

bool ZipArchive::contains(const QString &name) const
{
    return find(name) != nullptr;
}

domain::AppError ZipArchive::readFile(const QString &name, QByteArray *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("ZipArchive::readFile: out is null"));
    out->clear();
    m_failure = Failure::None;
    m_failureMessage.clear();

    const Entry *entry = find(name);
    if (!entry)
        return fail(Failure::EntryNotFound,
                    QStringLiteral("ZIP 中没有条目：%1").arg(name));
    if (entry->flags & kFlagEncrypted)
        return fail(Failure::Encrypted,
                    QStringLiteral("ZIP 条目已加密，本项目不解密：%1").arg(name));

    const qint64 header = entry->localOffset;
    if (header < 0 || header + 30 > m_bytes.size())
        return fail(Failure::Malformed, QStringLiteral("ZIP 本地头越界：%1").arg(name));
    if (le32(m_bytes, static_cast<int>(header)) != kLocalHeaderSig)
        return fail(Failure::Malformed, QStringLiteral("ZIP 本地头签名损坏：%1").arg(name));

    const int nameLen = le16(m_bytes, static_cast<int>(header) + 26);
    const int extraLen = le16(m_bytes, static_cast<int>(header) + 28);
    const qint64 dataOffset = header + 30 + nameLen + extraLen;
    const qint64 dataEnd = dataOffset + entry->compressedSize;
    if (dataEnd > m_bytes.size())
        return fail(Failure::Malformed, QStringLiteral("ZIP 条目数据被截断：%1").arg(name));

    const QByteArray payload = m_bytes.mid(static_cast<int>(dataOffset),
                                           static_cast<int>(entry->compressedSize));
    if (entry->method == kMethodStored)
    {
        if (static_cast<quint32>(payload.size()) != entry->uncompressedSize)
            return fail(Failure::Malformed, QStringLiteral("ZIP stored 条目大小不符：%1").arg(name));
        *out = payload;
        return domain::AppError::ok();
    }
    if (entry->method == kMethodDeflate)
    {
        const domain::AppError inflated =
            DeflateDecoder::inflateRaw(payload, DeflateDecoder::defaultMaxBytes(), out);
        if (!inflated.isOk())
            return fail(Failure::Malformed,
                        QStringLiteral("ZIP 条目解压失败：%1（%2）").arg(name, inflated.message()));
        if (entry->uncompressedSize != 0
            && static_cast<quint32>(out->size()) != entry->uncompressedSize)
            return fail(Failure::Malformed,
                        QStringLiteral("ZIP 条目解压大小不符：%1").arg(name));
        return domain::AppError::ok();
    }

    return fail(Failure::UnsupportedCompression,
                QStringLiteral("不支持的 ZIP 压缩方法 %1：%2")
                    .arg(entry->method)
                    .arg(name));
}

} // namespace infra
} // namespace kf
