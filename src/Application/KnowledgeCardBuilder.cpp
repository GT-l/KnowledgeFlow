#include "Application/KnowledgeCardBuilder.h"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace kf
{
namespace application
{

using namespace domain;

namespace
{

const QStringList kPlaceholderDescriptions = {
    QStringLiteral("来自知识发现任务"),
    QStringLiteral("知识发现候选"),
    QStringLiteral("缺正文")
};

bool isPlaceholderDescription(const QString &text)
{
    const QString t = text.trimmed();
    if (t.isEmpty())
        return true;
    for (const QString &p : kPlaceholderDescriptions)
        if (t.startsWith(p))
            return true;
    return false;
}

/// 中文优先的句子切分：换行、句号、问号、叹号、分号；英文句号仅在空白后切分。
QStringList splitSentences(const QString &text)
{
    QStringList out;
    QString current;
    const int n = text.size();
    for (int i = 0; i < n; ++i)
    {
        const QChar ch = text.at(i);
        current.append(ch);
        const bool cjkEnd = ch == QChar(0x3002) || ch == QChar(0xFF01)
                            || ch == QChar(0xFF1F) || ch == QChar(0xFF1B)
                            || ch == QLatin1Char(';');
        const bool asciiEnd = ch == QLatin1Char('.') || ch == QLatin1Char('!')
                              || ch == QLatin1Char('?');
        const bool nextBoundary = i + 1 >= n || text.at(i + 1).isSpace()
                                  || text.at(i + 1) == QLatin1Char('\n');
        if (cjkEnd || (asciiEnd && nextBoundary))
        {
            const QString s = current.trimmed();
            if (s.size() >= 10 && s.size() <= 420)
                out.append(s);
            current.clear();
        }
    }
    const QString tail = current.trimmed();
    if (tail.size() >= 10 && tail.size() <= 420)
        out.append(tail);
    return out;
}

struct Sentence
{
    QString text;
    int sourceIndex = 0;
    bool isDefinition = false;
    bool isProposition = false;
    bool isWhy = false;
    bool isMechanism = false;
    bool isExample = false;
    bool isBoundary = false;
    bool isMisconception = false;
    double score = 0.0;
};

QString extractCode(const QString &text)
{
    const int fence = text.indexOf(QStringLiteral("```"));
    if (fence >= 0)
    {
        int bodyStart = fence + 3;
        const int lineEnd = text.indexOf(QLatin1Char('\n'), bodyStart);
        if (lineEnd > bodyStart)
            bodyStart = lineEnd + 1;
        const int close = text.indexOf(QStringLiteral("```"), bodyStart);
        const QString body = close > bodyStart ? text.mid(bodyStart, close - bodyStart).trimmed()
                                               : text.mid(bodyStart).trimmed();
        if (!body.isEmpty())
            return body.left(1600);
    }
    QStringList codeLines;
    for (const QString &raw : text.split(QLatin1Char('\n')))
    {
        const QString line = raw.trimmed();
        if (line.startsWith(QStringLiteral("#include")) || line.startsWith(QStringLiteral("def "))
            || line.startsWith(QStringLiteral("class ")) || line.startsWith(QStringLiteral("int main("))
            || line.startsWith(QStringLiteral("//")) || line.endsWith(QLatin1Char(';')))
            codeLines << line;
        if (codeLines.size() >= 24)
            break;
    }
    return codeLines.join(QLatin1Char('\n')).left(1600);
}

bool containsAny(const QString &text, const QStringList &needles)
{
    for (const QString &n : needles)
        if (text.contains(n))
            return true;
    return false;
}

bool looksLikeSentence(const QString &text)
{
    if (text.size() < 12 || text.size() > 360)
        return false;
    if (text.startsWith(QStringLiteral("（来源页面：")) || text.startsWith(QStringLiteral("发现节点：")))
        return false;
    int letters = 0;
    for (const QChar ch : text)
        if (ch.isLetter() || ch.isDigit())
            ++letters;
    return letters >= 8;
}

QString clip(const QString &text, int maxChars)
{
    const QString t = text.trimmed();
    return t.size() <= maxChars ? t : t.left(maxChars) + QStringLiteral("…");
}

QString objectiveFor(const QString &title, DomainTemplate domain)
{
    switch (domain)
    {
    case DomainTemplate::Programming:
        return QStringLiteral("通过阅读定义与示例代码（条件），学习者能够独立复现「%1」的用法并解释关键语句的作用（行为），"
                              "在练习中正确运行并说明至少一处边界变化（程度）。").arg(title);
    case DomainTemplate::Math:
        return QStringLiteral("通过定义与推导步骤（条件），学习者能够完成「%1」的一次计算或证明（行为），"
                              "写出每一步依据并核对结果（程度）。").arg(title);
    case DomainTemplate::Engineering:
        return QStringLiteral("结合约束条件与流程说明（条件），学习者能够把「%1」应用到一个具体场景（行为），"
                              "给出输入、验证方式与失败回退（程度）。").arg(title);
    case DomainTemplate::NaturalScience:
        return QStringLiteral("通过观察记录与变量对照（条件），学习者能够解释「%1」对应的现象与成因（行为），"
                              "指出至少一个可检验的预测（程度）。").arg(title);
    case DomainTemplate::PracticeSkill:
        return QStringLiteral("按操作要点与检查清单（条件），学习者能够完成一次「%1」的实际操作（行为），"
                              "对照完成标准自查并修正一处失误（程度）。").arg(title);
    case DomainTemplate::Theory:
        break;
    }
    return QStringLiteral("依据资料中的定义与命题（条件），学习者能够用自己的话解释「%1」并区分一个适用与一个不适用情形"
                          "（行为），在自测中答对核心要点（程度）。").arg(title);
}

QStringList practiceFor(const QString &title, const KnowledgeCard &card, DomainTemplate domain)
{
    QStringList out;
    const QString def = clip(card.definition.isEmpty() ? title : card.definition, 90);
    out << QStringLiteral("基础巩固：不查看上文，复述「%1」的定义与关键要素，核对：%2").arg(title, def);
    if (!card.keyPropositions.isEmpty())
        out << QStringLiteral("理解辨析：判断下列断言是否成立并说明理由——「%1」；"
                              "对照关键命题逐条检查适用条件。").arg(clip(card.keyPropositions.first(), 120));
    if (!card.mechanism.isEmpty())
        out << QStringLiteral("应用迁移：按核心机制完成一次「%1」的实际推演或操作，"
                              "记录每一步依据；再改变一个条件，预测结果如何变化。").arg(title);
    else if (domain == DomainTemplate::Programming)
        out << QStringLiteral("应用迁移：改写示例中的一处条件并运行，对比输出差异，解释原因。");
    else
        out << QStringLiteral("应用迁移：举出一个「%1」的适用实例和一个不适用实例，"
                              "分别说明判断依据。").arg(title);
    return out;
}

QString selfCheckFor(const QString &title, const KnowledgeCard &card)
{
    const QString def = clip(card.definition.isEmpty()
                                 ? QStringLiteral("请对照资料中的定义与关键命题")
                                 : card.definition, 220);
    const QString hint = card.keyPropositions.isEmpty()
                             ? QStringLiteral("并核对适用前提与边界条件")
                             : QStringLiteral("并用一句话说明：%1").arg(clip(card.keyPropositions.first(), 140));
    return QStringLiteral("自测题：不查看上文，回答「%1」解决什么问题、成立的前提是什么，再举一个正例与一个边界情形。\n"
                          "参考答案：%2；%3。")
        .arg(title, def, hint);
}

} // namespace

KnowledgeCard KnowledgeCardBuilder::build(const KnowledgeCardInput &input)
{
    KnowledgeCard card;
    card.title = input.title.trimmed();
    card.subject = input.subject.trimmed();
    const QString title = card.title.isEmpty() ? QStringLiteral("本知识点") : card.title;

    // 1. 收集句子并标注语义类别（每条句子携带来源索引，保证可核对）。
    QList<Sentence> all;
    QSet<QString> seen;
    for (int idx = 0; idx < input.passages.size(); ++idx)
    {
        for (const QString &raw : splitSentences(input.passages.at(idx)))
        {
            const QString s = raw.trimmed();
            if (!looksLikeSentence(s))
                continue;
            const QString key = s.left(90);
            if (seen.contains(key))
                continue;
            seen.insert(key);

            Sentence item;
            item.text = s;
            item.sourceIndex = idx;
            item.isDefinition = containsAny(s, { QStringLiteral("是指"), QStringLiteral("定义为"),
                QStringLiteral("称为"), QStringLiteral("即"), QStringLiteral("本质是"),
                QStringLiteral("指的是"), QStringLiteral("是"), QStringLiteral("means"),
                QStringLiteral("refers to"), QStringLiteral("is a") });
            item.isProposition = containsAny(s, { QStringLiteral("需要"), QStringLiteral("通过"),
                QStringLiteral("利用"), QStringLiteral("依靠"), QStringLiteral("组成"),
                QStringLiteral("包括"), QStringLiteral("分为"), QStringLiteral("满足"),
                QStringLiteral("当"), QStringLiteral("如果"), QStringLiteral("导致"),
                QStringLiteral("因此"), QStringLiteral("所以"), QStringLiteral("决定"),
                QStringLiteral("影响"), QStringLiteral("依赖"), QStringLiteral("属于"),
                QStringLiteral("保证"), QStringLiteral("提供"), QStringLiteral("管理"),
                QStringLiteral("控制"), QStringLiteral("约束"), QStringLiteral("对应") });
            item.isWhy = containsAny(s, { QStringLiteral("为了"), QStringLiteral("目的"),
                QStringLiteral("解决"), QStringLiteral("避免"), QStringLiteral("作用"),
                QStringLiteral("意义"), QStringLiteral("优势"), QStringLiteral("原因"),
                QStringLiteral("因为"), QStringLiteral("从而"), QStringLiteral("使得"),
                QStringLiteral("提升"), QStringLiteral("降低"), QStringLiteral("防止") });
            item.isMechanism = containsAny(s, { QStringLiteral("首先"), QStringLiteral("其次"),
                QStringLiteral("然后"), QStringLiteral("最后"), QStringLiteral("步骤"),
                QStringLiteral("流程"), QStringLiteral("算法"), QStringLiteral("过程"),
                QStringLiteral("依次"), QStringLiteral("遍历"), QStringLiteral("执行"),
                QStringLiteral("初始化"), QStringLiteral("释放"), QStringLiteral("创建"),
                QStringLiteral("转换"), QStringLiteral("比较"), QStringLiteral("判断"),
                QStringLiteral("①"), QStringLiteral("②"), QStringLiteral("1.") });
            item.isExample = containsAny(s, { QStringLiteral("例如"), QStringLiteral("比如"),
                QStringLiteral("举例"), QStringLiteral("如："), QStringLiteral("典型"),
                QStringLiteral("实例"), QStringLiteral("示例"), QStringLiteral("用例"),
                QStringLiteral("example"), QStringLiteral("for instance") });
            item.isBoundary = containsAny(s, { QStringLiteral("不是"), QStringLiteral("不能"),
                QStringLiteral("不可行"), QStringLiteral("不可用"), QStringLiteral("否则"), QStringLiteral("边界"),
                QStringLiteral("前提"), QStringLiteral("仅当"), QStringLiteral("不得") });
            item.isMisconception = containsAny(s, { QStringLiteral("易错"), QStringLiteral("误区"),
                QStringLiteral("常见错误"), QStringLiteral("误以为"), QStringLiteral("并不意味着"),
                QStringLiteral("注意"), QStringLiteral("陷阱"), QStringLiteral("混淆") });
            item.score = (item.isDefinition ? 3.0 : 0.0) + (item.isProposition ? 2.0 : 0.0)
                         + (item.isWhy ? 1.2 : 0.0) + (item.isMechanism ? 1.0 : 0.0)
                         + (item.isExample ? 1.0 : 0.0) + (item.isBoundary ? 0.8 : 0.0);
            if (s.contains(title, Qt::CaseInsensitive))
                item.score += 2.0;
            if (input.passages.size() > idx)
                item.score += 0.6 / (idx + 1.0); // 更相关的段落优先
            all.append(item);
        }
    }

    const auto take = [&all](const QStringList &needles, int limit) {
        QList<Sentence> hits;
        for (const Sentence &s : all)
            if (needles.isEmpty() || containsAny(s.text, needles))
                hits.append(s);
        std::stable_sort(hits.begin(), hits.end(),
                         [](const Sentence &a, const Sentence &b) { return a.score > b.score; });
        QStringList out;
        for (const Sentence &s : hits)
        {
            const QString t = clip(s.text, 260);
            if (!out.contains(t))
                out.append(t);
            if (out.size() >= limit)
                break;
        }
        return out;
    };

    // 2. 概念与定义：强定义句式（是指/定义为/称为/指的是/是一种）优先于宽泛的「是」。
    QList<Sentence> defs;
    for (const Sentence &s : all)
    {
        if (!s.isDefinition || s.text.size() < 14)
            continue;
        double dscore = s.score;
        if (s.text.startsWith(QStringLiteral("为什么")) || s.text.startsWith(QStringLiteral("注意"))
            || s.text.contains(QStringLiteral("如果缺乏")) || s.text.contains(QStringLiteral("若缺乏"))
            || s.text.startsWith(QStringLiteral("例如")) || s.text.startsWith(QStringLiteral("比如")))
            dscore -= 8.0;
        if (s.text.indexOf(title, 0, Qt::CaseInsensitive) >= 0
            && s.text.indexOf(title, 0, Qt::CaseInsensitive) <= 24)
            dscore += 3.0;
        if (containsAny(s.text, { QStringLiteral("是指"), QStringLiteral("定义为"),
            QStringLiteral("指的是"), QStringLiteral("称为"), QStringLiteral("本质是"),
            QStringLiteral("是一种"), QStringLiteral("是一套"), QStringLiteral("是一组"),
            QStringLiteral("refers to"), QStringLiteral("is a") }))
            dscore += 4.0;
        if (s.text.contains(title, Qt::CaseInsensitive))
            dscore += 2.0;
        if (s.text.startsWith(QStringLiteral("不是")) || s.text.startsWith(QStringLiteral("它的缺点")))
            dscore -= 5.0;
        Sentence copy = s;
        copy.score = dscore;
        defs.append(copy);
    }
    std::stable_sort(defs.begin(), defs.end(),
                     [](const Sentence &a, const Sentence &b) { return a.score > b.score; });
    if (!defs.isEmpty())
        card.definition = clip(defs.first().text, 300);
    else if (!isPlaceholderDescription(input.description))
        card.definition = clip(input.description, 300);
    else if (!all.isEmpty())
        card.definition = clip(all.first().text, 300);
    else
        card.missingAspects.append(QStringLiteral("概念定义"));

    // 3. 关键命题与属性：排除定义句，收集关系断言。
    QStringList propositions;
    const QString defKey = card.definition.left(60);
    for (const Sentence &s : all)
    {
        if (!s.isProposition || s.text.startsWith(defKey))
            continue;
        const QString t = clip(s.text, 240);
        if (!propositions.contains(t))
            propositions.append(t);
        if (propositions.size() >= 5)
            break;
    }
    card.keyPropositions = propositions;
    if (card.keyPropositions.isEmpty())
        card.missingAspects.append(QStringLiteral("关键命题与属性"));

    // 4. 为什么重要：资料中的因果/价值句 + 真实知识依赖关系。
    QStringList whyParts = take({ QStringLiteral("为了"), QStringLiteral("目的"),
        QStringLiteral("解决"), QStringLiteral("避免"), QStringLiteral("作用"),
        QStringLiteral("原因"), QStringLiteral("因为"), QStringLiteral("从而"),
        QStringLiteral("使得"), QStringLiteral("优势"), QStringLiteral("意义") }, 2);
    if (!input.prerequisiteNames.isEmpty())
        whyParts.append(QStringLiteral("学习「%1」需要先掌握「%2」，它们构成前置基础。")
                            .arg(title, input.prerequisiteNames.mid(0, 3).join(QStringLiteral("、"))));
    if (!input.successorNames.isEmpty())
        whyParts.append(QStringLiteral("掌握「%1」后才能进一步理解「%2」。")
                            .arg(title, input.successorNames.mid(0, 3).join(QStringLiteral("、"))));
    card.why = whyParts.join(QStringLiteral(" "));
    if (card.why.isEmpty())
        card.missingAspects.append(QStringLiteral("为什么重要"));

    // 5. 核心机制与步骤。
    card.mechanism = take({ QStringLiteral("首先"), QStringLiteral("其次"),
        QStringLiteral("然后"), QStringLiteral("最后"), QStringLiteral("步骤"),
        QStringLiteral("流程"), QStringLiteral("算法"), QStringLiteral("过程"),
        QStringLiteral("依次"), QStringLiteral("遍历"), QStringLiteral("执行"),
        QStringLiteral("初始化"), QStringLiteral("释放"), QStringLiteral("创建"),
        QStringLiteral("转换"), QStringLiteral("①"), QStringLiteral("②") }, 4);
    if (card.mechanism.isEmpty())
        card.mechanism = card.keyPropositions.mid(0, 3);
    if (card.mechanism.isEmpty())
        card.missingAspects.append(QStringLiteral("核心机制与步骤"));

    // 6. 正例与应用：图中的代码块 / 公式行 + 例示句。
    QStringList examples;
    for (int idx = 0; idx < input.passages.size(); ++idx)
    {
        const QString code = extractCode(input.passages.at(idx));
        if (!code.isEmpty())
        {
            examples.append(QStringLiteral("可运行示例：\n```\n%1\n```").arg(code));
            break;
        }
    }
    for (const QString &s : take({ QStringLiteral("例如"), QStringLiteral("比如"),
        QStringLiteral("举例"), QStringLiteral("如："), QStringLiteral("典型"),
        QStringLiteral("实例"), QStringLiteral("示例"), QStringLiteral("用例"),
        QStringLiteral("example") }, 2))
        examples.append(s);
    card.examples = examples;
    if (card.examples.isEmpty())
        card.missingAspects.append(QStringLiteral("正例与应用"));

    // 7. 反例与边界。
    card.counterExamples = take({ QStringLiteral("不是"), QStringLiteral("不能"),
        QStringLiteral("不可行"), QStringLiteral("不可用"), QStringLiteral("否则"), QStringLiteral("边界"),
        QStringLiteral("前提"), QStringLiteral("仅当"), QStringLiteral("不得") }, 2);
    if (card.counterExamples.isEmpty())
        card.missingAspects.append(QStringLiteral("反例与边界条件"));

    // 8. 常见误区与辨析（只引用资料中的表述，不编造具体错因）。
    card.misconceptions = take({ QStringLiteral("易错"), QStringLiteral("误区"),
        QStringLiteral("常见错误"), QStringLiteral("误以为"), QStringLiteral("并不意味着"),
        QStringLiteral("注意"), QStringLiteral("陷阱"), QStringLiteral("混淆") }, 3);
    if (card.misconceptions.isEmpty())
        card.missingAspects.append(QStringLiteral("常见误区"));

    // 9. 关系、标签、目标、练习与自测。
    card.prerequisites = input.prerequisiteNames.mid(0, 5);
    card.successors = input.successorNames.mid(0, 5);
    card.related = input.siblingNames.mid(0, 5);
    card.domain = input.domain;
    card.cognitiveLevel = input.domain == DomainTemplate::Programming
                              || input.domain == DomainTemplate::Math
                              || input.domain == DomainTemplate::PracticeSkill
                          ? QStringLiteral("应用")
                          : QStringLiteral("理解");
    card.knowledgeType = !card.mechanism.isEmpty() && !card.examples.isEmpty()
                         ? QStringLiteral("程序性知识")
                         : (card.keyPropositions.isEmpty() ? QStringLiteral("事实性知识")
                                                          : QStringLiteral("概念性知识"));
    card.objective = objectiveFor(title, input.domain);
    card.practice = practiceFor(title, card, input.domain);
    card.selfCheck = selfCheckFor(title, card);

    // 10. 证据与来源：只保留被实际引用的段落和来源。
    QSet<int> usedIndices;
    for (const Sentence &s : all)
    {
        const QString t = clip(s.text, 260);
        if (card.definition.startsWith(s.text.left(60)) || card.why.contains(s.text.left(60))
            || card.keyPropositions.contains(t) || card.mechanism.contains(t)
            || card.examples.contains(t) || card.counterExamples.contains(t)
            || card.misconceptions.contains(t))
            usedIndices.insert(s.sourceIndex);
    }
    QList<int> sortedIndices = usedIndices.values();
    std::sort(sortedIndices.begin(), sortedIndices.end());
    QStringList sources;
    for (int idx : sortedIndices)
    {
        if (idx < 0 || idx >= input.sourceLines.size())
            continue;
        const QString src = input.sourceLines.at(idx).trimmed();
        if (!src.isEmpty() && !sources.contains(src))
            sources.append(src);
    }
    card.sourceLines = sources.mid(0, 6);
    QStringList quotes;
    for (const Sentence &s : all)
    {
        const QString t = clip(s.text, 260);
        if (card.definition.startsWith(s.text.left(60)) || card.keyPropositions.contains(t)
            || card.mechanism.contains(t) || card.examples.contains(t)
            || card.counterExamples.contains(t) || card.misconceptions.contains(t))
            quotes.append(t);
        if (quotes.size() >= 12)
            break;
    }
    card.sourceQuotes = quotes;
    return card;
}

KnowledgeCard KnowledgeCardBuilder::fromPlainText(const QString &text, const QString &title,
                                                   const QString &subject, DomainTemplate domain)
{
    KnowledgeCard card;
    card.title = title.trimmed();
    card.subject = subject.trimmed();
    card.domain = domain;

    // 内置讲义与手工编写的正文采用「标记：内容」分段，按标记解析而不是套模板。
    struct Mark { const char *label; int field; };
    static const Mark marks[] = {
        { "概念卡：", 0 }, { "概念：", 0 }, { "概念与定义：", 0 },
        { "学习目标：", 1 }, { "本课目标：", 1 },
        { "为什么学：", 2 }, { "为什么：", 2 },
        { "核心原理（据知识点正文与公开资料整理）：", 3 }, { "核心原理：", 3 }, { "正文：", 3 },
        { "示例代码（可直接复制运行）：", 4 }, { "示例说明（据资料整理）：", 4 },
        { "逐段解释：", 5 }, { "示例拆解：", 5 },
        { "易错点：", 6 }, { "常见误区：", 6 },
        { "动手练习：", 7 }, { "练习：", 7 },
        { "自测题：", 8 }, { "自测：", 8 },
        { "参考答案：", 9 },
        { "资料与依据：", 10 }, { "来源：", 10 },
        // 结构化卡片的可读文本回读（防止展示态文本二次保存时丢失字段归属）
        { "【概念与定义】", 0 }, { "【学习目标】", 1 }, { "【为什么重要】", 2 },
        { "【关键命题与属性】", 20 }, { "【核心机制与步骤】", 21 },
        { "【正例与应用】", 22 }, { "【反例与边界条件】", 23 },
        { "【常见误区与辨析】", 24 }, { "【分层练习】", 25 },
        { "【自测与参考答案】", 8 }
    };

    const auto stripItemPrefix = [](const QString &line) {
        QString s = line.trimmed();
        if (s.startsWith(QStringLiteral("- ")))
            s = s.mid(2).trimmed();
        static const QRegularExpression numRe(QStringLiteral("^\\d+[.、]\\s*"));
        return s.replace(numRe, QString()).trimmed();
    };

    QHash<int, QString> parts;
    QHash<int, QStringList> lists;
    QHash<int, int> listFields;
    listFields.insert(20, 20); listFields.insert(21, 21); listFields.insert(22, 22);
    listFields.insert(23, 23); listFields.insert(24, 24); listFields.insert(25, 25);
    int currentField = -1;
    for (const QString &raw : text.split(QLatin1Char('\n')))
    {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        int matched = -1;
        QString rest;
        for (const Mark &m : marks)
        {
            const QString label = QString::fromUtf8(m.label);
            if (line.startsWith(label))
            {
                matched = m.field;
                rest = line.mid(label.size()).trimmed();
                break;
            }
        }
        if (matched >= 0)
            currentField = matched;
        else
            matched = currentField;
        if (matched < 0)
            continue;
        const QString value = rest.isEmpty() ? QString() : rest;
        if (listFields.contains(matched))
        {
            if (!value.isEmpty())
            {
                const QString item = stripItemPrefix(value);
                if (!lists[matched].contains(item))
                    lists[matched].append(item);
            }
            continue;
        }
        if (!value.isEmpty())
            parts[matched] = parts.value(matched).isEmpty()
                                 ? value : parts.value(matched) + QStringLiteral("\n") + value;
    }
    card.keyPropositions = lists.value(20);
    card.mechanism = lists.value(21);
    card.examples = lists.value(22);
    card.counterExamples = lists.value(23);
    card.misconceptions = lists.value(24);
    card.practice = lists.value(25);

    if (parts.contains(0))
        card.definition = clip(parts.value(0), 400);
    if (parts.contains(1))
        card.objective = parts.value(1);
    if (parts.contains(2))
        card.why = clip(parts.value(2), 600);
    if (parts.contains(3))
    {
        const QString body = parts.value(3);
        for (const QString &s : splitSentences(body))
            card.keyPropositions.append(clip(s, 260));
        card.mechanism = card.keyPropositions.mid(0, 5);
    }
    if (parts.contains(4))
        card.examples.append(parts.value(4).left(1800));
    if (parts.contains(5))
    {
        const QString walk = parts.value(5);
        for (const QString &s : splitSentences(walk))
            card.counterExamples.append(clip(s, 240));
    }
    if (parts.contains(6))
    {
        for (const QString &s : splitSentences(parts.value(6)))
            card.misconceptions.append(clip(s, 240));
        if (card.misconceptions.isEmpty())
            card.misconceptions.append(clip(parts.value(6), 260));
    }
    if (parts.contains(7))
        card.practice.append(parts.value(7));
    if (parts.contains(8) || parts.contains(9))
    {
        card.selfCheck = parts.value(8);
        if (!parts.value(9).isEmpty())
            card.selfCheck += QStringLiteral("\n参考答案：") + parts.value(9);
    }
    if (parts.contains(10))
    {
        for (const QString &line : parts.value(10).split(QLatin1Char('\n')))
        {
            const QString s = line.trimmed();
            if (!s.isEmpty())
                card.sourceLines.append(s);
        }
    }
    if (card.definition.isEmpty())
        card.definition = clip(text.section(QStringLiteral("\n\n"), 0, 0), 300);
    if (card.objective.isEmpty())
        card.objective = objectiveFor(title.isEmpty() ? QStringLiteral("本知识点") : title, domain);
    if (card.practice.isEmpty())
        card.practice = practiceFor(title.isEmpty() ? QStringLiteral("本知识点") : title, card, domain);
    if (card.selfCheck.isEmpty())
        card.selfCheck = selfCheckFor(title.isEmpty() ? QStringLiteral("本知识点") : title, card);
    card.sourceQuotes = splitSentences(text).mid(0, 12);
    card.cognitiveLevel = domain == DomainTemplate::Programming || domain == DomainTemplate::Math
                          ? QStringLiteral("应用") : QStringLiteral("理解");
    card.knowledgeType = !card.mechanism.isEmpty() ? QStringLiteral("程序性知识")
                                                  : QStringLiteral("概念性知识");
    return card;
}

QStringList KnowledgeCardBuilder::propositions(const KnowledgeCard &card)
{
    QStringList out;
    if (!card.definition.isEmpty())
        out.append(card.definition);
    out.append(card.keyPropositions);
    return out;
}

} // namespace application
} // namespace kf
