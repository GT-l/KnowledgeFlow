#include "SubjectsPage.h"

#include "../Theme.h"
#include "../dialogs/SubjectDialog.h"
#include "../../Application/SubjectService.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace kf
{
namespace presentation
{

SubjectsPage::SubjectsPage(application::SubjectService *service, QWidget *parent)
    : QWidget(parent), m_service(service)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(32, 28, 32, 28);
    lay->setSpacing(Theme::spacingUnit() * 2);

    auto *title = new QLabel(QStringLiteral("学习主题"), this);
    title->setObjectName(QStringLiteral("pageTitle"));
    title->setFont(Theme::fontTitle());
    lay->addWidget(title);

    auto *subtitle = new QLabel(
        QStringLiteral("创建与管理学习主题；资料采集与知识整理将在后续批次接入。"), this);
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    lay->addWidget(subtitle);

    m_list = new QListWidget(this);
    m_list->setMinimumHeight(260);
    lay->addWidget(m_list, 1);

    auto *btnRow = new QHBoxLayout();
    m_createBtn = new QPushButton(QStringLiteral("新建主题"), this);
    m_createBtn->setObjectName(QStringLiteral("primary"));
    m_editBtn = new QPushButton(QStringLiteral("编辑"), this);
    m_pauseResumeBtn = new QPushButton(QStringLiteral("暂停"), this);
    m_archiveBtn = new QPushButton(QStringLiteral("归档"), this);
    m_deleteBtn = new QPushButton(QStringLiteral("删除"), this);
    m_currentBtn = new QPushButton(QStringLiteral("设为当前主题"), this);
    m_currentBtn->setObjectName(QStringLiteral("subjectsSetCurrentButton"));
    for (QPushButton *b : {m_editBtn, m_pauseResumeBtn, m_archiveBtn, m_deleteBtn, m_currentBtn})
        b->setEnabled(false); // 无选中时禁用（真实行为，不摆样子）

    btnRow->addWidget(m_createBtn);
    btnRow->addWidget(m_editBtn);
    btnRow->addWidget(m_pauseResumeBtn);
    btnRow->addWidget(m_archiveBtn);
    btnRow->addWidget(m_deleteBtn);
    btnRow->addWidget(m_currentBtn);
    btnRow->addStretch(1);
    lay->addLayout(btnRow);

    m_currentLabel = new QLabel(this);
    m_currentLabel->setObjectName(QStringLiteral("subjectsCurrentLabel"));
    lay->addWidget(m_currentLabel);

    m_errorLabel = new QLabel(this);
    m_errorLabel->setObjectName(QStringLiteral("hint"));
    m_errorLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
    m_errorLabel->setWordWrap(true);
    m_errorLabel->hide();
    lay->addWidget(m_errorLabel);

    connect(m_createBtn, &QPushButton::clicked, this, &SubjectsPage::onCreateClicked);
    connect(m_editBtn, &QPushButton::clicked, this, &SubjectsPage::onEditClicked);
    connect(m_pauseResumeBtn, &QPushButton::clicked, this, &SubjectsPage::onPauseResumeClicked);
    connect(m_archiveBtn, &QPushButton::clicked, this, &SubjectsPage::onArchiveClicked);
    connect(m_deleteBtn, &QPushButton::clicked, this, &SubjectsPage::onDeleteClicked);
    connect(m_currentBtn, &QPushButton::clicked, this, &SubjectsPage::onSetCurrentClicked);
    connect(m_list, &QListWidget::itemSelectionChanged, this, [this] {
        const bool hasSel = !m_list->selectedItems().isEmpty() && m_service != nullptr;
        for (QPushButton *b : {m_editBtn, m_pauseResumeBtn, m_archiveBtn, m_deleteBtn,
                               m_currentBtn})
            b->setEnabled(hasSel);
        if (hasSel)
        {
            bool ok = false;
            const qint64 id = selectedSubjectId(&ok);
            if (ok)
            {
                domain::Subject s;
                if (m_service && m_service->findById(id, &s).isOk())
                {
                    m_pauseResumeBtn->setText(
                        s.status == domain::SubjectStatus::Active
                            ? QStringLiteral("暂停") : QStringLiteral("恢复"));
                }
            }
        }
    });

    refresh();
}

void SubjectsPage::refresh()
{
    if (!m_service)
    {
        // FIX-04 F-26：数据层不可用时给出持续可见的原因并禁用操作，不让按钮无声失效。
        m_list->clear();
        for (QPushButton *b : {m_createBtn, m_editBtn, m_pauseResumeBtn, m_archiveBtn,
                               m_deleteBtn, m_currentBtn})
            b->setEnabled(false);
        m_currentLabel->setText(QStringLiteral("当前主题：不可用（本地数据库未打开）"));
        showError(QStringLiteral("数据不可用：本地数据库未打开，无法读取学习主题。"));
        return;
    }
    QList<domain::Subject> subjects;
    const domain::AppError err = m_service->list(&subjects);
    if (!err.isOk())
    {
        // 刷新失败不得保留过期行号映射（F-28）：先清空再报错。
        m_list->clear();
        for (QPushButton *b : {m_editBtn, m_pauseResumeBtn, m_archiveBtn, m_deleteBtn,
                               m_currentBtn})
            b->setEnabled(false);
        showError(err.userMessage());
        return;
    }
    qint64 currentId = 0;
    m_service->currentSubject(&currentId); // 读失败时保持 0：只影响标记，不阻断列表

    m_list->clear();
    QString currentName;
    for (const domain::Subject &s : subjects)
    {
        // FIX-04 F-28：主题 id 随列表项一起保存，选中时直接读取，
        // 不再「用行号回头查一遍列表」（排序变化会删错主题，且不可逆）。
        const bool isCurrent = s.id == currentId;
        if (isCurrent)
            currentName = s.name;
        auto *item = new QListWidgetItem(
            QStringLiteral("%1%2  ·  %3")
                .arg(isCurrent ? QStringLiteral("★ ") : QString(),
                     s.name, domain::subjectStatusToString(s.status)),
            m_list);
        item->setData(Qt::UserRole, s.id);
    }
    m_currentLabel->setText(currentId > 0
                                 ? QStringLiteral("当前主题：%1").arg(currentName)
                                 : QStringLiteral("当前主题：尚未设置（选中主题后点「设为当前主题」）"));
    m_errorLabel->hide();
}

void SubjectsPage::onSetCurrentClicked()
{
    bool ok = false;
    const qint64 id = selectedSubjectId(&ok);
    if (!ok || !m_service)
        return;
    const domain::AppError err = m_service->setCurrentSubject(id);
    if (!err.isOk())
    {
        showError(QStringLiteral("设置当前主题失败：%1").arg(err.userMessage()));
        return;
    }
    refresh();
    emit dataChanged();
}

void SubjectsPage::openCreateDialog()
{
    onCreateClicked();
}

void SubjectsPage::onCreateClicked()
{
    if (!m_service)
    {
        showError(QStringLiteral("数据不可用：本地数据库未打开，无法新建学习主题。"));
        return;
    }
    SubjectDialog dlg(m_service, nullptr, this);
    if (dlg.exec() == QDialog::Accepted)
    {
        refresh();
        emit dataChanged();
    }
}

void SubjectsPage::onEditClicked()
{
    bool ok = false;
    const qint64 id = selectedSubjectId(&ok);
    domain::Subject s;
    if (!ok || !m_service || !m_service->findById(id, &s).isOk())
        return;
    SubjectDialog dlg(m_service, &s, this);
    if (dlg.exec() == QDialog::Accepted)
    {
        refresh();
        emit dataChanged();
    }
}

void SubjectsPage::onPauseResumeClicked()
{
    bool ok = false;
    const qint64 id = selectedSubjectId(&ok);
    if (!ok || !m_service)
        return;
    domain::Subject s;
    if (!m_service->findById(id, &s).isOk())
        return;

    const domain::AppError err =
        (s.status == domain::SubjectStatus::Active) ? m_service->pause(id)
                                                    : m_service->resume(id);
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }
    refresh();
    emit dataChanged();
}

void SubjectsPage::onArchiveClicked()
{
    bool ok = false;
    const qint64 id = selectedSubjectId(&ok);
    if (!ok || !m_service)
        return;
    const domain::AppError err = m_service->archive(id);
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }
    refresh();
    emit dataChanged();
}

void SubjectsPage::onDeleteClicked()
{
    bool ok = false;
    const qint64 id = selectedSubjectId(&ok);
    if (!ok || !m_service)
        return;

    domain::Subject s;
    if (!m_service->findById(id, &s).isOk())
        return;

    // 删除影响（真实统计，规范：删除必须说明影响范围）
    int resources = 0, points = 0;
    const domain::AppError imp = m_service->deletionImpact(id, &resources, &points);
    if (!imp.isOk())
    {
        showError(imp.userMessage());
        return;
    }

    QMessageBox::StandardButton choice =
        QMessageBox::question(this, QStringLiteral("删除主题"),
            QStringLiteral("将永久删除主题「%1」及其全部数据：\n"
                           "· 资料 %2 份\n· 知识点 %3 个\n· 学习记录与题目\n\n"
                           "此操作不可撤销，确定删除吗？")
                .arg(s.name).arg(resources).arg(points),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (choice != QMessageBox::Yes)
        return;

    const domain::AppError err = m_service->remove(id);
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }
    refresh();
    emit dataChanged();
}

qint64 SubjectsPage::selectedSubjectId(bool *ok) const
{
    *ok = false;
    if (!m_service || m_list->selectedItems().isEmpty())
        return 0;
    // FIX-04 F-28：id 直接来自列表项自身的数据，与行号/刷新顺序无关。
    const QListWidgetItem *item = m_list->currentItem();
    if (!item)
        return 0;
    const qint64 id = item->data(Qt::UserRole).toLongLong();
    if (id <= 0)
        return 0;
    *ok = true;
    return id;
}

void SubjectsPage::showError(const QString &text)
{
    m_errorLabel->setText(text);
    m_errorLabel->show();
}

} // namespace presentation
} // namespace kf
