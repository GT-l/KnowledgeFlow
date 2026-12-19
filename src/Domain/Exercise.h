#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace kf
{
namespace domain
{

/// E12-G：六种练习/自测题型（lesson_exercises.question_type CHECK 约束）。
enum class ExerciseType
{
    Single = 0, ///< 单选
    Multiple,   ///< 多选
    Judge,      ///< 判断
    Blank,      ///< 填空
    ShortAnswer,///< 简答
    Coding      ///< 编程（结构判定，不实际编译执行）
};

inline QString toString(ExerciseType type)
{
    switch (type)
    {
    case ExerciseType::Single:      return QStringLiteral("single");
    case ExerciseType::Multiple:    return QStringLiteral("multiple");
    case ExerciseType::Judge:       return QStringLiteral("judge");
    case ExerciseType::Blank:       return QStringLiteral("blank");
    case ExerciseType::ShortAnswer: return QStringLiteral("short_answer");
    case ExerciseType::Coding:      return QStringLiteral("coding");
    }
    return QStringLiteral("single");
}

inline ExerciseType exerciseTypeFrom(const QString &text)
{
    if (text == QStringLiteral("multiple"))     return ExerciseType::Multiple;
    if (text == QStringLiteral("judge"))        return ExerciseType::Judge;
    if (text == QStringLiteral("blank"))        return ExerciseType::Blank;
    if (text == QStringLiteral("short_answer")) return ExerciseType::ShortAnswer;
    if (text == QStringLiteral("coding"))       return ExerciseType::Coding;
    return ExerciseType::Single;
}

inline QString exerciseTypeLabel(ExerciseType type)
{
    switch (type)
    {
    case ExerciseType::Single:      return QStringLiteral("单选题");
    case ExerciseType::Multiple:    return QStringLiteral("多选题");
    case ExerciseType::Judge:       return QStringLiteral("判断题");
    case ExerciseType::Blank:       return QStringLiteral("填空题");
    case ExerciseType::ShortAnswer: return QStringLiteral("简答题");
    case ExerciseType::Coding:      return QStringLiteral("编程题");
    }
    return QStringLiteral("题目");
}

/// 六种题型固定清单（测试与界面按此断言/展示）。
inline QList<ExerciseType> allExerciseTypes()
{
    return { ExerciseType::Single, ExerciseType::Multiple, ExerciseType::Judge,
             ExerciseType::Blank, ExerciseType::ShortAnswer, ExerciseType::Coding };
}

/// 一道课时练习/自测题（lesson_exercises 的领域镜像）。
struct Exercise
{
    qint64 id = 0;
    qint64 lessonId = 0;
    qint64 knowledgeId = 0;
    ExerciseType type = ExerciseType::Single;
    QString stem;
    QStringList options;    ///< single/multiple 选项（按 A/B/C/D 顺序）
    QString answerJson;     ///< 答案 JSON（不展示答案时为空串）
    QString explanation;    ///< 解析（不展示答案时为空串）
    QString wrongReason;    ///< 常见错因提示（不展示答案时为空串）
    int difficulty = 2;
    QString source;         ///< generated / user / verified
};

/// 判分结果与针对性反馈。
struct ExerciseResult
{
    qint64 exerciseId = 0;
    qint64 lessonId = 0;
    qint64 knowledgeId = 0;
    ExerciseType type = ExerciseType::Single;
    bool correct = false;
    bool partial = false;
    int score = 0;                 ///< 0–100
    QString wrongReason;           ///< 错因分类（答对为空）
    QString feedback;              ///< 针对性解释 / 缺了什么
    QString correctAnswerText;     ///< 参考答案文本（判分后才返回）
    QString explanation;           ///< 解析
    QStringList recommendedSections; ///< 建议重学的章节类型（中文标签）
    qint64 recommendedLessonId = 0;
    qint64 recommendedKnowledgeId = 0;
};

} // namespace domain
} // namespace kf
