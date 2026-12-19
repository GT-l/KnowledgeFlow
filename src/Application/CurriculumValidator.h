#pragma once

#include <QList>
#include <QString>

#include "Domain/Curriculum.h"

namespace kf
{
namespace application
{

/// E12-B 课程体系质量审查 + 最低可学性门槛（纯规则，无网络、无数据库）。
class CurriculumValidator
{
public:
    /// 四段硬门槛：objective/principle/example/self_check + 最小长度；编程类示例须含代码。
    static domain::GateResult checkLearnability(const QList<domain::SectionDraft> &sections,
                                                bool requireCodeExample = false);

    /// 知识体系质量审查：核心缺失、空节点、重复、分类/父子、理论/实践与证据覆盖。
    static domain::ValidationReport validateOutline(const QList<domain::ModuleDraft> &modules,
                                                    const QStringList &coreSeedTitles,
                                                    bool requireCodeExample = false);

    static QString algorithmVersion();
};

} // namespace application
} // namespace kf
