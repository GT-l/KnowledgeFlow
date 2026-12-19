#include "PlanRepository.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace kf
{
namespace infra
{

using domain::taskTypeToString;
using domain::taskTypeFromString;
using domain::taskStatusToString;
using domain::taskStatusFromString;
using domain::planStatusToString;
using domain::planStatusFromString;
using domain::knowledgeReviewStatusFromString;

namespace
{

/// 每周学习日 → 落库文本（逗号分隔）。空列表按默认周一至周五落库，
/// 与 PlanConfig::resolvedDates() 的默认保持一致。
QString weekdayListToText(const QList<int> &weekdays)
{
    QList<int> effective = weekdays;
    if (effective.isEmpty())
        effective = {1, 2, 3, 4, 5};
    QStringList parts;
    for (int day : effective)
        parts.append(QString::number(day));
    return parts.join(QLatin1Char(','));
}

/// 落库文本 → 每周学习日；无法解析时回落到默认周一至周五。
QList<int> weekdayListFromText(const QString &text)
{
    QList<int> days;
    const QStringList parts = text.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &part : parts)
    {
        bool ok = false;
        const int day = part.trimmed().toInt(&ok);
        if (ok && day >= 1 && day <= 7)
            days.append(day);
    }
    if (days.isEmpty())
        days = {1, 2, 3, 4, 5};
    return days;
}

} // namespace

PlanRepository::PlanRepository(Database &db) : m_db(db)
{
}

// ---- study_plans ----

AppError PlanRepository::createPlan(const domain::PlanConfig &config, qint64 *outId)
{
    // 单行 INSERT 本身即原子，无需要额外事务。
    return insertPlanRow(config, outId);
}

AppError PlanRepository::createPlanWithTasks(const domain::PlanConfig &config,
                                             const QList<domain::DailyTask> &tasks,
                                             qint64 *outId)
{
    // FIX-05 F-40：校验放在开事务之前，避免为一次非法调用产生 BEGIN/ROLLBACK。
    if (!config.subjectId)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("subjectId is required"));
    if (config.resolvedDates().isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("no valid study dates in config"));

    DbTransaction tx(m_db.acquireForCurrentThread());
    qint64 planId = 0;
    AppError err = insertPlanRow(config, &planId);
    if (!err.isOk())
        return err; // tx 析构自动 ROLLBACK
    err = insertTaskRows(planId, tasks);
    if (!err.isOk())
        return err; // 计划行随事务一起回滚，不留「active 但无任务」的空计划
    if (!tx.commit())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("create plan with tasks commit failed: %1")
                            .arg(tx.errorText()));
    }
    if (outId) *outId = planId;
    return AppError::ok();
}

AppError PlanRepository::insertPlanRow(const domain::PlanConfig &config, qint64 *outId)
{
    if (!config.subjectId)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("subjectId is required"));

    QList<QDate> dates = config.resolvedDates();
    if (dates.isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("no valid study dates in config"));

    QSqlQuery q(m_db.acquireForCurrentThread());
    // 用户设置一并落库（schema v5 起）：没有这三个列，用户的每周学习日 /
    // 是否允许周末 / 每日新知识点上限在第一次生成后就永久丢失。
    q.prepare(R"(INSERT INTO study_plans
        (subject_id, start_date, end_date, daily_minutes, review_ratio, status,
         allowed_weekdays, allow_weekend, max_new_per_day, created_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?))");
    q.addBindValue(config.subjectId);
    q.addBindValue(dates.first().toString(Qt::ISODate));
    q.addBindValue(dates.last().toString(Qt::ISODate));
    q.addBindValue(config.dailyMinutes);
    q.addBindValue(config.reviewRatio);
    q.addBindValue(QStringLiteral("active"));
    q.addBindValue(weekdayListToText(config.allowedWeekdays));
    q.addBindValue(config.allowWeekend ? 1 : 0);
    q.addBindValue(qMax(0, config.maxNewPerDay));
    q.addBindValue(Database::nowIsoUtc());

    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("insert study_plan failed: %1")
                            .arg(q.lastError().text()));
    }
    if (outId) *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError PlanRepository::updatePlanSettings(qint64 planId, const domain::PlanConfig &config)
{
    DbTransaction tx(m_db.acquireForCurrentThread());
    const AppError err = updatePlanSettingsRow(planId, config);
    if (!err.isOk())
        return err;
    if (!tx.commit())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("update study_plan settings commit failed: %1")
                            .arg(tx.errorText()));
    }
    return AppError::ok();
}

AppError PlanRepository::updatePlanSettingsRow(qint64 planId, const domain::PlanConfig &config)
{
    const QList<QDate> dates = config.resolvedDates();
    if (dates.isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("no valid study dates in config"));

    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(UPDATE study_plans
        SET start_date = ?, end_date = ?, daily_minutes = ?, review_ratio = ?,
            allowed_weekdays = ?, allow_weekend = ?, max_new_per_day = ?
        WHERE id = ?)");
    q.addBindValue(dates.first().toString(Qt::ISODate));
    q.addBindValue(dates.last().toString(Qt::ISODate));
    q.addBindValue(config.dailyMinutes);
    q.addBindValue(config.reviewRatio);
    q.addBindValue(weekdayListToText(config.allowedWeekdays));
    q.addBindValue(config.allowWeekend ? 1 : 0);
    q.addBindValue(qMax(0, config.maxNewPerDay));
    q.addBindValue(planId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("update study_plan settings failed: %1")
                            .arg(q.lastError().text()));
    }
    if (q.numRowsAffected() <= 0)
    {
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("study_plan %1 not found").arg(planId));
    }
    return AppError::ok();
}

AppError PlanRepository::findPlan(qint64 id, domain::StudyPlan *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(SELECT id, subject_id, start_date, end_date, daily_minutes,
                        review_ratio, status, allowed_weekdays, allow_weekend,
                        max_new_per_day, created_at
                 FROM study_plans WHERE id = ?)");
    q.addBindValue(id);
    // FIX-04 F-22：exec 失败（数据库故障）与无行（NotFound）必须分开；
    // 旧写法把两者都当 NotFound，会把数据库故障伪装成「不存在」。
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("find study_plan failed: %1").arg(q.lastError().text()));
    if (!q.next())
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("study_plan %1 not found").arg(id));
    if (out)
    {
        out->id = q.value(0).toLongLong();
        out->subjectId = q.value(1).toLongLong();
        out->startDate = QDate::fromString(q.value(2).toString(), Qt::ISODate);
        out->endDate = QDate::fromString(q.value(3).toString(), Qt::ISODate);
        out->dailyMinutes = q.value(4).toInt();
        out->reviewRatio = q.value(5).toDouble();
        out->status = planStatusFromString(q.value(6).toString());
        out->allowedWeekdays = weekdayListFromText(q.value(7).toString());
        out->allowWeekend = q.value(8).toInt() != 0;
        out->maxNewPerDay = q.value(9).toInt();
        out->createdAt = q.value(10).toString();
    }
    return AppError::ok();
}

AppError PlanRepository::listPlansBySubject(qint64 subjectId,
                                             QList<domain::StudyPlan> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(SELECT id, subject_id, start_date, end_date, daily_minutes,
                        review_ratio, status, allowed_weekdays, allow_weekend,
                        max_new_per_day, created_at
                 FROM study_plans
                 WHERE subject_id = ?
                 ORDER BY created_at DESC)");
    q.addBindValue(subjectId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list study_plans failed: %1")
                            .arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
        {
            domain::StudyPlan p;
            p.id = q.value(0).toLongLong();
            p.subjectId = q.value(1).toLongLong();
            p.startDate = QDate::fromString(q.value(2).toString(), Qt::ISODate);
            p.endDate = QDate::fromString(q.value(3).toString(), Qt::ISODate);
            p.dailyMinutes = q.value(4).toInt();
            p.reviewRatio = q.value(5).toDouble();
            p.status = planStatusFromString(q.value(6).toString());
            p.allowedWeekdays = weekdayListFromText(q.value(7).toString());
            p.allowWeekend = q.value(8).toInt() != 0;
            p.maxNewPerDay = q.value(9).toInt();
            p.createdAt = q.value(10).toString();
            out->append(p);
        }
    }
    return AppError::ok();
}

AppError PlanRepository::updatePlanStatus(qint64 id, domain::PlanStatus status)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(UPDATE study_plans SET status = ? WHERE id = ?)");
    q.addBindValue(planStatusToString(status));
    q.addBindValue(id);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("update plan status failed: %1")
                            .arg(q.lastError().text()));
    }
    if (q.numRowsAffected() == 0)
    {
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("study_plan %1 not found").arg(id));
    }
    return AppError::ok();
}

AppError PlanRepository::updateDailyMinutes(qint64 planId, int dailyMinutes,
                                           const QString &summary, const QString &algorithm,
                                           const QString &version)
{
    if (planId <= 0 || dailyMinutes <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("updateDailyMinutes: invalid plan or minutes"));

    QSqlDatabase connection = m_db.acquireForCurrentThread();
    DbTransaction tx(connection);
    if (!tx.isActive())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("cannot begin pacing apply transaction: %1")
                            .arg(tx.errorText()));

    QSqlQuery q(connection);
    q.prepare(QStringLiteral("UPDATE study_plans SET daily_minutes = ? WHERE id = ?"));
    q.addBindValue(dailyMinutes);
    q.addBindValue(planId);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("update daily minutes failed: %1")
                            .arg(q.lastError().text()));
    if (q.numRowsAffected() == 0)
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("study_plan %1 not found").arg(planId));

    // 留痕：改了每日分钟数就必须能说清「为什么改」，否则和静默改计划没有区别。
    QSqlQuery revision(connection);
    revision.prepare(QStringLiteral(
        "INSERT INTO plan_revisions "
        "(plan_id, added, removed, moved, kept_completed, kept_locked, summary, "
        " algorithm, algorithm_version, created_at) VALUES (?, 0, 0, 0, 0, 0, ?, ?, ?, ?)"));
    revision.addBindValue(planId);
    revision.addBindValue(summary);
    revision.addBindValue(algorithm);
    revision.addBindValue(version);
    revision.addBindValue(Database::nowIsoUtc());
    if (!revision.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("insert pacing revision failed: %1")
                            .arg(revision.lastError().text()));

    if (!tx.commit())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("commit pacing apply failed: %1").arg(tx.errorText()));
    return AppError::ok();
}

AppError PlanRepository::deletePlan(qint64 id)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(DELETE FROM study_plans WHERE id = ?)");
    q.addBindValue(id);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("delete plan failed: %1")
                            .arg(q.lastError().text()));
    }
    return AppError::ok();
}

// ---- daily_tasks ----

AppError PlanRepository::addTasks(qint64 planId,
                                   const QList<domain::DailyTask> &tasks)
{
    if (tasks.isEmpty())
        return AppError::ok();

    DbTransaction tx(m_db.acquireForCurrentThread());
    AppError err = insertTaskRows(planId, tasks);
    if (!err.isOk())
        return err;
    if (!tx.commit())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("insert tasks commit failed: %1")
                            .arg(tx.errorText()));
    }
    return AppError::ok();
}

AppError PlanRepository::replaceIncompleteTasks(qint64 planId,
                                                const QList<domain::DailyTask> &tasks,
                                                const domain::PlanConfig *settings)
{
    // FIX-05 F-40：删除与写入同一事务，避免「删了就写不回去」。
    // 顺带在同一事务里更新计划行的用户设置，保证「任务排课」与「计划行设置」一致。
    DbTransaction tx(m_db.acquireForCurrentThread());
    AppError err = deleteIncompleteTaskRows(planId);
    if (!err.isOk())
        return err;
    err = insertTaskRows(planId, tasks);
    if (!err.isOk())
        return err;
    if (settings)
    {
        err = updatePlanSettingsRow(planId, *settings);
        if (!err.isOk())
            return err;
    }
    if (!tx.commit())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("replace tasks commit failed: %1")
                            .arg(tx.errorText()));
    }
    return AppError::ok();
}

AppError PlanRepository::insertTaskRows(qint64 planId,
                                        const QList<domain::DailyTask> &tasks)
{
    if (tasks.isEmpty())
        return AppError::ok();

    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(INSERT INTO daily_tasks
        (plan_id, date, task_type, knowledge_id, estimated_minutes,
         status, sort_order, locked_by_user, lesson_id)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?))");

    for (const domain::DailyTask &t : tasks)
    {
        q.bindValue(0, planId);
        q.bindValue(1, t.date.toString(Qt::ISODate));
        q.bindValue(2, taskTypeToString(t.taskType));
        q.bindValue(3, t.knowledgeId ? QVariant(t.knowledgeId) : QVariant());
        q.bindValue(4, t.estimatedMinutes);
        q.bindValue(5, taskStatusToString(t.status));
        q.bindValue(6, t.sortOrder);
        q.bindValue(7, t.lockedByUser ? 1 : 0);
        q.bindValue(8, t.lessonId ? QVariant(t.lessonId) : QVariant());
        if (!q.exec())
        {
            return AppError(ErrorCode::DatabaseError,
                            QStringLiteral("insert daily_task failed: %1")
                                .arg(q.lastError().text()));
        }
    }
    return AppError::ok();
}

AppError PlanRepository::findTask(qint64 taskId, domain::DailyTask *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(SELECT id, plan_id, date, task_type, knowledge_id,
                        estimated_minutes, status, sort_order, locked_by_user, lesson_id
                 FROM daily_tasks WHERE id = ?)");
    q.addBindValue(taskId);
    // FIX-04 F-22：exec 失败与无行分开。
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("find task failed: %1").arg(q.lastError().text()));
    if (!q.next())
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("task %1 not found").arg(taskId));
    if (out)
    {
        out->id = q.value(0).toLongLong();
        out->planId = q.value(1).toLongLong();
        out->date = QDate::fromString(q.value(2).toString(), Qt::ISODate);
        out->taskType = taskTypeFromString(q.value(3).toString());
        out->knowledgeId = q.value(4).toLongLong();
        out->estimatedMinutes = q.value(5).toInt();
        out->status = taskStatusFromString(q.value(6).toString());
        out->sortOrder = q.value(7).toInt();
        out->lockedByUser = q.value(8).toInt() != 0;
        out->lessonId = q.value(9).toLongLong();
    }
    return AppError::ok();
}

AppError PlanRepository::listTasks(qint64 planId, QList<domain::DailyTask> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(SELECT id, plan_id, date, task_type, knowledge_id,
                        estimated_minutes, status, sort_order, locked_by_user, lesson_id
                 FROM daily_tasks
                 WHERE plan_id = ?
                 ORDER BY date ASC, sort_order ASC)");
    q.addBindValue(planId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list tasks failed: %1")
                            .arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
        {
            domain::DailyTask t;
            t.id = q.value(0).toLongLong();
            t.planId = q.value(1).toLongLong();
            t.date = QDate::fromString(q.value(2).toString(), Qt::ISODate);
            t.taskType = taskTypeFromString(q.value(3).toString());
            t.knowledgeId = q.value(4).toLongLong();
            t.estimatedMinutes = q.value(5).toInt();
            t.status = taskStatusFromString(q.value(6).toString());
            t.sortOrder = q.value(7).toInt();
            t.lockedByUser = q.value(8).toInt() != 0;
            t.lessonId = q.value(9).toLongLong();
            out->append(t);
        }
    }
    return AppError::ok();
}

AppError PlanRepository::listTasksByDate(qint64 planId, const QDate &date,
                                          QList<domain::DailyTask> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(SELECT id, plan_id, date, task_type, knowledge_id,
                        estimated_minutes, status, sort_order, locked_by_user, lesson_id
                 FROM daily_tasks
                 WHERE plan_id = ? AND date = ?
                 ORDER BY sort_order ASC)");
    q.addBindValue(planId);
    q.addBindValue(date.toString(Qt::ISODate));
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list tasks by date failed: %1")
                            .arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
        {
            domain::DailyTask t;
            t.id = q.value(0).toLongLong();
            t.planId = q.value(1).toLongLong();
            t.date = QDate::fromString(q.value(2).toString(), Qt::ISODate);
            t.taskType = taskTypeFromString(q.value(3).toString());
            t.knowledgeId = q.value(4).toLongLong();
            t.estimatedMinutes = q.value(5).toInt();
            t.status = taskStatusFromString(q.value(6).toString());
            t.sortOrder = q.value(7).toInt();
            t.lockedByUser = q.value(8).toInt() != 0;
            t.lessonId = q.value(9).toLongLong();
            out->append(t);
        }
    }
    return AppError::ok();
}

AppError PlanRepository::updateTaskStatus(qint64 taskId, domain::TaskStatus status)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(UPDATE daily_tasks SET status = ? WHERE id = ?)");
    q.addBindValue(taskStatusToString(status));
    q.addBindValue(taskId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("update task status failed: %1")
                            .arg(q.lastError().text()));
    }
    if (q.numRowsAffected() == 0)
    {
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("task %1 not found").arg(taskId));
    }
    return AppError::ok();
}

AppError PlanRepository::countByStatus(qint64 planId, domain::TaskStatus status,
                                        int *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(SELECT COUNT(*) FROM daily_tasks WHERE plan_id = ? AND status = ?)");
    q.addBindValue(planId);
    q.addBindValue(taskStatusToString(status));
    // FIX-04 F-22：exec 失败与无行分开。
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("count tasks failed: %1")
                            .arg(q.lastError().text()));
    if (!q.next())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("count tasks failed: no row returned"));
    if (out) *out = q.value(0).toInt();
    return AppError::ok();
}

AppError PlanRepository::deleteIncompleteTasks(qint64 planId)
{
    DbTransaction tx(m_db.acquireForCurrentThread());
    AppError err = deleteIncompleteTaskRows(planId);
    if (!err.isOk())
        return err;
    if (!tx.commit())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("delete incomplete tasks commit failed: %1")
                            .arg(tx.errorText()));
    }
    return AppError::ok();
}

AppError PlanRepository::deleteIncompleteTaskRows(qint64 planId)
{
    QSqlQuery q(m_db.acquireForCurrentThread());

    // 删除 pending / in_progress / skipped；保留 completed
    q.prepare(R"(DELETE FROM daily_tasks
                 WHERE plan_id = ? AND status != 'completed')");
    q.addBindValue(planId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("delete incomplete tasks failed: %1")
                            .arg(q.lastError().text()));
    }

    // 解锁 locked_by_user（完成任务不受影响）
    q.prepare(R"(UPDATE daily_tasks SET locked_by_user = 0
                 WHERE plan_id = ? AND locked_by_user = 1)");
    q.addBindValue(planId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("unlock tasks failed: %1")
                            .arg(q.lastError().text()));
    }
    return AppError::ok();
}

AppError PlanRepository::applyAdaptive(qint64 planId, const QList<domain::DailyTask> &tasks,
                                         const domain::PlanDiff &diff, const QString &algorithm,
                                         const QString &version, qint64 *revisionId)
{
    if (planId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("plan id must be positive"));

    QSqlDatabase connection = m_db.acquireForCurrentThread();
    DbTransaction tx(connection);
    if (!tx.isActive())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("cannot begin adaptive transaction: %1").arg(tx.errorText()));
    }

    QSqlQuery del(connection);
    del.prepare(QStringLiteral(
        "DELETE FROM daily_tasks WHERE plan_id = ? AND status <> 'completed' "
        "AND locked_by_user = 0"));
    del.addBindValue(planId);
    if (!del.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("clear adaptive tasks failed: %1").arg(del.lastError().text()));
    }

    const AppError insertErr = insertTaskRows(planId, tasks);
    if (!insertErr.isOk())
        return insertErr;

    QSqlQuery revision(connection);
    revision.prepare(QStringLiteral(
        "INSERT INTO plan_revisions "
        "(plan_id, added, removed, moved, kept_completed, kept_locked, summary, "
        " algorithm, algorithm_version, created_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    revision.addBindValue(planId);
    revision.addBindValue(diff.added);
    revision.addBindValue(diff.removed);
    revision.addBindValue(diff.moved);
    revision.addBindValue(diff.keptCompleted);
    revision.addBindValue(diff.keptLocked);
    revision.addBindValue(diff.summary);
    revision.addBindValue(algorithm);
    revision.addBindValue(version);
    revision.addBindValue(Database::nowIsoUtc());
    if (!revision.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("insert plan revision failed: %1")
                            .arg(revision.lastError().text()));
    }
    const qint64 newRevisionId = revision.lastInsertId().toLongLong();

    if (!tx.commit())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("commit adaptive plan failed: %1").arg(tx.errorText()));
    }
    if (revisionId) *revisionId = newRevisionId;
    return AppError::ok();
}

AppError PlanRepository::listRevisions(qint64 planId, QList<domain::PlanRevision> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT id, plan_id, added, removed, moved, kept_completed, kept_locked, summary, "
        "algorithm, algorithm_version, created_at FROM plan_revisions "
        "WHERE plan_id = ? ORDER BY created_at DESC, id DESC"));
    q.addBindValue(planId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list plan revisions failed: %1").arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
        {
            domain::PlanRevision revision;
            revision.id = q.value(0).toLongLong();
            revision.planId = q.value(1).toLongLong();
            revision.added = q.value(2).toInt();
            revision.removed = q.value(3).toInt();
            revision.moved = q.value(4).toInt();
            revision.keptCompleted = q.value(5).toInt();
            revision.keptLocked = q.value(6).toInt();
            revision.summary = q.value(7).toString();
            revision.algorithm = q.value(8).toString();
            revision.algorithmVersion = q.value(9).toString();
            revision.createdAt = q.value(10).toString();
            out->append(revision);
        }
    }
    return AppError::ok();
}

AppError PlanRepository::listCompletedKnowledgeIds(qint64 planId, QList<qint64> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    // 计划内去重依据：只统计本计划内**已完成**任务涉及的知识点。
    q.prepare(R"(SELECT DISTINCT knowledge_id FROM daily_tasks
                 WHERE plan_id = ? AND status = 'completed' AND knowledge_id IS NOT NULL)");
    q.addBindValue(planId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list completed knowledge ids failed: %1")
                            .arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
            out->append(q.value(0).toLongLong());
    }
    return AppError::ok();
}

AppError PlanRepository::recordRevision(qint64 planId, int added, int removed, int moved,
                                         int keptCompleted, int keptLocked,
                                         const QString &summary, const QString &algorithm,
                                         const QString &version)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO plan_revisions(plan_id, added, removed, moved, kept_completed, kept_locked, "
        "summary, algorithm, algorithm_version, created_at) VALUES (?,?,?,?,?,?,?,?,?,?)"));
    q.addBindValue(planId);
    q.addBindValue(added);
    q.addBindValue(removed);
    q.addBindValue(moved);
    q.addBindValue(keptCompleted);
    q.addBindValue(keptLocked);
    q.addBindValue(summary);
    q.addBindValue(algorithm);
    q.addBindValue(version);
    q.addBindValue(Database::nowIsoUtc());
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("record plan revision failed: %1").arg(q.lastError().text()));
    return AppError::ok();
}

AppError PlanRepository::listCompletedLessonIds(qint64 planId, QList<qint64> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT DISTINCT lesson_id FROM daily_tasks "
        "WHERE plan_id = ? AND status = 'completed' AND lesson_id IS NOT NULL"));
    q.addBindValue(planId);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list completed lesson ids failed: %1").arg(q.lastError().text()));
    if (out)
        while (q.next())
            out->append(q.value(0).toLongLong());
    return AppError::ok();
}

// ---- 辅助查询 ----

AppError PlanRepository::listConfirmedKnowledge(
    qint64 subjectId, QList<domain::KnowledgeNode> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    // B05：排课时优先使用 B05 的「有效估时/难度」（人工覆盖 > 算法评估 > 知识点原值）。
    // LEFT JOIN 保证没有评估行时行为与 A09 完全一致（回归不破）。
    q.prepare(R"(SELECT k.id, k.subject_id, k.parent_id, k.name, k.description, k.content,
                        COALESCE(e.user_difficulty, e.algorithm_difficulty, k.difficulty),
                        COALESCE(e.user_minutes, e.algorithm_minutes, k.estimated_minutes),
                        k.importance, k.review_status,
                        k.keywords, k.algorithm, k.algorithm_version, k.score, k.confidence,
                        k.source_type, k.sort_order, k.merged_into_id, k.created_at, k.updated_at
                 FROM knowledge_points k
                 LEFT JOIN knowledge_effort_estimates e ON e.knowledge_id = k.id
                 WHERE k.subject_id = ?
                   AND k.review_status = 'confirmed'
                   AND k.merged_into_id IS NULL
                 ORDER BY k.importance DESC, k.score DESC, k.sort_order ASC)");
    q.addBindValue(subjectId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list confirmed knowledge failed: %1")
                            .arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
        {
            domain::KnowledgeNode k;
            k.id = q.value(0).toLongLong();
            k.subjectId = q.value(1).toLongLong();
            k.parentId = q.value(2).toLongLong();
            k.name = q.value(3).toString();
            k.description = q.value(4).toString();
            k.content = q.value(5).toString();
            k.difficulty = q.value(6).toInt();
            k.estimatedMinutes = q.value(7).toInt();
            k.importance = q.value(8).toInt();
            k.reviewStatus = knowledgeReviewStatusFromString(q.value(9).toString());
            k.keywords = q.value(10).toString()
                             .split(',', Qt::SkipEmptyParts);
            k.algorithm = q.value(11).toString();
            k.algorithmVersion = q.value(12).toString();
            k.score = q.value(13).toDouble();
            k.confidence = q.value(14).toDouble();
            k.sourceType = q.value(15).toString();
            k.sortOrder = q.value(16).toInt();
            k.mergedIntoId = q.value(17).toLongLong();
            k.createdAt = q.value(18).toString();
            k.updatedAt = q.value(19).toString();
            out->append(k);
        }
    }
    return AppError::ok();
}

AppError PlanRepository::countConfirmedKnowledge(qint64 subjectId, int *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(SELECT COUNT(*) FROM knowledge_points
                 WHERE subject_id = ?
                   AND review_status = 'confirmed'
                   AND merged_into_id IS NULL)");
    q.addBindValue(subjectId);
    // FIX-04 F-22：exec 失败与无行分开。
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("count confirmed knowledge failed: %1")
                            .arg(q.lastError().text()));
    if (!q.next())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("count confirmed knowledge failed: no row returned"));
    if (out) *out = q.value(0).toInt();
    return AppError::ok();
}


// FIX-05 F-37：计划计数下沉到仓储。
AppError PlanRepository::countPlans(qint64 subjectId, int *total, int *active)
{
    if (total)
        *total = 0;
    if (active)
        *active = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (!q.prepare(QStringLiteral(
            "SELECT COUNT(*), SUM(CASE WHEN status = 'active' THEN 1 ELSE 0 END) "
            "FROM study_plans WHERE subject_id = ?")))
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("prepare count plans failed: %1").arg(q.lastError().text()));
    }
    q.addBindValue(subjectId);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("count plans failed: %1").arg(q.lastError().text()));
    if (q.next())
    {
        if (total)
            *total = q.value(0).toInt();
        if (active)
            *active = q.value(1).toInt();
    }
    return AppError::ok();
}

} // namespace infra
} // namespace kf
