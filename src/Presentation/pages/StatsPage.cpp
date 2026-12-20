#include "Presentation/pages/StatsPage.h"

#include <QComboBox>
#include <QDate>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QShowEvent>
#include <QVBoxLayout>

#include "Application/AnalysisService.h"
#include "Application/SubjectService.h"
#include "Domain/Subject.h"
#include "Presentation/Theme.h"
#include "Presentation/pages/ActivityHeatmap.h"

namespace kf
{
namespace presentation
{

StatsPage::StatsPage(application::SubjectService *subjects,
                     application::AnalysisService *analysis,
                     QWidget *parent)
    : QWidget(parent)
    , m_subjects(subjects)
    , m_analysis(analysis)
{
    setObjectName(QStringLiteral("statsPage"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("学习统计"), this);
    title->setFont(Theme::fontTitle());
    outer->addWidget(title);

    auto *hint = new QLabel(
        QStringLiteral("热力图与趋势都来自真实记录：无活动日就是空的；"
                       "趋势是「每日答题正确率」，不是掌握度历史（掌握度只保存当前快照）。"),
        this);
    hint->setFont(Theme::fontSecondary());
    hint->setWordWrap(true);
    outer->addWidget(hint);

    if (!m_subjects || !m_analysis)
    {
        auto *unavailable = new QLabel(QStringLiteral("分析服务不可用：读不到本地数据，无法生成统计。"),
                                       this);
        unavailable->setObjectName(QStringLiteral("statsUnavailable"));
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
    m_subjectCombo->setObjectName(QStringLiteral("statsSubjectCombo"));
    controlLayout->addWidget(m_subjectCombo);

    m_rangeCombo = new QComboBox(controls);
    m_rangeCombo->setObjectName(QStringLiteral("statsRangeCombo"));
    m_rangeCombo->addItem(QStringLiteral("近 30 天"), 30);
    m_rangeCombo->addItem(QStringLiteral("近 90 天"), 90);
    m_rangeCombo->addItem(QStringLiteral("近 180 天"), 180);
    controlLayout->addWidget(m_rangeCombo);
    controlLayout->addStretch(1);
    outer->addWidget(controls);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName(QStringLiteral("statsSummary"));
    m_summaryLabel->setFont(Theme::fontSecondary());
    m_summaryLabel->setWordWrap(true);
    outer->addWidget(m_summaryLabel);

    m_heatmap = new ActivityHeatmap(this);
    outer->addWidget(m_heatmap);

    auto *columns = new QHBoxLayout();
    columns->setSpacing(12);

    auto *trendBox = new QWidget(this);
    auto *trendLayout = new QVBoxLayout(trendBox);
    trendLayout->setContentsMargins(0, 0, 0, 0);
    trendLayout->setSpacing(4);
    auto *trendTitle = new QLabel(QStringLiteral("答题正确率趋势"), trendBox);
    trendTitle->setFont(Theme::fontBody());
    trendLayout->addWidget(trendTitle);
    m_trendList = new QListWidget(trendBox);
    m_trendList->setObjectName(QStringLiteral("statsTrendList"));
    trendLayout->addWidget(m_trendList, 1);
    columns->addWidget(trendBox, 1);

    auto *weakBox = new QWidget(this);
    auto *weakLayout = new QVBoxLayout(weakBox);
    weakLayout->setContentsMargins(0, 0, 0, 0);
    weakLayout->setSpacing(4);
    auto *weakTitle = new QLabel(QStringLiteral("薄弱知识点（B07 判定）"), weakBox);
    weakTitle->setFont(Theme::fontBody());
    weakLayout->addWidget(weakTitle);
    m_weakList = new QListWidget(weakBox);
    m_weakList->setObjectName(QStringLiteral("statsWeakList"));
    weakLayout->addWidget(m_weakList, 1);
    columns->addWidget(weakBox, 1);

    outer->addLayout(columns, 1);

    m_reviewLabel = new QLabel(this);
    m_reviewLabel->setObjectName(QStringLiteral("statsReview"));
    m_reviewLabel->setFont(Theme::fontSecondary());
    m_reviewLabel->setWordWrap(true);
    outer->addWidget(m_reviewLabel);

    m_gapsLabel = new QLabel(this);
    m_gapsLabel->setObjectName(QStringLiteral("statsGaps"));
    m_gapsLabel->setFont(Theme::fontSecondary());
    m_gapsLabel->setWordWrap(true);
    m_gapsLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::textSecondary().name()));
    outer->addWidget(m_gapsLabel);

    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { reloadAnalysis(); });
    connect(m_rangeCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { reloadAnalysis(); });

    reloadSubjects();
}

void StatsPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reloadSubjects();
}

qint64 StatsPage::selectedSubjectId() const
{
    if (!m_subjectCombo || m_subjectCombo->currentIndex() < 0)
        return 0;
    return m_subjectCombo->currentData().toLongLong();
}

void StatsPage::reloadSubjects()
{
    if (!m_subjects || !m_subjectCombo || !m_analysis)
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

    reloadAnalysis();
}

void StatsPage::reloadAnalysis()
{
    m_trendList->clear();
    m_weakList->clear();
    m_heatmap->setDays({});

    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        m_summaryLabel->setText(QStringLiteral("还没有学习主题。"));
        m_reviewLabel->clear();
        m_gapsLabel->clear();
        return;
    }

    domain::AnalysisResult result;
    const int days = m_rangeCombo->currentData().toInt();
    const domain::AppError err =
        m_analysis->analyze(subjectId, QDate::currentDate(), days, &result);
    if (!err.isOk())
    {
        m_summaryLabel->setText(QStringLiteral("生成学习统计失败：%1").arg(err.userMessage()));
        m_reviewLabel->clear();
        m_gapsLabel->clear();
        return;
    }

    m_heatmap->setDays(result.days);

    const domain::StatsSummary &s = result.summary;
    m_summaryLabel->setText(
        QStringLiteral("近 %1 天：学习 %2 分钟 · 完成 %3 项任务 · 活跃 %4 天｜"
                       "题库 %5 题 · 答题 %6 次（正确率 %7%，答对 %8 次）· 错题 %9 道｜"
                       "计划 %10 个（进行中 %11）")
            .arg(days)
            .arg(result.totalStudyMinutes)
            .arg(result.totalCompletedTasks)
            .arg(result.activeDays)
            .arg(s.totalQuestions)
            .arg(s.totalAttempts)
            .arg(QString::number(s.accuracy, 'f', 1))
            .arg(s.totalAnswered)
            .arg(s.wrongCount)
            .arg(s.plansCreated)
            .arg(s.activePlans));

    if (result.accuracyTrend.isEmpty())
        m_trendList->addItem(QStringLiteral("样本不足：没有一天达到 3 次答题。"));
    for (const domain::AccuracyPoint &point : result.accuracyTrend)
    {
        m_trendList->addItem(QStringLiteral("%1 · %2% · %3 道（对 %4）")
                                 .arg(point.date.toString(QStringLiteral("MM-dd")))
                                 .arg(QString::number(point.accuracyPercent, 'f', 1))
                                 .arg(point.answered)
                                 .arg(point.correct));
    }

    if (result.weakPoints.isEmpty())
        m_weakList->addItem(QStringLiteral("没有证据充足且低于 0.55 的知识点。"));
    for (const domain::MasteryScore &score : result.weakPoints)
    {
        // E12-R-F：薄弱知识点同时显示等级与判定依据（来自真实作答/复习流水，不凭空判定）。
        QString detail = score.explanation.simplified();
        if (detail.size() > 70)
            detail = detail.left(70) + QStringLiteral("…");
        QString line = QStringLiteral("%1 · %2（%3，置信 %4）")
                           .arg(score.knowledgeName)
                           .arg(QString::number(score.score, 'f', 2))
                           .arg(score.level.isEmpty() ? QStringLiteral("薄弱") : score.level)
                           .arg(QString::number(score.confidence, 'f', 2));
        if (!detail.isEmpty())
            line += QStringLiteral(" · %1").arg(detail);
        m_weakList->addItem(line);
    }

    m_reviewLabel->setText(
        QStringLiteral("复习：已登记 %1 个知识点 · 今日到期 %2 个 · 累计复习 %3 次 · "
                       "中断(lapse) %4 次 · 平均 EF %5 · 平均间隔 %6 天（算法 %7）")
            .arg(result.review.stateCount)
            .arg(result.review.dueCount)
            .arg(result.review.reviewCount)
            .arg(result.review.lapseCount)
            .arg(QString::number(result.review.averageEase, 'f', 2))
            .arg(QString::number(result.review.averageIntervalDays, 'f', 1),
                 result.algorithmVersion));

    m_gapsLabel->setText(result.gaps.isEmpty()
                             ? QStringLiteral("数据缺口：无（热力图、趋势、薄弱项均有足够记录）。")
                             : QStringLiteral("数据缺口：\n· %1").arg(result.gaps.join(QStringLiteral("\n· "))));
}

} // namespace presentation
} // namespace kf
