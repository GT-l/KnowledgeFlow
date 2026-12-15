#pragma once

#include <QHash>
#include <QList>
#include <QString>

namespace kf
{
namespace domain
{

/**
 * @brief C08 同步扩展设计（协议/版本/冲突/离线队列/合并策略的领域模型）。
 *
 * 重要边界（批次提示词）：本批次**只做设计与纯计算协议**，不开发服务端、
 * 不接入任何云服务。是否实现服务端需用户单独确认。所有类型都是可离线
 * 复现的值对象，供未来同步实现复用与单测。
 *
 * 设计选择：
 *  - 版本用「逻辑时钟 + 设备 id」的操作日志（Lamport 风格），不用墙钟；
 *  - 冲突检测用三方比较（base / local / remote），字段级合并；
 *  - 用户确认字段优先，算法字段（自动建议）可被覆盖但留痕；
 *  - 离线队列持久化待同步操作，重连后按序回放，失败重试不清序号。
 */

/// 实体类型（哪些数据参与同步——只列可合并的用户数据）。
enum class SyncEntity
{
    Subject = 0,
    KnowledgePoint,
    StudyPlan,
    DailyTask,
    Question,
    ReviewState
};

inline QString syncEntityToString(SyncEntity entity)
{
    switch (entity)
    {
    case SyncEntity::Subject:        return QStringLiteral("subject");
    case SyncEntity::KnowledgePoint: return QStringLiteral("knowledge_point");
    case SyncEntity::StudyPlan:      return QStringLiteral("study_plan");
    case SyncEntity::DailyTask:      return QStringLiteral("daily_task");
    case SyncEntity::Question:       return QStringLiteral("question");
    case SyncEntity::ReviewState:    return QStringLiteral("review_state");
    }
    return QStringLiteral("subject");
}

enum class SyncOp
{
    Upsert = 0,
    Delete
};

inline QString syncOpToString(SyncOp op)
{
    return op == SyncOp::Delete ? QStringLiteral("delete") : QStringLiteral("upsert");
}

/// 一次变更（同步日志的最小单位）。
struct SyncChange
{
    QString id;                 ///< 全局唯一（deviceId + counter）
    QString deviceId;
    qint64 counter = 0;         ///< 逻辑时钟（同设备单调递增）
    SyncEntity entity = SyncEntity::Subject;
    qint64 entityId = 0;
    SyncOp op = SyncOp::Upsert;
    QHash<QString, QString> fields;  ///< 字段名 → 序列化值（字段级合并）
    QString createdAt;               ///< ISO 8601 UTC（仅展示，不参与排序）
};

/// 版本向量：deviceId → 已见的最大 counter。
struct VersionVector
{
    QHash<QString, qint64> clocks;

    qint64 get(const QString &deviceId) const { return clocks.value(deviceId, 0); }
    void observe(const QString &deviceId, qint64 counter)
    {
        if (counter > get(deviceId))
            clocks.insert(deviceId, counter);
    }
    /// 是否完全领先于 other（每个设备都不小于）。
    bool dominates(const VersionVector &other) const
    {
        for (auto it = other.clocks.constBegin(); it != other.clocks.constEnd(); ++it)
        {
            if (get(it.key()) < it.value())
                return false;
        }
        return true;
    }
};

enum class ConflictKind
{
    None = 0,
    FieldBothChanged,   ///< 同一字段本地与远端都改且不同
    DeleteVsUpdate,     ///< 一边删除、另一边更新
    MissingBase         ///< 缺少基线，无法三方合并
};

inline QString conflictKindToString(ConflictKind kind)
{
    switch (kind)
    {
    case ConflictKind::None:            return QStringLiteral("none");
    case ConflictKind::FieldBothChanged:return QStringLiteral("field_both_changed");
    case ConflictKind::DeleteVsUpdate:  return QStringLiteral("delete_vs_update");
    case ConflictKind::MissingBase:     return QStringLiteral("missing_base");
    }
    return QStringLiteral("none");
}

/// 单字段冲突详情。
struct FieldConflict
{
    QString field;
    QString base;
    QString local;
    QString remote;
};

/// 一次合并的结果（纯计算，可预览）。
struct MergeResult
{
    bool hasConflict = false;
    ConflictKind kind = ConflictKind::None;
    QHash<QString, QString> merged;      ///< 合并后的字段（无冲突时可直接应用）
    QList<FieldConflict> conflicts;      ///< 需用户裁决的字段
    QStringList notes;
    QString summary;
};

/// 离线队列条目（待同步操作）。
struct SyncQueueItem
{
    QString id;
    SyncChange change;
    int attempts = 0;        ///< 重试次数不清零（排查线索）
    QString lastError;
    QString enqueuedAt;
};

/// 离线队列的回放计划（只读预览）。
struct ReplayPlan
{
    QList<SyncQueueItem> ordered;  ///< 按 (counter, deviceId, id) 确定性排序
    int total = 0;
    int skippedDuplicate = 0;
    QString summary;
};

} // namespace domain
} // namespace kf
