#pragma once

#include <QString>

#include "Domain/Nlp.h"

namespace kf
{
namespace infra
{

/**
 * @brief A07 语言识别（基于字符分布的确定性启发式，不依赖外部服务）。
 *
 * 判定规则：
 *  - 统计 CJK 表意文字数 c 与拉丁字母数 l（忽略空白与数字）。
 *  - c == 0 且 l == 0 → Unknown
 *  - c >= l → Chinese
 *  - l > c 且 c * 4 >= l → Mixed（少量中文夹在英文中）
 *  - 其余 → English
 */
class LanguageDetector
{
public:
    static domain::NlpLanguage detect(const QString &text);
    static int cjkCount(const QString &text);
    static int latinCount(const QString &text);
    /// 单个 UTF-16 单元是否落在 CJK 区（BMP 口径，不含扩展 B 及以上）。
    static bool isCjkChar(QChar ch);

    /// FIX-04 F-25：text[index] 起的一个 CJK 字符占用多少 UTF-16 单元。
    /// 返回 2 表示代理对（CJK 扩展 B 及以上，如 U+20000），1 表示 BMP 单字，
    /// 0 表示该位置不是 CJK。分词器必须用它推进，不得自己判断代理对，
    /// 否则两处码点口径会不一致（扩展 B 字符被丢掉或切开）。
    static int cjkCharLength(const QString &text, int index);
};

} // namespace infra
} // namespace kf
