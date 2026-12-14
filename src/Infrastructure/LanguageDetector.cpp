#include "LanguageDetector.h"

namespace kf
{
namespace infra
{

namespace
{

bool isCjkCodePoint(uint u)
{
    // CJK 统一表意文字（基本区 + 扩展 A + 兼容区）
    if (u >= 0x4E00 && u <= 0x9FFF)
        return true;
    if (u >= 0x3400 && u <= 0x4DBF)
        return true;
    if (u >= 0xF900 && u <= 0xFAFF)
        return true;
    // 扩展 B 及以上：UTF-16 中表现为代理对，用完整码点判断。
    if (u >= 0x20000 && u <= 0x2FA1F)
        return true;
    return false;
}

} // namespace

bool LanguageDetector::isCjkChar(QChar ch)
{
    return isCjkCodePoint(ch.unicode());
}

int LanguageDetector::cjkCharLength(const QString &text, int index)
{
    if (index < 0 || index >= text.size())
        return 0;
    const QChar ch = text.at(index);
    if (ch.isHighSurrogate() && index + 1 < text.size() && text.at(index + 1).isLowSurrogate())
    {
        const uint codePoint = QChar::surrogateToUcs4(ch, text.at(index + 1));
        return isCjkCodePoint(codePoint) ? 2 : 0;
    }
    return isCjkCodePoint(ch.unicode()) ? 1 : 0;
}

int LanguageDetector::cjkCount(const QString &text)
{
    int count = 0;
    for (int i = 0; i < text.size(); ++i)
    {
        const QChar ch = text.at(i);
        if (ch.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate())
        {
            const uint codePoint = QChar::surrogateToUcs4(ch, text.at(i + 1));
            if (isCjkCodePoint(codePoint))
                ++count;
            ++i; // 代理对只算一个字符
            continue;
        }
        if (isCjkCodePoint(ch.unicode()))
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
