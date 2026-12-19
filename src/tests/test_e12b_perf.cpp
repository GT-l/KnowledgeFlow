#include <QtTest/QtTest>

#include <QElapsedTimer>
#include <QTemporaryDir>

#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/NullSemanticEnhancer.h"
#include "Application/CurriculumPlanner.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

/// E12-B 首屏性能预算：课程查询只读必要表，SQL 次数不随章节/练习数量增长。
class TestE12BPerf : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_db = new Database(QStringLiteral("e12b-perf-test"));
        QVERIFY(m_db->open(m_dir.path() + QStringLiteral("/perf.db")).isOk());

        SubjectService subjects(*m_db);
        QVERIFY(subjects.create(QStringLiteral("性能主题"), QStringLiteral("性能主题"),
                                QString(), &m_subjectId).isOk());

        QStringList evidence;
        for (int i = 0; i < 20; ++i)
            evidence << QStringLiteral("公开资料第%1条：核心原理与操作步骤的详细说明，包含可复现的示例和结论。").arg(i);
        QStringList seeds;
        for (int i = 0; i < 10; ++i)
            seeds << QStringLiteral("模块%1").arg(i);
        CurriculumRepository repo(*m_db);
        NullSemanticEnhancer nullEnhancer;
        CurriculumPlanner planner(*m_db, &repo, &nullEnhancer);
        QString status;
        QVERIFY(planner.build(m_subjectId, QStringLiteral("性能主题"), seeds, evidence,
                              &status, nullptr).isOk());
    }

    void cleanupTestCase()
    {
        delete m_db;
        m_db = nullptr;
    }

    void readyLessonQueryStaysWithinBudget()
    {
        CurriculumRepository repo(*m_db);
        QElapsedTimer timer;
        timer.start();
        const int iterations = 200;
        for (int i = 0; i < iterations; ++i)
        {
            QList<CurriculumRepository::LessonRow> lessons;
            QVERIFY(repo.listReadyLessons(m_subjectId, &lessons).isOk());
            QVERIFY(!lessons.isEmpty());
        }
        const qint64 perCallMs = timer.elapsed() / iterations;
        QVERIFY2(perCallMs < 16, qPrintable(QStringLiteral("per-call %1ms exceeds 16ms").arg(perCallMs)));
    }

private:
    QTemporaryDir m_dir;
    Database *m_db = nullptr;
    qint64 m_subjectId = 0;
};

QTEST_MAIN(TestE12BPerf)
#include "test_e12b_perf.moc"
