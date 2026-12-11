#include "LanguageDetector.h"

namespace kf
{
namespace infra
{

bool LanguageDetector::isCjkChar(QChar ch)
{
    const ushort u = ch.unicode();
    // CJK 统一表意文字（基本区 + 扩展 A + 兼容区）
    if (u >= 0x4E00 && u <= 0x9FFF)
        return true;
    if (u >= 0x3400 && u <= 0x4DBF)
        return true;
    if (u >= 0xF900 && u <= 0xFAFF)
        return true;
    // 扩展 B 及以上（代理对，high surrogate 区间）
    if (u >= 0x20000 && u <= 0x2A6DF)
        return true;
    return false;
}

int LanguageDetector::cjkCount(const QString &text)
{
    int count = 0;
    for (const QChar ch : text)
    {
        if (isCjkChar(ch))
            ++count;
    }
    return count;
}

int LanguageDetector::latinCount(const QString &text)
{
    int count = 0;
    for (const QChar ch : text)
    {
        if (ch.isLetter() && !isCjkChar(ch))
            ++count;
    }
    return count;
}

domain::NlpLanguage LanguageDetector::detect(const QString &text)
{
    const int cjk = cjkCount(text);
    const int latin = latinCount(text);
    if (cjk == 0 && latin == 0)
        return domain::NlpLanguage::Unknown;
    if (cjk >= latin)
        return domain::NlpLanguage::Chinese;
    if (cjk * 4 >= latin)
        return domain::NlpLanguage::Mixed;
    return domain::NlpLanguage::English;
}

} // namespace infra
} // namespace kf
