#include "Application/CurriculumValidator.h"

#include <QHash>
#include <QSet>
#include <QStringList>

#include <algorithm>

namespace kf
{
namespace application
{

namespace
{

QString normalized(const QString &s)
{
    QString out;
    for (const QChar &c : s.trimmed().toLower())
        if (c.isLetterOrNumber() || c.isDigit() || c.unicode() > 127)
            out.append(c);
    return out;
}

} // namespace

QString CurriculumValidator::algorithmVersion()
{
    return QStringLiteral("e12-curriculum-validator-v1");
}

domain::GateResult CurriculumValidator::checkLearnability(const QList<domain::SectionDraft> &sections,
                                                          bool requireCodeExample)
{
    domain::GateResult result;
    QHash<domain::SectionType, QString> byType;
    for (const domain::SectionDraft &s : sections)
    {
        if (!byType.contains(s.type) || s.content.size() > byType.value(s.type).size())
            byType.insert(s.type, s.content);
    }

    struct Requirement { domain::SectionType type; int minLength; const char *label; };
    const Requirement requirements[] = {
        { domain::SectionType::Objective, 20, "学习目标" },
        { domain::SectionType::Principle, 80, "核心原理" },
        { domain::SectionType::Example, 40, "实际示例" },
        { domain::SectionType::SelfCheck, 20, "自测题" },
    };
    for (const Requirement &r : requirements)
    {
        const QString content = byType.value(r.type).trimmed();
        if (content.size() < r.minLength)
            result.reasons << QStringLiteral("%1不足（至少 %2 字）").arg(
                QString::fromUtf8(r.label)).arg(r.minLength);
    }
    if (requireCodeExample)
    {
        const QString example = byType.value(domain::SectionType::Example);
        if (!example.contains(QLatin1Char('{')) && !example.contains(QStringLiteral("//"))
            && !example.contains(QStringLiteral("def ")) && !example.contains(QStringLiteral("print(")))
            result.reasons << QStringLiteral("编程类示例缺少可运行代码");
    }
    const QString selfCheck = byType.value(domain::SectionType::SelfCheck);
    if (!selfCheck.contains(QStringLiteral("答案")) && !selfCheck.contains(QStringLiteral("参考")))
        result.reasons << QStringLiteral("自测题缺少参考答案");
    result.passed = result.reasons.isEmpty();
    return result;
}

domain::GateResult CurriculumValidator::checkDependencyOrder(
    const QList<domain::ModuleDraft> &modules)
{
    domain::GateResult result;
    QHash<QString, int> seenPos;
    int pos = 0;
    for (const domain::ModuleDraft &module : modules)
    {
        for (const domain::LessonDraft &lesson : module.lessons)
        {
            for (const QString &key : lesson.prerequisiteKeys)
            {
                const QString trimmed = key.trimmed();
                if (trimmed.isEmpty())
                    continue;
                if (!seenPos.contains(trimmed))
                {
                    result.reasons << QStringLiteral("「%1」的先修知识点 %2 未排在前面（先修缺失或存在依赖环）")
                                          .arg(lesson.title, trimmed);
                    continue;
                }
                if (seenPos.value(trimmed) >= pos)
                    result.reasons << QStringLiteral("「%1」的先修顺序错位：%2")
                                          .arg(lesson.title, trimmed);
            }
            for (const QString &key : lesson.knowledgeKeys)
                if (!key.trimmed().isEmpty())
                    seenPos.insert(key.trimmed(), pos);
            ++pos;
        }
    }
    result.passed = result.reasons.isEmpty();
    return result;
}

domain::ValidationReport CurriculumValidator::validateOutline(
    const QList<domain::ModuleDraft> &modules, const QStringList &coreSeedTitles,
    bool requireCodeExample)
{
    domain::ValidationReport report;
    if (modules.isEmpty())
    {
        report.gaps.append({ QStringLiteral("G-EMPTY"), QStringLiteral("error"),
                             QStringLiteral("课程体系"), QStringLiteral("没有任何课程模块"),
                             QStringLiteral("至少生成一个专业模块") });
        return report;
    }

    QSet<QString> moduleKeys;
    QSet<QString> lessonKeys;
    int lessonCount = 0;
    int sectionCount = 0;
    int evidencedCount = 0;
    QList<QString> allTitles;
    for (const domain::ModuleDraft &module : modules)
    {
        const QString mKey = normalized(module.title);
        if (mKey.isEmpty() || moduleKeys.contains(mKey))
            report.gaps.append({ QStringLiteral("G-MODULE"), QStringLiteral("warning"),
                                 QStringLiteral("分类"), module.title.isEmpty()
                                     ? QStringLiteral("空模块标题") : QStringLiteral("重复模块：%1").arg(module.title),
                                 QStringLiteral("合并或修改模块分类") });
        moduleKeys.insert(mKey);
        if (module.lessons.isEmpty())
            report.gaps.append({ QStringLiteral("G-HOLLOW"), QStringLiteral("warning"),
                                 QStringLiteral("空洞节点"), module.title,
                                 QStringLiteral("为模块补充课时") });
        for (const domain::LessonDraft &lesson : module.lessons)
        {
            ++lessonCount;
            const QString lKey = normalized(lesson.title);
            if (lKey.isEmpty() || lessonKeys.contains(lKey))
                report.gaps.append({ QStringLiteral("G-LESSON"), QStringLiteral("warning"),
                                     QStringLiteral("重复知识点"), lesson.title,
                                     QStringLiteral("合并重复课时") });
            lessonKeys.insert(lKey);
            allTitles.append(lesson.title);
            for (const domain::SectionDraft &s : lesson.sections)
            {
                ++sectionCount;
                if (!s.evidenceJson.isEmpty() && s.evidenceJson != QStringLiteral("[]"))
                    ++evidencedCount;
            }
            const domain::GateResult gate = checkLearnability(lesson.sections, requireCodeExample);
            if (!gate.passed)
                report.gaps.append({ QStringLiteral("G-GATE"), QStringLiteral("error"),
                                     QStringLiteral("可学性"), lesson.title,
                                     gate.reasons.join(QStringLiteral("；")) });
        }
    }

    for (const QString &seed : coreSeedTitles)
    {
        const QString key = normalized(seed);
        if (key.isEmpty())
            continue;
        bool found = false;
        for (const QString &title : allTitles)
            if (normalized(title).contains(key) || key.contains(normalized(title)))
            {
                found = true;
                break;
            }
        if (!found)
            report.gaps.append({ QStringLiteral("G-MISSING"), QStringLiteral("error"),
                                 QStringLiteral("核心缺失"), seed,
                                 QStringLiteral("补充该核心知识点的课时") });
    }

    report.evidenceCoverage = sectionCount > 0
                                  ? static_cast<double>(evidencedCount) / sectionCount
                                  : 0.0;
    const double coreTotal = qMax(1, coreSeedTitles.size());
    const double coreMissing = static_cast<double>(std::count_if(
        report.gaps.begin(), report.gaps.end(), [](const domain::GapItem &g) {
            return g.id == QStringLiteral("G-MISSING"); }));
    const double gateMissing = static_cast<double>(std::count_if(
        report.gaps.begin(), report.gaps.end(), [](const domain::GapItem &g) {
            return g.id == QStringLiteral("G-GATE"); }));
    report.qualityScore = qBound(0.0,
                                 1.0 - 0.35 * (coreMissing / coreTotal)
                                     - 0.15 * (gateMissing / qMax(1, lessonCount))
                                     - 0.1 * (report.evidenceCoverage < 0.4 ? 1.0 : 0.0),
                                 1.0);
    return report;
}

} // namespace application
} // namespace kf
