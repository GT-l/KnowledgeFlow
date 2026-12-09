#pragma once

#include <QString>
#include <QtGlobal>

namespace kf
{
namespace domain
{

/// 主题状态（PRD §5：创建、编辑、暂停、归档、删除；删除为物理删除，见 SubjectRepository）。
enum class SubjectStatus
{
    Active,
    Paused,
    Archived
};

inline QString subjectStatusToString(SubjectStatus s)
{
    switch (s)
    {
    case SubjectStatus::Active:   return QStringLiteral("active");
    case SubjectStatus::Paused:   return QStringLiteral("paused");
    case SubjectStatus::Archived: return QStringLiteral("archived");
    }
    return QStringLiteral("active");
}

inline SubjectStatus subjectStatusFromString(const QString &s, bool *ok = nullptr)
{
    if (ok) *ok = true;
    if (s == QLatin1String("active"))   return SubjectStatus::Active;
    if (s == QLatin1String("paused"))   return SubjectStatus::Paused;
    if (s == QLatin1String("archived")) return SubjectStatus::Archived;
    if (ok) *ok = false;
    return SubjectStatus::Active;
}

/// 学习主题实体（ARCHITECTURE §6 subjects 表对应）。
/// createdAt/updatedAt 为 ISO 8601 UTC 文本，由仓储层维护，调用方只读。
struct Subject
{
    qint64 id = 0;
    QString name;
    QString keyword;
    QString description;
    SubjectStatus status = SubjectStatus::Active;
    QString createdAt;
    QString updatedAt;
};

} // namespace domain
} // namespace kf
