#include "Infrastructure/PdfTextExtractor.h"

#include <QHash>
#include <QMap>
#include <QSet>
#include <QStringList>

#include <algorithm>

#include "Infrastructure/DeflateDecoder.h"

namespace kf
{
namespace infra
{

namespace
{

constexpr int kMaxDepth = 32;
constexpr int kMaxPages = 5000;
constexpr int kMaxOutlineEntries = 5000;
constexpr qint64 kMaxStreamBytes = 64LL * 1024 * 1024;

// ---------------------------------------------------------------- 值模型

struct Value
{
    enum class Type
    {
        Null,
        Bool,
        Number,
        Name,
        String,
        Array,
        Dict,
        Ref
    };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    QByteArray bytes;              ///< Name / String 的原始字节
    QList<Value> array;
    QMap<QByteArray, Value> dict;
    int refNum = 0;
    int refGen = 0;
};

bool isSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\0';
}

bool isDelimiter(char c)
{
    return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']'
           || c == '{' || c == '}' || c == '/' || c == '%';
}

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

int hexValue(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// ---------------------------------------------------------------- 词法

struct Token
{
    enum class Kind
    {
        End,
        Number,
        Name,
        LiteralString,
        HexString,
        ArrayOpen,
        ArrayClose,
        DictOpen,
        DictClose,
        Keyword
    };

    Kind kind = Kind::End;
    double number = 0;
    QByteArray bytes;
};

/// PDF 词法分析（对象与内容流共用）。
struct Lexer
{
    const char *data = nullptr;
    qint64 size = 0;
    qint64 pos = 0;

    void skipSpace()
    {
        while (pos < size)
        {
            const char c = data[pos];
            if (isSpace(c))
            {
                ++pos;
                continue;
            }
            if (c == '%')
            {
                while (pos < size && data[pos] != '\n' && data[pos] != '\r')
                    ++pos;
                continue;
            }
            break;
        }
    }

    Token next()
    {
        Token token;
        skipSpace();
        if (pos >= size)
            return token;

        const char c = data[pos];
        if (c == '(')
        {
            token.kind = Token::Kind::LiteralString;
            token.bytes = readLiteralString();
            return token;
        }
        if (c == '<')
        {
            if (pos + 1 < size && data[pos + 1] == '<')
            {
                pos += 2;
                token.kind = Token::Kind::DictOpen;
                return token;
            }
            token.kind = Token::Kind::HexString;
            token.bytes = readHexString();
            return token;
        }
        if (c == '>')
        {
            if (pos + 1 < size && data[pos + 1] == '>')
            {
                pos += 2;
                token.kind = Token::Kind::DictClose;
                return token;
            }
            ++pos; // 孤立 '>'：跳过
            return next();
        }
        if (c == '[')
        {
            ++pos;
            token.kind = Token::Kind::ArrayOpen;
            return token;
        }
        if (c == ']')
        {
            ++pos;
            token.kind = Token::Kind::ArrayClose;
            return token;
        }
        if (c == '/')
        {
            ++pos;
            token.kind = Token::Kind::Name;
            token.bytes = readName();
            return token;
        }
        if (isDigit(c) || c == '+' || c == '-' || c == '.')
        {
            const qint64 start = pos;
            while (pos < size)
            {
                const char d = data[pos];
                if (isDigit(d) || d == '+' || d == '-' || d == '.' || d == 'e' || d == 'E')
                    ++pos;
                else
                    break;
            }
            token.kind = Token::Kind::Number;
            token.number = QByteArray(data + start, static_cast<int>(pos - start)).toDouble();
            return token;
        }

        const qint64 start = pos;
        while (pos < size && !isSpace(data[pos]) && !isDelimiter(data[pos]))
            ++pos;
        if (pos == start)
            ++pos; // 孤立分隔符：跳过，避免死循环
        token.kind = Token::Kind::Keyword;
        token.bytes = QByteArray(data + start, static_cast<int>(pos - start));
        return token;
    }

    QByteArray readName()
    {
        QByteArray name;
        while (pos < size)
        {
            const char c = data[pos];
            if (isSpace(c) || isDelimiter(c))
                break;
            if (c == '#' && pos + 2 < size)
            {
                const int hi = hexValue(data[pos + 1]);
                const int lo = hexValue(data[pos + 2]);
                if (hi >= 0 && lo >= 0)
                {
                    name.append(static_cast<char>((hi << 4) | lo));
                    pos += 3;
                    continue;
                }
            }
            name.append(c);
            ++pos;
        }
        return name;
    }

    QByteArray readLiteralString()
    {
        QByteArray out;
        int depth = 0;
        ++pos; // 跳过 '('
        while (pos < size)
        {
            const char c = data[pos++];
            if (c == '\\')
            {
                if (pos >= size)
                    break;
                const char e = data[pos++];
                switch (e)
                {
                case 'n': out.append('\n'); break;
                case 'r': out.append('\r'); break;
                case 't': out.append('\t'); break;
                case 'b': out.append('\b'); break;
                case 'f': out.append('\f'); break;
                case '(': out.append('('); break;
                case ')': out.append(')'); break;
                case '\\': out.append('\\'); break;
                case '\r':
                    if (pos < size && data[pos] == '\n')
                        ++pos;
                    break; // 行续接
                case '\n': break;     // 行续接
                default:
                    if (e >= '0' && e <= '7')
                    {
                        int value = e - '0';
                        for (int i = 0; i < 2 && pos < size; ++i)
                        {
                            const char d = data[pos];
                            if (d < '0' || d > '7')
                                break;
                            value = value * 8 + (d - '0');
                            ++pos;
                        }
                        out.append(static_cast<char>(value & 0xFF));
                    }
                    else
                    {
                        out.append(e);
                    }
                    break;
                }
                continue;
            }
            if (c == '(')
            {
                ++depth;
                out.append(c);
                continue;
            }
            if (c == ')')
            {
                if (depth == 0)
                    break;
                --depth;
                out.append(c);
                continue;
            }
            out.append(c);
        }
        return out;
    }

    QByteArray readHexString()
    {
        QByteArray out;
        ++pos; // 跳过 '<'
        int high = -1;
        while (pos < size)
        {
            const char c = data[pos++];
            if (c == '>')
                break;
            const int value = hexValue(c);
            if (value < 0)
                continue; // 忽略空白等
            if (high < 0)
            {
                high = value;
            }
            else
            {
                out.append(static_cast<char>((high << 4) | value));
                high = -1;
            }
        }
        if (high >= 0)
            out.append(static_cast<char>(high << 4));
        return out;
    }
};

/// 解析一个 PDF 值（对象/数组/字典/引用）。失败返回 false。
bool parseValue(Lexer &lexer, Value *out, int depth = 0)
{
    if (!out || depth > kMaxDepth)
        return false;
    *out = Value();
    const Lexer saved = lexer;
    const Token token = lexer.next();
    switch (token.kind)
    {
    case Token::Kind::End:
        return false;
    case Token::Kind::Number:
    {
        // 「N G R」是间接引用：前瞻两个 token，不是就回退。
        const Lexer afterNumber = lexer;
        const Token second = lexer.next();
        if (second.kind == Token::Kind::Number)
        {
            const Token third = lexer.next();
            if (third.kind == Token::Kind::Keyword && third.bytes == QByteArrayLiteral("R"))
            {
                out->type = Value::Type::Ref;
                out->refNum = static_cast<int>(token.number);
                out->refGen = static_cast<int>(second.number);
                return true;
            }
        }
        lexer = afterNumber;
        out->type = Value::Type::Number;
        out->number = token.number;
        return true;
    }
    case Token::Kind::Name:
        out->type = Value::Type::Name;
        out->bytes = token.bytes;
        return true;
    case Token::Kind::LiteralString:
    case Token::Kind::HexString:
        out->type = Value::Type::String;
        out->bytes = token.bytes;
        return true;
    case Token::Kind::ArrayOpen:
    {
        out->type = Value::Type::Array;
        for (;;)
        {
            const Lexer before = lexer;
            const Token peek = lexer.next();
            if (peek.kind == Token::Kind::End)
                return false;
            if (peek.kind == Token::Kind::ArrayClose)
                return true;
            lexer = before;
            Value item;
            if (!parseValue(lexer, &item, depth + 1))
                return false;
            out->array.append(item);
        }
    }
    case Token::Kind::DictOpen:
    {
        out->type = Value::Type::Dict;
        for (;;)
        {
            const Token key = lexer.next();
            if (key.kind == Token::Kind::End)
                return false;
            if (key.kind == Token::Kind::DictClose)
                return true;
            if (key.kind != Token::Kind::Name)
                continue; // 容错：跳过异常 key
            Value item;
            if (!parseValue(lexer, &item, depth + 1))
                return false;
            out->dict.insert(key.bytes, item);
        }
    }
    case Token::Kind::Keyword:
        if (token.bytes == QByteArrayLiteral("true") || token.bytes == QByteArrayLiteral("false"))
        {
            out->type = Value::Type::Bool;
            out->boolean = token.bytes == QByteArrayLiteral("true");
            return true;
        }
        out->type = Value::Type::Null;
        return true;
    case Token::Kind::ArrayClose:
    case Token::Kind::DictClose:
        lexer = saved;
        return false;
    }
    return false;
}

// ---------------------------------------------------------------- 对象

struct PdfObject
{
    int num = 0;
    int gen = 0;
    QMap<QByteArray, Value> dict;
    bool hasStream = false;
    QByteArray stream; ///< 未解码的原始字节
};

const Value *dictValue(const QMap<QByteArray, Value> &dict, const char *key)
{
    const auto it = dict.constFind(QByteArray(key));
    return it == dict.constEnd() ? nullptr : &it.value();
}

// ---------------------------------------------------------------- 编码表

/// CP1252（WinAnsiEncoding）0x80–0x9F 映射；返回 0 表示该码位未定义。
QChar winAnsiHigh(quint8 code)
{
    static const ushort kTable[32] = {
        0x20AC, 0x0000, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x0000, 0x017D, 0x0000,
        0x0000, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x0000, 0x017E, 0x0178};
    if (code < 0x80 || code > 0x9F)
        return QChar(0);
    return QChar(kTable[code - 0x80]);
}

/// MacRomanEncoding 0x80–0xFF。
QChar macRomanHigh(quint8 code)
{
    static const ushort kTable[128] = {
        0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1,
        0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5, 0x00E7, 0x00E9, 0x00E8,
        0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3,
        0x00F2, 0x00F4, 0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC,
        0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6, 0x00DF,
        0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8,
        0x221E, 0x00B1, 0x2264, 0x2265, 0x00A5, 0x00B5, 0x2202, 0x2211,
        0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8,
        0x00BF, 0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB,
        0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5, 0x0152, 0x0153,
        0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA,
        0x00FF, 0x0178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02,
        0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1,
        0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4,
        0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9, 0x0131, 0x02C6, 0x02DC,
        0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7};
    if (code < 0x80)
        return QChar(0);
    return QChar(kTable[code - 0x80]);
}

/// PDF 文本字符串（书签标题等）：UTF-16 BOM 优先，否则按 Latin-1。
QString decodeTextString(const QByteArray &bytes)
{
    if (bytes.size() >= 2)
    {
        const quint8 b0 = static_cast<quint8>(bytes.at(0));
        const quint8 b1 = static_cast<quint8>(bytes.at(1));
        if (b0 == 0xFE && b1 == 0xFF)
        {
            QString out;
            for (int i = 2; i + 1 < bytes.size(); i += 2)
            {
                const ushort unit = static_cast<ushort>((static_cast<quint8>(bytes.at(i)) << 8)
                                                        | static_cast<quint8>(bytes.at(i + 1)));
                out.append(QChar(unit));
            }
            return out;
        }
        if (b0 == 0xFF && b1 == 0xFE)
        {
            QString out;
            for (int i = 2; i + 1 < bytes.size(); i += 2)
            {
                const ushort unit = static_cast<ushort>((static_cast<quint8>(bytes.at(i + 1)) << 8)
                                                        | static_cast<quint8>(bytes.at(i)));
                out.append(QChar(unit));
            }
            return out;
        }
    }
    return QString::fromLatin1(bytes);
}

/// CMap 的目标串（UTF-16BE 码元序列）。
QString decodeUtf16BE(const QByteArray &bytes)
{
    QString out;
    for (int i = 0; i + 1 < bytes.size(); i += 2)
    {
        const ushort unit = static_cast<ushort>((static_cast<quint8>(bytes.at(i)) << 8)
                                                | static_cast<quint8>(bytes.at(i + 1)));
        out.append(QChar(unit));
    }
    if (bytes.size() == 1)
        out.append(QChar(static_cast<quint8>(bytes.at(0))));
    return out;
}

quint32 hexToCode(const QByteArray &bytes)
{
    quint32 code = 0;
    for (char c : bytes)
        code = (code << 8) | static_cast<quint8>(c);
    return code;
}

// ---------------------------------------------------------------- 字体

struct FontInfo
{
    bool composite = false;
    int codeBytes = 1;
    bool sawCodeSpace = false;   ///< CMap 里出现过 codespacerange
    bool hasToUnicode = false;
    QHash<quint32, QString> toUnicode;
    QByteArray encoding;        ///< WinAnsiEncoding / MacRomanEncoding / StandardEncoding / 空
    bool unsupported = false;
    QString unsupportedReason;
};

/// 解析 /ToUnicode CMap（bfchar / bfrange / codespacerange）。
void parseCMap(const QByteArray &data, FontInfo *font)
{
    Lexer lexer{data.constData(), data.size(), 0};
    for (;;)
    {
        const Token token = lexer.next();
        if (token.kind == Token::Kind::End)
            break;
        if (token.kind != Token::Kind::Keyword)
            continue;

        const QByteArray keyword = token.bytes;
        if (keyword == QByteArrayLiteral("begincodespacerange"))
        {
            for (;;)
            {
                const Token t = lexer.next();
                if (t.kind == Token::Kind::End)
                    break;
                if (t.kind == Token::Kind::Keyword && t.bytes == QByteArrayLiteral("endcodespacerange"))
                    break;
                if (t.kind == Token::Kind::HexString && t.bytes.size() >= 1)
                {
                    font->codeBytes = qMax(font->codeBytes, t.bytes.size());
                    font->sawCodeSpace = true;
                }
            }
        }
        else if (keyword == QByteArrayLiteral("beginbfchar"))
        {
            QList<QByteArray> pending;
            for (;;)
            {
                const Token t = lexer.next();
                if (t.kind == Token::Kind::End)
                    break;
                if (t.kind == Token::Kind::Keyword && t.bytes == QByteArrayLiteral("endbfchar"))
                    break;
                if (t.kind == Token::Kind::HexString)
                {
                    pending.append(t.bytes);
                    if (pending.size() == 2)
                    {
                        font->toUnicode.insert(hexToCode(pending.at(0)),
                                               decodeUtf16BE(pending.at(1)));
                        pending.clear();
                    }
                }
            }
        }
        else if (keyword == QByteArrayLiteral("beginbfrange"))
        {
            QList<QByteArray> pending;
            bool inArray = false;
            QList<QByteArray> arrayTargets;
            for (;;)
            {
                const Token t = lexer.next();
                if (t.kind == Token::Kind::End)
                    break;
                if (t.kind == Token::Kind::Keyword && t.bytes == QByteArrayLiteral("endbfrange"))
                    break;
                if (t.kind == Token::Kind::ArrayOpen)
                {
                    inArray = true;
                    arrayTargets.clear();
                    continue;
                }
                if (t.kind == Token::Kind::ArrayClose)
                {
                    inArray = false;
                    const quint32 start = hexToCode(pending.value(0));
                    const quint32 end = hexToCode(pending.value(1));
                    for (int i = 0; i < arrayTargets.size(); ++i)
                    {
                        const quint32 code = start + static_cast<quint32>(i);
                        if (code > end)
                            break;
                        font->toUnicode.insert(code, decodeUtf16BE(arrayTargets.at(i)));
                    }
                    pending.clear();
                    continue;
                }
                if (t.kind != Token::Kind::HexString)
                    continue;
                if (inArray)
                {
                    arrayTargets.append(t.bytes);
                    continue;
                }
                pending.append(t.bytes);
                if (pending.size() == 3)
                {
                    const quint32 start = hexToCode(pending.at(0));
                    const quint32 end = hexToCode(pending.at(1));
                    const QString base = decodeUtf16BE(pending.at(2));
                    for (quint32 code = start; code <= end && code - start < 65536; ++code)
                    {
                        QString mapped = base;
                        if (!mapped.isEmpty())
                        {
                            const ushort last = mapped.at(mapped.size() - 1).unicode();
                            mapped.chop(1);
                            mapped.append(QChar(static_cast<ushort>(last + (code - start))));
                        }
                        font->toUnicode.insert(code, mapped);
                    }
                    pending.clear();
                }
            }
        }
    }
    font->hasToUnicode = !font->toUnicode.isEmpty();
    if (font->codeBytes > 2)
        font->codeBytes = 2;
}

QString decodeWithFont(const QByteArray &bytes, const FontInfo &font, int *unmapped)
{
    QString out;
    const int step = font.codeBytes >= 2 ? 2 : 1;
    for (int i = 0; i < bytes.size(); i += step)
    {
        quint32 code = 0;
        if (step == 2 && i + 1 < bytes.size())
            code = (static_cast<quint32>(static_cast<quint8>(bytes.at(i))) << 8)
                   | static_cast<quint8>(bytes.at(i + 1));
        else
            code = static_cast<quint8>(bytes.at(i));

        if (font.hasToUnicode)
        {
            const auto it = font.toUnicode.constFind(code);
            if (it != font.toUnicode.constEnd())
            {
                out.append(it.value());
                continue;
            }
            if (unmapped)
                ++*unmapped;
            out.append(QChar(0xFFFD));
            continue;
        }

        const quint8 byte = static_cast<quint8>(code & 0xFF);
        if (byte >= 0x20 && byte < 0x7F)
        {
            out.append(QChar(byte));
            continue;
        }
        if (byte == 0x09 || byte == 0x0A || byte == 0x0D)
        {
            out.append(QChar(byte));
            continue;
        }
        QChar mapped;
        if (font.encoding == QByteArrayLiteral("WinAnsiEncoding"))
        {
            mapped = byte >= 0xA0 ? QChar(byte) : winAnsiHigh(byte);
        }
        else if (font.encoding == QByteArrayLiteral("MacRomanEncoding"))
        {
            mapped = macRomanHigh(byte);
        }
        if (mapped.isNull())
        {
            if (unmapped)
                ++*unmapped;
            out.append(QChar(0xFFFD));
            continue;
        }
        out.append(mapped);
    }
    return out;
}

// ---------------------------------------------------------------- 抽取器

class Extractor
{
public:
    explicit Extractor(const QByteArray &bytes) : m_bytes(bytes) {}

    domain::AppError run(PdfExtractResult *out);

private:
    void scanObjects();
    void expandObjectStreams();
    bool isEncrypted() const;
    QList<int> collectPages() const;
    QMap<QByteArray, Value> inheritedResources(int pageNum) const;
    const PdfObject *object(int num) const
    {
        const auto it = m_objects.constFind(num);
        return it == m_objects.constEnd() ? nullptr : &it.value();
    }

    bool decodeStream(const PdfObject &obj, QByteArray *out, PdfFailure *failure,
                      QString *why) const;
    FontInfo buildFont(int fontNum) const;
    QString extractPageText(const PdfObject &page, const QMap<QByteArray, Value> &resources,
                            int *unmapped, bool *usedUnsupported, QString *unsupportedReason) const;
    void collectOutline(int itemNum, int level, QSet<int> *visited,
                        const QHash<int, int> &pageIndexByObject,
                        QList<PdfOutlineEntry> *out) const;

    QByteArray m_bytes;
    QHash<int, PdfObject> m_objects;
    QList<QMap<QByteArray, Value>> m_trailers; ///< trailer 字典（用于找 /Encrypt、/Root）
};

void Extractor::scanObjects()
{
    const char *data = m_bytes.constData();
    const qint64 size = m_bytes.size();
    qint64 pos = 0;
    while (pos < size)
    {
        const qint64 idx = m_bytes.indexOf(QByteArrayLiteral("obj"), pos);
        if (idx < 0)
            break;
        pos = idx + 3;
        if (idx + 3 < size && !isSpace(data[idx + 3]) && !isDelimiter(data[idx + 3]))
            continue; // 例如 "object" 之类，不是对象头

        // 向前找「N G」
        qint64 p = idx - 1;
        while (p >= 0 && isSpace(data[p]))
            --p;
        const qint64 genEnd = p;
        while (p >= 0 && isDigit(data[p]))
            --p;
        if (p == genEnd)
            continue;
        const qint64 genStart = p + 1;
        while (p >= 0 && isSpace(data[p]))
            --p;
        const qint64 numEnd = p;
        while (p >= 0 && isDigit(data[p]))
            --p;
        if (p == numEnd)
            continue;
        const qint64 numStart = p + 1;

        PdfObject object;
        object.num = m_bytes.mid(numStart, static_cast<int>(numEnd - numStart + 1)).toInt();
        object.gen = m_bytes.mid(genStart, static_cast<int>(genEnd - genStart + 1)).toInt();

        Lexer lexer{data, size, idx + 3};
        Value value;
        if (!parseValue(lexer, &value))
            continue;
        if (value.type == Value::Type::Dict)
            object.dict = value.dict;

        lexer.skipSpace();
        if (lexer.pos + 6 <= size
            && m_bytes.mid(lexer.pos, 6) == QByteArrayLiteral("stream"))
        {
            qint64 start = lexer.pos + 6;
            if (start < size && data[start] == '\r')
                ++start;
            if (start < size && data[start] == '\n')
                ++start;

            qint64 end = -1;
            const Value *length = dictValue(object.dict, "Length");
            if (length && length->type == Value::Type::Number && length->number >= 0)
            {
                const qint64 declared = start + static_cast<qint64>(length->number);
                if (declared <= size)
                {
                    qint64 probe = declared;
                    while (probe < size && isSpace(data[probe]))
                        ++probe;
                    if (m_bytes.mid(probe, 9) == QByteArrayLiteral("endstream"))
                        end = declared;
                }
            }
            if (end < 0)
            {
                const qint64 found = m_bytes.indexOf(QByteArrayLiteral("endstream"), start);
                if (found < 0)
                    continue; // 流没有结束标记：结构损坏，跳过该对象
                end = found;
                while (end > start && isSpace(data[end - 1]))
                    --end;
            }
            object.hasStream = true;
            object.stream = m_bytes.mid(start, static_cast<int>(end - start));
            pos = end + 9;
        }

        // 流里的二进制数据可能恰好包含 "N G obj"，因此不覆盖已解析出的带流对象。
        const auto existing = m_objects.constFind(object.num);
        if (existing == m_objects.constEnd()
            || (!existing->hasStream && object.hasStream))
            m_objects.insert(object.num, object);
    }

    // trailer 字典（用 xref 流的 PDF 没有 trailer 关键字，这里只是尽力而为）
    qint64 search = 0;
    while (search < size)
    {
        const qint64 idx = m_bytes.indexOf(QByteArrayLiteral("trailer"), search);
        if (idx < 0)
            break;
        search = idx + 7;
        Lexer lexer{data, size, idx + 7};
        Value value;
        if (parseValue(lexer, &value) && value.type == Value::Type::Dict)
            m_trailers.append(value.dict);
    }
}

void Extractor::expandObjectStreams()
{
    const QList<int> keys = m_objects.keys();
    for (int num : keys)
    {
        const PdfObject obj = m_objects.value(num);
        const Value *type = dictValue(obj.dict, "Type");
        if (!type || type->bytes != QByteArrayLiteral("ObjStm") || !obj.hasStream)
            continue;

        QByteArray decoded;
        PdfFailure failure = PdfFailure::None;
        QString why;
        if (!decodeStream(obj, &decoded, &failure, &why))
            continue;

        const Value *countValue = dictValue(obj.dict, "N");
        const Value *firstValue = dictValue(obj.dict, "First");
        if (!countValue || !firstValue)
            continue;
        const int count = static_cast<int>(countValue->number);
        const int first = static_cast<int>(firstValue->number);
        if (count <= 0 || first < 0 || first > decoded.size())
            continue;

        Lexer header{decoded.constData(), decoded.size(), 0};
        QList<QPair<int, int>> entries;
        for (int i = 0; i < count; ++i)
        {
            const Token numToken = header.next();
            const Token offsetToken = header.next();
            if (numToken.kind != Token::Kind::Number || offsetToken.kind != Token::Kind::Number)
                break;
            entries.append(qMakePair(static_cast<int>(numToken.number),
                                     static_cast<int>(offsetToken.number)));
        }

        for (const auto &entry : entries)
        {
            const int offset = first + entry.second;
            if (offset < 0 || offset >= decoded.size())
                continue;
            Lexer lexer{decoded.constData(), decoded.size(), offset};
            Value value;
            if (!parseValue(lexer, &value) || value.type != Value::Type::Dict)
                continue;
            if (m_objects.contains(entry.first))
                continue; // 不覆盖直接对象
            PdfObject nested;
            nested.num = entry.first;
            nested.dict = value.dict;
            m_objects.insert(entry.first, nested);
        }
    }
}

bool Extractor::isEncrypted() const
{
    for (auto it = m_objects.constBegin(); it != m_objects.constEnd(); ++it)
    {
        if (it.value().dict.contains(QByteArrayLiteral("Encrypt")))
            return true;
    }
    for (const QMap<QByteArray, Value> &trailer : m_trailers)
    {
        if (trailer.contains(QByteArrayLiteral("Encrypt")))
            return true;
    }
    return false;
}

QList<int> Extractor::collectPages() const
{
    QList<int> pages;
    int catalogNum = -1;
    for (auto it = m_objects.constBegin(); it != m_objects.constEnd(); ++it)
    {
        const Value *type = dictValue(it.value().dict, "Type");
        if (type && type->bytes == QByteArrayLiteral("Catalog"))
        {
            catalogNum = it.key();
            break;
        }
    }

    if (catalogNum >= 0)
    {
        const PdfObject *catalog = object(catalogNum);
        const Value *pagesRef = catalog ? dictValue(catalog->dict, "Pages") : nullptr;
        if (pagesRef && pagesRef->type == Value::Type::Ref)
        {
            QSet<int> visited;
            QList<int> stack;
            stack.append(pagesRef->refNum);
            while (!stack.isEmpty() && pages.size() < kMaxPages)
            {
                const int num = stack.takeFirst();
                if (visited.contains(num))
                    continue;
                visited.insert(num);
                const PdfObject *node = object(num);
                if (!node)
                    continue;
                const Value *type = dictValue(node->dict, "Type");
                if (type && type->bytes == QByteArrayLiteral("Page"))
                {
                    pages.append(num);
                    continue;
                }
                const Value *kids = dictValue(node->dict, "Kids");
                if (kids && kids->type == Value::Type::Array)
                {
                    for (int i = kids->array.size() - 1; i >= 0; --i)
                    {
                        const Value &kid = kids->array.at(i);
                        if (kid.type == Value::Type::Ref)
                            stack.prepend(kid.refNum);
                    }
                }
            }
        }
    }

    if (pages.isEmpty())
    {
        QList<int> fallback;
        for (auto it = m_objects.constBegin(); it != m_objects.constEnd(); ++it)
        {
            const Value *type = dictValue(it.value().dict, "Type");
            if (type && type->bytes == QByteArrayLiteral("Page"))
                fallback.append(it.key());
        }
        std::sort(fallback.begin(), fallback.end());
        pages = fallback;
    }
    return pages;
}

QMap<QByteArray, Value> Extractor::inheritedResources(int pageNum) const
{
    QMap<QByteArray, Value> merged;
    QList<QMap<QByteArray, Value>> chain;
    QSet<int> visited;
    int current = pageNum;
    while (current > 0 && !visited.contains(current) && chain.size() < kMaxDepth)
    {
        visited.insert(current);
        const PdfObject *node = object(current);
        if (!node)
            break;
        chain.prepend(node->dict);
        const Value *parent = dictValue(node->dict, "Parent");
        current = (parent && parent->type == Value::Type::Ref) ? parent->refNum : 0;
    }

    for (const QMap<QByteArray, Value> &dict : chain)
    {
        const Value *resources = dictValue(dict, "Resources");
        if (!resources)
            continue;
        if (resources->type == Value::Type::Dict)
        {
            for (auto it = resources->dict.constBegin(); it != resources->dict.constEnd(); ++it)
                merged.insert(it.key(), it.value());
        }
        else if (resources->type == Value::Type::Ref)
        {
            const PdfObject *resolved = object(resources->refNum);
            if (resolved)
            {
                for (auto it = resolved->dict.constBegin(); it != resolved->dict.constEnd(); ++it)
                    merged.insert(it.key(), it.value());
            }
        }
    }
    return merged;
}

bool Extractor::decodeStream(const PdfObject &obj, QByteArray *out, PdfFailure *failure,
                             QString *why) const
{
    if (!out)
        return false;
    *out = obj.stream;
    if (!obj.hasStream)
        return true;

    QList<QByteArray> filters;
    const Value *filter = dictValue(obj.dict, "Filter");
    if (filter)
    {
        if (filter->type == Value::Type::Name)
            filters.append(filter->bytes);
        else if (filter->type == Value::Type::Array)
        {
            for (const Value &item : filter->array)
                if (item.type == Value::Type::Name)
                    filters.append(item.bytes);
        }
    }

    const Value *parms = dictValue(obj.dict, "DecodeParms");
    if (parms)
    {
        const Value *predictor = nullptr;
        if (parms->type == Value::Type::Dict)
            predictor = dictValue(parms->dict, "Predictor");
        else if (parms->type == Value::Type::Array && !parms->array.isEmpty()
                 && parms->array.at(0).type == Value::Type::Dict)
            predictor = dictValue(parms->array.at(0).dict, "Predictor");
        if (predictor && predictor->type == Value::Type::Number && predictor->number > 1)
        {
            if (failure)
                *failure = PdfFailure::UnsupportedFeature;
            if (why)
                *why = QStringLiteral("流使用了 /DecodeParms 预测器（本实现不支持）");
            return false;
        }
    }

    for (const QByteArray &name : filters)
    {
        if (name == QByteArrayLiteral("FlateDecode") || name == QByteArrayLiteral("Fl"))
        {
            QByteArray trimmed = *out;
            int skip = 0;
            while (skip < trimmed.size() && isSpace(trimmed.at(skip)))
                ++skip;
            trimmed = trimmed.mid(skip);
            QByteArray inflated;
            const domain::AppError err =
                DeflateDecoder::inflateZlib(trimmed, kMaxStreamBytes, &inflated);
            if (!err.isOk())
            {
                if (failure)
                    *failure = err.code() == domain::ErrorCode::OutOfCapacity
                                   ? PdfFailure::UnsupportedFeature
                                   : PdfFailure::Malformed;
                if (why)
                    *why = QStringLiteral("FlateDecode 解压失败：%1").arg(err.message());
                return false;
            }
            *out = inflated;
            continue;
        }
        if (failure)
            *failure = PdfFailure::UnsupportedFeature;
        if (why)
            *why = QStringLiteral("流使用了不支持的过滤器 /%1").arg(QString::fromLatin1(name));
        return false;
    }
    return true;
}

FontInfo Extractor::buildFont(int fontNum) const
{
    FontInfo font;
    const PdfObject *obj = object(fontNum);
    if (!obj)
    {
        font.unsupported = true;
        font.unsupportedReason = QStringLiteral("字体对象 #%1 不存在").arg(fontNum);
        return font;
    }

    const Value *subtype = dictValue(obj->dict, "Subtype");
    font.composite = subtype && subtype->bytes == QByteArrayLiteral("Type0");

    const Value *encoding = dictValue(obj->dict, "Encoding");
    if (encoding)
    {
        if (encoding->type == Value::Type::Name)
            font.encoding = encoding->bytes;
        else if (encoding->type == Value::Type::Dict)
        {
            font.encoding = QByteArrayLiteral("DifferencesDict");
        }
    }

    const Value *toUnicode = dictValue(obj->dict, "ToUnicode");
    if (toUnicode && toUnicode->type == Value::Type::Ref)
    {
        const PdfObject *cmap = object(toUnicode->refNum);
        if (cmap && cmap->hasStream)
        {
            QByteArray decoded;
            PdfFailure failure = PdfFailure::None;
            QString why;
            if (decodeStream(*cmap, &decoded, &failure, &why))
                parseCMap(decoded, &font);
        }
    }

    if (font.composite && !font.hasToUnicode)
    {
        font.unsupported = true;
        font.unsupportedReason =
            QStringLiteral("复合字体（/Type0）缺少 /ToUnicode，无法可靠映射字符");
        return font;
    }
    if (!font.hasToUnicode)
    {
        if (font.encoding == QByteArrayLiteral("DifferencesDict"))
        {
            font.unsupported = true;
            font.unsupportedReason =
                QStringLiteral("简单字体使用 /Differences 编码且没有 /ToUnicode");
            return font;
        }
        if (!font.encoding.isEmpty()
            && font.encoding != QByteArrayLiteral("WinAnsiEncoding")
            && font.encoding != QByteArrayLiteral("MacRomanEncoding")
            && font.encoding != QByteArrayLiteral("StandardEncoding"))
        {
            font.unsupported = true;
            font.unsupportedReason = QStringLiteral("不支持的字体编码 /%1")
                                         .arg(QString::fromLatin1(font.encoding));
            return font;
        }
    }
    // 复合字体默认按 2 字节码读取；CMap 的 codespacerange 明确给出长度时以其为准。
    if (font.composite && !font.sawCodeSpace)
        font.codeBytes = 2;
    return font;
}

QString Extractor::extractPageText(const PdfObject &page,
                                   const QMap<QByteArray, Value> &resources, int *unmapped,
                                   bool *usedUnsupported, QString *unsupportedReason) const
{
    // ---- 内容流 ----
    QByteArray content;
    const Value *contents = dictValue(page.dict, "Contents");
    QList<int> streamNums;
    if (contents)
    {
        if (contents->type == Value::Type::Ref)
            streamNums.append(contents->refNum);
        else if (contents->type == Value::Type::Array)
        {
            for (const Value &item : contents->array)
                if (item.type == Value::Type::Ref)
                    streamNums.append(item.refNum);
        }
    }

    for (int num : streamNums)
    {
        const PdfObject *stream = object(num);
        if (!stream || !stream->hasStream)
            continue;
        QByteArray decoded;
        PdfFailure failure = PdfFailure::None;
        QString why;
        if (!decodeStream(*stream, &decoded, &failure, &why))
        {
            if (usedUnsupported)
                *usedUnsupported = true;
            if (unsupportedReason && unsupportedReason->isEmpty())
                *unsupportedReason = why;
            continue;
        }
        content.append(decoded);
        content.append('\n');
    }

    // ---- 字体表 ----
    QHash<QByteArray, FontInfo> fonts;
    const Value *fontDict = dictValue(resources, "Font");
    QMap<QByteArray, Value> resolvedFonts;
    if (fontDict)
    {
        if (fontDict->type == Value::Type::Dict)
            resolvedFonts = fontDict->dict;
        else if (fontDict->type == Value::Type::Ref)
        {
            const PdfObject *obj = object(fontDict->refNum);
            if (obj)
                resolvedFonts = obj->dict;
        }
    }
    for (auto it = resolvedFonts.constBegin(); it != resolvedFonts.constEnd(); ++it)
    {
        if (it.value().type != Value::Type::Ref)
            continue;
        fonts.insert(it.key(), buildFont(it.value().refNum));
    }

    // ---- 文本算子 ----
    QString pageText;
    QString line;
    FontInfo currentFont;
    bool hasFont = false;
    QList<Value> operands;

    const auto flushLine = [&]() {
        if (!line.isEmpty())
        {
            pageText.append(line);
            pageText.append(QLatin1Char('\n'));
            line.clear();
        }
    };

    const auto showBytes = [&](const QByteArray &bytes) {
        if (!hasFont)
        {
            // 没有 Tf 就出现文本：按 Latin-1 兜底并计入未映射，宁可标记也不静默丢字。
            FontInfo fallback;
            fallback.encoding = QByteArrayLiteral("WinAnsiEncoding");
            line.append(decodeWithFont(bytes, fallback, unmapped));
            return;
        }
        if (currentFont.unsupported)
        {
            if (usedUnsupported)
                *usedUnsupported = true;
            if (unsupportedReason && unsupportedReason->isEmpty())
                *unsupportedReason = currentFont.unsupportedReason;
            return;
        }
        line.append(decodeWithFont(bytes, currentFont, unmapped));
    };

    Lexer lexer{content.constData(), content.size(), 0};
    for (;;)
    {
        const Lexer before = lexer;
        const Token token = lexer.next();
        if (token.kind == Token::Kind::End)
            break;

        const bool isOperator = token.kind == Token::Kind::Keyword
                                && token.bytes != QByteArrayLiteral("true")
                                && token.bytes != QByteArrayLiteral("false")
                                && token.bytes != QByteArrayLiteral("null");
        if (!isOperator)
        {
            lexer = before;
            Value value;
            if (!parseValue(lexer, &value))
            {
                lexer.pos = before.pos + 1;
                continue;
            }
            operands.append(value);
            continue;
        }

        const QByteArray op = token.bytes;
        if (op == QByteArrayLiteral("Tj"))
        {
            if (!operands.isEmpty() && operands.last().type == Value::Type::String)
                showBytes(operands.last().bytes);
        }
        else if (op == QByteArrayLiteral("TJ"))
        {
            if (!operands.isEmpty() && operands.last().type == Value::Type::Array)
            {
                for (const Value &item : operands.last().array)
                {
                    if (item.type == Value::Type::String)
                        showBytes(item.bytes);
                    else if (item.type == Value::Type::Number && item.number <= -200)
                        line.append(QLatin1Char(' ')); // 大负字距 = 词间空隙
                }
            }
        }
        else if (op == QByteArrayLiteral("'") || op == QByteArrayLiteral("\""))
        {
            flushLine();
            if (!operands.isEmpty() && operands.last().type == Value::Type::String)
                showBytes(operands.last().bytes);
        }
        else if (op == QByteArrayLiteral("Td") || op == QByteArrayLiteral("TD")
                 || op == QByteArrayLiteral("T*") || op == QByteArrayLiteral("Tm"))
        {
            flushLine();
        }
        else if (op == QByteArrayLiteral("ET"))
        {
            flushLine();
        }
        else if (op == QByteArrayLiteral("Tf"))
        {
            if (operands.size() >= 1 && operands.first().type == Value::Type::Name)
            {
                const QByteArray name = operands.first().bytes;
                const auto it = fonts.constFind(name);
                if (it != fonts.constEnd())
                {
                    currentFont = it.value();
                    hasFont = true;
                }
            }
        }
        else if (op == QByteArrayLiteral("BI"))
        {
            // 内联图片：跳过二进制数据，避免把图片字节当文本。
            qint64 cursor = lexer.pos;
            while (cursor + 1 < content.size())
            {
                if (content.at(cursor) == 'E' && content.at(cursor + 1) == 'I'
                    && (cursor == 0 || isSpace(content.at(cursor - 1)))
                    && (cursor + 2 >= content.size() || isSpace(content.at(cursor + 2))))
                {
                    lexer.pos = cursor + 2;
                    break;
                }
                ++cursor;
            }
            if (cursor + 1 >= content.size())
                lexer.pos = content.size();
        }
        operands.clear();
    }
    flushLine();

    // 归一：去掉行尾空白、压缩多余空行。
    QStringList lines = pageText.split(QLatin1Char('\n'));
    QStringList cleaned;
    for (const QString &raw : lines)
    {
        const QString trimmed = raw.trimmed();
        if (trimmed.isEmpty())
        {
            if (!cleaned.isEmpty() && !cleaned.last().isEmpty())
                cleaned.append(QString());
            continue;
        }
        cleaned.append(trimmed);
    }
    while (!cleaned.isEmpty() && cleaned.last().isEmpty())
        cleaned.removeLast();
    return cleaned.join(QLatin1Char('\n'));
}

void Extractor::collectOutline(int itemNum, int level, QSet<int> *visited,
                               const QHash<int, int> &pageIndexByObject,
                               QList<PdfOutlineEntry> *out) const
{
    if (!out || level > 8)
        return;
    int current = itemNum;
    while (current > 0 && !visited->contains(current) && out->size() < kMaxOutlineEntries)
    {
        visited->insert(current);
        const PdfObject *item = object(current);
        if (!item)
            return;

        PdfOutlineEntry entry;
        entry.level = level;
        const Value *title = dictValue(item->dict, "Title");
        if (title && title->type == Value::Type::String)
            entry.title = decodeTextString(title->bytes).trimmed();

        const Value *dest = dictValue(item->dict, "Dest");
        if (!dest)
        {
            const Value *action = dictValue(item->dict, "A");
            if (action)
            {
                const QMap<QByteArray, Value> *actionDict = nullptr;
                if (action->type == Value::Type::Dict)
                    actionDict = &action->dict;
                else if (action->type == Value::Type::Ref)
                {
                    const PdfObject *actionObj = object(action->refNum);
                    if (actionObj)
                        actionDict = &actionObj->dict;
                }
                if (actionDict)
                    dest = dictValue(*actionDict, "D");
            }
        }
        if (dest && dest->type == Value::Type::Array && !dest->array.isEmpty())
        {
            const Value &first = dest->array.first();
            if (first.type == Value::Type::Ref)
                entry.pageNo = pageIndexByObject.value(first.refNum, 0);
        }

        if (!entry.title.isEmpty())
            out->append(entry);

        const Value *child = dictValue(item->dict, "First");
        if (child && child->type == Value::Type::Ref)
            collectOutline(child->refNum, level + 1, visited, pageIndexByObject, out);

        const Value *next = dictValue(item->dict, "Next");
        current = (next && next->type == Value::Type::Ref) ? next->refNum : 0;
    }
}

domain::AppError Extractor::run(PdfExtractResult *out)
{
    *out = PdfExtractResult();

    const qint64 header = m_bytes.indexOf(QByteArrayLiteral("%PDF-"));
    if (header < 0 || header > 1024)
    {
        out->failure = PdfFailure::Malformed;
        out->message = QStringLiteral("不是 PDF（文件头缺少 %PDF-）");
        return domain::AppError(domain::ErrorCode::ParseError, out->message);
    }

    scanObjects();
    if (m_objects.isEmpty())
    {
        out->failure = PdfFailure::Malformed;
        out->message = QStringLiteral("PDF 结构损坏：没有解析出任何对象");
        return domain::AppError(domain::ErrorCode::ParseError, out->message);
    }
    if (isEncrypted())
    {
        out->failure = PdfFailure::Encrypted;
        out->message = QStringLiteral("PDF 已加密，本项目不做解密（请先导出为未加密版本）");
        return domain::AppError(domain::ErrorCode::ParseError, out->message);
    }

    expandObjectStreams();

    const QList<int> pageNums = collectPages();
    if (pageNums.isEmpty())
    {
        out->failure = PdfFailure::Malformed;
        out->message = QStringLiteral("PDF 结构损坏：找不到页对象");
        return domain::AppError(domain::ErrorCode::ParseError, out->message);
    }

    QHash<int, int> pageIndexByObject;
    int unmapped = 0;
    bool usedUnsupported = false;
    QString unsupportedReason;

    for (int i = 0; i < pageNums.size() && i < kMaxPages; ++i)
    {
        const int num = pageNums.at(i);
        pageIndexByObject.insert(num, i + 1);
        const PdfObject *page = object(num);
        if (!page)
            continue;
        PdfPageText pageText;
        pageText.pageNo = i + 1;
        pageText.text = extractPageText(*page, inheritedResources(num), &unmapped,
                                        &usedUnsupported, &unsupportedReason);
        out->pages.append(pageText);
    }

    out->unmappedGlyphs = unmapped;
    if (usedUnsupported)
    {
        out->failure = PdfFailure::UnsupportedFeature;
        out->message = unsupportedReason.isEmpty()
                           ? QStringLiteral("PDF 使用了本实现不支持的特性")
                           : unsupportedReason;
        return domain::AppError(domain::ErrorCode::ParseError, out->message);
    }

    bool anyText = false;
    for (const PdfPageText &page : out->pages)
        anyText = anyText || !page.text.trimmed().isEmpty();
    if (!anyText)
    {
        out->failure = PdfFailure::NoTextLayer;
        out->message = QStringLiteral("PDF 没有文本层（可能是扫描件或纯图片），抽不出正文");
        return domain::AppError(domain::ErrorCode::ParseError, out->message);
    }

    // 书签（可选）：拿不到就不给章节，绝不编造。
    int catalogNum = -1;
    for (auto it = m_objects.constBegin(); it != m_objects.constEnd(); ++it)
    {
        const Value *type = dictValue(it.value().dict, "Type");
        if (type && type->bytes == QByteArrayLiteral("Catalog"))
        {
            catalogNum = it.key();
            break;
        }
    }
    if (catalogNum >= 0)
    {
        const PdfObject *catalog = object(catalogNum);
        const Value *outlines = catalog ? dictValue(catalog->dict, "Outlines") : nullptr;
        if (outlines && outlines->type == Value::Type::Ref)
        {
            const PdfObject *root = object(outlines->refNum);
            const Value *first = root ? dictValue(root->dict, "First") : nullptr;
            if (first && first->type == Value::Type::Ref)
            {
                QSet<int> visited;
                collectOutline(first->refNum, 1, &visited, pageIndexByObject, &out->outline);
            }
        }
    }

    return domain::AppError::ok();
}

} // namespace

domain::AppError PdfTextExtractor::extract(const QByteArray &bytes, PdfExtractResult *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("extract: out is null"));
    Extractor extractor(bytes);
    return extractor.run(out);
}

} // namespace infra
} // namespace kf
