#pragma once

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>

#include "Infrastructure/Database.h"

namespace kf
{
namespace testsupport
{

/**
 * @brief 在测试库里插入一个主题行（绕过 Service 校验）。
 *
 * 供只关心"库里得有主题外键锚点"的算法/解析测试复用，避免每个测试文件
 * 重复同一段 INSERT SQL。需要走业务校验的场景请使用 SubjectService。
 */
inline qint64 insertSubjectRaw(const QSqlDatabase &db, const QString &name)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "INSERT INTO subjects (name,keyword,description,status,created_at,updated_at) "
        "VALUES (:name,'','','active',:ts,:ts)"));
    q.bindValue(QStringLiteral(":name"), name);
    q.bindValue(QStringLiteral(":ts"), infra::Database::nowIsoUtc());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

} // namespace testsupport
} // namespace kf
