#pragma once

#include <QList>

#include "Domain/Evaluation.h"
#include "Domain/Nlp.h"
#include "Infrastructure/EvaluationMetrics.h"
#include "Infrastructure/HybridTermExtractor.h"
#include "Infrastructure/RuleTokenizer.h"
#include "Infrastructure/StopWordList.h"
#include "Infrastructure/TermCorpusBuilder.h"

namespace kftest
{

using namespace kf;

/**
 * @brief B00 固定评估样本 b00-terms-v1 的唯一副本（测试可执行间共享）。
 *
 * 样本与基线口径见 docs/B00_DATA_ALGORITHM_EVALUATION.md §3/§4。
 * 修改样本必须同步更新该文档与基线数字。
 */
inline QList<domain::EvaluationLabel> b00Labels()
{
    const struct Raw
    {
        const char *id;
        const char *text;
        QStringList labels;
    } raw[] = {
        {"d1", "线程同步依赖互斥锁保护共享数据，避免数据竞争。",
         {QStringLiteral("互斥锁"), QStringLiteral("数据竞争"), QStringLiteral("共享数据")}},
        {"d2", "互斥锁通过锁定机制保护共享数据，避免数据竞争。",
         {QStringLiteral("互斥锁"), QStringLiteral("数据竞争"), QStringLiteral("锁定机制")}},
        {"d3", "Mutex protects shared data by locking the critical section.",
         {QStringLiteral("Mutex"), QStringLiteral("critical section")}},
        {"d4", "The mutex protects the shared data inside the critical section.",
         {QStringLiteral("mutex"), QStringLiteral("critical section")}},
        {"d5", "复习引擎根据评分更新复习间隔与难度因子。",
         {QStringLiteral("复习引擎"), QStringLiteral("复习间隔"), QStringLiteral("难度因子")}},
        {"d6", "这是一个噪声页面，包含广告和导航，没有知识点。", {}},
    };

    QList<domain::EvaluationLabel> labels;
    for (const Raw &item : raw)
    {
        const QString text = QString::fromUtf8(item.text);
        for (const QString &term : item.labels)
        {
            domain::EvaluationLabel label;
            label.docId = QString::fromUtf8(item.id);
            label.term = term;
            label.start = text.indexOf(term, Qt::CaseInsensitive);
            label.length = term.size();
            label.isKnowledgePoint = true;
            labels.append(label);
        }
    }
    return labels;
}

inline QList<domain::EvaluationDocument> b00Documents()
{
    QList<domain::EvaluationDocument> documents;
    const struct Raw
    {
        const char *id;
        const char *text;
    } raw[] = {
        {"d1", "线程同步依赖互斥锁保护共享数据，避免数据竞争。"},
        {"d2", "互斥锁通过锁定机制保护共享数据，避免数据竞争。"},
        {"d3", "Mutex protects shared data by locking the critical section."},
        {"d4", "The mutex protects the shared data inside the critical section."},
        {"d5", "复习引擎根据评分更新复习间隔与难度因子。"},
        {"d6", "这是一个噪声页面，包含广告和导航，没有知识点。"},
    };
    const QList<domain::EvaluationLabel> labels = b00Labels();
    for (const Raw &item : raw)
    {
        domain::EvaluationDocument document;
        document.id = QString::fromUtf8(item.id);
        document.text = QString::fromUtf8(item.text);
        for (const domain::EvaluationLabel &label : labels)
            if (label.docId == document.id)
                document.labels.append(label);
        documents.append(document);
    }
    return documents;
}

inline QList<domain::TermDocument> b00TermDocuments()
{
    QList<domain::TermDocument> out;
    kf::infra::StopWordList stopWords;
    kf::infra::RuleTokenizer tokenizer(stopWords);
    for (const domain::EvaluationDocument &document : b00Documents())
    {
        domain::TermDocument termDocument;
        termDocument.id = document.id;
        termDocument.text = document.text;
        termDocument.tokens = tokenizer.tokenize(document.text);
        out.append(termDocument);
    }
    return out;
}

inline QList<domain::TermScore> b00Predictions()
{
    kf::infra::StopWordList stopWords;
    domain::TermExtractionOptions options;
    options.minTermFrequency = 2;
    options.minCompoundDocs = 2;
    const domain::TermStatistics statistics =
        kf::infra::TermCorpusBuilder::build(b00TermDocuments(), options, &stopWords);
    kf::infra::HybridTermExtractor extractor;
    return extractor.extract(statistics, options);
}

inline domain::EvaluationConfusion b00BaselineMetrics()
{
    kf::infra::StopWordList stopWords;
    domain::TermExtractionOptions options;
    options.minTermFrequency = 2;
    options.minCompoundDocs = 2;
    const QList<domain::TermDocument> documents = b00TermDocuments();
    const domain::TermStatistics statistics =
        kf::infra::TermCorpusBuilder::build(documents, options, &stopWords);
    const QList<domain::TermScore> predicted = b00Predictions();
    return kf::infra::EvaluationMetrics::evaluateTerms(documents, statistics, predicted,
                                                       b00Labels());
}

} // namespace kftest
