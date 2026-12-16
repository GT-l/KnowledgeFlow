#pragma once

#include "Domain/Llm.h"

namespace kf
{
namespace infra
{

/**
 * @brief E11-B 默认语义增强器：未配置 LLM 时的 Null 实现。
 *
 * available() 恒为 false；所有增强调用返回 LlmUnavailable 并清空输出，
 * 不输出任何伪造内容；发现主流程在无 LLM 时由规则路径独立完成。
 */
class NullSemanticEnhancer : public domain::ISemanticEnhancer
{
public:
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
};

} // namespace infra
} // namespace kf
