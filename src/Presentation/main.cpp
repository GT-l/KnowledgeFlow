#include <QApplication>
#include <QCoreApplication>
#include <QMessageBox>

#include "Application/KnowledgeService.h"
#include "Application/SubjectService.h"
#include "Domain/AppError.h"
#include "Domain/AppPaths.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/Logger.h"
#include "Presentation/MainWindow.h"
#include "Presentation/Theme.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(kf::domain::AppPaths::organizationName());
    QCoreApplication::setApplicationName(kf::domain::AppPaths::applicationName());
    kf::presentation::Theme::apply();

    // ---- 日志初始化（失败不阻断：退化为 stderr） ----
    const QString logDir = kf::domain::AppPaths::logDir();
    kf::infra::Logger::init(logDir);
    kf::infra::Logger::info(QStringLiteral("app"),
        QStringLiteral("KnowledgeFlow starting, logDir=%1").arg(logDir));

    // ---- 数据库打开：失败必须可见，不静默继续 ----
    static kf::infra::Database db;
    const QString dbPath = kf::infra::Database::defaultDatabasePath();
    const kf::domain::AppError dbErr = db.open(dbPath);
    if (dbErr.isOk())
    {
        kf::infra::Logger::info(QStringLiteral("db"),
            QStringLiteral("opened %1 (schemaVersion=%2)")
                .arg(dbPath).arg(db.schemaVersion()));
    }
    else
    {
        kf::infra::Logger::error(QStringLiteral("db"),
            QStringLiteral("open failed: %1 (%2)").arg(dbPath, dbErr.message()));
        QMessageBox::warning(nullptr,
            QObject::tr("数据库初始化失败"),
            QObject::tr("无法打开本地数据库，已保存的数据不可用。\n路径：%1\n原因：%2\n"
                        "请检查磁盘空间与目录权限后重试。")
                .arg(dbPath, dbErr.userMessage()));
    }

    // ---- 主窗口（A03/A04） ----
    kf::application::SubjectService subjects(db);
    kf::application::KnowledgeService knowledge(db);
    kf::presentation::MainWindow window(dbErr.isOk() ? &subjects : nullptr,
                                        dbErr.isOk() ? &knowledge : nullptr);
    window.show();

    const int rc = app.exec();
    kf::infra::Logger::info(QStringLiteral("app"),
        QStringLiteral("KnowledgeFlow exited with code %1").arg(rc));
    return rc;
}
