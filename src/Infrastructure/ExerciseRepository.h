#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Exercise.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/// E12-G：lesson_exercises 仓储（只做持久化与 JSON 映射）。
class ExerciseRepository
{
public:
    explicit ExerciseRepository(Database &db);

    domain::AppError insert(const domain::Exercise &exercise, qint64 *outId = nullptr);
    domain::AppError find(qint64 exerciseId, domain::Exercise *out) const;
    domain::AppError listForLesson(qint64 lessonId, QList<domain::Exercise> *out) const;
    /// 清除某课时的自动生成题（保留 user/verified 手工题）。
    domain::AppError removeGeneratedForLesson(qint64 lessonId);
    domain::AppError remove(qint64 exerciseId);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
