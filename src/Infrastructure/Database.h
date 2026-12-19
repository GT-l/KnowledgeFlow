#pragma once

#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include "Domain/AppError.h"

class QSqlQuery;

namespace kf
{
namespace infra
{

using domain::AppError;   // 错误类型是贯穿各层的统一值类型，允许直接引用
using domain::ErrorCode;

/**
 * @brief SQLite 数据库门面（A02）。
 *
 * 设计约定（ARCHITECTURE §7 + ENGINEERING_RULES §3）：
 *  - 使用具名连接（非默认连接），禁止裸 QSqlDatabase::database() 拿默认连接。
 *  - 线程归属规则：A02 仅主线程使用；A05 起后台任务必须用各自线程的连接
 *    （acquireForCurrentThread()），不跨线程共享同一连接。
 *  - FIX-02 F-08：连接名带数据库实例标识（每次 open 递增），换库必然换名；
 *    close() 注销本实例的全部线程私有连接，线程也可显式调用 releaseThreadConnection()。
 *  - 迁移使用 PRAGMA user_version 单调递增；程序遇到比自身新的库版本时报错退出，
 *    不静默降级。迁移在事务内执行，失败即回滚并向上返回错误。
 *  - 打开时统一设置 foreign_keys=ON、journal_mode=WAL、busy_timeout。
 *  - 时间统一 ISO 8601 UTC 文本（nowIsoUtc），界面层负责本地时区展示。
 */
class Database
{
public:
    explicit Database(QString connectionName = QStringLiteral("kf-main"));
    ~Database();

    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    /// 打开（必要时创建）数据库并执行迁移。失败返回错误码，不抛异常。
    AppError open(const QString &filePath);
    void close();
    bool isOpen() const;
    int schemaVersion() const;

    /// 当前迁移框架支持的最新 schema 版本（B00 数据审计用于核对）。
    static constexpr int latestSchemaVersion() { return 27; }

    /// 当前连接（主连接）。仅限 isOpen() 为真时调用。
    /// FIX-03 F-15：**仅供主线程 / 迁移框架使用**；业务仓储与后台任务一律用
    /// acquireForCurrentThread()，禁止跨线程共享本连接，也不要在事务里混用两个连接。
    QSqlDatabase connection() const;

    /// A05 起：后台线程用此接口取得「同一数据库、属于当前线程」的独立连接。
    /// 禁止跨线程共享 connection()；本方法按需创建并缓存线程局部连接。
    QSqlDatabase acquireForCurrentThread() const;

    /// FIX-02 F-08：线程退出前显式释放「当前线程」的私有连接。
    /// close() 会注销本实例的全部线程私有连接；线程自己先退出时调用本方法更及时，
    /// 避免 Windows 上已关闭的连接继续占用 -wal/-shm 文件。
    void releaseThreadConnection();

    /// FIX-05 F-45：回收**当前线程**建立的全部连接（实例无关）。
    /// 供工作线程在任务结束时调用：线程池线程会长期存活，若不在任务收尾时回收，
    /// 它持有的连接会一直占住数据库文件的 -wal/-shm。线程退出时由 TLS 守卫调用。
    static void releaseCurrentThreadConnections();

    /// FIX-02 F-08：本实例的线程私有连接名（诊断/测试用；close() 后应为空）。
    QStringList threadConnectionNames() const;

    /// 用户数据库默认位置：<dataDir>/knowledgeflow.db（测试用 override 根目录隔离）。
    static QString defaultDatabasePath();

    /// ISO 8601 UTC 时间戳（毫秒精度），全库统一。
    static QString nowIsoUtc();

private:
    AppError applyMigrations();

    /// FIX-02 F-08：线程私有连接名（主连接名 + 实例 ID + 线程标识）。
    QString threadConnectionName() const;
    /// FIX-02 F-08：注销本实例的全部线程私有连接。
    void releaseAllThreadConnections();

    QString m_connectionName;  // 基础连接名（构造参数）
    QString m_activeName;      // 实际 Qt 连接名（基础名 + 实例 ID）
    quint64 m_instanceId = 0;  // 数据库实例标识：每次 open 递增，保证换库必然换名
    QString m_path;
    bool m_open = false;
};

/**
 * @brief RAII 事务：构造即 BEGIN；未显式 commit 则析构时 ROLLBACK。
 * 用于多表写入的原子性（ENGINEERING_RULES §3：事务保护多表写入）。
 */
class DbTransaction
{
public:
    explicit DbTransaction(QSqlDatabase db);
    ~DbTransaction();

    DbTransaction(const DbTransaction &) = delete;
    DbTransaction &operator=(const DbTransaction &) = delete;

    bool commit();
    bool isActive() const { return m_active; }

    /// FIX-03 F-11：BEGIN IMMEDIATE / COMMIT 失败的 SQLite 原始错误文本。
    /// 成功时为空串。调用方在 !isActive() / !commit() 时必须用它构造错误，
    /// 不得再上报空 QSqlError（旧实现把失败原因静默吞掉）。
    QString errorText() const { return m_error; }
    /// FIX-03 F-11：BEGIN 失败原因（别名，语义更明确）。
    QString beginError() const { return m_error; }

private:
    QSqlDatabase m_db;
    bool m_active = false;
    QString m_error;
};

} // namespace infra
} // namespace kf
