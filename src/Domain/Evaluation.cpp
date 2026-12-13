#include "Evaluation.h"

namespace kf
{
namespace domain
{

double EvaluationConfusion::precision() const
{
    const int denominator = truePositive + falsePositive;
    return denominator > 0 ? static_cast<double>(truePositive) / denominator : 0.0;
}

double EvaluationConfusion::recall() const
{
    const int denominator = truePositive + falseNegative;
    return denominator > 0 ? static_cast<double>(truePositive) / denominator : 0.0;
}

double EvaluationConfusion::f1() const
{
    const double p = precision();
    const double r = recall();
    return (p + r) > 0.0 ? 2.0 * p * r / (p + r) : 0.0;
}

EvaluationConfusion EvaluationConfusion::fromCounts(int tp, int fp, int fn)
{
    EvaluationConfusion result;
    result.truePositive = tp;
    result.falsePositive = fp;
    result.falseNegative = fn;
    return result;
}

} // namespace domain
} // namespace kf
