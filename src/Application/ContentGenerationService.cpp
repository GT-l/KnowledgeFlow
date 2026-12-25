#include "Application/ContentGenerationService.h"
#include "Application/KnowledgeCardBuilder.h"
#include "Application/StarterCourse.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>

#include "Application/CurriculumValidator.h"
#include "Application/DependencyService.h"
#include "Application/TeachingQualityValidator.h"
#include "Domain/TeachingStrategy.h"
#include "Infrastructure/DomainProfileStore.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

using namespace domain;

namespace
{

QString clipped(const QString &text, int maxChars)
{
    const QString t = text.trimmed();
    if (t.size() <= maxChars)
        return t;
    return t.left(maxChars) + QStringLiteral("…");
}

QString numberedList(const QStringList &items, int limit)
{
    QStringList out;
    for (int i = 0; i < items.size() && i < limit; ++i)
    {
        const QString t = items.at(i).trimmed();
        if (!t.isEmpty())
            out += QStringLiteral("%1. %2").arg(i + 1).arg(t);
    }
    return out.join(QLatin1Char('\n'));
}

/// 抽取资料中可复制的代码块：优先 ``` 围栏，否则收集像代码的行。
QString extractCodeBlock(const QString &material)
{
    if (material.isEmpty())
        return QString();
    const int fence = material.indexOf(QStringLiteral("```"));
    if (fence >= 0)
    {
        int bodyStart = fence + 3;
        // 跳过 ``` 后的语言标识一行
        const int lineEnd = material.indexOf(QLatin1Char('\n'), bodyStart);
        if (lineEnd > bodyStart)
            bodyStart = lineEnd + 1;
        const int close = material.indexOf(QStringLiteral("```"), bodyStart);
        const QString body = close > bodyStart ? material.mid(bodyStart, close - bodyStart).trimmed()
                                               : material.mid(bodyStart).trimmed();
        if (!body.isEmpty())
            return body.left(2000);
    }
    QStringList codeLines;
    for (const QString &raw : material.split(QLatin1Char('\n')))
    {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        const bool codeLike = line.startsWith(QLatin1Char('#')) || line.startsWith(QStringLiteral("//"))
                              || line.startsWith(QStringLiteral("def "))
                              || line.startsWith(QStringLiteral("print("))
                              || line.startsWith(QStringLiteral("return "))
                              || line.contains(QLatin1Char('{')) || line.contains(QLatin1Char('}'))
                              || line.endsWith(QLatin1Char(';'));
        if (codeLike)
            codeLines << line;
        if (codeLines.size() >= 30)
            break;
    }
    return codeLines.join(QLatin1Char('\n')).left(2000);
}

QStringList linesWithAny(const QString &material, const QStringList &needles)
{
    QStringList out;
    for (const QString &raw : material.split(QLatin1Char('\n')))
    {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        for (const QString &needle : needles)
            if (line.contains(needle))
            {
                out << line;
                break;
            }
        if (out.size() >= 4)
            break;
    }
    return out;
}

QString templateVerb(DomainTemplate tmpl)
{
    switch (tmpl)
    {
    case DomainTemplate::Programming: return QStringLiteral("编写并运行代码");
    case DomainTemplate::Math: return QStringLiteral("完成计算或推导");
    case DomainTemplate::Engineering: return QStringLiteral("落地到工程场景并验证");
    case DomainTemplate::Theory: return QStringLiteral("结合实例说清原理");
    case DomainTemplate::NaturalScience: return QStringLiteral("用观察或实验说明现象与原因");
    case DomainTemplate::PracticeSkill: return QStringLiteral("按步骤完成一次实际操作");
    }
    return QStringLiteral("应用");
}

void buildDependencyMaps(infra::Database &db, qint64 subjectId,
                         QHash<qint64, QStringList> *prerequisites,
                         QHash<qint64, QStringList> *successors)
{
    if (!prerequisites || !successors)
        return;
    DependencyService dependency(db);
    DependencyGraph graph;
    if (!dependency.build(subjectId, DependencyOptions{}, &graph).isOk())
        return;
    for (const DependencyEdge &e : graph.edges)
    {
        if (!e.fromName.trimmed().isEmpty() && !prerequisites->value(e.toId).contains(e.fromName))
            (*prerequisites)[e.toId].append(e.fromName);
        if (!e.toName.trimmed().isEmpty() && !successors->value(e.fromId).contains(e.toName))
            (*successors)[e.fromId].append(e.toName);
    }
}

const infra::CurriculumRepository::JobRow *latestJobForLesson(
    const QList<infra::CurriculumRepository::JobRow> &jobs, qint64 lessonId)
{
    const infra::CurriculumRepository::JobRow *found = nullptr;
    for (const auto &job : jobs)
    {
        const QJsonDocument doc = QJsonDocument::fromJson(job.payloadJson.toUtf8());
        if (!doc.isObject())
            continue;
        if (doc.object().value(QStringLiteral("lessonId")).toVariant().toLongLong() == lessonId)
            found = &job; // jobs 按 id 升序，取最后一条
    }
    return found;
}

} // namespace

ContentGenerationService::ContentGenerationService(infra::Database &db,
                                                   std::shared_ptr<ISemanticEnhancer> enhancer)
    : m_db(db), m_enhancer(std::move(enhancer))
{
}

QString ContentGenerationService::algorithmVersion()
{
    return QStringLiteral("e12rc-content-v1");
}

DomainTemplate ContentGenerationService::detectTemplate(const QString &topic, const QString &contentHint)
{
    // 领域判断来自可扩展策略注册表（不在核心业务逻辑硬编码领域分支）。
    return TeachingStrategyRegistry::instance().resolve(topic, contentHint);
}

QList<SectionType> ContentGenerationService::moduleTypes(DomainTemplate tmpl)
{
    QList<SectionType> out;
    const TeachingStrategyProfile profile = TeachingStrategyRegistry::instance().profile(tmpl);
    for (const TeachingModuleSpec &spec : profile.modules)
        out.append(spec.type);
    return out;
}

int ContentGenerationService::moduleCount(DomainTemplate tmpl)
{
    return moduleTypes(tmpl).size();
}

QList<SectionDraft> ContentGenerationService::composeSections(
    const LessonMaterial &m, DomainTemplate tmpl, const ResourceKnowledgePoint *llmLesson)
{
    QHash<SectionType, QString> overrides;
    if (llmLesson)
    {
        const QString summary = llmLesson->summary.trimmed();
        const QString content = llmLesson->content.trimmed();
        const QString example = llmLesson->example.trimmed();
        const QString pitfalls = llmLesson->pitfalls.trimmed();
        const QString selfCheck = llmLesson->selfCheck.trimmed();
        if (!summary.isEmpty())
            overrides.insert(SectionType::Concept, summary);
        if (!content.isEmpty())
            overrides.insert(SectionType::Principle, content);
        if (!example.isEmpty())
            overrides.insert(SectionType::Example, example);
        if (!pitfalls.isEmpty())
            overrides.insert(SectionType::Pitfall, pitfalls);
        if (!selfCheck.isEmpty())
            overrides.insert(SectionType::SelfCheck, selfCheck);
    }
    return composeSectionsFor(m, TeachingStrategyRegistry::instance().profile(tmpl), overrides);
}

QList<SectionDraft> ContentGenerationService::composeSectionsFor(
    const LessonMaterial &m, const TeachingStrategyProfile &profile,
    const QHash<SectionType, QString> &llmOverrides)
{
    const DomainTemplate tmpl = profile.id;
    const QString title = m.lessonTitle.trimmed().isEmpty() ? QStringLiteral("本课") : m.lessonTitle.trimmed();
    const QString subject = m.subjectName.trimmed().isEmpty() ? QStringLiteral("当前主题") : m.subjectName.trimmed();
    const QString desc = m.knowledgeDescription.trimmed();
    const QString content = m.knowledgeContent.trimmed();

    QStringList evidence;
    for (const QString &e : m.evidenceTexts)
    {
        const QString t = e.trimmed();
        if (!t.isEmpty() && !content.contains(t) && !evidence.contains(t))
            evidence.append(t);
    }
    QString evidenceBlock;
    for (int i = 0; i < evidence.size() && i < 5; ++i)
    {
        if (!evidenceBlock.isEmpty())
            evidenceBlock += QLatin1Char('\n');
        evidenceBlock += clipped(evidence.at(i), 600);
    }

    // 正文与简介同时存在时都要保留：简介常给出定义，正文给出展开依据，
    // 只取其一会让默认课程内容突然变薄。
    QStringList materialParts;
    if (!content.isEmpty())
        materialParts.append(content);
    if (!desc.isEmpty() && (content.isEmpty() || !content.contains(desc)))
        materialParts.append(desc);
    if (!evidenceBlock.isEmpty() && !materialParts.contains(evidenceBlock))
        materialParts.append(evidenceBlock);
    QString material = materialParts.join(QStringLiteral("\n\n")).trimmed();
    if (material.size() > 3600)
        material = clipped(material, 3600);

    // 结构化知识卡优先：知识点正文已是「定义 + 命题 + 机制 + 正反例 + 误区 + 练习 + 自测」
    // 时，直接按卡片组织教学模块，杜绝一句半句模板套话。旧版纯文本正文按标记解析成卡片。
    domain::KnowledgeCard card = domain::KnowledgeCard::fromContent(content, title);
    if (!card.isValid() && !content.isEmpty())
        card = KnowledgeCardBuilder::fromPlainText(content, title, subject, tmpl);
    const bool hasCard = card.isValid() && card.completeness() >= 4;

    const QString code = extractCodeBlock(material);

    QString evJson = QStringLiteral("[]");
    if (!m.evidenceRefs.isEmpty())
    {
        QJsonArray arr;
        for (const QString &ref : m.evidenceRefs)
            if (!ref.trimmed().isEmpty())
                arr.append(ref.trimmed());
        if (!arr.isEmpty())
            evJson = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    const QString conceptOverride = llmOverrides.value(SectionType::Concept).trimmed();
    QString baseConcept;
    if (!conceptOverride.isEmpty())
        baseConcept = conceptOverride;
    else if (hasCard && !card.definition.isEmpty())
        baseConcept = clipped(card.definition, 500);
    else if (!content.isEmpty())
        baseConcept = clipped(content.section(QStringLiteral("\n\n"), 0, 0), 500);
    else if (!desc.isEmpty())
        baseConcept = clipped(desc, 200);
    else if (!evidence.isEmpty())
        baseConcept = clipped(evidence.first(), 120);
    else
        baseConcept = QStringLiteral("本节围绕「%1」展开，属于「%2」知识体系的课程内容。").arg(title, subject);

    QStringList prereq = m.prerequisiteNames;
    prereq.removeDuplicates();
    QStringList succ = m.successorNames;
    succ.removeDuplicates();
    QStringList siblings = m.siblingTitles;
    siblings.removeDuplicates();

    QHash<SectionType, SectionDraft> built;
    auto add = [&built, &evJson](SectionType type, const QString &text, ContentOrigin origin,
                                 bool tiedToEvidence) {
        SectionDraft s;
        s.type = type;
        s.content = text.trimmed();
        s.origin = origin;
        s.evidenceJson = tiedToEvidence ? evJson : QStringLiteral("[]");
        built.insert(type, s);
    };

    // 1. 概念卡：定义 + 从资料中抽取的关键命题与属性（不是一句半句术语）。
    QString conceptText = QStringLiteral("概念卡：「%1」——%2").arg(title, baseConcept);
    if (hasCard && !card.keyPropositions.isEmpty())
        conceptText += QStringLiteral("\n关键命题与属性：\n")
                       + numberedList(card.keyPropositions, 4);
    add(SectionType::Concept, conceptText, ContentOrigin::SystemSummary, true);

    // 2. 学习目标（ABCD：主体 + 行为 + 条件 + 程度）
    add(SectionType::Objective,
        hasCard && !card.objective.isEmpty()
            ? QStringLiteral("学习目标：%1").arg(card.objective)
            : QStringLiteral("学完本节，你能够：① 用自己的话解释「%1」的核心含义与作用；"
                             "② 说明它解决什么问题、在什么条件下使用；③ %2，完成一次可验证的练习。")
                  .arg(title, templateVerb(tmpl)),
        ContentOrigin::SystemSummary, false);

    // 3. 为什么学：优先用卡片中的因果与依赖事实。
    QString why = (hasCard && !card.why.isEmpty())
                      ? QStringLiteral("为什么学：%1").arg(card.why)
                      : QStringLiteral("为什么学：「%1」是「%2」知识体系中的一环。").arg(title, subject);
    if (!prereq.isEmpty() && !why.contains(prereq.first()))
        why += QStringLiteral(" 学习本节前建议先掌握「%1」。").arg(prereq.join(QStringLiteral("」「")));
    if (why == QStringLiteral("为什么学：「%1」是「%2」知识体系中的一环。").arg(title, subject))
        why += QStringLiteral(" 掌握它能帮助你理解后续内容，并减少在相关场景中的误用。");
    add(SectionType::Why, why, ContentOrigin::SystemSummary, false);

    // 4. 核心原理（可学性门槛：≥80 字）：按「命题 → 机制步骤 → 资料原文」组织。
    QString principle;
    if (hasCard && (!card.mechanism.isEmpty() || !card.keyPropositions.isEmpty()))
    {
        QStringList blocks;
        blocks.append(QStringLiteral("核心原理：据「%1」的知识点卡片与公开资料整理").arg(title));
        if (!card.keyPropositions.isEmpty())
            blocks.append(QStringLiteral("关键命题：\n%1").arg(numberedList(card.keyPropositions, 5)));
        if (!card.mechanism.isEmpty())
            blocks.append(QStringLiteral("机制与步骤：\n%1").arg(numberedList(card.mechanism, 5)));
        if (!card.examples.isEmpty())
            blocks.append(QStringLiteral("应用线索：%1").arg(clipped(card.examples.first(), 400)));
        if (!material.isEmpty())
            blocks.append(QStringLiteral("资料依据与展开：\n%1").arg(clipped(material, 1200)));
        principle = blocks.join(QStringLiteral("\n\n"));
    }
    else if (!material.isEmpty())
        principle = QStringLiteral("核心原理：据知识点正文与公开资料整理\n%1")
                        .arg(clipped(material, 2600));
    else
        principle = QStringLiteral("资料不足：暂无「%1」的正文或资料依据，无法形成核心原理。").arg(title);
    add(SectionType::Principle, principle, ContentOrigin::SystemSummary, true);

    // 5. 公式 / 形式化要点（按领域模板）
    QString formula;
    switch (tmpl)
    {
    case DomainTemplate::Math:
    {
        const QStringList formulaLines = linesWithAny(material, { QStringLiteral("="),
                                                                  QStringLiteral("公式"),
                                                                  QStringLiteral("→") });
        if (!formulaLines.isEmpty())
            formula = QStringLiteral("公式/关系式（摘自资料）：\n%1").arg(formulaLines.join(QLatin1Char('\n')));
        else
            formula = QStringLiteral("本节以概念理解为主，资料中未给出显式公式；可先掌握定性关系，再结合示例推导。");
        break;
    }
    case DomainTemplate::Programming:
        formula = QStringLiteral("语法/接口要点：\n- 结合示例代码关注调用方式、参数与返回值；\n"
                                 "- 注意边界条件与错误处理；\n- 复制代码后先运行，再做一处变式观察结果。");
        break;
    case DomainTemplate::Engineering:
        formula = QStringLiteral("规范/约束要点：\n- 明确输入、输出与边界条件；\n- 记录关键步骤与验证方式；\n"
                                 "- 关注失败场景与回退策略。");
        break;
    case DomainTemplate::Theory:
        formula = desc.isEmpty()
                      ? QStringLiteral("形式化表述：以「%1」的定义与前提条件为核心，可用「如果…那么…」的命题形式整理理解。")
                            .arg(title)
                      : QStringLiteral("形式化表述：%1").arg(clipped(desc, 200));
        break;
    case DomainTemplate::NaturalScience:
        formula = QStringLiteral("变量与关系要点：\n- 明确变化的变量、被观察的量与保持不变的条件；\n"
                                 "- 记录现象与结论之间的因果关系；\n- 改变一个条件再观察结果如何变化。");
        break;
    case DomainTemplate::PracticeSkill:
        formula = QStringLiteral("操作要点：\n- 动作顺序与每一步的判断标准；\n- 安全注意事项与常见失误；\n"
                                 "- 练习次数与自我检查方式。");
        break;
    }
    add(SectionType::Formula, formula, ContentOrigin::SystemSummary, true);

    // 6. 学习步骤：优先给出资料中的真实机制与步骤。
    QString stepsText;
    if (hasCard && !card.mechanism.isEmpty())
        stepsText = QStringLiteral("学习步骤（据资料整理）：\n%1\n5. 完成分层练习并用自测题核对要点。")
                        .arg(numberedList(card.mechanism, 4));
    else
        stepsText = QStringLiteral("学习步骤：\n1. 先复述「%1」要解决的问题；\n2. 对照核心原理拆解关键概念与前提条件；\n"
                                   "3. 跟着示例逐段复现并记录结果；\n4. 完成练习，用自测题检查是否真正理解。")
                        .arg(title);
    add(SectionType::Steps, stepsText, ContentOrigin::SystemSummary, hasCard && !card.mechanism.isEmpty());

    // 7. 示例（可学性门槛：≥40 字；编程模板必须有可复制代码）
    QString example;
    if (hasCard && !card.examples.isEmpty())
        example = QStringLiteral("示例与应用（据资料整理）：\n%1").arg(card.examples.mid(0, 2).join(QStringLiteral("\n\n")));
    else if (!code.isEmpty())
        example = QStringLiteral("示例代码（可直接复制运行）：\n```\n%1\n```\n"
                                 "结合下方逐段解释，先运行再修改一处条件观察变化。")
                      .arg(code);
    else if (material.size() >= 40)
        example = QStringLiteral("示例说明（据资料整理）：\n%1\n请把它拆成前提条件、执行步骤与结果三部分复现。")
                      .arg(clipped(material, 900));
    else
        example = QStringLiteral("资料中暂无可用示例（需至少 40 字资料），请补充资料或启用 AI 增强后重试。");
    add(SectionType::Example, example, ContentOrigin::SystemSummary, true);

    // 8. 示例逐段解释：用卡片中的命题与边界条件解释，而不是空泛步骤。
    QString walkthrough;
    if (hasCard && (!card.keyPropositions.isEmpty() || !card.counterExamples.isEmpty()))
    {
        QStringList parts;
        parts.append(QStringLiteral("逐段解释（据资料命题）："));
        for (int i = 0; i < qMin(3, card.keyPropositions.size()); ++i)
            parts.append(QStringLiteral("%1. %2").arg(i + 1).arg(card.keyPropositions.at(i)));
        if (!card.counterExamples.isEmpty())
            parts.append(QStringLiteral("边界校验：%1").arg(card.counterExamples.first()));
        walkthrough = parts.join(QLatin1Char('\n'));
    }
    else if (!code.isEmpty())
        walkthrough = QStringLiteral("逐段解释：\n1. 准备：确认运行环境与前置知识；\n"
                                     "2. 执行：按示例自上而下逐行运行，观察每步输出；\n"
                                     "3. 验证：对照原理检查结果是否符合预期；\n"
                                     "4. 变式：修改一个条件再运行一次，解释差异。");
    else if (!material.isEmpty())
        walkthrough = QStringLiteral("示例拆解：\n① 前提条件：明确本节概念成立的条件；② 执行步骤：按示例顺序操作；"
                                     "③ 结果验证：对照原理检查结果；④ 变式练习：改变一个条件再观察。");
    else
        walkthrough = QStringLiteral("暂无示例可供拆解，补齐资料后可根据示例逐段解释。");
    add(SectionType::ExampleWalkthrough, walkthrough, ContentOrigin::SystemSummary, !code.isEmpty());

    // 9. 对比理解：结合知识卡中的相关概念与同主题节点。
    QString comparison;
    QStringList compareNames = hasCard ? card.related : QStringList();
    for (const QString &s : siblings)
        if (compareNames.size() >= 4)
            break;
        else if (!compareNames.contains(s))
            compareNames.append(s);
    if (!compareNames.isEmpty())
        comparison = QStringLiteral("对比理解：与「%1」同属「%2」知识体系，但关注的问题与适用场景不同；"
                                    "学习时逐一核对定义、前提条件与适用边界，避免混用。")
                         .arg(compareNames.mid(0, 4).join(QStringLiteral("」「")), subject);
    else
        comparison = QStringLiteral("对比理解：本节聚焦「%1」，可与同主题下已学概念对照，梳理各自的适用场景。")
                         .arg(title);
    add(SectionType::Comparison, comparison, ContentOrigin::SystemSummary, false);

    // 10. 常见误区与反例：优先资料中的边界与易错表述。
    QStringList pitfallParts;
    if (hasCard)
    {
        pitfallParts.append(card.counterExamples.mid(0, 2));
        pitfallParts.append(card.misconceptions.mid(0, 3));
    }
    if (pitfallParts.isEmpty())
        pitfallParts.append(QStringLiteral("只背结论，不理解适用前提与边界条件；把「%1」与相近概念混用。").arg(title));
    add(SectionType::Pitfall,
        QStringLiteral("常见误区与边界辨析：\n%1").arg(numberedList(pitfallParts, 5)),
        ContentOrigin::SystemSummary, hasCard && !card.counterExamples.isEmpty());

    // 11. 依赖关系（顺序 / 包含 / 相关三类语义边）
    const QStringList relPrereq = hasCard && !card.prerequisites.isEmpty() ? card.prerequisites : prereq;
    const QStringList relSucc = hasCard && !card.successors.isEmpty() ? card.successors : succ;
    QString relation = QStringLiteral("依赖关系：");
    relation += relPrereq.isEmpty()
                    ? QStringLiteral("本节在依赖图中无显式前置，可直接学习。")
                    : QStringLiteral("先修：学习本节前建议先掌握「%1」。").arg(relPrereq.join(QStringLiteral("」「")));
    relation += relSucc.isEmpty()
                    ? QStringLiteral(" 暂无显式后续课时。")
                    : QStringLiteral(" 后续：学完本节后可继续「%1」。").arg(relSucc.join(QStringLiteral("」「")));
    if (!compareNames.isEmpty())
        relation += QStringLiteral(" 相关：%1。").arg(compareNames.mid(0, 3).join(QStringLiteral("、")));
    add(SectionType::Relation, relation, ContentOrigin::SystemSummary, false);

    // 12. 练习：优先分层练习（基础巩固 / 理解辨析 / 应用迁移）。
    QString practice;
    if (hasCard && !card.practice.isEmpty())
        practice = QStringLiteral("分层练习：\n%1").arg(numberedList(card.practice, 4));
    else
    switch (tmpl)
    {
    case DomainTemplate::Programming:
        practice = QStringLiteral("练习：编写并运行一段小程序，运用「%1」完成指定功能，再修改一处条件并解释输出变化。")
                       .arg(title);
        break;
    case DomainTemplate::Math:
        practice = QStringLiteral("练习：围绕「%1」完成一道计算或推导题，写出每一步依据，再换一组数据验证。")
                       .arg(title);
        break;
    case DomainTemplate::Engineering:
        practice = QStringLiteral("练习：把「%1」应用到一个工程场景，写出输入、处理步骤、验证方式与失败回退。")
                       .arg(title);
        break;
    case DomainTemplate::Theory:
        practice = QStringLiteral("练习：用自己的话解释「%1」，并举一个适用场景和一个不适用场景，说明理由。")
                       .arg(title);
        break;
    case DomainTemplate::NaturalScience:
        practice = QStringLiteral("练习：围绕「%1」设计一次观察或实例分析，记录变量、条件与结论，并解释原因。")
                       .arg(title);
        break;
    case DomainTemplate::PracticeSkill:
        practice = QStringLiteral("练习：按步骤完成一次「%1」的实际操作，记录完成标准与需要改进的地方。")
                       .arg(title);
        break;
    }
    add(SectionType::Practice, practice, ContentOrigin::SystemSummary, false);

    // 13. 自测（可学性门槛：≥20 字且含参考答案；答案引用真实定义与命题）
    QString selfCheck;
    if (hasCard && !card.selfCheck.isEmpty())
        selfCheck = card.selfCheck;
    else
        selfCheck = QStringLiteral("自测题：不查看上文，用自己的话说明「%1」解决什么问题，并举一个适用场景。\n"
                                   "参考答案：能说明其定义、作用与使用条件即可；可对照概念卡与核心原理检查要点是否齐全。")
                        .arg(title);
    add(SectionType::SelfCheck, selfCheck, ContentOrigin::SystemSummary, false);

    // 14. 小结：回扣定义与核心命题。
    QString summaryText = QStringLiteral("小结：本节围绕「%1」——%2 请通过练习与自测巩固理解。")
                              .arg(title, clipped(baseConcept, 120));
    if (hasCard && !card.keyPropositions.isEmpty())
        summaryText += QStringLiteral("\n核心命题：%1").arg(clipped(card.keyPropositions.first(), 160));
    if (hasCard && !card.missingAspects.isEmpty())
        summaryText += QStringLiteral("\n资料缺口：%1（已如实标注，未用模板补全）")
                           .arg(card.missingAspects.join(QStringLiteral("、")));
    add(SectionType::Summary, summaryText, ContentOrigin::SystemSummary, false);

    // 15. 延伸学习
    QString further = relSucc.isEmpty()
                          ? QStringLiteral("延伸学习：继续浏览主题「%1」下的其他课时，比较相近概念的差异并补齐练习。")
                                .arg(subject)
                          : QStringLiteral("延伸学习：建议继续学习后续课时「%1」，把本节概念应用到更完整的场景中。")
                                .arg(relSucc.mid(0, 3).join(QStringLiteral("」「")));
    add(SectionType::Further, further, ContentOrigin::SystemSummary, false);

    // 16. 资料与依据
    QStringList sourceLines = m.sourceLines;
    if (hasCard)
        for (const QString &s : card.sourceLines)
            if (!sourceLines.contains(s))
                sourceLines.append(s);
    QString source;
    if (!sourceLines.isEmpty())
        source = QStringLiteral("资料与依据：\n- %1").arg(sourceLines.mid(0, 6).join(QStringLiteral("\n- ")));
    else
        source = QStringLiteral("资料与依据：本节由主题「%1」的知识点与依赖关系整理（system_summary），暂无外部资料引用。")
                     .arg(subject);
    add(SectionType::Source, source, ContentOrigin::SystemSummary, !sourceLines.isEmpty());

    const auto guide = StarterCourse::sections(content);
    for (auto it = guide.constBegin(); it != guide.constEnd(); ++it)
        add(it.key(), it.value(), ContentOrigin::PackSeed, true);

    // 按该教学策略的模块清单与顺序输出（动态模块，不再是固定 16 项）。
    QList<SectionDraft> out;
    out.reserve(profile.modules.size());
    for (const TeachingModuleSpec &spec : profile.modules)
    {
        const QString overrideText = llmOverrides.value(spec.type).trimmed();
        if (!overrideText.isEmpty())
        {
            SectionDraft s;
            s.type = spec.type;
            s.content = overrideText;
            s.origin = ContentOrigin::ModelGenerated;
            s.evidenceJson = built.value(spec.type).evidenceJson;
            out.append(s);
            continue;
        }
        if (!built.contains(spec.type))
            continue;
        SectionDraft s = built.value(spec.type);
        if (s.content.isEmpty())
            continue;
        out.append(s);
    }
    return out;
}

AppError ContentGenerationService::generateOne(const infra::CurriculumRepository::LessonRow &lesson,
                                               const QString &subjectName, DomainTemplate tmpl,
                                               const ContentGenerationOptions &options,
                                               const QList<infra::CurriculumRepository::JobRow> &jobs,
                                               const QHash<qint64, QStringList> &prerequisites,
                                               const QHash<qint64, QStringList> &successors,
                                               ContentGenerationReport *report)
{
    infra::CurriculumRepository repo(m_db);
    // 用户修改过的课时不覆盖（E12-A 决策 3 的保护语义）。
    if (lesson.userModified)
    {
        ++report->skippedUserModified;
        return AppError::ok();
    }

    const TeachingStrategyProfile profile =
        TeachingStrategyRegistry::instance().profile(tmpl);

    QList<infra::CurriculumRepository::SectionRow> existing;
    (void)repo.listSections(lesson.id, &existing);
    const int existingCount = existing.size();
    const infra::CurriculumRepository::JobRow *job = latestJobForLesson(jobs, lesson.id);

    // 缓存：已有本策略全部模块章节且任务已完成（或课时本来 ready）→ 不重复生成、不重复请求 LLM。
    if (!options.force && existingCount >= profile.modules.size()
        && ((job && job->status == QStringLiteral("done")) || lesson.status == LessonStatus::Ready))
    {
        ++report->skippedCached;
        return AppError::ok();
    }

    qint64 jobId = job ? job->id : 0;
    const int retryCount = job ? job->retryCount + 1 : 0;
    if (!job)
    {
        QJsonObject payload;
        payload.insert(QStringLiteral("lessonId"), lesson.id);
        (void)repo.createJob(lesson.subjectId, QStringLiteral("content"), payload, &jobId);
    }
    (void)repo.updateJob(jobId, QStringLiteral("running"), retryCount, 0, QString());

    // 组装资料：课时映射知识点 + 原文证据 + 同主题其他概念（仅用于对比/延伸文本）。
    LessonMaterial material;
    material.lessonTitle = lesson.title;
    material.subjectName = subjectName;

    QList<qint64> knowledgeIds;
    (void)repo.listLessonKnowledgeIds(lesson.id, &knowledgeIds);
    infra::KnowledgeRepository knowledgeRepo(m_db);
    qint64 primaryKnowledgeId = knowledgeIds.isEmpty() ? 0 : knowledgeIds.first();
    if (primaryKnowledgeId > 0)
    {
        KnowledgeNode node;
        if (knowledgeRepo.findNode(primaryKnowledgeId, &node).isOk())
        {
            material.knowledgeDescription = node.description;
            material.knowledgeContent = node.content;
            material.evidenceRefs.append(QStringLiteral("knowledge:%1").arg(primaryKnowledgeId));
        }
        QList<KnowledgeEvidence> evidenceList;
        if (knowledgeRepo.listEvidence(primaryKnowledgeId, &evidenceList).isOk())
        {
            for (const KnowledgeEvidence &ev : evidenceList)
            {
                const QString text = ev.evidenceText.trimmed();
                if (text.isEmpty())
                    continue;
                if (ev.relationType == QStringLiteral("discovery_tree"))
                    continue;
                material.evidenceTexts.append(text);
                QString label = ev.resourceTitle.trimmed();
                if (label.isEmpty())
                    label = lesson.title;
                QString line = ev.resourceUrl.trimmed().isEmpty()
                                         ? QStringLiteral("《%1》").arg(label)
                                         : QStringLiteral("《%1》%2").arg(label, ev.resourceUrl.trimmed());
                if (ev.segmentId > 0)
                    line += QStringLiteral(" · 段落 #%1").arg(ev.segmentId);
                if (!material.sourceLines.contains(line))
                    material.sourceLines.append(line);
                if (material.evidenceRefs.size() < 8 && !ev.resourceUrl.trimmed().isEmpty())
                    material.evidenceRefs.append(ev.resourceUrl.trimmed());
            }
        }
        if (material.knowledgeDescription.isEmpty() && material.knowledgeContent.isEmpty()
            && material.evidenceTexts.isEmpty())
        {
            material.evidenceRefs.clear(); // 无任何资料依据时不伪造证据引用
        }
    }
    material.prerequisiteNames = prerequisites.value(primaryKnowledgeId);
    material.successorNames = successors.value(primaryKnowledgeId);

    QList<KnowledgeNode> allNodes;
    if (knowledgeRepo.listNodes(lesson.subjectId, &allNodes).isOk())
    {
        for (const KnowledgeNode &n : allNodes)
        {
            if (n.id == primaryKnowledgeId || n.name == lesson.title)
                continue;
            if (n.reviewStatus == KnowledgeReviewStatus::Archived)
                continue;
            material.siblingTitles.append(n.name);
            if (material.siblingTitles.size() >= 6)
                break;
        }
    }

    // LLM 可选增强：按策略 + 模块清单生成结构化微课（新 Schema）；
    // 失败/未配置自动回落规则与证据，不中断生成。
    QList<SectionDraft> sections;
    bool usedLlm = false;
    if (options.allowLlm && m_enhancer && m_enhancer->available())
    {
        QStringList hints;
        if (!material.knowledgeDescription.isEmpty())
            hints.append(QStringLiteral("已有简介：%1").arg(clipped(material.knowledgeDescription, 200)));
        for (const QString &t : material.evidenceTexts.mid(0, 4))
            hints.append(clipped(t, 300));
        if (!material.knowledgeContent.isEmpty())
            hints.append(clipped(material.knowledgeContent, 600));

        QStringList moduleKeys;
        for (const TeachingModuleSpec &spec : profile.modules)
            moduleKeys.append(domain::toString(spec.type));

        StructuredLesson structured;
        const AppError llmErr = m_enhancer->generateStructuredLesson(
            subjectName, lesson.title, profile.key, moduleKeys,
            hints.join(QLatin1Char('\n')).left(1800), &structured);
        if (llmErr.isOk())
        {
            QHash<SectionType, QString> overrides;
            for (const TeachingModuleSpec &spec : profile.modules)
            {
                const QString text =
                    structured.moduleContents.value(domain::toString(spec.type)).trimmed();
                if (!text.isEmpty())
                {
                    overrides.insert(spec.type, text);
                    usedLlm = true;
                }
            }
            sections = composeSectionsFor(material, profile, overrides);
        }
        else
        {
            if (llmErr.code() != ErrorCode::LlmUnavailable)
                report->notes.append(QStringLiteral("「%1」LLM 增强失败（%2），已回落规则与资料")
                                         .arg(lesson.title, llmErr.message()));
            sections = composeSectionsFor(material, profile, QHash<SectionType, QString>());
        }
    }
    else
    {
        sections = composeSectionsFor(material, profile, QHash<SectionType, QString>());
    }

    AppError err = repo.saveSections(lesson.id, sections, QString(), domain::toString(tmpl));
    if (!err.isOk())
    {
        (void)repo.updateJob(jobId, QStringLiteral("failed"), retryCount, 0, err.message());
        report->notes.append(QStringLiteral("「%1」章节落库失败：%2").arg(lesson.title, err.message()));
        return err;
    }

    const TeachingQualityReport quality =
        TeachingQualityValidator::evaluate(sections, profile, lesson.title);
    (void)repo.setLessonStatus(lesson.id,
                               quality.passed ? LessonStatus::Ready : LessonStatus::Draft);
    (void)repo.setLessonOrigin(lesson.id, domain::toString(usedLlm ? ContentOrigin::Hybrid
                                                                    : ContentOrigin::SystemSummary));
    int totalChars = 0;
    for (const SectionDraft &s : sections)
        totalChars += s.content.trimmed().size();
    // E12-R-D：预计时长按真实内容体量推导（理解 + 示例 + 练习），不再沿用统一占位值。
    (void)repo.updateLessonEstimate(lesson.id, qBound(8, 5 + totalChars / 180, 90));
    (void)repo.updateJob(jobId, QStringLiteral("done"), retryCount, 0,
                         quality.passed ? QString() : quality.issues.join(QStringLiteral("；")));

    ++report->processed;
    report->sectionsWritten += sections.size();
    if (quality.passed)
        ++report->lessonsReady;
    else
    {
        ++report->lessonsDraft;
        // 内容不足时如实说明停留在 draft 的原因，不用模板填充冒充完整课程。
        report->notes.append(QStringLiteral("「%1」未通过教学质量验证，保持 draft：%2")
                                 .arg(lesson.title, quality.issues.join(QStringLiteral("；"))));
    }
    if (usedLlm)
        ++report->llmUsed;
    return AppError::ok();
}

AppError ContentGenerationService::generateLesson(qint64 lessonId,
                                                  const ContentGenerationOptions &options,
                                                  ContentGenerationReport *reportOut)
{
    if (lessonId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lessonId 非法"));
    infra::CurriculumRepository repo(m_db);
    infra::CurriculumRepository::LessonRow lesson;
    AppError err = repo.findLesson(lessonId, &lesson);
    if (!err.isOk())
        return err;

    Subject subject;
    (void)infra::SubjectRepository(m_db).findById(lesson.subjectId, &subject);
    if (subject.status == SubjectStatus::Archived)
        return AppError(ErrorCode::PermissionDenied, QStringLiteral("归档主题只读，不能生成课程内容"));

    DomainTemplate tmpl = DomainTemplate::Theory;
    if (!options.templateOverride.trimmed().isEmpty())
        tmpl = domainTemplateFrom(options.templateOverride.trimmed());
    else
        tmpl = detectTemplate(subject.name, lesson.title);

    QHash<qint64, QStringList> prerequisites;
    QHash<qint64, QStringList> successors;
    buildDependencyMaps(m_db, lesson.subjectId, &prerequisites, &successors);

    QList<infra::CurriculumRepository::JobRow> jobs;
    (void)repo.listJobs(lesson.subjectId, QStringLiteral("content"), &jobs);

    ContentGenerationReport report;
    report.lessonTotal = 1;
    report.planned = 1;
    report.domainTemplate = domain::toString(tmpl);

    err = generateOne(lesson, subject.name, tmpl, options, jobs, prerequisites, successors, &report);
    if (reportOut)
        *reportOut = report;
    return err;
}

AppError ContentGenerationService::generateForSubject(qint64 subjectId,
                                                      const ContentGenerationOptions &options,
                                                      ContentGenerationReport *reportOut)
{
    if (subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("subjectId 非法"));
    Subject subject;
    AppError err = infra::SubjectRepository(m_db).findById(subjectId, &subject);
    if (!err.isOk())
        return err;
    if (subject.status == SubjectStatus::Archived)
        return AppError(ErrorCode::PermissionDenied, QStringLiteral("归档主题只读，不能生成课程内容"));

    infra::CurriculumRepository repo(m_db);
    QList<infra::CurriculumRepository::LessonRow> lessons;
    err = repo.listLessons(subjectId, &lessons);
    if (!err.isOk())
        return err;

    // 模板：显式覆盖优先，否则按主题名 + 课时标题线索判定。
    DomainTemplate tmpl = DomainTemplate::Theory;
    if (!options.templateOverride.trimmed().isEmpty())
    {
        tmpl = domainTemplateFrom(options.templateOverride.trimmed());
    }
    else
    {
        QStringList titles;
        for (const auto &lesson : lessons)
            titles.append(lesson.title);
        tmpl = detectTemplate(subject.name, titles.mid(0, 20).join(QLatin1Char(' ')));
    }

    // 预生成范围：days（1–30 天）× 每日分钟预算；maxLessons>0 时直接按条数截取。
    const int days = qBound(1, options.days <= 0 ? 3 : options.days, 30);
    const int minutesPerDay = options.minutesPerDay > 0 ? options.minutesPerDay : 60;
    const int budgetMinutes = days * minutesPerDay;
    QList<infra::CurriculumRepository::LessonRow> planned;
    int usedMinutes = 0;
    for (const auto &lesson : lessons)
    {
        if (options.maxLessons > 0)
        {
            if (planned.size() >= options.maxLessons)
                break;
        }
        else
        {
            const int m = qMax(1, lesson.estimatedMinutes);
            if (!planned.isEmpty() && usedMinutes + m > budgetMinutes)
                break;
            usedMinutes += m;
        }
        planned.append(lesson);
    }

    QHash<qint64, QStringList> prerequisites;
    QHash<qint64, QStringList> successors;
    buildDependencyMaps(m_db, subjectId, &prerequisites, &successors);

    QList<infra::CurriculumRepository::JobRow> jobs;
    (void)repo.listJobs(subjectId, QStringLiteral("content"), &jobs);

    ContentGenerationReport report;
    report.lessonTotal = lessons.size();
    report.planned = planned.size();
    report.domainTemplate = domain::toString(tmpl);
    // E12-R-G / 决策 #5：域外主题用通用策略 + 真实资料组织基础内容，并明确标记专业覆盖不足，
    // 绝不把通用结构伪装成完整专业课程。
    {
        infra::DomainProfileStore profileStore;
        const bool hitDomainPack = profileStore.match(subject.name) != nullptr;
        const bool hitStrategyKeyword =
            TeachingStrategyRegistry::instance().matchesKnownDomain(subject.name);
        report.professionalCoverageLimited = !hitDomainPack && !hitStrategyKeyword;
        if (report.professionalCoverageLimited)
            report.notes.append(
                QStringLiteral("专业覆盖不足：主题「%1」未命中内置领域包与领域策略，"
                               "已使用通用教学策略与真实资料组织基础内容，不代表完整专业课程；"
                               "建议配置 AI 增强或补充领域资料后重试。")
                    .arg(subject.name));
    }
    if (planned.size() < lessons.size())
        report.notes.append(QStringLiteral("按 %1 天 × %2 分钟预算预生成 %3 / %4 节；其余课时请增加时间预算后生成")
                                .arg(days).arg(minutesPerDay).arg(planned.size()).arg(lessons.size()));

    for (const auto &lesson : planned)
    {
        err = generateOne(lesson, subject.name, tmpl, options, jobs, prerequisites, successors,
                          &report);
        if (!err.isOk())
            report.notes.append(QStringLiteral("「%1」生成失败：%2").arg(lesson.title, err.message()));
    }

    if (reportOut)
        *reportOut = report;
    return AppError::ok();
}

} // namespace application
} // namespace kf
