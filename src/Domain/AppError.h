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
    OutOfCapacity,      // 例：学习计划容量不足（产品约束：必须解释，不得静默丢弃）

    // 基础设施
    DatabaseError,      // A02 起：SQLite 错误统一收敛到此码
    NetworkError,       // A05 起：采集、超时
    HttpStatusError,    // A05 起：4xx/5xx，保留 statusCode 供重试与用户提示
    ParseError,         // A05/A06 起：内容类型/编码/结构无法解析
    UserCancelled,      // A05 起：用户主动取消，非故障
    FileSystemError,    // A01 起：AppPaths 建目录失败等
    LlmUnavailable      // 0003 方案：LLM 未配置/超时/限流 —— 调用方应回落算法路径，不得报错给用户
};

class AppError
{
public:
    AppError() : m_code(ErrorCode::NoError), m_statusCode(0) {}
    AppError(ErrorCode code, const QString &message, int statusCode = 0)
        : m_code(code), m_message(message), m_statusCode(statusCode) {}

    bool isOk() const { return m_code == ErrorCode::NoError; }
    explicit operator bool() const { return !isOk(); } // error 为真

    ErrorCode code() const { return m_code; }
    const QString &message() const { return m_message; }
    /// HTTP 状态码；仅 HttpStatusError 有意义，其他错误为 0。
    int statusCode() const { return m_statusCode; }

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
        case ErrorCode::OutOfCapacity:    return QStringLiteral("超出容量限制，请调整计划");
        case ErrorCode::DatabaseError:    return QStringLiteral("本地数据库读写失败");
        case ErrorCode::NetworkError:     return QStringLiteral("网络不可用或请求失败");
        case ErrorCode::HttpStatusError:  return QStringLiteral("资料来源拒绝了本次请求");
        case ErrorCode::ParseError:       return QStringLiteral("资料内容无法解析");
        case ErrorCode::UserCancelled:    return QStringLiteral("操作已取消");
        case ErrorCode::FileSystemError:  return QStringLiteral("本地文件读写失败");
        case ErrorCode::LlmUnavailable:   return QStringLiteral(); // 静默回落，不给用户添堵
        }
        return QStringLiteral("发生未知错误");
    }

    static AppError ok() { return AppError(); }

private:
    ErrorCode m_code;
    QString m_message;
    int m_statusCode;
};

} // namespace domain
} // namespace kf
