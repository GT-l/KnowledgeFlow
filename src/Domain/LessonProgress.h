#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "Domain/Curriculum.h"

namespace kf
{
namespace domain
{

/// 课时学习进度状态（E12-F）：完成 ≠ 掌握，掌握必须经过自测/复习验证。
enum class LessonProgressStatus
{
    Unvisited = 0, ///< 未访问（无进度行时的默认值）
    Learning,      ///< 学习中（已开始、正在计时）
    Completed,     ///< 学完一遍（仅表示读完了，不等于掌握）
    Verified,      ///< 通过自测验证
    Mastered,      ///< 已掌握（经复习/自测确认）
    NeedsReview    ///< 需要重学（自测/复习暴露问题）
};

inline QString toString(LessonProgressStatus status)
{
    switch (status)
    {
    case LessonProgressStatus::Unvisited:   return QStringLiteral("unvisited");
    case LessonProgressStatus::Learning:    return QStringLiteral("learning");
    case LessonProgressStatus::Completed:   return QStringLiteral("completed");
    case LessonProgressStatus::Verified:    return QStringLiteral("verified");
    case LessonProgressStatus::Mastered:    return QStringLiteral("mastered");
    case LessonProgressStatus::NeedsReview: return QStringLiteral("needs_review");
    }
    return QStringLiteral("unvisited");
}

inline LessonProgressStatus lessonProgressStatusFrom(const QString &text)
{
    if (text == QStringLiteral("learning"))     return LessonProgressStatus::Learning;
    if (text == QStringLiteral("completed"))    return LessonProgressStatus::Completed;
    if (text == QStringLiteral("verified"))     return LessonProgressStatus::Verified;
    if (text == QStringLiteral("mastered"))     return LessonProgressStatus::Mastered;
    if (text == QStringLiteral("needs_review")) return LessonProgressStatus::NeedsReview;
    return LessonProgressStatus::Unvisited;
}

/// 课时进度记录（lesson_progress 的领域镜像）。
struct LessonProgressRecord
{
    qint64 id = 0;
    qint64 lessonId = 0;
    qint64 subjectId = 0;
    LessonProgressStatus status = LessonProgressStatus::Unvisited;
    QString startedAt;
    QString completedAt;
    int lastPosition = 0;        ///< 最后停留的章节序号（断点续学）
    int accumulatedSeconds = 0;  ///< 真实累计计时秒数（不可手填）
    double masteryScore = 0.0;
    /// E12-R-E（v29）：已完成的教学章节/模块（按章节类型键存，重生成内容后仍可恢复）。
    QStringList completedSections;
};

/// 课时笔记 / 重点标记（lesson_notes 的领域镜像）。
struct LessonNote
{
    qint64 id = 0;
    qint64 lessonId = 0;
    qint64 knowledgeId = 0;
    qint64 sectionId = 0;
    QString content;
    bool isKeyPoint = false;
    QString createdAt;
    QString updatedAt;
};

/// 会话页展示用的章节快照（只读）。
struct LessonSectionView
{
    qint64 id = 0;
    SectionType type = SectionType::Objective;
    QString content;
    QString domainTemplate;
    QString evidenceJson;
};

/// 一个课时的完整学习会话数据（课程信息 + 章节 + 进度 + 笔记）。
struct LessonSessionView
{
    qint64 lessonId = 0;
    qint64 subjectId = 0;
    QString title;
    QString moduleTitle;         ///< E12-R-E：所属课程模块（顶部栏显示当前课程与模块）
    QStringList goals;
    int estimatedMinutes = 15;
    int difficulty = 1;
    LessonStatus lessonStatus = LessonStatus::Draft;
    QList<LessonSectionView> sections;
    LessonProgressRecord progress;
    QList<LessonNote> notes;
};

} // namespace domain
} // namespace kf
