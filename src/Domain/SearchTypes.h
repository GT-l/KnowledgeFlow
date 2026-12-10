#pragma once

#include <QUrl>
#include <QVector>
#include <atomic>
#include <memory>

#include "Domain/AppError.h"

class QJsonObject;

namespace kf
{
namespace domain
{

/// 取消标志：跨线程共享的原子布尔（std::atomic 不支持拷贝，包一层 shared_ptr）。
/// 所有长任务必须可取消（ARCHITECTURE §1）。
struct CancelFlag
{
    std::shared_ptr<std::atomic_bool> flag = std::make_shared<std::atomic_bool>(false);

    /// 取消是"句柄"语义：修改 shared_ptr 指向的原子标志，逻辑上不改变句柄本身，故为 const。
    void cancel() const { flag->store(true); }
    bool isCancelled() const { return flag->load(); }
};

struct SearchRequest
{
    QString keyword;
    QString language = QStringLiteral("zh"); ///< Provider 语言（wiki 子域）
    int maxResults = 5;                      ///< Provider 端自行截断上限
};

struct SearchResultItem
{
    QString title;
    QString url;
    QString snippet; ///< 纯文本摘要（Provider 负责去标签）
};

struct SearchResult
{
    QVector<SearchResultItem> items;
    AppError error; ///< 非 ok 时 items 无效
};

/**
 * @brief 可插拔搜索 Provider（ARCHITECTURE §3 Acquisition）。
 * 实现类禁止把特定厂商写死进业务逻辑；阻塞式调用，必须只在 worker 线程使用。
 */
class ISearchProvider
{
public:
    virtual ~ISearchProvider() = default;
    virtual SearchResult search(const SearchRequest &request, const CancelFlag &cancel) = 0;
};

} // namespace domain
} // namespace kf
