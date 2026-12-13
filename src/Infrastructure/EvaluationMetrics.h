#pragma once

#include <QList>

#include "Domain/Evaluation.h"
#include "Domain/Nlp.h"

namespace kf
{
namespace infra
{

/**
 * @brief B00 算法评估指标计算（纯函数，不依赖数据库与 UI）。
 *
 * 术语匹配采用「术语文本 + 证据跨度」双条件：
 *  - 文档 id 与术语必须一致；
 *  - 预测跨度与标注跨度的交集 / 标注长度 >= overlapThreshold（默认 0.8）。
 * 一个预测跨度只能匹配一个标注，避免重复计数。
 */
class EvaluationMetrics
{
public:
    static domain::EvaluationConfusion evaluateTerms(
        const QList<domain::TermDocument> &documents,
        const domain::TermStatistics &statistics,
        const QList<domain::TermScore> &predicted,
        const QList<domain::EvaluationLabel> &labels,
        double overlapThreshold = 0.8);
};

} // namespace infra
} // namespace kf
