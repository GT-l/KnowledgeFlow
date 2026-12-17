#pragma once

#include <QString>
#include <QStringList>

namespace kf
{
namespace domain
{

/**
 * @brief 一次学习任务的「学习内容」：标题 / 内容 / 示例。
 *
 * 今日任务页与学习计划页共用同一份结构：
 *  - 任务列表只展示标题与预计时间；
 *  - 选中任务后展示本结构（标题、内容、示例），让用户知道「现在到底学什么」。
 *
 * 内容优先取知识点正文/简介；没有正文时用公开资料摘要与来源页面兜底；
 * 都没有时给出明确的学习要点，不伪造具体事实。
 */
struct LearningContent
{
    qint64 knowledgeId = 0;
    QString title;        ///< 标题（知识点名称）
    QString content;      ///< 内容（定义 / 解释 / 资料要点）
    QString example;      ///< 示例（可操作的学习示例）
    QStringList sources;  ///< 来源（《标题》URL），最多 5 条
    QString subjectName;  ///< 所属主题名
    bool fromNodeContent = false; ///< 内容是否来自知识点自身正文/简介（true 时更可信）
};

} // namespace domain
} // namespace kf
