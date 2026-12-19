#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/Exercise.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/ExerciseRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief E12-G：练习、自测与结果反馈服务（六种题型：single/multiple/judge/blank/short_answer/coding）。
 *
 * 出题纪律：只从课时已落库的真实章节文字派生，不虚构答案——
 *  - 自测（self_check）有「参考答案」→ 简答题（关键词来自参考答案）；
 *  - 概念/原理中的「A 是 B」/「A：B」→ 填空题（挖去术语 A，答案为原文术语）；
 *  - 概念句 + 误区句 → 单选题/多选题（正确项来自概念/原理/目标原文，错误项来自常见误区原文）；
 *  - 常见误区 → 判断题（该说法错误）；
 *  - 示例围栏代码 → 编程题（必需构造来自示例代码本身；结构判定，不实际编译运行）。
 * 内容不足就不出对应题型，不用占位题凑数。
 *
 * 自测默认不显示答案：listForLesson(includeAnswers=false) 不返回 answer_json / 解析 / 错因；
 * 判分 submitAnswer 后才在结果里返回参考答案与针对性重学推荐。
 */
class ExerciseService
{
public:
    explicit ExerciseService(infra::Database &db);

    static QString algorithmVersion();

    /// 从课时章节派生练习（替换旧的自动生成题，保留 user/verified 手工题）。
    domain::AppError generateForLesson(qint64 lessonId,
                                       QList<domain::Exercise> *out = nullptr);

    /// 列出课时题目；includeAnswers=false（默认）时答案/解析/错因全部不下发。
    domain::AppError listForLesson(qint64 lessonId, bool includeAnswers,
                                   QList<domain::Exercise> *out) const;

    /// 判分并给出错因 + 针对性解释 + 推荐重学章节/知识点；不修改数据库（掌握度由 E12-H 闭环消费）。
    domain::AppError submitAnswer(qint64 exerciseId, const QString &responseJson,
                                  domain::ExerciseResult *out) const;

    /// 手工新增题目（source 默认 user；verified 表示已人工核对）。
    domain::AppError createExercise(const domain::Exercise &exercise,
                                    qint64 *outId = nullptr);
    domain::AppError removeExercise(qint64 exerciseId);

    /// 判断某题型响应 JSON 是否格式合法（界面提交前与测试可用）。
    static bool isValidResponse(domain::ExerciseType type, const QString &responseJson);

private:
    domain::AppError resolveWritableLesson(qint64 lessonId,
                                           infra::CurriculumRepository::LessonRow *out) const;

    infra::Database &m_db;
    infra::CurriculumRepository m_curriculum;
    infra::ExerciseRepository m_repo;
};

} // namespace application
} // namespace kf
