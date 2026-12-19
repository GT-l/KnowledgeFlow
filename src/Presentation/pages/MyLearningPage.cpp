#include "Presentation/pages/MyLearningPage.h"

#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QShowEvent>
#include <QSqlError>
#include <QSqlQuery>
#include <QStyle>
#include <QStringList>
#include <QVBoxLayout>

#include <algorithm>

#include "Application/LearningService.h"
#include "Application/LessonProgressService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/Curriculum.h"
#include "Domain/LessonProgress.h"
#include "Domain/Subject.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Presentation/Theme.h"
#include "Presentation/UiKit.h"

namespace kf
{
namespace presentation
{
namespace
{

QString lessonStatusLabel(domain::LessonProgressStatus status)
{
    switch (status)
    {
    case domain::LessonProgressStatus::Learning:    return QStringLiteral("学习中");
    case domain::LessonProgressStatus::Completed:   return QStringLiteral("已学完，待验证");
    case domain::LessonProgressStatus::Verified:    return QStringLiteral("已验证");
    case domain::LessonProgressStatus::Mastered:    return QStringLiteral("已掌握");
    case domain::LessonProgressStatus::NeedsReview: return QStringLiteral("需复习");
    case domain::LessonProgressStatus::Unvisited:   return QStringLiteral("未开始");
    }
    return QStringLiteral("未开始");
}

int continueRank(domain::LessonProgressStatus status)
{
    switch (status)
    {
    case domain::LessonProgressStatus::Learning:    return 0;
    case domain::LessonProgressStatus::NeedsReview: return 1;
    case domain::LessonProgressStatus::Unvisited:   return 2;
    case domain::LessonProgressStatus::Completed:   return 3;
    case domain::LessonProgressStatus::Verified:    return 4;
    case domain::LessonProgressStatus::Mastered:    return 5;
    }
    return 6;
}

} // namespace

MyLearningPage::MyLearningPage(application::SubjectService *subjects,
                               application::StudyPlanService *plans,
                               application::LearningService *learning,
                               application::LessonProgressService *lessonProgress,
                               infra::Database *database,
                               QWidget *parent)
    : QWidget(parent)
    , m_subjects(subjects)
    , m_plans(plans)
    , m_learning(learning)
    , m_lessonProgress(lessonProgress)
    , m_database(database)
{
    setObjectName(QStringLiteral("myLearningPage"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("我的学习"), this);
    title->setFont(Theme::fontTitle());
    outer->addWidget(title);

    auto *hint = new QLabel(
        QStringLiteral("先接着上次的课时学；课时进度与每日总结都来自真实学习数据，没有就如实说明没有。"),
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

    // ---- E12-I：课时进度卡（真实进度 + 继续学习）----
    auto *progressCard = new QFrame(this);
    progressCard->setObjectName(QStringLiteral("myLearningProgressCard"));
    auto *progressLay = new QVBoxLayout(progressCard);
    progressLay->setContentsMargins(18, 14, 18, 14);
    progressLay->setSpacing(8);
    auto *progressHeader = new QHBoxLayout();
    progressHeader->setSpacing(10);
    auto *progressTitle = new QLabel(QStringLiteral("课时进度"), progressCard);
    progressTitle->setObjectName(QStringLiteral("sectionTitle"));
    progressHeader->addWidget(progressTitle);
    progressHeader->addStretch(1);
    m_progressSummary = new QLabel(QString(), progressCard);
    m_progressSummary->setObjectName(QStringLiteral("continueSummary"));
    progressHeader->addWidget(m_progressSummary);
    progressLay->addLayout(progressHeader);

    m_progressNotice = new QLabel(progressCard);
    m_progressNotice->setObjectName(QStringLiteral("myLearningProgressNotice"));
    m_progressNotice->setProperty("state", QStringLiteral("empty"));
    m_progressNotice->setWordWrap(true);
    progressLay->addWidget(m_progressNotice);

    m_lessonList = new QListWidget(progressCard);
    m_lessonList->setObjectName(QStringLiteral("myLearningLessonList"));
    styleListView(m_lessonList);
    m_lessonList->setMaximumHeight(Theme::listHeight(5));
    progressLay->addWidget(m_lessonList);

    auto *progressActions = new QHBoxLayout();
    progressActions->setSpacing(8);
    m_continueButton = new QPushButton(QStringLiteral("继续学习 →"), progressCard);
    m_continueButton->setObjectName(QStringLiteral("myLearningContinueButton"));
    m_continueButton->setCursor(Qt::PointingHandCursor);
    progressActions->addWidget(m_continueButton);
    progressActions->addStretch(1);
    progressLay->addLayout(progressActions);
    outer->addWidget(progressCard);

    // ---- E12-I：每日总结卡（真实落库的最近 7 天）----
    auto *dailyCard = new QFrame(this);
    dailyCard->setObjectName(QStringLiteral("myLearningDailyCard"));
    auto *dailyLay = new QVBoxLayout(dailyCard);
    dailyLay->setContentsMargins(18, 14, 18, 14);
    dailyLay->setSpacing(8);
    auto *dailyTitle = new QLabel(QStringLiteral("每日总结"), dailyCard);
    dailyTitle->setObjectName(QStringLiteral("sectionTitle"));
    dailyLay->addWidget(dailyTitle);
    m_dailySummaryLabel = new QLabel(dailyCard);
    m_dailySummaryLabel->setObjectName(QStringLiteral("myLearningDailyNotice"));
    m_dailySummaryLabel->setProperty("state", QStringLiteral("empty"));
    m_dailySummaryLabel->setWordWrap(true);
    dailyLay->addWidget(m_dailySummaryLabel);
    m_dailyList = new QListWidget(dailyCard);
    m_dailyList->setObjectName(QStringLiteral("myLearningDailyList"));
    styleListView(m_dailyList);
    m_dailyList->setMaximumHeight(Theme::listHeight(4));
    dailyLay->addWidget(m_dailyList);
    outer->addWidget(dailyCard);

    // ---- 既有：真实学习记录时间线 ----
    auto *recordsTitle = new QLabel(QStringLiteral("学习记录"), this);
    recordsTitle->setObjectName(QStringLiteral("sectionTitle"));
    outer->addWidget(recordsTitle);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName(QStringLiteral("myLearningSummary"));
    m_summaryLabel->setFont(Theme::fontSecondary());
    m_summaryLabel->setWordWrap(true);
    outer->addWidget(m_summaryLabel);

    m_recordList = new QListWidget(this);
    m_recordList->setObjectName(QStringLiteral("myLearningList"));
    outer->addWidget(m_recordList, 1);

    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        reloadRecords();
        reloadLessons();
        reloadDailySummaries();
    });
    connect(m_lessonList, &QListWidget::currentRowChanged, this, [this](int) {
        updateContinueButton();
    });
    connect(m_lessonList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (!item)
            return;
        const qint64 lessonId = item->data(Qt::UserRole).toLongLong();
        if (lessonId > 0)
            emit requestOpenLesson(lessonId);
    });
    connect(m_continueButton, &QPushButton::clicked, this, [this]() {
        const qint64 lessonId = selectedLessonId();
        if (lessonId > 0)
            emit requestOpenLesson(lessonId);
    });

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

qint64 MyLearningPage::selectedLessonId() const
{
    if (!m_lessonList || !m_lessonList->currentItem())
        return 0;
    return m_lessonList->currentItem()->data(Qt::UserRole).toLongLong();
}

void MyLearningPage::updateContinueButton()
{
    if (!m_continueButton || !m_lessonList)
        return;
    const bool hasLesson = selectedLessonId() > 0 && m_lessonList->isVisible();
    m_continueButton->setVisible(hasLesson);
    if (!hasLesson)
        return;
    const int status = m_lessonList->currentItem()->data(Qt::UserRole + 1).toInt();
    m_continueButton->setText(status == static_cast<int>(domain::LessonProgressStatus::Unvisited)
                                  ? QStringLiteral("开始学习 →")
                                  : QStringLiteral("继续学习 →"));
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
    reloadLessons();
    reloadDailySummaries();
}

void MyLearningPage::reloadLessons()
{
    if (!m_lessonList || !m_progressNotice || !m_progressSummary || !m_continueButton)
        return;
    m_lessonList->blockSignals(true);
    m_lessonList->clear();
    m_progressSummary->clear();
    m_continueButton->hide();

    auto showNotice = [this](const QString &text, const QString &state) {
        m_progressNotice->setText(text);
        m_progressNotice->setProperty("state", state);
        m_progressNotice->setVisible(true);
        m_lessonList->setVisible(false);
        m_continueButton->hide();
        m_progressNotice->style()->unpolish(m_progressNotice);
        m_progressNotice->style()->polish(m_progressNotice);
    };

    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        showNotice(QStringLiteral("还没有学习主题。"), QStringLiteral("empty"));
        m_lessonList->blockSignals(false);
        return;
    }
    if (!m_lessonProgress || !m_database)
    {
        showNotice(QStringLiteral("课时进度服务不可用：无法读取未完成课时。"),
                   QStringLiteral("error"));
        m_lessonList->blockSignals(false);
        return;
    }

    infra::CurriculumRepository curriculum(*m_database);
    QList<infra::CurriculumRepository::LessonRow> lessons;
    const domain::AppError lessonErr = curriculum.listLessons(subjectId, &lessons);
    if (!lessonErr.isOk())
    {
        showNotice(QStringLiteral("读取课时失败：%1").arg(lessonErr.userMessage()),
                   QStringLiteral("error"));
        m_lessonList->blockSignals(false);
        return;
    }
    QList<domain::LessonProgressRecord> records;
    const domain::AppError recordErr = m_lessonProgress->listBySubject(subjectId, &records);
    if (!recordErr.isOk())
    {
        showNotice(QStringLiteral("读取课时进度失败：%1").arg(recordErr.userMessage()),
                   QStringLiteral("error"));
        m_lessonList->blockSignals(false);
        return;
    }
    if (lessons.isEmpty())
    {
        showNotice(QStringLiteral("这个主题还没有课程课时：先到首页生成知识体系，或到「学习计划」安排学习。"),
                   QStringLiteral("empty"));
        m_lessonList->blockSignals(false);
        return;
    }

    QHash<qint64, domain::LessonProgressRecord> byLesson;
    for (const domain::LessonProgressRecord &record : records)
        byLesson.insert(record.lessonId, record);

    int mastered = 0;
    int verified = 0;
    int completed = 0;
    int learning = 0;
    int needsReview = 0;
    int bestRow = 0;
    int bestRank = 99;
    for (int i = 0; i < lessons.size(); ++i)
    {
        const infra::CurriculumRepository::LessonRow &lesson = lessons.at(i);
        domain::LessonProgressRecord progress;
        const auto it = byLesson.constFind(lesson.id);
        if (it != byLesson.constEnd())
            progress = *it;

        switch (progress.status)
        {
        case domain::LessonProgressStatus::Mastered:    ++mastered; break;
        case domain::LessonProgressStatus::Verified:    ++verified; break;
        case domain::LessonProgressStatus::Completed:   ++completed; break;
        case domain::LessonProgressStatus::Learning:    ++learning; break;
        case domain::LessonProgressStatus::NeedsReview: ++needsReview; break;
        default: break;
        }

        QString text = QStringLiteral("%1 · %2")
                           .arg(lesson.title.isEmpty()
                                    ? QStringLiteral("课时 #%1").arg(lesson.id)
                                    : lesson.title,
                                lessonStatusLabel(progress.status));
        if (progress.masteryScore > 0.0)
            text += QStringLiteral(" · 掌握度 %1")
                        .arg(static_cast<int>(qRound(progress.masteryScore)));
        if (progress.accumulatedSeconds > 0)
        {
            text += progress.accumulatedSeconds >= 60
                        ? QStringLiteral(" · 已学 %1 分钟")
                              .arg(progress.accumulatedSeconds / 60)
                        : QStringLiteral(" · 已学 %1 秒").arg(progress.accumulatedSeconds);
        }
        if (progress.status == domain::LessonProgressStatus::Learning
            && progress.lastPosition > 0)
            text += QStringLiteral(" · 上次停在第 %1 节").arg(progress.lastPosition + 1);

        auto *item = new QListWidgetItem(text, m_lessonList);
        item->setData(Qt::UserRole, lesson.id);
        item->setData(Qt::UserRole + 1, static_cast<int>(progress.status));

        const int rank = continueRank(progress.status);
        if (rank < bestRank)
        {
            bestRank = rank;
            bestRow = i;
        }
    }

    m_progressSummary->setText(
        QStringLiteral("共 %1 课时 · 已掌握 %2 · 已验证 %3 · 已学完 %4 · 学习中 %5 · 需复习 %6")
            .arg(lessons.size())
            .arg(mastered)
            .arg(verified)
            .arg(completed)
            .arg(learning)
            .arg(needsReview));

    m_progressNotice->setVisible(false);
    m_lessonList->setVisible(true);
    m_lessonList->setCurrentRow(bestRow);
    m_lessonList->blockSignals(false);
    updateContinueButton();
}

void MyLearningPage::reloadDailySummaries()
{
    if (!m_dailyList || !m_dailySummaryLabel)
        return;
    m_dailyList->clear();

    auto showNotice = [this](const QString &text, const QString &state) {
        m_dailySummaryLabel->setText(text);
        m_dailySummaryLabel->setProperty("state", state);
        m_dailySummaryLabel->setVisible(true);
        m_dailyList->setVisible(false);
        m_dailySummaryLabel->style()->unpolish(m_dailySummaryLabel);
        m_dailySummaryLabel->style()->polish(m_dailySummaryLabel);
    };

    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        showNotice(QStringLiteral("还没有学习主题。"), QStringLiteral("empty"));
        return;
    }
    if (!m_database)
    {
        showNotice(QStringLiteral("每日总结不可用：本地数据库未打开。"), QStringLiteral("error"));
        return;
    }

    QSqlQuery q(m_database->acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT summary_date, payload_json FROM daily_summaries "
        "WHERE subject_id=? ORDER BY summary_date DESC LIMIT 7"));
    q.addBindValue(subjectId);
    if (!q.exec())
    {
        showNotice(QStringLiteral("读取每日总结失败：%1").arg(q.lastError().text()),
                   QStringLiteral("error"));
        return;
    }

    int count = 0;
    QString firstError;
    while (q.next())
    {
        const QString date = q.value(0).toString();
        const QByteArray raw = q.value(1).toString().toUtf8();
        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        {
            if (firstError.isEmpty())
                firstError = QStringLiteral("每日总结数据无法解析（%1）").arg(date);
            continue;
        }
        const QJsonObject obj = doc.object();
        const int planned = obj.value(QStringLiteral("tasks_planned")).toInt();
        const int done = obj.value(QStringLiteral("tasks_completed")).toInt();
        const int lessonsDone = obj.value(QStringLiteral("lessons_completed")).toInt();
        const bool hasAttempts = obj.value(QStringLiteral("has_attempts")).toBool();
        const int accuracy = obj.value(QStringLiteral("accuracy_percent")).toInt();
        const int correct = obj.value(QStringLiteral("correct_attempts")).toInt();
        const int attempts = obj.value(QStringLiteral("attempt_count")).toInt();
        const int due = obj.value(QStringLiteral("due_reviews")).toInt();
        const int overdue = obj.value(QStringLiteral("overdue_reviews")).toInt();
        const int masteredToday = obj.value(QStringLiteral("lessons_mastered")).toInt();
        const int needsReview = obj.value(QStringLiteral("lessons_needs_review")).toInt();

        QString line = QStringLiteral("%1 · 任务 %2/%3 · 完成课时 %4 · ")
                           .arg(date)
                           .arg(done)
                           .arg(planned)
                           .arg(lessonsDone);
        line += hasAttempts
                    ? QStringLiteral("答题正确率 %1%（%2/%3）").arg(accuracy).arg(correct).arg(attempts)
                    : QStringLiteral("当日无答题");
        line += QStringLiteral(" · 到期复习 %1（逾期 %2）· 已掌握课时 %3 · 需回顾课时 %4")
                    .arg(due)
                    .arg(overdue)
                    .arg(masteredToday)
                    .arg(needsReview);

        QStringList recs;
        const QJsonArray recArray = obj.value(QStringLiteral("recommendations")).toArray();
        for (const QJsonValue &value : recArray)
        {
            const QString rec = value.toString().trimmed();
            if (!rec.isEmpty())
                recs.append(rec);
        }
        if (!recs.isEmpty())
            line += QStringLiteral(" · 建议：%1").arg(recs.join(QStringLiteral("；")));

        auto *item = new QListWidgetItem(line, m_dailyList);
        item->setToolTip(line);
        ++count;
    }

    if (count == 0)
    {
        if (!firstError.isEmpty())
        {
            showNotice(firstError, QStringLiteral("error"));
            return;
        }
        showNotice(QStringLiteral("还没有每日总结：完成练习或课时后，学习闭环会自动生成当天总结（保留最近 7 天）。"),
                   QStringLiteral("empty"));
        return;
    }

    m_dailySummaryLabel->setText(
        firstError.isEmpty()
            ? QStringLiteral("最近 %1 天真实落库的每日总结：").arg(count)
            : QStringLiteral("最近 %1 天每日总结（另有解析失败记录：%2）").arg(count).arg(firstError));
    m_dailySummaryLabel->setProperty("state", QStringLiteral("ready"));
    m_dailySummaryLabel->setVisible(true);
    m_dailyList->setVisible(true);
    m_dailySummaryLabel->style()->unpolish(m_dailySummaryLabel);
    m_dailySummaryLabel->style()->polish(m_dailySummaryLabel);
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
