#pragma once

#include <QString>

namespace kf
{
namespace domain
{

/**
 * @brief 统一错误分类。
 *
 * 设计约定（对应 ENGINEERING_RULES）：
 *  - 每类错误有唯一 Code，日志与用户可见消息共用同一编码，可检索。
 *  - message() 面向日志（英文 + 上下文）；userMessage() 面向 UI（中文，可本地化替换）。
 *  - Domain 层不得抛异常，一律以 AppError 值返回（Qt Widgets 生态惯例）。
 */
enum class ErrorCode
{
    // 通用
    NoError = 0,
    Unknown,
    InvalidArgument,
    NotFound,
    AlreadyExists,
    PermissionDenied,
    Cancelled,          // 用户取消（ENGINEERING_RULES §4 错误分类）
    OutOfCapacity,      // 例：学习计划容量不足（产品约束：必须解释，不得静默丢弃）

    // 基础设施
    DatabaseError,      // A02 起：SQLite 错误统一收敛到此码
    NetworkError,       // A05 起：采集、超时、取消
    FileSystemError,    // A01 起：AppPaths 建目录失败等
    LlmUnavailable      // 0003 方案：LLM 未配置/超时/限流 —— 调用方应回落算法路径，不得报错给用户
};

class AppError
{
public:
    AppError() : m_code(ErrorCode::NoError) {}
    AppError(ErrorCode code, const QString &message)
        : m_code(code), m_message(message) {}

    bool isOk() const { return m_code == ErrorCode::NoError; }
    explicit operator bool() const { return !isOk(); } // error 为真

    ErrorCode code() const { return m_code; }
    const QString &message() const { return m_message; }

    /// 面向用户的中文短句。集中在此，便于 A03 以后统一文案。
    QString userMessage() const
    {
        switch (m_code)
        {
        case ErrorCode::NoError:          return QString();
        case ErrorCode::Unknown:          return QStringLiteral("发生未知错误");
        case ErrorCode::InvalidArgument:  return QStringLiteral("参数无效");
        case ErrorCode::NotFound:         return QStringLiteral("未找到所请求的内容");
        case ErrorCode::AlreadyExists:    return QStringLiteral("该项已存在");
        case ErrorCode::PermissionDenied: return QStringLiteral("没有执行此操作的权限");
        case ErrorCode::Cancelled:        return QStringLiteral("操作已取消");
        case ErrorCode::OutOfCapacity:    return QStringLiteral("超出容量限制，请调整计划");
        case ErrorCode::DatabaseError:    return QStringLiteral("本地数据库读写失败");
        case ErrorCode::NetworkError:     return QStringLiteral("网络不可用或请求失败");
        case ErrorCode::FileSystemError:  return QStringLiteral("本地文件读写失败");
        case ErrorCode::LlmUnavailable:   return QStringLiteral(); // 静默回落，不给用户添堵
        }
        return QStringLiteral("发生未知错误");
    }

    static AppError ok() { return AppError(); }

private:
    ErrorCode m_code;
    QString m_message;
};

} // namespace domain
} // namespace kf
