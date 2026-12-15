#pragma once

#include "Domain/Sync.h"

namespace kf
{
namespace infra
{

/**
 * @brief C08 同步冲突解析器（纯计算，不碰数据库/网络/时钟）。
 *
 * 三方比较：base（共同基线）/ local / remote，字段级合并。
 *  - 缺基线 → MissingBase（不猜，交用户裁决）；
 *  - 一边删除另一边更新 → DeleteVsUpdate（删除优先但标冲突，需确认）；
 *  - 字段：双方相同取之；只有一方改取改后；双方都改且不同 → FieldBothChanged，
 *    保留 base/local/remote 三个值供界面裁决，不自动选边。
 *
 * 确定性：字段按 key 升序处理，输出逐字节可复现。
 */
class SyncConflictResolver
{
public:
    static domain::MergeResult merge(const QHash<QString, QString> &base,
                                     const QHash<QString, QString> &local,
                                     const QHash<QString, QString> &remote,
                                     bool localDeleted = false,
                                     bool remoteDeleted = false);
};

} // namespace infra
} // namespace kf
