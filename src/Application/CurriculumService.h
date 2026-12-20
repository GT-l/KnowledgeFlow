#pragma once

#include <QList>

#include "Application/DependencyService.h"
#include "Domain/AppError.h"
#include "Domain/Curriculum.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

/**
 * @brief E12-C：知识体系 → 课程模块/课时组织（只读知识树，纯规划）。
 *
 * 硬约束（E12-B §1.3 冻结契约）：
 *  - 课程先后**只能**来自依赖 DAG 的拓扑序；importance/score/pack 顺序一律不得影响 order_index。
 *  - 环内/被环阻塞的节点排到可排序部分之后，并在报告里如实标注，绝不静默裁剪。
 *  - 每个知识点一个课时，写 knowledgeKeys=[知识点 id] 形成主教学归属（primary）。
 *  - 本服务只产出 ModuleDraft 列表，不落库；落库由 CurriculumRepository::rebuildFromKnowledge 负责。
 */
class CurriculumService
{
public:
    explicit CurriculumService(infra::Database &db);

    /// 从知识树 + 依赖 DAG 规划课程结构；只计算不落库。
    domain::AppError preview(qint64 subjectId,
                             const domain::CurriculumBuildOptions &options,
                             QList<domain::ModuleDraft> *out,
                             domain::CurriculumBuildReport *reportOut = nullptr);

    static QString algorithmVersion();

private:
    DependencyService m_dependency;
    infra::Database &m_db;
};

} // namespace application
} // namespace kf
