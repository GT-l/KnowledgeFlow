#include "Presentation/pages/WrongPage.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QShowEvent>
#include <QVBoxLayout>

#include "Application/StatsService.h"
#include "Application/SubjectService.h"
#include "Domain/Subject.h"
#include "Presentation/Theme.h"

namespace kf
{
namespace presentation
{

WrongPage::WrongPage(application::SubjectService *subjects,
                     application::StatsService *stats,
                     QWidget *parent)
    : QWidget(parent)
    , m_subjects(subjects)
    , m_stats(stats)
{
    setObjectName(QStringLiteral("wrongPage"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("错题本"), this);
    title->setFont(Theme::fontTitle());
    outer->addWidget(title);

    auto *hint = new QLabel(
        QStringLiteral("按题目聚合：答错次数与最后一次作答。重练入口在「组卷测试 → 错题强化」，"
                       "本页不改题目审核状态。"),
        this);
    hint->setFont(Theme::fontSecondary());
    hint->setWordWrap(true);
    outer->addWidget(hint);

    if (!m_subjects || !m_stats)
    {
        auto *unavailable = new QLabel(QStringLiteral("统计服务不可用：读不到本地数据，无法查看错题。"),
                                       this);
        unavailable->setObjectName(QStringLiteral("wrongUnavailable"));
        unavailable->setProperty("state", QStringLiteral("error"));
        unavailable->setWordWrap(true);
        unavailable->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
        outer->addWidget(unavailable);
        outer->addStretch(1);
        return;
    }

    auto *controls = new QWidget(this);
    auto *controlLayout = new QHBoxLayout(controls);
    controlLayout->setContentsMargins(0, 0, 0, 0);
    controlLayout->setSpacing(8);
    m_subjectCombo = new QComboBox(controls);
    m_subjectCombo->setObjectName(QStringLiteral("wrongSubjectCombo"));
    controlLayout->addWidget(m_subjectCombo);
    controlLayout->addStretch(1);
    outer->addWidget(controls);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName(QStringLiteral("wrongSummary"));
    m_summaryLabel->setFont(Theme::fontSecondary());
    m_summaryLabel->setWordWrap(true);
    outer->addWidget(m_summaryLabel);

    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("wrongList"));
    outer->addWidget(m_list, 1);

    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { reloadWrong(); });

    reloadSubjects();
}

void WrongPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reloadSubjects();
}

qint64 WrongPage::selectedSubjectId() const
{
    if (!m_subjectCombo || m_subjectCombo->currentIndex() < 0)
        return 0;
    return m_subjectCombo->currentData().toLongLong();
}

void WrongPage::reloadSubjects()
{
    if (!m_subjects || !m_subjectCombo || !m_stats)
        return;
    const qint64 keep = selectedSubjectId();
    m_subjectCombo->blockSignals(true);
    m_subjectCombo->clear();

    QList<domain::Subject> subjects;
    const domain::AppError err = m_subjects->list(&subjects);
    if (!err.isOk())
    {
        m_summaryLabel->setText(QStringLiteral("读取学习主题失败：%1").arg(err.userMessage()));
        m_subjectCombo->blockSignals(false);
        return;
    }
    for (const domain::Subject &subject : subjects)
        m_subjectCombo->addItem(subject.name, subject.id);

    const int index = m_subjectCombo->findData(keep);
    m_subjectCombo->setCurrentIndex(index >= 0 ? index : (subjects.isEmpty() ? -1 : 0));
    m_subjectCombo->blockSignals(false);

    reloadWrong();
}

void WrongPage::reloadWrong()
{
    m_list->clear();
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        m_summaryLabel->setText(QStringLiteral("还没有学习主题。"));
        return;
    }

    QList<domain::WrongQuestion> wrong;
    const domain::AppError err = m_stats->wrongQuestions(subjectId, &wrong);
    if (!err.isOk())
    {
        m_summaryLabel->setText(QStringLiteral("读取错题失败：%1").arg(err.userMessage()));
        return;
    }

    for (const domain::WrongQuestion &item : wrong)
    {
        const QString resolved = item.isResolved ? QStringLiteral("已标记掌握")
                                                 : QStringLiteral("待重练");
        m_list->addItem(QStringLiteral("题目 #%1 · 错 %2 次 · %3 · 最后作答：%4 · 上次错误：%5")
                            .arg(item.questionId)
                            .arg(item.wrongCount)
                            .arg(resolved, item.lastUserAnswer.isEmpty() ? QStringLiteral("（空）")
                                                                        : item.lastUserAnswer,
                                 item.lastWrongAt));
    }

    m_summaryLabel->setText(
        wrong.isEmpty()
            ? QStringLiteral("没有错题记录。答错的题目会在提交后自动进入这里。")
            : QStringLiteral("共 %1 道错题（其中 %2 道已标记掌握）。")
                  .arg(wrong.size())
                  .arg([&wrong] {
                      int resolved = 0;
                      for (const domain::WrongQuestion &item : wrong)
                          if (item.isResolved)
                              ++resolved;
                      return resolved;
                  }()));
}

} // namespace presentation
} // namespace kf
