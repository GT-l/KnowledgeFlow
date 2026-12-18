#pragma once

#include <QFrame>

#include "Domain/LearningContent.h"

class QLabel;
class QScrollArea;
class QVBoxLayout;

namespace kf
{
namespace presentation
{

/**
 * @brief 学习内容面板：统一以「标题 / 内容 / 示例」三段呈现一个知识点的学习材料。
 *
 * 今日任务页与学习计划页共用，保证用户在任何入口选中任务后都能立刻看到「学什么」。
 * 标题为知识点名；内容为定义/解释/公开资料要点；示例为具体可操作的例子。
 */
class LearningContentPanel : public QFrame
{
    Q_OBJECT

public:
    explicit LearningContentPanel(QWidget *parent = nullptr);

    /// 展示一份学习内容；空内容自动退回空状态提示。
    void setContent(const domain::LearningContent &content);
    /// 展示「正在生成微课」的进度态（标题 + 说明），生成完成后由调用方切回 setContent。
    void showGenerating(const QString &title, const QString &message);
    /// 无任务/无知识点时显示明确提示（不伪装成有内容）。
    void showEmpty(const QString &message);
    /// 当前展示的标题（测试/调用方核对用）。
    QString titleText() const;
    QString bodyText() const;
    QString exampleText() const;

private:
    QLabel *m_titleLabel = nullptr;
    QLabel *m_bodyLabel = nullptr;
    QLabel *m_exampleLabel = nullptr;
    QLabel *m_sourcesLabel = nullptr;
    QLabel *m_emptyLabel = nullptr;
    QWidget *m_bodyContainer = nullptr;
    QScrollArea *m_scroll = nullptr;
};

} // namespace presentation
} // namespace kf
