#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "Domain/AppError.h"
#include "Domain/Discovery.h"

namespace kf
{
namespace domain
{

/**
 * @brief E11-H 可选 LLM 增强配置（默认关闭）。
 *
 * 约束（D-E11-3）：API Key 只能从环境变量读取，不写入配置/INI/数据库/日志；
 * 真实 OpenAI 兼容客户端在 E11-H 实现，本批（E11-B）只落端口与 Null 实现。
 */
struct LlmConfig
{
    bool enabled = false;
    QString baseUrl;
    QString model;
    QString fallbackModel;
    int timeoutMs = 20000;
    int maxRetries = 2;
};

/// 关系建议的输入节点摘要（只含可直接校验的库内 id/名称/证据文本）。
struct SemanticNodeRef
{
    qint64 knowledgeId = 0;
    QString name;
    QStringList evidenceTexts;
};

/**
 * @brief LLM 关系建议（仅建议，不是事实）。
 *
 * sourceIds 必须引用本次输入中的资料/片段/节点 id；无法校验的输出由调用方整条丢弃。
 * LLM 不得生成或替换来源 URL、证据原文、搜索结果。
 */
struct SemanticRelationSuggestion
{
    qint64 fromKnowledgeId = 0;
    qint64 toKnowledgeId = 0;
    QString relationType;
    double confidence = 0.0;
    QString reason;
    QStringList sourceIds;
};

/**
 * @brief E11 语义增强端口（LLM 可选增强，独立于发现主流程）。
 *
 * 默认实现 Null 不可用；任何失败/超时/限流返回 AppError（LlmUnavailable 等），
 * 调用方必须自动回落到规则结果，不得把失败暴露为任务失败。
 * 实现不得在无证据时伪造 URL/原文/来源；输出仅为结构化建议，由上层校验。
 */
class ISemanticEnhancer
{
public:
    virtual ~ISemanticEnhancer() = default;

    virtual bool available() const = 0;
    virtual QString name() const = 0;

    /// 增强主题画像；只应补充/建议字段，不得声称完成来源验证。
    virtual AppError enhanceTopic(const QString &topic,
                                  const QStringList &sourceCategories,
                                  TopicProfile *out) const = 0;

    /// 建议额外维度（origin 应为 "llm"；不得覆盖数据驱动的通用/领域包维度）。
    virtual AppError suggestDimensions(const TopicProfile &profile,
                                       QList<DiscoveryDimension> *out) const = 0;

    /// 建议额外关键词（调用方强制 source=llm、validationStatus=unverified）。
    virtual AppError suggestKeywords(const TopicProfile &profile,
                                     const QList<ExpandedKeyword> &existing,
                                     QList<ExpandedKeyword> *out) const = 0;

    /// 生成摘要（调用方标记为系统整理/模型生成，不是原文证据）。
    virtual AppError summarize(const QString &name,
                               const QStringList &evidenceTexts,
                               QString *summary) const = 0;

    /// 建议节点间关系（调用方校验 id 与证据并统一写 pending，不自动确认）。
    virtual AppError suggestRelations(const QList<SemanticNodeRef> &nodes,
                                      QList<SemanticRelationSuggestion> *out) const = 0;
};

} // namespace domain
} // namespace kf
