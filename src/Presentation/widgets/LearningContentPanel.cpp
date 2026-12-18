#include "Presentation/widgets/LearningContentPanel.h"

#include <QLabel>
#include <QScrollArea>
#include <QVBoxLayout>

namespace kf
{
namespace presentation
{

namespace
{

QLabel *makeCaption(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("contentCaption"));
    return label;
}

QLabel *makeBodyLabel(QWidget *parent, const QString &objectName)
{
    auto *label = new QLabel(parent);
    label->setObjectName(objectName);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    return label;
}

} // namespace

LearningContentPanel::LearningContentPanel(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("learningContentCard"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(20, 16, 20, 16);
    outer->setSpacing(8);

    auto *headerRow = new QHBoxLayout();
    headerRow->setSpacing(8);
    auto *header = new QLabel(QStringLiteral("当前学习内容"), this);
    header->setObjectName(QStringLiteral("sectionTitle"));
    headerRow->addWidget(header);
    auto *headerHint = new QLabel(QStringLiteral("标题 · 内容 · 示例"), this);
    headerHint->setObjectName(QStringLiteral("hint"));
    headerRow->addWidget(headerHint);
    headerRow->addStretch(1);
    outer->addLayout(headerRow);

    m_emptyLabel = new QLabel(QStringLiteral("选择一个任务后，这里会显示要学的内容。"), this);
    m_emptyLabel->setObjectName(QStringLiteral("learningContentEmpty"));
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_emptyLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    outer->addWidget(m_emptyLabel, 1);

    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("learningContentScroll"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);

    m_bodyContainer = new QWidget(m_scroll);
    m_bodyContainer->setObjectName(QStringLiteral("learningContentBodyContainer"));
    auto *bodyLay = new QVBoxLayout(m_bodyContainer);
    bodyLay->setContentsMargins(0, 0, 8, 0);
    bodyLay->setSpacing(6);

    bodyLay->addWidget(makeCaption(QStringLiteral("标题"), m_bodyContainer));
    m_titleLabel = makeBodyLabel(m_bodyContainer, QStringLiteral("learningContentTitle"));
    m_titleLabel->setTextFormat(Qt::PlainText);
    bodyLay->addWidget(m_titleLabel);
    bodyLay->addSpacing(6);

    bodyLay->addWidget(makeCaption(QStringLiteral("内容"), m_bodyContainer));
    m_bodyLabel = makeBodyLabel(m_bodyContainer, QStringLiteral("learningContentBody"));
    bodyLay->addWidget(m_bodyLabel);
    bodyLay->addSpacing(6);

    bodyLay->addWidget(makeCaption(QStringLiteral("示例"), m_bodyContainer));
    auto *exampleBox = new QFrame(m_bodyContainer);
    exampleBox->setObjectName(QStringLiteral("exampleBox"));
    auto *exampleLay = new QVBoxLayout(exampleBox);
    exampleLay->setContentsMargins(12, 10, 12, 10);
    m_exampleLabel = makeBodyLabel(exampleBox, QStringLiteral("learningContentExample"));
    exampleLay->addWidget(m_exampleLabel);
    bodyLay->addWidget(exampleBox);
    bodyLay->addSpacing(4);

    m_sourcesLabel = makeBodyLabel(m_bodyContainer, QStringLiteral("learningContentSources"));
    bodyLay->addWidget(m_sourcesLabel);
    bodyLay->addStretch(1);

    m_scroll->setWidget(m_bodyContainer);
    outer->addWidget(m_scroll, 1);

    showEmpty(QStringLiteral("选择一个任务后，这里会显示要学的内容（标题 / 内容 / 示例）。"));
}

void LearningContentPanel::setContent(const domain::LearningContent &content)
{
    if (content.title.trimmed().isEmpty())
    {
        showEmpty(QStringLiteral("这个任务还没有关联的学习内容。"));
        return;
    }
    m_emptyLabel->hide();
    m_scroll->show();
    m_titleLabel->setText(content.title.trimmed());
    m_bodyLabel->setText(content.content.trimmed().isEmpty()
                             ? QStringLiteral("（暂无内容，可到「知识体系」页补充）")
                             : content.content.trimmed());
    m_exampleLabel->setText(content.example.trimmed().isEmpty()
                                ? QStringLiteral("（暂无示例）")
                                : content.example.trimmed());
    if (content.sources.isEmpty())
    {
        m_sourcesLabel->hide();
    }
    else
    {
        m_sourcesLabel->setText(QStringLiteral("来源：") + content.sources.join(QStringLiteral("；")));
        m_sourcesLabel->show();
    }
}

void LearningContentPanel::showGenerating(const QString &title, const QString &message)
{
    m_emptyLabel->hide();
    m_scroll->show();
    m_titleLabel->setText(title.trimmed().isEmpty()
                              ? QStringLiteral("正在准备学习内容")
                              : title.trimmed());
    m_bodyLabel->setText(message.trimmed());
    m_exampleLabel->setText(QStringLiteral(
        "AI 正在根据已采集的参考资料和通用知识编写这一节微课：概念讲解、示例、常见误区与自测题。"
        "首次生成约需 10–40 秒，完成后会保存在本机，下次打开即可直接阅读。"));
    m_sourcesLabel->hide();
}

void LearningContentPanel::showEmpty(const QString &message)
{
    m_scroll->hide();
    m_emptyLabel->setText(message);
    m_emptyLabel->show();
}

QString LearningContentPanel::titleText() const
{
    return m_scroll->isHidden() ? QString() : m_titleLabel->text();
}

QString LearningContentPanel::bodyText() const
{
    return m_scroll->isHidden() ? QString() : m_bodyLabel->text();
}

QString LearningContentPanel::exampleText() const
{
    return m_scroll->isHidden() ? QString() : m_exampleLabel->text();
}

} // namespace presentation
} // namespace kf
