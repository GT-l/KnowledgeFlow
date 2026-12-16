#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <memory>

#include "Application/ProviderRegistry.h"
#include "Domain/Acquisition.h"
#include "Domain/AppError.h"
#include "Domain/CancellationToken.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/HybridTermExtractor.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/ResourceRepository.h"
#include "Infrastructure/RuleTokenizer.h"
#include "Infrastructure/StopWordList.h"

namespace kf
{
namespace application
{

/**
 * @brief E04 联网获取知识链路：搜索 → 抓取所选 → 清洗解析 → 候选知识点。
 *
 * 口径：
 *  - 只访问可插拔搜索来源（默认中文 Wikipedia 公开 API；无需 API Key、无服务端）；
 *  - 抓取复用 A05 的 CollectResourcesUseCase（URL/内容哈希去重、限流、重试、失败落库），
 *    不另写一套网络/落库逻辑；
 *  - 解析复用 A06 ParseResourcesUseCase（HTML 用 HtmlContentParser、纯文本用
 *    PlainTextParser），不把空正文/失败伪装成清洗成功；
 *  - 候选复用 A07 BuildKnowledgeCandidatesUseCase，产物一律 review_status='candidate'、
 *    source_type='auto'，必须由用户在「知识体系」页人工确认；
 *  - 归档主题只读：搜索与采集都由 SubjectGuard 拒绝；
 *  - 本层同步执行（v1 界面在主线程调用），取消通过 CancellationToken 传递。
 */
class AcquisitionService
{
public:
    struct Result
    {
        int selected = 0;          ///< 调用方选中的搜索结果数
        int saved = 0;             ///< 实际落库的新资料数
        int skipped = 0;           ///< URL 或内容哈希重复而跳过的条数
        int failed = 0;            ///< 抓取/落库失败并已记录原因的条数
        QList<qint64> resourceIds; ///< 本次新落库的资料 id
        int parsed = 0;            ///< A06 清洗成功数
        int parseSkipped = 0;      ///< A06 跳过数（重复正文等）
        int parseFailed = 0;       ///< A06 失败数（原因已落库）
        int candidatesCreated = 0; ///< A07 新建候选数
        int candidatesUpdated = 0; ///< A07 更新已有自动候选数
        int candidatesSkipped = 0; ///< A07 跳过数（命中用户已确认/已合并等）
        int candidatesFailed = 0;  ///< A07 失败数
        QStringList errors;        ///< 逐条失败原因（抓取/解析/候选）
    };

    /// E11-C：多来源搜索中单个来源的结果（成功或失败原因，单源失败不影响其他来源）。
    struct ProviderOutcome
    {
        QString providerId;
        QString displayName;
        domain::AppError error;
        int resultCount = 0;
    };

    /// E11-C：多来源搜索结果汇总（各来源结果按注册/传入顺序拼接；不做跨来源去重，去重归 E11-D）。
    struct MultiSearchResult
    {
        QList<domain::SearchResultItem> items;
        QList<ProviderOutcome> outcomes;
        int successProviders = 0;
        int failedProviders = 0;
    };

    /**
     * @param endpoint     搜索 API 地址（空则默认中文维基百科）
     * @param wikiBaseUrl  条目 URL 基址（空则默认中文维基百科）
     * @param options      采集选项（超时/重试/大小上限；测试注入本地 fixture）
     */
    explicit AcquisitionService(
        infra::Database &db,
        const QString &endpoint = QString(),
        const QString &wikiBaseUrl = QString(),
        domain::AcquisitionOptions options = {});

    /// E11-C：注入注册表来源集合（保留旧构造兼容）；defaultProviderId 默认 "wikipedia"。
    AcquisitionService(infra::Database &db,
                       const ProviderRegistry &registry,
                       const QString &defaultProviderId = QStringLiteral("wikipedia"),
                       domain::AcquisitionOptions options = {});

    /// E08：按输入的简单关键词生成更详细的关键词候选（只建议，不落库）。
    /// 调用方须让用户勾选确认后，才把确认的词用于 search()。
    domain::AppError suggestKeywords(qint64 subjectId, const QString &keyword,
                                     int maxSuggestions,
                                     QList<domain::KeywordSuggestion> *out);

    /// 搜索预览：只查询来源并返回结果，不落库、不改数据。
    domain::AppError search(qint64 subjectId, const QString &keyword, int maxResults,
                            QList<domain::SearchResultItem> *out);

    /// 抓取所选条目 → 清洗解析 → 提取候选知识点（候选需人工确认）。
    domain::AppError collectSelected(qint64 subjectId,
                                     const QList<domain::SearchResultItem> &items,
                                     domain::CancellationToken token,
                                     Result *out);

    /// E10：按关键词命中的维基条目结构展开知识点候选（章节大纲 + 相关条目链接）。
    /// 只读来源结构、不落库；调用方须让用户勾选确认后才抓取。
    domain::AppError expandKnowledgePoints(qint64 subjectId, const QString &keyword,
                                           domain::KnowledgeExpansion *out);

    /// E11-C：多来源搜索——对注册表中支持关键词搜索的来源（或显式 providerIds）逐个执行，
    /// 单源失败/超时/限流只记录在 outcomes，不影响其他来源；items 保留来源追溯字段。
    /// language 非空时自动选择只匹配声明支持该语言或未声明语言的来源；显式 providerIds 不做语言过滤。
    /// 返回 ok 表示至少一个来源成功（Failed 来源记录在 outcomes）；全部失败返回首个错误。
    domain::AppError searchMulti(qint64 subjectId, const QString &keyword,
                                 const QString &language, int maxResultsPerProvider,
                                 const QStringList &providerIds,
                                 domain::CancellationToken token, MultiSearchResult *out);

    /// E11-C：只读访问已注册来源（供上层展示来源/能力，不触发网络）。
    const ProviderRegistry &providerRegistry() const { return m_registry; }

    /// E10：按展开结果里用户勾选的知识点抓取（根条目 + 所选相关条目）→ 清洗解析 →
    /// 生成父子结构的候选知识点树（根条目 → 章节 / 相关条目），证据回指条目与页面片段。
    /// 与 collectSelected 的差别：走「条目结构候选」，不跑扁平词频候选，避免污染知识树。
    domain::AppError collectExpanded(qint64 subjectId,
                                     const domain::KnowledgeExpansion &expansion,
                                     const QStringList &selectedTitles,
                                     domain::CancellationToken token,
                                     Result *out);

private:
    const domain::ISearchProvider *defaultProvider() const;

    infra::Database &m_db;
    domain::AcquisitionOptions m_options;
    ProviderRegistry m_registry;
    QString m_defaultProviderId;
    infra::ResourceRepository m_resources;
    infra::KnowledgeRepository m_knowledge;
    infra::StopWordList m_stopWords;
    infra::RuleTokenizer m_tokenizer;
    infra::HybridTermExtractor m_extractor;
};

} // namespace application
} // namespace kf
