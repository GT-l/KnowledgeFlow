#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSqlError>
#include <QSqlQuery>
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
    void autoBackupSettingsPersistAndValidate();
    void autoBackupDisabledNeverRuns();
    void autoBackupRunsWhenDueAndNotBefore();
    void autoBackupFailureIsRecordedAndBackedOff();

private:
    QStringList backupFiles(const QString &dir) const;
    presentation::AppServices services();
    void resetSchedule();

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
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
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
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageSettings);

    QLabel *unavailable = win.findChild<QLabel *>(QStringLiteral("settingsUnavailable"));
    QVERIFY2(unavailable != nullptr, "missing backup service must be stated honestly");
    QVERIFY(unavailable->text().contains(QStringLiteral("不可用")));
    QVERIFY2(win.findChild<QPushButton *>(QStringLiteral("settingsBackupButton")) == nullptr,
             "no actionable backup button when service is unavailable");
    QVERIFY2(win.findChild<QCheckBox *>(QStringLiteral("settingsAutoBackupCheck")) == nullptr,
             "no auto backup controls when service is unavailable");
    QVERIFY2(win.findChild<QPushButton *>(QStringLiteral("settingsAutoSaveButton")) == nullptr,
             "no auto backup save button when service is unavailable");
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

void TestSettings::resetSchedule()
{
    // 清掉自动备份的全部键（含上次运行状态），让下一个用例从干净的默认状态开始。
    QSqlQuery q(m_db->acquireForCurrentThread());
    QVERIFY2(q.exec(QStringLiteral("DELETE FROM user_settings WHERE key LIKE 'backup.auto.%'")),
             qPrintable(q.lastError().text()));
}

void TestSettings::autoBackupSettingsPersistAndValidate()
{
    // 先把持久化的自动备份设置复位，避免受其他用例影响。
    resetSchedule();

    // 服务层默认值与校验：启用但缺目录、间隔越界都必须明确拒绝。
    domain::BackupSchedule schedule;
    QVERIFY(m_backup->loadSchedule(&schedule).isOk());
    QVERIFY(!schedule.enabled);
    QCOMPARE(schedule.intervalHours, 24);

    schedule.enabled = true;
    schedule.dirPath.clear();
    schedule.intervalHours = 12;
    const domain::AppError noDir = m_backup->saveSchedule(schedule);
    QVERIFY(!noDir.isOk());
    QVERIFY2(noDir.message().contains(QStringLiteral("备份目录")), qPrintable(noDir.message()));

    schedule.dirPath = m_dir.path() + QStringLiteral("/backups-auto-cfg");
    schedule.intervalHours = 0;
    const domain::AppError tooSmall = m_backup->saveSchedule(schedule);
    QVERIFY(!tooSmall.isOk());
    QVERIFY2(tooSmall.message().contains(QStringLiteral("1–168")), qPrintable(tooSmall.message()));

    schedule.intervalHours = 169;
    QVERIFY(!m_backup->saveSchedule(schedule).isOk());

    // 非法保存不得留下半套设置。
    domain::BackupSchedule persisted;
    QVERIFY(m_backup->loadSchedule(&persisted).isOk());
    QVERIFY(!persisted.enabled);

    // 界面保存：勾选启用 + 48 小时 + 目录。
    presentation::MainWindow win(services());
    win.navigateTo(presentation::MainWindow::PageSettings);
    auto *page = win.findChild<presentation::SettingsPage *>();
    auto *check = win.findChild<QCheckBox *>(QStringLiteral("settingsAutoBackupCheck"));
    auto *spin = win.findChild<QSpinBox *>(QStringLiteral("settingsAutoIntervalSpin"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("settingsAutoStatus"));
    auto *dirEdit = win.findChild<QLineEdit *>(QStringLiteral("settingsBackupDirEdit"));
    QVERIFY(page && check && spin && status && dirEdit);
    QVERIFY2(status->text().contains(QStringLiteral("未启用")), qPrintable(status->text()));

    dirEdit->setText(schedule.dirPath);
    check->setChecked(true);
    spin->setValue(48);
    QVERIFY(page->saveAutoBackupSettings());
    QVERIFY2(status->text().contains(QStringLiteral("自动备份已启用")), qPrintable(status->text()));
    QVERIFY(status->text().contains(QStringLiteral("48")));

    domain::BackupSchedule saved;
    QVERIFY(m_backup->loadSchedule(&saved).isOk());
    QVERIFY(saved.enabled);
    QCOMPARE(saved.intervalHours, 48);
    QCOMPARE(saved.dirPath, schedule.dirPath);
    QVERIFY(saved.lastAttemptAt.isEmpty());

    // 纯判定：从未尝试 = 到期；未到间隔 = 否；到点 = 是。
    const QDateTime now = QDateTime::fromString(QStringLiteral("2026-12-15T10:00:00.000Z"),
                                                Qt::ISODateWithMs);
    QVERIFY(now.isValid());
    QVERIFY(m_backup->isDue(saved, now));
    saved.lastAttemptAt = QStringLiteral("2026-12-15T08:00:00.000Z");
    QVERIFY(!m_backup->isDue(saved, now)); // 2 小时 < 48 小时
    saved.lastAttemptAt = QStringLiteral("2026-12-13T10:01:00.000Z");
    QVERIFY(!m_backup->isDue(saved, now)); // 47 小时 59 分 < 48 小时
    saved.lastAttemptAt = QStringLiteral("2026-12-13T10:00:00.000Z");
    QVERIFY(m_backup->isDue(saved, now)); // 正好 48 小时
    saved.enabled = false;
    QVERIFY(!m_backup->isDue(saved, now)); // 未启用即便到点也不跑

    resetSchedule();
}

void TestSettings::autoBackupDisabledNeverRuns()
{
    resetSchedule();
    domain::BackupSchedule schedule;
    schedule.enabled = false;
    schedule.dirPath = m_dir.path() + QStringLiteral("/backups-auto-off");
    schedule.intervalHours = 1;
    QVERIFY(m_backup->saveSchedule(schedule).isOk());

    presentation::MainWindow win(services());
    win.navigateTo(presentation::MainWindow::PageSettings);
    auto *page = win.findChild<presentation::SettingsPage *>();
    auto *status = win.findChild<QLabel *>(QStringLiteral("settingsAutoStatus"));
    auto *check = win.findChild<QCheckBox *>(QStringLiteral("settingsAutoBackupCheck"));
    QVERIFY(page && status && check);
    QVERIFY(!check->isChecked());
    QVERIFY2(status->text().contains(QStringLiteral("未启用")), qPrintable(status->text()));

    const QDateTime now = QDateTime::fromString(QStringLiteral("2026-12-15T10:00:00.000Z"),
                                                Qt::ISODateWithMs);
    QVERIFY(!page->runAutoBackupIfDue(now));
    QVERIFY2(!QDir(schedule.dirPath).exists(), "disabled auto backup must not create the dir");
    QVERIFY(status->text().contains(QStringLiteral("未启用")));

    resetSchedule();
}

void TestSettings::autoBackupRunsWhenDueAndNotBefore()
{
    resetSchedule();

    domain::BackupSchedule schedule;
    schedule.enabled = true;
    schedule.dirPath = m_dir.path() + QStringLiteral("/backups-auto-run");
    schedule.intervalHours = 2;
    QVERIFY(m_backup->saveSchedule(schedule).isOk());

    presentation::MainWindow win(services());
    win.navigateTo(presentation::MainWindow::PageSettings);
    auto *page = win.findChild<presentation::SettingsPage *>();
    auto *status = win.findChild<QLabel *>(QStringLiteral("settingsAutoStatus"));
    auto *check = win.findChild<QCheckBox *>(QStringLiteral("settingsAutoBackupCheck"));
    auto *spin = win.findChild<QSpinBox *>(QStringLiteral("settingsAutoIntervalSpin"));
    auto *dirEdit = win.findChild<QLineEdit *>(QStringLiteral("settingsBackupDirEdit"));
    QVERIFY(page && status && check && spin && dirEdit);
    // 打开页面即恢复已保存的设置（不是每次都要重新勾选）。
    QVERIFY(check->isChecked());
    QCOMPARE(spin->value(), 2);
    QCOMPARE(dirEdit->text(), schedule.dirPath);

    const QDateTime t0 = QDateTime::fromString(QStringLiteral("2026-12-15T10:00:00.000Z"),
                                               Qt::ISODateWithMs);
    QVERIFY(page->runAutoBackupIfDue(t0));
    const QStringList first = backupFiles(schedule.dirPath);
    QCOMPARE(first.size(), 1);
    const QString firstPath = QDir(schedule.dirPath).filePath(first.first());
    domain::BackupMeta meta;
    domain::BackupStatus verifyStatus = domain::BackupStatus::Missing;
    QVERIFY(m_backup->verify(firstPath, &meta, &verifyStatus).isOk());
    QCOMPARE(verifyStatus, domain::BackupStatus::Valid);
    QVERIFY2(meta.kind == domain::BackupKind::Auto,
             "scheduled backup must be marked auto in sidecar");
    QVERIFY2(status->text().contains(QStringLiteral("自动备份完成")), qPrintable(status->text()));
    QVERIFY(status->text().contains(firstPath));
    QVERIFY(status->text().contains(QStringLiteral("上次成功：2026-12-15T10:00:00.000Z")));

    domain::BackupSchedule after;
    QVERIFY(m_backup->loadSchedule(&after).isOk());
    QCOMPARE(after.lastAttemptAt, QStringLiteral("2026-12-15T10:00:00.000Z"));
    QCOMPARE(after.lastSuccessAt, QStringLiteral("2026-12-15T10:00:00.000Z"));
    QVERIFY(after.lastError.isEmpty());

    // 1 小时后未到期：不产生新备份。
    QVERIFY(!page->runAutoBackupIfDue(t0.addSecs(3600)));
    QCOMPARE(backupFiles(schedule.dirPath).size(), 1);

    // 正好 2 小时：到期，再备份一次。
    QVERIFY(page->runAutoBackupIfDue(t0.addSecs(2 * 3600)));
    QCOMPARE(backupFiles(schedule.dirPath).size(), 2);
    domain::BackupSchedule after2;
    QVERIFY(m_backup->loadSchedule(&after2).isOk());
    QCOMPARE(after2.lastSuccessAt, QStringLiteral("2026-12-15T12:00:00.000Z"));

    resetSchedule();
}

void TestSettings::autoBackupFailureIsRecordedAndBackedOff()
{
    resetSchedule();

    // 用一个普通文件挡住备份目录的父路径，使创建目录必然失败（真实文件系统错误，非桩）。
    const QString blocker = m_dir.path() + QStringLiteral("/auto-blocker");
    {
        QFile f(blocker);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("blocker");
    }
    const QString badDir = blocker + QStringLiteral("/sub");

    domain::BackupSchedule schedule;
    schedule.enabled = true;
    schedule.dirPath = badDir;
    schedule.intervalHours = 1;
    QVERIFY(m_backup->saveSchedule(schedule).isOk());

    presentation::MainWindow win(services());
    win.navigateTo(presentation::MainWindow::PageSettings);
    auto *page = win.findChild<presentation::SettingsPage *>();
    auto *status = win.findChild<QLabel *>(QStringLiteral("settingsAutoStatus"));
    QVERIFY(page && status);

    const QDateTime t0 = QDateTime::fromString(QStringLiteral("2026-12-15T10:00:00.000Z"),
                                               Qt::ISODateWithMs);
    QVERIFY2(page->runAutoBackupIfDue(t0), "due auto backup must be attempted even if it fails");
    QVERIFY(!QDir(badDir).exists());
    QVERIFY2(status->text().contains(QStringLiteral("自动备份失败")), qPrintable(status->text()));

    domain::BackupSchedule failed;
    QVERIFY(m_backup->loadSchedule(&failed).isOk());
    QVERIFY(failed.lastError.contains(QStringLiteral("无法创建备份目录")));
    QCOMPARE(failed.lastAttemptAt, QStringLiteral("2026-12-15T10:00:00.000Z"));
    QVERIFY(failed.lastSuccessAt.isEmpty()); // 失败不得写成成功

    // 退避：半个小时后未到期，不重试（不刷屏）。
    QVERIFY(!page->runAutoBackupIfDue(t0.addSecs(30 * 60)));
    domain::BackupSchedule still;
    QVERIFY(m_backup->loadSchedule(&still).isOk());
    QCOMPARE(still.lastAttemptAt, QStringLiteral("2026-12-15T10:00:00.000Z"));

    // 修好目录，1 小时后重试 → 成功并清空上次失败原因。
    schedule.dirPath = m_dir.path() + QStringLiteral("/backups-auto-fixed");
    QVERIFY(m_backup->saveSchedule(schedule).isOk());
    QVERIFY(page->runAutoBackupIfDue(t0.addSecs(3600)));
    QCOMPARE(backupFiles(schedule.dirPath).size(), 1);

    domain::BackupSchedule recovered;
    QVERIFY(m_backup->loadSchedule(&recovered).isOk());
    QVERIFY(recovered.lastError.isEmpty());
    QCOMPARE(recovered.lastSuccessAt, QStringLiteral("2026-12-15T11:00:00.000Z"));
    QVERIFY2(status->text().contains(QStringLiteral("自动备份完成")), qPrintable(status->text()));

    resetSchedule();
}

QTEST_MAIN(TestSettings)
#include "test_settings.moc"
