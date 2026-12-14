#pragma once

#include <QWidget>

class QComboBox;
class QLabel;
class QListWidget;
class QShowEvent;

namespace kf
{
namespace application
{
class StatsService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief B10 错题本页（A12）：按题目聚合的错误次数与最后作答。
 *
 * 本页是**只读视图**：错题重练走「组卷测试 → 错题强化」，不在这里偷偷改题目状态。
 */
class WrongPage : public QWidget
{
    Q_OBJECT

public:
    explicit WrongPage(application::SubjectService *subjects,
                       application::StatsService *stats,
                       QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void reloadSubjects();
    void reloadWrong();
    qint64 selectedSubjectId() const;

    application::SubjectService *m_subjects = nullptr;
    application::StatsService *m_stats = nullptr;
    QComboBox *m_subjectCombo = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QListWidget *m_list = nullptr;
};

} // namespace presentation
} // namespace kf
