#include "Application/TeachingQualityValidator.h"

#include <QHash>
#include <QSet>

namespace kf
{
namespace application
{

using namespace domain;

namespace
{

bool hasCodeLike(const QString &text)
{
    return text.contains(QStringLiteral("```")) || text.contains(QLatin1Char('{'))
           || text.contains(QStringLiteral("//")) || text.contains(QStringLiteral("def "))
           || text.contains(QStringLiteral("print(")) || text.contains(QStringLiteral(";"));
}

} // namespace

TeachingQualityReport TeachingQualityValidator::evaluate(const QList<SectionDraft> &sections,
                                                         const TeachingStrategyProfile &profile,
                                                         const QString &lessonTitle)
{
    TeachingQualityReport report;

    // 同类型取最长内容（正常情况下每类型一条）。
    QHash<SectionType, QString> byType;
    for (const SectionDraft &s : sections)
    {
        const QString content = s.content.trimmed();
        if (!byType.contains(s.type) || content.size() > byType.value(s.type).size())
            byType.insert(s.type, content);
    }

    // 1. 策略模块完整性与最小字数
    for (const TeachingModuleSpec &spec : profile.modules)
    {
        const QString content = byType.value(spec.type).trimmed();
        if (content.isEmpty())
        {
            if (spec.required)
                report.issues << QStringLiteral("缺少必备教学模块：%1").arg(
                    spec.label.isEmpty() ? sectionTypeLabel(spec.type) : spec.label);
            continue;
        }
        if (spec.minChars > 0 && content.size() < spec.minChars)
        {
            report.issues << QStringLiteral("模块「%1」内容过短（至少 %2 字，实际 %3 字）")
                                 .arg(spec.label.isEmpty() ? sectionTypeLabel(spec.type) : spec.label)
                                 .arg(spec.minChars)
                                 .arg(content.size());
        }
    }

    // 2. 编程类必须示例含可运行代码
    const QString example = byType.value(SectionType::Example).trimmed();
    if (profile.requireCodeExample && !example.isEmpty() && !hasCodeLike(example))
        report.issues << QStringLiteral("编程类示例缺少可运行代码");

    // 3. 自测必须有参考答案
    const QString selfCheck = byType.value(SectionType::SelfCheck).trimmed();
    if (!selfCheck.isEmpty() && !selfCheck.contains(QStringLiteral("答案"))
        && !selfCheck.contains(QStringLiteral("参考")))
        report.issues << QStringLiteral("自测题缺少参考答案");

    // 4. 反占位
    static const QStringList placeholders = {
        QStringLiteral("TODO"), QStringLiteral("TBD"), QStringLiteral("占位"),
        QStringLiteral("lorem ipsum"), QStringLiteral("{{"), QStringLiteral("}}"),
        QStringLiteral("待补充")
    };
    for (const SectionDraft &s : sections)
    {
        for (const QString &ph : placeholders)
        {
            if (s.content.contains(ph, Qt::CaseInsensitive))
            {
                report.issues << QStringLiteral("模块「%1」含未展开占位内容（%2）")
                                     .arg(sectionTypeLabel(s.type), ph);
                break;
            }
        }
    }

    // 5. 反重复：不同模块不得复制粘贴同一段内容
    QSet<QString> seen;
    for (const SectionDraft &s : sections)
    {
        const QString content = s.content.trimmed();
        if (content.size() < 20)
            continue;
        if (seen.contains(content))
            report.issues << QStringLiteral("模块「%1」与其他模块内容重复").arg(sectionTypeLabel(s.type));
        else
            seen.insert(content);
    }

    // 6. 总体量与围绕知识点
    int totalChars = 0;
    bool titlePresent = lessonTitle.trimmed().isEmpty();
    for (const SectionDraft &s : sections)
    {
        totalChars += s.content.trimmed().size();
        if (!titlePresent && s.content.contains(lessonTitle.trimmed()))
            titlePresent = true;
    }
    if (profile.minTotalChars > 0 && totalChars < profile.minTotalChars)
        report.issues << QStringLiteral("教学内容总量不足（至少 %1 字，实际 %2 字）")
                             .arg(profile.minTotalChars)
                             .arg(totalChars);
    if (!titlePresent)
        report.issues << QStringLiteral("教学内容未围绕本节知识点「%1」展开").arg(lessonTitle.trimmed());

    report.passed = report.issues.isEmpty();
    report.score = report.passed ? 100 : qMax(0, 100 - static_cast<int>(report.issues.size()) * 15);
    return report;
}

} // namespace application
} // namespace kf
