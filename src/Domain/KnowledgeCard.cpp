#include "Domain/KnowledgeCard.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace kf
{
namespace domain
{

namespace
{

QStringList readList(const QJsonObject &obj, const char *key)
{
    QStringList out;
    const QJsonValue v = obj.value(QString::fromLatin1(key));
    if (!v.isArray())
        return out;
    for (const QJsonValue &item : v.toArray())
    {
        const QString s = item.toString().trimmed();
        if (!s.isEmpty())
            out.append(s);
    }
    return out;
}

void writeList(QJsonObject &obj, const char *key, const QStringList &list)
{
    QJsonArray arr;
    for (const QString &s : list)
        if (!s.trimmed().isEmpty())
            arr.append(s.trimmed());
    obj.insert(QString::fromLatin1(key), arr);
}

QStringList numbered(const QStringList &items)
{
    QStringList out;
    for (int i = 0; i < items.size(); ++i)
        out += QStringLiteral("%1. %2").arg(i + 1).arg(items.at(i));
    return out;
}

} // namespace

int KnowledgeCard::completeness() const
{
    int n = 0;
    if (!definition.trimmed().isEmpty()) ++n;
    if (keyPropositions.size() >= 2) ++n;
    if (!why.trimmed().isEmpty()) ++n;
    if (mechanism.size() >= 2) ++n;
    if (!examples.isEmpty()) ++n;
    if (!counterExamples.isEmpty() || !misconceptions.isEmpty()) ++n;
    if (!objective.trimmed().isEmpty()) ++n;
    if (!practice.isEmpty()) ++n;
    if (!selfCheck.trimmed().isEmpty()) ++n;
    if (!sourceLines.isEmpty() || !sourceQuotes.isEmpty()) ++n;
    return n;
}

QString KnowledgeCard::toContent() const
{
    QJsonObject obj;
    obj.insert(QStringLiteral("schema"), schema);
    obj.insert(QStringLiteral("title"), title);
    obj.insert(QStringLiteral("subject"), subject);
    obj.insert(QStringLiteral("definition"), definition);
    writeList(obj, "keyPropositions", keyPropositions);
    obj.insert(QStringLiteral("why"), why);
    writeList(obj, "mechanism", mechanism);
    writeList(obj, "examples", examples);
    writeList(obj, "counterExamples", counterExamples);
    writeList(obj, "misconceptions", misconceptions);
    obj.insert(QStringLiteral("objective"), objective);
    writeList(obj, "prerequisites", prerequisites);
    writeList(obj, "successors", successors);
    writeList(obj, "related", related);
    obj.insert(QStringLiteral("cognitiveLevel"), cognitiveLevel);
    obj.insert(QStringLiteral("knowledgeType"), knowledgeType);
    obj.insert(QStringLiteral("domainTemplate"), toString(domain));
    writeList(obj, "practice", practice);
    obj.insert(QStringLiteral("selfCheck"), selfCheck);
    writeList(obj, "sourceLines", sourceLines);
    writeList(obj, "sourceQuotes", sourceQuotes);
    writeList(obj, "missingAspects", missingAspects);
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

KnowledgeCard KnowledgeCard::fromContent(const QString &content, const QString &fallbackTitle)
{
    KnowledgeCard card;
    card.schema.clear(); // 默认构造带 schema，解析失败必须显式清空以免空卡片被误判有效
    const QString trimmed = content.trimmed();
    if (!trimmed.startsWith(QLatin1Char('{')))
        return card;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(trimmed.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return card;
    const QJsonObject obj = doc.object();
    card.schema = obj.value(QStringLiteral("schema")).toString();
    if (!card.isValid())
        return card;
    card.title = obj.value(QStringLiteral("title")).toString().trimmed();
    if (card.title.isEmpty())
        card.title = fallbackTitle;
    card.subject = obj.value(QStringLiteral("subject")).toString().trimmed();
    card.definition = obj.value(QStringLiteral("definition")).toString().trimmed();
    card.keyPropositions = readList(obj, "keyPropositions");
    card.why = obj.value(QStringLiteral("why")).toString().trimmed();
    card.mechanism = readList(obj, "mechanism");
    card.examples = readList(obj, "examples");
    card.counterExamples = readList(obj, "counterExamples");
    card.misconceptions = readList(obj, "misconceptions");
    card.objective = obj.value(QStringLiteral("objective")).toString().trimmed();
    card.prerequisites = readList(obj, "prerequisites");
    card.successors = readList(obj, "successors");
    card.related = readList(obj, "related");
    card.cognitiveLevel = obj.value(QStringLiteral("cognitiveLevel")).toString().trimmed();
    if (card.cognitiveLevel.isEmpty())
        card.cognitiveLevel = QStringLiteral("理解");
    card.knowledgeType = obj.value(QStringLiteral("knowledgeType")).toString().trimmed();
    if (card.knowledgeType.isEmpty())
        card.knowledgeType = QStringLiteral("概念性知识");
    card.domain = domainTemplateFrom(obj.value(QStringLiteral("domainTemplate")).toString().trimmed());
    card.practice = readList(obj, "practice");
    card.selfCheck = obj.value(QStringLiteral("selfCheck")).toString().trimmed();
    card.sourceLines = readList(obj, "sourceLines");
    card.sourceQuotes = readList(obj, "sourceQuotes");
    card.missingAspects = readList(obj, "missingAspects");
    return card;
}

QString KnowledgeCard::toReadableText() const
{
    QStringList out;
    const QString t = title.trimmed().isEmpty() ? QStringLiteral("本知识点") : title.trimmed();
    out << QStringLiteral("【概念与定义】%1").arg(definition.isEmpty()
        ? QStringLiteral("资料中尚未给出明确定义，请补充资料后重新生成。") : definition);
    if (!keyPropositions.isEmpty())
    {
        out << QStringLiteral("【关键命题与属性】");
        out += numbered(keyPropositions);
    }
    if (!why.isEmpty())
        out << QStringLiteral("【为什么重要】%1").arg(why);
    if (!mechanism.isEmpty())
    {
        out << QStringLiteral("【核心机制与步骤】");
        out += numbered(mechanism);
    }
    if (!examples.isEmpty())
    {
        out << QStringLiteral("【正例与应用】");
        out += numbered(examples);
    }
    if (!counterExamples.isEmpty())
    {
        out << QStringLiteral("【反例与边界条件】");
        out += numbered(counterExamples);
    }
    if (!misconceptions.isEmpty())
    {
        out << QStringLiteral("【常见误区与辨析】");
        out += numbered(misconceptions);
    }
    if (!objective.isEmpty())
        out << QStringLiteral("【学习目标】%1").arg(objective);
    if (!prerequisites.isEmpty() || !successors.isEmpty() || !related.isEmpty())
    {
        QStringList rel;
        if (!prerequisites.isEmpty())
            rel << QStringLiteral("先修：%1").arg(prerequisites.join(QStringLiteral("、")));
        if (!successors.isEmpty())
            rel << QStringLiteral("后续：%1").arg(successors.join(QStringLiteral("、")));
        if (!related.isEmpty())
            rel << QStringLiteral("相关：%1").arg(related.join(QStringLiteral("、")));
        out << QStringLiteral("【知识关系】") + rel.join(QStringLiteral("；"));
    }
    if (!practice.isEmpty())
    {
        out << QStringLiteral("【分层练习】");
        out += numbered(practice);
    }
    if (!selfCheck.isEmpty())
        out << QStringLiteral("【自测与参考答案】%1").arg(selfCheck);
    if (!sourceLines.isEmpty())
    {
        out << QStringLiteral("【资料与依据】");
        for (const QString &s : sourceLines.mid(0, 5))
            out << QStringLiteral("- %1").arg(s);
    }
    if (!missingAspects.isEmpty())
        out << QStringLiteral("【资料缺口】%1").arg(missingAspects.join(QStringLiteral("、")));
    return out.join(QStringLiteral("\n\n"));
}

QString KnowledgeCard::toMarkdown() const
{
    // 阅读界面复用同一份结构化卡片，以「## 小节」组织，便于折叠与定位。
    return toReadableText();
}

} // namespace domain
} // namespace kf
