#include <QtTest/QtTest>

#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "Application/BackupService.h"
#include "Application/CurriculumService.h"
#include "Application/ExerciseService.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningLoopService.h"
#include "Application/LessonProgressService.h"
#include "Application/ReviewService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AdaptivePlan.h"
#include "Domain/Curriculum.h"
#include "Domain/Exercise.h"
#include "Domain/LearningLoop.h"
#include "Domain/LessonProgress.h"
#include "Domain/StudyPlan.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/LearningLoopRepository.h"
#include "Infrastructure/PlanRepository.h"
#include "Infrastructure/ReviewRepository.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

namespace
{

QJsonObject parseObj(const QString &json)
{
    return QJsonDocument::fromJson(json.toUtf8()).object();
}

QString responseFor(const Exercise &e, bool correct)
{
    QJsonObject ans = parseObj(e.answerJson);
    QJsonObject resp;
    switch (e.type)
    {
    case ExerciseType::Single:
    {
        const int correctIdx = ans.value(QStringLiteral("answers")).toArray().at(0).toInt();
        int idx = correctIdx;
        if (!correct)
            idx = (correctIdx + 1) % e.options.size();
        resp.insert(QStringLiteral("options"), QJsonArray{ idx });
        break;
    }
    case ExerciseType::Multiple:
    {
        QJsonArray arr;
        if (correct)
        {
            for (const QJsonValue &v : ans.value(QStringLiteral("answers")).toArray())
                arr.append(v.toInt());
        }
        else
        {
            QJsonArray expected = ans.value(QStringLiteral("answers")).toArray();
            for (int i = 0; i < e.options.size(); ++i)
            {
                bool isCorrect = false;
                for (const QJsonValue &v : expected)
                    if (v.toInt() == i)
                        isCorrect = true;
                if (!isCorrect)
                {
                    arr.append(i);
                    break;
                }
            }
        }
        resp.insert(QStringLiteral("options"), arr);
        break;
    }
    case ExerciseType::Judge:
    {
        const bool value = ans.value(QStringLiteral("answer")).toBool();
        resp.insert(QStringLiteral("value"), correct ? value : !value);
        break;
    }
    case ExerciseType::Blank:
        resp.insert(QStringLiteral("text"),
                    correct ? ans.value(QStringLiteral("answers")).toArray().at(0).toString()
                            : QStringLiteral("错误术语"));
        break;
    case ExerciseType::ShortAnswer:
        resp.insert(QStringLiteral("text"),
                    correct ? ans.value(QStringLiteral("reference")).toString()
                            : QStringLiteral("完全无关的回答"));
        break;
    case ExerciseType::Coding:
        resp.insert(QStringLiteral("code"),
                    correct ? ans.value(QStringLiteral("reference")).toString()
                            : QStringLiteral("int x;"));
        break;
    }
    return QString::fromUtf8(QJsonDocument(resp).toJson(QJsonDocument::Compact));
}

} // namespace

class TestE12HLearningLoop : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_db = new Database(QStringLiteral("e12h-loop-test"));
        const AppError err = m_db->open(m_dir.path() + QStringLiteral("/loop.db"));
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QCOMPARE(m_db->schemaVersion(), 29);
    }

    void cleanupTestCase()
    {
        delete m_db;
        m_db = nullptr;
    }

    void finishWithoutAttemptsStaysCompleted()
    {
        const Fixture fx = prepareLesson(QStringLiteral("C++ 完成不等于掌握"));
        QVERIFY(fx.lessonId > 0);
        const QDate today = QDate::currentDate();
        LearningLoopService loop(*m_db);
        int enrolled = 0;
        LoopEvaluation eval;
        const AppError err = loop.finishLesson(fx.lessonId, today, &enrolled, &eval);
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::Completed));
        QCOMPARE(eval.masteryScore, 0.0);
        QVERIFY(eval.completed);
        QVERIFY(!eval.overrun);
        QCOMPARE(eval.totalAttempts, 0);
        QVERIFY(eval.reason.contains(QStringLiteral("完成 ≠ 掌握")));
        QVERIFY(enrolled >= 1);
        QVERIFY(eval.reviewScheduled);
        QCOMPARE(eval.reviewDueDate, today.addDays(1).toString(Qt::ISODate));
        QVERIFY(!eval.notes.isEmpty());

        LessonProgressService progress(*m_db);
        LessonProgressRecord rec;
        QVERIFY(progress.progressFor(fx.lessonId, &rec).isOk());
        QCOMPARE(static_cast<int>(rec.status), static_cast<int>(LessonProgressStatus::Completed));
        QVERIFY(!rec.completedAt.isEmpty());
        QCOMPARE(rec.masteryScore, 0.0);

        // 复习状态已为已确认知识点建立（SM-2 初始到期 = 次日）。
        ReviewService reviews(*m_db);
        ReviewState state;
        bool found = false;
        QVERIFY(reviews.state(fx.knowledgeId, &state, &found).isOk());
        QVERIFY(found);
        QCOMPARE(state.dueDate, today.addDays(1).toString(Qt::ISODate));
    }

    void correctAttemptsUpgradeStageByStage()
    {
        const Fixture fx = prepareLesson(QStringLiteral("C++ 逐级验证"));
        QVERIFY(fx.lessonId > 0);
        const QDate today = QDate::currentDate();
        LearningLoopService loop(*m_db);
        QVERIFY(loop.finishLesson(fx.lessonId, today).isOk());
        const Exercise judge = judgeExercise(fx.lessonId);
        QVERIFY(judge.id > 0);

        ExerciseResult result;
        LoopEvaluation eval;
        // 第 1 次答对：样本不足 3 次 → 仍 completed，掌握度封顶 80。
        const AppError attErr = loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, true), today,
                                   &result, &eval);
        QVERIFY2(attErr.isOk(), qPrintable(attErr.message()));
        QVERIFY(result.correct);
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::Completed));
        QCOMPARE(eval.masteryScore, 80.0);
        QCOMPARE(eval.gradedCount, 1);
        QVERIFY(eval.reason.contains(QStringLiteral("样本不足 3 次")));
        QVERIFY(!eval.reviewScheduled);
        QCOMPARE(eval.reviewDueDate, today.addDays(1).toString(Qt::ISODate));

        // 第 2 次答对：仍 completed。
        QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, true), today,
                                   &result, &eval)
                    .isOk());
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::Completed));
        QCOMPARE(eval.masteryScore, 80.0);

        // 第 3 次答对：正确率 100% ≥70% → verified。
        QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, true), today,
                                   &result, &eval)
                    .isOk());
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::Verified));
        QCOMPARE(eval.masteryScore, 100.0);
        QVERIFY(eval.reason.contains(QStringLiteral("已验证")));

        // 第 4 次答对：样本 4 <5 → 仍 verified。
        QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, true), today,
                                   &result, &eval)
                    .isOk());
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::Verified));

        // 第 5 次答对：≥5 次且 100% → mastered。
        QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, true), today,
                                   &result, &eval)
                    .isOk());
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::Mastered));
        QCOMPARE(eval.masteryScore, 100.0);
        QCOMPARE(eval.consecutiveWrong, 0);
        QVERIFY(eval.reason.contains(QStringLiteral("已掌握")));

        LessonProgressService progress(*m_db);
        LessonProgressRecord rec;
        QVERIFY(progress.progressFor(fx.lessonId, &rec).isOk());
        QCOMPARE(static_cast<int>(rec.status), static_cast<int>(LessonProgressStatus::Mastered));
        QCOMPARE(rec.masteryScore, 100.0);
    }

    void consecutiveWrongTriggersNeedsReviewAndReviewReschedule()
    {
        const Fixture fx = prepareLesson(QStringLiteral("C++ 连续答错"));
        QVERIFY(fx.lessonId > 0);
        const QDate today = QDate::currentDate();
        LearningLoopService loop(*m_db);
        QVERIFY(loop.finishLesson(fx.lessonId, today).isOk());
        const Exercise judge = judgeExercise(fx.lessonId);

        ExerciseResult result;
        LoopEvaluation eval;
        for (int i = 0; i < 2; ++i)
        {
            QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, false), today,
                                       &result, &eval)
                        .isOk());
            QVERIFY(!result.correct);
            QVERIFY(eval.reviewScheduled);
            QCOMPARE(eval.reviewDueDate, today.addDays(1).toString(Qt::ISODate));
        }
        QCOMPARE(eval.consecutiveWrong, 2);
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::Completed));

        // 连续第 3 次未答对 → 需回顾，掌握度封顶 35。
        QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, false), today,
                                   &result, &eval)
                    .isOk());
        QCOMPARE(eval.consecutiveWrong, 3);
        QCOMPARE(eval.accuracyPercent, 0);
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::NeedsReview));
        QVERIFY(eval.masteryScore <= 35.0);
        QVERIFY(eval.reason.contains(QStringLiteral("需回顾")));
        QVERIFY(eval.reviewScheduled);
        QVERIFY(eval.notes.join(QStringLiteral("|")).contains(QStringLiteral("SM-2")));

        // 答错每次写入复习流水（q=1 → 间隔重置为 1 天）。
        QSqlQuery q(m_db->acquireForCurrentThread());
        QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*), MIN(quality) FROM review_records WHERE knowledge_id=%1")
                           .arg(fx.knowledgeId)));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 3);
        QCOMPARE(q.value(1).toInt(), 1);
    }

    void recoveryAfterNeedsReview()
    {
        const Fixture fx = prepareLesson(QStringLiteral("C++ 回顾后恢复"));
        QVERIFY(fx.lessonId > 0);
        const QDate today = QDate::currentDate();
        LearningLoopService loop(*m_db);
        QVERIFY(loop.finishLesson(fx.lessonId, today).isOk());
        const Exercise judge = judgeExercise(fx.lessonId);

        ExerciseResult result;
        LoopEvaluation eval;
        for (int i = 0; i < 5; ++i)
            QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, true), today,
                                       &result, &eval)
                        .isOk());
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::Mastered));

        for (int i = 0; i < 3; ++i)
            QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, false), today,
                                       &result, &eval)
                        .isOk());
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::NeedsReview));
        QVERIFY(eval.masteryScore <= 35.0);

        // 最近 10 次 = 5 对 + 3 错 + 2 对 = 70% → 回到 verified（未达 85%，不直接回 mastered）。
        for (int i = 0; i < 2; ++i)
            QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, true), today,
                                       &result, &eval)
                        .isOk());
        QCOMPARE(eval.consecutiveWrong, 0);
        QCOMPARE(eval.accuracyPercent, 70);
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::Verified));
        QCOMPARE(eval.masteryScore, 70.0);
    }

    void overrunCapsMastery()
    {
        const Fixture fx = prepareLesson(QStringLiteral("C++ 超时封顶"));
        QVERIFY(fx.lessonId > 0);
        const QDate today = QDate::currentDate();
        CurriculumRepository repo(*m_db);
        CurriculumRepository::LessonRow lesson;
        QVERIFY(repo.findLesson(fx.lessonId, &lesson).isOk());
        const int overrunSeconds = lesson.estimatedMinutes * 60 * 2 + 120;

        LessonProgressService progress(*m_db);
        QVERIFY(progress.start(fx.lessonId).isOk());
        QVERIFY(progress.accumulateSeconds(fx.lessonId, overrunSeconds).isOk());

        LearningLoopService loop(*m_db);
        LoopEvaluation eval;
        QVERIFY(loop.finishLesson(fx.lessonId, today, nullptr, &eval).isOk());
        const Exercise judge = judgeExercise(fx.lessonId);
        ExerciseResult result;
        for (int i = 0; i < 6; ++i)
            QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, true), today,
                                       &result, &eval)
                        .isOk());
        QVERIFY(eval.overrun);
        QCOMPARE(eval.masteryScore, 45.0);
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::Completed));
        QVERIFY(eval.reason.contains(QStringLiteral("超时")));
    }

    void partialAnswersTreatedAsNotCorrect()
    {
        const Fixture fx = prepareLesson(QStringLiteral("C++ 部分正确"));
        QVERIFY(fx.lessonId > 0);
        const QDate today = QDate::currentDate();
        LearningLoopService loop(*m_db);
        QVERIFY(loop.finishLesson(fx.lessonId, today).isOk());
        const Exercise multiple = exerciseOfType(fx.lessonId, ExerciseType::Multiple);
        QVERIFY(multiple.id > 0);

        // 构造只选一个正确项的多选作答 → partial。
        QJsonArray oneCorrect;
        oneCorrect.append(parseObj(multiple.answerJson)
                              .value(QStringLiteral("answers")).toArray().at(0).toInt());
        const QString partialResp = QString::fromUtf8(
            QJsonDocument(QJsonObject{ { QStringLiteral("options"), oneCorrect } })
                .toJson(QJsonDocument::Compact));

        ExerciseResult result;
        LoopEvaluation eval;
        QVERIFY(loop.recordAttempt(fx.lessonId, multiple.id, partialResp, today, &result, &eval)
                    .isOk());
        QVERIFY(result.partial);
        QVERIFY(!result.correct);
        QCOMPARE(eval.consecutiveWrong, 1);
        QCOMPARE(eval.accuracyPercent, 50);
        QVERIFY(eval.reviewScheduled);
        QVERIFY(eval.notes.join(QStringLiteral("|")).contains(QStringLiteral("部分正确")));

        for (int i = 0; i < 2; ++i)
            QVERIFY(loop.recordAttempt(fx.lessonId, multiple.id, partialResp, today, &result, &eval)
                        .isOk());
        QCOMPARE(eval.consecutiveWrong, 3);
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::NeedsReview));
        QVERIFY(eval.masteryScore <= 35.0);

        // 作答流水记录 partial=1。
        QList<AttemptRecord> attempts;
        QVERIFY(LearningLoopRepository(*m_db).listAttempts(fx.lessonId, &attempts).isOk());
        QCOMPARE(attempts.size(), 3);
        for (const AttemptRecord &a : attempts)
        {
            QVERIFY(a.partial);
            QVERIFY(!a.correct);
            QCOMPARE(a.attemptDate, today.toString(Qt::ISODate));
        }
    }

    void reviewDecayForLongOverdue()
    {
        const Fixture fx = prepareLesson(QStringLiteral("C++ 长期未复习"));
        QVERIFY(fx.lessonId > 0);
        const QDate today = QDate::currentDate();
        LearningLoopService loop(*m_db);
        QVERIFY(loop.finishLesson(fx.lessonId, today).isOk());
        const Exercise judge = judgeExercise(fx.lessonId);
        ExerciseResult result;
        LoopEvaluation eval;
        for (int i = 0; i < 5; ++i)
            QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, true), today,
                                       &result, &eval)
                        .isOk());
        QCOMPARE(static_cast<int>(eval.status), static_cast<int>(LessonProgressStatus::Mastered));
        QCOMPARE(eval.masteryScore, 100.0);

        auto setDue = [&](const QDate &due) {
            QSqlQuery u(m_db->acquireForCurrentThread());
            u.prepare(QStringLiteral("UPDATE review_states SET due_date=? WHERE knowledge_id=?"));
            u.addBindValue(due.toString(Qt::ISODate));
            u.addBindValue(fx.knowledgeId);
            return u.exec();
        };

        // 逾期 10 天（≥7 且 <14）：掌握度 ×0.8，Mastered 降为 Verified。
        QVERIFY(setDue(today.addDays(-10)));
        int decayed = 0;
        QVERIFY(loop.applyReviewDecay(fx.subjectId, today, &decayed).isOk());
        QCOMPARE(decayed, 1);
        LessonProgressService progress(*m_db);
        LessonProgressRecord rec;
        QVERIFY(progress.progressFor(fx.lessonId, &rec).isOk());
        QCOMPARE(static_cast<int>(rec.status), static_cast<int>(LessonProgressStatus::Verified));
        QCOMPARE(rec.masteryScore, 80.0);

        // 逾期 5 天（<7）：不衰减。
        QVERIFY(setDue(today.addDays(-5)));
        QVERIFY(loop.applyReviewDecay(fx.subjectId, today, &decayed).isOk());
        QCOMPARE(decayed, 0);
        QVERIFY(progress.progressFor(fx.lessonId, &rec).isOk());
        QCOMPARE(rec.masteryScore, 80.0);

        // 逾期 20 天（≥14）：转 NeedsReview 且封顶 35。
        QVERIFY(setDue(today.addDays(-20)));
        QVERIFY(loop.applyReviewDecay(fx.subjectId, today, &decayed).isOk());
        QCOMPARE(decayed, 1);
        QVERIFY(progress.progressFor(fx.lessonId, &rec).isOk());
        QCOMPARE(static_cast<int>(rec.status), static_cast<int>(LessonProgressStatus::NeedsReview));
        QVERIFY(rec.masteryScore <= 35.0);
    }

    void archivedSubjectIsReadOnly()
    {
        const Fixture fx = prepareLesson(QStringLiteral("C++ 闭环归档只读"));
        QVERIFY(fx.lessonId > 0);
        const QDate today = QDate::currentDate();
        LearningLoopService loop(*m_db);
        QVERIFY(loop.finishLesson(fx.lessonId, today).isOk());
        const Exercise judge = judgeExercise(fx.lessonId);

        QVERIFY(SubjectService(*m_db).archive(fx.subjectId).isOk());
        ExerciseResult result;
        LoopEvaluation eval;
        AppError err = loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, true), today,
                                          &result, &eval);
        QCOMPARE(static_cast<int>(err.code()), static_cast<int>(ErrorCode::PermissionDenied));
        err = loop.finishLesson(fx.lessonId, today);
        QCOMPARE(static_cast<int>(err.code()), static_cast<int>(ErrorCode::PermissionDenied));
        int decayed = 0;
        err = loop.applyReviewDecay(fx.subjectId, today, &decayed);
        QCOMPARE(static_cast<int>(err.code()), static_cast<int>(ErrorCode::PermissionDenied));
        DailySummary summary;
        err = loop.summarizeDay(fx.subjectId, today, &summary);
        QCOMPARE(static_cast<int>(err.code()), static_cast<int>(ErrorCode::PermissionDenied));

        // 只读评估不受归档影响。
        QVERIFY(loop.evaluateLesson(fx.lessonId, today, &eval).isOk());
        QVERIFY(eval.completed);
    }

    void adaptiveRescheduleKeepsCompletedTasks()
    {
        const Fixture fx = prepareLesson(QStringLiteral("C++ 自适应重排"));
        QVERIFY(fx.lessonId > 0);
        StudyPlanService plans(*m_db);
        PlanGenerationResult gen;
        const AppError genErr = plans.generateSimplified(fx.subjectId, 60, 5, &gen);
        QVERIFY2(genErr.isOk(), qPrintable(genErr.message()));
        QVERIFY(gen.planId > 0);
        QList<DailyTask> tasks;
        QVERIFY(plans.listTasks(gen.planId, &tasks).isOk());
        QVERIFY(!tasks.isEmpty());
        const qint64 completedId = tasks.first().id;
        QVERIFY(plans.completeTask(completedId).isOk());

        LearningLoopService loop(*m_db);
        AdaptivePlanOptions options;
        AdaptivePlanResult res;
        qint64 revisionId = 0;
        const AppError err = loop.reschedulePlan(gen.planId, options, &res, &revisionId);
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QVERIFY(revisionId > 0);
        QVERIFY(res.diff.keptCompleted >= 1);

        QList<DailyTask> after;
        QVERIFY(plans.listTasks(gen.planId, &after).isOk());
        bool completedKept = false;
        for (const DailyTask &t : after)
            if (t.id == completedId && t.status == TaskStatus::Completed)
                completedKept = true;
        QVERIFY(completedKept);
    }

    void summarizeDayPersistsAndExplains()
    {
        const Fixture fx = prepareLesson(QStringLiteral("C++ 每日总结"));
        QVERIFY(fx.lessonId > 0);
        const QDate today = QDate::currentDate();
        StudyPlanService plans(*m_db);
        PlanGenerationResult gen;
        QVERIFY(plans.generateSimplified(fx.subjectId, 60, 3, &gen).isOk());
        QList<DailyTask> tasks;
        QVERIFY(plans.listTasks(gen.planId, &tasks).isOk());
        QVERIFY(!tasks.isEmpty());
        QVERIFY(plans.completeTask(tasks.first().id).isOk());

        LearningLoopService loop(*m_db);
        QVERIFY(loop.finishLesson(fx.lessonId, today).isOk());
        const Exercise judge = judgeExercise(fx.lessonId);
        ExerciseResult result;
        LoopEvaluation eval;
        QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, true), today,
                                   &result, &eval)
                    .isOk());
        QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, false), today,
                                   &result, &eval)
                    .isOk());
        QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseFor(judge, false), today,
                                   &result, &eval)
                    .isOk());
        // 让复习状态在「今天」到期，验证每日总结会提示到期/逾期复习。
        {
            QSqlQuery u(m_db->acquireForCurrentThread());
            u.prepare(QStringLiteral("UPDATE review_states SET due_date=? WHERE knowledge_id=?"));
            u.addBindValue(today.toString(Qt::ISODate));
            u.addBindValue(fx.knowledgeId);
            QVERIFY(u.exec());
        }

        DailySummary summary;
        const AppError err = loop.summarizeDay(fx.subjectId, today, &summary);
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QVERIFY(summary.tasksPlanned >= 1);
        QVERIFY(summary.tasksCompleted >= 1);
        QCOMPARE(summary.lessonsCompleted, 1);
        QCOMPARE(summary.attemptCount, 3);
        QCOMPARE(summary.correctAttempts, 1);
        QVERIFY(summary.hasAttempts);
        QCOMPARE(summary.accuracyPercent, 33);
        QVERIFY(summary.dueReviews >= 1);
        QVERIFY(summary.lessonsNeedsReview >= 1);
        QVERIFY(!summary.recommendations.isEmpty());
        QVERIFY(summary.payloadJson.contains(QStringLiteral("e12h-learning-loop-v1")));
        QVERIFY(summary.payloadJson.contains(QStringLiteral("\"accuracy_percent\":33")));
        const QJsonObject payload = parseObj(summary.payloadJson);
        QCOMPARE(payload.value(QStringLiteral("attempt_count")).toInt(), 3);
        QVERIFY(!payload.value(QStringLiteral("recommendations")).toArray().isEmpty());

        // 落库可回查，且同主题同日期重复生成覆盖不新增行。
        LearningLoopRepository repo(*m_db);
        QString stored;
        bool found = false;
        QVERIFY(repo.findSummary(fx.subjectId, today, &stored, &found).isOk());
        QVERIFY(found);
        QCOMPARE(stored, summary.payloadJson);
        QVERIFY(loop.summarizeDay(fx.subjectId, today).isOk());
        QSqlQuery cnt(m_db->acquireForCurrentThread());
        QVERIFY(cnt.exec(QStringLiteral("SELECT COUNT(*) FROM daily_summaries WHERE subject_id=%1")
                             .arg(fx.subjectId)));
        QVERIFY(cnt.next());
        QCOMPARE(cnt.value(0).toInt(), 1);
    }

    void schemaV27AndConstraints()
    {
        QCOMPARE(m_db->schemaVersion(), 29);
        QCOMPARE(Database::latestSchemaVersion(), 29);
        const QStringList core = BackupService::coreTables();
        QVERIFY(core.contains(QStringLiteral("exercise_attempts")));
        QVERIFY(core.contains(QStringLiteral("daily_summaries")));
        QCOMPARE(core.size(), 31);

        QSqlQuery info(m_db->acquireForCurrentThread());
        QVERIFY(info.exec(QStringLiteral("PRAGMA table_info(exercise_attempts)")));
        QStringList cols;
        while (info.next())
            cols.append(info.value(1).toString());
        for (const QString &col : { QStringLiteral("lesson_id"), QStringLiteral("exercise_id"),
                                    QStringLiteral("knowledge_id"), QStringLiteral("correct"),
                                    QStringLiteral("partial"), QStringLiteral("score"),
                                    QStringLiteral("wrong_reason"),
                                    QStringLiteral("attempt_date"), QStringLiteral("created_at") })
            QVERIFY2(cols.contains(col), qPrintable(col));

        // CHECK 约束拒绝非法 score / correct。
        QSqlQuery bad(m_db->acquireForCurrentThread());
        bad.prepare(QStringLiteral(
            "INSERT INTO exercise_attempts(lesson_id,exercise_id,correct,partial,score,attempt_date) "
            "VALUES(?,?,?,?,?,?)"));
        bad.addBindValue(1);
        bad.addBindValue(1);
        bad.addBindValue(1);
        bad.addBindValue(0);
        bad.addBindValue(101);
        bad.addBindValue(QStringLiteral("2026-12-19"));
        QVERIFY(!bad.exec());
        QCOMPARE(LearningLoopService::algorithmVersion(),
                 QStringLiteral("e12h-learning-loop-v1"));
    }

private:
    struct Fixture
    {
        qint64 subjectId = 0;
        qint64 lessonId = 0;
        qint64 knowledgeId = 0;
    };

    Exercise judgeExercise(qint64 lessonId) const
    {
        QList<Exercise> list;
        ExerciseService service(*m_db);
        if (!service.listForLesson(lessonId, true, &list).isOk())
            return Exercise();
        for (const Exercise &e : list)
            if (e.type == ExerciseType::Judge)
                return e;
        return Exercise();
    }

    Exercise exerciseOfType(qint64 lessonId, ExerciseType type) const
    {
        QList<Exercise> list;
        ExerciseService service(*m_db);
        if (!service.listForLesson(lessonId, true, &list).isOk())
            return Exercise();
        for (const Exercise &e : list)
            if (e.type == type)
                return e;
        return Exercise();
    }

    Fixture prepareLesson(const QString &subjectName)
    {
        Fixture fx;
        if (!SubjectService(*m_db).create(subjectName, QString(), QString(), &fx.subjectId).isOk())
            return Fixture();
        KnowledgeCandidate candidate;
        candidate.name = QStringLiteral("智能指针");
        candidate.summary = QStringLiteral("自动管理生命周期");
        candidate.score = 0.5;
        candidate.confidence = 0.5;
        candidate.algorithm = QStringLiteral("fixture");
        candidate.algorithmVersion = QStringLiteral("v1");
        qint64 nodeId = 0;
        if (!KnowledgeRepository(*m_db).upsertCandidate(fx.subjectId, candidate, nullptr, &nodeId).isOk())
            return Fixture();
        if (!KnowledgeService(*m_db).confirm(nodeId).isOk())
            return Fixture();
        fx.knowledgeId = nodeId;

        CurriculumService planner(*m_db);
        QList<ModuleDraft> modules;
        if (!planner.preview(fx.subjectId, {}, &modules).isOk())
            return Fixture();
        CurriculumRepository repo(*m_db);
        QList<qint64> lessonIds;
        if (!repo.rebuildFromKnowledge(fx.subjectId, modules, CurriculumService::algorithmVersion(),
                                       &lessonIds).isOk()
            || lessonIds.isEmpty())
            return Fixture();
        fx.lessonId = lessonIds.first();

        QList<SectionDraft> sections;
        for (SectionType type : allSectionTypes())
        {
            SectionDraft draft;
            draft.type = type;
            switch (type)
            {
            case SectionType::Concept:
                draft.content = QStringLiteral("概念卡：「智能指针」——自动释放动态内存的 RAII 包装器。");
                break;
            case SectionType::Principle:
                draft.content = QStringLiteral(
                    "核心原理：\n智能指针把堆对象的释放时机绑定到栈对象的生命周期。\n"
                    "离开作用域时析构函数自动释放资源，避免内存泄漏。");
                break;
            case SectionType::Pitfall:
                draft.content = QStringLiteral(
                    "常见误区：\n- 认为智能指针可以随意拷贝所有权；\n- 以为释放时机由手动 delete 控制。");
                break;
            case SectionType::SelfCheck:
                draft.content = QStringLiteral(
                    "自测题：unique_ptr 何时释放资源？\n参考答案：离开作用域时自动释放，不会发生拷贝。");
                break;
            case SectionType::Example:
                draft.content = QStringLiteral(
                    "示例代码（可直接复制运行）：\n```cpp\n#include <memory>\n"
                    "struct Foo { ~Foo() {} };\nvoid use() {\n"
                    "    std::unique_ptr<Foo> p(new Foo());\n}\n```\n"
                    "示例说明：离开作用域后内存自动释放。");
                break;
            default:
                draft.content = QStringLiteral("这是「%1」章节的讲解内容，用于验证闭环。")
                                    .arg(sectionTypeLabel(type));
                break;
            }
            draft.origin = ContentOrigin::SystemSummary;
            sections.append(draft);
        }
        if (!repo.saveSections(fx.lessonId, sections, QStringLiteral("fixture"),
                               QStringLiteral("programming")).isOk())
            return Fixture();
        if (!repo.setLessonStatus(fx.lessonId, LessonStatus::Ready).isOk())
            return Fixture();
        if (!ExerciseService(*m_db).generateForLesson(fx.lessonId).isOk())
            return Fixture();
        return fx;
    }

    QTemporaryDir m_dir;
    Database *m_db = nullptr;
};

QTEST_MAIN(TestE12HLearningLoop)
#include "test_e12h_learning_loop.moc"
