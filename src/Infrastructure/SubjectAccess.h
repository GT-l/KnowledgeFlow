#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/CrossSubject.h"
#include "Domain/Subject.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::ErrorCode;

/**
 * @brief C00 主题访问与跨主题引用仓储。
 *
 * 两部分：
 *  - 访问解析：把「知识点 / 计划 / 任务 / 题目」反查回所属主题，供 Application
 *    层的写入门禁判断「这个主题是否已归档」——SQL 只在本层出现；
 *  - 跨主题引用：`cross_subject_refs` 的读写（引用必须显式记录理由）。
 */
class SubjectAccess
{
public:
    explicit SubjectAccess(Database &db);

    // ---- 访问解析（全部 NotFound 语义：对象不存在就报不存在，不猜） ----
    AppError status(qint64 subjectId, domain::SubjectStatus *out);
    AppError subjectIdOfKnowledge(qint64 knowledgeId, qint64 *out);
    AppError subjectIdOfPlan(qint64 planId, qint64 *out);
    AppError subjectIdOfTask(qint64 taskId, qint64 *out);
    AppError subjectIdOfQuestion(qint64 questionId, qint64 *out);
    AppError subjectIdOfDuplicate(qint64 candidateId, qint64 *out);
    AppError subjectIdOfRelation(qint64 relationId, qint64 *out);
    AppError subjectIdOfSuggestion(qint64 suggestionId, qint64 *out);

    // ---- 跨主题引用 ----
    AppError insertRef(const domain::CrossSubjectRef &ref, qint64 *outId);
    AppError findRef(qint64 id, domain::CrossSubjectRef *out);
    AppError listRefs(qint64 subjectId, QList<domain::CrossSubjectRef> *out);
    AppError setRefStatus(qint64 id, domain::CrossRefStatus status);
    AppError countRefs(qint64 subjectId, int *out);

    // ---- 简单键值设置（当前主题 / 引用开关） ----
    AppError setting(const QString &key, QString *out);
    AppError setSetting(const QString &key, const QString &value);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
