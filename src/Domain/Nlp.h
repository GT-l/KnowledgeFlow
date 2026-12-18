#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include "Domain/AppError.h"

namespace kf
{
namespace domain
{

/**
 * @brief A07 文本语言标记。
 */
enum class NlpLanguage
{
    Unknown = 0,
    Chinese,
    English,
    Mixed
};

/**
 * @brief A07 分词结果。
 *
 * 约定：
 *  - start/length 指向**原始文本**的字符偏移（UTF-16 code unit），
 *    便于把术语定位回原文证据（ARCHITECTURE §9）。
 *  - text 是归一化词形（英文小写、中文原样）；surface 是原文形态。
 *  - charCount 是字符数：中文按字计，英文按字符计。
 */
struct TextToken
{
    QString text;
    QString surface;
    int start = 0;
    int length = 0;
    int charCount = 1;
    NlpLanguage language = NlpLanguage::Unknown;
    bool stopWord = false;
};

/**
 * @brief A07 参与术语抽取的文档单元（一个资料片段，或一个资料标题）。
 */
struct TermDocument
{
    QString id;
    QString text;
    qint64 resourceId = 0;
    qint64 segmentId = 0;   // 0 表示标题级证据（无片段）
    bool isTitle = false;
    QList<TextToken> tokens; // 全部 token（含停用词，供证据定位使用）
};

/**
 * @brief A07 术语抽取参数（全部可配置，默认值见 ALGO_NLP_TERM_EXTRACTION_V1.md）。
 */
struct TermExtractionOptions
{
    int maxTerms = 30;             // 最多输出多少个候选术语
    int minTermFrequency = 2;      // 语料级最小出现次数（总出现次数）
    int minDocumentFrequency = 1;  // 最少出现在多少个文档中
    int minTermLength = 2;         // 中文术语最小长度（字符）
    int maxTermLength = 12;        // 术语最大长度（字符）
    int maxCompoundLength = 6;     // 组合词窗口最大 token 数
    int maxCompoundChars = 6;      // 组合词最大字符数
    int minCompoundCount = 2;      // 组合词在语料中的最小出现次数
    int minCompoundDocs = 2;       // 组合词最少出现在多少个文档中
    bool discoverCompounds = true; // 是否做无词典组合词发现
    double tfidfWeight = 0.6;      // 混合评分权重：TF-IDF
    double textRankWeight = 0.4;   // 混合评分权重：TextRank
    double minScore = 0.0;         // 低于该分数的术语直接丢弃
};

/**
 * @brief 术语在文档中的一次出现（含偏移），用于生成证据。
 */
struct TermSpan
{
    QString term;
    int start = 0;
    int length = 0;
    bool compound = false;  // true = 由组合词发现产生
};

/**
 * @brief 语料级术语统计（Domain 只放数据，算法在 Infrastructure）。
 */
struct TermStatistics
{
    int documentCount = 0;
    QList<QHash<QString, int>> documentTermCounts; // 每个文档的术语频次
    QHash<QString, int> termFrequency;             // 语料级总频次
    QHash<QString, int> documentFrequency;          // 语料级文档频次
    QList<QList<TermSpan>> documentSpans;           // 每个文档的术语出现跨度（按起点有序）
};

/**
 * @brief A07 术语评分结果。
 */
struct TermScore
{
    QString term;
    double score = 0.0;   // 混合评分（0~1，归一化后）
    double tfidf = 0.0;   // 原始 TF-IDF 分数（量级 1~10）
    double textRank = 0.0;// 原始 TextRank 分数（PR 值，量级 1e-4）
    // FIX-02 F-12：两个子提取器额外暴露归一化分，混合层必须用归一化值加权，
    // 否则 TextRank 项比 TF-IDF 项小 2~3 个数量级，混合评分退化为纯 TF-IDF。
    double tfidfNormalized = 0.0;    // TF-IDF 归一化分（0~1）
    double textRankNormalized = 0.0; // TextRank 归一化分（0~1）
    int termFrequency = 0;
    int documentFrequency = 0;
    QString algorithm;         // 算法名
    QString algorithmVersion;  // 算法版本
};

/**
 * @brief 候选知识点的一条证据（ARCHITECTURE §6 knowledge_sources）。
 *
 * evidenceStart/End 是**片段清洗文本内**的字符偏移；
 * 片段在原始 HTML 中的位置见 resource_segments.start_offset/end_offset。
 */
struct CandidateEvidence
{
    qint64 resourceId = 0;
    qint64 segmentId = 0;   // 0 = 标题级证据
    QString evidenceText;
    int evidenceStart = -1;
    int evidenceEnd = -1;
    double weight = 0.0;
    QString relationType = QStringLiteral("evidence");
    /// E11-F（v21）：来源类型：source_quote / system_summary / model_generated / unverified。
    QString originType = QStringLiteral("source_quote");
};

/**
 * @brief A07 候选知识点。
 *
 * 语义约束：这是**算法建议**，不是已确认知识。
 * 必须携带证据、来源、评分与算法版本（ARCHITECTURE §9）。
 */
struct KnowledgeCandidate
{
    QString name;
    QString summary;           // 自动截取的上下文片段（系统整理文本，非原文断言）
    QString content;           // 知识点正文（LLM 校对后的讲解；空表示未生成）
    double score = 0.0;
    double confidence = 0.0;   // 0~1；样本不足时显著偏低
    QString algorithm;
    QString algorithmVersion;
    QStringList keywords;
    QList<CandidateEvidence> evidence;
    qint64 parentId = 0;       ///< 父知识点 id（0 = 根节点）；E10 条目结构展开用
    // E11-F（v21）：内容来源与规则估计指标（默认值保持旧行为）。
    QString contentOrigin;     ///< ''=未知 / system_summary / model_generated / unverified
    int difficulty = 2;        ///< 1–5
    int importance = 2;        ///< 1–3
    int estimatedMinutes = 20; ///< 1–1440
};

/**
 * @brief 候选构建结果统计。
 */
struct CandidateBuildResult
{
    int created = 0;
    int updated = 0;
    int skipped = 0;
    int failed = 0;
    QStringList errors;
};

/**
 * @brief 分词器接口（A07）。实现必须可替换、可离线复现。
 */
class ITokenizer
{
public:
    virtual ~ITokenizer() = default;
    virtual QString name() const = 0;
    virtual QString version() const = 0;
    virtual QList<TextToken> tokenize(const QString &text) const = 0;
};

/**
 * @brief 停用词过滤器接口（A07）。
 */
class IStopWordFilter
{
public:
    virtual ~IStopWordFilter() = default;
    virtual bool isStopWord(const QString &token) const = 0;
};

/**
 * @brief 术语抽取器接口（A07）。
 */
class ITermExtractor
{
public:
    virtual ~ITermExtractor() = default;
    virtual QString name() const = 0;
    virtual QString version() const = 0;
    virtual QList<TermScore> extract(const TermStatistics &statistics,
                                      const TermExtractionOptions &options) const = 0;
};

} // namespace domain
} // namespace kf
