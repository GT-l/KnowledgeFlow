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
        int orderIndex = 0;
        QString domainTemplate;
        QString evidenceJson;
        QString origin;
    };

    struct JobRow
    {
        qint64 id = 0;
        qint64 subjectId = 0;
        QString stage;
        QString status;
        int retryCount = 0;
        int tokenUsed = 0;
        QString payloadJson;
        QString errorMessage;
    };

    /// 保存大纲（模块/课时/知识点映射）；已由用户修改的课时不覆盖。
    domain::AppError saveOutline(qint64 subjectId,
                                 const QList<domain::ModuleDraft> &modules,
                                 const QString &algorithmVersion,
                                 QList<qint64> *outLessonIds = nullptr);

    /// E12-C：用知识树+DAG 规划的模块重建课程。事务内先删旧课程（级联清课时/章节/映射），
    /// 再按入参列表顺序写入（order_index 由列表顺序派生，即 DAG 拓扑序）。
    /// 若存在 user_modified=1 的课时则拒绝重建并返回 Conflict，绝不覆盖用户修改。
    domain::AppError rebuildFromKnowledge(qint64 subjectId,
                                          const QList<domain::ModuleDraft> &modules,
                                          const QString &algorithmVersion,
                                          QList<qint64> *outLessonIds = nullptr);

    domain::AppError listLessons(qint64 subjectId, QList<LessonRow> *out) const;
    /// 按主键读取单个课时（E12-D 内容生成按课时 id 处理）。
    domain::AppError findLesson(qint64 lessonId, LessonRow *out) const;
    /// 只返回 ready 课时——E12-E 排课的唯一入口。
    /// 直接从知识点进入其已就绪的课时，未生成时返回 NotFound。
    domain::AppError readyLessonForKnowledge(qint64 subjectId, qint64 knowledgeId, qint64 *out) const;
    domain::AppError listReadyLessons(qint64 subjectId, QList<LessonRow> *out) const;
    domain::AppError listSections(qint64 lessonId, QList<SectionRow> *out) const;
    /// 课时映射的知识点 id（primary 优先，按 sort_order）；E12-D 内容生成唯一知识点来源。
    domain::AppError listLessonKnowledgeIds(qint64 lessonId, QList<qint64> *out) const;
    domain::AppError saveSections(qint64 lessonId, const QList<domain::SectionDraft> &sections,
                                  const QString &origin,
                                  const QString &domainTemplate = QStringLiteral("generic"));
    domain::AppError setLessonStatus(qint64 lessonId, domain::LessonStatus status);
    domain::AppError setLessonOrigin(qint64 lessonId, const QString &origin);
    /// E12-R-D：按实际生成内容体量更新课时预计学习分钟数（不覆盖用户修改过的课时）。
    domain::AppError updateLessonEstimate(qint64 lessonId, int estimatedMinutes);

    domain::AppError createJob(qint64 subjectId, const QString &stage,
                               const QJsonObject &payload, qint64 *outId);
    domain::AppError updateJob(qint64 jobId, const QString &status, int retryCount,
                               int tokenUsed, const QString &errorMessage);
    domain::AppError listJobs(qint64 subjectId, const QString &stage, QList<JobRow> *out) const;
    domain::AppError totalTokensUsed(qint64 subjectId, int *out) const;

    /// 导出真实库内容供评分脚本使用（不手写假数据）。
    domain::AppError exportForEvaluation(qint64 subjectId, const QString &topic,
                                         QJsonObject *out) const;

private:
    /// 在已开启事务的 db 上写入大纲（saveOutline 与 rebuildFromKnowledge 共用）。
    domain::AppError insertOutline(QSqlDatabase &db, qint64 subjectId,
                                   const QList<domain::ModuleDraft> &modules,
                                   const QString &algorithmVersion,
                                   QList<qint64> *outLessonIds);

    Database &m_db;
};

} // namespace infra
} // namespace kf
