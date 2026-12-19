#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTemporaryDir>
#include <memory>

#include "Application/ImportService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Import.h"
#include "Domain/Subject.h"
#include "Infrastructure/Database.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/ImportPage.h"

using namespace kf;

/**
 * @brief D02 资料导入界面测试（L3）。
 *
 * 验收口径：
 *  1. 「资料导入」页接入 C01–C03 ImportService（不自解析、不自写库）；
 *  2. 成功/失败/重复逐条如实显示，失败原因来自服务层落库信息；
 *  3. 任务列表来自落库状态；重试/取消走服务接口；
 *  4. 服务不可用、归档主题等场景诚实失败，不伪装成功。
 */
class TestImportUi : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void importPageIsWiredAndNavigable();
    void importPageStatesUnavailable();
    void importFilesSucceedsAndListsJob();
    void importFailureShowsPersistedReasonThenRetryFailsAgain();
    void duplicateImportIsLabelledInList();
    void cancelQueuedJobFromList();
    void archivedSubjectImportFailsHonestly();

private:
    QString writeFile(const QString &name, const QByteArray &content) const;
    qint64 newSubject(const QString &name);
    presentation::AppServices services();

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::ImportService> m_import;
    qint64 m_subjectId = 0;
};

void TestImportUi::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-import-ui-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/import-ui-test.db")).isOk(),
             "test database must open");
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_import = std::make_unique<application::ImportService>(*m_db);
    m_subjectId = newSubject(QStringLiteral("导入界面主题"));
    QVERIFY(m_subjectId > 0);
}

presentation::AppServices TestImportUi::services()
{
    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.import = m_import.get();
    return svc;
}

QString TestImportUi::writeFile(const QString &name, const QByteArray &content) const
{
    const QString path = m_dir.path() + QLatin1Char('/') + name;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return QString();
    f.write(content);
    f.close();
    return path;
}

qint64 TestImportUi::newSubject(const QString &name)
{
    qint64 id = 0;
    const domain::AppError err = m_subjects->create(name, QString(), QString(), &id);
    return err.isOk() ? id : 0;
}

void TestImportUi::importPageIsWiredAndNavigable()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    const QList<QPushButton *> navButtons =
        win.findChildren<QPushButton *>(QStringLiteral("navItem"));
    QCOMPARE(navButtons.size(), 16);
    bool foundImportNav = false;
    for (QPushButton *btn : navButtons)
        if (btn->text() == QStringLiteral("资料导入"))
            foundImportNav = true;
    QVERIFY2(foundImportNav, "sidebar must offer 资料导入");

    win.navigateTo(presentation::MainWindow::PageImport);
    auto *page = win.findChild<presentation::ImportPage *>();
    QVERIFY2(page != nullptr, "import page must be a real ImportPage");
    QVERIFY(win.findChild<QWidget *>(QStringLiteral("importPage")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("importUnavailable")) == nullptr);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("importSubjectCombo"));
    QVERIFY(combo != nullptr);
    QVERIFY2(combo->findData(m_subjectId) >= 0, "import page must list real subjects");
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("importChooseButton")) != nullptr);
    QVERIFY(win.findChild<QListWidget *>(QStringLiteral("importJobList")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("importRetryButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("importCancelButton")) != nullptr);
}

void TestImportUi::importPageStatesUnavailable()
{
    presentation::MainWindow win(m_subjects.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageImport);

    QLabel *unavailable = win.findChild<QLabel *>(QStringLiteral("importUnavailable"));
    QVERIFY2(unavailable != nullptr, "missing import service must be stated honestly");
    QVERIFY(unavailable->text().contains(QStringLiteral("不可用")));
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("importChooseButton")) == nullptr);
}

void TestImportUi::importFilesSucceedsAndListsJob()
{
    const QString path = writeFile(QStringLiteral("notes.md"),
                                   QByteArray("# 互斥锁\n\n线程同步依赖互斥锁保护共享数据，避免数据竞争。\n"));
    QVERIFY(!path.isEmpty());

    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageImport);
    auto *page = win.findChild<presentation::ImportPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("importSubjectCombo"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("importStatus"));
    auto *list = win.findChild<QListWidget *>(QStringLiteral("importJobList"));
    QVERIFY(page && combo && status && list);
    combo->setCurrentIndex(combo->findData(m_subjectId));

    QCOMPARE(page->importFiles(QStringList{path}), 1);
    QVERIFY2(status->text().contains(QStringLiteral("成功 1，失败 0")), qPrintable(status->text()));
    QVERIFY(status->text().contains(QStringLiteral("完成：notes.md")));
    QCOMPARE(list->count(), 1);
    const QString row = list->item(0)->text();
    QVERIFY2(row.contains(QStringLiteral("已完成")), qPrintable(row));
    QVERIFY(row.contains(QStringLiteral("notes.md")));
    QVERIFY(row.contains(QStringLiteral("资料 #")));

    QList<domain::ImportJob> jobs;
    QVERIFY(m_import->list(m_subjectId, &jobs).isOk());
    QVERIFY(!jobs.isEmpty());
    bool sawCompleted = false;
    for (const domain::ImportJob &job : jobs)
        if (job.fileName == QStringLiteral("notes.md") && job.resourceId > 0
            && job.state == domain::ImportState::Completed)
            sawCompleted = true;
    QVERIFY(sawCompleted);
}

void TestImportUi::importFailureShowsPersistedReasonThenRetryFailsAgain()
{
    const QString path = writeFile(QStringLiteral("blank.txt"), QByteArray("   \n\t\n"));
    QVERIFY(!path.isEmpty());

    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageImport);
    auto *page = win.findChild<presentation::ImportPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("importSubjectCombo"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("importStatus"));
    auto *list = win.findChild<QListWidget *>(QStringLiteral("importJobList"));
    QVERIFY(page && combo && status && list);
    combo->setCurrentIndex(combo->findData(m_subjectId));

    QCOMPARE(page->importFiles(QStringList{path}), 0);
    QVERIFY2(status->text().contains(QStringLiteral("成功 0，失败 1")), qPrintable(status->text()));
    QVERIFY(status->text().contains(QStringLiteral("失败：blank.txt")));
    int rowIndex = -1;
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->text().contains(QStringLiteral("blank.txt")))
            rowIndex = i;
    QVERIFY2(rowIndex >= 0, "failed job must appear in the list");
    const QString row = list->item(rowIndex)->text();
    QVERIFY2(row.contains(QStringLiteral("失败")), qPrintable(row));
    QVERIFY2(row.contains(QStringLiteral("原因：")), qPrintable(row));
    const qint64 jobId = list->item(rowIndex)->data(Qt::UserRole).toLongLong();

    // 选中该任务重试：源文件本身仍失败，必须如实显示「仍失败」并累计尝试次数。
    list->setCurrentRow(rowIndex);
    QVERIFY(!page->retrySelected());
    QVERIFY2(status->text().contains(QStringLiteral("仍失败")), qPrintable(status->text()));
    domain::ImportJob job;
    QVERIFY(m_import->find(jobId, &job).isOk());
    QCOMPARE(job.attempts, 2);
    QCOMPARE(job.state, domain::ImportState::Failed);
}

void TestImportUi::duplicateImportIsLabelledInList()
{
    const QString path = writeFile(QStringLiteral("dup.txt"),
                                   QByteArray("重复导入验证正文，包含若干可提取的术语。"));
    QVERIFY(!path.isEmpty());

    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageImport);
    auto *page = win.findChild<presentation::ImportPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("importSubjectCombo"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("importStatus"));
    auto *list = win.findChild<QListWidget *>(QStringLiteral("importJobList"));
    QVERIFY(page && combo && status && list);
    combo->setCurrentIndex(combo->findData(m_subjectId));

    QCOMPARE(page->importFiles(QStringList{path}), 1);
    QCOMPARE(page->importFiles(QStringList{path}), 1);
    QVERIFY2(status->text().contains(QStringLiteral("重复内容")), qPrintable(status->text()));

    bool sawDuplicateRow = false;
    for (int i = 0; i < list->count(); ++i)
    {
        if (list->item(i)->text().contains(QStringLiteral("重复内容"))
            && list->item(i)->text().contains(QStringLiteral("dup.txt")))
            sawDuplicateRow = true;
    }
    QVERIFY2(sawDuplicateRow, "duplicate import must be labelled, not disguised as new resource");
}

void TestImportUi::cancelQueuedJobFromList()
{
    const QString path = writeFile(QStringLiteral("queued.txt"),
                                   QByteArray("排队任务正文，用于验证取消。"));
    QVERIFY(!path.isEmpty());

    qint64 jobId = 0;
    QVERIFY(m_import->enqueue(m_subjectId, path, &jobId).isOk());
    QVERIFY(jobId > 0);

    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageImport);
    auto *page = win.findChild<presentation::ImportPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("importSubjectCombo"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("importStatus"));
    auto *list = win.findChild<QListWidget *>(QStringLiteral("importJobList"));
    QVERIFY(page && combo && status && list);
    combo->setCurrentIndex(combo->findData(m_subjectId));
    page->reloadJobs();

    int row = -1;
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->data(Qt::UserRole).toLongLong() == jobId)
            row = i;
    QVERIFY2(row >= 0, "queued job must appear in the list");
    list->setCurrentRow(row);
    QVERIFY(page->cancelSelected());
    QVERIFY2(status->text().contains(QStringLiteral("已取消")), qPrintable(status->text()));

    domain::ImportJob job;
    QVERIFY(m_import->find(jobId, &job).isOk());
    QCOMPARE(job.state, domain::ImportState::Cancelled);
}

void TestImportUi::archivedSubjectImportFailsHonestly()
{
    const qint64 archivedId = newSubject(QStringLiteral("归档导入主题"));
    QVERIFY(archivedId > 0);
    QVERIFY(m_subjects->archive(archivedId).isOk());
    const QString path = writeFile(QStringLiteral("archived.txt"),
                                   QByteArray("归档主题不应允许写入的正文。"));
    QVERIFY(!path.isEmpty());

    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageImport);
    auto *page = win.findChild<presentation::ImportPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("importSubjectCombo"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("importStatus"));
    QVERIFY(page && combo && status);
    const int idx = combo->findData(archivedId);
    QVERIFY(idx >= 0);
    QVERIFY2(combo->itemText(idx).contains(QStringLiteral("已归档")),
             "archived subject must be labelled in the selector");
    combo->setCurrentIndex(idx);

    QCOMPARE(page->importFiles(QStringList{path}), 0);
    QVERIFY2(status->text().contains(QStringLiteral("成功 0，失败 1")), qPrintable(status->text()));
    QVERIFY(status->text().contains(QStringLiteral("失败：archived.txt")));
}

QTEST_MAIN(TestImportUi)
#include "test_import_ui.moc"
