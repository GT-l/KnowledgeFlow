#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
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
    AppError countByReviewStatus(qint64 subjectId, const QString &status, int *out);

private:
    /// 按名称查找知识点。sourceType 为空表示不限来源。
    AppError findCandidateByName(qint64 subjectId, const QString &name,
                                 const QString &sourceType, qint64 *outId,
                                 QString *outReviewStatus, QString *outSourceType);
    AppError replaceEvidence(qint64 knowledgeId, const QString &algorithm,
                              const QList<domain::CandidateEvidence> &evidence);

    Database &m_db;
};

} // namespace infra
} // namespace kf
