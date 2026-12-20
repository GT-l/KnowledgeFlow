#pragma once

#include <QString>

#include <memory>

#include "Domain/Llm.h"

class QJsonObject;

namespace kf
{
namespace infra
{

/**
 * @brief E11-H 可选 LLM 增强的真实 OpenAI 兼容客户端。
 *
 * 约束（D-E11-3 / D-E11-6）：
 *  - 配置只从环境变量读取：`KF_LLM_ENABLED`（默认关闭，需显式 1/true/on）、
 *    `KF_LLM_BASE_URL`、`KF_LLM_MODEL`、`KF_LLM_FALLBACK_MODEL`、`KF_LLM_API_KEY`、
 *    `KF_LLM_TIMEOUT_MS`、`KF_LLM_MAX_RETRIES`；API Key 不落配置/数据库/日志/错误文本。
 *  - POST `<baseUrl>/chat/completions`，解析 choices[0].message.content 中的 JSON；
 *    剥离 `<think>...</think>` / 残留 `</think>` 与 Markdown 代码围栏。
 *  - 模型回退链：主模型重试耗尽后切到 fallbackModel；429 与错误码 1302/1305 按限流退避，
 *    5xx/网络/超时按有界重试；任何失败统一返回 LlmUnavailable，由调用方回落规则路径。
 *  - 输出 schema 校验：id 必须属于输入节点、sourceIds 必须引用输入节点、关系类型必须合法、
 *    禁止输出输入证据中不存在的 URL；无法校验的条目整条丢弃。
 *  - 无 Key / 未启用时 available() 为 false，所有增强方法返回 LlmUnavailable 并清空输出。
 */
class OpenAiCompatibleEnhancer : public domain::ISemanticEnhancer
{
public:
    OpenAiCompatibleEnhancer(domain::LlmConfig config, QString apiKey);

    /// 从环境变量构造（默认关闭；Key 仅来自 KF_LLM_API_KEY）。
    static OpenAiCompatibleEnhancer fromEnvironment();

    /// 读取环境变量配置；apiKeyOut 可为空；noteOut 给出不可用原因（不含 Key）。
    static domain::LlmConfig configFromEnvironment(QString *apiKeyOut = nullptr,
                                                   QString *noteOut = nullptr);

    /// 环境变量是否显式启用（KF_LLM_ENABLED 为 1/true/yes/on）。
    static bool enabledInEnvironment();

    bool available() const override;
    QString name() const override;

    domain::AppError enhanceTopic(const QString &topic,
                                  const QStringList &sourceCategories,
                                  domain::TopicProfile *out) const override;

    domain::AppError suggestDimensions(const domain::TopicProfile &profile,
                                       QList<domain::DiscoveryDimension> *out) const override;

    domain::AppError suggestKeywords(const domain::TopicProfile &profile,
                                     const QList<domain::ExpandedKeyword> &existing,
                                     QList<domain::ExpandedKeyword> *out) const override;

    domain::AppError summarize(const QString &name,
                               const QStringList &evidenceTexts,
                               QString *summary) const override;

    domain::AppError suggestRelations(const QList<domain::SemanticNodeRef> &nodes,
                                      QList<domain::SemanticRelationSuggestion> *out) const override;

    /// 校对一页公开资料并整理为若干可学习知识点（标题/简介/微课正文/示例/误区/自测/原文依据）。
    /// 只依据页面正文，输出条目必须通过原文依据校验；导航/页脚等噪声标题被丢弃。
    domain::AppError proofreadResource(const QString &parentTopic, const QString &pageTitle,
                                       const QString &pageText,
                                       QList<domain::ResourceKnowledgePoint> *out) const override;

    /// 为单个知识点生成一节自包含微课（300-600 字分点讲解 + 示例 + 误区 + 自测）。
    domain::AppError generateLesson(const QString &parentTopic, const QString &name,
                                    const QString &hintText,
                                    domain::ResourceKnowledgePoint *out) const override;

    /// E12-R-C：按教学策略与模块清单生成结构化微课（新 Prompt / 新 JSON Schema）。
    domain::AppError generateStructuredLesson(const QString &parentTopic, const QString &name,
                                              const QString &strategyKey,
                                              const QStringList &moduleKeys,
                                              const QString &hintText,
                                              domain::StructuredLesson *out) const override;

    domain::AppError planCurriculumOutline(const QString &topic, const QStringList &seedTexts,
                                           QStringList *outModules, int *outTokens) const override;
    domain::AppError refineModule(const QString &moduleTitle, const QStringList &evidenceTexts,
                                  QStringList *outLessons, int *outTokens) const override;
    domain::AppError expandSubtopics(const QString &lessonTitle, const QStringList &evidenceTexts,
                                     QStringList *outSubtopics, int *outTokens) const override;
    domain::AppError validateCurriculum(const QStringList &outline,
                                        const QStringList &evidenceTexts,
                                        QStringList *outGaps, int *outTokens) const override;

    /// 连接与模型可用性自检（设置页「测试连接」用）；不返回 Key。
    domain::AppError ping(QString *messageOut = nullptr) const;

    /// 测试/诊断用：已配置模型名与是否需要 Key（不暴露 Key 本身）。
    QString configuredModel() const { return m_config.model; }
    QString configuredFallbackModel() const { return m_config.fallbackModel; }
    bool hasApiKey() const { return !m_apiKey.isEmpty(); }

private:
    domain::AppError chatJson(const QString &systemPrompt, const QString &userPrompt,
                              QJsonObject *outObject, int maxTokens = 4096) const;

    domain::LlmConfig m_config;
    QString m_apiKey;
};

/**
 * @brief 按环境变量创建语义增强器：已启用且配置完整返回 OpenAI 兼容实现，
 * 否则返回 NullSemanticEnhancer（noteOut 说明原因，不含 Key）。
 */
std::unique_ptr<domain::ISemanticEnhancer> createSemanticEnhancerFromEnvironment(
    QString *noteOut = nullptr);

} // namespace infra
} // namespace kf
