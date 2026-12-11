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
    static bool isCjkChar(QChar ch);
};

} // namespace infra
} // namespace kf
