#include "Application/ReviewService.h"
#include "Application/SubjectGuard.h"

#include "Infrastructure/Sm2Scheduler.h"

namespace kf
{
namespace application
{

ReviewService::ReviewService(infra::Database &db)
    : m_db(db)
    , m_repo(db)
    , m_knowledge(db)
{
}

domain::AppError ReviewService::loadOrCreateState(qint64 knowledgeId, const QDate &reviewDate,
                                                  domain::ReviewState *out)
{
    if (knowledgeId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("knowledge id must be positive"));
    }
    if (!reviewDate.isValid())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("review date is invalid"));
    }

    domain::KnowledgeNode node;
    const domain::AppError nodeErr = m_knowledge.findNode(knowledgeId, &node);
    if (!nodeErr.isOk())
        return nodeErr;
    if (node.reviewStatus != domain::KnowledgeReviewStatus::Confirmed)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("only confirmed knowledge can be reviewed"));
    }

    bool found = false;
    domain::AppError err = m_repo.findState(knowledgeId, out, &found);
    if (!err.isOk())
        return err;
    if (found)
        return domain::AppError::ok();

    // 没建过状态也能评分：视为「今天首次复习」，从初始 EF 开始，不做静默跳过。
    domain::ReviewState state;
    state.knowledgeId = knowledgeId;
    state.subjectId = node.subjectId;
    state.repetition = 0;
    state.intervalDays = 0;
    state.easeFactor = m_options.initialEase;
    state.dueDate = reviewDate.toString(Qt::ISODate);
    state.lapses = 0;
    state.algorithm = m_options.algorithm;
    state.algorithmVersion = m_options.version;
    state.updatedAt = infra::Database::nowIsoUtc();
    *out = state;
    return domain::AppError::ok();
}

domain::AppError ReviewService::preview(qint64 knowledgeId, int quality, const QDate &reviewDate,
                                        domain::Sm2Outcome *out)
{
    domain::ReviewState state;
    const domain::AppError err = loadOrCreateState(knowledgeId, reviewDate, &state);
    if (!err.isOk())
        return err;
    return infra::Sm2Scheduler::next(state, quality, reviewDate, m_options, out);
}

domain::AppError ReviewService::grade(qint64 knowledgeId, int quality, const QDate &reviewDate,
                                     domain::Sm2Outcome *out)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableKnowledge(m_db, knowledgeId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    domain::ReviewState state;
    const domain::AppError err = loadOrCreateState(knowledgeId, reviewDate, &state);
    if (!err.isOk())
        return err;

    domain::Sm2Outcome outcome;
    const domain::AppError calcErr =
        infra::Sm2Scheduler::next(state, quality, reviewDate, m_options, &outcome);
    if (!calcErr.isOk())
        return calcErr;

    const QString reviewedAt = infra::Database::nowIsoUtc();
    outcome.state.lastReviewedAt = reviewedAt;
    outcome.state.updatedAt = reviewedAt;

    const domain::AppError saveErr = m_repo.saveReview(
        outcome.state, quality, outcome.intervalBefore, outcome.intervalAfter,
        outcome.easeAfter, reviewedAt);
    if (!saveErr.isOk())
        return saveErr;

    if (out) *out = outcome;
    return domain::AppError::ok();
}

domain::AppError ReviewService::dueQueue(qint64 subjectId, const QDate &date, int limit,
                                        QList<domain::ReviewQueueItem> *out)
{
    return m_repo.listDue(subjectId, date, limit, out);
}

domain::AppError ReviewService::dueCount(qint64 subjectId, const QDate &date, int *out)
{
    return m_repo.countDue(subjectId, date, out);
}

domain::AppError ReviewService::state(qint64 knowledgeId, domain::ReviewState *out, bool *found)
{
    return m_repo.findState(knowledgeId, out, found);
}

domain::AppError ReviewService::stats(qint64 subjectId, const QDate &date,
                                      domain::ReviewStats *out)
{
    return m_repo.stats(subjectId, date, out);
}

domain::AppError ReviewService::enroll(qint64 subjectId, const QDate &dueDate, int *created)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableSubject(m_db, subjectId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    if (subjectId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subject id must be positive"));
    }
    return m_repo.enroll(subjectId, dueDate, m_options.algorithm, m_options.version, created);
}

} // namespace application
} // namespace kf
