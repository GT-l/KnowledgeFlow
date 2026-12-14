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

QString compact(const QString &text)
{
    QString out;
    out.reserve(text.size());
    bool pendingSpace = false;
    for (int i = 0; i < text.size(); ++i)
    {
        const QChar ch = text.at(i);
        if (ch.isLetterOrNumber())
        {
            if (pendingSpace && !out.isEmpty())
                out.append(QLatin1Char(' '));
            pendingSpace = false;
            out.append(ch);
        }
        else if (ch.isSpace() || !ch.isNull())
        {
            pendingSpace = true;
        }
    }
    return out.trimmed();
}

} // namespace

QString TermNormalizer::version()
{
    return QStringLiteral("b01-norm-v1");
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

} // namespace infra
} // namespace kf
