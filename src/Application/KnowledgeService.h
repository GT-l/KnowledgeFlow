#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Knowledge.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief A08 知识点人工整理用例编排（UI 只经此层访问数据）。
 *
 * 产品规则（PRD §4/§6 + A08 验收）：
 *  - 自动候选必须人工确认后才进入正式知识体系；确认/编辑后 source_type='user'，
 *    A07 算法重跑不得覆盖（Repository 侧保护）。
 *  - 合并保留双方证据与来源，不伪造内容；来源知识点标记 merged 并从树视图隐藏。
 *  - 父子关系不允许自环、多节点环或跨主题引用。
 *  - 同级排序持久化，上/下移只交换相邻节点。
 */
class KnowledgeService
{
public:
    explicit KnowledgeService(infra::Database &db);

    domain::AppError list(qint64 subjectId, QList<domain::KnowledgeNode> *out);
    domain::AppError find(qint64 id, domain::KnowledgeNode *out);

    domain::AppError create(qint64 subjectId, const QString &name,
                            const QString &description, const QString &content,
                            qint64 *outId);
    /// FIX-04 F-30：带难度/预计时长/重要性/父节点的新建入口（界面填写的参数必须生效）。
    domain::AppError create(const domain::KnowledgeDraft &draft, qint64 *outId);
    domain::AppError edit(qint64 id, const QString &name, const QString &description,
                          const QString &content, int difficulty, int estimatedMinutes,
                          int importance);
    domain::AppError confirm(qint64 id);
    domain::AppError confirmSelection(qint64 subjectId, const QList<qint64> &ids);
    domain::AppError archive(qint64 id);
    domain::AppError merge(qint64 sourceId, qint64 targetId);
    /// FIX-03 F-13：在调用方事务连接上执行「校验 + 合并」，不自带事务。
    domain::AppError mergeInTransaction(const QSqlDatabase &db,
                                        qint64 sourceId, qint64 targetId);
    domain::AppError setParent(qint64 id, qint64 parentId);
    /// B02：在调用方事务连接上设置父节点（含环/跨主题/合并态校验），
    /// 供分类建议确认把「改父节点 + 审核结论」纳入同一事务。
    domain::AppError setParentInTransaction(const QSqlDatabase &db, qint64 id,
                                            qint64 parentId);
    domain::AppError move(qint64 id, bool up);
    domain::AppError evidence(qint64 id, QList<domain::KnowledgeEvidence> *out);

private:
    /// 环检测 + 同主题校验 + 名称唯一性（返回 InvalidArgument/AlreadyExists）。
    domain::AppError validateParent(qint64 id, qint64 parentId);
    domain::AppError validateName(qint64 subjectId, const QString &name, qint64 excludeId);

    infra::Database &m_db;                  ///< FIX-03 F-13：merge 事务连接来源
    infra::KnowledgeRepository m_repo;
};

} // namespace application
} // namespace kf
