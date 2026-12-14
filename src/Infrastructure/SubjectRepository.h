#pragma once

#include <QList>
#include <QString>
#include "Domain/AppError.h"
#include "Domain/Subject.h"

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::ErrorCode;

class Database;

/**
 * @brief subjects 表仓储（A02 首批 Repository；A04 的 UI/用例层构建在其上）。
 *
 * 约定：
 *  - 所有 SQL 参数绑定，不拼接字符串。
 *  - 重名策略（PRD §5 / A04 验收）：name 唯一（大小写敏感、精确匹配），
 *    冲突时 create 返回 AlreadyExists。
 *  - 删除为物理删除，子表经外键级联清理（ACCEPTANCE A04：删除不产生孤儿记录）。
 *  - 暂停/归档通过 update 修改 status 完成。
 */
class SubjectRepository
{
public:
    explicit SubjectRepository(Database &db);

    AppError create(const QString &name, const QString &keyword,
                    const QString &description, qint64 *outId);

    AppError findById(qint64 id, domain::Subject *out);
    AppError listAll(QList<domain::Subject> *out); ///< 含全部状态，按 updated_at 倒序

    /// 全字段更新（id 必填；updatedAt 由本层刷新）。重名冲突返回 AlreadyExists。
    AppError update(const domain::Subject &subject);

    AppError remove(qint64 id);

    /// FIX-05 F-37：删除前影响统计（资料数 / 知识点数），SQL 只在本层出现。
    AppError deletionImpact(qint64 subjectId, int *resources, int *knowledge);

    /// 重名预检（供 UI/A04 在保存前提示）。excludeId 用于编辑时排除自身。
    AppError nameExists(const QString &name, qint64 excludeId, bool *out);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
