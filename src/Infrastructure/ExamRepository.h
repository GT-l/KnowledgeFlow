#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Exam.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/// C05 限时考试仓储（schema v19 `exams`）。考试结果是一次快照，交卷后不改历史。
class ExamRepository
{
public:
    explicit ExamRepository(Database &db);

    AppError insert(const domain::Exam &exam, qint64 *outId);
    AppError find(qint64 examId, domain::Exam *out);
    AppError findBySession(const QString &sessionId, domain::Exam *out);
    AppError listBySubject(qint64 subjectId, int limit, QList<domain::ExamSummary> *out);
    /// 交卷/超时：只更新状态、成绩与用时；已结束的考试不可再改（返回 AlreadyExists）。
    AppError finish(qint64 examId, domain::ExamStatus status, int score, int correctCount,
                    int answeredCount, int totalSeconds, const QString *endedAt = nullptr);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
