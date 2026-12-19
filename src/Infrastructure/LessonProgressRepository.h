#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/LessonProgress.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/// E12-F：lesson_progress / lesson_notes 仓储（只做持久化，不做状态机判断）。
class LessonProgressRepository
{
public:
    explicit LessonProgressRepository(Database &db);

    /// 按课时读取进度；不存在返回 NotFound。
    domain::AppError find(qint64 lessonId, domain::LessonProgressRecord *out) const;
    /// 主题下全部有进度记录的课时。
    domain::AppError listBySubject(qint64 subjectId,
                                   QList<domain::LessonProgressRecord> *out) const;
    /// 插入或按 lesson_id 更新（不新建重复行）。
    domain::AppError upsert(const domain::LessonProgressRecord &record);

    domain::AppError addNote(const domain::LessonNote &note, qint64 *outId);
    domain::AppError listNotes(qint64 lessonId, QList<domain::LessonNote> *out) const;
    domain::AppError findNote(qint64 noteId, domain::LessonNote *out) const;
    domain::AppError updateNote(qint64 noteId, const QString &content, bool isKeyPoint);
    domain::AppError removeNote(qint64 noteId);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
