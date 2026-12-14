#include "Presentation/pages/MyLearningPage.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QShowEvent>
#include <QVBoxLayout>

#include <algorithm>

#include "Application/LearningService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/Subject.h"
#include "Presentation/Theme.h"

namespace kf
{
namespace presentation
{

MyLearningPage::MyLearningPage(application::SubjectService *subjects,
                               application::StudyPlanService *plans,
                               application::LearningService *learning,
                               QWidget *parent)
    : QWidget(parent)
    , m_subjects(subjects)
    , m_plans(plans)
    , m_learning(learning)
{
    setObjectName(QStringLiteral("myLearningPage"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("我的学习"), this);
    title->setFont(Theme::fontTitle());
    outer->addWidget(title);

    auto *hint = new QLabel(
        QStringLiteral("这里只有真实发生过的学习记录：开始学习 → 完成任务才会留下一条。"
                       "没有记录就是没有记录。"),
        this);
    hint->setFont(Theme::fontSecondary());
    hint->setWordWrap(true);
    outer->addWidget(hint);

    if (!m_subjects || !m_plans || !m_learning)
    {
        auto *unavailable = new QLabel(QStringLiteral("学习服务不可用：读不到本地数据，无法显示学习记录。"),
                                       this);
        unavailable->setObjectName(QStringLiteral("myLearningUnavailable"));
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
    m_subjectCombo->setObjectName(QStringLiteral("myLearningSubjectCombo"));
    controlLayout->addWidget(m_subjectCombo);
    controlLayout->addStretch(1);
    outer->addWidget(controls);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName(QStringLiteral("myLearningSummary"));
    m_summaryLabel->setFont(Theme::fontSecondary());
    m_summaryLabel->setWordWrap(true);
    outer->addWidget(m_summaryLabel);

    m_recordList = new QListWidget(this);
    m_recordList->setObjectName(QStringLiteral("myLearningList"));
    outer->addWidget(m_recordList, 1);

    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { reloadRecords(); });

    reloadSubjects();
}

void MyLearningPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reloadSubjects();
}

qint64 MyLearningPage::selectedSubjectId() const
{
    if (!m_subjectCombo || m_subjectCombo->currentIndex() < 0)
        return 0;
    return m_subjectCombo->currentData().toLongLong();
}

void MyLearningPage::reloadSubjects()
{
    if (!m_subjects || !m_subjectCombo || !m_plans || !m_learning)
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

    reloadRecords();
}

void MyLearningPage::reloadRecords()
{
    m_recordList->clear();
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        m_summaryLabel->setText(QStringLiteral("还没有学习主题。"));
        return;
    }

    domain::LearningSummary summary;
    const domain::AppError summaryError = m_learning->summary(subjectId, &summary);
    if (!summaryError.isOk())
    {
        m_summaryLabel->setText(QStringLiteral("读取学习摘要失败：%1").arg(summaryError.userMessage()));
        return;
    }

    QList<domain::StudyPlan> plans;
    const domain::AppError planError = m_plans->listBySubject(subjectId, &plans);
    if (!planError.isOk())
    {
        m_summaryLabel->setText(QStringLiteral("读取学习计划失败：%1").arg(planError.userMessage()));
        return;
    }

    QList<domain::StudyRecord> records;
    for (const domain::StudyPlan &plan : plans)
    {
        QList<domain::StudyRecord> part;
        const domain::AppError err = m_learning->recordsByPlan(plan.id, &part);
        if (!err.isOk())
        {
            m_summaryLabel->setText(QStringLiteral("读取学习记录失败：%1").arg(err.userMessage()));
            return;
        }
        records.append(part);
    }

    std::sort(records.begin(), records.end(),
              [](const domain::StudyRecord &a, const domain::StudyRecord &b) {
                  return a.startedAt > b.startedAt;
              });

    for (const domain::StudyRecord &record : records)
    {
        const QString state = record.completedAt.isEmpty()
                                  ? QStringLiteral("进行中")
                                  : QStringLiteral("已完成 %1 分钟").arg(record.durationSeconds / 60);
        m_recordList->addItem(QStringLiteral("%1 · 知识点 #%2 · %3%4")
                                  .arg(record.startedAt.left(16).replace(QLatin1Char('T'),
                                                                          QLatin1Char(' ')))
                                  .arg(record.knowledgeId)
                                  .arg(state,
                                       record.result.isEmpty()
                                           ? QString()
                                           : QStringLiteral(" · 笔记：%1").arg(record.result)));
    }

    if (summary.totalRecords == 0)
    {
        m_summaryLabel->setText(
            QStringLiteral("还没有学习记录。到「今日任务」开始一次学习后，这里会出现时间线。"));
        return;
    }

    m_summaryLabel->setText(
        QStringLiteral("共 %1 条学习记录（已完成 %2 条）· 累计 %3 小时 %4 分钟 · "
                       "平均每次 %5 分钟 · 涉及 %6 个学习计划")
            .arg(summary.totalRecords)
            .arg(summary.completedRecords)
            .arg(summary.totalDurationSeconds / 3600)
            .arg((summary.totalDurationSeconds % 3600) / 60)
            .arg(QString::number(summary.avgDurationSeconds / 60.0, 'f', 1))
            .arg(plans.size()));
}

} // namespace presentation
} // namespace kf
