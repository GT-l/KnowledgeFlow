#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <QtGlobal>

namespace kf
{
namespace domain
{

/**
 * @brief E11-A 知识发现任务领域模型（纯值对象 + 枚举 + 字符串映射）。
 *
 * 本文件只依赖 Qt 核心类型；不包含网络、SQL、界面代码。
 * 枚举字符串值与 `Database.cpp` 的 v20 DDL CHECK 约束逐字一致，
 * 修改任何取值时两处必须同步并更新迁移。
 */

/// 发现任务状态（与 discovery_tasks.status CHECK 一致）。
enum class DiscoveryTaskStatus
{
    Queued = 0,
    Running,
    Paused,
    Completed,
    Failed,
    Cancelled
};

/// 发现节点扩展状态（与 discovery_nodes.status CHECK 一致）。
enum class DiscoveryNodeStatus
{
    Pending = 0,
    Expanding,
    Expanded,
    Skipped,
    Failed
};

/// 搜索查询执行状态（与 discovery_queries.status CHECK 一致）。
enum class DiscoveryQueryStatus
{
    Pending = 0,
    Done,
    Failed,
    Skipped
};

/// 搜索结果采集状态（discovery_results.collection_status 无 CHECK，取值由代码约束）。
enum class DiscoveryResultStatus
{
    New = 0,
    DuplicateUrl,
    DuplicateHash,
    DuplicateSimilar,
    Fetched,
    FetchFailed,
    ParseFailed,
    Skipped
};

/// 发现运行记录状态（与 discovery_runs.status CHECK 一致）。
enum class DiscoveryRunStatus
{
    Running = 0,
    Paused,
    Completed,
    Failed,
    Cancelled
};

/// 任务停止原因（空串 = 未停止/进行中）。
enum class DiscoveryStopReason
{
    None = 0,
    Completed,
    MaxDepth,
    MaxNodes,
    MaxPages,
    MaxQueries,
    MaxRuntime,
    NoNewKnowledge,
    Cancelled,
    Failed
};

/// 搜索来源类型（ProviderInfo::sourceType 取值，纯数据，不写死任何具体来源）。
enum class SourceType
{
    Encyclopedia = 0,
    Community,
    OfficialDocs,
    Academic,
    GeneralWeb,
    CodeHost,
    Other
};

// ---- 字符串映射（*FromString 对未知值安全回落，不抛异常）----

inline QString discoveryTaskStatusToString(DiscoveryTaskStatus status)
{
    switch (status)
    {
    case DiscoveryTaskStatus::Queued:    return QStringLiteral("queued");
    case DiscoveryTaskStatus::Running:   return QStringLiteral("running");
    case DiscoveryTaskStatus::Paused:    return QStringLiteral("paused");
    case DiscoveryTaskStatus::Completed: return QStringLiteral("completed");
    case DiscoveryTaskStatus::Failed:    return QStringLiteral("failed");
    case DiscoveryTaskStatus::Cancelled: return QStringLiteral("cancelled");
    }
    return QStringLiteral("queued");
}

inline DiscoveryTaskStatus discoveryTaskStatusFromString(const QString &text)
{
    if (text == QStringLiteral("running"))   return DiscoveryTaskStatus::Running;
    if (text == QStringLiteral("paused"))    return DiscoveryTaskStatus::Paused;
    if (text == QStringLiteral("completed")) return DiscoveryTaskStatus::Completed;
    if (text == QStringLiteral("failed"))    return DiscoveryTaskStatus::Failed;
    if (text == QStringLiteral("cancelled")) return DiscoveryTaskStatus::Cancelled;
    return DiscoveryTaskStatus::Queued;
}

inline QString discoveryTaskStatusLabel(DiscoveryTaskStatus status)
{
    switch (status)
    {
    case DiscoveryTaskStatus::Queued:    return QStringLiteral("排队中");
    case DiscoveryTaskStatus::Running:   return QStringLiteral("运行中");
    case DiscoveryTaskStatus::Paused:    return QStringLiteral("已暂停");
    case DiscoveryTaskStatus::Completed: return QStringLiteral("已完成");
    case DiscoveryTaskStatus::Failed:    return QStringLiteral("已失败");
    case DiscoveryTaskStatus::Cancelled: return QStringLiteral("已取消");
    }
    return QStringLiteral("排队中");
}

inline QString discoveryNodeStatusToString(DiscoveryNodeStatus status)
{
    switch (status)
    {
    case DiscoveryNodeStatus::Pending:   return QStringLiteral("pending");
    case DiscoveryNodeStatus::Expanding: return QStringLiteral("expanding");
    case DiscoveryNodeStatus::Expanded:  return QStringLiteral("expanded");
    case DiscoveryNodeStatus::Skipped:   return QStringLiteral("skipped");
    case DiscoveryNodeStatus::Failed:    return QStringLiteral("failed");
    }
    return QStringLiteral("pending");
}

inline DiscoveryNodeStatus discoveryNodeStatusFromString(const QString &text)
{
    if (text == QStringLiteral("expanding")) return DiscoveryNodeStatus::Expanding;
    if (text == QStringLiteral("expanded"))  return DiscoveryNodeStatus::Expanded;
    if (text == QStringLiteral("skipped"))   return DiscoveryNodeStatus::Skipped;
    if (text == QStringLiteral("failed"))    return DiscoveryNodeStatus::Failed;
    return DiscoveryNodeStatus::Pending;
}

inline QString discoveryNodeStatusLabel(DiscoveryNodeStatus status)
{
    switch (status)
    {
    case DiscoveryNodeStatus::Pending:   return QStringLiteral("待扩展");
    case DiscoveryNodeStatus::Expanding: return QStringLiteral("扩展中");
    case DiscoveryNodeStatus::Expanded:  return QStringLiteral("已扩展");
    case DiscoveryNodeStatus::Skipped:   return QStringLiteral("已跳过");
    case DiscoveryNodeStatus::Failed:    return QStringLiteral("扩展失败");
    }
    return QStringLiteral("待扩展");
}

inline QString discoveryQueryStatusToString(DiscoveryQueryStatus status)
{
    switch (status)
    {
    case DiscoveryQueryStatus::Pending: return QStringLiteral("pending");
    case DiscoveryQueryStatus::Done:    return QStringLiteral("done");
    case DiscoveryQueryStatus::Failed:  return QStringLiteral("failed");
    case DiscoveryQueryStatus::Skipped: return QStringLiteral("skipped");
    }
    return QStringLiteral("pending");
}

inline DiscoveryQueryStatus discoveryQueryStatusFromString(const QString &text)
{
    if (text == QStringLiteral("done"))    return DiscoveryQueryStatus::Done;
    if (text == QStringLiteral("failed"))  return DiscoveryQueryStatus::Failed;
    if (text == QStringLiteral("skipped")) return DiscoveryQueryStatus::Skipped;
    return DiscoveryQueryStatus::Pending;
}

inline QString discoveryQueryStatusLabel(DiscoveryQueryStatus status)
{
    switch (status)
    {
    case DiscoveryQueryStatus::Pending: return QStringLiteral("待执行");
    case DiscoveryQueryStatus::Done:    return QStringLiteral("已完成");
    case DiscoveryQueryStatus::Failed:  return QStringLiteral("失败");
    case DiscoveryQueryStatus::Skipped: return QStringLiteral("已跳过");
    }
    return QStringLiteral("待执行");
}

inline QString discoveryResultStatusToString(DiscoveryResultStatus status)
{
    switch (status)
    {
    case DiscoveryResultStatus::New:              return QStringLiteral("new");
    case DiscoveryResultStatus::DuplicateUrl:     return QStringLiteral("duplicate_url");
    case DiscoveryResultStatus::DuplicateHash:    return QStringLiteral("duplicate_hash");
    case DiscoveryResultStatus::DuplicateSimilar: return QStringLiteral("duplicate_similar");
    case DiscoveryResultStatus::Fetched:          return QStringLiteral("fetched");
    case DiscoveryResultStatus::FetchFailed:      return QStringLiteral("fetch_failed");
    case DiscoveryResultStatus::ParseFailed:      return QStringLiteral("parse_failed");
    case DiscoveryResultStatus::Skipped:          return QStringLiteral("skipped");
    }
    return QStringLiteral("new");
}

inline DiscoveryResultStatus discoveryResultStatusFromString(const QString &text)
{
    if (text == QStringLiteral("duplicate_url"))     return DiscoveryResultStatus::DuplicateUrl;
    if (text == QStringLiteral("duplicate_hash"))    return DiscoveryResultStatus::DuplicateHash;
    if (text == QStringLiteral("duplicate_similar")) return DiscoveryResultStatus::DuplicateSimilar;
    if (text == QStringLiteral("fetched"))           return DiscoveryResultStatus::Fetched;
    if (text == QStringLiteral("fetch_failed"))      return DiscoveryResultStatus::FetchFailed;
    if (text == QStringLiteral("parse_failed"))      return DiscoveryResultStatus::ParseFailed;
    if (text == QStringLiteral("skipped"))           return DiscoveryResultStatus::Skipped;
    return DiscoveryResultStatus::New;
}

inline QString discoveryResultStatusLabel(DiscoveryResultStatus status)
{
    switch (status)
    {
    case DiscoveryResultStatus::New:              return QStringLiteral("新增");
    case DiscoveryResultStatus::DuplicateUrl:     return QStringLiteral("网址重复");
    case DiscoveryResultStatus::DuplicateHash:    return QStringLiteral("内容重复");
    case DiscoveryResultStatus::DuplicateSimilar: return QStringLiteral("相似重复");
    case DiscoveryResultStatus::Fetched:          return QStringLiteral("已采集");
    case DiscoveryResultStatus::FetchFailed:      return QStringLiteral("抓取失败");
    case DiscoveryResultStatus::ParseFailed:      return QStringLiteral("解析失败");
    case DiscoveryResultStatus::Skipped:          return QStringLiteral("已跳过");
    }
    return QStringLiteral("新增");
}

/// E11-D：结果采集状态机（new → fetched / fetch_failed / parse_failed / skipped；
/// duplicate_* → skipped；fetch_failed 重试后可转 fetched / parse_failed / skipped；
/// fetched 可在解析阶段转 parse_failed / skipped；parse_failed 仅可转 skipped；
/// skipped 为终态；同状态更新幂等）。
inline bool canTransitionDiscoveryResultStatus(DiscoveryResultStatus from,
                                                DiscoveryResultStatus to)
{
    if (from == to)
        return true;
    switch (from)
    {
    case DiscoveryResultStatus::New:
        return to == DiscoveryResultStatus::Fetched || to == DiscoveryResultStatus::FetchFailed ||
               to == DiscoveryResultStatus::ParseFailed || to == DiscoveryResultStatus::Skipped;
    case DiscoveryResultStatus::DuplicateUrl:
    case DiscoveryResultStatus::DuplicateHash:
    case DiscoveryResultStatus::DuplicateSimilar:
        return to == DiscoveryResultStatus::Skipped;
    case DiscoveryResultStatus::FetchFailed:
        return to == DiscoveryResultStatus::Fetched || to == DiscoveryResultStatus::ParseFailed ||
               to == DiscoveryResultStatus::Skipped;
    case DiscoveryResultStatus::Fetched:
        return to == DiscoveryResultStatus::ParseFailed || to == DiscoveryResultStatus::Skipped;
    case DiscoveryResultStatus::ParseFailed:
        return to == DiscoveryResultStatus::Skipped;
    case DiscoveryResultStatus::Skipped:
        return false;
    }
    return false;
}

/// 是否为融合判定的重复类状态（duplicate_url / duplicate_hash / duplicate_similar）。
inline bool isDuplicateDiscoveryResultStatus(DiscoveryResultStatus status)
{
    return status == DiscoveryResultStatus::DuplicateUrl ||
           status == DiscoveryResultStatus::DuplicateHash ||
           status == DiscoveryResultStatus::DuplicateSimilar;
}

inline QString discoveryRunStatusToString(DiscoveryRunStatus status)
{
    switch (status)
    {
    case DiscoveryRunStatus::Running:   return QStringLiteral("running");
    case DiscoveryRunStatus::Paused:    return QStringLiteral("paused");
    case DiscoveryRunStatus::Completed: return QStringLiteral("completed");
    case DiscoveryRunStatus::Failed:    return QStringLiteral("failed");
    case DiscoveryRunStatus::Cancelled: return QStringLiteral("cancelled");
    }
    return QStringLiteral("running");
}

inline DiscoveryRunStatus discoveryRunStatusFromString(const QString &text)
{
    if (text == QStringLiteral("paused"))    return DiscoveryRunStatus::Paused;
    if (text == QStringLiteral("completed")) return DiscoveryRunStatus::Completed;
    if (text == QStringLiteral("failed"))    return DiscoveryRunStatus::Failed;
    if (text == QStringLiteral("cancelled")) return DiscoveryRunStatus::Cancelled;
    return DiscoveryRunStatus::Running;
}

inline QString discoveryRunStatusLabel(DiscoveryRunStatus status)
{
    switch (status)
    {
    case DiscoveryRunStatus::Running:   return QStringLiteral("运行中");
    case DiscoveryRunStatus::Paused:    return QStringLiteral("已暂停");
    case DiscoveryRunStatus::Completed: return QStringLiteral("已完成");
    case DiscoveryRunStatus::Failed:    return QStringLiteral("已失败");
    case DiscoveryRunStatus::Cancelled: return QStringLiteral("已取消");
    }
    return QStringLiteral("运行中");
}

inline QString discoveryStopReasonToString(DiscoveryStopReason reason)
{
    switch (reason)
    {
    case DiscoveryStopReason::None:          return QString();
    case DiscoveryStopReason::Completed:     return QStringLiteral("completed");
    case DiscoveryStopReason::MaxDepth:      return QStringLiteral("max_depth");
    case DiscoveryStopReason::MaxNodes:      return QStringLiteral("max_nodes");
    case DiscoveryStopReason::MaxPages:      return QStringLiteral("max_pages");
    case DiscoveryStopReason::MaxQueries:    return QStringLiteral("max_queries");
    case DiscoveryStopReason::MaxRuntime:    return QStringLiteral("max_runtime");
    case DiscoveryStopReason::NoNewKnowledge:return QStringLiteral("no_new_knowledge");
    case DiscoveryStopReason::Cancelled:     return QStringLiteral("cancelled");
    case DiscoveryStopReason::Failed:        return QStringLiteral("failed");
    }
    return QString();
}

inline DiscoveryStopReason discoveryStopReasonFromString(const QString &text)
{
    if (text == QStringLiteral("completed"))        return DiscoveryStopReason::Completed;
    if (text == QStringLiteral("max_depth"))        return DiscoveryStopReason::MaxDepth;
    if (text == QStringLiteral("max_nodes"))        return DiscoveryStopReason::MaxNodes;
    if (text == QStringLiteral("max_pages"))        return DiscoveryStopReason::MaxPages;
    if (text == QStringLiteral("max_queries"))      return DiscoveryStopReason::MaxQueries;
    if (text == QStringLiteral("max_runtime"))      return DiscoveryStopReason::MaxRuntime;
    if (text == QStringLiteral("no_new_knowledge")) return DiscoveryStopReason::NoNewKnowledge;
    if (text == QStringLiteral("cancelled"))        return DiscoveryStopReason::Cancelled;
    if (text == QStringLiteral("failed"))           return DiscoveryStopReason::Failed;
    return DiscoveryStopReason::None;
}

inline QString discoveryStopReasonLabel(DiscoveryStopReason reason)
{
    switch (reason)
    {
    case DiscoveryStopReason::None:          return QStringLiteral("未停止");
    case DiscoveryStopReason::Completed:     return QStringLiteral("已完成");
    case DiscoveryStopReason::MaxDepth:      return QStringLiteral("达到最大深度");
    case DiscoveryStopReason::MaxNodes:      return QStringLiteral("达到知识点数量上限");
    case DiscoveryStopReason::MaxPages:      return QStringLiteral("达到采集页数上限");
    case DiscoveryStopReason::MaxQueries:    return QStringLiteral("达到查询次数上限");
    case DiscoveryStopReason::MaxRuntime:    return QStringLiteral("达到运行时长上限");
    case DiscoveryStopReason::NoNewKnowledge:return QStringLiteral("连续无新知识点");
    case DiscoveryStopReason::Cancelled:     return QStringLiteral("用户取消");
    case DiscoveryStopReason::Failed:        return QStringLiteral("执行失败");
    }
    return QStringLiteral("未停止");
}

inline QString sourceTypeToString(SourceType type)
{
    switch (type)
    {
    case SourceType::Encyclopedia:  return QStringLiteral("encyclopedia");
    case SourceType::Community:     return QStringLiteral("community");
    case SourceType::OfficialDocs:  return QStringLiteral("official_docs");
    case SourceType::Academic:      return QStringLiteral("academic");
    case SourceType::GeneralWeb:    return QStringLiteral("general_web");
    case SourceType::CodeHost:      return QStringLiteral("code_host");
    case SourceType::Other:         return QStringLiteral("other");
    }
    return QStringLiteral("other");
}

inline SourceType sourceTypeFromString(const QString &text)
{
    if (text == QStringLiteral("encyclopedia"))  return SourceType::Encyclopedia;
    if (text == QStringLiteral("community"))     return SourceType::Community;
    if (text == QStringLiteral("official_docs")) return SourceType::OfficialDocs;
    if (text == QStringLiteral("academic"))      return SourceType::Academic;
    if (text == QStringLiteral("general_web"))   return SourceType::GeneralWeb;
    if (text == QStringLiteral("code_host"))     return SourceType::CodeHost;
    return SourceType::Other;
}

inline QString sourceTypeLabel(SourceType type)
{
    switch (type)
    {
    case SourceType::Encyclopedia:  return QStringLiteral("百科");
    case SourceType::Community:     return QStringLiteral("技术社区");
    case SourceType::OfficialDocs:  return QStringLiteral("官方文档");
    case SourceType::Academic:      return QStringLiteral("学术资料");
    case SourceType::GeneralWeb:    return QStringLiteral("通用网页");
    case SourceType::CodeHost:      return QStringLiteral("代码托管");
    case SourceType::Other:         return QStringLiteral("其他来源");
    }
    return QStringLiteral("其他来源");
}

// ---- E11-B：主题理解、关键词扩展、查询规划值对象 ----

/**
 * @brief 扩展关键词与根主题的语义关系（E11-B）。
 *
 * 仅描述「扩展词相对根主题是什么关系」，**不是**知识树父子边：
 * 树父子关系由 E11-E/F 的候选归并与树构建决定（相关链接/并列/易混淆概念
 * 不得仅因出现在同一维度就挂成父子）。
 */
enum class KeywordRelationKind
{
    Root = 0,   ///< 根主题本身
    Synonym,    ///< 同义词 / 别名 / 英文名 / 缩写
    Broader,    ///< 上位概念（更宽泛）
    Narrower,   ///< 下位概念（更具体）
    Sibling,    ///< 并列 / 相邻概念
    Related,    ///< 相关但非层级（含易混淆、来源关联术语）
    Subtopic    ///< 主题的子专题（基础/进阶/实践/领域包示例词）
};

inline QString keywordRelationKindToString(KeywordRelationKind kind)
{
    switch (kind)
    {
    case KeywordRelationKind::Root:     return QStringLiteral("root");
    case KeywordRelationKind::Synonym:  return QStringLiteral("synonym");
    case KeywordRelationKind::Broader:  return QStringLiteral("broader");
    case KeywordRelationKind::Narrower: return QStringLiteral("narrower");
    case KeywordRelationKind::Sibling:  return QStringLiteral("sibling");
    case KeywordRelationKind::Related:  return QStringLiteral("related");
    case KeywordRelationKind::Subtopic: return QStringLiteral("subtopic");
    }
    return QStringLiteral("related");
}

inline KeywordRelationKind keywordRelationKindFromString(const QString &text)
{
    if (text == QStringLiteral("root"))     return KeywordRelationKind::Root;
    if (text == QStringLiteral("synonym"))  return KeywordRelationKind::Synonym;
    if (text == QStringLiteral("broader"))  return KeywordRelationKind::Broader;
    if (text == QStringLiteral("narrower")) return KeywordRelationKind::Narrower;
    if (text == QStringLiteral("sibling"))  return KeywordRelationKind::Sibling;
    if (text == QStringLiteral("subtopic")) return KeywordRelationKind::Subtopic;
    return KeywordRelationKind::Related;
}

inline QString keywordRelationKindLabel(KeywordRelationKind kind)
{
    switch (kind)
    {
    case KeywordRelationKind::Root:     return QStringLiteral("根主题");
    case KeywordRelationKind::Synonym:  return QStringLiteral("同义");
    case KeywordRelationKind::Broader:  return QStringLiteral("上位");
    case KeywordRelationKind::Narrower: return QStringLiteral("下位");
    case KeywordRelationKind::Sibling:  return QStringLiteral("并列");
    case KeywordRelationKind::Related:  return QStringLiteral("相关");
    case KeywordRelationKind::Subtopic: return QStringLiteral("子主题");
    }
    return QStringLiteral("相关");
}

/// 关键词验证状态：规则/领域包/来源/LLM 生成的词一律 unverified，只有用户输入可标 verified。
enum class KeywordValidationStatus
{
    Unverified = 0,
    Verified,
    Failed
};

inline QString keywordValidationStatusToString(KeywordValidationStatus status)
{
    switch (status)
    {
    case KeywordValidationStatus::Unverified: return QStringLiteral("unverified");
    case KeywordValidationStatus::Verified:   return QStringLiteral("verified");
    case KeywordValidationStatus::Failed:     return QStringLiteral("failed");
    }
    return QStringLiteral("unverified");
}

inline KeywordValidationStatus keywordValidationStatusFromString(const QString &text)
{
    if (text == QStringLiteral("verified")) return KeywordValidationStatus::Verified;
    if (text == QStringLiteral("failed"))   return KeywordValidationStatus::Failed;
    return KeywordValidationStatus::Unverified;
}

inline QString keywordValidationStatusLabel(KeywordValidationStatus status)
{
    switch (status)
    {
    case KeywordValidationStatus::Unverified: return QStringLiteral("未验证");
    case KeywordValidationStatus::Verified:   return QStringLiteral("已验证");
    case KeywordValidationStatus::Failed:     return QStringLiteral("校验失败");
    }
    return QStringLiteral("未验证");
}

/// 关键词来源（可解释性与后续追溯；与价值判断无关）。
enum class KeywordSource
{
    Template = 0,
    DomainPack,
    SourceStructure,
    User,
    Llm
};

inline QString keywordSourceToString(KeywordSource source)
{
    switch (source)
    {
    case KeywordSource::Template:        return QStringLiteral("template");
    case KeywordSource::DomainPack:      return QStringLiteral("domain-pack");
    case KeywordSource::SourceStructure: return QStringLiteral("source-structure");
    case KeywordSource::User:            return QStringLiteral("user");
    case KeywordSource::Llm:             return QStringLiteral("llm");
    }
    return QStringLiteral("template");
}

inline KeywordSource keywordSourceFromString(const QString &text)
{
    if (text == QStringLiteral("domain-pack"))      return KeywordSource::DomainPack;
    if (text == QStringLiteral("source-structure")) return KeywordSource::SourceStructure;
    if (text == QStringLiteral("user"))             return KeywordSource::User;
    if (text == QStringLiteral("llm"))              return KeywordSource::Llm;
    return KeywordSource::Template;
}

inline QString keywordSourceLabel(KeywordSource source)
{
    switch (source)
    {
    case KeywordSource::Template:        return QStringLiteral("通用模板");
    case KeywordSource::DomainPack:      return QStringLiteral("领域包");
    case KeywordSource::SourceStructure: return QStringLiteral("来源结构");
    case KeywordSource::User:            return QStringLiteral("用户输入");
    case KeywordSource::Llm:             return QStringLiteral("LLM 建议");
    }
    return QStringLiteral("通用模板");
}

/// 查询模板（数据驱动；支持 {topic} {topic_en} {keyword} {keyword_en} {dimension} 占位符）。
struct QueryTemplate
{
    QString text;
    QString language;      ///< "zh" / "en" / ""（空=按模板文本推断）
    QString intent;        ///< definition / overview / mechanism / tutorial / comparison ...
    double weight = 1.0;   ///< 同维度内模板排序权重
};

/// 发现维度（通用模板维度 / 领域包维度 / 来源结构派生维度 / LLM 建议维度）。
struct DiscoveryDimension
{
    QString key;
    QString name;
    QString description;
    QList<QueryTemplate> queryTemplates;
    double weight = 1.0;
    QString origin;        ///< generic / domain-pack / source-derived / llm
    QString knowledgeType;
    QStringList seedKeywords; ///< 领域包/来源/LLM 提供的示例词
    bool appliesToRoot = true; ///< 是否参与根主题的通用维度查询（域内细分维度通常 false）
};

/// 领域包（数据驱动，来自 resources/discovery/domain_profiles.json 或用户覆盖文件）。
struct DomainProfile
{
    QString id;
    QString name;
    QString primaryDomain;
    QString direction;
    QString specificField;
    QStringList aliases;
    QStringList knowledgeTypes;
    QStringList relatedFields;
    QStringList synonyms;
    QStringList englishNames;
    QStringList abbreviations;
    QStringList broader;
    QStringList narrower;
    QStringList adjacent;
    QStringList basics;
    QStringList advanced;
    QStringList practical;
    QStringList confusable;
    QList<DiscoveryDimension> dimensions;
};

/// 主题语义画像（规则+领域包+来源结构派生，可选 LLM 增强；无法推断的字段留空并标置信度）。
struct TopicProfile
{
    QString topic;
    QString primaryDomain;
    QString direction;
    QString specificField;
    QStringList knowledgeTypes;
    QStringList relatedFields;
    QStringList synonyms;
    QStringList englishNames;
    QStringList abbreviations;
    QStringList broader;
    QStringList narrower;
    QStringList adjacent;
    QStringList basics;
    QStringList advanced;
    QStringList practical;
    QStringList confusable;
    QString generatedBy = QStringLiteral("rule-v1");       ///< rule-v1 / llm+rule-v1
    QString algorithmVersion = QStringLiteral("e11-topic-v1");
    double confidence = 0.0;                               ///< 0~1 估计
    QString domainPackId;                                  ///< 命中的领域包 id；未匹配为空
};

/// 扩展关键词（每条都带完整元数据：来源/原因/优先级/关系/验证状态）。
struct ExpandedKeyword
{
    QString keyword;
    QString normalizedKey;
    QString dimension;
    QString knowledgeType;
    KeywordSource source = KeywordSource::Template;
    KeywordRelationKind relationToRoot = KeywordRelationKind::Related;
    QString recommendedQuery;
    double priority = 0.0;
    QString reason;
    KeywordValidationStatus validationStatus = KeywordValidationStatus::Unverified;
    QString language;   ///< "zh" / "en"
};

/// E11-E/I 发现任务配置（快照可复现；E11-B 先用于查询规划预算）。
struct DiscoveryConfig
{
    QString language;
    int maxDepth = 3;
    int maxNodes = 80;
    int maxPages = 60;
    int maxQueriesPerNode = 8;
    int maxTotalQueries = 200;   ///< E11-E 总查询预算（超出停止原因 MaxQueries）
    int maxResultsPerQuery = 10;
    int maxRuntimeSeconds = 300;
    double minPriority = 0.0;
    int staleRoundsToStop = 2;
    int minNewNodesPerRound = 1;
    QStringList providers;
    bool useLlmEnhancement = false;
};

/// 来源结构线索（E11-C/E 从搜索结果/章节/内链/搜索建议中收集后传入，不访问网络）。
struct SourceStructureHints
{
    QStringList categories;       ///< 来源分类/标签（如维基分类、StackExchange 标签）
    QStringList sectionTitles;    ///< 来源目录/章节标题
    QStringList relatedTerms;     ///< 来源内链/相关条目/摘要术语
    QStringList suggestionTerms;  ///< 来源关键词建议
};

/// 主题理解请求。
struct TopicUnderstandingRequest
{
    QString topic;
    QString language;             ///< "zh" / "en" / ""（空=自动）
    SourceStructureHints sourceHints;
    bool llmEnhanced = false;     ///< 默认关闭；仅当注入的增强器 available() 时生效
};

/// 主题理解结果（可整体序列化快照用于断点恢复，E11-E 接入）。
struct TopicUnderstandingResult
{
    TopicProfile profile;
    QList<DiscoveryDimension> dimensions;
    QList<ExpandedKeyword> keywords;
    QStringList warnings;
};

/// 查询规划的目标来源描述（由上层从 ProviderRegistry 读取元数据/能力后传入，避免硬编码来源）。
struct QueryProviderTarget
{
    QString providerId;
    QString sourceType;
    QStringList languages;     ///< 支持语言；空=未声明（接受任意语言）
    bool keywordSearch = true; ///< 不支持关键词搜索的来源不分配查询
    double credibility = 0.5;
};

/// 查询计划中的一条查询（对应 discovery_queries 的待执行项）。
struct PlannedQuery
{
    QString keyword;
    QString normalizedKeyword;
    QString queryText;
    QString normalizedQuery;
    QString language;
    QString dimension;
    QString intent;
    QString providerId;
    QString sourceType;
    QString reason;
    double priority = 0.0;
};

// ---- E11-D：结果融合与内容分析值对象 ----

/**
 * @brief 融合输入：一条来自 Provider 的搜索结果（尚未规范化/去重）。
 *
 * 与 discovery_results 记录对应但不含 id；来源追溯字段（provider/sourceName/
 * sourceType/credibility）原样保留到输出记录与证据里。
 */
struct FusionInput
{
    qint64 taskId = 0;
    qint64 nodeId = 0;
    qint64 queryId = 0;
    QString provider;
    QString sourceName;
    QString sourceType = QStringLiteral("other");
    double credibility = 0.0;
    QString title;
    QString url;
    QString snippet;
    QString language;
    QString publishedAt;
    /// 可选：可用的正文/摘要全文（优先用于内容哈希与内容相似）；为空时回退 snippet。
    QString contentText;
    /// 可选：触发该结果的查询关键词与维度（只做追溯，不参与去重）。
    QString queryKeyword;
    QString dimension;
};

/// 融合后保留的一条来源证据（同 URL / 同内容 / 高相似被归并的多来源结果）。
struct FusedEvidence
{
    qint64 nodeId = 0;
    qint64 queryId = 0;
    QString provider;
    QString sourceName;
    QString sourceType = QStringLiteral("other");
    double credibility = 0.0;
    QString url;
    QString normalizedUrl;
    QString title;
    QString snippet;
    QString language;
    QString publishedAt;
    QString queryKeyword;
    QString dimension;
    /// 该证据在融合中的判定：New（代表）/ DuplicateUrl / DuplicateHash / DuplicateSimilar。
    DiscoveryResultStatus status = DiscoveryResultStatus::New;
};

/// 融合后的唯一结果组：一个 dedup_group_key 对应的代表结果 + 合并的多来源证据。
struct FusedResult
{
    QString dedupGroupKey;       ///< 稳定分组键（"url:" + 代表归一 URL）
    QString url;                 ///< 代表 URL（原始，来自主证据）
    QString normalizedUrl;
    QString title;
    QString normalizedTitle;
    QString snippet;
    QString language;
    QString publishedAt;
    QString contentHash;         ///< 正文/摘要内容哈希（无文本时为空）
    QString sourceType = QStringLiteral("other"); ///< 合并后代表来源类型（最高可信度证据）
    double credibility = 0.0;    ///< 合并可信度 = max(各证据可信度)
    int primaryIndex = 0;        ///< 主证据在 evidences 中的下标
    QList<FusedEvidence> evidences;
    /// 是否与传入的已落库结果重复（true 时不会新建可采集组，仅标记重复）。
    bool duplicateOfExisting = false;
    /// 与已落库结果重复时的类型（New 表示不重复）。
    DiscoveryResultStatus duplicateStatus = DiscoveryResultStatus::New;
};

/// 融合统计（用于融合前后计数断言与界面展示）。
struct FusionStats
{
    int inputCount = 0;
    int uniqueCount = 0;            ///< 新建的唯一组数（不含与既有结果重复的输入）
    int duplicateUrlCount = 0;
    int duplicateHashCount = 0;
    int duplicateSimilarCount = 0;
    int synonymMergedCount = 0;     ///< 因别名/同义词归一而判定为重复的数量（含在 duplicateSimilar 中）
    int skippedCount = 0;           ///< 非法/非 http(s) URL 被跳过
    int existingDuplicateCount = 0; ///< 命中已有结果（跨批次/跨轮次）的重复数
    int multiSourceGroupCount = 0;  ///< 合并了 >= 2 条来源证据的组数
};

struct FusionOptions
{
    bool aliasesEnabled = true;         ///< 标题归一启用术语别名表（互斥锁 ↔ mutex）
    bool matchSimilarTitles = true;     ///< 标题相似度达到阈值时归并
    bool matchSimilarContent = true;    ///< 摘要/正文相似度达到阈值时归并
    double similarThreshold = 0.82;     ///< 自动归并相似度阈值（0,1]；保守高于 B01 建议阈值
    int minContentSimilarChars = 30;    ///< 内容相似度比较的最小归一文本长度
};

// ---- 记录结构（字段与 v20 表列一一对应）----

/// discovery_tasks 的六个计数字段聚合。
struct DiscoveryTaskCounters
{
    int totalNodes = 0;
    int expandedNodes = 0;
    int discoveredNodes = 0;
    int duplicateNodes = 0;
    int pagesFetched = 0;
    int pagesFailed = 0;
};

struct DiscoveryTaskRecord
{
    qint64 id = 0;
    qint64 subjectId = 0;
    QString rootTopic;
    QString language;
    QString profileJson = QStringLiteral("{}");
    QString configJson = QStringLiteral("{}");
    DiscoveryTaskStatus status = DiscoveryTaskStatus::Queued;
    QString stage = QStringLiteral("understanding");
    QString stopReason;
    DiscoveryTaskCounters counters;
    QString errorMessage;
    QString startedAt;
    QString finishedAt;
    QString createdAt;
    QString updatedAt;
};

struct DiscoveryNodeRecord
{
    qint64 id = 0;
    qint64 taskId = 0;
    qint64 subjectId = 0;
    qint64 parentNodeId = 0;
    qint64 parentKnowledgeId = 0;
    qint64 knowledgeId = 0;
    QString keyword;
    QString normalizedKeyword;
    int depth = 0;
    double priority = 0.0;
    DiscoveryNodeStatus status = DiscoveryNodeStatus::Pending;
    int expandCount = 0;
    int retryCount = 0;
    QString sourceOrigin;
    QString reason;
    QString lastError;
    QString createdAt;
    QString updatedAt;
};

struct DiscoveryQueryRecord
{
    qint64 id = 0;
    qint64 taskId = 0;
    qint64 nodeId = 0;
    QString provider;
    QString queryText;
    QString language;
    QString dimension;
    QString intent;
    QString normalizedQuery; ///< E12-B：PlannedQuery 归一化文本
    QString planReason;      ///< E12-B：规划理由
    QString sourceType;      ///< E12-B：来源类型
    bool planned = false;    ///< E12-B：由 QueryPlanner 产出、等待引擎消费
    double priority = 0.0;
    DiscoveryQueryStatus status = DiscoveryQueryStatus::Pending;
    int resultCount = 0;
    int fetchedCount = 0;
    QString errorMessage;
    QString executedAt;
    QString createdAt;
};

struct DiscoveryResultRecord
{
    qint64 id = 0;
    qint64 taskId = 0;
    qint64 nodeId = 0;
    qint64 queryId = 0;
    QString provider;
    QString sourceName;
    SourceType sourceType = SourceType::Other;
    double credibility = 0.0;
    QString title;
    QString normalizedTitle;
    QString url;
    QString normalizedUrl;
    QString snippet;
    QString language;
    QString publishedAt;
    QString contentHash;
    DiscoveryResultStatus collectionStatus = DiscoveryResultStatus::New;
    QString errorMessage;
    QString dedupGroupKey;
    qint64 resourceId = 0;
    QString fetchedAt;
    QString createdAt;
};

struct DiscoveryRunRecord
{
    qint64 id = 0;
    qint64 taskId = 0;
    int runIndex = 0;
    DiscoveryRunStatus status = DiscoveryRunStatus::Running;
    QString stopReason;
    int nodesAdded = 0;
    int nodesDuplicate = 0;
    int pagesFetched = 0;
    int pagesFailed = 0;
    int queriesExecuted = 0;
    QString errorMessage;
    QString startedAt;
    QString finishedAt;
};

/// 融合输出：逐输入结果记录 + 新建唯一组（含多来源证据）+ 统计。
struct FusionOutcome
{
    /// 与输入一一对应的结果记录（已填 normalizedUrl/normalizedTitle/contentHash/
    /// dedupGroupKey/collectionStatus；重复项 marked 为 duplicate_*，非法 URL 为 skipped）。
    QList<DiscoveryResultRecord> records;
    /// 新建的唯一结果组（含合并后的多来源证据）；与既有结果重复的输入不进入此列表。
    QList<FusedResult> groups;
    FusionStats stats;
};


// ---- E11-E：递归知识发现引擎值对象 ----

/// 一条从页面内容/结构中发现的新候选关键词。
struct DiscoveredCandidate
{
    QString keyword;
    QString normalizedKeyword;
    QString evidenceText;      ///< 证据原文（标题/链接文本/上下文，截断）
    QString sourceOrigin;      ///< heading / link / term / text
    QString reason;            ///< 生成原因（可解释）
    double priority = 0.5;     ///< 0~1，用于下一层扩展排序
    int depthHint = 0;         ///< 页面内结构层级提示（0=最外层）
};

/// 发现进度快照（进度回调/异步 Job 信号使用；单调字段除当前节点/阶段外不回退）。
struct DiscoveryProgress
{
    QString stage;             ///< understanding / searching / fetching / extracting / done
    QString currentKeyword;
    qint64 currentNodeId = 0;
    int depth = 0;
    int nodesTotal = 0;        ///< 任务内节点总数（已发现的唯一节点）
    int nodesExpanded = 0;
    int nodesPending = 0;
    int nodesDiscovered = 0;   ///< 本轮/本次新增子节点数（累计）
    int nodesDuplicate = 0;    ///< 命中已有节点（去重）次数
    int pagesFetched = 0;
    int pagesFailed = 0;
    int queriesExecuted = 0;
};

/// 一次发现运行的结果摘要（对应 discovery_runs 与界面展示）。
struct DiscoveryRunSummary
{
    qint64 taskId = 0;
    qint64 runId = 0;
    DiscoveryStopReason stopReason = DiscoveryStopReason::None;
    int nodesAdded = 0;
    int nodesDuplicate = 0;
    int pagesFetched = 0;
    int pagesFailed = 0;
    int queriesExecuted = 0;
    int resultsUnique = 0;
    int resultsDuplicate = 0;
    int resultsSkipped = 0;
    int candidatesCreated = 0;
    int maxDepthReached = 0;
    QString errorMessage;
};

} // namespace domain
} // namespace kf
