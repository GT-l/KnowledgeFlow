#include "Infrastructure/PacingEvaluator.h"

#include <QHash>
#include <QMap>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace kf
{
namespace infra
{

namespace
{

double median(QList<double> values)
{
    if (values.isEmpty())
        return 0.0;
    std::sort(values.begin(), values.end());
    const int count = values.size();
    if (count % 2 == 1)
        return values.at(count / 2);
    return (values.at(count / 2 - 1) + values.at(count / 2)) / 2.0;
}

QString number(double value, int precision = 2)
{
    return QString::number(value, 'f', precision);
}

/// 四舍五入到整数天/分钟，避免 1.9999999 这类浮点尾巴污染结论文案。
int roundToInt(double value)
{
    return static_cast<int>(std::lround(value));
}

/**
 * @brief 按日期聚合计/实际（S4 完成率、S7 超载都要「按天」口径）。
 *
 * 单任务级的比率会把「10 个小任务都完成」和「1 个大任务完成」算成同一份，
 * 与算法文档 §2.2 S4「按天聚合后取均值」不一致。
 */
struct DailyBucket
{
    int plannedTasks = 0;
    int completedTasks = 0;
    int plannedMinutes = 0;
    int actualMinutes = 0;
};

QMap<QDate, DailyBucket> bucketByDate(const QList<PacingTaskSample> &tasks)
{
    QMap<QDate, DailyBucket> buckets;
    for (const PacingTaskSample &task : tasks)
    {
        DailyBucket &bucket = buckets[task.date];
        ++bucket.plannedTasks;
        bucket.plannedMinutes += task.plannedMinutes > 0 ? task.plannedMinutes : 0;
        if (task.actualSeconds > 0)
        {
            bucket.actualMinutes += roundToInt(task.actualSeconds / 60.0);
            if (task.completed)
                ++bucket.completedTasks;
        }
        else if (task.completed)
        {
            ++bucket.completedTasks;
        }
    }
    return buckets;
}

domain::PacingSignal makeSignal(const QString &id, const QString &label, int minSamples)
{
    domain::PacingSignal signal;
    signal.id = id;
    signal.label = label;
    signal.minSamples = minSamples;
    return signal;
}

/// 每段不超过 10 分钟；段数 2–3（§2.4 知识点简化）。
domain::PacingSplitSuggestion buildSplit(const PacingFailSample &fail, int repeatThreshold)
{
    const int base = fail.estimatedMinutes > 0 ? fail.estimatedMinutes : 20;
    int chunks = static_cast<int>(std::ceil(base / 10.0));
    chunks = std::max(2, std::min(3, chunks));
    int perChunk = static_cast<int>(std::ceil(base / static_cast<double>(chunks)));
    perChunk = std::max(1, std::min(10, perChunk));

    domain::PacingSplitSuggestion suggestion;
    suggestion.knowledgeId = fail.knowledgeId;
    suggestion.knowledgeName = fail.knowledgeName;
    suggestion.estimatedMinutes = fail.estimatedMinutes;
    suggestion.chunkCount = chunks;
    suggestion.proposedChunkMinutes = perChunk;
    suggestion.reason = QStringLiteral("最近窗口内答错 %1 次（≥%2 次），建议拆成 %3 段、每段 %4 分钟")
                            .arg(fail.failures)
                            .arg(repeatThreshold)
                            .arg(chunks)
                            .arg(perChunk);
    return suggestion;
}

} // namespace

domain::PacingAssessment PacingEvaluator::evaluate(const PacingInputs &inputs,
                                                  const domain::PacingOptions &options)
{
    domain::PacingAssessment assessment;
    assessment.subjectId = inputs.subjectId;
    assessment.windowStart = inputs.windowStart;
    assessment.windowEnd = inputs.windowEnd;
    assessment.algorithm = options.algorithm;
    assessment.algorithmVersion = options.version;

    QList<domain::PacingSignal> evidence;

    // ---- S1 过载时长比：median(实际/计划)，只取有真实耗时且计划分钟 > 0 的任务 ----
    domain::PacingSignal s1 = makeSignal(QStringLiteral("S1"), QStringLiteral("任务耗时超出计划"),
                                         options.overrunMinSamples);
    {
        QList<double> ratios;
        for (const PacingTaskSample &task : inputs.tasks)
        {
            if (!task.completed || task.plannedMinutes <= 0 || task.actualSeconds <= 0)
                continue;
            ratios.append((task.actualSeconds / 60.0) / task.plannedMinutes);
        }
        s1.sampleCount = ratios.size();
        s1.threshold = options.overrunRatio;
        if (ratios.size() < options.overrunMinSamples)
        {
            s1.insufficient = true;
            s1.note = QStringLiteral("有真实耗时的任务仅 %1 个（需 ≥%2 个）")
                          .arg(ratios.size())
                          .arg(options.overrunMinSamples);
        }
        else
        {
            s1.value = median(ratios);
            s1.triggered = s1.value > options.overrunRatio;
            s1.note = QStringLiteral("实际耗时中位数为计划的 %1 倍（阈值 >%2）")
                          .arg(number(s1.value))
                          .arg(number(options.overrunRatio));
        }
    }
    evidence.append(s1);

    // ---- S2 正确率下滑：近 7 天正确率 vs 全量基线 ----
    domain::PacingSignal s2 = makeSignal(QStringLiteral("S2"), QStringLiteral("正确率下滑"),
                                         options.accuracyMinSamples);
    {
        const QDate recentFrom = inputs.windowEnd.addDays(-6);
        int recentAttempts = 0;
        int recentCorrect = 0;
        for (const PacingAnswerSample &answer : inputs.answers)
        {
            if (answer.date < recentFrom)
                continue;
            ++recentAttempts;
            if (answer.correct)
                ++recentCorrect;
        }
        const double baseline = inputs.baselineAttempts > 0
                                    ? static_cast<double>(inputs.baselineCorrect)
                                          / inputs.baselineAttempts
                                    : options.defaultBaselineAccuracy;
        s2.sampleCount = recentAttempts;
        s2.threshold = options.accuracyDrop;
        if (recentAttempts < options.accuracyMinSamples)
        {
            s2.insufficient = true;
            s2.note = QStringLiteral("近 7 天作答 %1 次（需 ≥%2 次）")
                          .arg(recentAttempts)
                          .arg(options.accuracyMinSamples);
        }
        else
        {
            const double recentAccuracy = static_cast<double>(recentCorrect) / recentAttempts;
            const double drop = baseline - recentAccuracy;
            s2.value = drop;
            s2.triggered = drop > options.accuracyDrop && recentAccuracy < options.accuracyFloor;
            s2.note = QStringLiteral("近 7 天正确率 %1（%2/%3），基线 %4，下滑 %5（阈值 >%6 且低于 %7）")
                          .arg(number(recentAccuracy))
                          .arg(recentCorrect)
                          .arg(recentAttempts)
                          .arg(number(baseline))
                          .arg(number(drop))
                          .arg(number(options.accuracyDrop))
                          .arg(number(options.accuracyFloor));
        }
    }
    evidence.append(s2);

    // ---- S3 知识点反复错误 ----
    domain::PacingSignal s3 = makeSignal(QStringLiteral("S3"), QStringLiteral("知识点反复答错"),
                                         options.repeatFailures);
    int worstFailures = 0;
    {
        for (const PacingFailSample &fail : inputs.fails)
            worstFailures = std::max(worstFailures, fail.failures);
        s3.sampleCount = inputs.fails.size();
        s3.value = worstFailures;
        s3.threshold = options.repeatFailures;
        if (inputs.fails.isEmpty())
        {
            s3.insufficient = true;
            s3.note = QStringLiteral("窗口内没有答错记录");
        }
        else
        {
            s3.triggered = worstFailures >= options.repeatFailures;
            s3.note = QStringLiteral("单个知识点最多答错 %1 次（阈值 ≥%2 次），涉及 %3 个知识点")
                          .arg(worstFailures)
                          .arg(options.repeatFailures)
                          .arg(inputs.fails.size());
        }
    }
    evidence.append(s3);

    const QMap<QDate, DailyBucket> buckets = bucketByDate(inputs.tasks);
    const int taskDays = buckets.size();

    // ---- S4 计划完成率（按天聚合后取均值） ----
    domain::PacingSignal s4 = makeSignal(QStringLiteral("S4"), QStringLiteral("计划完成率偏低"),
                                         options.completionMinDays);
    {
        s4.sampleCount = taskDays;
        s4.threshold = options.completionFloor;
        if (taskDays < options.completionMinDays)
        {
            s4.insufficient = true;
            s4.note = QStringLiteral("有任务的天数仅 %1 天（需 ≥%2 天）")
                          .arg(taskDays)
                          .arg(options.completionMinDays);
        }
        else
        {
            double sum = 0.0;
            for (const DailyBucket &bucket : buckets)
            {
                if (bucket.plannedTasks <= 0)
                    continue;
                sum += static_cast<double>(bucket.completedTasks) / bucket.plannedTasks;
            }
            s4.value = sum / taskDays;
            s4.triggered = s4.value < options.completionFloor;
            s4.note = QStringLiteral("%1 天的平均完成率 %2（阈值 <%3）")
                          .arg(taskDays)
                          .arg(number(s4.value))
                          .arg(number(options.completionFloor));
        }
    }
    evidence.append(s4);

    // ---- S5 会话萎缩：单次时长中位数 < 0.5 × 每日计划分钟 ----
    domain::PacingSignal s5 = makeSignal(QStringLiteral("S5"), QStringLiteral("单次学习时长萎缩"),
                                         options.sessionMinSamples);
    {
        QList<double> minutes;
        for (const PacingSessionSample &session : inputs.sessions)
        {
            if (session.seconds <= 0)
                continue;
            minutes.append(session.seconds / 60.0);
        }
        s5.sampleCount = minutes.size();
        s5.threshold = options.sessionRatio * inputs.dailyMinutes;
        if (minutes.size() < options.sessionMinSamples)
        {
            s5.insufficient = true;
            s5.note = QStringLiteral("已完成的学习会话仅 %1 次（需 ≥%2 次）")
                          .arg(minutes.size())
                          .arg(options.sessionMinSamples);
        }
        else
        {
            s5.value = median(minutes);
            s5.triggered = s5.value < s5.threshold;
            s5.note = QStringLiteral("单次学习中位 %1 分钟，低于每日计划 %2 分钟的一半（%3）")
                          .arg(number(s5.value, 1))
                          .arg(inputs.dailyMinutes)
                          .arg(number(s5.threshold, 1));
        }
    }
    evidence.append(s5);

    // ---- S6 学习间隔拉大：近 7 天学习日数 ≤ 前 7 天 − 2 且 ≤ 2 ----
    domain::PacingSignal s6 = makeSignal(QStringLiteral("S6"), QStringLiteral("学习间隔拉大"),
                                         options.gapDays);
    {
        s6.value = inputs.learningDaysLast7;
        s6.sampleCount = inputs.learningDaysLast7 + inputs.learningDaysPrev7;
        s6.threshold = inputs.learningDaysPrev7 - options.gapDays;
        if (s6.sampleCount == 0)
        {
            s6.insufficient = true;
            s6.note = QStringLiteral("最近 14 天没有任何已完成的学习记录");
        }
        else
        {
            s6.triggered = inputs.learningDaysLast7 <= inputs.learningDaysPrev7 - options.gapDays
                           && inputs.learningDaysLast7 <= 2;
            s6.note = QStringLiteral("近 7 天学习 %1 天，前 7 天 %2 天（阈值 ≤ %3 天且 ≤2 天）")
                          .arg(inputs.learningDaysLast7)
                          .arg(inputs.learningDaysPrev7)
                          .arg(s6.threshold);
        }
    }
    evidence.append(s6);

    // ---- S7 计划超载：计划分钟 > 当日实际可用（用当日真实学习分钟作代理）的天数占比 ----
    domain::PacingSignal s7 = makeSignal(QStringLiteral("S7"), QStringLiteral("计划超出可用时间"),
                                         options.completionMinDays);
    {
        s7.sampleCount = taskDays;
        s7.threshold = options.overloadRatio;
        if (taskDays < options.completionMinDays)
        {
            s7.insufficient = true;
            s7.note = QStringLiteral("有任务的天数仅 %1 天（需 ≥%2 天）")
                          .arg(taskDays)
                          .arg(options.completionMinDays);
        }
        else
        {
            int overloadedDays = 0;
            int plannedTotal = 0;
            int actualTotal = 0;
            for (const DailyBucket &bucket : buckets)
            {
                plannedTotal += bucket.plannedMinutes;
                actualTotal += bucket.actualMinutes;
                if (bucket.plannedMinutes > bucket.actualMinutes)
                    ++overloadedDays;
            }
            s7.value = static_cast<double>(overloadedDays) / taskDays;
            s7.triggered = s7.value > options.overloadRatio;
            s7.note = QStringLiteral("%1 天中有 %2 天计划分钟（共 %3 分钟）超过当日实际学习分钟（共 %4 分钟，占比 %5，阈值 >%6）")
                          .arg(taskDays)
                          .arg(overloadedDays)
                          .arg(plannedTotal)
                          .arg(actualTotal)
                          .arg(number(s7.value))
                          .arg(number(options.overloadRatio));
        }
    }
    evidence.append(s7);

    // ---- 分类（§2.3）：只做加权计票，无模型权重 ----
    const bool s1Ok = !s1.insufficient;
    const bool s2Ok = !s2.insufficient;
    const bool s3Ok = !s3.insufficient;

    // 只统计 S1–S3 这三票；S4/S7 属「倦怠/超载」组，混进来会误判吃力。
    const int groupHits = (s1.triggered ? 1 : 0) + (s2.triggered ? 1 : 0) + (s3.triggered ? 1 : 0);
    const bool groupComplete = s1Ok && s2Ok && s3Ok;

    bool struggle = false;
    if (s1.triggered && (s2.triggered || s3.triggered))
    {
        // 主规则：S1 + （S2 或 S3）。
        struggle = true;
    }
    else if (groupHits == 2 && !groupComplete)
    {
        // 次规则：三票中两票成立、第三票样本不足（缺的那票不参与计票）。
        struggle = true;
    }
    else if (groupHits == 3)
    {
        struggle = true;
    }

    const bool burnout = s4.triggered && (s5.triggered || s6.triggered);
    const bool overloaded = s7.triggered && !s1.triggered;

    QList<domain::PacingState> candidates;
    if (struggle)
        candidates.append(domain::PacingState::Struggle);
    if (burnout)
        candidates.append(domain::PacingState::BurnoutRisk);
    if (overloaded)
        candidates.append(domain::PacingState::Overloaded);

    int applicableSignals = 0;
    int triggeredSignals = 0;
    for (const domain::PacingSignal &signal : evidence)
    {
        if (signal.insufficient)
            continue;
        ++applicableSignals;
        if (signal.triggered)
            ++triggeredSignals;
    }

    if (candidates.isEmpty())
    {
        // 一个信号都没有可用样本 → 数据不足；有样本但都没触发 → 正常。
        assessment.state = applicableSignals == 0 ? domain::PacingState::InsufficientData
                                                  : domain::PacingState::Normal;
    }
    else
    {
        // 优先级 struggle > burnout_risk > overloaded；其余作为次要状态一并报告。
        assessment.state = candidates.first();
        for (int i = 1; i < candidates.size(); ++i)
            assessment.secondaryStates.append(candidates.at(i));
    }

    // ---- 置信度：min(1, 样本量/最小样本量) × 信号一致性（§2.3） ----
    if (assessment.state == domain::PacingState::InsufficientData)
    {
        assessment.confidence = 0.0;
    }
    else
    {
        int sampleTotal = inputs.tasks.size() + inputs.answers.size() + inputs.sessions.size();
        int minTotal = 0;
        for (const domain::PacingSignal &signal : evidence)
        {
            if (!signal.insufficient)
                minTotal += signal.minSamples;
        }
        const double sampleFactor =
            minTotal > 0 ? std::min(1.0, static_cast<double>(sampleTotal) / minTotal) : 1.0;

        QList<QString> supportingIds;
        switch (assessment.state)
        {
        case domain::PacingState::Struggle:
            supportingIds = {QStringLiteral("S1"), QStringLiteral("S2"), QStringLiteral("S3")};
            break;
        case domain::PacingState::BurnoutRisk:
            supportingIds = {QStringLiteral("S4"), QStringLiteral("S5"), QStringLiteral("S6")};
            break;
        case domain::PacingState::Overloaded:
            supportingIds = {QStringLiteral("S7")};
            break;
        default:
            break;
        }

        double consistency = 1.0;
        if (supportingIds.isEmpty())
        {
            // normal：越少信号被触发，「正常」越可信。
            consistency = applicableSignals > 0
                              ? 1.0 - static_cast<double>(triggeredSignals) / applicableSignals
                              : 0.0;
        }
        else
        {
            int supportApplicable = 0;
            int supportTriggered = 0;
            for (const domain::PacingSignal &signal : evidence)
            {
                if (!supportingIds.contains(signal.id) || signal.insufficient)
                    continue;
                ++supportApplicable;
                if (signal.triggered)
                    ++supportTriggered;
            }
            consistency = supportApplicable > 0
                              ? static_cast<double>(supportTriggered) / supportApplicable
                              : 0.0;
        }
        assessment.confidence = std::max(0.0, std::min(1.0, sampleFactor * consistency));
    }
    assessment.lowConfidence = assessment.confidence < options.minConfidence;

    // ---- 调量建议（§2.4 映射表，写死可解释） ----
    domain::PacingAdjustment adjustment;
    switch (assessment.state)
    {
    case domain::PacingState::Struggle:
        adjustment.dailyMinutesFactor = options.factorStruggle;
        adjustment.maxNewPointsPerDay = 1;
        adjustment.reviewRatioDelta = 0.1;
        break;
    case domain::PacingState::BurnoutRisk:
        adjustment.dailyMinutesFactor = options.factorBurnout;
        adjustment.maxNewPointsPerDay = 1;
        adjustment.reviewRatioDelta = 0.1;
        break;
    case domain::PacingState::Overloaded:
    {
        // 「按实际可用时间重算」：当日真实学习分钟中位数 ÷ 当日计划分钟中位数。
        // 只降不升；计划本身排得比可用时间多，就该缩到实际能完成的量。
        QList<double> dailyActual;
        QList<double> dailyPlanned;
        for (const DailyBucket &bucket : buckets)
        {
            dailyActual.append(bucket.actualMinutes);
            dailyPlanned.append(bucket.plannedMinutes);
        }
        const double planned = median(dailyPlanned);
        const double available = median(dailyActual);
        double factor = planned > 0 ? available / planned : 1.0;
        factor = std::max(0.5, std::min(1.0, factor));
        adjustment.dailyMinutesFactor = factor;
        adjustment.maxNewPointsPerDay = 0;
        adjustment.reviewRatioDelta = 0.0;
        break;
    }
    default:
        break;
    }

    // 知识点简化建议：只要 S3 触发就给（状态可以不判 struggle，但拆解建议仍成立）。
    if (s3.triggered)
    {
        for (const PacingFailSample &fail : inputs.fails)
        {
            if (fail.failures < options.repeatFailures)
                continue;
            adjustment.splitSuggestions.append(buildSplit(fail, options.repeatFailures));
        }
    }
    assessment.adjustment = adjustment;

    // ---- 人话解释：逐条引用信号原始数字（PRD §10：不得显示虚构百分比） ----
    QStringList explanation;
    explanation.append(QStringLiteral("评估窗口 %1 至 %2（%3 天），每日计划 %4 分钟。")
                           .arg(inputs.windowStart.toString(QStringLiteral("yyyy-MM-dd")))
                           .arg(inputs.windowEnd.toString(QStringLiteral("yyyy-MM-dd")))
                           .arg(inputs.windowStart.daysTo(inputs.windowEnd) + 1)
                           .arg(inputs.dailyMinutes));

    switch (assessment.state)
    {
    case domain::PacingState::Struggle:
    {
        QStringList support;
        if (s2.triggered)
            support.append(s2.note);
        if (s3.triggered)
            support.append(s3.note);
        explanation.append(QStringLiteral("判定「学习吃力」：%1；%2。")
                               .arg(s1.note)
                               .arg(support.isEmpty() ? QStringLiteral("正确率与反复错误均未触发")
                                                      : support.join(QStringLiteral("；"))));
        explanation.append(QStringLiteral("建议把每日分钟数降到原来的 %1 倍、每天最多 %2 个新知识点、复习占比上调 %3。")
                               .arg(number(adjustment.dailyMinutesFactor, 1))
                               .arg(adjustment.maxNewPointsPerDay)
                               .arg(number(adjustment.reviewRatioDelta, 1)));
        break;
    }
    case domain::PacingState::BurnoutRisk:
        explanation.append(QStringLiteral("判定「倦怠风险」：%1 与（%2 或 %3）同时成立。")
                               .arg(s4.note)
                               .arg(s5.triggered ? QStringLiteral("单次学习时长萎缩")
                                                 : QStringLiteral("会话时长未萎缩"))
                               .arg(s6.triggered ? QStringLiteral("学习间隔拉大")
                                                 : QStringLiteral("学习间隔未拉大")));
        explanation.append(QStringLiteral("建议把每日分钟数降到原来的 %1 倍，并提高复习占比 %2；本建议不自动改计划，需你确认。")
                               .arg(number(adjustment.dailyMinutesFactor, 1))
                               .arg(number(adjustment.reviewRatioDelta, 1)));
        break;
    case domain::PacingState::Overloaded:
        explanation.append(QStringLiteral("判定「计划超载」：%1；同时任务耗时未超出计划（%2）。")
                               .arg(s7.note)
                               .arg(s1.insufficient ? QStringLiteral("但耗时样本不足") : s1.note));
        explanation.append(QStringLiteral("问题在排量而不在难度：建议把每日计划按实际可用时间重算为原来的 %1 倍。")
                               .arg(number(adjustment.dailyMinutesFactor, 1)));
        break;
    case domain::PacingState::Normal:
        explanation.append(QStringLiteral("近 %1 天没有观察到明显异常：任务耗时、正确率、完成率、会话时长均在阈值内。")
                               .arg(inputs.windowStart.daysTo(inputs.windowEnd) + 1));
        if (s4.triggered && !s5.triggered && !s6.triggered)
        {
            explanation.append(QStringLiteral("注意：%1，但单次学习时长与学习间隔都没有萎缩，判定倦怠的证据不足，本次不调整。")
                                   .arg(s4.note));
        }
        break;
    case domain::PacingState::InsufficientData:
    default:
        explanation.append(QStringLiteral("数据不足，本次不给出任何调整：没有样本的信号一律不参与判定，也不显示推测比例。"));
        break;
    }

    // 完成率低但会话/间隔没有萎缩：可能是排量而非倦怠，必须说清「证据不足」，
    // 不能因为一条信号就断言倦怠（§2.3 / 验收样例 T7）。
    if (s4.triggered && !burnout)
    {
        explanation.append(QStringLiteral("计划完成率 %1 低于 %2，但单次学习时长与学习间隔未同时萎缩，"
                                          "判定倦怠的证据不足，本次不判「倦怠风险」。")
                               .arg(number(s4.value))
                               .arg(number(options.completionFloor)));
    }

    for (const domain::PacingSignal &signal : evidence)
    {
        if (signal.insufficient)
            explanation.append(QStringLiteral("%1 %2：%3（样本不足，不参与判定）")
                                   .arg(signal.id)
                                   .arg(signal.label)
                                   .arg(signal.note));
    }
    if (assessment.lowConfidence && assessment.state != domain::PacingState::InsufficientData)
    {
        explanation.append(QStringLiteral("置信度 %1 低于 %2，结论仅供参考。")
                               .arg(number(assessment.confidence))
                               .arg(number(options.minConfidence)));
    }
    for (const domain::PacingSplitSuggestion &split : adjustment.splitSuggestions)
    {
        explanation.append(QStringLiteral("「%1」%2；建议只生成建议，是否拆分由你确认。")
                               .arg(split.knowledgeName.isEmpty()
                                        ? QStringLiteral("知识点 %1").arg(split.knowledgeId)
                                        : split.knowledgeName)
                               .arg(split.reason));
    }
    assessment.explanation = explanation;
    assessment.evidence = evidence;

    return assessment;
}

} // namespace infra
} // namespace kf
