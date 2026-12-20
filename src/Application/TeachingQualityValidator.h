#pragma once

#include <QList>
#include <QString>

#include "Domain/Curriculum.h"
#include "Domain/TeachingStrategy.h"

namespace kf
{
namespace application
{

/**
 * @brief E12-R-C 教学质量验证器（取代只看 4 个字数门槛的旧 checkLearnability 主路径）。
 *
 * 校验维度：
 *  1. 策略模块完整性：必备模块必须存在且达到各自 minChars；
 *  2. 领域强约束：编程策略的示例必须含可运行代码；
 *  3. 自测必须带参考答案；
 *  4. 反占位：拒绝 TODO / 占位 / 未展开模板等伪内容；
 *  5. 反重复：不同模块不得复制粘贴同一段内容；
 *  6. 总体量与围绕知识点：总字数达标，且内容确实围绕本节标题展开。
 *
 * 无 LLM 降级时，规则+资料产出的内容也要经过同样的验证；不通过则 lesson 保持 draft。
 */
class TeachingQualityValidator
{
public:
    static domain::TeachingQualityReport evaluate(
        const QList<domain::SectionDraft> &sections,
        const domain::TeachingStrategyProfile &profile,
        const QString &lessonTitle = QString());
};

} // namespace application
} // namespace kf
