#include "Application/EffortService.h"
#include "Application/SubjectGuard.h"

#include <QHash>

#include "Infrastructure/EffortEstimator.h"

namespace kf
{
namespace application
{

EffortService::EffortService(infra::Database &db)
    : m_db(db)
    , m_repo(db)
    , m_subjects(db)
{
}

domain::AppError EffortService::recompute(qint64 subjectId,
                                          const domain::EffortOptions &options,
                                          domain::EffortResult *out)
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
    domain::Subject subject;
    const domain::AppError subjectErr = m_subjects.findById(subjectId, &subject);
    if (!subjectErr.isOk())
        return subjectErr;

    QList<domain::EffortFacts> facts;
    domain::AppError err = m_repo.listFacts(subjectId, &facts);
    if (!err.isOk())
        return err;

    // 先读回既有行，保留人工覆盖（upsert 本身也不写 user_*，这里再取一次以便回执带出）。
    QList<domain::EffortEstimate> existing;
    err = m_repo.listBySubject(subjectId, &existing);
    if (!err.isOk())
        return err;
    QHash<qint64, domain::EffortEstimate> byKnowledge;
    for (const domain::EffortEstimate &item : existing)
        byKnowledge.insert(item.knowledgeId, item);

    domain::EffortResult result;
    result.subjectId = subjectId;
    for (const domain::EffortFacts &fact : facts)
    {
        domain::EffortEstimate estimate = infra::EffortEstimator::estimate(fact, options);
        const auto prior = byKnowledge.constFind(fact.knowledgeId);
        if (prior != byKnowledge.constEnd())
        {
            estimate.userDifficulty = prior->userDifficulty;
            estimate.userMinutes = prior->userMinutes;
        }
        err = m_repo.upsertAlgorithm(estimate);
        if (!err.isOk())
            return err;

        if (estimate.hasUserOverride())
            ++result.userOverriddenCount;
        if (estimate.isUncertain())
            ++result.uncertainCount;
        if (fact.content.size() < 80)
            ++result.skippedNoText;
        result.estimates.append(estimate);
    }

    if (result.estimates.isEmpty())
    {
        result.summary = QStringLiteral("主题「%1」没有已确认知识点，未生成难度评估")
                             .arg(subject.name);
    }
    else
    {
        result.summary = QStringLiteral("评估 %1 个知识点：%2 个数据不足（不确定），%3 个已人工覆盖")
                             .arg(result.estimates.size())
                             .arg(result.uncertainCount)
                             .arg(result.userOverriddenCount);
    }
    if (out) *out = result;
    return domain::AppError::ok();
}

domain::AppError EffortService::list(qint64 subjectId, QList<domain::EffortEstimate> *out)
{
    return m_repo.listBySubject(subjectId, out);
}

domain::AppError EffortService::find(qint64 knowledgeId, domain::EffortEstimate *out, bool *found)
{
    return m_repo.find(knowledgeId, out, found);
}

namespace
{

domain::AppError validateOverride(int difficulty, int minutes)
{
    if (difficulty < 1 || difficulty > 5)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("difficulty must be 1..5"));
    if (minutes < 1 || minutes > 1440)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("minutes must be 1..1440"));
    return domain::AppError::ok();
}

} // namespace

domain::AppError EffortService::override(qint64 knowledgeId, int difficulty, int minutes,
                                         domain::EffortEstimate *out)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableKnowledge(m_db, knowledgeId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    const domain::AppError invalid = validateOverride(difficulty, minutes);
    if (!invalid.isOk())
        return invalid;

    domain::EffortEstimate current;
    bool found = false;
    domain::AppError err = m_repo.find(knowledgeId, &current, &found);
    if (!err.isOk())
        return err;
    if (!found)
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("knowledge %1 has no effort estimate; recompute first")
                                    .arg(knowledgeId));
    }

    err = m_repo.setOverride(knowledgeId, difficulty, minutes);
    if (!err.isOk())
        return err;
    if (out)
    {
        bool ignored = false;
        return m_repo.find(knowledgeId, out, &ignored);
    }
    return domain::AppError::ok();
}

domain::AppError EffortService::clearOverride(qint64 knowledgeId, domain::EffortEstimate *out)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableKnowledge(m_db, knowledgeId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    domain::AppError err = m_repo.setOverride(knowledgeId, 0, 0);
    if (!err.isOk())
        return err;
    if (out)
    {
        bool ignored = false;
        return m_repo.find(knowledgeId, out, &ignored);
    }
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
