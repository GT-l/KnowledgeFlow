#pragma once

#include <QList>
#include <QString>
#include <QJsonObject>

#include "Domain/AppError.h"
#include "Domain/Curriculum.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/// v23 课程层仓储：只负责持久化，不含教学/审查业务判断。
class CurriculumRepository
{
public:
    explicit CurriculumRepository(Database &db);

    struct LessonRow
    {
        qint64 id = 0;
        qint64 moduleId = 0;
        qint64 subjectId = 0;
        QString title;
        int orderIndex = 0;
        int estimatedMinutes = 15;
        int difficulty = 1;
        domain::LessonStatus status = domain::LessonStatus::Draft;
        QString contentOrigin;
        bool userModified = false;
        QStringList prerequisiteTitles;
        QStringList goals;
    };

    struct SectionRow
    {
        qint64 id = 0;
        qint64 lessonId = 0;
        domain::SectionType type = domain::SectionType::Objective;
        QString content;
        QString evidenceJson;
        QString origin;
    };

    /// 保存大纲（模块/课时/知识点映射）；已由用户修改的课时不覆盖。
    domain::AppError saveOutline(qint64 subjectId,
                                 const QList<domain::ModuleDraft> &modules,
                                 const QString &algorithmVersion,
                                 QList<qint64> *outLessonIds = nullptr);

    domain::AppError listLessons(qint64 subjectId, QList<LessonRow> *out) const;
    /// 只返回 ready 课时——E12-E 排课的唯一入口。
    domain::AppError listReadyLessons(qint64 subjectId, QList<LessonRow> *out) const;
    domain::AppError listSections(qint64 lessonId, QList<SectionRow> *out) const;
    domain::AppError saveSections(qint64 lessonId, const QList<domain::SectionDraft> &sections,
                                  const QString &origin);
    domain::AppError setLessonStatus(qint64 lessonId, domain::LessonStatus status);
    domain::AppError setLessonOrigin(qint64 lessonId, const QString &origin);

    domain::AppError createJob(qint64 subjectId, const QString &stage,
                               const QJsonObject &payload, qint64 *outId);
    domain::AppError updateJob(qint64 jobId, const QString &status, int retryCount,
                               int tokenUsed, const QString &errorMessage);
    domain::AppError totalTokensUsed(qint64 subjectId, int *out) const;

    /// 导出真实库内容供评分脚本使用（不手写假数据）。
    domain::AppError exportForEvaluation(qint64 subjectId, const QString &topic,
                                         QJsonObject *out) const;

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
