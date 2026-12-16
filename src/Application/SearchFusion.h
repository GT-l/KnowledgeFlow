#pragma once

#include <QList>
#include <QString>

#include "Domain/Acquisition.h"
#include "Domain/AppError.h"
#include "Domain/Discovery.h"

namespace kf
{
namespace application
{

/**
 * @brief E11-D 搜索结果融合器（纯同步、无网络、无数据库，可离线复现）。
 *
 * 职责：
 *  - URL 规范化：scheme/host 小写、去默认端口、去 fragment、去 tracking 参数、
 *    去尾斜杠、剩余查询参数按键值排序；
 *  - 标题归一化：复用 `TermNormalizer`（全角折叠/小写/去标点/保留技术符号），
 *    可选启用别名表（互斥锁 ↔ mutex）做同义词归并；
 *  - 内容哈希：SHA-256（换行统一、空白折叠、trim；空文本返回空）；
 *  - 判重顺序：归一 URL → 内容哈希 → 归一标题（同义/同形）→ 文本相似度
 *    （复用 `TextSimilarity`，标题与摘要/正文均按阈值比较）；
 *  - 多来源证据合并：同一组的证据全部保留在 `FusedResult::evidences`，
 *    组可信度取最大值、代表来源类型取最高可信度证据；
 *  - 与 `existingResults`（已落库结果）判重：命中只标记 duplicate_* 并回填
 *    `dedupGroupKey`，不新建组（跨轮次幂等）。
 *
 * 输出约定：
 *  - `FusionOutcome::records` 与输入一一对应，重复项 `collectionStatus` 为
 *    duplicate_url / duplicate_hash / duplicate_similar，非法/非 http(s) URL 为 skipped；
 *  - `FusionOutcome::groups` 只包含本次新建的唯一组（`duplicateOfExisting=false`），
 *    `dedupGroupKey = "url:" + 归一 URL`；
 *  - 统计满足 `uniqueCount + duplicateUrlCount + duplicateHashCount +
 *    duplicateSimilarCount + skippedCount == inputCount`。
 *
 * 已知限制：文本相似归并是阈值启发式（默认 0.82，保守高于 B01 建议阈值 0.72），
 * 可能把主题相近但不同的页面合并为证据；可通过 FusionOptions 关闭相似归并。
 * 不访问网络、不抓取页面；不替代 E11-E 的候选知识点提取。
 */
class SearchFusion
{
public:
    static QString algorithmVersion();

    /// 规范化 URL；非法 / 非 http(s) / 空 host 返回空串。
    static QString normalizeUrl(const QString &rawUrl);

    /// 标题归一化；aliasesEnabled=true 时应用术语别名表（同义词归并）。
    static QString normalizeTitle(const QString &title, bool aliasesEnabled = false);

    /// 内容哈希：换行统一、空白折叠、trim 后取 SHA-256 十六进制；空文本返回空串。
    static QString contentHash(const QString &content);

    /// 将多来源搜索结果条目转换为融合输入（保留来源追溯字段）。
    static domain::FusionInput makeInput(const domain::SearchResultItem &item,
                                         qint64 taskId, qint64 nodeId, qint64 queryId,
                                         const QString &language = QString(),
                                         const QString &queryKeyword = QString(),
                                         const QString &dimension = QString());

    /// 默认参数的便捷重载。
    static domain::AppError fuse(const QList<domain::FusionInput> &inputs,
                                 domain::FusionOutcome *out);

    static domain::AppError fuse(const QList<domain::FusionInput> &inputs,
                                 const QList<domain::DiscoveryResultRecord> &existingResults,
                                 const domain::FusionOptions &options,
                                 domain::FusionOutcome *out);

private:
    SearchFusion() = delete;
};

} // namespace application
} // namespace kf
