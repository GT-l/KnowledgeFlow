#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

namespace kf
{
namespace domain
{

/**
 * @brief B02 分类建议的人工审核状态。
 *
 * suggested = 算法建议（可被后续重跑更新）；
 * confirmed = 用户已确认并把知识点挂到该父节点（受保护，算法不得再改写）；
 * rejected  = 用户排除（同一知识点的同一建议不再自动重提）。
 */
enum class ClassificationStatus
{
    Suggested = 0,
    Confirmed,
    Rejected
};

inline QString classificationStatusToString(ClassificationStatus status)
{
    switch (status)
    {
    case ClassificationStatus::Suggested: return QStringLiteral("suggested");
    case ClassificationStatus::Confirmed: return QStringLiteral("confirmed");
    case ClassificationStatus::Rejected:  return QStringLiteral("rejected");
    }
    return QString();
}

inline ClassificationStatus classificationStatusFromString(const QString &text)
{
    if (text == QStringLiteral("confirmed")) return ClassificationStatus::Confirmed;
    if (text == QStringLiteral("rejected"))  return ClassificationStatus::Rejected;
    return ClassificationStatus::Suggested;
}

inline QString classificationStatusLabel(ClassificationStatus status)
{
    switch (status)
    {
    case ClassificationStatus::Suggested: return QStringLiteral("待确认");
    case ClassificationStatus::Confirmed: return QStringLiteral("已确认");
    case ClassificationStatus::Rejected:  return QStringLiteral("已排除");
    }
    return QStringLiteral("待确认");
}

/**
 * @brief B02 文档向量（TF-IDF 稀疏向量，L2 归一）。
 *
 * 约定：
 *  - weights 的键是**分词后的词形**（已过停用词、已折叠大小写），
 *    不是原文；原文与证据偏移不受影响。
 *  - norm 是 weights 的 L2 范数，归一后为 1；空向量 norm = 0。
 *  - language 只用于报告降级原因（混合语言主题不阻断聚类）。
 */
struct DocumentVector
{
    qint64 knowledgeId = 0;
    QString language;                 ///< zh / en / mixed / unknown（LanguageDetector 口径）
    QHash<QString, double> weights;
    double norm = 0.0;
    int tokenCount = 0;               ///< 参与建向量的有效词次数

    bool isEmpty() const { return weights.isEmpty() || norm <= 0.0; }
};

/**
 * @brief B02 聚类参数（全部显式记录到建议，便于复现）。
 *
 * 默认值刻意保守：宁可少给建议，也不用高置信度掩盖小样本。
 */
struct ClassificationOptions
{
    double minSimilarity = 0.35;   ///< 并入既有簇的最小余弦（与簇质心比较）
    int maxClusterSize = 12;       ///< 单簇成员上限（超过则新建簇，避免巨型「杂项」）
    int minClusterSize = 2;        ///< 少于该成员数的簇不作为类别建议（单例=噪声）
    int minFeatures = 3;           ///< 单个文档至少多少个有效特征才参与
    int minDocuments = 3;          ///< 主题至少多少个可比较文档，否则判为小样本降级
    double minConfidence = 0.2;    ///< 低于该置信度的建议不落库
    int maxSuggestions = 100;      ///< 单次最多返回多少条建议
    QString algorithm = QStringLiteral("b02-cluster");
    QString algorithmVersion = QStringLiteral("b02-cluster-v1");
};

/**
 * @brief 一个聚类结果（= 一条类别建议的来源）。
 */
struct ClassificationCluster
{
    QString key;                        ///< 稳定键（代表知识点 id 派生：cluster-<id>）
    QStringList terms;                  ///< 簇内高权重共有术语（证据摘要）
    QList<qint64> memberIds;            ///< 全部成员（含代表）
    qint64 representativeId = 0;        ///< 与质心最相近的成员（建议作为父节点）
    double cohesion = 0.0;              ///< 成员与质心的平均余弦
    QHash<qint64, double> similarityToCentroid; ///< 成员 → 与质心余弦
};

/**
 * @brief 一条持久化分类建议（knowledge_classifications 的领域镜像）。
 */
struct ClassificationSuggestion
{
    qint64 id = 0;
    qint64 subjectId = 0;
    qint64 knowledgeId = 0;
    qint64 suggestedParentId = 0;
    QString knowledgeName;      ///< 查询时回填（不落库）
    QString parentName;         ///< 查询时回填（不落库）
    QString clusterKey;
    double confidence = 0.0;
    QString reason;             ///< 置信度构成说明（如 centroid=0.62 rep=0.58）
    QString evidence;           ///< 共有术语 + 最近成员（可读证据）
    QString algorithm;
    QString algorithmVersion;
    ClassificationStatus status = ClassificationStatus::Suggested;
    QString createdAt;
    QString decidedAt;
};

/**
 * @brief 一次检测的完整回执（含降级说明与跳过计数）。
 *
 * notes 是给用户看的口径说明：小样本、无有效特征、混合语言、簇被裁掉等，
 * 必须显式说明而不是静默返回空列表。
 */
struct ClassificationResult
{
    QList<ClassificationSuggestion> suggestions;
    QList<ClassificationCluster> clusters;
    int considered = 0;        ///< 实际参与聚类的知识点数
    int skippedProtected = 0;  ///< 用户已手工归类（source_type='user' 且有父节点）跳过数
    int skippedSparse = 0;     ///< 有效特征不足跳过数
    int skippedInactive = 0;   ///< merged / archived / 空名称跳过数
    int droppedLowConfidence = 0; ///< 置信度低于阈值丢弃数
    QStringList notes;
};

} // namespace domain
} // namespace kf
