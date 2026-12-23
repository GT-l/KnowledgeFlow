#include "Application/GenerationOrchestrator.h"

#include <QJsonArray>
#include <QSet>
#include <QJsonDocument>
#include <QJsonObject>

#include "Application/ContentGenerationService.h"
#include "Application/CurriculumService.h"
#include "Application/StudyPlanService.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/GenerationTaskRepository.h"
#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

using namespace domain;

namespace
{

const char *const kStageAll = "all";

QString optionsToJson(const GenerationOptions &o)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("dailyMinutes"), o.dailyMinutes);
    obj.insert(QStringLiteral("days"), o.days);
    obj.insert(QStringLiteral("allowLlm"), o.allowLlm);
    obj.insert(QStringLiteral("force"), o.force);
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

QString reportToJson(const GenerationReport &r, const GenerationOptions &options)
{
    QJsonObject obj = QJsonDocument::fromJson(optionsToJson(options).toUtf8()).object();
    obj.insert(QStringLiteral("subjectId"), r.subjectId);
    obj.insert(QStringLiteral("curriculumBuilt"), r.curriculumBuilt);
    obj.insert(QStringLiteral("moduleCount"), r.moduleCount);
    obj.insert(QStringLiteral("lessonCount"), r.lessonCount);
    obj.insert(QStringLiteral("lessonTotal"), r.lessonTotal);
    obj.insert(QStringLiteral("sectionsWritten"), r.sectionsWritten);
    obj.insert(QStringLiteral("lessonsReady"), r.lessonsReady);
    obj.insert(QStringLiteral("lessonsDraft"), r.lessonsDraft);
    obj.insert(QStringLiteral("planId"), r.planId);
    obj.insert(QStringLiteral("taskCount"), r.taskCount);
    obj.insert(QStringLiteral("usedCurriculum"), r.usedCurriculum);
    obj.insert(QStringLiteral("llmUsed"), r.llmUsed);
    obj.insert(QStringLiteral("domainTemplate"), r.domainTemplate);
    obj.insert(QStringLiteral("stage"), r.stage);
    QJsonArray notes;
    for (const QString &n : r.notes)
        notes.append(n);
    obj.insert(QStringLiteral("notes"), notes);
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

} // namespace

GenerationOrchestrator::GenerationOrchestrator(infra::Database &db,
                                               std::shared_ptr<ISemanticEnhancer> enhancer)
    : m_db(db), m_enhancer(std::move(enhancer))
{
}

QString GenerationOrchestrator::algorithmVersion()
{
    return QStringLiteral("e12r-orchestrator-v1");
}

AppError GenerationOrchestrator::ensureCurriculum(qint64 subjectId,
                                                  const GenerationOptions &options,
                                                  GenerationReport *report, bool *built)
{
    if (built)
        *built = false;
    infra::CurriculumRepository repo(m_db);
    QList<infra::CurriculumRepository::LessonRow> lessons;
    AppError err = repo.listLessons(subjectId, &lessons);
    if (!err.isOk())
        return err;

    // 从知识树 + 依赖 DAG 规划课程（唯一顺序来源：DAG 拓扑序）。
    CurriculumService curriculum(m_db);
    QList<ModuleDraft> modules;
    CurriculumBuildReport buildReport;
    CurriculumBuildOptions buildOptions;
    buildOptions.dependency.confirmedOnly = true;
    err = curriculum.preview(subjectId, buildOptions, &modules, &buildReport);
    if (!err.isOk())
        return err;
    if (modules.isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("知识树为空，无法组织课程；请先生成知识体系"));

    if (!options.force && !lessons.isEmpty())
    {
        QSet<qint64> existing;
        for (const auto &lesson : lessons)
        {
            QList<qint64> ids;
            err = repo.listLessonKnowledgeIds(lesson.id, &ids);
            if (!err.isOk())
                return err;
            for (qint64 id : ids)
                existing.insert(id);
        }
        for (auto &module : modules)
            module.lessons.removeIf([&existing](const LessonDraft &lesson) {
                return existing.contains(lesson.knowledgeKeys.value(0).toLongLong());
            });
        modules.removeIf([](const ModuleDraft &module) { return module.lessons.isEmpty(); });
        if (modules.isEmpty())
        {
            report->moduleCount = buildReport.moduleCount;
            report->lessonCount = lessons.size();
            report->notes.append(QStringLiteral("已保留原课程及进度"));
            return AppError::ok();
        }
        err = repo.saveOutline(subjectId, modules, CurriculumService::algorithmVersion());
    }
    else
        err = repo.rebuildFromKnowledge(subjectId, modules, CurriculumService::algorithmVersion());
    if (!err.isOk())
        return err;

    report->moduleCount = buildReport.moduleCount;
    report->lessonCount = buildReport.scheduledCount;
    report->notes.append(QStringLiteral("课程组织：%1 模块 / %2 课时（DAG 拓扑序）")
                             .arg(buildReport.moduleCount).arg(buildReport.scheduledCount));
    if (buildReport.cycleCount > 0)
        report->notes.append(QStringLiteral("依赖环 %1 处，环内节点排在末尾并已标注").arg(buildReport.cycleCount));
    if (buildReport.isolatedCount > 0)
        report->notes.append(QStringLiteral("孤立知识点 %1 个，按 id 升序排在末尾").arg(buildReport.isolatedCount));
    if (built)
        *built = true;
    return AppError::ok();
}

AppError GenerationOrchestrator::ensureContent(qint64 subjectId,
                                               const GenerationOptions &options,
                                               GenerationReport *report)
{
    ContentGenerationOptions contentOptions;
    contentOptions.days = options.days;
    contentOptions.minutesPerDay = options.dailyMinutes;
    contentOptions.force = options.force;
    contentOptions.allowLlm = options.allowLlm;

    ContentGenerationService content(m_db, options.allowLlm ? m_enhancer : nullptr);
    ContentGenerationReport contentReport;
    // 注意：generateForSubject 内部对每个课时跑最低可学性门槛（checkLearnability），
    // 不通过者保持 draft，绝不把模板填充当作 ready 课程。
    AppError err = content.generateForSubject(subjectId, contentOptions, &contentReport);
    report->sectionsWritten += contentReport.sectionsWritten;
    report->lessonsReady += contentReport.lessonsReady;
    report->lessonsDraft += contentReport.lessonsDraft;
    report->llmUsed = report->llmUsed || contentReport.llmUsed > 0;
    report->domainTemplate = contentReport.domainTemplate;
    report->lessonTotal = contentReport.lessonTotal;
    for (const QString &n : contentReport.notes)
        report->notes.append(n);
    return err;
}

AppError GenerationOrchestrator::ensurePlan(qint64 subjectId,
                                            const GenerationOptions &options,
                                            GenerationReport *report)
{
    StudyPlanService plans(m_db);
    QList<StudyPlan> existing;
    AppError err = plans.listBySubject(subjectId, &existing);
    if (!err.isOk())
        return err;
    PlanGenerationResult result;
    bool updated = false;
    for (const StudyPlan &p : existing)
    {
        if (options.force || p.status != PlanStatus::Active)
            continue;
        QList<DailyTask> previous;
        err = plans.listTasks(p.id, &previous);
        if (!err.isOk())
            return err;
        const bool budgetChanged = p.dailyMinutes != options.dailyMinutes
            || p.startDate.daysTo(p.endDate) + 1 != options.days;
        if (!report->curriculumBuilt && !budgetChanged && !previous.isEmpty()
            && report->sectionsWritten == 0)
        {
            report->planId = static_cast<int>(p.id);
            report->taskCount = previous.size();
            return AppError::ok();
        }
        for (const auto &task : previous)
            if (task.lockedByUser && task.status != TaskStatus::Completed)
                return AppError(ErrorCode::PermissionDenied,
                    QStringLiteral("原计划有锁定任务，已保留课程和原计划。请在计划页核对后手动调整。"));
        PlanConfig config;
        config.subjectId = subjectId;
        config.startDate = QDate::currentDate();
        config.days = options.days;
        config.dailyMinutes = options.dailyMinutes;
        config.reviewRatio = p.reviewRatio;
        config.maxNewPerDay = p.maxNewPerDay;
        config.allowedWeekdays = p.allowedWeekdays;
        config.allowWeekend = p.allowWeekend;
        err = plans.regenerate(p.id, config, &result);
        updated = true;
        break;
    }
    if (!updated)
        err = plans.generateSimplified(subjectId, options.dailyMinutes, options.days, &result);
    if (!err.isOk())
        return err;
    report->planId = static_cast<int>(result.planId);
    report->taskCount = result.tasks.size();
    report->usedCurriculum = result.usedCurriculum;
    if (result.skippedCount > 0)
        report->notes.append(QStringLiteral("容量不足：%1 项未排入，建议延长 %2 天或每天安排 %3 分钟。")
            .arg(result.skippedCount).arg(result.extendedDays).arg(result.dailyMinutesNeeded));
    if (result.hasOverload)
        report->notes.append(QStringLiteral("超出每日预算：%1 天，请在计划页调整。").arg(result.overloadedDates.size()));
    report->notes.append(QStringLiteral("每日计划：%1 个任务（%2）")
                             .arg(result.tasks.size())
                             .arg(result.usedCurriculum ? QStringLiteral("课时级课程排课")
                                                         : QStringLiteral("知识点排课")));
    return AppError::ok();
}

AppError GenerationOrchestrator::enqueue(qint64 subjectId, const GenerationOptions &options,
                                         qint64 *outTaskId)
{
    infra::GenerationTaskRepository tasks(m_db);
    bool active = false;
    AppError err = tasks.hasActive(subjectId, &active);
    if (!err.isOk())
        return err;
    if (active)
        return AppError(ErrorCode::AlreadyExists,
                        QStringLiteral("该主题已有内容生成任务，请等待完成或重试"));
    return tasks.enqueue(subjectId, QString::fromLatin1(kStageAll), optionsToJson(options), outTaskId);
}

AppError GenerationOrchestrator::generate(qint64 subjectId, const GenerationOptions &options,
                                          GenerationReport *report)
{
    if (subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("subjectId 非法"));
    if (report)
        *report = GenerationReport();

    Subject subject;
    AppError err = infra::SubjectRepository(m_db).findById(subjectId, &subject);
    if (!err.isOk())
        return err;

    infra::GenerationTaskRepository tasks(m_db);
    infra::GenerationTaskRepository::TaskRow task;
    err = tasks.find(subjectId, QString::fromLatin1(kStageAll), &task);
    if (!err.isOk())
    {
        qint64 taskId = 0;
        err = tasks.enqueue(subjectId, QString::fromLatin1(kStageAll), optionsToJson(options), &taskId);
        if (!err.isOk())
            return err;
        err = tasks.find(subjectId, QString::fromLatin1(kStageAll), &task);
        if (!err.isOk())
            return err;
    }

    GenerationReport local;
    local.subjectId = subjectId;
    const QString payload = optionsToJson(options);
    tasks.updateState(task.id, GenerationStatus::Generating, 5, QString(), payload);

    // 阶段 1：课程组织
    err = ensureCurriculum(subjectId, options, &local, &local.curriculumBuilt);
    if (!err.isOk())
    {
        tasks.markFailed(task.id, err.message(), reportToJson(local, options));
        if (report) *report = local;
        return err;
    }
    tasks.updateState(task.id, GenerationStatus::Generating, 35, QString(), reportToJson(local, options));

    // 阶段 2：内容生成 + 质量验证
    err = ensureContent(subjectId, options, &local);
    if (!err.isOk())
    {
        tasks.markFailed(task.id, err.message(), reportToJson(local, options));
        if (report) *report = local;
        return err;
    }
    local.stage = QStringLiteral("内容生成");
    tasks.updateState(task.id, GenerationStatus::Generating, 75, QString(), reportToJson(local, options));

    // 没有任何通过质量验证的课时 = 内容不足，诚实标记为可重试，不伪装完整课程。
    // 注意：缓存命中时本轮 processed=0，必须读库确认真实 ready 课时数，避免误判。
    int readyTotal = local.lessonsReady;
    {
        QList<infra::CurriculumRepository::LessonRow> readyLessons;
        (void)infra::CurriculumRepository(m_db).listReadyLessons(subjectId, &readyLessons);
        readyTotal = qMax(readyTotal, readyLessons.size());
    }
    if (readyTotal <= 0)
    {
        const QString reason = QStringLiteral("内容不足：0 个课时通过质量验证（%1）")
                                   .arg(local.notes.join(QStringLiteral("；")));
        tasks.markFailed(task.id, reason, reportToJson(local, options));
        if (report) *report = local;
        return AppError(ErrorCode::OutOfCapacity, reason);
    }
    local.lessonsReady = readyTotal; // 回执反映真实 ready 总数（含缓存命中）

    // 阶段 3：每日计划
    err = ensurePlan(subjectId, options, &local);
    if (!err.isOk())
    {
        // 内容已生成成功，仅计划失败：保留内容，标记可重试（重试会跳过已就绪内容）。
        tasks.markFailed(task.id, err.message(), reportToJson(local, options));
        if (report) *report = local;
        return err;
    }
    local.stage = QStringLiteral("完成");
    tasks.updateState(task.id, GenerationStatus::Completed, 100, QString(), reportToJson(local, options));

    if (report)
        *report = local;
    return AppError::ok();
}

AppError GenerationOrchestrator::statusFor(qint64 subjectId,
                                           infra::GenerationTaskRepository::TaskRow *out) const
{
    infra::GenerationTaskRepository tasks(m_db);
    return tasks.find(subjectId, QString::fromLatin1(kStageAll), out);
}

AppError GenerationOrchestrator::recoverableSubjects(QList<qint64> *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("out 为空"));
    out->clear();
    infra::GenerationTaskRepository tasks(m_db);
    QList<infra::GenerationTaskRepository::TaskRow> rows;
    AppError err = tasks.listByStatus(GenerationStatus::Pending, &rows);
    if (!err.isOk()) return err;
    for (const auto &r : rows) out->append(r.subjectId);
    rows.clear();
    err = tasks.listByStatus(GenerationStatus::Generating, &rows);
    if (!err.isOk()) return err;
    for (const auto &r : rows) out->append(r.subjectId);
    rows.clear();
    err = tasks.listByStatus(GenerationStatus::NeedsRetry, &rows);
    if (!err.isOk()) return err;
    for (const auto &r : rows) if (!out->contains(r.subjectId)) out->append(r.subjectId);
    return AppError::ok();
}

AppError GenerationOrchestrator::hasActive(qint64 subjectId, bool *out) const
{
    infra::GenerationTaskRepository tasks(m_db);
    return tasks.hasActive(subjectId, out);
}

} // namespace application
} // namespace kf
