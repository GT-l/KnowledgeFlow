#pragma once

#include <QString>
#include <QStringList>

namespace kf
{
namespace domain
{

/// E12-R-B：课程内容生产编排任务的五态状态机。
/// 与课时级 LessonStatus（draft/generating/ready/failed）分离：
/// 这里是主题级"整条生产链"的状态，供 UI 显示真实进度、失败原因与重试入口。
enum class GenerationStatus
{
    Pending,     ///< 已入队，尚未开始
    Generating,  ///< 正在生成（课程组织/内容/计划中的某阶段）
    Completed,   ///< 全链路完成且有 ready 课时
    Failed,      ///< 生成失败且重试已耗尽（或不可重试）
    NeedsRetry   ///< 生成失败但可重试（UI 显示重试入口）
};

inline QString toString(GenerationStatus status)
{
    switch (status)
    {
    case GenerationStatus::Pending:    return QStringLiteral("pending");
    case GenerationStatus::Generating: return QStringLiteral("generating");
    case GenerationStatus::Completed:  return QStringLiteral("completed");
    case GenerationStatus::Failed:     return QStringLiteral("failed");
    case GenerationStatus::NeedsRetry: return QStringLiteral("needs_retry");
    }
    return QStringLiteral("pending");
}

inline GenerationStatus generationStatusFrom(const QString &text)
{
    if (text == QStringLiteral("generating")) return GenerationStatus::Generating;
    if (text == QStringLiteral("completed"))  return GenerationStatus::Completed;
    if (text == QStringLiteral("failed"))     return GenerationStatus::Failed;
    if (text == QStringLiteral("needs_retry")) return GenerationStatus::NeedsRetry;
    return GenerationStatus::Pending;
}

inline QString generationStatusLabel(GenerationStatus status)
{
    switch (status)
    {
    case GenerationStatus::Pending:    return QStringLiteral("等待生成");
    case GenerationStatus::Generating: return QStringLiteral("内容生成中");
    case GenerationStatus::Completed:  return QStringLiteral("已就绪");
    case GenerationStatus::Failed:     return QStringLiteral("生成失败");
    case GenerationStatus::NeedsRetry: return QStringLiteral("生成失败，可重试");
    }
    return QStringLiteral("等待生成");
}

/// 编排器一次运行的选项（对应 UI：主题 + 每日时长 + 周期）。
struct GenerationOptions
{
    int dailyMinutes = 45;   ///< 每日学习分钟预算（内容预生成 + 排课）
    int days = 7;            ///< 计划天数（1–30）
    bool allowLlm = true;    ///< LLM 可用时是否增强（失败自动回落）
    bool force = false;      ///< 强制重生成（忽略缓存）
};

/// 编排器一次运行的报告（写入 payload_json，供 UI/测试断言真实链路）。
struct GenerationReport
{
    qint64 subjectId = 0;
    bool curriculumBuilt = false;      ///< 是否新建/重建了课程结构
    int moduleCount = 0;
    int lessonCount = 0;
    int lessonTotal = 0;               ///< 主题下课时总数（内容生成阶段回执）
    int sectionsWritten = 0;
    int lessonsReady = 0;
    int lessonsDraft = 0;
    int planId = 0;                    ///< 生成的每日计划 id（0=未生成）
    int taskCount = 0;                 ///< 计划任务数
    bool usedCurriculum = false;       ///< 排课是否走课时级课程路径
    bool llmUsed = false;
    QString domainTemplate;
    QStringList notes;
    QString stage;                     ///< 最后完成的阶段名
};

} // namespace domain
} // namespace kf
