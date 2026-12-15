#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Exam.h"
#include "Domain/QuizComposition.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/ExamRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief C05 限时考试编排（组卷复用 B09，判分复用 A11）。
 *
 * 口径：
 *  - 开考：先按 B09 组卷（题库不足如实报告缺口，不伪造题目），再落一条 exam；
 *  - 答题：由用户逐题调用 QuizService::submitAnswer（本服务不重复实现判分）；
 *  - 交卷/超时：从 question_records 聚合成绩（只算真实作答），
 *    得分 = 正确数 / 实际题量 × 100，未作答算错；超时按 expired 状态记；
 *  - 终态不可改：已交卷/超时再提交返回 AlreadyExists；
 *  - 成绩分析按难度/知识点分桶，样本不足明说，不报虚假精度。
 */
class ExamService
{
public:
    explicit ExamService(infra::Database &db);

    /// 开考：组卷 + 落考试记录。题库不足时 paper 带 shortfall，但考试照常开始（题量=实际）。
    domain::AppError start(const domain::ExamOptions &options,
                           domain::Exam *out, QString *outShortfall = nullptr);

    /// 交卷（status=submitted）。按 session 的答题流水算成绩并落库。
    domain::AppError submit(qint64 examId, domain::ExamResult *out);

    /// 超时（status=expired）。未作答的题目按错计，仍给成绩快照。
    domain::AppError expire(qint64 examId, domain::ExamResult *out);

    /// 读取单场考试（含开始时间/时限/试卷 session，供界面恢复未结束考试）。
    domain::AppError find(qint64 examId, domain::Exam *out);

    /// 读取该场考试对应的试卷（按原卷顺序取题；已删除的题跳过并在 explanation 标注）。
    domain::AppError paper(qint64 examId, domain::ComposedPaper *out);

    domain::AppError result(qint64 examId, domain::ExamResult *out);
    domain::AppError history(qint64 subjectId, int limit, QList<domain::ExamSummary> *out);
    domain::AppError analytics(qint64 subjectId, domain::ExamAnalytics *out);

private:
    domain::AppError finishExam(qint64 examId, domain::ExamStatus status,
                                domain::ExamResult *out);
    domain::AppError buildResult(const domain::Exam &exam, domain::ExamResult *out);

    infra::Database &m_db;
    infra::ExamRepository m_exams;
};

} // namespace application
} // namespace kf
