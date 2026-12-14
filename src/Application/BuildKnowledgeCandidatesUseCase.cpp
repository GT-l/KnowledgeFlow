#include "BuildKnowledgeCandidatesUseCase.h"

#include <QSet>

#include <algorithm>

#include "Infrastructure/TermCorpusBuilder.h"

namespace kf
{
namespace application
{

namespace
{

/// 取术语所在句子作为上下文摘要（系统整理文本，不是原文断言）。
QString buildSnippet(const QString &text, int start, int length, int maxChars = 160)
{
    if (text.isEmpty() || start < 0)
        return QString();
    const int end = qMin(text.size(), start + qMax(0, length));
    int left = qMax(0, start);
    int right = qMin(text.size(), end);

    const QString delimiters = QString::fromUtf8("。！？；!?;\n");
    for (int i = left - 1; i >= 0 && left - i < 60; --i)
    {
        if (delimiters.contains(text.at(i)))
        {
            left = i + 1;
            break;
        }
    }
    for (int i = right; i < text.size() && i - right < 60; ++i)
    {
        if (delimiters.contains(text.at(i)))
        {
            right = i + 1;
            break;
        }
    }
    while (right < text.size() && text.at(right).isSpace())
        ++right;
    while (left < right && text.at(left).isSpace())
        ++left;

    QString snippet = text.mid(left, right - left).trimmed();
    if (snippet.size() > maxChars)
        snippet = snippet.left(maxChars) + QStringLiteral("…");
    return snippet;
}

} // namespace

BuildKnowledgeCandidatesUseCase::BuildKnowledgeCandidatesUseCase(
    const domain::ITokenizer &tokenizer,
    const domain::IStopWordFilter &stopWords,
    infra::ResourceRepository &resourceRepository,
    infra::KnowledgeRepository &knowledgeRepository,
    const domain::ITermExtractor &extractor)
    : m_tokenizer(tokenizer)
    , m_stopWords(stopWords)
    , m_resourceRepository(resourceRepository)
    , m_knowledgeRepository(knowledgeRepository)
    , m_extractor(extractor)
{
}

domain::AppError BuildKnowledgeCandidatesUseCase::build(
    qint64 subjectId, const Options &options, domain::CancellationToken token,
    domain::CandidateBuildResult *result)
{
    if (result)
        *result = domain::CandidateBuildResult();

    if (subjectId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subjectId must be positive"));
    }

    QList<domain::ResourceRecord> resources;
    const domain::AppError listError = m_resourceRepository.listByStatus(
        subjectId, QStringLiteral("cleaned"), &resources);
    if (!listError.isOk())
    {
        if (result)
        {
            ++result->failed;
            result->errors.append(listError.message());
        }
        return listError;
    }

    // ---- 组装文档：每个资料标题 + 每个资料片段各算一篇文档 ----
    // FIX-05 F-32：片段改为**一次查询**取回并按资料归组，替代「每篇资料查一次」的 N+1。
    QHash<qint64, QList<domain::StoredSegment>> segmentsByResource;
    const domain::AppError segmentError = m_resourceRepository.listCleanedSegmentsBySubject(
        subjectId, &segmentsByResource);
    if (!segmentError.isOk())
    {
        if (result)
        {
            ++result->failed;
            result->errors.append(segmentError.message());
        }
        return segmentError;
    }

    QList<domain::TermDocument> documents;
    documents.reserve(resources.size() * 2);
    for (const domain::ResourceRecord &record : resources)
    {
        if (token.isCancelled())
        {
            const domain::AppError cancelled(domain::ErrorCode::UserCancelled,
                                             QStringLiteral("candidate build cancelled"));
            if (result)
                result->errors.append(cancelled.message());
            return cancelled;
        }

        if (!record.title.trimmed().isEmpty())
        {
            domain::TermDocument titleDocument;
            titleDocument.id = QStringLiteral("title:%1").arg(record.id);
            titleDocument.text = record.title;
            titleDocument.resourceId = record.id;
            titleDocument.segmentId = 0;
            titleDocument.isTitle = true;
            titleDocument.tokens = m_tokenizer.tokenize(record.title);
            documents.append(titleDocument);
        }

        const QList<domain::StoredSegment> segments = segmentsByResource.value(record.id);
        for (const domain::StoredSegment &segment : segments)
        {
            if (segment.text.trimmed().isEmpty())
                continue;
            domain::TermDocument document;
            document.id = QStringLiteral("segment:%1").arg(segment.id);
            document.text = segment.text;
            document.resourceId = record.id;
            document.segmentId = segment.id;
            document.tokens = m_tokenizer.tokenize(segment.text);
            documents.append(document);
        }
    }

    if (documents.isEmpty())
        return domain::AppError::ok(); // 没有可分析的干净资料：不算失败

    // ---- 语料统计 + 术语打分 ----
    const domain::TermStatistics statistics =
        infra::TermCorpusBuilder::build(documents, options.extraction, &m_stopWords);
    const QList<domain::TermScore> scores =
        m_extractor.extract(statistics, options.extraction);

    // FIX-05 F-32：一次性建「术语 → 文档下标」倒排索引。旧实现每个术语都遍历全部文档
    // 与文档内全部术语，代价是 O(术语数 × 文档数 × 文档内术语数)；现在只看命中文档。
    QHash<QString, QList<int>> termDocumentIndex;
    for (int docIndex = 0; docIndex < statistics.documentTermCounts.size(); ++docIndex)
    {
        const QHash<QString, int> &counts = statistics.documentTermCounts.at(docIndex);
        for (auto it = counts.constBegin(); it != counts.constEnd(); ++it)
            termDocumentIndex[it.key()].append(docIndex);
    }

    // ---- 生成候选并落库 ----
    for (const domain::TermScore &score : scores)
    {
        if (token.isCancelled())
        {
            const domain::AppError cancelled(domain::ErrorCode::UserCancelled,
                                             QStringLiteral("candidate build cancelled"));
            if (result)
                result->errors.append(cancelled.message());
            return cancelled;
        }

        const domain::KnowledgeCandidate candidate =
            buildCandidate(score, documents, statistics, termDocumentIndex, options);

        infra::KnowledgeRepository::UpsertOutcome outcome =
            infra::KnowledgeRepository::UpsertOutcome::Created;
        qint64 knowledgeId = 0;
        const domain::AppError saveError = m_knowledgeRepository.upsertCandidate(
            subjectId, candidate, &outcome, &knowledgeId);
        if (!saveError.isOk())
        {
            if (result)
            {
                ++result->failed;
                result->errors.append(saveError.message());
            }
            continue;
        }
        if (result)
        {
            switch (outcome)
            {
            case infra::KnowledgeRepository::UpsertOutcome::Created:
                ++result->created;
                break;
            case infra::KnowledgeRepository::UpsertOutcome::Updated:
                ++result->updated;
                break;
            case infra::KnowledgeRepository::UpsertOutcome::Protected:
                ++result->skipped;
                break;
            }
        }
    }

    return domain::AppError::ok();
}

domain::KnowledgeCandidate BuildKnowledgeCandidatesUseCase::buildCandidate(
    const domain::TermScore &score,
    const QList<domain::TermDocument> &documents,
    const domain::TermStatistics &statistics,
    const QHash<QString, QList<int>> &termDocumentIndex,
    const Options &options) const
{
    domain::KnowledgeCandidate candidate;
    candidate.name = score.term;
    candidate.score = score.score;
    candidate.algorithm = score.algorithm;
    candidate.algorithmVersion = score.algorithmVersion;

    // ---- 证据：命中该术语的所有出现位置 ----
    struct EvidenceEntry
    {
        domain::CandidateEvidence evidence;
        double weight = 0.0;
    };
    QList<EvidenceEntry> entries;

    for (int docIndex = 0; docIndex < statistics.documentSpans.size(); ++docIndex)
    {
        if (docIndex >= documents.size())
            break;
        const domain::TermDocument &document = documents.at(docIndex);
        const int count = statistics.documentTermCounts.at(docIndex).value(score.term);
        if (count <= 0)
            continue;

        for (const domain::TermSpan &span : statistics.documentSpans.at(docIndex))
        {
            if (span.term != score.term)
                continue;
            domain::CandidateEvidence evidence;
            evidence.resourceId = document.resourceId;
            evidence.segmentId = document.segmentId;
            evidence.evidenceText = document.text.mid(span.start, span.length);
            evidence.evidenceStart = span.start;
            evidence.evidenceEnd = span.start + span.length;
            evidence.weight = static_cast<double>(count);
            evidence.relationType = QStringLiteral("evidence");

            EvidenceEntry entry;
            entry.evidence = evidence;
            entry.weight = static_cast<double>(count);
            entries.append(entry);
        }
    }

    std::sort(entries.begin(), entries.end(),
              [](const EvidenceEntry &a, const EvidenceEntry &b) {
                  if (a.weight != b.weight)
                      return a.weight > b.weight;
                  if (a.evidence.resourceId != b.evidence.resourceId)
                      return a.evidence.resourceId < b.evidence.resourceId;
                  return a.evidence.evidenceStart < b.evidence.evidenceStart;
              });

    for (int i = 0; i < entries.size() && i < options.maxEvidencePerCandidate; ++i)
        candidate.evidence.append(entries.at(i).evidence);

    // ---- 摘要：最佳证据所在句（系统整理文本）----
    if (!entries.isEmpty())
    {
        const domain::CandidateEvidence &best = entries.first().evidence;
        for (const domain::TermDocument &document : documents)
        {
            if (document.resourceId != best.resourceId)
                continue;
            if (document.segmentId != best.segmentId)
                continue;
            candidate.summary = buildSnippet(document.text, best.evidenceStart,
                                             best.evidenceEnd - best.evidenceStart);
            break;
        }
    }

    // ---- 关键词：同一文档中与该术语共现的高分术语 ----
    // FIX-05 F-32：用倒排索引只访问命中该术语的文档（结果与旧的全量扫描一致）。
    QList<QPair<double, QString>> related;
    const QList<int> hitDocuments = termDocumentIndex.value(score.term);
    for (int docIndex : hitDocuments)
    {
        if (docIndex < 0 || docIndex >= statistics.documentTermCounts.size())
            continue;
        const QHash<QString, int> &counts = statistics.documentTermCounts.at(docIndex);
        for (auto it = counts.constBegin(); it != counts.constEnd(); ++it)
        {
            if (it.key() == score.term)
                continue;
            related.append(qMakePair(static_cast<double>(it.value()), it.key()));
        }
    }
    std::sort(related.begin(), related.end(),
              [](const QPair<double, QString> &a, const QPair<double, QString> &b) {
                  if (a.first != b.first)
                      return a.first > b.first;
                  return a.second < b.second;
              });
    QSet<QString> seen;
    for (int i = 0; i < related.size() && candidate.keywords.size() < options.maxKeywordsPerCandidate;
         ++i)
    {
        if (seen.contains(related.at(i).second))
            continue;
        seen.insert(related.at(i).second);
        candidate.keywords.append(related.at(i).second);
    }

    // ---- 置信度：证据充分度 × 评分 ----
    // 文档频次不足或证据只有一条时，置信度显著偏低（PRD §10：不显示虚假高精度）。
    const double documentFactor = qMin(1.0, score.documentFrequency / 3.0);
    const double evidenceFactor = qMin(1.0, candidate.evidence.size() / 2.0);
    candidate.confidence = documentFactor * evidenceFactor * qBound(0.0, score.score, 1.0);

    return candidate;
}

} // namespace application
} // namespace kf
