#pragma once

#include <QHash>
#include <QList>
#include <QString>

#include "Domain/CancellationToken.h"
#include "Domain/Nlp.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/ResourceRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief A07 用例：把 A06 清洗后的资料变成带证据的候选知识点。
 *
 * 数据流（ARCHITECTURE §5「知识提取」）：
 *   CleanDocument → Tokenizer → TermCorpusBuilder → ITermExtractor
 *                → KnowledgeCandidate（含证据/评分/算法版本） → KnowledgeRepository
 *
 * 约束：
 *  - 只处理 status='cleaned' 的资料；raw / failed 资料不参与。
 *  - 输出全部是 review_status='candidate' 的**算法建议**，不是已确认知识。
 *  - 幂等：重复执行不会产生重复候选，也不会覆盖用户已确认的知识点。
 */
class BuildKnowledgeCandidatesUseCase
{
public:
    struct Options
    {
        domain::TermExtractionOptions extraction;
        int maxEvidencePerCandidate = 5;
        int maxKeywordsPerCandidate = 5;
    };

    BuildKnowledgeCandidatesUseCase(const domain::ITokenizer &tokenizer,
                                    const domain::IStopWordFilter &stopWords,
                                    infra::ResourceRepository &resourceRepository,
                                    infra::KnowledgeRepository &knowledgeRepository,
                                    const domain::ITermExtractor &extractor);

    domain::AppError build(qint64 subjectId, const Options &options,
                            domain::CancellationToken token,
                            domain::CandidateBuildResult *result);

private:
    domain::KnowledgeCandidate buildCandidate(
        const domain::TermScore &score,
        const QList<domain::TermDocument> &documents,
        const domain::TermStatistics &statistics,
        const QHash<QString, QList<int>> &termDocumentIndex,
        const Options &options) const;

    const domain::ITokenizer &m_tokenizer;
    const domain::IStopWordFilter &m_stopWords;
    infra::ResourceRepository &m_resourceRepository;
    infra::KnowledgeRepository &m_knowledgeRepository;
    const domain::ITermExtractor &m_extractor;
};

} // namespace application
} // namespace kf
