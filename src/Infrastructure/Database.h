#pragma once

#include <QSqlDatabase>
#include <QString>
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
 *    （届时增加 acquireForCurrentThread()），不跨线程共享同一连接。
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
    static constexpr int latestSchemaVersion() { return 5; }

    /// 当前连接。仅限 isOpen() 为真时调用；属调用 Database 的线程。
    QSqlDatabase connection() const;

    /// A05 起：后台线程用此接口取得「同一数据库、属于当前线程」的独立连接。
    /// 禁止跨线程共享 connection()；本方法按需创建并缓存线程局部连接。
    QSqlDatabase acquireForCurrentThread() const;

    /// 用户数据库默认位置：<dataDir>/knowledgeflow.db（测试用 override 根目录隔离）。
    static QString defaultDatabasePath();

    /// ISO 8601 UTC 时间戳（毫秒精度），全库统一。
    static QString nowIsoUtc();

private:
    AppError applyMigrations();

    QString m_connectionName;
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

private:
    QSqlDatabase m_db;
    bool m_active = false;
};

} // namespace infra
} // namespace kf
