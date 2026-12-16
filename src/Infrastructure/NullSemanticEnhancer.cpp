#include "Infrastructure/NullSemanticEnhancer.h"

namespace kf
{
namespace infra
{

namespace
{

domain::AppError unavailable(const QString &what)
{
    return domain::AppError(domain::ErrorCode::LlmUnavailable,
                            QStringLiteral("LLM 增强未配置（%1）").arg(what));
}

} // namespace

bool NullSemanticEnhancer::available() const
{
    return false;
}

QString NullSemanticEnhancer::name() const
{
    return QStringLiteral("null");
}

domain::AppError NullSemanticEnhancer::enhanceTopic(const QString &topic,
                                                   const QStringList &sourceCategories,
                                                   domain::TopicProfile *out) const
{
    Q_UNUSED(topic);
    Q_UNUSED(sourceCategories);
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null topic profile output"));
    *out = domain::TopicProfile();
    return unavailable(QStringLiteral("enhanceTopic"));
}

domain::AppError NullSemanticEnhancer::suggestDimensions(
    const domain::TopicProfile &profile,
    QList<domain::DiscoveryDimension> *out) const
{
    Q_UNUSED(profile);
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null dimension output"));
    out->clear();
    return unavailable(QStringLiteral("suggestDimensions"));
}

domain::AppError NullSemanticEnhancer::suggestKeywords(
    const domain::TopicProfile &profile,
    const QList<domain::ExpandedKeyword> &existing,
    QList<domain::ExpandedKeyword> *out) const
{
    Q_UNUSED(profile);
    Q_UNUSED(existing);
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null keyword output"));
    out->clear();
    return unavailable(QStringLiteral("suggestKeywords"));
}

domain::AppError NullSemanticEnhancer::summarize(const QString &name,
                                                const QStringList &evidenceTexts,
                                                QString *summary) const
{
    Q_UNUSED(name);
    Q_UNUSED(evidenceTexts);
    if (!summary)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null summary output"));
    summary->clear();
    return unavailable(QStringLiteral("summarize"));
}

domain::AppError NullSemanticEnhancer::suggestRelations(
    const QList<domain::SemanticNodeRef> &nodes,
    QList<domain::SemanticRelationSuggestion> *out) const
{
    Q_UNUSED(nodes);
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null relation output"));
    out->clear();
    return unavailable(QStringLiteral("suggestRelations"));
}

} // namespace infra
} // namespace kf
