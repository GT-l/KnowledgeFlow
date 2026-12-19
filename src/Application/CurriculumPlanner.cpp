#include "Application/CurriculumPlanner.h"

#include <QJsonObject>

#include "Application/CurriculumValidator.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::ErrorCode;

namespace
{

QString joinEvidence(const QStringList &evidence, int maxChars)
{
    QString out;
    for (const QString &e : evidence)
    {
        const QString s = e.trimmed();
        if (s.isEmpty())
            continue;
        if (!out.isEmpty())
            out += QStringLiteral("\n");
        out += s.left(600);
        if (out.size() >= maxChars)
            break;
    }
    return out.left(maxChars);
}

QList<domain::SectionDraft> sectionsFromEvidence(const QString &title,
                                                  const QStringList &evidenceTexts)
{
    const QString evidence = joinEvidence(evidenceTexts, 2400);
    QList<domain::SectionDraft> sections;
    auto add = [&sections](domain::SectionType type, const QString &content) {
        domain::SectionDraft s;
        s.type = type;
        s.content = content;
        s.evidenceJson = content.isEmpty() ? QStringLiteral("[]")
                                           : QStringLiteral("[\"rule-evidence\"]");
        s.origin = domain::ContentOrigin::SystemSummary;
        sections.append(s);
    };
    add(domain::SectionType::Objective,
        QStringLiteral("本节学习目标：理解并能够说明「%1」的核心含义，能在具体场景中识别并运用它。")
            .arg(title));
    add(domain::SectionType::Principle,
        evidence.isEmpty()
            ? QString()
            : QStringLiteral("核心原理整理：%1。以上为从公开资料与知识点正文整理的内容，请结合示例逐步理解。")
                  .arg(evidence));
    add(domain::SectionType::Example,
        evidence.isEmpty()
            ? QString()
            : QStringLiteral("结合资料中的具体示例分析：%1。请把示例拆解为前提条件、执行步骤与结果三部分后自行复现。")
                  .arg(joinEvidence(evidenceTexts, 700)));
    add(domain::SectionType::SelfCheck,
        evidence.isEmpty()
            ? QString()
            : QStringLiteral("自测：不查看上文，用自己的话说明「%1」解决什么问题，并写出一个能验证理解的简单例子。"
                             "参考答案：%2")
                  .arg(title).arg(joinEvidence(evidenceTexts, 300)));
    return sections;
}

QList<domain::SectionDraft> sectionsFromLesson(const domain::ResourceKnowledgePoint &point)
{
    QList<domain::SectionDraft> sections;
    auto add = [&sections](domain::SectionType type, const QString &content,
                           domain::ContentOrigin origin) {
        domain::SectionDraft s;
        s.type = type;
        s.content = content;
        s.origin = origin;
        sections.append(s);
    };
    add(domain::SectionType::Objective,
        QStringLiteral("本节学习目标：理解并能够应用「%1」，完成一个可验证的示例。").arg(point.title),
        domain::ContentOrigin::ModelGenerated);
    add(domain::SectionType::Principle, point.content, domain::ContentOrigin::ModelGenerated);
    add(domain::SectionType::Example, point.example, domain::ContentOrigin::ModelGenerated);
    add(domain::SectionType::SelfCheck, point.selfCheck, domain::ContentOrigin::ModelGenerated);
    return sections;
}

} // namespace

CurriculumPlanner::CurriculumPlanner(infra::Database &db,
                                     infra::CurriculumRepository *repository,
                                     domain::ISemanticEnhancer *enhancer)
    : m_db(db), m_repository(repository), m_enhancer(enhancer)
{
}

QString CurriculumPlanner::algorithmVersion()
{
    return QStringLiteral("e12-curriculum-planner-v1");
}

AppError CurriculumPlanner::build(qint64 subjectId, const QString &topic,
                                  const QStringList &seedTexts, const QStringList &evidenceTexts,
                                  QString *statusOut, domain::ValidationReport *reportOut)
{
    if (!m_repository || subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("planner 参数非法"));
    domain::CurriculumLlmBudget budget;
    int usedTokens = 0;
    (void)m_repository->totalTokensUsed(subjectId, &usedTokens);
    const bool llm = m_enhancer && m_enhancer->available() && usedTokens < budget.subjectTotalTokens;

    qint64 jobId = 0;
    QJsonObject payload;
    payload.insert(QStringLiteral("topic"), topic);
    payload.insert(QStringLiteral("stage"), QStringLiteral("outline"));
    (void)m_repository->createJob(subjectId, QStringLiteral("outline"), payload, &jobId);

    QStringList moduleTitles;
    int stageTokens = 0;
    if (llm)
    {
        const AppError err = m_enhancer->planCurriculumOutline(topic, seedTexts, &moduleTitles,
                                                               &stageTokens);
        if (!err.isOk())
            moduleTitles.clear();
        usedTokens += stageTokens;
    }
    if (moduleTitles.isEmpty())
        moduleTitles = seedTexts.mid(0, 48);
    if (moduleTitles.isEmpty())
        moduleTitles = QStringList{ QStringLiteral("基础知识"), QStringLiteral("核心方法"),
                                    QStringLiteral("实践应用") };
    if (jobId > 0)
        (void)m_repository->updateJob(jobId, QStringLiteral("done"), 0, stageTokens, QString());

    QList<domain::ModuleDraft> modules;
    int readyCount = 0;
    int draftCount = 0;
    for (const QString &seedText : moduleTitles)
    {
        const QString moduleTitle = seedText.split(QLatin1Char('|'), Qt::KeepEmptyParts).first();
        domain::ModuleDraft module;
        module.title = moduleTitle;
        module.learningGoal = QStringLiteral("掌握「%1」的核心概念与实践方法").arg(moduleTitle);
        module.origin = llm ? domain::ContentOrigin::ModelGenerated
                            : domain::ContentOrigin::PackSeed;

        QStringList lessonTitles;
        stageTokens = 0;
        if (llm && usedTokens + budget.refineTokens <= budget.subjectTotalTokens)
        {
            if (m_enhancer->refineModule(moduleTitle, evidenceTexts, &lessonTitles,
                                         &stageTokens).isOk())
                usedTokens += stageTokens;
        }
        if (lessonTitles.isEmpty())
        {
            // 种子格式："模块名|关键词1,关键词2"。来源为真实领域包/知识库，不是手写假数据。
            const QStringList parts = seedText.split(QLatin1Char('|'), Qt::KeepEmptyParts);
            if (parts.size() == 2 && !parts.at(1).trimmed().isEmpty())
                lessonTitles = parts.at(1).split(QLatin1Char(','), Qt::SkipEmptyParts);
            lessonTitles.removeAll(moduleTitle);
            if (lessonTitles.isEmpty())
                lessonTitles << QStringLiteral("%1：核心概念").arg(parts.first());
        }

        for (const QString &lessonTitle : lessonTitles)
        {
            domain::LessonDraft lesson;
            lesson.title = lessonTitle;
            lesson.moduleTitle = moduleTitle;
            lesson.goals << QStringLiteral("理解并能够应用「%1」").arg(lessonTitle);
            lesson.estimatedMinutes = 15;
            lesson.difficulty = 1;
            lesson.origin = llm ? domain::ContentOrigin::ModelGenerated
                                : domain::ContentOrigin::SystemSummary;

            bool generated = false;
            if (llm && usedTokens + 1600 <= budget.subjectTotalTokens)
            {
                domain::ResourceKnowledgePoint point;
                if (m_enhancer->generateLesson(topic, lessonTitle,
                                                joinEvidence(evidenceTexts, 1200), &point).isOk()
                    && !point.content.trimmed().isEmpty())
                {
                    lesson.sections = sectionsFromLesson(point);
                    lesson.origin = domain::ContentOrigin::ModelGenerated;
                    usedTokens += 1600;
                    generated = true;
                }
            }
            if (!generated)
                lesson.sections = sectionsFromEvidence(lessonTitle, evidenceTexts);

            if (CurriculumValidator::checkLearnability(lesson.sections).passed)
                ++readyCount;
            else
                ++draftCount;
            module.lessons.append(lesson);
        }
        modules.append(module);
    }

    QList<qint64> lessonIds;
    AppError err = m_repository->saveOutline(subjectId, modules, algorithmVersion(), &lessonIds);
    if (!err.isOk())
        return err;

    // 根据门槛结果设置课时状态；draft 课时禁止进入 daily_tasks（由 Repository 过滤保证）。
    int idx = 0;
    for (const domain::ModuleDraft &module : modules)
    {
        for (const domain::LessonDraft &lesson : module.lessons)
        {
            if (idx >= lessonIds.size())
                break;
            const domain::GateResult gate = CurriculumValidator::checkLearnability(lesson.sections);
            const domain::LessonStatus status = gate.passed ? domain::LessonStatus::Ready
                                                             : domain::LessonStatus::Draft;
            (void)m_repository->setLessonStatus(lessonIds.at(idx), status);
            (void)m_repository->setLessonOrigin(lessonIds.at(idx), domain::toString(lesson.origin));
            ++idx;
        }
    }

    if (reportOut)
        *reportOut = CurriculumValidator::validateOutline(modules, seedTexts);
    if (statusOut)
        *statusOut = QStringLiteral("ready=%1 draft=%2 tokens=%3/%4")
                         .arg(readyCount).arg(draftCount).arg(usedTokens)
                         .arg(budget.subjectTotalTokens);
    return AppError::ok();
}

} // namespace application
} // namespace kf
