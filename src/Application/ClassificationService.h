#pragma once

#include <QList>

#include "Application/KnowledgeService.h"
#include "Domain/AppError.h"
#include "Domain/Classification.h"
#include "Infrastructure/ClassificationRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeClusterer.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/KnowledgeVectorizer.h"
#include "Infrastructure/RuleTokenizer.h"
#include "Infrastructure/StopWordList.h"

namespace kf
{
namespace application
{

/**
 * @brief B02 知识点自动分类与聚类编排。
 *
 * 产品纪律（PRD §3「不承诺」+ §6）：
 *  - 聚类只产出**类别建议**：把知识点挂到同簇代表节点之下，不自动创建类别节点，
 *    也不承诺「自动得到正确学科目录」；
 *  - 用户手工归类过的知识点（source_type='user' 且有父节点）不参与自动分类；
 *  - 已 confirmed / rejected 的建议受保护，重跑不覆盖（Repository 侧保证）；
 *  - 小样本、无有效文本特征、混合语言必须给出明确的降级说明，不静默返回空。
 */
class ClassificationService
{
public:
    explicit ClassificationService(infra::Database &db);

    /// 重新聚类并落库；返回当前所有 suggested 建议（含此前未被审核的）。
    /// newCount 返回本次新插入的条数（已存在的 suggested 只更新不计数）。
    domain::AppError detect(qint64 subjectId, const domain::ClassificationOptions &options,
                            domain::ClassificationResult *out, int *newCount = nullptr);

    /// statusFilter < 0 表示全部状态。
    domain::AppError list(qint64 subjectId, int statusFilter,
                          QList<domain::ClassificationSuggestion> *out);
    domain::AppError reject(qint64 suggestionId);
    /// 用户确认：把知识点挂到建议的父节点下，并把建议标记 confirmed（同一事务）。
    domain::AppError accept(qint64 suggestionId);

private:
    infra::Database &m_db;                 ///< accept 统一事务的连接来源
    infra::StopWordList m_stopWords;
    infra::RuleTokenizer m_tokenizer;      ///< 必须晚于 m_stopWords 构造
    infra::KnowledgeVectorizer m_vectorizer;
    infra::KnowledgeClusterer m_clusterer;
    infra::KnowledgeRepository m_knowledge;
    infra::ClassificationRepository m_repo;
    KnowledgeService m_knowledgeService;
};

} // namespace kf
} // namespace application
