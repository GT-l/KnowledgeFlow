#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/Knowledge.h"
#include "Domain/Nlp.h"
#include "Infrastructure/Database.h"

class QSqlQuery;

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::ErrorCode;

/**
 * @brief knowledge_points / knowledge_sources 仓储（A07 候选知识点落库）。
 *
 * 约定：
 *  - 自动产出的候选一律 review_status='candidate'、source_type='auto'，
 *    **不得**冒充用户已确认知识（PRD §4）。
 *  - upsertCandidate 幂等：同名自动候选会被更新而不是重复插入。
 *  - 用户已确认 / 已合并 / 已归档的知识点受保护，算法重跑不会覆盖它们。
 */
class KnowledgeRepository
{
public:
    enum class UpsertOutcome
    {
        Created,   // 新建候选
        Updated,   // 更新既有自动候选
        Protected  // 命中用户已确认/已合并/已归档的知识点，未改动
    };

    explicit KnowledgeRepository(Database &db);

    AppError upsertCandidate(qint64 subjectId, const domain::KnowledgeCandidate &candidate,
                              UpsertOutcome *outOutcome, qint64 *outId);
    AppError listCandidates(qint64 subjectId, QList<domain::KnowledgeCandidate> *out);
    AppError countBySubject(qint64 subjectId, int *out);
    /// 清理旧版知识发现留下的空壳候选（无正文、通用占位描述、e10/e11 算法），返回删除条数。
    AppError removeEmptyDiscoveryNodes(qint64 subjectId, int *removed);
    AppError countByReviewStatus(qint64 subjectId, const QString &status, int *out);

    // ---- A08：知识点人工整理与知识树 ----
    AppError listNodes(qint64 subjectId, QList<domain::KnowledgeNode> *out);
    AppError findNode(qint64 id, domain::KnowledgeNode *out);
    /// 用户手工新建：source_type='user'、review_status='confirmed'。
    AppError createManual(const domain::KnowledgeDraft &draft, qint64 *outId);
    /// 兼容旧签名（等价的默认难度/时长/重要性、根节点）。
    AppError createManual(qint64 subjectId, const QString &name, const QString &description,
                          const QString &content, qint64 *outId);
    /// 编辑内容/参数（不改名时由调用方传原名；名称重复由 Service 预检）。
    AppError updateNode(qint64 id, const QString &name, const QString &description,
                        const QString &content, int difficulty, int estimatedMinutes,
                        int importance);
    /// v0.0.13：写回按需生成的微课正文（content_origin='model_generated'）。
    /// 仅当原简介为空或仍是通用占位时替换为模型给出的一句话定义；保留用户已填简介。
    AppError applyGeneratedLesson(qint64 id, const QString &summary, const QString &content);
    AppError confirm(qint64 id);   ///< candidate → confirmed，且 source_type='user'
    AppError archive(qint64 id);   ///< → archived（算法不得恢复/覆盖）
    /// 合并来源到目标：证据/子节点/关系迁到目标，来源标记 merged。
    /// 自带事务（独立调用入口）。
    AppError merge(qint64 sourceId, qint64 targetId);
    /// FIX-03 F-13：在调用方提供的事务连接上执行合并，**不自带事务**。
    /// 供 DuplicateService::accept 把「合并 + 审核 + 历史」四步纳入同一事务。
    AppError mergeInTransaction(const QSqlDatabase &db, qint64 sourceId, qint64 targetId);
    /// 设置父节点（0=根）；环检测在 Application 层完成后再调用。
    AppError setParent(qint64 id, qint64 parentId);
    /// B02：在调用方事务连接上改父节点（**不自带事务**），供分类确认把
    /// 「改父节点 + 审核结论」纳入同一事务。
    AppError setParentInTransaction(const QSqlDatabase &db, qint64 id, qint64 parentId);
    /// 同级上移/下移（delta = -1 / +1），返回是否发生移动。
    AppError moveSibling(qint64 id, int delta, bool *moved);
    /// 证据 + 资料标题/URL + 片段标题，供"来源查看"。
    AppError listEvidence(qint64 knowledgeId, QList<domain::KnowledgeEvidence> *out);

private:
    /// setParent 与 setParentInTransaction 的共同实现（校验 + 单条 UPDATE）。
    AppError setParentOnConnection(const QSqlDatabase &db, qint64 id, qint64 parentId);
    /// 按名称查找知识点。sourceType 为空表示不限来源。
    AppError findCandidateByName(qint64 subjectId, const QString &name,
                                 const QString &sourceType, qint64 *outId,
                                 QString *outReviewStatus, QString *outSourceType);
    AppError replaceEvidence(qint64 knowledgeId, const QString &algorithm,
                              const QList<domain::CandidateEvidence> &evidence);
    /// FIX-04 F-24：在调用方事务连接上替换证据，不自带事务。
    AppError replaceEvidenceInTransaction(const QSqlDatabase &db, qint64 knowledgeId,
                                          const QString &algorithm,
                                          const QList<domain::CandidateEvidence> &evidence);

    Database &m_db;
};

} // namespace infra
} // namespace kf
