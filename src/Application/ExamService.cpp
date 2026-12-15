#include "Application/ExamService.h"
#include "Application/QuizCompositionService.h"
#include "Application/QuizService.h"
#include "Application/SubjectGuard.h"

#include <QHash>
#include <QSqlQuery>

#include <algorithm>

#include "Infrastructure/QuestionRepository.h"
#include "Infrastructure/QuizPaperRepository.h"

namespace kf
{
namespace application
{

ExamService::ExamService(infra::Database &db) : m_db(db), m_exams(db)
{
}

domain::AppError ExamService::start(const domain::ExamOptions &options,
                                    domain::Exam *out, QString *outShortfall)
{
    if (options.subjectId <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("exam start: subject required"));
    if (options.questionCount < 1 || options.questionCount > 100)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("question count must be 1..100"));
    if (options.timeLimitMinutes < 1 || options.timeLimitMinutes > 240)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("time limit must be 1..240 minutes"));
    const domain::AppError guardErr = guard::requireWritableSubject(m_db, options.subjectId);
    if (!guardErr.isOk())
        return guardErr;

    // 组卷复用 B09：题库不足时 paper.shortfall 如实返回，题量取实际值。
    QuizCompositionService composition(m_db);
    domain::QuizCompositionOptions paperOptions;
    paperOptions.subjectId = options.subjectId;
    paperOptions.count = options.questionCount;
    paperOptions.seed = options.seed;
    domain::ComposedPaper paper;
    domain::AppError err = composition.compose(paperOptions, &paper);
    if (!err.isOk())
        return err;
    if (paper.questions.isEmpty())
        return domain::AppError(domain::ErrorCode::OutOfCapacity,
                                QStringLiteral("题库无可用的已审核题目，无法开考"));

    domain::Exam exam;
    exam.subjectId = options.subjectId;
    exam.name = options.name.isEmpty() ? QStringLiteral("限时考试") : options.name;
    exam.paperSessionId = paper.sessionId;
    exam.timeLimitMinutes = options.timeLimitMinutes;
    exam.questionCount = paper.questions.size(); // 实际题量（可能小于请求）
    exam.status = domain::ExamStatus::Active;
    exam.startedAt = infra::Database::nowIsoUtc();
    exam.shortfall = domain::paperShortfallToString(paper.shortfall);
    qint64 id = 0;
    err = m_exams.insert(exam, &id);
    if (!err.isOk())
        return err;
    exam.id = id;
    if (out)
        *out = exam;
    if (outShortfall)
        *outShortfall = exam.shortfall;
    return domain::AppError::ok();
}

domain::AppError ExamService::buildResult(const domain::Exam &exam, domain::ExamResult *out)
{
    QuizService quiz(m_db);
    domain::QuizSession session;
    domain::AppError err = quiz.getSession(exam.paperSessionId, &session);
    if (!err.isOk())
        return err;

    domain::ExamResult result;
    result.examId = exam.id;
    result.examName = exam.name;
    result.status = exam.status;
    result.questionCount = exam.questionCount;
    result.answeredCount = session.records.size();
    result.correctCount = session.correctCount;
    result.totalSeconds = session.totalSeconds;
    result.timeLimitMinutes = exam.timeLimitMinutes;
    result.withinTimeLimit = exam.status != domain::ExamStatus::Expired;

    // 得分：正确数 / 实际题量 × 100（未作答算错），四舍五入取整。
    if (exam.questionCount > 0)
        result.score = qMin(100, static_cast<int>(
            (session.correctCount * 100.0 / exam.questionCount) + 0.5));
    if (exam.questionCount > 0)
        result.correctRate = static_cast<double>(session.correctCount) / exam.questionCount;

    // 按题目查难度/知识点，做分桶聚合（样本数如实写在 total）。
    infra::QuestionRepository questions(m_db);
    QHash<qint64, domain::Question> byId;
    for (const auto &record : session.records)
    {
        domain::Question q;
        if (questions.findQuestion(record.questionId, &q).isOk())
            byId.insert(record.questionId, q);
    }
    QHash<QString, QPair<int, int>> difficultyBuckets; // key → (total, correct)
    QHash<QString, QPair<int, int>> knowledgeBuckets;
    for (const auto &record : session.records)
    {
        const auto found = byId.constFind(record.questionId);
        if (found == byId.constEnd())
            continue;
        const QString difficultyKey = QString::number(found->difficulty);
        auto &d = difficultyBuckets[difficultyKey];
        ++d.first;
        if (record.isCorrect)
            ++d.second;
        const QString knowledgeKey = found->knowledgeId > 0
                                         ? QStringLiteral("kp_%1").arg(found->knowledgeId)
                                         : QStringLiteral("未关联知识点");
        auto &k = knowledgeBuckets[knowledgeKey];
        ++k.first;
        if (record.isCorrect)
            ++k.second;
    }
    const auto buildBuckets = [](const QHash<QString, QPair<int, int>> &buckets) {
        QList<domain::ScoreBucket> resultBuckets;
        QStringList keys = buckets.keys();
        keys.sort();
        for (const QString &key : keys)
        {
            const QPair<int, int> &value = buckets.value(key);
            domain::ScoreBucket bucket;
            bucket.key = key;
            bucket.total = value.first;
            bucket.correct = value.second;
            bucket.correctRate = value.first > 0
                                     ? static_cast<double>(value.second) / value.first
                                     : 0.0;
            resultBuckets.append(bucket);
        }
        return resultBuckets;
    };
    result.byDifficulty = buildBuckets(difficultyBuckets);
    result.byKnowledge = buildBuckets(knowledgeBuckets);

    result.summary = QStringLiteral("答 %1/%2 题，正确 %3，得分 %4，用时 %5 秒%6")
                         .arg(result.answeredCount)
                         .arg(result.questionCount)
                         .arg(result.correctCount)
                         .arg(result.score)
                         .arg(result.totalSeconds)
                         .arg(result.withinTimeLimit ? QStringLiteral("")
                                                      : QStringLiteral("（超时交卷）"));
    if (out)
        *out = result;
    return domain::AppError::ok();
}

domain::AppError ExamService::finishExam(qint64 examId, domain::ExamStatus status,
                                         domain::ExamResult *out)
{
    domain::Exam exam;
    domain::AppError err = m_exams.find(examId, &exam);
    if (!err.isOk())
        return err;
    if (exam.status != domain::ExamStatus::Active)
        return domain::AppError(domain::ErrorCode::AlreadyExists,
                                QStringLiteral("考试已结束，不能重复交卷"));

    domain::ExamResult result;
    err = buildResult(exam, &result);
    if (!err.isOk())
        return err;
    result.status = status;
    result.withinTimeLimit = status != domain::ExamStatus::Expired;
    err = m_exams.finish(examId, status, result.score, result.correctCount,
                         result.answeredCount, result.totalSeconds);
    if (!err.isOk())
        return err;
    if (out)
        *out = result;
    return domain::AppError::ok();
}

domain::AppError ExamService::submit(qint64 examId, domain::ExamResult *out)
{
    return finishExam(examId, domain::ExamStatus::Submitted, out);
}

domain::AppError ExamService::expire(qint64 examId, domain::ExamResult *out)
{
    return finishExam(examId, domain::ExamStatus::Expired, out);
}

domain::AppError ExamService::find(qint64 examId, domain::Exam *out)
{
    return m_exams.find(examId, out);
}

domain::AppError ExamService::paper(qint64 examId, domain::ComposedPaper *out)
{
    domain::Exam exam;
    const domain::AppError err = m_exams.find(examId, &exam);
    if (!err.isOk())
        return err;
    return infra::QuizPaperRepository(m_db).findPaper(exam.paperSessionId, out);
}

domain::AppError ExamService::result(qint64 examId, domain::ExamResult *out)
{
    domain::Exam exam;
    const domain::AppError err = m_exams.find(examId, &exam);
    if (!err.isOk())
        return err;
    return buildResult(exam, out);
}

domain::AppError ExamService::history(qint64 subjectId, int limit,
                                      QList<domain::ExamSummary> *out)
{
    return m_exams.listBySubject(subjectId, limit, out);
}

domain::AppError ExamService::analytics(qint64 subjectId, domain::ExamAnalytics *out)
{
    QList<domain::ExamSummary> history;
    domain::AppError err = m_exams.listBySubject(subjectId, 0, &history);
    if (!err.isOk())
        return err;

    domain::ExamAnalytics result;
    result.subjectId = subjectId;
    QList<domain::ExamSummary> finished;
    for (const domain::ExamSummary &item : history)
    {
        if (item.status == domain::ExamStatus::Active)
            continue;
        finished.append(item);
    }
    // scoreSeries 按 started_at 升序（历史是降序返回，反转即时间升序）。
    result.scoreSeries.clear();
    for (int i = finished.size() - 1; i >= 0; --i)
        result.scoreSeries.append(finished.at(i).score);

    result.examCount = finished.size();
    if (result.examCount > 0)
    {
        double total = 0.0;
        for (const domain::ExamSummary &item : finished)
            total += item.score;
        result.averageScore = total / result.examCount;
        result.bestScore = result.scoreSeries.isEmpty()
                               ? 0.0
                               : *std::max_element(result.scoreSeries.begin(),
                                                   result.scoreSeries.end());
        result.worstScore = result.scoreSeries.isEmpty()
                                ? 0.0
                                : *std::min_element(result.scoreSeries.begin(),
                                                    result.scoreSeries.end());
        double recentTotal = 0.0;
        const int recentCount = qMin(5, result.examCount);
        for (int i = result.examCount - recentCount; i < result.examCount; ++i)
            recentTotal += result.scoreSeries.at(i);
        result.recentAverage = recentTotal / recentCount;
    }
    result.insufficientData = result.examCount < 3;
    result.summary = result.insufficientData
                         ? QStringLiteral("已交卷考试 %1 场（少于 3 场，趋势仅供参考）")
                               .arg(result.examCount)
                         : QStringLiteral("已交卷考试 %1 场，平均 %2 分，最近 5 场平均 %3 分")
                               .arg(result.examCount)
                               .arg(result.averageScore, 0, 'f', 1)
                               .arg(result.recentAverage, 0, 'f', 1);
    if (out)
        *out = result;
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
