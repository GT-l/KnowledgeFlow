#include "Presentation/widgets/SectionCard.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

#include "Presentation/Theme.h"

namespace kf
{
namespace presentation
{

namespace
{

/// 行内 Markdown（**粗体**、`行内代码`、# 标题）→ HTML。先转义再替换，避免注入。
QString inlineMarkdown(QString line)
{
    static const QRegularExpression bold(QStringLiteral("\\*\\*([^*]+)\\*\\*"));
    static const QRegularExpression code(QStringLiteral("`([^`]+)`"));
    static const QRegularExpression heading(QStringLiteral("^#{1,6}\\s*"));
    QString escaped = line.toHtmlEscaped();
    escaped.replace(code, QStringLiteral("<code>\\1</code>"));
    escaped.replace(bold, QStringLiteral("<b>\\1</b>"));
    escaped.replace(heading, QString());
    return escaped;
}

/// 轻量 Markdown → HTML：段落 / 无序与有序列表 / 行内格式；不做完整 Markdown 解析。
QString markdownToHtml(const QString &text)
{
    const QStringList lines = text.split(QLatin1Char('\n'));
    QString html;
    QString listType; // "ul" / "ol"
    auto closeList = [&html, &listType]() {
        if (!listType.isEmpty())
        {
            html += QStringLiteral("</%1>").arg(listType);
            listType.clear();
        }
    };
    static const QRegularExpression bullet(QStringLiteral("^\\s*[-*]\\s+"));
    static const QRegularExpression numbered(QStringLiteral("^\\s*\\d+[.)、]\\s*"));
    for (const QString &raw : lines)
    {
        const QString line = raw.trimmed();
        if (line.isEmpty())
        {
            closeList();
            html += QStringLiteral("<br/>");
            continue;
        }
        if (bullet.match(line).hasMatch())
        {
            if (listType != QStringLiteral("ul"))
            {
                closeList();
                html += QStringLiteral("<ul style='margin-left:16px'>");
                listType = QStringLiteral("ul");
            }
            html += QStringLiteral("<li>%1</li>")
                        .arg(inlineMarkdown(line.mid(bullet.match(line).capturedLength())));
            continue;
        }
        if (numbered.match(line).hasMatch())
        {
            if (listType != QStringLiteral("ol"))
            {
                closeList();
                html += QStringLiteral("<ol style='margin-left:16px'>");
                listType = QStringLiteral("ol");
            }
            html += QStringLiteral("<li>%1</li>")
                        .arg(inlineMarkdown(line.mid(numbered.match(line).capturedLength())));
            continue;
        }
        closeList();
        html += inlineMarkdown(line) + QStringLiteral("<br/>");
    }
    closeList();
    return html;
}

/// 把内容按 ``` 围栏切分为「普通文本 / 代码块」段。
struct FencePart
{
    bool isCode = false;
    QString text;
};

QList<FencePart> splitFences(const QString &text)
{
    QList<FencePart> parts;
    QStringList current;
    bool inCode = false;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines)
    {
        if (line.trimmed().startsWith(QStringLiteral("```")))
        {
            if (inCode)
            {
                FencePart part;
                part.isCode = true;
                part.text = current.join(QLatin1Char('\n'));
                parts.append(part);
                current.clear();
                inCode = false;
            }
            else
            {
                if (!current.isEmpty())
                {
                    FencePart part;
                    part.text = current.join(QLatin1Char('\n'));
                    parts.append(part);
                    current.clear();
                }
                inCode = true;
            }
            continue;
        }
        current.append(line);
    }
    if (!current.isEmpty())
    {
        FencePart part;
        part.isCode = inCode;
        part.text = current.join(QLatin1Char('\n'));
        parts.append(part);
    }
    return parts;
}

QStringList parseTableRows(const QString &text)
{
    QStringList rows;
    static const QRegularExpression sep(QStringLiteral("^[\\s|:=-]+$"));
    for (const QString &raw : text.split(QLatin1Char('\n')))
    {
        const QString line = raw.trimmed();
        if (!line.contains(QLatin1Char('|')))
            continue;
        if (sep.match(line).hasMatch())
            continue;
        rows.append(line);
    }
    return rows;
}

} // namespace

SectionCard::SectionCard(QWidget *parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("sectionCard"));
    setFrameShape(QFrame::NoFrame);
    setStyleSheet(QStringLiteral(
        "QFrame#sectionCard { background: %1; border: 1px solid %2; border-radius: 10px; }")
                      .arg(Theme::card().name(), Theme::border().name()));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(20, 16, 20, 16);
    outer->setSpacing(10);

    m_badge = new QLabel(this);
    m_badge->setObjectName(QStringLiteral("sectionBadge"));
    m_badge->setStyleSheet(QStringLiteral(
        "QLabel#sectionBadge { color: %1; background: %2; border-radius: 6px; "
        "padding: 2px 10px; font-weight: 600; }")
                               .arg(Theme::accent().name(), Theme::accentSoft().name()));
    m_badge->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    outer->addWidget(m_badge);

    m_body = new QVBoxLayout();
    m_body->setSpacing(10);
    outer->addLayout(m_body);
}

void SectionCard::setSection(domain::SectionType type, const QString &content)
{
    m_type = type;
    m_content = content;
    rebuild();
}

bool SectionCard::isSelfCheckAnswerHidden() const
{
    if (!m_selfCheckAnswer)
        return true;
    return m_selfCheckAnswer->isHidden();
}

void SectionCard::revealSelfCheckAnswer()
{
    if (m_selfCheckAnswer)
    {
        m_selfCheckAnswer->setVisible(true);
        if (m_revealButton)
            m_revealButton->setVisible(false);
    }
}

void SectionCard::rebuild()
{
    m_codeBlocks.clear();
    m_selfCheckAnswer = nullptr;
    m_revealButton = nullptr;
    while (QLayoutItem *item = m_body->takeAt(0))
    {
        if (QWidget *w = item->widget())
        {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    m_badge->setText(domain::sectionTypeLabel(m_type));

    const QString content = m_content.trimmed();
    if (content.isEmpty())
    {
        auto *empty = new QLabel(QStringLiteral("本节暂无内容（资料不足，等待生成或补充）。"), this);
        empty->setObjectName(QStringLiteral("sectionEmpty"));
        empty->setWordWrap(true);
        empty->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::textSecondary().name()));
        m_body->addWidget(empty);
        return;
    }

    switch (m_type)
    {
    case domain::SectionType::Formula:
        m_body->addWidget(buildFormulaWidget(content));
        break;
    case domain::SectionType::Steps:
        m_body->addWidget(buildStepsWidget(content));
        break;
    case domain::SectionType::Comparison:
        m_body->addWidget(buildComparisonWidget(content));
        break;
    case domain::SectionType::SelfCheck:
        m_body->addWidget(buildSelfCheckWidget(content));
        break;
    case domain::SectionType::Example:
    case domain::SectionType::ExampleWalkthrough:
    {
        // 示例/示例讲解：含围栏代码块时逐块渲染「代码区 + 复制」，其余按正文排版。
        const QList<FencePart> parts = splitFences(content);
        bool hasCode = false;
        for (const FencePart &part : parts)
            if (part.isCode && !part.text.trimmed().isEmpty())
                hasCode = true;
        if (!hasCode)
        {
            m_body->addWidget(buildRichTextWidget(content));
            break;
        }
        for (const FencePart &part : parts)
        {
            if (part.isCode)
            {
                if (part.text.trimmed().isEmpty())
                    continue;
                m_codeBlocks.append(part.text);
                m_body->addWidget(buildCodeWidget(part.text));
            }
            else if (!part.text.trimmed().isEmpty())
            {
                m_body->addWidget(buildRichTextWidget(part.text));
            }
        }
        break;
    }
    default:
    {
        // 其它章节也可能夹带代码块（如原理中的示例）；同样拆开渲染。
        const QList<FencePart> parts = splitFences(content);
        bool hasCode = false;
        for (const FencePart &part : parts)
            if (part.isCode && !part.text.trimmed().isEmpty())
                hasCode = true;
        if (!hasCode)
        {
            m_body->addWidget(buildRichTextWidget(content));
            break;
        }
        for (const FencePart &part : parts)
        {
            if (part.isCode)
            {
                if (part.text.trimmed().isEmpty())
                    continue;
                m_codeBlocks.append(part.text);
                m_body->addWidget(buildCodeWidget(part.text));
            }
            else if (!part.text.trimmed().isEmpty())
            {
                m_body->addWidget(buildRichTextWidget(part.text));
            }
        }
        break;
    }
    }
}

QWidget *SectionCard::buildCodeWidget(const QString &code)
{
    auto *container = new QWidget(this);
    container->setObjectName(QStringLiteral("codeBlockContainer"));
    auto *lay = new QVBoxLayout(container);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(6);

    auto *header = new QHBoxLayout();
    auto *hint = new QLabel(QStringLiteral("可复制代码"), container);
    hint->setObjectName(QStringLiteral("codeBlockHint"));
    hint->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::textSecondary().name()));
    header->addWidget(hint);
    header->addStretch(1);
    auto *copy = new QPushButton(QStringLiteral("复制代码"), container);
    copy->setObjectName(QStringLiteral("copyCodeButton"));
    copy->setCursor(Qt::PointingHandCursor);
    connect(copy, &QPushButton::clicked, this, [copy, code]() {
        if (QClipboard *clipboard = QApplication::clipboard())
            clipboard->setText(code);
        copy->setText(QStringLiteral("已复制"));
    });
    header->addWidget(copy);
    lay->addLayout(header);

    auto *edit = new QPlainTextEdit(container);
    edit->setObjectName(QStringLiteral("codeBlock"));
    edit->setReadOnly(true);
    edit->setPlainText(code);
    edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    QFont mono(QStringLiteral("Menlo"));
    mono.setStyleHint(QFont::Monospace);
    mono.setPointSize(12);
    edit->setFont(mono);
    const int lines = qBound(3, code.count(QLatin1Char('\n')) + 1, 16);
    edit->setFixedHeight(lines * 20 + 18);
    edit->setStyleSheet(QStringLiteral(
        "QPlainTextEdit#codeBlock { background: #1E2430; color: #E6EDF3; border: none; "
        "border-radius: 8px; padding: 8px; selection-background-color: %1; }")
                            .arg(Theme::accent().name()));
    lay->addWidget(edit);
    return container;
}

QWidget *SectionCard::buildFormulaWidget(const QString &text)
{
    auto *label = new QLabel(this);
    label->setObjectName(QStringLiteral("formulaBlock"));
    label->setTextFormat(Qt::RichText);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignCenter);
    label->setText(markdownToHtml(text));
    QFont font = label->font();
    font.setPointSize(font.pointSize() + 1);
    label->setFont(font);
    label->setStyleSheet(QStringLiteral(
        "QLabel#formulaBlock { background: #F1F5FB; color: %1; border-left: 3px solid %2; "
        "border-radius: 6px; padding: 14px; }")
                             .arg(Theme::textPrimary().name(), Theme::accent().name()));
    return label;
}

QWidget *SectionCard::buildStepsWidget(const QString &text)
{
    QStringList items;
    static const QRegularExpression prefix(QStringLiteral("^\\s*(\\d+[.)、]|[-*])\\s*"));
    for (const QString &raw : text.split(QLatin1Char('\n')))
    {
        const QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        QString cleaned = line;
        cleaned.remove(prefix);
        items.append(inlineMarkdown(cleaned));
    }
    QString html = QStringLiteral("<ol style='margin-left:18px'>");
    for (const QString &item : items)
        html += QStringLiteral("<li>%1</li>").arg(item);
    html += QStringLiteral("</ol>");
    auto *label = new QLabel(this);
    label->setObjectName(QStringLiteral("stepsList"));
    label->setTextFormat(Qt::RichText);
    label->setText(html);
    label->setWordWrap(true);
    return label;
}

QWidget *SectionCard::buildComparisonWidget(const QString &text)
{
    const QStringList rows = parseTableRows(text);
    auto *label = new QLabel(this);
    label->setObjectName(QStringLiteral("comparisonTable"));
    label->setTextFormat(Qt::RichText);
    label->setWordWrap(true);
    if (rows.isEmpty())
    {
        label->setText(markdownToHtml(text));
        return label;
    }
    QString html = QStringLiteral(
        "<table border='1' cellspacing='0' cellpadding='6' style='border-collapse:collapse'>");
    for (int r = 0; r < rows.size(); ++r)
    {
        const QStringList cells = rows.at(r).split(QLatin1Char('|'));
        const QString tag = r == 0 ? QStringLiteral("th") : QStringLiteral("td");
        html += QStringLiteral("<tr>");
        for (const QString &cell : cells)
        {
            const QString trimmed = cell.trimmed();
            if (trimmed.isEmpty())
                continue;
            const QString escaped = (r == 0 ? QStringLiteral("<b>%1</b>") : QStringLiteral("%1"))
                                        .arg(inlineMarkdown(trimmed));
            html += QStringLiteral("<%1>%2</%1>").arg(tag, escaped);
        }
        html += QStringLiteral("</tr>");
    }
    html += QStringLiteral("</table>");
    label->setText(html);
    return label;
}

QWidget *SectionCard::buildSelfCheckWidget(const QString &text)
{
    auto *container = new QWidget(this);
    container->setObjectName(QStringLiteral("selfCheckCard"));
    auto *lay = new QVBoxLayout(container);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(8);

    QString question = text;
    QString answer;
    const int idx = text.indexOf(QStringLiteral("参考答案"));
    if (idx >= 0)
    {
        question = text.left(idx).trimmed();
        answer = text.mid(idx + QStringLiteral("参考答案").length()).trimmed();
        if (answer.startsWith(QStringLiteral("：")) || answer.startsWith(QStringLiteral(":")))
            answer = answer.mid(1).trimmed();
    }
    question.remove(QStringLiteral("自测题："));
    question.remove(QStringLiteral("自测："));
    if (question.trimmed().isEmpty())
        question = text;

    auto *qLabel = new QLabel(this);
    qLabel->setObjectName(QStringLiteral("selfCheckQuestion"));
    qLabel->setTextFormat(Qt::RichText);
    qLabel->setWordWrap(true);
    qLabel->setText(QStringLiteral("<b>想一想：</b><br/>") + markdownToHtml(question));
    lay->addWidget(qLabel);

    if (!answer.isEmpty())
    {
        m_revealButton = new QPushButton(QStringLiteral("显示参考答案"), this);
        m_revealButton->setObjectName(QStringLiteral("showAnswerButton"));
        m_revealButton->setCursor(Qt::PointingHandCursor);
        m_revealButton->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        connect(m_revealButton, &QPushButton::clicked, this, [this]() { revealSelfCheckAnswer(); });
        lay->addWidget(m_revealButton, 0, Qt::AlignLeft);

        auto *answerLabel = new QLabel(this);
        answerLabel->setObjectName(QStringLiteral("selfCheckAnswer"));
        answerLabel->setTextFormat(Qt::RichText);
        answerLabel->setWordWrap(true);
        answerLabel->setText(QStringLiteral("<b>参考答案：</b><br/>") + markdownToHtml(answer));
        answerLabel->setStyleSheet(QStringLiteral(
            "QLabel#selfCheckAnswer { background: #F0F7F2; color: %1; border-radius: 6px; padding: 10px; }")
                                       .arg(Theme::textPrimary().name()));
        answerLabel->setVisible(false);
        m_selfCheckAnswer = answerLabel;
        lay->addWidget(answerLabel);
    }
    return container;
}

QWidget *SectionCard::buildRichTextWidget(const QString &markdown)
{
    auto *label = new QLabel(this);
    label->setObjectName(QStringLiteral("sectionText"));
    label->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    label->setTextFormat(Qt::RichText);
    label->setWordWrap(true);
    label->setText(QStringLiteral("<div style=\"line-height: 135%\">%1</div>").arg(markdownToHtml(markdown)));
    label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    label->setStyleSheet(QStringLiteral("color: %1; font-size: 16px;")
                             .arg(Theme::textPrimary().name()));
    return label;
}

} // namespace presentation
} // namespace kf
