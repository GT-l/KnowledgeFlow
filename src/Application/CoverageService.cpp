#include "Application/CoverageService.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <cmath>

#include "Application/SubjectGuard.h"
#include "Domain/Discovery.h"
#include "Domain/Relation.h"
#include "Domain/Subject.h"
#include "Infrastructure/CoverageRepository.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/RelationRepository.h"
#include "Infrastructure/SubjectRepository.h"
#include "Infrastructure/TermNormalizer.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::CoverageAssessment;
using domain::CoverageAssessmentRecord;
using domain::CoverageDimension;
using domain::CoverageDimensionScore;
using domain::CoverageGap;
using domain::CoverageOptions;
using domain::CoverageRequest;
using domain::CoverageWeights;
using domain::DiscoveryNodeRecord;
using domain::DiscoveryTaskRecord;
using domain::ErrorCode;
using domain::KnowledgeEvidence;
using domain::KnowledgeNode;
using domain::KnowledgeRelation;
using domain::RelationReviewStatus;
using domain::RelationType;
using domain::Subject;

namespace
{

QString dimensionKey(CoverageDimension dim)
{
    return domain::coverageDimensionToString(dim);
}

double clamp01(double value)
{
    if (value < 0.0)
        return 0.0;
    if (value > 1.0)
        return 1.0;
    return value;
}

double ratioScore(int count, int target)
{
    if (target <= 0)
        return 0.0;
    return clamp01(static_cast<double>(count) / static_cast<double>(target));
}

QString weightsToJson(const CoverageWeights &weights)
{
    QJsonObject obj;
    for (CoverageDimension dim : domain::allCoverageDimensions())
        obj.insert(dimensionKey(dim), weights.weightOf(dim));
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

QString scoresToJson(const QList<CoverageDimensionScore> &scores)
{
    QJsonObject root;
    for (const CoverageDimensionScore &s : scores)
    {
        QJsonObject item;
        item.insert(QStringLiteral("score"), s.score);
        item.insert(QStringLiteral("weight"), s.weight);
        item.insert(QStringLiteral("detail"), s.detail);
        root.insert(dimensionKey(s.dimension), item);
    }
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QString gapsToJson(const QList<CoverageGap> &gaps)
{
    QJsonArray arr;
    for (const CoverageGap &g : gaps)
    {
        QJsonObject item;
        item.insert(QStringLiteral("type"), g.type);
        item.insert(QStringLiteral("dimension"), g.dimension);
        item.insert(QStringLiteral("nodeId"), static_cast<qint64>(g.nodeId));
        item.insert(QStringLiteral("keyword"), g.keyword);
        item.insert(QStringLiteral("description"), g.description);
        item.insert(QStringLiteral("severity"), g.severity);
        arr.append(item);
    }
    return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

} // namespace

CoverageService::CoverageService(infra::Database &db)
    : m_db(db)
{
}

QString CoverageService::algorithmVersion()
{
    return QStringLiteral("e11-coverage-v1");
}

QString CoverageService::disclaimer()
{
    return QStringLiteral(
        "估计覆盖度：基于当前已采集内容与规则估算，仅用于提示学习盲区与补充方向，"
        "实际知识范围以学习目标为准。");
}

AppError CoverageService::assess(const CoverageRequest &request,
                                 CoverageAssessment *outAssessment) const
{
    if (outAssessment)
        *outAssessment = CoverageAssessment();
    if (request.subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("coverage assessment requires positive subjectId"));
    const CoverageOptions &opt = request.options;
    if (opt.lowThreshold <= 0.0 || opt.lowThreshold > 1.0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("lowThreshold must be in (0,1]"));
    if (opt.targetNodes < 1 || opt.targetFoundation < 1 || opt.targetAdvanced < 1
        || opt.targetCore < 1 || opt.targetSources < 1)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("coverage targets must be positive"));
    double weightSum = 0.0;
    for (CoverageDimension dim : domain::allCoverageDimensions())
    {
        const double w = opt.weights.weightOf(dim);
        if (!std::isfinite(w) || w < 0.0)
            return AppError(ErrorCode::InvalidArgument,
                            QStringLiteral("coverage weight for %1 must be non-negative")
                                .arg(dimensionKey(dim)));
        weightSum += w;
    }
    if (weightSum <= 0.0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("coverage weights sum must be positive"));

    infra::SubjectRepository subjects(m_db);
    Subject subject;
    AppError err = subjects.findById(request.subjectId, &subject);
    if (!err.isOk())
        return err;

    QString topic = request.topic.trimmed();
    qint64 taskId = 0;
    if (request.taskId > 0)
    {
        infra::DiscoveryRepository discovery(m_db);
        DiscoveryTaskRecord task;
        err = discovery.findTask(request.taskId, &task);
        if (!err.isOk())
            return err;
        if (task.subjectId != request.subjectId)
        {
            return AppError(ErrorCode::NotFound,
                            QStringLiteral("discovery task %1 not in subject %2")
                                .arg(request.taskId).arg(request.subjectId));
        }
        taskId = task.id;
        if (topic.isEmpty())
            topic = task.rootTopic.trimmed();
    }
    if (topic.isEmpty())
        topic = subject.name.trimmed();
    if (topic.isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("coverage assessment requires non-empty topic"));

    infra::KnowledgeRepository knowledge(m_db);
    infra::RelationRepository relations(m_db);
    QList<KnowledgeNode> nodes;
    err = knowledge.listNodes(request.subjectId, &nodes);
    if (!err.isOk())
        return err;
    QList<KnowledgeRelation> allRelations;
    err = relations.list(request.subjectId, -1, &allRelations);
    if (!err.isOk())
        return err;

    const int nodeCount = nodes.size();
    int foundationCount = 0;
    int advancedCount = 0;
    int coreCount = 0;
    int practiceCount = 0;
    int evidenceNodeCount = 0;
    int hierarchyCount = 0;
    int parentedCount = 0;
    QSet<QString> sourceKeys;
    QList<KnowledgeNode> emptyContentNodes;

    for (const KnowledgeNode &node : nodes)
    {
        if (node.difficulty <= 2)
            ++foundationCount;
        if (node.difficulty >= 4)
            ++advancedCount;
        if (node.importance >= 3)
            ++coreCount;
        if (node.content.trimmed().size() >= 20)
            ++practiceCount;
        if (node.parentId > 0)
        {
            ++hierarchyCount;
            ++parentedCount;
        }
        if (node.content.trimmed().isEmpty() && node.description.trimmed().isEmpty())
            emptyContentNodes.append(node);

        QList<KnowledgeEvidence> evidence;
        const AppError eerr = knowledge.listEvidence(node.id, &evidence);
        if (!eerr.isOk())
            return eerr;
        if (!evidence.isEmpty())
            ++evidenceNodeCount;
        for (const KnowledgeEvidence &ev : evidence)
        {
            if (ev.resourceId > 0)
                sourceKeys.insert(QStringLiteral("id:%1").arg(ev.resourceId));
            else if (!ev.resourceUrl.trimmed().isEmpty())
                sourceKeys.insert(QStringLiteral("url:%1").arg(ev.resourceUrl.trimmed()));
        }
    }

    QSet<qint64> prereqRelatedIds;
    for (const KnowledgeRelation &rel : allRelations)
    {
        if (rel.type != RelationType::Prerequisite)
            continue;
        if (rel.reviewStatus == RelationReviewStatus::Rejected)
            continue;
        if (rel.sourceId > 0)
            prereqRelatedIds.insert(rel.sourceId);
        if (rel.targetId > 0)
            prereqRelatedIds.insert(rel.targetId);
    }
    int prereqNodeCount = 0;
    for (const KnowledgeNode &node : nodes)
    {
        if (prereqRelatedIds.contains(node.id))
            ++prereqNodeCount;
    }

    const int sourceCount = sourceKeys.size();
    const double practiceRatio = nodeCount == 0
                                     ? 0.0
                                     : clamp01(static_cast<double>(practiceCount) / nodeCount);
    const double evidenceRatio = nodeCount == 0
                                     ? 0.0
                                     : clamp01(static_cast<double>(evidenceNodeCount) / nodeCount);
    double hierarchyScore = 0.0;
    if (nodeCount == 1)
        hierarchyScore = 1.0;
    else if (nodeCount > 1)
        hierarchyScore = clamp01(static_cast<double>(hierarchyCount) / nodeCount);
    const double prereqScore = nodeCount == 0
                                   ? 0.0
                                   : clamp01(static_cast<double>(prereqNodeCount) / nodeCount);

    QList<CoverageDimensionScore> scores;
    const auto addScore = [&](CoverageDimension dim, double score, const QString &detail) {
        CoverageDimensionScore s;
        s.dimension = dim;
        s.score = clamp01(score);
        s.weight = opt.weights.weightOf(dim);
        s.detail = detail;
        scores.append(s);
    };
    addScore(CoverageDimension::Domain, ratioScore(nodeCount, opt.targetNodes),
             QStringLiteral("知识点 %1 个，目标 %2 个").arg(nodeCount).arg(opt.targetNodes));
    addScore(CoverageDimension::Foundation, ratioScore(foundationCount, opt.targetFoundation),
             QStringLiteral("基础知识点（难度≤2）%1 个，目标 %2 个")
                 .arg(foundationCount).arg(opt.targetFoundation));
    addScore(CoverageDimension::Advanced, ratioScore(advancedCount, opt.targetAdvanced),
             QStringLiteral("进阶知识点（难度≥4）%1 个，目标 %2 个")
                 .arg(advancedCount).arg(opt.targetAdvanced));
    addScore(CoverageDimension::Core, ratioScore(coreCount, opt.targetCore),
             QStringLiteral("核心知识点（重要性=3）%1 个，目标 %2 个")
                 .arg(coreCount).arg(opt.targetCore));
    addScore(CoverageDimension::Practice, practiceRatio,
             QStringLiteral("具备详细正文（≥20 字）知识点 %1 个，共 %2 个")
                 .arg(practiceCount).arg(nodeCount));
    addScore(CoverageDimension::Source, ratioScore(sourceCount, opt.targetSources),
             QStringLiteral("证据来源 %1 个，目标 %2 个").arg(sourceCount).arg(opt.targetSources));
    addScore(CoverageDimension::Evidence, evidenceRatio,
             QStringLiteral("带证据知识点 %1 个，共 %2 个")
                 .arg(evidenceNodeCount).arg(nodeCount));
    addScore(CoverageDimension::Hierarchy, hierarchyScore,
             QStringLiteral("有父级知识点 %1 个，共 %2 个（单节点视为完整）")
                 .arg(parentedCount).arg(nodeCount));
    addScore(CoverageDimension::Prerequisite, prereqScore,
             QStringLiteral("关联前置关系的知识点 %1 个，共 %2 个")
                 .arg(prereqNodeCount).arg(nodeCount));

    double weightedSum = 0.0;
    double usedWeight = 0.0;
    double overall = 0.0;
    for (const CoverageDimensionScore &s : scores)
    {
        weightedSum += s.weight * s.score;
        usedWeight += s.weight;
    }
    if (usedWeight > 0.0)
        overall = weightedSum / usedWeight;
    const double overallScore = std::round(overall * 10000.0) / 100.0; // 0–100，两位小数

    QList<CoverageGap> gaps;
    // 1) 维度零覆盖/低覆盖缺口（按维度固定顺序）。
    for (const CoverageDimensionScore &s : scores)
    {
        if (s.weight <= 0.0)
            continue;
        const QString label = domain::coverageDimensionLabel(s.dimension);
        if (s.score <= 0.0)
        {
            CoverageGap g;
            g.type = QString::fromLatin1(domain::CoverageGapType::DimensionZero);
            g.dimension = dimensionKey(s.dimension);
            g.keyword = QStringLiteral("%1 %2").arg(topic, label);
            g.description = QStringLiteral("维度「%1」估计覆盖度为 0：%2")
                                .arg(label, s.detail);
            g.severity = 1.0;
            gaps.append(g);
        }
        else if (s.score < opt.lowThreshold)
        {
            CoverageGap g;
            g.type = QString::fromLatin1(domain::CoverageGapType::DimensionLow);
            g.dimension = dimensionKey(s.dimension);
            g.keyword = QStringLiteral("%1 %2").arg(topic, label);
            g.description = QStringLiteral("维度「%1」估计覆盖度 %2 偏低（阈值 %3）：%4")
                                .arg(label)
                                .arg(s.score, 0, 'f', 2)
                                .arg(opt.lowThreshold, 0, 'f', 2)
                                .arg(s.detail);
            g.severity = clamp01(1.0 - s.score);
            gaps.append(g);
        }
    }

    // 2) 只有名称/无内容的知识点。
    for (const KnowledgeNode &node : emptyContentNodes)
    {
        CoverageGap g;
        g.type = QString::fromLatin1(domain::CoverageGapType::EmptyContent);
        g.dimension = dimensionKey(CoverageDimension::Practice);
        g.nodeId = node.id;
        g.keyword = node.name;
        g.description = QStringLiteral("知识点「%1」只有名称，缺少简介与正文内容").arg(node.name);
        g.severity = 0.8;
        gaps.append(g);
    }

    // 3) 缺少前置关系：优先指出高难度节点；若完全没有前置关系再补一条主题级缺口。
    bool addedPrereqGap = false;
    for (const KnowledgeNode &node : nodes)
    {
        if (node.difficulty < 3 || prereqRelatedIds.contains(node.id))
            continue;
        CoverageGap g;
        g.type = QString::fromLatin1(domain::CoverageGapType::MissingPrerequisite);
        g.dimension = dimensionKey(CoverageDimension::Prerequisite);
        g.nodeId = node.id;
        g.keyword = QStringLiteral("%1 前置知识").arg(node.name);
        g.description = QStringLiteral("知识点「%1」（难度 %2）缺少前置关系")
                            .arg(node.name).arg(node.difficulty);
        g.severity = 0.6;
        gaps.append(g);
        addedPrereqGap = true;
    }
    if (!addedPrereqGap && nodeCount > 0 && prereqScore <= 0.0)
    {
        CoverageGap g;
        g.type = QString::fromLatin1(domain::CoverageGapType::MissingPrerequisite);
        g.dimension = dimensionKey(CoverageDimension::Prerequisite);
        g.keyword = QStringLiteral("%1 前置知识").arg(topic);
        g.description = QStringLiteral("当前主题尚无任何前置关系");
        g.severity = 0.6;
        gaps.append(g);
    }

    // 4) 来源单一。
    if (nodeCount > 0 && sourceCount <= 1)
    {
        CoverageGap g;
        g.type = QString::fromLatin1(domain::CoverageGapType::SingleSource);
        g.dimension = dimensionKey(CoverageDimension::Source);
        g.keyword = QStringLiteral("%1 更多来源").arg(topic);
        g.description = QStringLiteral("当前证据仅来自 %1 个来源，来源单一").arg(sourceCount);
        g.severity = 0.5;
        gaps.append(g);
    }

    CoverageAssessment local;
    local.subjectId = request.subjectId;
    local.taskId = taskId;
    local.topic = topic;
    local.overallScore = overallScore;
    local.dimensions = scores;
    local.gaps = gaps;
    local.weights = opt.weights;
    local.algorithm = QStringLiteral("e11-coverage");
    local.algorithmVersion = algorithmVersion();
    if (outAssessment)
        *outAssessment = local;
    return AppError::ok();
}

AppError CoverageService::assessAndSave(const CoverageRequest &request,
                                        CoverageAssessment *outAssessment,
                                        qint64 *outId) const
{
    if (outId)
        *outId = 0;
    const AppError writable = guard::requireWritableSubject(m_db, request.subjectId);
    if (!writable.isOk())
        return writable;

    CoverageAssessment assessment;
    AppError err = assess(request, &assessment);
    if (!err.isOk())
        return err;

    CoverageAssessmentRecord rec;
    rec.subjectId = assessment.subjectId;
    rec.taskId = assessment.taskId;
    rec.topic = assessment.topic;
    rec.overallScore = assessment.overallScore;
    rec.weightsJson = weightsToJson(assessment.weights);
    rec.scoresJson = scoresToJson(assessment.dimensions);
    rec.gapsJson = gapsToJson(assessment.gaps);
    rec.algorithm = assessment.algorithm;
    rec.algorithmVersion = assessment.algorithmVersion;
    rec.createdAt = infra::Database::nowIsoUtc();

    infra::CoverageRepository repo(m_db);
    qint64 id = 0;
    err = repo.save(rec, &id);
    if (!err.isOk())
        return err;
    assessment.id = id;
    assessment.createdAt = rec.createdAt;
    if (outAssessment)
        *outAssessment = assessment;
    if (outId)
        *outId = id;
    return AppError::ok();
}

AppError CoverageService::createExpansionTask(const CoverageAssessment &assessment,
                                              qint64 *outTaskId) const
{
    if (outTaskId)
        *outTaskId = 0;
    if (assessment.subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("expansion task requires positive subjectId"));
    if (assessment.topic.trimmed().isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("expansion task requires non-empty topic"));
    if (assessment.gaps.isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("coverage assessment has no gaps"));

    const AppError writable = guard::requireWritableSubject(m_db, assessment.subjectId);
    if (!writable.isOk())
        return writable;

    infra::DiscoveryRepository discovery(m_db);
    DiscoveryTaskRecord task;
    task.subjectId = assessment.subjectId;
    task.rootTopic = QStringLiteral("%1 · 覆盖度补全").arg(assessment.topic.trimmed());
    task.language = QStringLiteral("zh");
    task.configJson = QStringLiteral(
        "{\"maxDepth\":2,\"maxNodes\":50,\"maxPages\":20,\"maxTotalQueries\":50}");
    qint64 taskId = 0;
    AppError err = discovery.createTask(task, &taskId);
    if (!err.isOk())
        return err;

    for (const CoverageGap &gap : assessment.gaps)
    {
        QString keyword = gap.keyword.trimmed();
        if (keyword.isEmpty())
        {
            const QString dimLabel = gap.dimension.isEmpty()
                                         ? QStringLiteral("知识补充")
                                         : domain::coverageDimensionLabel(
                                               domain::coverageDimensionFromString(gap.dimension));
            keyword = QStringLiteral("%1 %2").arg(assessment.topic.trimmed(), dimLabel);
        }
        QString normalized = infra::TermNormalizer::normalize(keyword, false).normalized;
        if (normalized.isEmpty())
            normalized = keyword.toLower().trimmed();

        DiscoveryNodeRecord node;
        node.taskId = taskId;
        node.subjectId = assessment.subjectId;
        node.keyword = keyword;
        node.normalizedKeyword = normalized;
        node.depth = 0;
        node.priority = clamp01(1.0 - 0.5 * clamp01(gap.severity));
        node.status = domain::DiscoveryNodeStatus::Pending;
        node.sourceOrigin = QStringLiteral("coverage_gap");
        node.reason = gap.description;
        qint64 nodeId = 0;
        bool inserted = false;
        err = discovery.addNode(node, &nodeId, &inserted);
        if (!err.isOk() && err.code() != ErrorCode::AlreadyExists)
            return err;
    }
    if (outTaskId)
        *outTaskId = taskId;
    return AppError::ok();
}

} // namespace application
} // namespace kf
