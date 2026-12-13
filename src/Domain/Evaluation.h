#pragma once

#include <QList>
#include <QString>

namespace kf
{
namespace domain
{

/**
 * @brief B00 人工标注的一条术语证据。
 *
 * start/length 使用 UTF-16 code unit，与 TermSpan / QString 偏移一致。
 * isKnowledgePoint=false 表示"出现但不算知识点"的负样本（噪声词）。
 */
struct EvaluationLabel
{
    QString docId;
    QString term;
    int start = -1;
    int length = 0;
    bool isKnowledgePoint = true;
};

struct EvaluationDocument
{
    QString id;
    QString text;
    QList<EvaluationLabel> labels;
};

/**
 * @brief 二分类混淆矩阵与派生指标。
 *
 * 定义：
 *   Precision = TP / (TP + FP)，无预测时记 0（不写 NaN）。
 *   Recall    = TP / (TP + FN)，无标注时记 0。
 *   F1        = 2PR / (P + R)，P+R=0 时记 0。
 */
struct EvaluationConfusion
{
    int truePositive = 0;
    int falsePositive = 0;
    int falseNegative = 0;

    double precision() const;
    double recall() const;
    double f1() const;

    static EvaluationConfusion fromCounts(int tp, int fp, int fn);
};

} // namespace domain
} // namespace kf
