#include "Application/MasteryService.h"

#include "Infrastructure/MasteryCalculator.h"

namespace kf
{
namespace application
{

MasteryService::MasteryService(infra::Database &db)
    : m_repo(db)
    , m_subjects(db)
{
}

domain::AppError MasteryService::compute(qint64 subjectId, const QDate &today,
                                        const domain::MasteryOptions &options,
                                        domain::MasteryResult *out)
{
    if (subjectId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subject id must be positive"));
    }
    if (!today.isValid())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("reference date is invalid"));
    }
    domain::Subject subject;
    const domain::AppError subjectErr = m_subjects.findById(subjectId, &subject);
    if (!subjectErr.isOk())
        return subjectErr;

    QList<domain::MasteryEvidence> evidence;
    domain::AppError err = m_repo.listEvidence(subjectId, &evidence);
    if (!err.isOk())
        return err;

    for (domain::MasteryEvidence &item : evidence)
    {
        if (item.lastActivityAt.isEmpty())
        {
            item.daysSinceLastActivity = -1;
            continue;
        }
        const QDate last = QDate::fromString(item.lastActivityAt.left(10), Qt::ISODate);
        item.daysSinceLastActivity = last.isValid() ? static_cast<int>(last.daysTo(today)) : -1;
    }

    domain::MasteryResult result =
        infra::MasteryCalculator::computeAll(evidence, options, subjectId);
    for (const domain::MasteryScore &score : result.scores)
    {
        err = m_repo.upsert(score);
        if (!err.isOk())
            return err;
    }
    if (!result.scores.isEmpty())
    {
        result.summary = QStringLiteral("主题「%1」：%2").arg(subject.name, result.summary);
    }
    if (out) *out = result;
    return domain::AppError::ok();
}

domain::AppError MasteryService::compute(qint64 subjectId, domain::MasteryResult *out)
{
    return compute(subjectId, QDate::currentDate(), domain::MasteryOptions(), out);
}

domain::AppError MasteryService::list(qint64 subjectId, QList<domain::MasteryScore> *out)
{
    return m_repo.listBySubject(subjectId, out);
}

domain::AppError MasteryService::find(qint64 knowledgeId, domain::MasteryScore *out, bool *found)
{
    return m_repo.find(knowledgeId, out, found);
}

domain::AppError MasteryService::weakPoints(qint64 subjectId, int limit,
                                           QList<domain::MasteryScore> *out)
{
    if (out) out->clear();
    QList<domain::MasteryScore> all;
    const domain::AppError err = m_repo.listBySubject(subjectId, &all);
    if (!err.isOk())
        return err;
    if (!out)
        return domain::AppError::ok();
    for (const domain::MasteryScore &score : all)
    {
        if (score.uncertain || score.score >= 0.55)
            continue;
        out->append(score);
        if (limit > 0 && out->size() >= limit)
            break;
    }
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
