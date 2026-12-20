#include "Application/LessonProgressService.h"

#include <QSqlQuery>

#include "Application/SubjectGuard.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::ErrorCode;

namespace
{

QString nowUtc()
{
    return infra::Database::nowIsoUtc();
}

bool isValidMasteryState(domain::LessonProgressStatus status)
{
    return status == domain::LessonProgressStatus::Verified
        || status == domain::LessonProgressStatus::Mastered
        || status == domain::LessonProgressStatus::NeedsReview;
}

} // namespace

LessonProgressService::LessonProgressService(infra::Database &db)
    : m_db(db), m_curriculum(db), m_repo(db)
{
}

QString LessonProgressService::algorithmVersion()
{
    return QStringLiteral("e12f-lesson-progress-v1");
}

AppError LessonProgressService::resolveWritableLesson(
    qint64 lessonId, infra::CurriculumRepository::LessonRow *out) const
{
    if (lessonId <= 0 || !out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lessonId 非法"));
    const AppError err = m_curriculum.findLesson(lessonId, out);
    if (!err.isOk())
        return err;
    return guard::requireWritableSubject(m_db, out->subjectId);
}

AppError LessonProgressService::start(qint64 lessonId, domain::LessonProgressRecord *out)
{
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;

    domain::LessonProgressRecord record;
    const AppError findErr = m_repo.find(lessonId, &record);
    if (!findErr.isOk())
    {
        if (findErr.code() != ErrorCode::NotFound)
            return findErr;
        // 首次学习：新建 learning 记录。
        record.lessonId = lessonId;
        record.subjectId = lesson.subjectId;
        record.status = domain::LessonProgressStatus::Learning;
        record.startedAt = nowUtc();
        const AppError insertErr = m_repo.upsert(record);
        if (!insertErr.isOk())
            return insertErr;
        return progressFor(lessonId, out);
    }

    if (record.status == domain::LessonProgressStatus::Learning)
        return progressFor(lessonId, out);
    if (record.status == domain::LessonProgressStatus::NeedsReview)
    {
        // 被要求重学的课时重新进入学习中（累计时长保留，不清零历史）。
        record.status = domain::LessonProgressStatus::Learning;
        const AppError upErr = m_repo.upsert(record);
        if (!upErr.isOk())
            return upErr;
        return progressFor(lessonId, out);
    }
    // Completed/Verified/Mastered：再次打开不降级，保持已有状态。
    return progressFor(lessonId, out);
}

AppError LessonProgressService::accumulateSeconds(qint64 lessonId, int seconds,
                                                  domain::LessonProgressRecord *out)
{
    if (seconds < 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("学习计时秒数不能为负"));
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;

    domain::LessonProgressRecord record;
    const AppError findErr = m_repo.find(lessonId, &record);
    if (!findErr.isOk())
    {
        if (findErr.code() == ErrorCode::NotFound)
            return AppError(ErrorCode::InvalidArgument,
                            QStringLiteral("学习尚未开始，不能计时：课时 %1").arg(lessonId));
        return findErr;
    }
    if (record.status != domain::LessonProgressStatus::Learning)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("只有「学习中」的课时可以累计计时"));
    record.accumulatedSeconds += seconds;
    const AppError upErr = m_repo.upsert(record);
    if (!upErr.isOk())
        return upErr;
    return progressFor(lessonId, out);
}

AppError LessonProgressService::setPosition(qint64 lessonId, int position)
{
    if (position < 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("章节位置不能为负"));
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;
    domain::LessonProgressRecord record;
    const AppError findErr = m_repo.find(lessonId, &record);
    if (!findErr.isOk())
        return findErr.code() == ErrorCode::NotFound
                   ? AppError(ErrorCode::InvalidArgument,
                              QStringLiteral("学习尚未开始，不能记录章节位置"))
                   : findErr;
    record.lastPosition = position;
    return m_repo.upsert(record);
}

AppError LessonProgressService::completeSection(qint64 lessonId, const QString &sectionTypeKey,
                                                bool completed, domain::LessonProgressRecord *out)
{
    const QString key = sectionTypeKey.trimmed();
    if (key.isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("章节类型键不能为空"));
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;

    domain::LessonProgressRecord record;
    const AppError findErr = m_repo.find(lessonId, &record);
    if (!findErr.isOk())
    {
        if (findErr.code() != ErrorCode::NotFound)
            return findErr;
        // 尚未开始：建立 learning 记录后再记「已完成本节」。
        record.lessonId = lessonId;
        record.subjectId = lesson.subjectId;
        record.status = domain::LessonProgressStatus::Learning;
        record.startedAt = nowUtc();
    }
    if (completed)
    {
        if (!record.completedSections.contains(key))
            record.completedSections.append(key);
    }
    else
    {
        record.completedSections.removeAll(key);
    }
    const AppError upErr = m_repo.upsert(record);
    if (!upErr.isOk())
        return upErr;
    return progressFor(lessonId, out);
}

AppError LessonProgressService::pause(qint64 lessonId, int seconds,
                                      domain::LessonProgressRecord *out)
{
    const AppError acc = accumulateSeconds(lessonId, seconds, out);
    if (!acc.isOk())
        return acc;
    return progressFor(lessonId, out);
}

AppError LessonProgressService::complete(qint64 lessonId, domain::LessonProgressRecord *out)
{
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;
    domain::LessonProgressRecord record;
    const AppError findErr = m_repo.find(lessonId, &record);
    if (!findErr.isOk())
        return findErr.code() == ErrorCode::NotFound
                   ? AppError(ErrorCode::InvalidArgument,
                              QStringLiteral("请先开始学习再完成：课时 %1").arg(lessonId))
                   : findErr;
    if (record.status == domain::LessonProgressStatus::Completed)
        return progressFor(lessonId, out);
    if (record.status != domain::LessonProgressStatus::Learning)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("只有「学习中」的课时可以标记完成"));
    record.status = domain::LessonProgressStatus::Completed;
    record.completedAt = nowUtc();
    const AppError upErr = m_repo.upsert(record);
    if (!upErr.isOk())
        return upErr;
    return progressFor(lessonId, out);
}

AppError LessonProgressService::progressFor(qint64 lessonId,
                                            domain::LessonProgressRecord *out) const
{
    if (lessonId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lessonId 非法"));
    domain::LessonProgressRecord tmp;
    domain::LessonProgressRecord *dst = out ? out : &tmp;
    const AppError err = m_repo.find(lessonId, dst);
    if (err.isOk())
        return err;
    if (err.code() == ErrorCode::NotFound)
    {
        *dst = domain::LessonProgressRecord();
        dst->lessonId = lessonId;
        return AppError::ok();
    }
    return err;
}

AppError LessonProgressService::listBySubject(qint64 subjectId,
                                              QList<domain::LessonProgressRecord> *out) const
{
    return m_repo.listBySubject(subjectId, out);
}

AppError LessonProgressService::setMasteryState(qint64 lessonId,
                                                 domain::LessonProgressStatus status,
                                                 double masteryScore,
                                                 domain::LessonProgressRecord *out)
{
    if (!isValidMasteryState(status))
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("状态只能是 verified/mastered/needs_review"));
    if (masteryScore < 0.0 || masteryScore > 100.0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("掌握度分数必须在 0–100"));
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;
    domain::LessonProgressRecord record;
    const AppError findErr = m_repo.find(lessonId, &record);
    if (!findErr.isOk())
        return findErr;
    record.status = status;
    record.masteryScore = masteryScore;
    if (status == domain::LessonProgressStatus::Mastered && record.completedAt.isEmpty())
        record.completedAt = nowUtc();
    const AppError upErr = m_repo.upsert(record);
    if (!upErr.isOk())
        return upErr;
    return progressFor(lessonId, out);
}

AppError LessonProgressService::applyEvaluation(qint64 lessonId,
                                                 domain::LessonProgressStatus status,
                                                 double masteryScore,
                                                 domain::LessonProgressRecord *out)
{
    if (status == domain::LessonProgressStatus::Unvisited)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("评估结果不能回退为 unvisited"));
    if (masteryScore < 0.0 || masteryScore > 100.0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("掌握度分数必须在 0–100"));
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;
    domain::LessonProgressRecord record;
    const AppError findErr = m_repo.find(lessonId, &record);
    if (!findErr.isOk())
    {
        return findErr.code() == ErrorCode::NotFound
                   ? AppError(ErrorCode::InvalidArgument,
                              QStringLiteral("请先开始学习再写入评估：课时 %1").arg(lessonId))
                   : findErr;
    }
    record.status = status;
    record.masteryScore = masteryScore;
    // 已学完状态补齐完成时间（不重复覆盖已有时间）。
    if (record.completedAt.isEmpty()
        && (status == domain::LessonProgressStatus::Completed
            || status == domain::LessonProgressStatus::Verified
            || status == domain::LessonProgressStatus::Mastered))
        record.completedAt = nowUtc();
    const AppError upErr = m_repo.upsert(record);
    if (!upErr.isOk())
        return upErr;
    return progressFor(lessonId, out);
}

AppError LessonProgressService::addNote(qint64 lessonId, const QString &content, bool isKeyPoint,
                                        qint64 sectionId, qint64 knowledgeId, qint64 *outId)
{
    if (content.trimmed().isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("笔记内容不能为空"));
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;
    domain::LessonNote note;
    note.lessonId = lessonId;
    note.knowledgeId = knowledgeId > 0 ? knowledgeId : 0;
    note.sectionId = sectionId > 0 ? sectionId : 0;
    note.content = content.trimmed();
    note.isKeyPoint = isKeyPoint;
    return m_repo.addNote(note, outId);
}

AppError LessonProgressService::listNotes(qint64 lessonId, QList<domain::LessonNote> *out) const
{
    return m_repo.listNotes(lessonId, out);
}

AppError LessonProgressService::updateNote(qint64 noteId, const QString &content, bool isKeyPoint)
{
    if (noteId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("noteId 非法"));
    if (content.trimmed().isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("笔记内容不能为空"));
    // 归档主题只读：依据笔记所属课时判定。
    domain::LessonNote existing;
    const AppError findErr = m_repo.findNote(noteId, &existing);
    if (!findErr.isOk())
        return findErr;
    infra::CurriculumRepository::LessonRow lesson;
    if (const AppError guardErr = resolveWritableLesson(existing.lessonId, &lesson); !guardErr.isOk())
        return guardErr;
    return m_repo.updateNote(noteId, content.trimmed(), isKeyPoint);
}

AppError LessonProgressService::removeNote(qint64 noteId)
{
    if (noteId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("noteId 非法"));
    domain::LessonNote existing;
    const AppError findErr = m_repo.findNote(noteId, &existing);
    if (!findErr.isOk())
        return findErr;
    infra::CurriculumRepository::LessonRow lesson;
    if (const AppError guardErr = resolveWritableLesson(existing.lessonId, &lesson); !guardErr.isOk())
        return guardErr;
    return m_repo.removeNote(noteId);
}

AppError LessonProgressService::loadSession(qint64 lessonId,
                                            domain::LessonSessionView *out) const
{
    if (!out || lessonId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lessonId 非法"));
    infra::CurriculumRepository::LessonRow lesson;
    const AppError findErr = m_curriculum.findLesson(lessonId, &lesson);
    if (!findErr.isOk())
        return findErr;

    domain::LessonSessionView view;
    view.lessonId = lesson.id;
    view.subjectId = lesson.subjectId;
    view.title = lesson.title;
    view.goals = lesson.goals;
    view.estimatedMinutes = lesson.estimatedMinutes;
    view.difficulty = lesson.difficulty;
    view.lessonStatus = lesson.status;

    // E12-R-E：顶部栏需要展示所属课程模块（真实模块名，不显示占位）。
    if (lesson.moduleId > 0)
    {
        const QSqlDatabase sqlDb = m_db.acquireForCurrentThread();
        if (sqlDb.isValid())
        {
            QSqlQuery mq(sqlDb);
            mq.prepare(QStringLiteral("SELECT title FROM curriculum_modules WHERE id=?"));
            mq.addBindValue(lesson.moduleId);
            if (mq.exec() && mq.next())
                view.moduleTitle = mq.value(0).toString().trimmed();
        }
    }

    QList<infra::CurriculumRepository::SectionRow> rows;
    const AppError secErr = m_curriculum.listSections(lessonId, &rows);
    if (!secErr.isOk())
        return secErr;
    for (const auto &row : rows)
    {
        domain::LessonSectionView s;
        s.id = row.id;
        s.type = row.type;
        s.content = row.content;
        s.domainTemplate = row.domainTemplate;
        s.evidenceJson = row.evidenceJson;
        view.sections.append(s);
    }
    if (const AppError pErr = progressFor(lessonId, &view.progress); !pErr.isOk())
        return pErr;
    if (const AppError nErr = listNotes(lessonId, &view.notes); !nErr.isOk())
        return nErr;
    *out = view;
    return AppError::ok();
}

} // namespace application
} // namespace kf
