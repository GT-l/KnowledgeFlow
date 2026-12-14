#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/Import.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/ImportRepository.h"
#include "Infrastructure/ResourceRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief C01 本地文件导入框架。
 *
 * 口径：
 *  - 入队只登记任务；执行才读文件（状态机 queued → running → completed/failed/cancelled）；
 *  - 类型识别**魔数优先**：伪装扩展名不得把二进制当文本导入；
 *  - 不支持的格式、无法识别的编码一律**明确失败**并落库原因，不静默忽略、不猜测；
 *  - 导入后的正文走 A06 的清洗/分段落库（ParseResourcesUseCase），
 *    因此产物可以被 A07 的候选提取直接消费——不另写一套管线。
 */
class ImportService
{
public:
    explicit ImportService(infra::Database &db);

    /// 单文件上限（20 MB）。超出返回 TooLarge，不读进内存。
    static constexpr qint64 maxFileBytes() { return 20LL * 1024 * 1024; }

    /// 入队：校验主题、路径可读性与大小后登记任务（不读内容）。
    domain::AppError enqueue(qint64 subjectId, const QString &filePath, qint64 *outJobId);

    /// 执行一个 queued 任务；失败原因落库并返回对应错误码。
    domain::AppError run(qint64 jobId, domain::ImportJob *out = nullptr);

    /// 取消（仅 queued / running）。
    domain::AppError cancel(qint64 jobId);

    /// 重试（failed / cancelled → queued，attempts+1）。
    domain::AppError retry(qint64 jobId);

    domain::AppError find(qint64 jobId, domain::ImportJob *out);
    domain::AppError list(qint64 subjectId, QList<domain::ImportJob> *out);

private:
    domain::AppError fail(domain::ImportJob &job, domain::ImportError error,
                          const QString &message);

    infra::Database &m_db;   ///< 仅用于 SubjectGuard 门禁判定，不参与 SQL
    infra::ImportRepository m_jobs;
    infra::ResourceRepository m_resources;
    // 不持有 SubjectRepository：主题可写性统一由 SubjectGuard 判定，
    // 多一个只在初始化列表出现的成员会被 Apple clang 报 -Wunused-private-field。
};

} // namespace application
} // namespace kf
