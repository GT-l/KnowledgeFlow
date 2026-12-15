#include "Infrastructure/SyncConflictResolver.h"

#include <algorithm>

namespace kf
{
namespace infra
{

domain::MergeResult SyncConflictResolver::merge(const QHash<QString, QString> &base,
                                                const QHash<QString, QString> &local,
                                                const QHash<QString, QString> &remote,
                                                bool localDeleted,
                                                bool remoteDeleted)
{
    domain::MergeResult result;

    // 删除 vs 更新：删除优先（数据最小化），但必须标冲突交用户确认。
    if (localDeleted || remoteDeleted)
    {
        result.hasConflict = true;
        result.kind = domain::ConflictKind::DeleteVsUpdate;
        result.notes.append(QStringLiteral("一端删除、另一端更新：默认按删除处理，需用户确认"));
        result.summary = QStringLiteral("删除/更新冲突，需确认");
        return result;
    }

    if (base.isEmpty())
    {
        result.hasConflict = true;
        result.kind = domain::ConflictKind::MissingBase;
        result.notes.append(QStringLiteral("缺少共同基线，无法做三方合并，需用户裁决"));
        result.summary = QStringLiteral("缺少基线，需裁决");
        return result;
    }

    QList<QString> keys;
    for (auto it = base.constBegin(); it != base.constEnd(); ++it)
        keys.append(it.key());
    for (auto it = local.constBegin(); it != local.constEnd(); ++it)
    {
        if (!keys.contains(it.key()))
            keys.append(it.key());
    }
    for (auto it = remote.constBegin(); it != remote.constEnd(); ++it)
    {
        if (!keys.contains(it.key()))
            keys.append(it.key());
    }
    std::sort(keys.begin(), keys.end());

    for (const QString &key : keys)
    {
        const QString baseValue = base.value(key);
        const QString localValue = local.value(key);
        const QString remoteValue = remote.value(key);
        const bool localChanged = localValue != baseValue;
        const bool remoteChanged = remoteValue != baseValue;

        if (!localChanged && !remoteChanged)
        {
            result.merged.insert(key, baseValue);
        }
        else if (localChanged && !remoteChanged)
        {
            result.merged.insert(key, localValue);
        }
        else if (!localChanged && remoteChanged)
        {
            result.merged.insert(key, remoteValue);
        }
        else if (localValue == remoteValue)
        {
            result.merged.insert(key, localValue); // 双方改成相同值
        }
        else
        {
            // 双方都改且不同：不自动选边，保留三值交用户裁决。
            domain::FieldConflict conflict;
            conflict.field = key;
            conflict.base = baseValue;
            conflict.local = localValue;
            conflict.remote = remoteValue;
            result.conflicts.append(conflict);
            result.hasConflict = true;
            if (result.kind == domain::ConflictKind::None)
                result.kind = domain::ConflictKind::FieldBothChanged;
        }
    }

    if (result.hasConflict)
        result.summary = QStringLiteral("检测到 %1 个字段冲突，需用户裁决")
                             .arg(result.conflicts.size());
    else
        result.summary = QStringLiteral("无冲突，可自动合并 %1 个字段").arg(result.merged.size());
    return result;
}

} // namespace infra
} // namespace kf
