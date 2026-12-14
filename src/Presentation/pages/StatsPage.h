#pragma once

#include <QWidget>

#include "Domain/Analysis.h"

class QComboBox;
class QLabel;
class QListWidget;
class QShowEvent;

namespace kf
{
namespace application
{
class AnalysisService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

class ActivityHeatmap;

/**
 * @brief B10 学习分析页：热力图 + 答题正确率趋势 + 薄弱项 + 复习统计。
 *
 * 口径写死在这里，避免界面把代理指标说成模型结论：
 *  - 热力图 = 学习/答题记录的真实聚合；
 *  - 趋势 = 每日答题正确率（掌握度只存快照，没有历史序列）；
 *  - 薄弱项 = B07 判定（证据充足且分数 < 0.55）。
 */
class StatsPage : public QWidget
{
    Q_OBJECT

public:
    explicit StatsPage(application::SubjectService *subjects,
                       application::AnalysisService *analysis,
                       QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void reloadSubjects();
    void reloadAnalysis();
    qint64 selectedSubjectId() const;

    application::SubjectService *m_subjects = nullptr;
    application::AnalysisService *m_analysis = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QComboBox *m_rangeCombo = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QLabel *m_reviewLabel = nullptr;
    QLabel *m_gapsLabel = nullptr;
    ActivityHeatmap *m_heatmap = nullptr;
    QListWidget *m_trendList = nullptr;
    QListWidget *m_weakList = nullptr;
};

} // namespace presentation
} // namespace kf
