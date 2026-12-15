#include "Infrastructure/DeflateDecoder.h"

#include <QList>

namespace kf
{
namespace infra
{

namespace
{

constexpr int kMaxBits = 15;
constexpr int kMaxLitCodes = 286;
constexpr int kMaxDistCodes = 30;
constexpr int kCodeLenCodes = 19;

constexpr int kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                              31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr int kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                               2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr int kDistBase[30] = {1,    2,    3,    4,    5,    7,     9,     13,    17,   25,
                               33,   49,   65,   97,   129,  193,   257,   385,   513,  769,
                               1025, 1537, 2049, 3073, 4097, 6145,  8193,  12289, 16385, 24577};
constexpr int kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
constexpr int kCodeLenOrder[kCodeLenCodes] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                              11, 4,  12, 3, 13, 2, 14, 1, 15};

/// 按位读取（DEFLATE 是 LSB-first 比特流）。
class BitReader
{
public:
    BitReader(const char *data, qint64 size) : m_data(data), m_size(size) {}

    bool bits(int need, quint32 *out)
    {
        quint32 value = 0;
        for (int i = 0; i < need; ++i)
        {
            if (m_bitCount == 0)
            {
                if (m_pos >= m_size)
                    return false;
                m_bitBuf = static_cast<quint8>(m_data[m_pos++]);
                m_bitCount = 8;
            }
            value |= static_cast<quint32>(m_bitBuf & 1) << i;
            m_bitBuf >>= 1;
            --m_bitCount;
        }
        *out = value;
        return true;
    }

    /// 丢弃当前字节剩余比特（stored 块必须从字节边界开始）。
    void alignToByte() { m_bitCount = 0; }

    bool readBytes(qint64 count, QByteArray *out)
    {
        if (count < 0 || m_pos + count > m_size)
            return false;
        out->append(m_data + m_pos, static_cast<int>(count));
        m_pos += count;
        return true;
    }

    bool peekU16(quint16 *out) const
    {
        if (m_pos + 2 > m_size)
            return false;
        *out = static_cast<quint16>(static_cast<quint8>(m_data[m_pos])
                                    | (static_cast<quint8>(m_data[m_pos + 1]) << 8));
        return true;
    }

    void skip(qint64 count) { m_pos += count; }
    qint64 position() const { return m_pos; }

private:
    const char *m_data = nullptr;
    qint64 m_size = 0;
    qint64 m_pos = 0;
    quint32 m_bitBuf = 0;
    int m_bitCount = 0;
};

/// 规范 Huffman 表（RFC 1951 §3.2.2），解码按 puff 的逐位比较法。
struct Huffman
{
    QList<int> count;   ///< count[len] = 该长度的码数
    QList<int> symbol;  ///< 按码长排序后的符号表

    /// @return false 表示码长集合非法（过订阅）。
    bool build(const QList<int> &lengths)
    {
        count = QList<int>(kMaxBits + 1, 0);
        for (int len : lengths)
        {
            if (len < 0 || len > kMaxBits)
                return false;
            ++count[len];
        }
        if (count[0] == lengths.size())
            return true; // 没有任何码：合法（例如没有距离码的块）

        int left = 1;
        for (int len = 1; len <= kMaxBits; ++len)
        {
            left <<= 1;
            left -= count[len];
            if (left < 0)
                return false;
        }

        QList<int> offsets(kMaxBits + 2, 0);
        for (int len = 1; len <= kMaxBits; ++len)
            offsets[len + 1] = offsets[len] + count[len];

        symbol = QList<int>(lengths.size(), 0);
        for (int sym = 0; sym < lengths.size(); ++sym)
        {
            const int len = lengths[sym];
            if (len != 0)
                symbol[offsets[len]++] = sym;
        }
        return true;
    }

    bool hasCodes() const { return !symbol.isEmpty(); }

    /// @return 解出的符号；失败返回 -1。
    int decode(BitReader &reader) const
    {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len <= kMaxBits; ++len)
        {
            quint32 bit = 0;
            if (!reader.bits(1, &bit))
                return -1;
            code |= static_cast<int>(bit);
            const int countAtLen = count[len];
            if (code - countAtLen < first)
                return symbol[index + (code - first)];
            index += countAtLen;
            first += countAtLen;
            first <<= 1;
            code <<= 1;
        }
        return -1;
    }
};

void buildFixedTables(Huffman *lit, Huffman *dist)
{
    QList<int> lengths(288, 8);
    for (int i = 144; i < 256; ++i)
        lengths[i] = 9;
    for (int i = 256; i < 280; ++i)
        lengths[i] = 7;
    lit->build(lengths);
    dist->build(QList<int>(kMaxDistCodes, 5));
}

bool readDynamicTables(BitReader &reader, Huffman *lit, Huffman *dist)
{
    quint32 hlit = 0;
    quint32 hdist = 0;
    quint32 hclen = 0;
    if (!reader.bits(5, &hlit) || !reader.bits(5, &hdist) || !reader.bits(4, &hclen))
        return false;

    const int nlen = static_cast<int>(hlit) + 257;
    const int ndist = static_cast<int>(hdist) + 1;
    const int ncode = static_cast<int>(hclen) + 4;
    if (nlen > kMaxLitCodes || ndist > kMaxDistCodes)
        return false;

    QList<int> codeLenLengths(kCodeLenCodes, 0);
    for (int i = 0; i < ncode; ++i)
    {
        quint32 value = 0;
        if (!reader.bits(3, &value))
            return false;
        codeLenLengths[kCodeLenOrder[i]] = static_cast<int>(value);
    }

    Huffman codeLenTable;
    if (!codeLenTable.build(codeLenLengths) || !codeLenTable.hasCodes())
        return false;

    QList<int> all(nlen + ndist, 0);
    int index = 0;
    while (index < nlen + ndist)
    {
        const int sym = codeLenTable.decode(reader);
        if (sym < 0)
            return false;
        if (sym < 16)
        {
            all[index++] = sym;
            continue;
        }

        int value = 0;
        int repeat = 0;
        quint32 extra = 0;
        if (sym == 16)
        {
            if (index == 0)
                return false;
            value = all[index - 1];
            if (!reader.bits(2, &extra))
                return false;
            repeat = 3 + static_cast<int>(extra);
        }
        else if (sym == 17)
        {
            if (!reader.bits(3, &extra))
                return false;
            repeat = 3 + static_cast<int>(extra);
        }
        else
        {
            if (!reader.bits(7, &extra))
                return false;
            repeat = 11 + static_cast<int>(extra);
        }
        if (index + repeat > nlen + ndist)
            return false;
        for (int i = 0; i < repeat; ++i)
            all[index++] = value;
    }

    if (all[256] == 0)
        return false; // 没有块结束码，流一定不完整

    const QList<int> litLengths = all.mid(0, nlen);
    const QList<int> distLengths = all.mid(nlen);
    if (!lit->build(litLengths))
        return false;

    bool distHasCodes = false;
    for (int len : distLengths)
        distHasCodes = distHasCodes || len != 0;
    if (distHasCodes && !dist->build(distLengths))
        return false;
    if (!distHasCodes)
        *dist = Huffman();
    return true;
}

domain::AppError parseError(const QString &message)
{
    return domain::AppError(domain::ErrorCode::ParseError, message);
}

} // namespace

/// 解码核心：data/size 指向裸 DEFLATE 数据（zlib 头由 inflateZlib 单独校验/跳过）。
static domain::AppError inflateCore(const char *data, qint64 size, qint64 maxBytes,
                                    QByteArray *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("inflate: out is null"));
    out->clear();
    if (maxBytes <= 0)
        maxBytes = DeflateDecoder::defaultMaxBytes();
    BitReader reader(data, size);
    bool last = false;
    while (!last)
    {
        quint32 final = 0;
        quint32 type = 0;
        if (!reader.bits(1, &final) || !reader.bits(2, &type))
            return parseError(QStringLiteral("DEFLATE 块头不完整"));
        last = final != 0;

        Huffman lit;
        Huffman dist;
        if (type == 0)
        {
            reader.alignToByte();
            quint16 len = 0;
            quint16 nlen = 0;
            if (!reader.peekU16(&len))
                return parseError(QStringLiteral("stored 块长度缺失"));
            reader.skip(2);
            if (!reader.peekU16(&nlen))
                return parseError(QStringLiteral("stored 块长度缺失"));
            reader.skip(2);
            if (static_cast<quint16>(~len & 0xFFFF) != nlen)
                return parseError(QStringLiteral("stored 块长度校验失败"));
            if (out->size() + len > maxBytes)
                return domain::AppError(domain::ErrorCode::OutOfCapacity,
                                        QStringLiteral("解压结果超过上限 %1 字节").arg(maxBytes));
            if (!reader.readBytes(len, out))
                return parseError(QStringLiteral("stored 块数据不完整"));
            continue;
        }
        if (type == 1)
        {
            buildFixedTables(&lit, &dist);
        }
        else if (type == 2)
        {
            if (!readDynamicTables(reader, &lit, &dist))
                return parseError(QStringLiteral("动态 Huffman 表非法"));
        }
        else
        {
            return parseError(QStringLiteral("DEFLATE 块类型 3 非法"));
        }

        for (;;)
        {
            const int sym = lit.decode(reader);
            if (sym < 0)
                return parseError(QStringLiteral("Huffman 解码失败（流被截断或损坏）"));
            if (sym < 256)
            {
                if (out->size() + 1 > maxBytes)
                    return domain::AppError(domain::ErrorCode::OutOfCapacity,
                                            QStringLiteral("解压结果超过上限 %1 字节").arg(maxBytes));
                out->append(static_cast<char>(sym));
                continue;
            }
            if (sym == 256)
                break;

            const int lenIndex = sym - 257;
            if (lenIndex >= 29)
                return parseError(QStringLiteral("长度码非法（%1）").arg(sym));
            quint32 extra = 0;
            if (kLenExtra[lenIndex] > 0 && !reader.bits(kLenExtra[lenIndex], &extra))
                return parseError(QStringLiteral("长度附加位不完整"));
            const int length = kLenBase[lenIndex] + static_cast<int>(extra);

            if (!dist.hasCodes())
                return parseError(QStringLiteral("出现回溯引用但没有距离码"));
            const int distSym = dist.decode(reader);
            if (distSym < 0 || distSym >= kMaxDistCodes)
                return parseError(QStringLiteral("距离码非法"));
            quint32 distExtra = 0;
            if (kDistExtra[distSym] > 0 && !reader.bits(kDistExtra[distSym], &distExtra))
                return parseError(QStringLiteral("距离附加位不完整"));
            const int distance = kDistBase[distSym] + static_cast<int>(distExtra);

            if (distance > out->size())
                return parseError(QStringLiteral("回溯距离越界（%1 > %2）")
                                      .arg(distance)
                                      .arg(out->size()));
            if (out->size() + length > maxBytes)
                return domain::AppError(domain::ErrorCode::OutOfCapacity,
                                        QStringLiteral("解压结果超过上限 %1 字节").arg(maxBytes));
            const int start = out->size() - distance;
            for (int i = 0; i < length; ++i)
                out->append(out->at(start + i)); // 允许重叠复制（run-length 依赖）
        }
    }

    return domain::AppError::ok();
}

domain::AppError DeflateDecoder::inflateZlib(const QByteArray &in, qint64 maxBytes,
                                             QByteArray *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("inflateZlib: out is null"));
    if (in.size() < 2)
        return parseError(QStringLiteral("zlib 流过短（%1 字节）").arg(in.size()));

    const quint8 cmf = static_cast<quint8>(in.at(0));
    const quint8 flg = static_cast<quint8>(in.at(1));
    if ((cmf & 0x0F) != 8)
        return parseError(QStringLiteral("不是 zlib/deflate 流（CM=%1）").arg(cmf & 0x0F));
    if ((cmf >> 4) > 7)
        return parseError(QStringLiteral("zlib 窗口大小非法（CINFO=%1）").arg(cmf >> 4));
    if (((static_cast<int>(cmf) << 8) | flg) % 31 != 0)
        return parseError(QStringLiteral("zlib 头校验失败"));
    if (flg & 0x20)
        return parseError(QStringLiteral("不支持预置字典（FDICT）"));

    return inflateCore(in.constData() + 2, in.size() - 2, maxBytes, out);
}

domain::AppError DeflateDecoder::inflateRaw(const QByteArray &in, qint64 maxBytes,
                                            QByteArray *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("inflateRaw: out is null"));
    // raw DEFLATE 没有 zlib 头，直接从字节 0 开始解码。
    return inflateCore(in.constData(), in.size(), maxBytes, out);
}

} // namespace infra
} // namespace kf
