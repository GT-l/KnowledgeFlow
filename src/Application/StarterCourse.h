#pragma once

#include <QHash>
#include "Domain/AppError.h"
#include "Domain/Curriculum.h"

namespace kf::infra { class Database; }

namespace kf::application::StarterCourse
{
bool supports(const QString &topic);
domain::AppError prepare(infra::Database &db, qint64 subjectId);
QHash<domain::SectionType, QString> sections(const QString &content);
}
