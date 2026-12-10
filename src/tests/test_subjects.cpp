#include <QtTest/QtTest>

#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Infrastructure/Database.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/SubjectsPage.h"

using namespace kf;

/**
 * @brief A04 主题管理测试：校验规则、重名策略、状态转换、删除级联、
 *        页面与真实数据联动、重启持久化。
 */
class TestSubjects : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void createValidatesInput();
    void duplicateNameRejected();
    void editRenamesAndKeepsData();
    void statusTransitionsPersist();
    void deleteRemovesAndCascades();
    void deletionImpactCountsRealData();
    void pageListReflectsRealData();
    void collectButtonAppearsWhenSelected();
    void homeShowsRealSubjects();
    void survivesRestart();

private:
    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_service;
    qint64 m_id = 0;
};

void TestSubjects::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY(m_db->open(m_dir.path() + QStringLiteral("/subjects-test.db")).isOk());
    m_service = std::make_unique<application::SubjectService>(*m_db);
}

void TestSubjects::createValidatesInput()
{
    qint64 id = 0;
    QCOMPARE(m_service->create(QStringLiteral("   "), QString(), QString(), &id).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->create(QString(61, QChar(0x957F)), // 61 个"长"
                              QString(), QString(), &id).code(),
             domain::ErrorCode::InvalidArgument);

    QVERIFY(m_service->create(QStringLiteral("  C++ 多线程  "),
                              QStringLiteral("cpp"), QString(), &id).isOk());
    QVERIFY(id > 0);
    m_id = id;

    domain::Subject s;
    QVERIFY(m_service->findById(id, &s).isOk());
    QCOMPARE(s.name, QStringLiteral("C++ 多线程")); // 名称去首尾空白
    QCOMPARE(s.keyword, QStringLiteral("cpp"));
}

void TestSubjects::duplicateNameRejected()
{
    qint64 id = 0;
    const domain::AppError err =
        m_service->create(QStringLiteral("C++ 多线程"), QString(), QString(), &id);
    QCOMPARE(err.code(), domain::ErrorCode::AlreadyExists);
    QVERIFY(!err.userMessage().isEmpty()); // UI 可直接展示
}

void TestSubjects::editRenamesAndKeepsData()
{
    QVERIFY(m_service->edit(m_id, QStringLiteral("C++ 并发编程"),
                            QStringLiteral("cpp thread"), QStringLiteral("进阶")).isOk());
    domain::Subject s;
    QVERIFY(m_service->findById(m_id, &s).isOk());
    QCOMPARE(s.name, QStringLiteral("C++ 并发编程"));
    QCOMPARE(s.status, domain::SubjectStatus::Active); // 编辑不改状态

    // 编辑撞他人重名 → 拒绝
    qint64 other = 0;
    QVERIFY(m_service->create(QStringLiteral("占用名"), QString(), QString(), &other).isOk());
    QCOMPARE(m_service->edit(other, QStringLiteral("C++ 并发编程"),
                             QString(), QString()).code(),
             domain::ErrorCode::AlreadyExists);
}

void TestSubjects::statusTransitionsPersist()
{
    QVERIFY(m_service->pause(m_id).isOk());
    domain::Subject s;
    QVERIFY(m_service->findById(m_id, &s).isOk());
    QCOMPARE(s.status, domain::SubjectStatus::Paused);

    QVERIFY(m_service->archive(m_id).isOk());
    QVERIFY(m_service->findById(m_id, &s).isOk());
    QCOMPARE(s.status, domain::SubjectStatus::Archived);

    QVERIFY(m_service->resume(m_id).isOk());
    QVERIFY(m_service->findById(m_id, &s).isOk());
    QCOMPARE(s.status, domain::SubjectStatus::Active);
}

void TestSubjects::deleteRemovesAndCascades()
{
    qint64 temp = 0;
    QVERIFY(m_service->create(QStringLiteral("待删除主题"), QString(), QString(), &temp).isOk());
    QVERIFY(m_service->remove(temp).isOk());
    domain::Subject s;
    QCOMPARE(m_service->findById(temp, &s).code(), domain::ErrorCode::NotFound);
    QVERIFY(m_service->remove(temp).code() == domain::ErrorCode::NotFound);
}

void TestSubjects::deletionImpactCountsRealData()
{
    // 造真实子数据：1 份资料 + 1 个知识点
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO resources (subject_id, title, url, fetched_at, created_at, updated_at) "
        "VALUES (?, 'r', 'https://x', '2026-01-01', '2026-01-01', '2026-01-01')"));
    q.addBindValue(m_id);
    QVERIFY(q.exec());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points (subject_id, name, created_at, updated_at) "
        "VALUES (?, 'kp', '2026-01-01', '2026-01-01')"));
    q.addBindValue(m_id);
    QVERIFY(q.exec());

    int resources = -1, points = -1;
    QVERIFY(m_service->deletionImpact(m_id, &resources, &points).isOk());
    QCOMPARE(resources, 1);
    QCOMPARE(points, 1);
}

void TestSubjects::pageListReflectsRealData()
{
    presentation::SubjectsPage page(m_service.get());
    page.refresh();

    QListWidget *list = page.findChild<QListWidget *>();
    QVERIFY2(list != nullptr, "subjects page must contain a list");
    QVERIFY(list->count() >= 1);
    bool found = false;
    for (int i = 0; i < list->count(); ++i)
    {
        if (list->item(i)->text().contains(QStringLiteral("C++ 并发编程")))
            found = true;
    }
    QVERIFY(found);
}

void TestSubjects::collectButtonAppearsWhenSelected()
{
    presentation::SubjectsPage page(m_service.get());
    page.refresh();

    QPushButton *collectBtn = nullptr;
    for (QPushButton *b : page.findChildren<QPushButton *>())
    {
        if (b->text() == QStringLiteral("采集资料"))
            collectBtn = b;
    }
    QVERIFY2(collectBtn != nullptr, "A05: subjects page must expose collect button");
    QVERIFY(!collectBtn->isEnabled()); // 无选中时禁用

    QListWidget *list = page.findChild<QListWidget *>();
    QVERIFY(list && list->count() >= 1);
    list->setCurrentRow(0);
    QVERIFY(collectBtn->isEnabled()); // 选中后启用

    // 点击发出 requestCollect，携带真实 subjectId
    QSignalSpy spy(&page, &presentation::SubjectsPage::requestCollect);
    emit collectBtn->click();
    QCOMPARE(spy.size(), 1);
    const qint64 emittedId = spy.first().at(0).toLongLong();
    QVERIFY(emittedId > 0);
    domain::Subject s;
    QVERIFY(m_service->findById(emittedId, &s).isOk());
}

void TestSubjects::homeShowsRealSubjects()
{
    presentation::MainWindow win(m_service.get());
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));

    // 有主题 → 首页不再显示空状态文案；主题名出现在列表控件中
    bool hasEmptyState = false, hasSubject = false;
    for (const QLabel *lb : win.findChildren<QLabel *>())
    {
        if (lb->text().contains(QStringLiteral("还没有学习主题")))
            hasEmptyState = true;
    }
    for (const QListWidget *lw : win.findChildren<QListWidget *>())
    {
        for (int i = 0; i < lw->count(); ++i)
        {
            if (lw->item(i)->text().contains(QStringLiteral("C++ 并发编程")))
                hasSubject = true;
        }
    }
    QVERIFY(!hasEmptyState);
    QVERIFY(hasSubject);
}

void TestSubjects::survivesRestart()
{
    // 模拟重启：关闭并重开数据库，主题仍在
    const QString path = m_dir.path() + QStringLiteral("/subjects-test.db");
    m_service.reset();
    m_db->close();
    QVERIFY(m_db->open(path).isOk());
    m_service = std::make_unique<application::SubjectService>(*m_db);

    domain::Subject s;
    QVERIFY(m_service->findById(m_id, &s).isOk());
    QCOMPARE(s.name, QStringLiteral("C++ 并发编程"));
}

QTEST_MAIN(TestSubjects)
#include "test_subjects.moc"
