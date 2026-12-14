#include <QtTest/QtTest>

#include <QElapsedTimer>

#include <QSqlQuery>
#include <QTemporaryDir>

#include <memory>

#include "Application/BuildKnowledgeCandidatesUseCase.h"
#include "Domain/AppPaths.h"
#include "Domain/CancellationToken.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/HybridTermExtractor.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/LanguageDetector.h"
#include "Infrastructure/ResourceRepository.h"
#include "Infrastructure/RuleTokenizer.h"
#include "Infrastructure/StopWordList.h"
#include "Infrastructure/TermCorpusBuilder.h"
#include "Infrastructure/TextRankTermExtractor.h"
#include "Infrastructure/TfidfTermExtractor.h"
#include "TestSupport.h"

using namespace kf;

/**
 * @brief A07 测试：分词、停用词、术语打分可重复性、组合词发现、
 *        候选知识点证据可追溯、幂等与用户结果保护。
 *
 * 全部基于固定样本集，不访问外部网络。
 */
class TestNlp : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void englishTokensAreCorrect();
    void chineseTokensAreCorrect();
    void stopWordsAreFiltered();
    void languageDetectionWorks();
    void tokenOffsetsPointBackToSource();
    // ---- FIX-04 F-25：CJK 扩展 B（代理对）不得被丢弃/切开 ----
    void tokenizerKeepsSurrogatePairCharsAndOffsets();

    void tfidfRankingIsReproducible();
    void textRankRankingIsReproducible();
    void hybridRankingIsReproducible();
    void hybridScoreIsNormalizedToUnitRange();
    void compoundDiscoveryFindsDomainTerm();
    void phraseGarbageIsRejected();

    void candidatesArePersistedAsCandidateStatus();
    void everyCandidateHasTraceableEvidence();
    void confirmedKnowledgeIsNotOverwritten();
    void rerunIsIdempotent();
    void emptyCorpusProducesNoCandidates();
    void cancelledRunProducesNothing();
    void candidatesSurviveRestart();
    void sparseEvidenceYieldsLowConfidence();
    // ---- FIX-05 F-32/F-34/F-35：规模回归（倒排索引 / 两趟扫描 / 入度预计算）----
    void largeCorpusBuildsRepeatablyWithinBound();

private:
    qint64 newSubject(const QString &name);
    qint64 insertCleanedResource(qint64 subjectId, const QString &title,
                                  const QString &url, const QStringList &segments);
    domain::TermDocument makeDocument(const QString &id, const QString &text) const;
    QList<domain::TermDocument> makeCorpus() const;
    QStringList topTerms(const QList<domain::TermScore> &scores, int count) const;

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<infra::ResourceRepository> m_resourceRepo;
    std::unique_ptr<infra::KnowledgeRepository> m_knowledgeRepo;
    std::unique_ptr<infra::StopWordList> m_stopWords;
    std::unique_ptr<infra::RuleTokenizer> m_tokenizer;
    std::unique_ptr<infra::HybridTermExtractor> m_extractor;
    int m_subjectSeq = 0;
};

void TestNlp::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY(m_db->open(m_dir.path() + QStringLiteral("/nlp-test.db")).isOk());
    m_resourceRepo = std::make_unique<infra::ResourceRepository>(*m_db);
    m_knowledgeRepo = std::make_unique<infra::KnowledgeRepository>(*m_db);
    m_stopWords = std::make_unique<infra::StopWordList>();
    m_tokenizer = std::make_unique<infra::RuleTokenizer>(*m_stopWords);
    m_extractor = std::make_unique<infra::HybridTermExtractor>();

    QVERIFY(m_stopWords->size() > 100);
}

qint64 TestNlp::newSubject(const QString &name)
{
    return testsupport::insertSubjectRaw(m_db->connection(), name);
}

qint64 TestNlp::insertCleanedResource(qint64 subjectId, const QString &title,
                                       const QString &url, const QStringList &segments)
{
    QString content = segments.join(QStringLiteral("\n"));
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO resources "
        "(subject_id,title,url,source_name,author,published_at,fetched_at,content,"
        "content_hash,language,status,error_message,created_at,updated_at) "
        "VALUES (:s,:t,:u,'fixture','','',:ts,:c,:h,'zh','cleaned','',:ts,:ts)"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":t"), title);
    q.bindValue(QStringLiteral(":u"), url);
    q.bindValue(QStringLiteral(":ts"), infra::Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":c"), content);
    q.bindValue(QStringLiteral(":h"), infra::ResourceRepository::hashContent(content));
    if (!q.exec())
        return 0;
    const qint64 resourceId = q.lastInsertId().toLongLong();

    int index = 0;
    for (const QString &segment : segments)
    {
        QSqlQuery s(m_db->connection());
        s.prepare(QStringLiteral(
            "INSERT INTO resource_segments "
            "(resource_id,segment_index,heading,content,start_offset,end_offset,page_number) "
            "VALUES (:r,:i,'',:c,NULL,NULL,NULL)"));
        s.bindValue(QStringLiteral(":r"), resourceId);
        s.bindValue(QStringLiteral(":i"), index++);
        s.bindValue(QStringLiteral(":c"), segment);
        if (!s.exec())
            return 0;
    }
    return resourceId;
}

domain::TermDocument TestNlp::makeDocument(const QString &id, const QString &text) const
{
    domain::TermDocument document;
    document.id = id;
    document.text = text;
    document.tokens = m_tokenizer->tokenize(text);
    return document;
}

QList<domain::TermDocument> TestNlp::makeCorpus() const
{
    QList<domain::TermDocument> corpus;
    corpus.append(makeDocument(QStringLiteral("d1"),
                               QStringLiteral("线程同步依赖互斥锁保护共享数据，避免数据竞争。")));
    corpus.append(makeDocument(QStringLiteral("d2"),
                               QStringLiteral("互斥锁通过锁定机制保护共享数据，避免数据竞争。")));
    corpus.append(makeDocument(QStringLiteral("d3"),
                               QStringLiteral("Mutex protects shared data by locking the critical section.")));
    corpus.append(makeDocument(QStringLiteral("d4"),
                               QStringLiteral("The mutex protects the shared data inside the critical section.")));
    return corpus;
}

QStringList TestNlp::topTerms(const QList<domain::TermScore> &scores, int count) const
{
    QStringList result;
    for (int i = 0; i < scores.size() && i < count; ++i)
        result.append(scores.at(i).term);
    return result;
}

// ---------------------------------------------------------------- 分词

void TestNlp::englishTokensAreCorrect()
{
    const QString text = QStringLiteral("Mutex protects shared data in std::vector and C++ code.");
    const QList<domain::TextToken> tokens = m_tokenizer->tokenize(text);

    QStringList words;
    for (const domain::TextToken &token : tokens)
        words.append(token.text);

    QCOMPARE(words, QStringList({QStringLiteral("mutex"), QStringLiteral("protects"),
                                 QStringLiteral("shared"), QStringLiteral("data"),
                                 QStringLiteral("in"), QStringLiteral("std::vector"),
                                 QStringLiteral("and"), QStringLiteral("c++"),
                                 QStringLiteral("code")}));
}

void TestNlp::chineseTokensAreCorrect()
{
    const QString text = QStringLiteral("线程同步依赖互斥锁保护共享数据，避免数据竞争。");
    const QList<domain::TextToken> tokens = m_tokenizer->tokenize(text);

    QStringList words;
    for (const domain::TextToken &token : tokens)
        words.append(token.text);

    QCOMPARE(words, QStringList({QStringLiteral("线程同步"), QStringLiteral("依赖"),
                                 QStringLiteral("互斥锁"), QStringLiteral("保护"),
                                 QStringLiteral("共享"), QStringLiteral("数据"),
                                 QStringLiteral("避免"), QStringLiteral("数据竞争")}));
}

void TestNlp::stopWordsAreFiltered()
{
    // 中文停用词
    const QList<domain::TextToken> chinese =
        m_tokenizer->tokenize(QStringLiteral("这个系统的是一个重要的组成部分"));
    bool sawStop = false;
    bool sawContent = false;
    for (const domain::TextToken &token : chinese)
    {
        if (token.text == QStringLiteral("的"))
        {
            QVERIFY(token.stopWord);
            sawStop = true;
        }
        if (token.text == QStringLiteral("系统"))
        {
            QVERIFY(!token.stopWord);
            sawContent = true;
        }
    }
    QVERIFY(sawStop);
    QVERIFY(sawContent);

    // 英文停用词
    const QList<domain::TextToken> english =
        m_tokenizer->tokenize(QStringLiteral("the data and the mutex"));
    QVERIFY(m_stopWords->isStopWord(QStringLiteral("the")));
    QVERIFY(m_stopWords->isStopWord(QStringLiteral("and")));
    QVERIFY(!m_stopWords->isStopWord(QStringLiteral("data")));
    QVERIFY(!m_stopWords->isStopWord(QStringLiteral("mutex")));
    QCOMPARE(english.size(), 5);
}

void TestNlp::languageDetectionWorks()
{
    QCOMPARE(infra::LanguageDetector::detect(QStringLiteral("这是中文内容")),
             domain::NlpLanguage::Chinese);
    QCOMPARE(infra::LanguageDetector::detect(QStringLiteral("this is english text")),
             domain::NlpLanguage::English);
    QCOMPARE(infra::LanguageDetector::detect(QStringLiteral("这是 mixed 内容")),
             domain::NlpLanguage::Mixed);
    QCOMPARE(infra::LanguageDetector::detect(QStringLiteral("123 !!!")),
             domain::NlpLanguage::Unknown);

    // CJK 扩展 B 在 UTF-16 中是代理对，必须按完整码点计数（不是两个"非汉字"）。
    const char32_t extB[] = {U'\U00020000'};
    const QString extBText = QString::fromUcs4(extB, 1);
    QCOMPARE(extBText.size(), 2);
    QCOMPARE(infra::LanguageDetector::cjkCount(extBText), 1);
    QCOMPARE(infra::LanguageDetector::detect(extBText), domain::NlpLanguage::Chinese);
}

void TestNlp::tokenOffsetsPointBackToSource()
{
    const QString text = QStringLiteral("线程同步依赖互斥锁保护共享数据");
    const QList<domain::TextToken> tokens = m_tokenizer->tokenize(text);
    QCOMPARE(tokens.size(), 6);
    for (const domain::TextToken &token : tokens)
    {
        QCOMPARE(text.mid(token.start, token.length), token.surface);
    }
}

void TestNlp::tokenizerKeepsSurrogatePairCharsAndOffsets()
{
    // FIX-04 F-25：U+20000（CJK 扩展 B）在 UTF-16 里是代理对。旧实现按单个
    // QChar 判断 CJK，代理对两个单元都不在 BMP 区间 → 整个字符被丢掉。
    const QString pair = QString::fromUcs4(U"\U00020000", 1);
    QCOMPARE(pair.size(), 2); // 确认 fixture 真的是代理对
    const QString text = QStringLiteral("互斥锁") + pair + QStringLiteral("保护共享数据");

    const QList<domain::TextToken> tokens = m_tokenizer->tokenize(text);
    QVERIFY(!tokens.isEmpty());

    bool sawPair = false;
    for (const domain::TextToken &token : tokens)
    {
        // 偏移必须能原样切回原文，不得错位、不得切开代理对。
        QCOMPARE(text.mid(token.start, token.length), token.surface);
        if (token.surface == pair)
        {
            sawPair = true;
            QCOMPARE(token.length, 2);   // UTF-16 单元数
            QCOMPARE(token.charCount, 1); // 字符数（码点）
            QCOMPARE(token.language, domain::NlpLanguage::Chinese);
        }
    }
    QVERIFY2(sawPair, "CJK extension B char must survive tokenization");
}

// ---------------------------------------------------------------- 术语打分
void TestNlp::tfidfRankingIsReproducible()
{
    const QList<domain::TermDocument> corpus = makeCorpus();
    domain::TermExtractionOptions options;
    options.minTermFrequency = 2;

    const domain::TermStatistics stats =
        infra::TermCorpusBuilder::build(corpus, options, m_stopWords.get());

    infra::TfidfTermExtractor extractor;
    const QList<domain::TermScore> first = extractor.extract(stats, options);
    const QList<domain::TermScore> second = extractor.extract(stats, options);

    QCOMPARE(first.size(), second.size());
    QVERIFY(!first.isEmpty());
    for (int i = 0; i < first.size(); ++i)
    {
        QCOMPARE(first.at(i).term, second.at(i).term);
        QCOMPARE(first.at(i).score, second.at(i).score);
    }
    QCOMPARE(first.at(0).score, 1.0); // 归一化后最高分为 1
}

void TestNlp::textRankRankingIsReproducible()
{
    const QList<domain::TermDocument> corpus = makeCorpus();
    domain::TermExtractionOptions options;
    options.minTermFrequency = 2;

    const domain::TermStatistics stats =
        infra::TermCorpusBuilder::build(corpus, options, m_stopWords.get());

    infra::TextRankTermExtractor extractor;
    const QList<domain::TermScore> first = extractor.extract(stats, options);
    const QList<domain::TermScore> second = extractor.extract(stats, options);

    QCOMPARE(first.size(), second.size());
    QVERIFY(!first.isEmpty());
    for (int i = 0; i < first.size(); ++i)
    {
        QCOMPARE(first.at(i).term, second.at(i).term);
        QCOMPARE(first.at(i).score, second.at(i).score);
    }
}

void TestNlp::hybridRankingIsReproducible()
{
    const QList<domain::TermDocument> corpus = makeCorpus();
    domain::TermExtractionOptions options;
    options.minTermFrequency = 2;
    options.maxTerms = 10;

    const domain::TermStatistics stats =
        infra::TermCorpusBuilder::build(corpus, options, m_stopWords.get());

    const QList<domain::TermScore> first = m_extractor->extract(stats, options);
    const QList<domain::TermScore> second = m_extractor->extract(stats, options);

    QCOMPARE(first.size(), second.size());
    QVERIFY(!first.isEmpty());
    QVERIFY(first.size() <= options.maxTerms);
    for (int i = 0; i < first.size(); ++i)
    {
        QCOMPARE(first.at(i).term, second.at(i).term);
        QCOMPARE(first.at(i).score, second.at(i).score);
        QCOMPARE(first.at(i).algorithm, QStringLiteral("hybrid-tfidf-textrank"));
    }

    // 语料里的核心概念必须进入候选（互斥锁 / mutex / 共享数据相关）
    const QStringList terms = topTerms(first, first.size());
    QVERIFY(terms.contains(QStringLiteral("互斥锁")));
    QVERIFY(terms.contains(QStringLiteral("mutex")));
    // 只出现一次的词按 minTermFrequency 被过滤
    QVERIFY(!terms.contains(QStringLiteral("线程")));
}

void TestNlp::hybridScoreIsNormalizedToUnitRange()
{
    // FIX-02 F-12：混合评分必须用两个子提取器的归一化分加权，
    // 最终 score 归一到 [0,1]（最高分 = 1），与 confidence 同口径。
    // 旧实现取原始分（TF-IDF 量级 1~10、TextRank PR 值量级 1e-4），
    // TextRank 项被淹没两个数量级，且 0.6×2.4≈1.44 被原样写进 knowledge_points.score。
    const QList<domain::TermDocument> corpus = makeCorpus();
    domain::TermExtractionOptions options;
    options.minTermFrequency = 2;

    const domain::TermStatistics stats =
        infra::TermCorpusBuilder::build(corpus, options, m_stopWords.get());
    const QList<domain::TermScore> scores = m_extractor->extract(stats, options);
    QVERIFY(!scores.isEmpty());

    double maxScore = 0.0;
    bool sawTextRank = false;
    for (const domain::TermScore &score : scores)
    {
        QVERIFY(score.score >= 0.0);
        QVERIFY(score.score <= 1.0);
        QVERIFY(score.tfidfNormalized >= 0.0 && score.tfidfNormalized <= 1.0);
        QVERIFY(score.textRankNormalized >= 0.0 && score.textRankNormalized <= 1.0);
        if (score.textRankNormalized > 0.0)
            sawTextRank = true;
        maxScore = qMax(maxScore, score.score);
    }
    QCOMPARE(maxScore, 1.0);             // 混合最高分归一为 1
    QCOMPARE(scores.first().score, 1.0); // 排序后首位即最高分
    QVERIFY(sawTextRank);                // TextRank 项确实参与了计算
    QCOMPARE(m_extractor->version(), QStringLiteral("2.0.0"));

    // 落库层：score / confidence 口径一致（都落在 [0,1]）
    const qint64 subjectId = newSubject(QStringLiteral("A07-NORMALIZE-%1").arg(++m_subjectSeq));
    QVERIFY(subjectId > 0);
    QVERIFY(insertCleanedResource(subjectId, QStringLiteral("互斥锁"),
                                   QStringLiteral("https://example.test/n"),
                                   {QStringLiteral("线程同步依赖互斥锁保护共享数据，避免数据竞争。"),
                                    QStringLiteral("互斥锁通过锁定机制保护共享数据，避免数据竞争。")})
            > 0);

    application::BuildKnowledgeCandidatesUseCase useCase(
        *m_tokenizer, *m_stopWords, *m_resourceRepo, *m_knowledgeRepo, *m_extractor);
    application::BuildKnowledgeCandidatesUseCase::Options buildOptions;
    buildOptions.extraction.minTermFrequency = 2;

    domain::CandidateBuildResult result;
    QVERIFY2(useCase.build(subjectId, buildOptions, domain::CancellationToken(), &result).isOk(),
             qPrintable(result.errors.join(QLatin1Char(';'))));
    QVERIFY(result.created > 0);

    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "SELECT COUNT(*), MAX(score), MAX(confidence) FROM knowledge_points "
        "WHERE subject_id=:s AND source_type='auto'"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    QVERIFY(q.exec() && q.next());
    QVERIFY(q.value(0).toInt() > 0);
    QVERIFY2(q.value(1).toDouble() <= 1.0, "score 必须归一到 [0,1]");
    QVERIFY(q.value(2).toDouble() <= 1.0);
}

void TestNlp::compoundDiscoveryFindsDomainTerm()
{
    // 「光量子纠缠」不在内置词典里，必须靠组合词发现兜住
    const QString domain = QStringLiteral("光量子纠缠");
    QList<domain::TermDocument> corpus;
    corpus.append(makeDocument(QStringLiteral("c1"),
                               QStringLiteral("实验观测到光量子纠缠现象，这是本节的核心结论。")));
    corpus.append(makeDocument(QStringLiteral("c2"),
                               QStringLiteral("第二段同样讨论光量子纠缠，并给出实验数据。")));
    corpus.append(makeDocument(QStringLiteral("c3"),
                               QStringLiteral("第三段再次提到光量子纠缠的意义与局限。")));

    domain::TermExtractionOptions options;
    options.minTermFrequency = 2;
    options.minCompoundCount = 2;
    options.minCompoundDocs = 2;

    const domain::TermStatistics stats =
        infra::TermCorpusBuilder::build(corpus, options, m_stopWords.get());

    QVERIFY(stats.termFrequency.contains(domain));
    QCOMPARE(stats.documentFrequency.value(domain), 3);

    // 该词必须带可定位的出现跨度
    int spanCount = 0;
    for (int docIndex = 0; docIndex < stats.documentSpans.size(); ++docIndex)
    {
        const QList<domain::TermSpan> &spans = stats.documentSpans.at(docIndex);
        const QString &source = corpus.at(docIndex).text;
        for (const domain::TermSpan &span : spans)
        {
            if (span.term != domain)
                continue;
            ++spanCount;
            QCOMPARE(source.mid(span.start, span.length), domain);
        }
    }
    QCOMPARE(spanCount, 3);
}

void TestNlp::phraseGarbageIsRejected()
{
    // 「互斥锁保护共享数据」全部由词典词拼成，属于普通短语，不应成为术语
    const QList<domain::TermDocument> corpus = makeCorpus();
    domain::TermExtractionOptions options;
    options.minTermFrequency = 2;

    const domain::TermStatistics stats =
        infra::TermCorpusBuilder::build(corpus, options, m_stopWords.get());

    QVERIFY(!stats.termFrequency.contains(QStringLiteral("互斥锁保护")));
    QVERIFY(!stats.termFrequency.contains(QStringLiteral("保护共享")));
    QVERIFY(!stats.termFrequency.contains(QStringLiteral("共享数据")));
}

// ---------------------------------------------------------------- 候选知识点落库

void TestNlp::candidatesArePersistedAsCandidateStatus()
{
    const qint64 subjectId = newSubject(QStringLiteral("A07-PERSIST-%1").arg(++m_subjectSeq));
    QVERIFY(subjectId > 0);
    QVERIFY(insertCleanedResource(subjectId, QStringLiteral("互斥锁"),
                                   QStringLiteral("https://example.test/a"),
                                   {QStringLiteral("线程同步依赖互斥锁保护共享数据，避免数据竞争。"),
                                    QStringLiteral("互斥锁通过锁定机制保护共享数据，避免数据竞争。")})
            > 0);
    QVERIFY(insertCleanedResource(subjectId, QStringLiteral("Mutex"),
                                   QStringLiteral("https://example.test/b"),
                                   {QStringLiteral("Mutex protects shared data by locking the critical section."),
                                    QStringLiteral("The mutex protects the shared data inside the critical section.")})
            > 0);

    application::BuildKnowledgeCandidatesUseCase useCase(
        *m_tokenizer, *m_stopWords, *m_resourceRepo, *m_knowledgeRepo, *m_extractor);
    application::BuildKnowledgeCandidatesUseCase::Options options;
    options.extraction.minTermFrequency = 2;

    domain::CandidateBuildResult result;
    QVERIFY2(useCase.build(subjectId, options, domain::CancellationToken(), &result).isOk(),
             qPrintable(result.errors.join(QLatin1Char(';'))));
    QVERIFY(result.created > 0);
    QCOMPARE(result.failed, 0);

    // 所有自动候选必须是 candidate 状态、auto 来源，不得冒充已确认知识
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM knowledge_points WHERE subject_id=:s AND review_status<>'candidate'"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    QVERIFY(q.exec() && q.next());
    QCOMPARE(q.value(0).toInt(), 0);

    q.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM knowledge_points WHERE subject_id=:s AND source_type='auto' "
        "AND algorithm<>'' AND algorithm_version<>'' AND score>0"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    QVERIFY(q.exec() && q.next());
    QVERIFY(q.value(0).toInt() > 0);
}

void TestNlp::everyCandidateHasTraceableEvidence()
{
    const qint64 subjectId = newSubject(QStringLiteral("A07-EVIDENCE-%1").arg(++m_subjectSeq));
    insertCleanedResource(subjectId, QStringLiteral("互斥锁"),
                           QStringLiteral("https://example.test/ev"),
                           {QStringLiteral("线程同步依赖互斥锁保护共享数据，避免数据竞争。"),
                            QStringLiteral("互斥锁通过锁定机制保护共享数据，避免数据竞争。")});

    application::BuildKnowledgeCandidatesUseCase useCase(
        *m_tokenizer, *m_stopWords, *m_resourceRepo, *m_knowledgeRepo, *m_extractor);
    application::BuildKnowledgeCandidatesUseCase::Options options;
    options.extraction.minTermFrequency = 2;

    domain::CandidateBuildResult result;
    QVERIFY(useCase.build(subjectId, options, domain::CancellationToken(), &result).isOk());
    QVERIFY(result.created > 0);

    QList<domain::KnowledgeCandidate> candidates;
    QVERIFY(m_knowledgeRepo->listCandidates(subjectId, &candidates).isOk());
    QVERIFY(!candidates.isEmpty());

    int evidenceCount = 0;
    for (const domain::KnowledgeCandidate &candidate : candidates)
    {
        QVERIFY(!candidate.evidence.isEmpty());
        QVERIFY(!candidate.algorithm.isEmpty());
        QVERIFY(!candidate.algorithmVersion.isEmpty());
        for (const domain::CandidateEvidence &evidence : candidate.evidence)
        {
            QVERIFY(evidence.resourceId > 0);
            QVERIFY(evidence.evidenceStart >= 0);
            QVERIFY(evidence.evidenceEnd > evidence.evidenceStart);
            QCOMPARE(evidence.evidenceText,
                     candidate.name);

            // 证据偏移必须能在原文（片段或资料标题）里对上
            QString sourceText;
            if (evidence.segmentId > 0)
            {
                QSqlQuery q(m_db->connection());
                q.prepare(QStringLiteral(
                    "SELECT content FROM resource_segments WHERE id=:s"));
                q.bindValue(QStringLiteral(":s"), evidence.segmentId);
                QVERIFY(q.exec() && q.next());
                sourceText = q.value(0).toString();
            }
            else
            {
                QSqlQuery q(m_db->connection());
                q.prepare(QStringLiteral("SELECT title FROM resources WHERE id=:r"));
                q.bindValue(QStringLiteral(":r"), evidence.resourceId);
                QVERIFY(q.exec() && q.next());
                sourceText = q.value(0).toString();
            }
            QCOMPARE(sourceText.mid(evidence.evidenceStart,
                                    evidence.evidenceEnd - evidence.evidenceStart),
                     evidence.evidenceText);
            ++evidenceCount;
        }
    }
    QVERIFY(evidenceCount > 0);
}

void TestNlp::confirmedKnowledgeIsNotOverwritten()
{
    const qint64 subjectId = newSubject(QStringLiteral("A07-PROTECT-%1").arg(++m_subjectSeq));
    insertCleanedResource(subjectId, QStringLiteral("互斥锁"),
                           QStringLiteral("https://example.test/prot"),
                           {QStringLiteral("线程同步依赖互斥锁保护共享数据，避免数据竞争。"),
                            QStringLiteral("互斥锁通过锁定机制保护共享数据，避免数据竞争。")});

    // 用户已确认同名知识点
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points (subject_id,parent_id,name,description,content,difficulty,"
        "estimated_minutes,importance,review_status,keywords,algorithm,algorithm_version,score,"
        "confidence,source_type,created_at,updated_at) "
        "VALUES (:s,NULL,'互斥锁','用户手工确认的说明','用户内容',3,30,3,'confirmed','','','',0,0,"
        "'user',:ts,:ts)"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":ts"), infra::Database::nowIsoUtc());
    QVERIFY(q.exec());

    application::BuildKnowledgeCandidatesUseCase useCase(
        *m_tokenizer, *m_stopWords, *m_resourceRepo, *m_knowledgeRepo, *m_extractor);
    application::BuildKnowledgeCandidatesUseCase::Options options;
    options.extraction.minTermFrequency = 2;

    domain::CandidateBuildResult result;
    QVERIFY(useCase.build(subjectId, options, domain::CancellationToken(), &result).isOk());
    QVERIFY(result.skipped > 0); // 命中用户结果 → 跳过，不覆盖

    QSqlQuery check(m_db->connection());
    check.prepare(QStringLiteral(
        "SELECT review_status,description,source_type FROM knowledge_points "
        "WHERE subject_id=:s AND name='互斥锁'"));
    check.bindValue(QStringLiteral(":s"), subjectId);
    QVERIFY(check.exec() && check.next());
    QCOMPARE(check.value(0).toString(), QStringLiteral("confirmed"));
    QCOMPARE(check.value(1).toString(), QStringLiteral("用户手工确认的说明"));
    QCOMPARE(check.value(2).toString(), QStringLiteral("user"));
}

void TestNlp::rerunIsIdempotent()
{
    const qint64 subjectId = newSubject(QStringLiteral("A07-IDEMPOTENT-%1").arg(++m_subjectSeq));
    insertCleanedResource(subjectId, QStringLiteral("互斥锁"),
                           QStringLiteral("https://example.test/idem"),
                           {QStringLiteral("线程同步依赖互斥锁保护共享数据，避免数据竞争。"),
                            QStringLiteral("互斥锁通过锁定机制保护共享数据，避免数据竞争。")});

    application::BuildKnowledgeCandidatesUseCase useCase(
        *m_tokenizer, *m_stopWords, *m_resourceRepo, *m_knowledgeRepo, *m_extractor);
    application::BuildKnowledgeCandidatesUseCase::Options options;
    options.extraction.minTermFrequency = 2;

    domain::CandidateBuildResult first;
    QVERIFY(useCase.build(subjectId, options, domain::CancellationToken(), &first).isOk());
    QVERIFY(first.created > 0);

    int countAfterFirst = 0;
    QVERIFY(m_knowledgeRepo->countBySubject(subjectId, &countAfterFirst).isOk());

    domain::CandidateBuildResult second;
    QVERIFY(useCase.build(subjectId, options, domain::CancellationToken(), &second).isOk());
    QCOMPARE(second.created, 0);      // 第二次不应新建
    QVERIFY(second.updated > 0);      // 应更新既有自动候选

    int countAfterSecond = 0;
    QVERIFY(m_knowledgeRepo->countBySubject(subjectId, &countAfterSecond).isOk());
    QCOMPARE(countAfterFirst, countAfterSecond);
}

void TestNlp::emptyCorpusProducesNoCandidates()
{
    const qint64 subjectId = newSubject(QStringLiteral("A07-EMPTY-%1").arg(++m_subjectSeq));
    // 只有 raw 资料：未清洗的资料不参与术语抽取
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO resources (subject_id,title,url,source_name,author,published_at,fetched_at,"
        "content,content_hash,language,status,error_message,created_at,updated_at) "
        "VALUES (:s,'未清洗','https://example.test/raw','fixture','','',:ts,'<p>原始内容</p>',"
        "'h1','zh','raw','',:ts,:ts)"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":ts"), infra::Database::nowIsoUtc());
    QVERIFY(q.exec());

    application::BuildKnowledgeCandidatesUseCase useCase(
        *m_tokenizer, *m_stopWords, *m_resourceRepo, *m_knowledgeRepo, *m_extractor);
    domain::CandidateBuildResult result;
    QVERIFY(useCase.build(subjectId, application::BuildKnowledgeCandidatesUseCase::Options(),
                          domain::CancellationToken(), &result).isOk());
    QCOMPARE(result.created, 0);
    QCOMPARE(result.failed, 0);

    int count = 0;
    QVERIFY(m_knowledgeRepo->countBySubject(subjectId, &count).isOk());
    QCOMPARE(count, 0);
}

void TestNlp::cancelledRunProducesNothing()
{
    const qint64 subjectId = newSubject(QStringLiteral("A07-CANCEL-%1").arg(++m_subjectSeq));
    insertCleanedResource(subjectId, QStringLiteral("互斥锁"),
                           QStringLiteral("https://example.test/cancel"),
                           {QStringLiteral("线程同步依赖互斥锁保护共享数据，避免数据竞争。")});

    domain::CancellationToken token;
    token.cancel();

    application::BuildKnowledgeCandidatesUseCase useCase(
        *m_tokenizer, *m_stopWords, *m_resourceRepo, *m_knowledgeRepo, *m_extractor);
    domain::CandidateBuildResult result;
    const domain::AppError error = useCase.build(
        subjectId, application::BuildKnowledgeCandidatesUseCase::Options(), token, &result);
    QCOMPARE(error.code(), domain::ErrorCode::UserCancelled);

    int count = 0;
    QVERIFY(m_knowledgeRepo->countBySubject(subjectId, &count).isOk());
    QCOMPARE(count, 0);
}

void TestNlp::candidatesSurviveRestart()
{
    const qint64 subjectId = newSubject(QStringLiteral("A07-RESTART-%1").arg(++m_subjectSeq));
    insertCleanedResource(subjectId, QStringLiteral("互斥锁"),
                           QStringLiteral("https://example.test/restart"),
                           {QStringLiteral("线程同步依赖互斥锁保护共享数据，避免数据竞争。"),
                            QStringLiteral("互斥锁通过锁定机制保护共享数据，避免数据竞争。")});

    application::BuildKnowledgeCandidatesUseCase useCase(
        *m_tokenizer, *m_stopWords, *m_resourceRepo, *m_knowledgeRepo, *m_extractor);
    application::BuildKnowledgeCandidatesUseCase::Options options;
    options.extraction.minTermFrequency = 2;

    domain::CandidateBuildResult result;
    QVERIFY(useCase.build(subjectId, options, domain::CancellationToken(), &result).isOk());
    QVERIFY(result.created > 0);

    const QString path = m_dir.path() + QStringLiteral("/nlp-test.db");
    m_db->close();
    m_db = std::make_unique<infra::Database>();
    QVERIFY(m_db->open(path).isOk());
    m_resourceRepo = std::make_unique<infra::ResourceRepository>(*m_db);
    m_knowledgeRepo = std::make_unique<infra::KnowledgeRepository>(*m_db);

    int count = 0;
    QVERIFY(m_knowledgeRepo->countBySubject(subjectId, &count).isOk());
    QVERIFY(count > 0);

    QList<domain::KnowledgeCandidate> candidates;
    QVERIFY(m_knowledgeRepo->listCandidates(subjectId, &candidates).isOk());
    QVERIFY(!candidates.isEmpty());
    for (const domain::KnowledgeCandidate &candidate : candidates)
        QVERIFY(!candidate.evidence.isEmpty());
}

void TestNlp::sparseEvidenceYieldsLowConfidence()
{
    // 只有一篇文档、一个术语 → 样本不足，置信度必须显著偏低（不得显示虚假高精度）
    const qint64 subjectId = newSubject(QStringLiteral("A07-SPARSE-%1").arg(++m_subjectSeq));
    insertCleanedResource(subjectId, QStringLiteral("孤例"),
                           QStringLiteral("https://example.test/sparse"),
                           {QStringLiteral("唯一一次出现的罕见术语样本。")});

    application::BuildKnowledgeCandidatesUseCase useCase(
        *m_tokenizer, *m_stopWords, *m_resourceRepo, *m_knowledgeRepo, *m_extractor);
    application::BuildKnowledgeCandidatesUseCase::Options options;
    options.extraction.minTermFrequency = 1;
    options.extraction.minCompoundCount = 1;
    options.extraction.minCompoundDocs = 1;

    domain::CandidateBuildResult result;
    QVERIFY(useCase.build(subjectId, options, domain::CancellationToken(), &result).isOk());

    QList<domain::KnowledgeCandidate> candidates;
    QVERIFY(m_knowledgeRepo->listCandidates(subjectId, &candidates).isOk());
    QVERIFY(!candidates.isEmpty());
    for (const domain::KnowledgeCandidate &candidate : candidates)
    {
        QVERIFY(candidate.confidence < 0.5); // 证据不足 → 低置信
    }
}

void TestNlp::largeCorpusBuildsRepeatablyWithinBound()
{
    // FIX-05 F-32/F-34/F-35：
    //  - 术语构建改两趟扫描（不再全量留 CompoundWindow）、
    //  - 关键词共现改用倒排索引、
    //  - TextRank 预计算 outSum 与入边邻接表。
    // 这里用 200 篇 × 60 词的固定语料做可重复的规模回归：同一输入两次结果必须
    // 完全一致，且耗时留出宽松上限——平方级实现会明显超出，而小样本用例仍会全绿。
    const auto word = [](int index) {
        QString suffix;
        int value = index;
        for (int k = 0; k < 4; ++k)
        {
            suffix.prepend(QChar(QLatin1Char('a' + (value % 26))));
            value /= 26;
        }
        return QStringLiteral("t") + suffix;
    };

    QStringList vocabulary;
    vocabulary.reserve(300);
    for (int i = 0; i < 300; ++i)
        vocabulary.append(word(i));

    QList<domain::TermDocument> corpus;
    for (int d = 0; d < 200; ++d)
    {
        domain::TermDocument document;
        document.id = QStringLiteral("doc%1").arg(d);
        QStringList parts;
        for (int t = 0; t < 60; ++t)
            parts.append(vocabulary.at((d * 7 + t * 11) % vocabulary.size()));
        document.text = parts.join(QLatin1Char(' '));
        document.tokens = m_tokenizer->tokenize(document.text);
        corpus.append(document);
    }

    domain::TermExtractionOptions options;
    options.minTermFrequency = 5;
    options.minCompoundDocs = 2;

    QElapsedTimer timer;
    timer.start();
    const domain::TermStatistics first =
        infra::TermCorpusBuilder::build(corpus, options, m_stopWords.get());
    const qint64 buildMs = timer.elapsed();

    const domain::TermStatistics second =
        infra::TermCorpusBuilder::build(corpus, options, m_stopWords.get());

    QCOMPARE(first.documentCount, 200);
    QVERIFY(!first.termFrequency.isEmpty());
    QVERIFY(first.termFrequency == second.termFrequency);
    QVERIFY(first.documentFrequency == second.documentFrequency);
    QCOMPARE(first.documentSpans.size(), 200);
    QVERIFY2(buildMs < 5000,
             qPrintable(QStringLiteral("corpus build took %1 ms").arg(buildMs)));

    infra::TextRankTermExtractor ranker;
    QElapsedTimer rankTimer;
    rankTimer.start();
    const QList<domain::TermScore> rankedFirst = ranker.extract(first, options);
    const qint64 rankMs = rankTimer.elapsed();
    const QList<domain::TermScore> rankedSecond = ranker.extract(first, options);

    QVERIFY(!rankedFirst.isEmpty());
    QCOMPARE(rankedSecond.size(), rankedFirst.size());
    for (int i = 0; i < rankedFirst.size(); ++i)
        QCOMPARE(rankedSecond.at(i).term, rankedFirst.at(i).term);
    QVERIFY2(rankMs < 5000,
             qPrintable(QStringLiteral("textrank took %1 ms").arg(rankMs)));
}

QTEST_MAIN(TestNlp)
#include "test_nlp.moc"
