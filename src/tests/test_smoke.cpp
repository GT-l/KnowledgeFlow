#include <QtTest/QtTest>

#include <QDate>
#include <QFile>
#include <QTemporaryDir>

#include "Domain/AppError.h"
#include "Domain/AppPaths.h"
#include "Infrastructure/Config.h"
#include "Infrastructure/Logger.h"

using namespace kf;

/**
 * @brief A01 冒烟测试：骨架内每个已交付件的最小可验证行为。
 *
 * 范围严格限定 A01（AppPaths / AppError / Logger / Config）。
 * 不测业务——业务还不存在；A02 起按批次追加对应测试文件。
 */
class TestSmoke : public QObject
{
    Q_OBJECT

private slots:
    // ---- AppPaths ----
    void appPathsOverrideControlsDerivatives();
    void appPathsDefaultContainsAppName();

    // ---- AppError ----
    void appErrorOkAndExplicitBool();
    void appErrorUserMessages();

    // ---- Logger ----
    void loggerWritesAndReadsBackTodayFile();

    // ---- Config ----
    void configExplicitFileRoundTrip();
    void configMissingKeyReturnsDefault();

private:
    QTemporaryDir m_temp; // 每个用例共用一个随机目录，测试互不污染用户真实目录
};

void TestSmoke::appPathsOverrideControlsDerivatives()
{
    const QString root = m_temp.path();
    domain::AppPaths::setOverrideRoot(root);
    QCOMPARE(domain::AppPaths::root(), root);
    QCOMPARE(domain::AppPaths::logDir(), root + QStringLiteral("/log"));
    QCOMPARE(domain::AppPaths::dataDir(), root + QStringLiteral("/data"));
    domain::AppPaths::clearOverrideRoot();
    QVERIFY(!domain::AppPaths::root().startsWith(m_temp.path()));
}

void TestSmoke::appPathsDefaultContainsAppName()
{
    QVERIFY(domain::AppPaths::root().contains(
        domain::AppPaths::applicationName()));
    QVERIFY(!domain::AppPaths::root().isEmpty());
}

void TestSmoke::appErrorOkAndExplicitBool()
{
    const domain::AppError ok = domain::AppError::ok();
    QVERIFY(ok.isOk());
    QVERIFY(!ok); // explicit operator bool：error 为真，ok 为假

    const domain::AppError err(domain::ErrorCode::DatabaseError,
                               QStringLiteral("unit test failure"));
    QVERIFY(!err.isOk());
    QVERIFY(static_cast<bool>(err));
    QCOMPARE(err.code(), domain::ErrorCode::DatabaseError);
    QCOMPARE(err.message(), QStringLiteral("unit test failure"));
}

void TestSmoke::appErrorUserMessages()
{
    QCOMPARE(domain::AppError().userMessage(), QString());
    QCOMPARE(domain::AppError(domain::ErrorCode::DatabaseError, QString()).userMessage(),
             QStringLiteral("本地数据库读写失败"));
    // LlmUnavailable 静默回落：用户不可见文案（0003 方案铁律 2）
    QCOMPARE(domain::AppError(domain::ErrorCode::LlmUnavailable, QString()).userMessage(),
             QString());
}

void TestSmoke::loggerWritesAndReadsBackTodayFile()
{
    const QString logDir = m_temp.path() + QStringLiteral("/kf-log");
    infra::Logger::init(logDir);
    infra::Logger::info(QStringLiteral("test"),
                        QStringLiteral("smoke message %1").arg(42));

    const QStringList lines = infra::Logger::recentLines();
    QVERIFY(!lines.isEmpty());
    bool found = false;
    for (const QString &line : lines)
    {
        if (line.contains(QStringLiteral("smoke message 42")))
        {
            found = true;
            QVERIFY(line.contains(QStringLiteral("[INFO ]")));
            QVERIFY(line.contains(QStringLiteral("[test]")));
        }
    }
    QVERIFY(found);

    const QDate today = QDate::currentDate();
    const QString expected =
        logDir + QStringLiteral("/knowledgeflow-%1.log")
            .arg(today.toString(QStringLiteral("yyyy-MM-dd")));
    QVERIFY(QFile::exists(expected));
}

void TestSmoke::configExplicitFileRoundTrip()
{
    const QString cfgPath = m_temp.path() + QStringLiteral("/kf-config.ini");
    infra::Config::init(cfgPath);
    infra::Config::setValue(QStringLiteral("general/language"),
                            QStringLiteral("zh-CN"));
    infra::Config::sync();

    // 模拟“重启”：重新 init 后再读
    infra::Config::reset();
    infra::Config::init(cfgPath);
    QCOMPARE(infra::Config::value(QStringLiteral("general/language")),
             QStringLiteral("zh-CN"));
    QVERIFY(infra::Config::contains(QStringLiteral("general/language")));

    infra::Config::remove(QStringLiteral("general/language"));
    infra::Config::sync();
    QVERIFY(!infra::Config::contains(QStringLiteral("general/language")));
    infra::Config::reset();
}

void TestSmoke::configMissingKeyReturnsDefault()
{
    const QString cfgPath = m_temp.path() + QStringLiteral("/kf-config-empty.ini");
    infra::Config::init(cfgPath);
    QCOMPARE(infra::Config::value(QStringLiteral("no/such/key"),
                                  QStringLiteral("fallback")),
             QStringLiteral("fallback"));
    infra::Config::reset();
}

QTEST_MAIN(TestSmoke)
#include "test_smoke.moc"
