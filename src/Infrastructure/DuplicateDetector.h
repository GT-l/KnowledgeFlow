#pragma once

#include <QList>

#include "Domain/Dedup.h"
#include "Domain/Knowledge.h"

namespace kf
{
namespace infra
{

/**
 * @brief B01 重复候选检测（纯函数，不访问数据库）。
 *
 * 输入：同一主题的知识点列表 + DedupOptions。
 * 输出：按分数降序的 DuplicateCandidate 列表（status=suggested）。
 * 前置条件：已合并/已归档节点不参与；跨主题节点由调用方或本函数过滤。
 * 参数：suggestThreshold / aliasesEnabled / maxCandidatesPerSource / maxCandidates。
 * 复杂度：O(n² · L)，n 为知识点数，L 为文本长度；大主题应分批处理。
 * 失败与低置信度：低于阈值的候选直接丢弃；结果只是「可能重复」，必须人工确认。
 * 算法版本：b01-dedup-v2（FIX-02 F-07：相似度改用 b01-sim-v2，候选分数口径随之升级）。
 */
class DuplicateDetector
{
public:
    static QString version();
    static QString algorithm();
    static QList<domain::DuplicateCandidate> detect(
        const QList<domain::KnowledgeNode> &nodes,
        const domain::DedupOptions &options = domain::DedupOptions());

private:
    DuplicateDetector() = delete;
};

} // namespace infra
} // namespace kf
