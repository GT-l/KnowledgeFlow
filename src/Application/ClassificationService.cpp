#include "Application/ClassificationService.h"
#include "Application/SubjectGuard.h"

#include <QHash>

#include <algorithm>
#include <cmath>

namespace kf
{
namespace application
{

namespace
{

double clamp01(double value)
{
    if (value < 0.0)
        return 0.0;
    if (value > 1.0)
        return 1.0;
    return value;
}

/// 有效特征数阈值：少于 3 个词的文本不足以判断类别（与向量化器口径一致）。
constexpr int kMinFeaturesPerDocument = 3;

} // namespace

ClassificationService::ClassificationService(infra::Database &db)
    : m_db(db)
    , m_stopWords()
    , m_tokenizer(m_stopWords)
    , m_vectorizer(m_tokenizer, m_stopWords)
    , m_clusterer()
    , m_knowledge(db)
    , m_repo(db)
    , m_knowledgeService(db)
{
}

domain::AppError ClassificationService::detect(
    qint64 subjectId, const domain::ClassificationOptions &options,
    domain::ClassificationResult *out, int *newCount)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableSubject(m_db, subjectId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("output result must not be null"));
    *out = domain::ClassificationResult{};
    if (newCount)
        *newCount = 0;

    QList<domain::KnowledgeNode> nodes;
    domain::AppError err = m_knowledge.listNodes(subjectId, &nodes);
    if (!err.isOk())
        return err;

    // 1. 过滤：合并/归档/空名称不参与；用户已手工归类的不参与（受保护）。
    QList<domain::KnowledgeNode> usable;
    usable.reserve(nodes.size());
    for (const domain::KnowledgeNode &node : nodes)
    {
        if (node.reviewStatus == domain::KnowledgeReviewStatus::Merged
            || node.reviewStatus == domain::KnowledgeReviewStatus::Archived)
        {
            ++out->skippedInactive;
            continue;
        }
        if (node.name.trimmed().isEmpty())
        {
            ++out->skippedInactive;
            continue;
        }
        // 用户手工归类的节点：不重新归类，也不让它左右本次聚类结果。
        if (node.sourceType == QStringLiteral("user") && node.parentId > 0)
        {
            ++out->skippedProtected;
            continue;
        }
        usable.append(node);
    }
    out->considered = usable.size();

    const int sampleFloor = std::max(3, options.minDocuments);
    if (usable.size() < sampleFloor)
    {
        out->notes.append(
            QStringLiteral("可比较知识点仅 %1 个（阈值 %2），样本不足，未生成分类建议")
                .arg(usable.size())
                .arg(sampleFloor));
        QList<domain::ClassificationSuggestion> existing;
        err = m_repo.list(subjectId,
                          static_cast<int>(domain::ClassificationStatus::Suggested), &existing);
        if (!err.isOk())
            return err;
        out->suggestions = existing;
        return domain::AppError::ok();
    }

    // 2. 文档向量（空向量 = 有效特征不足，不得静默当作"没有相似性"）。
    QStringList notes;
    const QList<domain::DocumentVector> vectors = m_vectorizer.build(usable, &notes);

    QList<domain::DocumentVector> validVectors;
    validVectors.reserve(vectors.size());
    QHash<qint64, const domain::KnowledgeNode *> nodeById;
    nodeById.reserve(usable.size());
    for (const domain::KnowledgeNode &node : usable)
        nodeById.insert(node.id, &node);

    for (int i = 0; i < vectors.size(); ++i)
    {
        const domain::DocumentVector &vec = vectors.at(i);
        if (vec.isEmpty() || vec.weights.size() < kMinFeaturesPerDocument)
        {
            ++out->skippedSparse;
            continue;
        }
        validVectors.append(vec);
    }

    if (validVectors.size() < sampleFloor)
    {
        out->notes.append(
            QStringLiteral("有效文本特征不足：仅 %1 个知识点可用于聚类（阈值 %2），未生成分类建议")
                .arg(validVectors.size())
                .arg(sampleFloor));
        out->notes.append(notes);
        QList<domain::ClassificationSuggestion> existing;
        err = m_repo.list(subjectId,
                          static_cast<int>(domain::ClassificationStatus::Suggested), &existing);
        if (!err.isOk())
            return err;
        out->suggestions = existing;
        return domain::AppError::ok();
    }

    // 3. 聚类。
    out->clusters = m_clusterer.cluster(validVectors, options);
    if (out->clusters.isEmpty())
    {
        out->notes.append(QStringLiteral(
            "未发现达到相似度阈值（%1）的知识簇；单例已被过滤，不产生类别建议")
                              .arg(options.minSimilarity));
    }

    // 语言分布只作口径说明：混合语言不阻断聚类（分词器已按语种切分）。
    QHash<QString, int> languages;
    QHash<qint64, const domain::DocumentVector *> vectorById;
    for (const domain::DocumentVector &vec : validVectors)
    {
        vectorById.insert(vec.knowledgeId, &vec);
        languages[vec.language] += 1;
    }
    if (languages.size() > 1)
    {
        QStringList parts;
        for (auto it = languages.cbegin(); it != languages.cend(); ++it)
            parts.append(QStringLiteral("%1=%2").arg(it.key()).arg(it.value()));
        std::sort(parts.begin(), parts.end());
        out->notes.append(QStringLiteral("语言分布：%1（混合语言按同一特征空间聚类，"
                                         "跨语言同义表达可能不被识别）")
                              .arg(parts.join(QStringLiteral(", "))));
    }

    // 4. 簇 → 建议：成员挂到簇代表之下；代表自身不产生建议。
    QList<domain::ClassificationSuggestion> generated;
    for (const domain::ClassificationCluster &cluster : out->clusters)
    {
        const domain::DocumentVector *representative =
            vectorById.value(cluster.representativeId, nullptr);
        const domain::KnowledgeNode *representativeNode =
            nodeById.value(cluster.representativeId, nullptr);
        if (!representative || !representativeNode)
            continue;

        const double sizeWeight = std::min(
            1.0, static_cast<double>(cluster.memberIds.size())
                     / static_cast<double>(options.minClusterSize + 1));

        for (const qint64 memberId : cluster.memberIds)
        {
            if (memberId == cluster.representativeId)
                continue;
            const domain::DocumentVector *member = vectorById.value(memberId, nullptr);
            const domain::KnowledgeNode *memberNode = nodeById.value(memberId, nullptr);
            if (!member || !memberNode)
                continue;

            const double similarityToCentroid =
                cluster.similarityToCentroid.value(memberId, 0.0);
            const double similarityToRepresentative =
                infra::KnowledgeVectorizer::cosine(*member, *representative);

            // 置信度口径（文档 §4 同步记录）：
            //   base = 0.7×与质心余弦 + 0.3×与代表余弦
            //   归一化到 [0,1]：只在 minSimilarity 之上才有正分
            //   乘以簇规模权重（2 成员 = 2/3，3 成员及以上 = 1），避免
            //   「两个词碰巧相似」就被当成高置信度类别。
            const double base =
                0.7 * similarityToCentroid + 0.3 * similarityToRepresentative;
            const double span = std::max(1e-6, 1.0 - options.minSimilarity);
            const double normalized = clamp01((base - options.minSimilarity) / span);
            const double confidence = clamp01(normalized * sizeWeight);

            if (confidence < options.minConfidence)
            {
                ++out->droppedLowConfidence;
                continue;
            }

            domain::ClassificationSuggestion item;
            item.subjectId = subjectId;
            item.knowledgeId = memberId;
            item.suggestedParentId = cluster.representativeId;
            item.clusterKey = cluster.key;
            item.confidence = confidence;
            item.reason = QStringLiteral("centroid=%1 rep=%2 cohesion=%3 size=%4")
                              .arg(similarityToCentroid, 0, 'f', 3)
                              .arg(similarityToRepresentative, 0, 'f', 3)
                              .arg(cluster.cohesion, 0, 'f', 3)
                              .arg(cluster.memberIds.size());
            item.evidence = QStringLiteral("共有术语：%1；与代表「%2」相似度 %3")
                                .arg(cluster.terms.isEmpty()
                                         ? QStringLiteral("（无）")
                                         : cluster.terms.join(QStringLiteral(" / ")))
                                .arg(representativeNode->name)
                                .arg(similarityToRepresentative, 0, 'f', 2);
            item.algorithm = options.algorithm;
            item.algorithmVersion = options.algorithmVersion;
            generated.append(item);
        }
    }

    // 5. 稳定排序 + 上限，然后落库。
    std::sort(generated.begin(), generated.end(),
              [](const domain::ClassificationSuggestion &a,
                 const domain::ClassificationSuggestion &b) {
                  if (a.confidence != b.confidence)
                      return a.confidence > b.confidence;
                  return a.knowledgeId < b.knowledgeId;
              });
    if (generated.size() > options.maxSuggestions)
    {
        out->notes.append(QStringLiteral("建议数超过上限 %1，已按置信度截断")
                              .arg(options.maxSuggestions));
        generated.resize(options.maxSuggestions);
    }

    infra::ClassificationRepository::UpsertStat stat;
    err = m_repo.upsertSuggestions(subjectId, generated, &stat);
    if (!err.isOk())
        return err;
    if (stat.protectedCount > 0)
    {
        out->notes.append(QStringLiteral("%1 条建议已被用户确认/排除，本次未改写")
                              .arg(stat.protectedCount));
    }
    if (newCount)
        *newCount = stat.inserted;

    err = m_repo.list(subjectId,
                      static_cast<int>(domain::ClassificationStatus::Suggested),
                      &out->suggestions);
    if (!err.isOk())
        return err;
    return domain::AppError::ok();
}

domain::AppError ClassificationService::list(
    qint64 subjectId, int statusFilter,
    QList<domain::ClassificationSuggestion> *out)
{
    return m_repo.list(subjectId, statusFilter, out);
}

domain::AppError ClassificationService::reject(qint64 suggestionId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableSuggestion(m_db, suggestionId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    domain::ClassificationSuggestion item;
    const domain::AppError found = m_repo.find(suggestionId, &item);
    if (!found.isOk())
        return found;
    if (item.status == domain::ClassificationStatus::Confirmed)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("confirmed classification cannot be rejected"));
    }
    return m_repo.setReview(suggestionId, domain::ClassificationStatus::Rejected,
                            infra::Database::nowIsoUtc());
}

domain::AppError ClassificationService::accept(qint64 suggestionId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableSuggestion(m_db, suggestionId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    domain::ClassificationSuggestion item;
    const domain::AppError found = m_repo.find(suggestionId, &item);
    if (!found.isOk())
        return found;
    if (item.status == domain::ClassificationStatus::Confirmed)
        return domain::AppError::ok(); // 幂等：重复确认不报错
    if (item.status == domain::ClassificationStatus::Rejected)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("rejected classification cannot be accepted"));
    }

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for classifications"));

    // 改父节点 + 审核结论必须原子：否则会出现「建议已确认但树没动」或反之。
    infra::DbTransaction tx(db);
    if (!tx.isActive())
    {
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("BEGIN accept classification failed: %1")
                                    .arg(tx.errorText()));
    }

    const domain::AppError reparented = m_knowledgeService.setParentInTransaction(
        db, item.knowledgeId, item.suggestedParentId);
    if (!reparented.isOk())
        return reparented; // 析构回滚

    const domain::AppError reviewed = m_repo.setReviewInTransaction(
        db, suggestionId, domain::ClassificationStatus::Confirmed,
        infra::Database::nowIsoUtc());
    if (!reviewed.isOk())
        return reviewed;

    if (!tx.commit())
    {
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("commit accept classification failed: %1")
                                    .arg(tx.errorText()));
    }
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
