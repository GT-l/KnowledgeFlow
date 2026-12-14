#pragma once

#include "Domain/AppError.h"
#include "Domain/Question.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/QuestionRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief A11 题库与随堂测试用例编排。
 */
class QuizService
{
public:
    explicit QuizService(infra::Database &db);

    // ---- 题库管理 ----
    /// 新建题目：审核状态空 → draft；非法词表值 → InvalidArgument；
    /// 只有显式传入 verified 才允许（不会自动升级为已审核）。
    domain::AppError createQuestion(const domain::Question &q, qint64 *outId);
    domain::AppError findQuestion(qint64 id, domain::Question *out);
    domain::AppError updateQuestion(qint64 id, const domain::Question &q);
    domain::AppError deleteQuestion(qint64 id);
    domain::AppError listBySubject(qint64 subjectId, QList<domain::Question> *out);

    // ---- 组卷 ----
    /// FIX-04 F-21：确定性组卷——verified 题目按 id 取池后用 seed 洗牌。
    /// 同一 seed + 同一题库 → 同一试卷；sessionId 编码 seed 便于复现（见会话记录）。
    /// seed 缺省 0（固定），保证默认行为可复现。
    domain::AppError composeQuiz(qint64 subjectId, int questionCount,
                                 QString *outSessionId,
                                 QList<domain::Question> *outQuestions,
                                 int seed = 0);

    // ---- 答题 ----
    /// 提交一题答案（内部评分：对比 answerData JSON）。
    domain::AppError submitAnswer(const QString &sessionId, qint64 questionId,
                                   const QString &userAnswer,
                                   int durationSeconds,
                                   domain::QuestionRecord *outRecord);

    /// 获取 session 完整答题情况。
    domain::AppError getSession(const QString &sessionId,
                                 domain::QuizSession *out);

private:
    /// C00：仅用于归档主题只读门禁（见 SubjectGuard.h）。
    infra::Database &m_db;
    /// 按 answerData 的 JSON 契约评分（契约见 Domain/Question.h）。
    /// 解析失败 → ParseError；用户作答格式非法 → InvalidArgument；
    /// 任何数据/输入异常都必须返回错误，**不得**退化成「判错」。
    domain::AppError checkAnswer(const domain::Question &q, const QString &userAnswer,
                                  bool *outCorrect);

    infra::QuestionRepository m_repo;
};

} // namespace application
} // namespace kf
