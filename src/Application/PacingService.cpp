#include "Application/PacingService.h"
#include "Application/SubjectGuard.h"

#include <QHash>
#include <QSqlError>
#include <QSqlQuery>

#include <algorithm>
#include <cmath>

#include "Infrastructure/PacingEvaluator.h"

namespace kf
{
namespace application
{

namespace
{

/// 读全部 `pacing.*` 设置；任何非法值都回落到默认值（不因脏配置改变结论结构）。
QHash<QString, QString> readPacingSettings(infra::Database &db)
{
    QHash<QString, QString> values;
    QSqlQuery q(db.connection());
    q.prepare(QStringLiteral("SELECT key, value FROM user_settings WHERE key LIKE 'pacing.%'"));
    if (!q.exec())
        return values;
    while (q.next())
        values.insert(q.value(0).toString(), q.value(1).toString());
    return values;
}

double numberOr(const QHash<QString, QString> &values, const QString &key, double fallback)
{
    const auto it = values.constFind(key);
    if (it == values.constEnd())
        return fallback;
    bool ok = false;
    const double parsed = it.value().toDouble(&ok);
    return ok ? parsed : fallback;
}

int intOr(const QHash<QString, QString> &values, const QString &key, int fallback)
{
    const auto it = values.constFind(key);
    if (it == values.constEnd())
        return fallback;
    bool ok = false;
    const int parsed = it.value().toInt(&ok);
    return ok ? parsed : fallback;
}

} // namespace

PacingService::PacingService(infra::Database &db)
    : m_db(db), m_collector(db), m_repo(db), m_plans(db), m_subjects(db)
{
    m_options = loadOptions(db);
}

domain::PacingOptions PacingService::loadOptions(infra::Database &db)
{
    domain::PacingOptions options;
    const QHash<QString, QString> values = readPacingSettings(db);
    if (values.isEmpty())
        return options;

    options.windowDays = std::max(
        1, std::min(365, intOr(values, QStringLiteral("pacing.window_days"), options.windowDays)));
    options.overrunRatio = std::max(
        1.0, numberOr(values, QStringLiteral("pacing.overrun_ratio"), options.overrunRatio));
    options.accuracyDrop = std::max(
        0.0, numberOr(values, QStringLiteral("pacing.accuracy_drop"), options.accuracyDrop));
    options.accuracyFloor = std::max(
        0.0, numberOr(values, QStringLiteral("pacing.accuracy_floor"), options.accuracyFloor));
    options.repeatFailures = std::max(
        1, intOr(values, QStringLiteral("pacing.repeat_failures"), options.repeatFailures));
    options.completionFloor = std::max(
        0.0, numberOr(values, QStringLiteral("pacing.completion_floor"),
                      options.completionFloor));
    options.sessionRatio = std::max(
        0.0, std::min(1.0, numberOr(values, QStringLiteral("pacing.session_ratio"),
                                   options.sessionRatio)));
    options.gapDays = std::max(
        1, intOr(values, QStringLiteral("pacing.gap_days"), options.gapDays));
    options.overloadRatio = std::max(
        0.0, std::min(1.0, numberOr(values, QStringLiteral("pacing.overload_ratio"),
                                   options.overloadRatio)));
    options.factorStruggle =
        std::max(0.5, std::min(1.0, numberOr(values, QStringLiteral("pacing.factor_struggle"),
                                             options.factorStruggle)));
    options.factorBurnout =
        std::max(0.5, std::min(1.0, numberOr(values, QStringLiteral("pacing.factor_burnout"),
                                             options.factorBurnout)));
    options.minConfidence = std::max(
        0.0, std::min(1.0, numberOr(values, QStringLiteral("pacing.min_confidence"),
                                   options.minConfidence)));
    return options;
}

domain::AppError PacingService::preview(qint64 subjectId, const QDate &today,
                                       domain::PacingAssessment *out)
{
    return run(subjectId, today, false, out);
}

domain::AppError PacingService::assess(qint64 subjectId, const QDate &today,
                                      domain::PacingAssessment *out)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableSubject(m_db, subjectId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    return run(subjectId, today, true, out);
}

domain::AppError PacingService::run(qint64 subjectId, const QDate &today, bool persist,
                                   domain::PacingAssessment *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing: out is null"));
    *out = domain::PacingAssessment();
    m_lastDroppedAnomalies = 0;
    if (subjectId <= 0 || !today.isValid())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing: invalid subject or date"));

    domain::Subject subject;
    domain::AppError found = m_subjects.findById(subjectId, &subject);
    if (found.code() == domain::ErrorCode::NotFound)
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("pacing: subject %1 not found").arg(subjectId));
    if (!found.isOk())
        return found;

    infra::PacingInputs inputs;
    int dropped = 0;
    const domain::AppError collected = m_collector.collect(subjectId, today,
                                                          m_options.windowDays, &inputs,
                                                          &dropped);
    m_lastDroppedAnomalies = dropped;
    if (!collected.isOk())
        return collected;

    domain::PacingAssessment assessment =
        infra::PacingEvaluator::evaluate(inputs, m_options);
    assessment.subjectId = subjectId;
    assessment.algorithm = m_options.algorithm;
    assessment.algorithmVersion = m_options.version;

    if (persist)
    {
        const domain::AppError inserted = m_repo.insert(assessment, &assessment.id);
        if (!inserted.isOk())
            return inserted;
    }
    *out = assessment;
    return domain::AppError::ok();
}

domain::AppError PacingService::latest(qint64 subjectId, domain::PacingAssessment *out)
{
    return m_repo.latest(subjectId, out);
}

domain::AppError PacingService::history(qint64 subjectId, int limit,
                                       QList<domain::PacingAssessment> *out)
{
    return m_repo.list(subjectId, limit, out);
}

int PacingService::scaleDailyMinutes(int currentMinutes, double factor)
{
    if (currentMinutes <= 0)
        return 0;
    if (factor >= 1.0)
        return currentMinutes; // 只降不升：没有证据支持加量。
    // +1e-9：抵消二进制误差（45 × 0.7 实得 31.4999…，四舍五入应为 32 而非 31）。
    const int scaled = static_cast<int>(std::lround(currentMinutes * factor + 1e-9));
    return std::max(10, std::min(480, scaled));
}

domain::AppError PacingService::suggestDailyMinutes(qint64 planId,
                                                    const domain::PacingAssessment &assessment,
                                                    int *outMinutes)
{
    if (!outMinutes)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing suggest: out is null"));
    *outMinutes = 0;
    if (planId <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing suggest: invalid plan"));
    if (assessment.adjustment.empty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing suggest: nothing to apply"));

    domain::StudyPlan plan;
    const domain::AppError found = m_plans.findPlan(planId, &plan);
    if (!found.isOk())
        return found;
    *outMinutes = scaleDailyMinutes(plan.dailyMinutes, assessment.adjustment.dailyMinutesFactor);
    return domain::AppError::ok();
}

domain::AppError PacingService::applyDailyMinutes(qint64 planId,
                                                  const domain::PacingAssessment &assessment,
                                                  int *outMinutes)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritablePlan(m_db, planId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    if (outMinutes)
        *outMinutes = 0;
    if (planId <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing apply: invalid plan"));
    if (assessment.adjustment.empty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing apply: nothing to apply"));

    domain::StudyPlan plan;
    const domain::AppError found = m_plans.findPlan(planId, &plan);
    if (!found.isOk())
        return found;

    const int minutes = scaleDailyMinutes(plan.dailyMinutes,
                                          assessment.adjustment.dailyMinutesFactor);
    const QString summary = QStringLiteral("学习状态「%1」（置信度 %2）建议每日 %3 → %4 分钟；"
                                           "已完成任务与历史记录不动。")
                                .arg(domain::pacingStateLabel(assessment.state))
                                .arg(QString::number(assessment.confidence, 'f', 2))
                                .arg(plan.dailyMinutes)
                                .arg(minutes);
    const domain::AppError updated = m_plans.updateDailyMinutes(planId, minutes, summary,
                                                                m_options.algorithm,
                                                                m_options.version);
    if (!updated.isOk())
        return updated;
    if (outMinutes)
        *outMinutes = minutes;
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
