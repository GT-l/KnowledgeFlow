#include "TermNormalizer.h"

#include <QChar>
#include <QHash>
#include <QStringList>

namespace kf
{
namespace infra
{

namespace
{

QHash<QString, QString> aliasTable()
{
    QHash<QString, QString> table;
    const struct Pair { const char *alias; const char *canonical; } pairs[] = {
        {"互斥锁", "mutex"},
        {"互斥量", "mutex"},
        {"mutex锁", "mutex"},
        {"临界区", "critical section"},
        {"数据竞争", "data race"},
        {"共享数据", "shared data"},
        {"复习间隔", "review interval"},
        {"难度因子", "difficulty factor"},
        {"复习引擎", "review engine"},
        // FIX-02 F-07：并发编程与多线程编程在本项目语境（C++ 多线程主题）下指同一概念。
        // 显式登记为别名，而不是靠相似度阈值「看起来像」——
        // 这样「C++ 多线程」与「C++ 并发」仍是同一术语对，而「C++」与「C」不会。
        {"并发", "多线程"},
    };
    for (const Pair &item : pairs)
        table.insert(QString::fromUtf8(item.alias), QString::fromUtf8(item.canonical));
    return table;
}

QString folded(const QString &text)
{
    QString out;
    out.reserve(text.size());
    for (int i = 0; i < text.size(); ++i)
    {
        ushort code = text.at(i).unicode();
        if (code >= 0xFF01 && code <= 0xFF5E)
            code = static_cast<ushort>(code - 0xFEE0);
        else if (code == 0x3000)
            code = static_cast<ushort>(' ');
        out.append(QChar(code));
    }
    return out.toLower();
}

/// FIX-02 F-07：有语义符号（技术记号的一部分），归一时必须保留。
bool isMeaningfulSymbolChar(QChar ch)
{
    switch (ch.unicode())
    {
    case '+':
    case '#':
    case '.':
    case '/':
        return true;
    default:
        return false;
    }
}

/// 从 index 出发沿 step 方向跳过符号本身，看最近的有效字符是不是字母/数字
/// （用于判断符号是否「贴在词上」）。
bool adjacentToWord(const QString &text, int index, int step)
{
    int i = index + step;
    while (i >= 0 && i < text.size() && isMeaningfulSymbolChar(text.at(i)))
        i += step;
    if (i < 0 || i >= text.size())
        return false;
    return text.at(i).isLetterOrNumber();
}

/// 归一折叠（b01-norm-v2）：保留有语义的符号，其余标点折叠为空格。
QString compact(const QString &text)
{
    QString out;
    out.reserve(text.size());
    bool pendingSpace = false;
    const int size = text.size();
    for (int i = 0; i < size; ++i)
    {
        const QChar ch = text.at(i);
        if (ch.isLetterOrNumber())
        {
            if (pendingSpace && !out.isEmpty())
                out.append(QLatin1Char(' '));
            pendingSpace = false;
            out.append(ch);
            continue;
        }
        if (ch.isNull())
            continue;
        if (isMeaningfulSymbolChar(ch))
        {
            // '.' 只在「后面紧跟字母/数字」时保留：句末句号不属于术语，
            // 而 .NET / example.com / 3.14 里的点必须保留。
            // 其余符号只要与词相邻就保留（C++ 的两个 '+' 彼此相邻也算）。
            const bool keep = (ch == QLatin1Char('.'))
                                  ? (i + 1 < size && text.at(i + 1).isLetterOrNumber())
                                  : (adjacentToWord(text, i, -1) || adjacentToWord(text, i, 1));
            if (keep)
            {
                if (pendingSpace && !out.isEmpty())
                    out.append(QLatin1Char(' '));
                pendingSpace = false;
                out.append(ch);
                continue;
            }
        }
        // 纯标点 / 空白 → 折叠为空格
        pendingSpace = true;
    }
    return out.trimmed();
}

} // namespace

QString TermNormalizer::version()
{
    return QStringLiteral("b01-norm-v2");
}

domain::NormalizedTerm TermNormalizer::normalize(const QString &text, bool aliasesEnabled)
{
    domain::NormalizedTerm result;
    result.algorithmVersion = version();
    const QString base = compact(folded(text));
    if (base.isEmpty())
        return result;

    if (aliasesEnabled)
    {
        const QHash<QString, QString> table = aliasTable();
        auto it = table.constFind(base);
        if (it != table.constEnd())
        {
            result.normalized = it.value();
            result.aliasApplied = true;
            return result;
        }
        // 整串未命中时按词元命中：多词术语（「C++ 并发」）只有部分词需要归一。
        // 中文没有空格，词元一般就等于整串，因此中文行为与旧版一致。
        const QStringList parts = tokens(base);
        if (parts.size() > 1)
        {
            QStringList mapped;
            bool changed = false;
            for (const QString &part : parts)
            {
                auto partIt = table.constFind(part);
                if (partIt != table.constEnd() && partIt.value() != part)
                {
                    mapped.append(partIt.value());
                    changed = true;
                }
                else
                {
                    mapped.append(part);
                }
            }
            if (changed)
            {
                result.normalized = mapped.join(QLatin1Char(' '));
                result.aliasApplied = true;
                return result;
            }
        }
    }
    result.normalized = base;
    return result;
}

QStringList TermNormalizer::tokens(const QString &normalizedText)
{
    QStringList out;
    for (const QString &part : normalizedText.split(QLatin1Char(' '), Qt::SkipEmptyParts))
        if (!part.isEmpty())
            out.append(part);
    return out;
}

bool TermNormalizer::isMeaningfulSymbol(QChar ch)
{
    return isMeaningfulSymbolChar(ch);
}

QStringList TermNormalizer::symbolSignature(const QString &normalizedText)
{
    QStringList out;
    for (const QString &part : tokens(normalizedText))
    {
        bool hasSymbol = false;
        for (const QChar ch : part)
        {
            if (isMeaningfulSymbolChar(ch))
            {
                hasSymbol = true;
                break;
            }
        }
        if (hasSymbol)
            out.append(part);
    }
    out.sort();
    return out;
}

} // namespace infra
} // namespace kf
