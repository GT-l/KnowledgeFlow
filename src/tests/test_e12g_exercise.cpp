#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "Application/BackupService.h"
#include "Application/CurriculumService.h"
#include "Application/ExerciseService.h"
#include "Application/SubjectService.h"
#include "Domain/Curriculum.h"
#include "Domain/Exercise.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/ExerciseRepository.h"
#include "Infrastructure/KnowledgeRepository.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

namespace
{

QString responseOptions(const QList<int> &indexes)
{
    QJsonArray arr;
    for (int i : indexes)
        arr.append(i);
    return QString::fromUtf8(QJsonDocument(QJsonObject{ { QStringLiteral("options"), arr } })
                                 .toJson(QJsonDocument::Compact));
}

QString responseJudge(bool value)
{
    return QString::fromUtf8(
        QJsonDocument(QJsonObject{ { QStringLiteral("value"), value } }).toJson(QJsonDocument::Compact));
}

QString responseText(const QString &text)
{
    return QString::fromUtf8(
        QJsonDocument(QJsonObject{ { QStringLiteral("text"), text } }).toJson(QJsonDocument::Compact));
}

QString responseCode(const QString &code)
{
    return QString::fromUtf8(
        QJsonDocument(QJsonObject{ { QStringLiteral("code"), code } }).toJson(QJsonDocument::Compact));
}

QJsonObject parseObj(const QString &json)
{
    return QJsonDocument::fromJson(json.toUtf8()).object();
}

} // namespace

class TestE12GExercise : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_db = new Database(QStringLiteral("e12g-exercise-test"));
        const AppError err = m_db->open(m_dir.path() + QStringLiteral("/exercise.db"));
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QCOMPARE(m_db->schemaVersion(), 29);
    }

    void cleanupTestCase()
    {
        delete m_db;
        m_db = nullptr;
    }

    void generateSixTypesFromSections()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 智能指针"));
        QVERIFY(lessonId > 0);
        ExerciseService service(*m_db);
        QList<Exercise> generated;
        const AppError err = service.generateForLesson(lessonId, &generated);
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QVERIFY(!generated.isEmpty());

        QSet<int> types;
        int judgeCount = 0;
        for (const Exercise &e : generated)
        {
            QVERIFY(e.id > 0);
            QCOMPARE(e.lessonId, lessonId);
            QVERIFY(e.knowledgeId > 0);
            QCOMPARE(e.source, QStringLiteral("generated"));
            QVERIFY(!e.stem.trimmed().isEmpty());
            QVERIFY(!parseObj(e.answerJson).isEmpty());
            QVERIFY(!e.explanation.trimmed().isEmpty());
            QVERIFY(!e.wrongReason.trimmed().isEmpty());
            if (types.contains(static_cast<int>(e.type)))
                QCOMPARE(static_cast<int>(e.type), static_cast<int>(ExerciseType::Judge));
            types.insert(static_cast<int>(e.type));
            if (e.type == ExerciseType::Judge)
                ++judgeCount;
        }
        // 六种题型全部从真实章节派生；判断题含真/假两条。
        for (ExerciseType t : allExerciseTypes())
            QVERIFY2(types.contains(static_cast<int>(t)),
                     qPrintable(QStringLiteral("缺少题型：%1").arg(exerciseTypeLabel(t))));
        QCOMPARE(judgeCount, 2);

        for (const Exercise &e : generated)
        {
            if (e.type == ExerciseType::Single || e.type == ExerciseType::Multiple)
            {
                QVERIFY(e.options.size() >= 2);
                for (const QString &o : e.options)
                    QVERIFY(!o.trimmed().isEmpty());
            }
            if (e.type == ExerciseType::Blank)
            {
                QVERIFY(e.stem.contains(QStringLiteral("______")));
                QVERIFY(e.answerJson.contains(QStringLiteral("智能指针")));
            }
            if (e.type == ExerciseType::ShortAnswer)
            {
                const QJsonObject ans = parseObj(e.answerJson);
                QVERIFY(ans.value(QStringLiteral("reference")).toString().contains(QStringLiteral("作用域")));
                QVERIFY(!ans.value(QStringLiteral("keywords")).toArray().isEmpty());
            }
            if (e.type == ExerciseType::Coding)
            {
                const QJsonObject ans = parseObj(e.answerJson);
                QVERIFY(!ans.value(QStringLiteral("requiredTokens")).toArray().isEmpty());
                QVERIFY(ans.value(QStringLiteral("reference")).toString().contains(QStringLiteral("unique_ptr")));
            }
            if (e.type == ExerciseType::Single)
                QVERIFY(e.stem.contains(QStringLiteral("常见误区")));
            if (e.type == ExerciseType::Multiple)
            {
                const QJsonArray answers = parseObj(e.answerJson).value(QStringLiteral("answers")).toArray();
                QVERIFY(answers.size() >= 2);
                QVERIFY(answers.size() < e.options.size());
            }
        }
    }

    void listHidesAnswersByDefault()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 隐藏答案"));
        QVERIFY(lessonId > 0);
        ExerciseService service(*m_db);
        QVERIFY(service.generateForLesson(lessonId).isOk());

        QList<Exercise> hidden;
        QVERIFY(service.listForLesson(lessonId, false, &hidden).isOk());
        QVERIFY(!hidden.isEmpty());
        for (const Exercise &e : hidden)
        {
            QVERIFY(e.answerJson.isEmpty());
            QVERIFY(e.explanation.isEmpty());
            QVERIFY(e.wrongReason.isEmpty());
            QVERIFY(!e.stem.isEmpty());
        }

        QList<Exercise> revealed;
        QVERIFY(service.listForLesson(lessonId, true, &revealed).isOk());
        QCOMPARE(revealed.size(), hidden.size());
        for (const Exercise &e : revealed)
        {
            QVERIFY(!e.answerJson.isEmpty());
            QVERIFY(!e.explanation.isEmpty());
            QVERIFY(!e.wrongReason.isEmpty());
        }
    }

    void regenerateReplacesGeneratedButKeepsManual()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 重生成"));
        QVERIFY(lessonId > 0);
        ExerciseService service(*m_db);
        QVERIFY(service.generateForLesson(lessonId).isOk());

        Exercise manual;
        manual.lessonId = lessonId;
        manual.type = ExerciseType::Judge;
        manual.stem = QStringLiteral("手工题：智能指针会自动释放资源。");
        manual.answerJson = responseJudge(true).replace(QStringLiteral("value"), QStringLiteral("answer"));
        manual.source = QStringLiteral("verified");
        manual.explanation = QStringLiteral("人工核对");
        manual.difficulty = 2;
        qint64 manualId = 0;
        const AppError createErr = service.createExercise(manual, &manualId);
        QVERIFY2(createErr.isOk(), qPrintable(createErr.message()));
        QVERIFY(manualId > 0);

        QList<Exercise> firstRun;
        QVERIFY(service.generateForLesson(lessonId, &firstRun).isOk());
        QList<Exercise> afterManual;
        QVERIFY(service.listForLesson(lessonId, true, &afterManual).isOk());
        QVERIFY(afterManual.size() == firstRun.size() + 1);
        bool manualStillThere = false;
        for (const Exercise &e : afterManual)
            if (e.id == manualId && e.source == QStringLiteral("verified"))
                manualStillThere = true;
        QVERIFY(manualStillThere);

        // 第二次生成替换自动题（旧 generated id 不再存在），手工题保留。
        const qint64 oldGeneratedId = firstRun.first().id;
        QVERIFY(service.generateForLesson(lessonId, &firstRun).isOk());
        QList<Exercise> secondList;
        QVERIFY(service.listForLesson(lessonId, true, &secondList).isOk());
        QCOMPARE(secondList.size(), firstRun.size() + 1);
        for (const Exercise &e : secondList)
        {
            if (e.source == QStringLiteral("generated"))
                QVERIFY(e.id != oldGeneratedId);
            if (e.id == manualId)
                QCOMPARE(e.stem, manual.stem);
        }
    }

    void singleAndMultipleGrading()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 选择题判分"));
        QVERIFY(lessonId > 0);
        ExerciseService service(*m_db);
        QList<Exercise> list;
        QVERIFY(service.generateForLesson(lessonId, &list).isOk());

        const Exercise *single = nullptr;
        const Exercise *multiple = nullptr;
        for (const Exercise &e : list)
        {
            if (e.type == ExerciseType::Single)
                single = &e;
            if (e.type == ExerciseType::Multiple)
                multiple = &e;
        }
        QVERIFY(single != nullptr);
        QVERIFY(multiple != nullptr);

        const int correctSingle = parseObj(single->answerJson)
                                      .value(QStringLiteral("answers")).toArray().at(0).toInt();
        ExerciseResult r;
        QVERIFY(service.submitAnswer(single->id, responseOptions({ correctSingle }), &r).isOk());
        QVERIFY(r.correct);
        QCOMPARE(r.score, 100);
        QVERIFY(r.wrongReason.isEmpty());
        QVERIFY(r.correctAnswerText.startsWith(QChar('A' + correctSingle)));

        const int wrongSingle = (correctSingle + 1) % single->options.size();
        QVERIFY(service.submitAnswer(single->id, responseOptions({ wrongSingle }), &r).isOk());
        QVERIFY(!r.correct);
        QCOMPARE(r.score, 0);
        QCOMPARE(r.wrongReason, QStringLiteral("选项判断错误"));
        QVERIFY(r.feedback.contains(QStringLiteral("正确选项")));
        QVERIFY(r.explanation.isEmpty() == false);
        QVERIFY(r.recommendedSections.contains(QStringLiteral("概念卡")));
        QCOMPARE(r.recommendedLessonId, lessonId);
        QVERIFY(r.recommendedKnowledgeId > 0);

        QList<int> correctMultiple;
        for (const QJsonValue &v : parseObj(multiple->answerJson).value(QStringLiteral("answers")).toArray())
            correctMultiple.append(v.toInt());
        QVERIFY(service.submitAnswer(multiple->id, responseOptions(correctMultiple), &r).isOk());
        QVERIFY(r.correct);
        QCOMPARE(r.score, 100);
        QVERIFY(r.correctAnswerText.contains(QStringLiteral("A")));

        // 漏选 → partial。
        QList<int> missing = correctMultiple;
        const int dropped = missing.takeLast();
        QVERIFY(service.submitAnswer(multiple->id, responseOptions(missing), &r).isOk());
        QVERIFY(!r.correct);
        QVERIFY(r.partial);
        QVERIFY(r.score > 0 && r.score < 100);
        QCOMPARE(r.wrongReason, QStringLiteral("漏选"));
        QVERIFY(r.feedback.contains(QStringLiteral("漏选")));

        // 多选错误项。
        QList<int> extra = correctMultiple;
        for (int i = 0; i < multiple->options.size(); ++i)
            if (!correctMultiple.contains(i))
            {
                extra.append(i);
                break;
            }
        QVERIFY(service.submitAnswer(multiple->id, responseOptions(extra), &r).isOk());
        QVERIFY(!r.correct);
        QVERIFY(r.partial);
        QCOMPARE(r.wrongReason, QStringLiteral("多选（选了错误项）"));

        // 完全错选。
        QList<int> wrongOnly;
        for (int i = 0; i < multiple->options.size(); ++i)
            if (!correctMultiple.contains(i))
                wrongOnly.append(i);
        QVERIFY(service.submitAnswer(multiple->id, responseOptions({ wrongOnly.first() }), &r).isOk());
        if (wrongOnly.size() == 1)
        {
            QVERIFY(!r.correct);
            QVERIFY(!r.partial);
            QCOMPARE(r.score, 0);
            QVERIFY(r.wrongReason.contains(QStringLiteral("错选")) == false
                    ? r.wrongReason == QStringLiteral("漏选")
                    : r.wrongReason.contains(QStringLiteral("错选")));
        }
        Q_UNUSED(dropped);
    }

    void judgeAndBlankGrading()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 判断填空"));
        QVERIFY(lessonId > 0);
        ExerciseService service(*m_db);
        QList<Exercise> list;
        QVERIFY(service.generateForLesson(lessonId, &list).isOk());

        const Exercise *judgeTrue = nullptr;
        const Exercise *judgeFalse = nullptr;
        const Exercise *blank = nullptr;
        for (const Exercise &e : list)
        {
            if (e.type == ExerciseType::Judge)
            {
                if (parseObj(e.answerJson).value(QStringLiteral("answer")).toBool())
                    judgeTrue = &e;
                else
                    judgeFalse = &e;
            }
            if (e.type == ExerciseType::Blank)
                blank = &e;
        }
        QVERIFY(judgeTrue != nullptr);
        QVERIFY(judgeFalse != nullptr);
        QVERIFY(blank != nullptr);

        ExerciseResult r;
        QVERIFY(service.submitAnswer(judgeTrue->id, responseJudge(true), &r).isOk());
        QVERIFY(r.correct);
        QCOMPARE(r.score, 100);
        QCOMPARE(r.correctAnswerText, QStringLiteral("正确"));

        QVERIFY(service.submitAnswer(judgeFalse->id, responseJudge(true), &r).isOk());
        QVERIFY(!r.correct);
        QCOMPARE(r.score, 0);
        QCOMPARE(r.wrongReason, QStringLiteral("判断错误"));
        QCOMPARE(r.correctAnswerText, QStringLiteral("错误"));
        QVERIFY(r.feedback.contains(QStringLiteral("判断有误")));
        QVERIFY(r.recommendedSections.contains(QStringLiteral("常见误区")));

        QVERIFY(service.submitAnswer(blank->id, responseText(QStringLiteral(" 智能指针 ")), &r).isOk());
        QVERIFY(r.correct);
        QCOMPARE(r.score, 100);
        QCOMPARE(r.correctAnswerText, QStringLiteral("智能指针"));

        QVERIFY(service.submitAnswer(blank->id, responseText(QStringLiteral("野指针")), &r).isOk());
        QVERIFY(!r.correct);
        QCOMPARE(r.score, 0);
        QCOMPARE(r.wrongReason, QStringLiteral("术语记错或写错"));
        QVERIFY(r.feedback.contains(QStringLiteral("智能指针")));
        QVERIFY(r.recommendedSections.contains(QStringLiteral("概念卡")));
    }

    void shortAnswerGrading()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 简答"));
        QVERIFY(lessonId > 0);
        ExerciseService service(*m_db);
        QList<Exercise> list;
        QVERIFY(service.generateForLesson(lessonId, &list).isOk());

        Exercise shortAnswer;
        bool found = false;
        for (const Exercise &e : list)
            if (e.type == ExerciseType::ShortAnswer)
            {
                shortAnswer = e;
                found = true;
            }
        QVERIFY(found);
        const QString reference = parseObj(shortAnswer.answerJson)
                                      .value(QStringLiteral("reference")).toString();
        QVERIFY(!reference.isEmpty());

        ExerciseResult r;
        // 完整覆盖参考要点 → 正确。
        QVERIFY(service.submitAnswer(shortAnswer.id,
                                     responseText(QStringLiteral("unique_ptr 离开作用域时自动释放，不会发生拷贝。")),
                                     &r)
                    .isOk());
        QVERIFY(r.correct);
        QVERIFY(r.score >= 60);
        QCOMPARE(r.correctAnswerText, reference);
        QVERIFY(r.wrongReason.isEmpty());

        // 只答一半 → partial。
        QVERIFY(service.submitAnswer(shortAnswer.id,
                                     responseText(QStringLiteral("离开作用域时自动释放")), &r)
                    .isOk());
        QVERIFY(!r.correct);
        QVERIFY(r.partial);
        QVERIFY((r.score >= 25 && r.score < 60) || (r.score >= 25 && !r.correct));
        QCOMPARE(r.wrongReason, QStringLiteral("要点不全"));
        QVERIFY(r.feedback.contains(QStringLiteral("还缺少这些要点")));
        QVERIFY(r.recommendedSections.contains(QStringLiteral("自测")));
        QVERIFY(r.recommendedSections.contains(QStringLiteral("概念卡")));

        // 完全跑题 → 判错 + 重学推荐。
        QVERIFY(service.submitAnswer(shortAnswer.id,
                                     responseText(QStringLiteral("今天天气不错，适合出门散步。")), &r)
                    .isOk());
        QVERIFY(!r.correct);
        QVERIFY(!r.partial);
        QCOMPARE(r.wrongReason, QStringLiteral("回答偏离参考答案"));
        QVERIFY(r.recommendedSections.contains(QStringLiteral("自测")));
    }

    void codingGrading()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 编程题"));
        QVERIFY(lessonId > 0);
        ExerciseService service(*m_db);
        QList<Exercise> list;
        QVERIFY(service.generateForLesson(lessonId, &list).isOk());

        const Exercise *coding = nullptr;
        for (const Exercise &e : list)
            if (e.type == ExerciseType::Coding)
                coding = &e;
        QVERIFY(coding != nullptr);
        const QJsonObject ans = parseObj(coding->answerJson);
        QStringList required;
        for (const QJsonValue &v : ans.value(QStringLiteral("requiredTokens")).toArray())
            required.append(v.toString());
        QVERIFY(required.contains(QStringLiteral("Foo")));
        QVERIFY(required.contains(QStringLiteral("use")));
        const QString reference = ans.value(QStringLiteral("reference")).toString();

        ExerciseResult r;
        const QString goodCode = QStringLiteral(
            "struct Foo { ~Foo() {} };\nvoid use() {\n    std::unique_ptr<Foo> p(new Foo());\n}\n");
        QVERIFY(service.submitAnswer(coding->id, responseCode(goodCode), &r).isOk());
        QVERIFY(r.correct);
        QCOMPARE(r.score, 100);
        QVERIFY(r.wrongReason.isEmpty());
        QCOMPARE(r.correctAnswerText, reference);
        QVERIFY(r.feedback.contains(QStringLiteral("结构检查通过")));

        // 缺少关键标识符 use。
        const QString missingToken = QStringLiteral(
            "struct Foo { ~Foo() {} };\nvoid doWork() {\n    Foo f;\n    (void)f;\n}\n");
        QVERIFY(service.submitAnswer(coding->id, responseCode(missingToken), &r).isOk());
        QVERIFY(!r.correct);
        QVERIFY(r.partial);
        QVERIFY(r.score > 0 && r.score < 100);
        QCOMPARE(r.wrongReason, QStringLiteral("关键结构缺失"));
        QVERIFY(r.feedback.contains(QStringLiteral("缺少关键标识符")));
        QVERIFY(r.feedback.contains(QStringLiteral("use")));
        QVERIFY(r.recommendedSections.contains(QStringLiteral("示例")));
        QVERIFY(r.recommendedSections.contains(QStringLiteral("示例讲解")));

        // 括号不匹配。
        const QString badBraces = QStringLiteral(
            "struct Foo { ~Foo() {} };\nvoid use() {\n    std::unique_ptr<Foo> p(new Foo());\n");
        QVERIFY(service.submitAnswer(coding->id, responseCode(badBraces), &r).isOk());
        QVERIFY(!r.correct);
        QCOMPARE(r.wrongReason, QStringLiteral("括号不匹配"));
        QVERIFY(r.feedback.contains(QStringLiteral("未成对")));

        // 既缺标识符又括号不匹配。
        const QString both = QStringLiteral("struct Foo { void run() {\n");
        QVERIFY(service.submitAnswer(coding->id, responseCode(both), &r).isOk());
        QVERIFY(!r.correct);
        QVERIFY(!r.partial);
        QCOMPARE(r.wrongReason, QStringLiteral("关键结构缺失且括号不匹配"));
    }

    void responseValidation()
    {
        QVERIFY(isValidResponseHelper(ExerciseType::Single, responseOptions({ 0 })));
        QVERIFY(!isValidResponseHelper(ExerciseType::Single, responseOptions({ 0, 1 })));
        QVERIFY(!isValidResponseHelper(ExerciseType::Single, QStringLiteral("{}")));
        QVERIFY(!isValidResponseHelper(ExerciseType::Single, responseOptions({ -1 })));
        QVERIFY(isValidResponseHelper(ExerciseType::Multiple, responseOptions({ 0, 2 })));
        QVERIFY(!isValidResponseHelper(ExerciseType::Multiple, responseOptions({})));
        QVERIFY(isValidResponseHelper(ExerciseType::Judge, responseJudge(false)));
        QVERIFY(!isValidResponseHelper(ExerciseType::Judge, QStringLiteral("{\"value\":\"true\"}")));
        QVERIFY(isValidResponseHelper(ExerciseType::Blank, responseText(QStringLiteral("x"))));
        QVERIFY(!isValidResponseHelper(ExerciseType::Blank, responseText(QStringLiteral("   "))));
        QVERIFY(isValidResponseHelper(ExerciseType::ShortAnswer, responseText(QStringLiteral("答"))));
        QVERIFY(!isValidResponseHelper(ExerciseType::ShortAnswer, QStringLiteral("not json")));
        QVERIFY(isValidResponseHelper(ExerciseType::Coding, responseCode(QStringLiteral("int main(){}"))));
        QVERIFY(!isValidResponseHelper(ExerciseType::Coding, responseCode(QStringLiteral("  "))));

        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 响应校验"));
        QVERIFY(lessonId > 0);
        ExerciseService service(*m_db);
        QList<Exercise> list;
        QVERIFY(service.generateForLesson(lessonId, &list).isOk());
        const Exercise *single = nullptr;
        for (const Exercise &e : list)
            if (e.type == ExerciseType::Single)
                single = &e;
        QVERIFY(single != nullptr);

        ExerciseResult r;
        AppError bad = service.submitAnswer(single->id, QStringLiteral("garbage"), &r);
        QCOMPARE(static_cast<int>(bad.code()), static_cast<int>(ErrorCode::InvalidArgument));
        bad = service.submitAnswer(single->id, responseOptions({ 99 }), &r);
        QCOMPARE(static_cast<int>(bad.code()), static_cast<int>(ErrorCode::InvalidArgument));
        bad = service.submitAnswer(999999, responseOptions({ 0 }), &r);
        QCOMPARE(static_cast<int>(bad.code()), static_cast<int>(ErrorCode::NotFound));
    }

    void createAndRemoveExerciseRules()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 手工题"));
        QVERIFY(lessonId > 0);
        ExerciseService service(*m_db);

        Exercise valid;
        valid.lessonId = lessonId;
        valid.type = ExerciseType::Blank;
        valid.stem = QStringLiteral("填空：C++ 中用于独占所有权的智能指针是 ______。");
        valid.answerJson = QStringLiteral("{\"answers\":[\"unique_ptr\"]}");
        valid.explanation = QStringLiteral("unique_ptr 独占所有权");
        valid.difficulty = 2;
        qint64 id = 0;
        QVERIFY(service.createExercise(valid, &id).isOk());
        QVERIFY(id > 0);
        Exercise stored;
        QVERIFY(ExerciseRepository(*m_db).find(id, &stored).isOk());
        QCOMPARE(stored.source, QStringLiteral("user"));
        QCOMPARE(static_cast<int>(stored.type), static_cast<int>(ExerciseType::Blank));
        QCOMPARE(stored.answerJson, valid.answerJson);

        // 非法用例全部拒绝。
        Exercise bad = valid;
        bad.stem = QString();
        QCOMPARE(static_cast<int>(service.createExercise(bad).code()),
                 static_cast<int>(ErrorCode::InvalidArgument));
        bad = valid;
        bad.source = QStringLiteral("robot");
        QCOMPARE(static_cast<int>(service.createExercise(bad).code()),
                 static_cast<int>(ErrorCode::InvalidArgument));
        bad = valid;
        bad.lessonId = 0;
        QCOMPARE(static_cast<int>(service.createExercise(bad).code()),
                 static_cast<int>(ErrorCode::InvalidArgument));
        QCOMPARE(static_cast<int>(service.createExercise(valid, nullptr).code()),
                 static_cast<int>(ErrorCode::NoError));
        bad = valid;
        bad.type = ExerciseType::Single;
        bad.options = QStringList{ QStringLiteral("唯一选项") };
        bad.answerJson = QStringLiteral("{\"answers\":[0]}");
        QCOMPARE(static_cast<int>(service.createExercise(bad).code()),
                 static_cast<int>(ErrorCode::InvalidArgument));
        bad.options = QStringList{ QStringLiteral("A项"), QStringLiteral("B项") };
        bad.answerJson = QStringLiteral("{\"answers\":[5]}");
        QCOMPARE(static_cast<int>(service.createExercise(bad).code()),
                 static_cast<int>(ErrorCode::InvalidArgument));
        bad.type = ExerciseType::Judge;
        bad.answerJson = QStringLiteral("{\"answer\":\"yes\"}");
        QCOMPARE(static_cast<int>(service.createExercise(bad).code()),
                 static_cast<int>(ErrorCode::InvalidArgument));
        bad.type = ExerciseType::Coding;
        bad.answerJson = QStringLiteral("{\"requiredTokens\":[]}");
        QCOMPARE(static_cast<int>(service.createExercise(bad).code()),
                 static_cast<int>(ErrorCode::InvalidArgument));

        QVERIFY(service.removeExercise(id).isOk());
        const AppError gone = service.removeExercise(id);
        QCOMPARE(static_cast<int>(gone.code()), static_cast<int>(ErrorCode::NotFound));

        // 无章节内容的课时不出题（不编造占位题）。
        const qint64 emptyLessonId = prepareLesson(QStringLiteral("C++ 无章节"), false);
        QVERIFY(emptyLessonId > 0);
        const AppError noSec = service.generateForLesson(emptyLessonId);
        QCOMPARE(static_cast<int>(noSec.code()), static_cast<int>(ErrorCode::InvalidArgument));
    }

    void archivedSubjectIsReadOnly()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 归档只读"));
        QVERIFY(lessonId > 0);
        ExerciseService service(*m_db);
        QList<Exercise> list;
        QVERIFY(service.generateForLesson(lessonId, &list).isOk());
        QVERIFY(!list.isEmpty());
        const qint64 exerciseId = list.first().id;
        qint64 judgeId = 0;
        for (const Exercise &e : list)
            if (e.type == ExerciseType::Judge)
            {
                judgeId = e.id;
                break;
            }
        QVERIFY(judgeId > 0);

        qint64 subjectId = 0;
        CurriculumRepository repo(*m_db);
        CurriculumRepository::LessonRow lesson;
        QVERIFY(repo.findLesson(lessonId, &lesson).isOk());
        subjectId = lesson.subjectId;
        QVERIFY(SubjectService(*m_db).archive(subjectId).isOk());

        const AppError genErr = service.generateForLesson(lessonId);
        QCOMPARE(static_cast<int>(genErr.code()), static_cast<int>(ErrorCode::PermissionDenied));
        Exercise manual;
        manual.lessonId = lessonId;
        manual.type = ExerciseType::Judge;
        manual.stem = QStringLiteral("归档后不能新增题目");
        manual.answerJson = QStringLiteral("{\"answer\":true}");
        QCOMPARE(static_cast<int>(service.createExercise(manual).code()),
                 static_cast<int>(ErrorCode::PermissionDenied));
        const AppError delErr = service.removeExercise(exerciseId);
        QCOMPARE(static_cast<int>(delErr.code()), static_cast<int>(ErrorCode::PermissionDenied));

        // 读路径不受归档影响。
        QList<Exercise> readable;
        QVERIFY(service.listForLesson(lessonId, false, &readable).isOk());
        QCOMPARE(readable.size(), list.size());
        ExerciseResult r;
        QVERIFY(service.submitAnswer(judgeId, responseJudge(true), &r).isOk());
    }

    void schemaV26AndConstraints()
    {
        QCOMPARE(m_db->schemaVersion(), 29);
        QCOMPARE(Database::latestSchemaVersion(), 29);
        const QStringList core = BackupService::coreTables();
        QVERIFY(core.contains(QStringLiteral("lesson_exercises")));
        QCOMPARE(core.size(), 31);

        QSqlQuery info(m_db->acquireForCurrentThread());
        QVERIFY(info.exec(QStringLiteral("PRAGMA table_info(lesson_exercises)")));
        QStringList columns;
        while (info.next())
            columns.append(info.value(1).toString());
        for (const QString &col : { QStringLiteral("id"), QStringLiteral("lesson_id"),
                                    QStringLiteral("knowledge_id"), QStringLiteral("question_type"),
                                    QStringLiteral("stem"), QStringLiteral("options_json"),
                                    QStringLiteral("answer_json"), QStringLiteral("explanation"),
                                    QStringLiteral("wrong_reason"), QStringLiteral("difficulty"),
                                    QStringLiteral("source"), QStringLiteral("created_at") })
            QVERIFY2(columns.contains(col), qPrintable(col));

        // CHECK 约束：非法题型与非法来源必须被数据库拒绝。
        QSqlQuery badType(m_db->acquireForCurrentThread());
        badType.prepare(QStringLiteral(
            "INSERT INTO lesson_exercises(lesson_id,question_type,stem) VALUES(?,?,?)"));
        badType.addBindValue(1);
        badType.addBindValue(QStringLiteral("essay"));
        badType.addBindValue(QStringLiteral("非法题型"));
        QVERIFY(!badType.exec());
        QSqlQuery badSource(m_db->acquireForCurrentThread());
        badSource.prepare(QStringLiteral(
            "INSERT INTO lesson_exercises(lesson_id,question_type,stem,source) VALUES(?,?,?,?)"));
        badSource.addBindValue(1);
        badSource.addBindValue(QStringLiteral("judge"));
        badSource.addBindValue(QStringLiteral("非法来源"));
        badSource.addBindValue(QStringLiteral("robot"));
        QVERIFY(!badSource.exec());

        QCOMPARE(ExerciseService::algorithmVersion(), QStringLiteral("e12g-exercise-v1"));
        QCOMPARE(allExerciseTypes().size(), 6);
        for (ExerciseType t : allExerciseTypes())
        {
            QVERIFY(!toString(t).isEmpty());
            QVERIFY(!exerciseTypeLabel(t).isEmpty());
            QCOMPARE(static_cast<int>(exerciseTypeFrom(toString(t))), static_cast<int>(t));
        }
    }

private:
    static bool isValidResponseHelper(ExerciseType type, const QString &json)
    {
        return ExerciseService::isValidResponse(type, json);
    }

    qint64 prepareLesson(const QString &subjectName, bool withSections = true)
    {
        qint64 subjectId = 0;
        if (!SubjectService(*m_db).create(subjectName, QString(), QString(), &subjectId).isOk())
            return 0;
        KnowledgeCandidate candidate;
        candidate.name = QStringLiteral("智能指针");
        candidate.summary = QStringLiteral("自动管理生命周期");
        candidate.score = 0.5;
        candidate.confidence = 0.5;
        candidate.algorithm = QStringLiteral("fixture");
        candidate.algorithmVersion = QStringLiteral("v1");
        qint64 nodeId = 0;
        if (!KnowledgeRepository(*m_db).upsertCandidate(subjectId, candidate, nullptr, &nodeId).isOk())
            return 0;
        CurriculumService planner(*m_db);
        QList<ModuleDraft> modules;
        if (!planner.preview(subjectId, {}, &modules).isOk())
            return 0;
        CurriculumRepository repo(*m_db);
        QList<qint64> lessonIds;
        if (!repo.rebuildFromKnowledge(subjectId, modules, CurriculumService::algorithmVersion(),
                                       &lessonIds).isOk()
            || lessonIds.isEmpty())
            return 0;
        const qint64 lessonId = lessonIds.first();
        if (!withSections)
            return lessonId;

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
            case SectionType::Objective:
                draft.content = QStringLiteral("学完本节，你能够：① 解释智能指针的含义；② 说明其适用条件。");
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
            case SectionType::Formula:
                draft.content = QStringLiteral("T(n) = O(n log n)");
                break;
            case SectionType::Steps:
                draft.content = QStringLiteral("1. 获取资源\n2. 使用资源\n3. 离开作用域自动释放");
                break;
            case SectionType::Comparison:
                draft.content = QStringLiteral("| 特性 | unique_ptr | shared_ptr |\n|---|---|---|\n"
                                               "| 所有权 | 独占 | 共享 |");
                break;
            default:
                draft.content = QStringLiteral("这是「%1」章节的讲解内容，用于验证练习派生。")
                                    .arg(sectionTypeLabel(type));
                break;
            }
            draft.origin = ContentOrigin::SystemSummary;
            sections.append(draft);
        }
        if (!repo.saveSections(lessonId, sections, QStringLiteral("fixture"),
                               QStringLiteral("programming")).isOk())
            return 0;
        if (!repo.setLessonStatus(lessonId, LessonStatus::Ready).isOk())
            return 0;
        return lessonId;
    }

    QTemporaryDir m_dir;
    Database *m_db = nullptr;
};

QTEST_MAIN(TestE12GExercise)
#include "test_e12g_exercise.moc"
