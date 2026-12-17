#include "HomePage.h"

#include "../../Application/SubjectService.h"
#include "../Theme.h"

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace kf
{
namespace presentation
{

HomePage::HomePage(application::SubjectService *subjectService, QWidget *parent)
    : QWidget(parent), m_service(subjectService)
{
    auto *rootLay = new QVBoxLayout(this);
    rootLay->setContentsMargins(32, 28, 32, 28);
    rootLay->setSpacing(Theme::spacingUnit() * 2);

    m_greeting = new QLabel(this);
    m_greeting->setObjectName(QStringLiteral("pageTitle"));
    m_greeting->setFont(Theme::fontTitle());
    rootLay->addWidget(m_greeting);

    // ---- 快速上手：常驻卡片，解决「页面复杂、找不到重点和用法」 ----
    auto *guide = new QFrame(this);
    guide->setObjectName(QStringLiteral("quickStartCard"));
    guide->setFrameShape(QFrame::StyledPanel);
    auto *guideLay = new QVBoxLayout(guide);
    guideLay->setContentsMargins(18, 14, 18, 14);
    guideLay->setSpacing(6);

    auto *guideTitle = new QLabel(QStringLiteral("从这里开始 · 3 步拿到你要的知识"), guide);
    guideTitle->setObjectName(QStringLiteral("quickStartTitle"));
    guideTitle->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 600;"));
    guideLay->addWidget(guideTitle);

    const char *steps[] = {
        "1  若尚未创建主题，点下方「创建主题」；已有主题可跳过。",
        "2  打开「网络采集」，在页面最上方输入想了解的主题 →「分析主题与关键词」→「开始发现」。",
        "3  发现结束后，到「知识体系」确认候选知识点，再到「今日任务」开始学习。"
    };
    for (const char *step : steps)
    {
        auto *label = new QLabel(QString::fromUtf8(step), guide);
        label->setObjectName(QStringLiteral("quickStartStep"));
        label->setWordWrap(true);
        label->setFont(Theme::fontBody());
        guideLay->addWidget(label);
    }

    auto *openButton = new QPushButton(QStringLiteral("打开「网络采集」开始发现 →"), guide);
    openButton->setObjectName(QStringLiteral("homeOpenDiscoveryButton"));
    openButton->setCursor(Qt::PointingHandCursor);
    openButton->setMaximumWidth(280);
    connect(openButton, &QPushButton::clicked, this, &HomePage::requestOpenDiscovery);
    guideLay->addWidget(openButton, 0, Qt::AlignLeft);
    rootLay->addWidget(guide);

    m_contentLay = new QVBoxLayout();
    m_contentLay->setSpacing(Theme::spacingUnit());
    rootLay->addLayout(m_contentLay);
    rootLay->addStretch(1);

    rebuild();
}

void HomePage::refresh()
{
    rebuild();
}

void HomePage::rebuild()
{
    // 清空旧内容（QLayoutItem 全部移除）
    while (QLayoutItem *item = m_contentLay->takeAt(0))
    {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }
    m_emptyLabel = nullptr;
    m_errorState = nullptr;
    m_retryButton = nullptr;
    m_createButton = nullptr;
    m_subjectList = nullptr;

    const QTime now = QTime::currentTime();
    QString dayPart;
    if (now.hour() < 12)      dayPart = QStringLiteral("早上好");
    else if (now.hour() < 18) dayPart = QStringLiteral("下午好");
    else                      dayPart = QStringLiteral("晚上好");
    m_greeting->setText(QStringLiteral("%1，想知道什么？先从一个主题开始").arg(dayPart));

    auto *subjectsTitle = new QLabel(QStringLiteral("我的学习主题"), this);
    subjectsTitle->setObjectName(QStringLiteral("subjectsSectionTitle"));
    subjectsTitle->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 600;"));
    m_contentLay->addWidget(subjectsTitle);

    // ---- 主题概览（真实数据；无服务/读取失败 → 错误态，而不是空状态） ----
    if (!m_service)
    {
        renderDataError(QStringLiteral("本地数据库未打开"));
        return;
    }
    QList<domain::Subject> subjects;
    int subjectCount = 0;
    const domain::AppError err = m_service->list(&subjectCount, &subjects);
    if (!err.isOk())
    {
        // FIX-04 F-27：旧实现丢弃返回值，把数据库故障显示成「还没有学习主题」。
        renderDataError(err.userMessage());
        return;
    }

    if (subjectCount == 0)
    {
        m_emptyLabel = new QLabel(this);
        m_emptyLabel->setObjectName(QStringLiteral("pageSubtitle"));
        m_emptyLabel->setWordWrap(true);
        m_emptyLabel->setText(QStringLiteral(
            "还没有学习主题。创建后即可按上面的 3 步发现知识点、整理知识体系并生成学习计划。"));
        m_emptyLabel->setProperty("state", QStringLiteral("empty"));
        m_contentLay->addWidget(m_emptyLabel);

        m_createButton = new QPushButton(QStringLiteral("创建学习主题"), this);
        m_createButton->setObjectName(QStringLiteral("primary"));
        m_createButton->setCursor(Qt::PointingHandCursor);
        connect(m_createButton, &QPushButton::clicked,
                this, &HomePage::requestCreateSubject);
        m_contentLay->addWidget(m_createButton);
    }
    else
    {
        m_subjectList = new QListWidget(this);
        for (const domain::Subject &s : subjects)
        {
            // 状态用文字表达（UI 规范：状态不能只靠颜色）
            m_subjectList->addItem(QStringLiteral("%1（%2）")
                .arg(s.name, domain::subjectStatusToString(s.status)));
        }
        m_contentLay->addWidget(m_subjectList);

        m_createButton = new QPushButton(QStringLiteral("新建主题"), this);
        m_createButton->setObjectName(QStringLiteral("primary"));
        m_createButton->setCursor(Qt::PointingHandCursor);
        connect(m_createButton, &QPushButton::clicked,
                this, &HomePage::requestCreateSubject);
        m_contentLay->addWidget(m_createButton);
    }
}

void HomePage::renderDataError(const QString &reason)
{
    // 与空状态明确区分：objectName / state 属性 / 文案都不同，便于 UI 测试断言，
    // 也避免用户把「读不到数据」误认为「没有数据」。
    m_errorState = new QLabel(this);
    m_errorState->setObjectName(QStringLiteral("dataErrorState"));
    m_errorState->setProperty("state", QStringLiteral("error"));
    m_errorState->setWordWrap(true);
    m_errorState->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
    m_errorState->setText(QStringLiteral("读取学习主题失败：%1").arg(reason));
    m_contentLay->addWidget(m_errorState);

    m_retryButton = new QPushButton(QStringLiteral("重试"), this);
    m_retryButton->setObjectName(QStringLiteral("retryButton"));
    m_retryButton->setCursor(Qt::PointingHandCursor);
    connect(m_retryButton, &QPushButton::clicked, this, &HomePage::requestRetry);
    m_contentLay->addWidget(m_retryButton);
}

} // namespace presentation
} // namespace kf
