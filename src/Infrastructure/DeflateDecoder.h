#pragma once

#include <QByteArray>
#include <QtGlobal>

#include "Domain/AppError.h"

namespace kf
{
namespace infra
{

/**
 * @brief C02 零依赖 zlib(DEFLATE) 解码器。
 *
 * PDF 的 `/Filter /FlateDecode` 流是 zlib 格式（RFC 1950 头 + RFC 1951 DEFLATE）。
 * 项目坚持零第三方依赖（A07 为此弃用 cppjieba），且 `qUncompress` 要求前置 4 字节
 * 已知长度——而 PDF 流不记录解压后长度，因此这里按 RFC 1951 自行实现。
 *
 * 口径：
 *  - 只做**解压**，不做压缩；
 *  - 支持 stored / 固定 Huffman / 动态 Huffman 三种块；
 *  - 校验 zlib 头（CM=8、CINFO<=7、CMF*256+FLG 能被 31 整除），不支持预置字典（FDICT）；
 *  - **不校验 Adler-32**（部分 PDF 产出器写错校验和，校验会把可读文档误判为损坏）；
 *  - 输出超过 `maxBytes` 立即中止并返回 OutOfCapacity，防止解压炸弹。
 */
class DeflateDecoder
{
public:
    /// 解压 zlib 流（RFC 1950 头 + RFC 1951 数据，PDF /FlateDecode 用）。
    /// 失败返回 ParseError / OutOfCapacity，错误信息说明具体原因。
    static domain::AppError inflateZlib(const QByteArray &in, qint64 maxBytes,
                                        QByteArray *out);

    /// C03：解压 **raw DEFLATE**（RFC 1951，无 zlib 头，ZIP 条目压缩方法 8 用）。
    /// 与 inflateZlib 共用同一解码核心，只是不校验/跳过 2 字节 zlib 头。
    static domain::AppError inflateRaw(const QByteArray &in, qint64 maxBytes,
                                       QByteArray *out);

    /// 默认上限（64 MB）：足够覆盖正常 PDF 内容流与 ZIP 条目，又能挡住解压炸弹。
    static constexpr qint64 defaultMaxBytes() { return 64LL * 1024 * 1024; }
};

} // namespace infra
} // namespace kf
