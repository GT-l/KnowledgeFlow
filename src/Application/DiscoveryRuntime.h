#pragma once

#include "Application/KnowledgeDiscoveryEngine.h"
#include "Application/ProviderRegistry.h"
#include "Domain/Acquisition.h"

namespace kf
{
namespace application
{

/**
 * @brief E11-J：把已注册搜索来源与 HttpFetcher 装配成发现引擎的网络回调。
 *
 * - 搜索：按显式 providerIds（空则全部支持关键词搜索的来源，并按 language 过滤）逐个调用
 *   ISearchProvider::search；单源失败不影响其他来源；返回结果补齐来源追溯字段（providerId/
 *   sourceName/sourceType/credibility）。
 * - 抓取：复用 A05 HttpFetcher（超时/重试/大小上限/明确失败），返回清洗前正文文本。
 * - 不读取任何 API Key；不访问网络直到引擎实际调用回调。
 */
DiscoverySourceCallbacks makeDiscoverySourceCallbacks(const ProviderRegistry &registry,
                                                      const QStringList &providerIds = {},
                                                      const domain::HttpFetchOptions &http = {});

} // namespace application
} // namespace kf
