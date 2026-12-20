#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/LessonProgress.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/LessonProgressRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief E12-F：课时学习进度与计时（真实计时，不接受用户手填分钟数）。
 *
 * 状态机：
 *   (无记录) → Learning（start，记录 started_at）
 *   Learning → Completed（complete，记录 completed_at）
 *   Completed/Verified/Mastered/NeedsReview 由 E12-H 的自测与复习闭环推动；
 *   「学完一遍」不等于「掌握」——complete 只把状态置为 Completed。
 *
 * 计时约束：只有 Learning 状态可累计秒数（accumulateSeconds），负秒数直接拒绝；
 * 真实秒数由界面用本地时钟测量后提交，服务不信任界面传入的「预计分钟数」。
 */
class LessonProgressService
{
public:
    explicit LessonProgressService(infra::Database &db);

    static QString algorithmVersion();

    /// 开始（或继续）学习：无进度则新建 learning 记录；已完成课时保持不变不降级。
    domain::AppError start(qint64 lessonId, domain::LessonProgressRecord *out = nullptr);

    /// 累计真实学习秒数（仅 Learning 状态）；seconds < 0 拒绝。
    domain::AppError accumulateSeconds(qint64 lessonId, int seconds,
                                       domain::LessonProgressRecord *out = nullptr);

    /// 记录最后停留的章节序号（断点续学）。
    domain::AppError setPosition(qint64 lessonId, int position);

    /// E12-R-E（v29）：标记/取消「已完成本节教学模块」（按章节类型键持久化，重启可恢复）。
    /// 尚未开始学习时先建立 learning 记录；completed=false 表示取消完成标记。
    domain::AppError completeSection(qint64 lessonId, const QString &sectionTypeKey,
                                     bool completed = true,
                                     domain::LessonProgressRecord *out = nullptr);

    /// 暂停：先累计秒数再返回记录（状态仍为 learning，下次可继续）。
    domain::AppError pause(qint64 lessonId, int seconds,
                           domain::LessonProgressRecord *out = nullptr);

    /// 完成本课时（Learning → Completed；只表示学完，不等于掌握）。
    domain::AppError complete(qint64 lessonId, domain::LessonProgressRecord *out = nullptr);

    /// 读取进度；无记录时返回默认 Unvisited 记录且不出错。
    domain::AppError progressFor(qint64 lessonId, domain::LessonProgressRecord *out) const;

    /// 主题下全部进度记录。
    domain::AppError listBySubject(qint64 subjectId,
                                   QList<domain::LessonProgressRecord> *out) const;

    /// E12-H 闭环用：写入掌握度分数与状态（状态必须是 verified/mastered/needs_review）。
    domain::AppError setMasteryState(qint64 lessonId, domain::LessonProgressStatus status,
                                     double masteryScore,
                                     domain::LessonProgressRecord *out = nullptr);

    /// E12-H 闭环用：按证据写入完整状态机（不接受 Unvisited；分数 0–100，需已开始学习）。
    domain::AppError applyEvaluation(qint64 lessonId, domain::LessonProgressStatus status,
                                     double masteryScore,
                                     domain::LessonProgressRecord *out = nullptr);

    /// 笔记 / 重点标记。
    domain::AppError addNote(qint64 lessonId, const QString &content, bool isKeyPoint,
                             qint64 sectionId, qint64 knowledgeId, qint64 *outId = nullptr);
    domain::AppError listNotes(qint64 lessonId, QList<domain::LessonNote> *out) const;
    domain::AppError updateNote(qint64 noteId, const QString &content, bool isKeyPoint);
    domain::AppError removeNote(qint64 noteId);

    /// 独立学习会话页一次取齐：课时信息 + 16 项章节 + 进度 + 笔记。
    domain::AppError loadSession(qint64 lessonId, domain::LessonSessionView *out) const;

private:
    /// 读取课时并做归档主题写门禁（写操作统一经此）。
    domain::AppError resolveWritableLesson(qint64 lessonId,
                                           infra::CurriculumRepository::LessonRow *out) const;

    infra::Database &m_db;
    infra::CurriculumRepository m_curriculum;
    infra::LessonProgressRepository m_repo;
};

} // namespace application
} // namespace kf
