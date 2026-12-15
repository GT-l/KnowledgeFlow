#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <memory>

#include "Application/BackupService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Infrastructure/Database.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/SettingsPage.h"

using namespace kf;

/**
 * @brief D01 设置页与备份/恢复界面测试（L3）。
 *
 * 验收口径：
 *  1. 最后一个占位页接入真实的 SettingsPage（备份/校验/恢复预览/恢复到新文件）；
 *  2. 服务不可用时必须明说「不可用」，不得伪装可用或伪造成功；
 *  3. 备份成功必须来自 BackupService 的真实校验结果（文件 + sidecar + 摘要），
 *     界面不自行复制数据库文件；
 *  4. 恢复只写新文件、不覆盖当前打开的数据库，并明确提示需退出应用后替换；
 *  5. 校验能区分有效 / 篡改 / 缺失三种状态。
 */
class TestSettings : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void settingsPageIsWiredAndNotPlaceholder();
    void settingsWithoutServiceStatesUnavailable();
    void backupNowCreatesVerifiedSnapshot();
    void backupRejectsEmptyDirectory();
    void verifyBackupReportsValidCorruptAndMissing();
    void previewRestoreIsReadOnly();
    void restoreToNewFileSucceedsAndExplainsSwap();
    void restoreRefusesExistingTarget();

private:
    QStringList backupFiles(const QString &dir) const;
    presentation::AppServices services();

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::BackupService> m_backup;
    QString m_dbPath;
};

void TestSettings::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_dbPath = m_dir.path() + QStringLiteral("/settings-test.db");
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-settings-test"));
    QVERIFY2(m_db->open(m_dbPath).isOk(), "test database must open");
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_backup = std::make_unique<application::BackupService>(*m_db);

    qint64 subjectId = 0;
    const domain::AppError err = m_subjects->create(QStringLiteral("备份测试主题"), QString(),
                                                    QString(), &subjectId);
    QVERIFY2(err.isOk() && subjectId > 0, qPrintable(err.message()));
}

presentation::AppServices TestSettings::services()
{
    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.backup = m_backup.get();
    svc.databasePath = m_dbPath;
    return svc;
}

QStringList TestSettings::backupFiles(const QString &dir) const
{
    return QDir(dir).entryList(QStringList{QStringLiteral("*.db")}, QDir::Files, QDir::Name);
}

void TestSettings::settingsPageIsWiredAndNotPlaceholder()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageSettings);

    auto *page = win.findChild<presentation::SettingsPage *>();
    QVERIFY2(page != nullptr, "settings page must be a real SettingsPage");
    QVERIFY(win.findChild<QWidget *>(QStringLiteral("settingsPage")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("settingsUnavailable")) == nullptr);
    QVERIFY(win.findChild<QLineEdit *>(QStringLiteral("settingsBackupDirEdit")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("settingsBackupButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("settingsRestoreButton")) != nullptr);

    QString text;
    for (const QLabel *label : page->findChildren<QLabel *>())
        text += label->text() + QLatin1Char('\n');
    QVERIFY2(!text.contains(QStringLiteral("尚未实现")), "settings must no longer be a placeholder");
    QVERIFY2(text.contains(m_dbPath), "settings must show the real database path");
    QVERIFY2(text.contains(QStringLiteral("明文不加密")), "backup encryption limit must be stated");
}

void TestSettings::settingsWithoutServiceStatesUnavailable()
{
    presentation::MainWindow win(m_subjects.get());
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageSettings);

    QLabel *unavailable = win.findChild<QLabel *>(QStringLiteral("settingsUnavailable"));
    QVERIFY2(unavailable != nullptr, "missing backup service must be stated honestly");
    QVERIFY(unavailable->text().contains(QStringLiteral("不可用")));
    QVERIFY2(win.findChild<QPushButton *>(QStringLiteral("settingsBackupButton")) == nullptr,
             "no actionable backup button when service is unavailable");
}

void TestSettings::backupNowCreatesVerifiedSnapshot()
{
    const QString backupDir = m_dir.path() + QStringLiteral("/backups-ok");
    presentation::MainWindow win(services());
    win.navigateTo(presentation::MainWindow::PageSettings);

    auto *dirEdit = win.findChild<QLineEdit *>(QStringLiteral("settingsBackupDirEdit"));
    auto *backupButton = win.findChild<QPushButton *>(QStringLiteral("settingsBackupButton"));
    auto *result = win.findChild<QLabel *>(QStringLiteral("settingsBackupResult"));
    QVERIFY(dirEdit && backupButton && result);

    dirEdit->setText(backupDir);
    backupButton->click();

    const QStringList files = backupFiles(backupDir);
    QCOMPARE(files.size(), 1);
    const QString backupPath = QDir(backupDir).filePath(files.first());
    QVERIFY2(QFile::exists(backupPath), "backup db must exist on disk");
    QVERIFY2(QFile::exists(backupPath + QStringLiteral(".kfbak.json")),
             "backup sidecar must exist next to db");
    QVERIFY(result->text().contains(QStringLiteral("备份完成并校验通过")));
    QVERIFY(result->text().contains(backupPath));
    QVERIFY(result->text().contains(QStringLiteral("SHA-256：")));
}

void TestSettings::backupRejectsEmptyDirectory()
{
    presentation::MainWindow win(services());
    win.navigateTo(presentation::MainWindow::PageSettings);
    auto *dirEdit = win.findChild<QLineEdit *>(QStringLiteral("settingsBackupDirEdit"));
    auto *backupButton = win.findChild<QPushButton *>(QStringLiteral("settingsBackupButton"));
    auto *result = win.findChild<QLabel *>(QStringLiteral("settingsBackupResult"));
    QVERIFY(dirEdit && backupButton && result);

    dirEdit->clear();
    backupButton->click();
    QVERIFY2(result->text().contains(QStringLiteral("请先填写或选择备份目录")),
             "empty directory must fail visibly, not silently");
}

void TestSettings::verifyBackupReportsValidCorruptAndMissing()
{
    const QString backupDir = m_dir.path() + QStringLiteral("/backups-verify");
    presentation::MainWindow win(services());
    win.navigateTo(presentation::MainWindow::PageSettings);
    auto *page = win.findChild<presentation::SettingsPage *>();
    auto *result = win.findChild<QLabel *>(QStringLiteral("settingsVerifyResult"));
    QVERIFY(page && result);

    auto *dirEdit = win.findChild<QLineEdit *>(QStringLiteral("settingsBackupDirEdit"));
    QVERIFY(dirEdit);
    dirEdit->setText(backupDir);
    auto *backupButton = win.findChild<QPushButton *>(QStringLiteral("settingsBackupButton"));
    QVERIFY(backupButton);
    backupButton->click();

    const QStringList files = backupFiles(backupDir);
    QCOMPARE(files.size(), 1);
    const QString backupPath = QDir(backupDir).filePath(files.first());

    QVERIFY(page->verifyBackupFile(backupPath));
    QVERIFY(result->text().contains(QStringLiteral("校验通过：备份有效")));

    // 篡改备份文件任一字节 → 必须被检出为损坏。
    QFile file(backupPath);
    QVERIFY(file.open(QIODevice::ReadWrite));
    QByteArray data = file.readAll();
    QVERIFY(data.size() > 128);
    data[64] = static_cast<char>(data.at(64) ^ 0xFF);
    file.seek(0);
    QCOMPARE(file.write(data), data.size());
    file.close();

    QVERIFY(!page->verifyBackupFile(backupPath));
    QVERIFY2(result->text().contains(QStringLiteral("损坏")) ||
                 result->text().contains(QStringLiteral("校验和不符")),
             qPrintable(result->text()));

    const QString missing = m_dir.path() + QStringLiteral("/no-such-backup.db");
    QVERIFY(!page->verifyBackupFile(missing));
    QVERIFY(result->text().contains(QStringLiteral("不存在")));
}

void TestSettings::previewRestoreIsReadOnly()
{
    const QString backupDir = m_dir.path() + QStringLiteral("/backups-preview");
    presentation::MainWindow win(services());
    win.navigateTo(presentation::MainWindow::PageSettings);
    auto *page = win.findChild<presentation::SettingsPage *>();
    auto *preview = win.findChild<QLabel *>(QStringLiteral("settingsRestorePreview"));
    auto *restoreButton = win.findChild<QPushButton *>(QStringLiteral("settingsRestoreButton"));
    QVERIFY(page && preview && restoreButton);
    QVERIFY(!restoreButton->isEnabled());

    auto *dirEdit = win.findChild<QLineEdit *>(QStringLiteral("settingsBackupDirEdit"));
    auto *backupButton = win.findChild<QPushButton *>(QStringLiteral("settingsBackupButton"));
    QVERIFY(dirEdit && backupButton);
    dirEdit->setText(backupDir);
    backupButton->click();
    const QStringList files = backupFiles(backupDir);
    QCOMPARE(files.size(), 1);
    const QString backupPath = QDir(backupDir).filePath(files.first());

    const QStringList before = QDir(m_dir.path())
                                   .entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
                                              QDir::Name);
    QVERIFY(page->previewRestoreFile(backupPath));
    QVERIFY(preview->text().contains(QStringLiteral("恢复预览：备份有效，可恢复")));
    QVERIFY(preview->text().contains(QStringLiteral("预览不会修改任何文件")));
    QVERIFY(restoreButton->isEnabled());
    QCOMPARE(page->selectedBackupPath(), backupPath);

    const QStringList after = QDir(m_dir.path())
                                  .entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
                                             QDir::Name);
    QCOMPARE(after, before);
}

void TestSettings::restoreToNewFileSucceedsAndExplainsSwap()
{
    const QString backupDir = m_dir.path() + QStringLiteral("/backups-restore");
    presentation::MainWindow win(services());
    win.navigateTo(presentation::MainWindow::PageSettings);
    auto *page = win.findChild<presentation::SettingsPage *>();
    auto *resultLabel = win.findChild<QLabel *>(QStringLiteral("settingsRestoreResult"));
    QVERIFY(page && resultLabel);

    auto *dirEdit = win.findChild<QLineEdit *>(QStringLiteral("settingsBackupDirEdit"));
    auto *backupButton = win.findChild<QPushButton *>(QStringLiteral("settingsBackupButton"));
    QVERIFY(dirEdit && backupButton);
    dirEdit->setText(backupDir);
    backupButton->click();
    const QStringList files = backupFiles(backupDir);
    QCOMPARE(files.size(), 1);
    const QString backupPath = QDir(backupDir).filePath(files.first());

    const QString target = m_dir.path() + QStringLiteral("/restored-target.db");
    QVERIFY(!QFile::exists(target));
    QVERIFY(page->restoreBackupFile(backupPath, target));
    QVERIFY(QFile::exists(target));
    QVERIFY(resultLabel->text().contains(QStringLiteral("恢复成功")));
    QVERIFY2(resultLabel->text().contains(QStringLiteral("退出应用后")),
             "restore UI must explain the manual swap step");

    // 恢复出的库真实可打开，且主题数据在（不是只看文件存在）。
    {
        infra::Database restored(QStringLiteral("kf-settings-restored-check"));
        QVERIFY2(restored.open(target).isOk(), "restored db must open");
        application::SubjectService restoredSubjects(restored);
        int count = 0;
        QList<domain::Subject> subjects;
        QVERIFY(restoredSubjects.list(&count, &subjects).isOk());
        QVERIFY2(count >= 1, "restored db must contain the backed-up subject");
    }
}

void TestSettings::restoreRefusesExistingTarget()
{
    const QString backupDir = m_dir.path() + QStringLiteral("/backups-refuse");
    presentation::MainWindow win(services());
    win.navigateTo(presentation::MainWindow::PageSettings);
    auto *page = win.findChild<presentation::SettingsPage *>();
    auto *resultLabel = win.findChild<QLabel *>(QStringLiteral("settingsRestoreResult"));
    QVERIFY(page && resultLabel);

    auto *dirEdit = win.findChild<QLineEdit *>(QStringLiteral("settingsBackupDirEdit"));
    auto *backupButton = win.findChild<QPushButton *>(QStringLiteral("settingsBackupButton"));
    QVERIFY(dirEdit && backupButton);
    dirEdit->setText(backupDir);
    backupButton->click();
    const QStringList files = backupFiles(backupDir);
    QCOMPARE(files.size(), 1);
    const QString backupPath = QDir(backupDir).filePath(files.first());

    const QString target = m_dir.path() + QStringLiteral("/existing-target.db");
    {
        QFile existing(target);
        QVERIFY(existing.open(QIODevice::WriteOnly));
        existing.write("do-not-touch");
    }

    QVERIFY(!page->restoreBackupFile(backupPath, target));
    QVERIFY(resultLabel->text().contains(QStringLiteral("恢复失败")));
    QVERIFY2(resultLabel->text().contains(QStringLiteral("已存在")),
             qPrintable(resultLabel->text()));

    QFile existing(target);
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), QByteArray("do-not-touch"));
}

QTEST_MAIN(TestSettings)
#include "test_settings.moc"
