#pragma once

#include <QList>
#include <QString>

#include "Domain/Coverage.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

/**
 * @brief E11-G 估计覆盖度评估与知识缺口发现。
 *
 * 评估只读当前主题的知识点/证据/关系数据，按规则给出 9 个维度的得分明细与缺口；
 * 结果可通过 CoverageRepository 落库（v22）或转换为待扩展发现任务。
 * 口径固定为「估计覆盖度」，不宣称完整覆盖全网或穷尽全部知识。
 */
class CoverageService
{
public:
    explicit CoverageService(infra::Database &db);

    /// 纯计算（不落库；归档主题也可查看）。参数非法/主题不存在返回错误。
    domain::AppError assess(const domain::CoverageRequest &request,
                            domain::CoverageAssessment *outAssessment) const;

    /// 校验主题可写后评估并落库；outAssessment/outId 回填。
    domain::AppError assessAndSave(const domain::CoverageRequest &request,
                                   domain::CoverageAssessment *outAssessment,
                                   qint64 *outId = nullptr) const;

    /// 把评估中的缺口转成新的待扩展发现任务（task 下为 pending 节点）；无缺口返回 InvalidArgument。
    domain::AppError createExpansionTask(const domain::CoverageAssessment &assessment,
                                         qint64 *outTaskId) const;

    /// 固定声明文案（含「估计覆盖度」，不宣称穷尽/全覆盖）。
    static QString disclaimer();

    /// 版本标识。
    static QString algorithmVersion();

private:
    infra::Database &m_db;
};

} // namespace application
} // namespace kf
