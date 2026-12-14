#pragma once

#include "Domain/AppError.h"
#include "Domain/QuizComposition.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/QuizPaperRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief B09 组卷用例编排（专项 / 章节 / 综合 / 错题强化）。
 *
 * 业务规则在这里收口，不散落到 SQL 或界面：
 *  - 未审核题目默认不进卷（练习模式可显式开启）；
 *  - 章节模式必须指定子树根（缺省视为参数错误，而不是悄悄当整主题）；
 *  - 题量/难度区间/覆盖率目标在业务层校验，非法输入返回 InvalidArgument；
 *  - 组卷结果**必须留痕**（quiz_papers），答题记录靠 session_id 关联回试卷。
 */
class QuizCompositionService
{
public:
    explicit QuizCompositionService(infra::Database &db);

    /// 组卷预览：不改数据库（界面「先看卷子再决定」）。
    domain::AppError preview(const domain::QuizCompositionOptions &options,
                             domain::ComposedPaper *out);

    /// 组卷并落库；out->id / out->sessionId 可直接用于答题与回看。
    domain::AppError compose(const domain::QuizCompositionOptions &options,
                             domain::ComposedPaper *out);

    domain::AppError findPaper(const QString &sessionId, domain::ComposedPaper *out);
    domain::AppError history(qint64 subjectId, int limit, QList<domain::PaperSummary> *out);

private:
    /// 参数校验 + 取池 + 组卷（不落库）。
    domain::AppError build(const domain::QuizCompositionOptions &options,
                           domain::ComposedPaper *out);
    static domain::AppError validate(const domain::QuizCompositionOptions &options);

    infra::QuizPaperRepository m_papers;
};

} // namespace application
} // namespace kf
