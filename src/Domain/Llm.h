#pragma once

#include <QHash>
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

/// E12-B 分阶段课程生成预算：总预算 90k tokens，阶段上限之和 76k，留重试余量。
struct CurriculumLlmBudget
{
    int subjectTotalTokens = 90000;
    int outlineTokens = 6000;
    int refineTokens = 3000;
    int expandTokens = 2000;
    int validateTokens = 4000;
    int gapFillTokens = 3000;
    int maxGapFillRounds = 2;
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
 * @brief 校对/生成后的一条知识点（微课）：标题 / 简介 / 正文 / 示例 / 误区 / 自测 / 原文依据。
 *
 * evidence 必须是页面正文中原样出现的片段（由实现校验），用于防止模型编造；
 * content/example/pitfalls/selfCheck 是模型基于原文与通用知识整理的教学内容，
 * 调用方标记为 model_generated；其中 content 要求是「能独立读懂」的分点讲解，
 * 而不是一句简介（v0.0.13 起）。
 */
struct ResourceKnowledgePoint
{
    QString title;
    QString summary;       ///< 一句话简介（不超过 60 字）
    QString content;       ///< 分点讲解：是什么 / 为什么重要 / 核心原理或使用步骤
    QString example;       ///< 完整示例：代码/命令/场景 + 解释（可为空）
    QString pitfalls;      ///< 常见误区/易错点（可为空）
    QString selfCheck;     ///< 自测题 + 参考答案（可为空）
    QString evidence;      ///< 原文依据片段（必须能在页面文本中找到）
    QString knowledgeType;
    double confidence = 0.6;
};

/// 把结构化微课字段拼成知识点正文（保留多行分段；示例/误区/自测各自成节）。
inline QString formatLessonContent(const ResourceKnowledgePoint &point)
{
    QString text = point.content.trimmed();
    if (!point.example.trimmed().isEmpty())
        text += QStringLiteral("\n\n示例：\n") + point.example.trimmed();
    if (!point.pitfalls.trimmed().isEmpty())
        text += QStringLiteral("\n\n常见误区：\n") + point.pitfalls.trimmed();
    if (!point.selfCheck.trimmed().isEmpty())
        text += QStringLiteral("\n\n自测：\n") + point.selfCheck.trimmed();
    return text;
}

/**
 * @brief E12-R-C 结构化微课输出（新 Schema）：按教学策略的模块键返回内容。
 *
 * moduleContents 键为 SectionType 的字符串键（concept/principle/example/...）；
 * 只有调用方请求的模块键才会被采纳，内容必须通过调用方的质量验证才算生成成功。
 */
struct StructuredLesson
{
    QString summary;
    QHash<QString, QString> moduleContents;
    QString knowledgeType;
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

    /// 校对并整理一页公开资料：抽取真正可学习的知识点（过滤导航/页脚/菜单等噪声）。
    /// 默认实现返回 LlmUnavailable（调用方回落规则抽取）；输出条目必须带原文依据。
    virtual AppError proofreadResource(const QString &parentTopic, const QString &pageTitle,
                                       const QString &pageText,
                                       QList<ResourceKnowledgePoint> *out) const
    {
        Q_UNUSED(parentTopic);
        Q_UNUSED(pageTitle);
        Q_UNUSED(pageText);
        if (out)
            out->clear();
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("LLM 资料校对不可用"));
    }

    /// 为单个知识点生成一节自包含微课（概念讲解 / 示例 / 常见误区 / 自测）。
    /// hints 可为空（无资料时由模型结合通用知识讲解）；默认实现返回 LlmUnavailable，
    /// 调用方回落到已有正文/资料摘要，不得覆盖用户已填内容。
    virtual AppError generateLesson(const QString &parentTopic, const QString &name,
                                    const QString &hintText,
                                    ResourceKnowledgePoint *out) const
    {
        Q_UNUSED(parentTopic);
        Q_UNUSED(name);
        Q_UNUSED(hintText);
        if (out)
            *out = ResourceKnowledgePoint();
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("LLM 微课生成不可用"));
    }

    /// E12-R-C：按教学策略与模块清单生成结构化微课（新 Schema）。
    /// 默认实现桥接旧 generateLesson，保证既有增强器 / 测试 Mock 继续可用。
    virtual AppError generateStructuredLesson(const QString &parentTopic, const QString &name,
                                              const QString &strategyKey,
                                              const QStringList &moduleKeys,
                                              const QString &hintText,
                                              StructuredLesson *out) const
    {
        Q_UNUSED(strategyKey);
        if (!out)
            return AppError(ErrorCode::InvalidArgument,
                            QStringLiteral("structured lesson output is null"));
        *out = StructuredLesson();
        ResourceKnowledgePoint kp;
        const AppError err = generateLesson(parentTopic, name, hintText, &kp);
        if (!err.isOk())
            return err;
        out->summary = kp.summary;
        out->knowledgeType = kp.knowledgeType;
        const auto wanted = [&moduleKeys](const char *key) {
            return moduleKeys.isEmpty() || moduleKeys.contains(QString::fromLatin1(key));
        };
        if (wanted("concept") && !kp.summary.trimmed().isEmpty())
            out->moduleContents.insert(QStringLiteral("concept"), kp.summary);
        if (wanted("principle") && !kp.content.trimmed().isEmpty())
            out->moduleContents.insert(QStringLiteral("principle"), kp.content);
        if (wanted("example") && !kp.example.trimmed().isEmpty())
            out->moduleContents.insert(QStringLiteral("example"), kp.example);
        if (wanted("pitfall") && !kp.pitfalls.trimmed().isEmpty())
            out->moduleContents.insert(QStringLiteral("pitfall"), kp.pitfalls);
        if (wanted("self_check") && !kp.selfCheck.trimmed().isEmpty())
            out->moduleContents.insert(QStringLiteral("self_check"), kp.selfCheck);
        return AppError::ok();
    }

    // ---- E12-B 分阶段课程规划端口（默认不可用，调用方回落规则/资料路径）----

    /// A：根据主题与框架种子规划专业课程大纲（一级模块名列表）。
    virtual AppError planCurriculumOutline(const QString &topic, const QStringList &seedTexts,
                                           QStringList *outModules, int *outTokens) const
    {
        Q_UNUSED(topic); Q_UNUSED(seedTexts); Q_UNUSED(outModules); Q_UNUSED(outTokens);
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("LLM 大纲规划不可用"));
    }

    /// B：细化一个模块为课时标题列表。
    virtual AppError refineModule(const QString &moduleTitle, const QStringList &evidenceTexts,
                                  QStringList *outLessons, int *outTokens) const
    {
        Q_UNUSED(moduleTitle); Q_UNUSED(evidenceTexts); Q_UNUSED(outLessons); Q_UNUSED(outTokens);
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("LLM 模块细化不可用"));
    }

    /// C：扩展一个课时的子知识点列表。
    virtual AppError expandSubtopics(const QString &lessonTitle, const QStringList &evidenceTexts,
                                     QStringList *outSubtopics, int *outTokens) const
    {
        Q_UNUSED(lessonTitle); Q_UNUSED(evidenceTexts); Q_UNUSED(outSubtopics); Q_UNUSED(outTokens);
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("LLM 知识点扩展不可用"));
    }

    /// E：审查知识树并给出缺口/不合理分类建议（每条为一句可读描述）。
    virtual AppError validateCurriculum(const QStringList &outline, const QStringList &evidenceTexts,
                                        QStringList *outGaps, int *outTokens) const
    {
        Q_UNUSED(outline); Q_UNUSED(evidenceTexts); Q_UNUSED(outGaps); Q_UNUSED(outTokens);
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("LLM 体系审查不可用"));
    }
};

} // namespace domain
} // namespace kf
