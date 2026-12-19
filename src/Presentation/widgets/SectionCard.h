#pragma once

#include <QFrame>
#include <QList>
#include <QString>

#include "Domain/Curriculum.h"

class QCheckBox;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace kf
{
namespace presentation
{

/**
 * @brief E12-F 教学章节卡片：按 16 项章节类型渲染不同的学习组件。
 *
 *  - 概念卡（concept）/ 目标 / 原理 / 误区等：正文卡片；
 *  - 代码区（example / example_walkthrough 中的 ``` 围栏代码块）：等宽只读代码区 + 复制按钮；
 *  - 公式区（formula）：等宽居中公式块；
 *  - 步骤（steps）：有序步骤列表；
 *  - 对比表（comparison）：把「A | B」行渲染为表格；
 *  - 自测卡（self_check）：默认只显示题目，「参考答案」收起，点击后才展开。
 *
 * 卡片不解析业务数据，只负责把章节内容呈现清楚；内容为空时显示明确提示。
 */
class SectionCard : public QFrame
{
    Q_OBJECT

public:
    explicit SectionCard(QWidget *parent = nullptr);

    void setSection(domain::SectionType type, const QString &content);

    domain::SectionType sectionType() const { return m_type; }
    QString plainContent() const { return m_content; }
    bool isSelfCheckAnswerHidden() const;
    void revealSelfCheckAnswer();

    /// 测试/复制用：卡片内渲染出的代码块原始文本。
    QStringList codeBlocks() const { return m_codeBlocks; }

private:
    void rebuild();
    QWidget *buildCodeWidget(const QString &code);
    QWidget *buildFormulaWidget(const QString &text);
    QWidget *buildStepsWidget(const QString &text);
    QWidget *buildComparisonWidget(const QString &text);
    QWidget *buildSelfCheckWidget(const QString &text);
    QWidget *buildRichTextWidget(const QString &markdown);

    domain::SectionType m_type = domain::SectionType::Objective;
    QString m_content;
    QStringList m_codeBlocks;
    QLabel *m_badge = nullptr;
    QVBoxLayout *m_body = nullptr;
    QWidget *m_selfCheckAnswer = nullptr;
    QPushButton *m_revealButton = nullptr;
};

} // namespace presentation
} // namespace kf
