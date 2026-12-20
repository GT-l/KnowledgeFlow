#include <QtTest/QtTest>

#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "Application/CurriculumService.h"
#include "Application/LessonProgressService.h"
#include "Application/SubjectService.h"
#include "Domain/Curriculum.h"
#include "Domain/LessonProgress.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Presentation/pages/StudySessionPage.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

namespace
{

struct Fx
{
    QTemporaryDir dir;
    Database *db = nullptr;
    qint64 subjectId = 0;
    qint64 lessonId = 0;
    QString moduleTitle;

    ~Fx() { delete db; }

    bool open(const QString &tag)
    {
        if (!dir.isValid())
            return false;
        db = new Database(QStringLiteral("e12re-%1").arg(tag));
        return db->open(dir.path() + QStringLiteral("/%1.db").arg(tag)).isOk();
    }

    bool prepareLesson(const QString &subjectName, const QString &lessonTitle)
    {
        if (!SubjectService(*db).create(subjectName, QString(), QString(), &subjectId).isOk())
            return false;
        KnowledgeCandidate candidate;
        candidate.name = lessonTitle;
        candidate.summary = QStringLiteral("自动释放动态内存的 RAII 包装器");
        candidate.score = 0.5;
        candidate.confidence = 0.5;
        candidate.algorithm = QStringLiteral("fixture");
        candidate.algorithmVersion = QStringLiteral("v1");
        qint64 nodeId = 0;
        if (!KnowledgeRepository(*db).upsertCandidate(subjectId, candidate, nullptr, &nodeId).isOk())
            return false;

        CurriculumService planner(*db);
        QList<ModuleDraft> modules;
        if (!planner.preview(subjectId, {}, &modules).isOk())
            return false;
        CurriculumRepository repo(*db);
        QList<qint64> lessonIds;
        if (!repo.rebuildFromKnowledge(subjectId, modules, CurriculumService::algorithmVersion(),
                                       &lessonIds).isOk()
            || lessonIds.isEmpty())
            return false;
        lessonId = lessonIds.first();
        for (const ModuleDraft &m : modules)
            for (const LessonDraft &l : m.lessons)
                if (!m.lessons.isEmpty() && l.title == lessonTitle)
                    moduleTitle = m.title;
        if (moduleTitle.isEmpty() && !modules.isEmpty())
            moduleTitle = modules.first().title;

        QList<SectionDraft> sections;
        auto add = [&sections](SectionType type, const QString &content) {
            SectionDraft d;
            d.type = type;
            d.content = content;
            d.origin = ContentOrigin::SystemSummary;
            sections.append(d);
        };
        add(SectionType::Concept, QStringLiteral("**智能指针** 是自动释放动态内存的 RAII 包装器。"));
        add(SectionType::Objective, QStringLiteral("理解智能指针的所有权语义并能正确选择 unique_ptr 与 shared_ptr。"));
        add(SectionType::Principle,
            QStringLiteral("核心原理：智能指针把资源生命周期绑定到对象作用域，离开作用域时析构函数自动释放内存，"
                           "从而避免忘记释放和异常路径泄漏。"));
        add(SectionType::Example,
            QStringLiteral("```cpp\n#include <memory>\nint main() { std::unique_ptr<int> p(new int(7)); return *p; }\n```\n"
                           "示例说明：离开作用域后内存自动释放。"));
        add(SectionType::SelfCheck,
            QStringLiteral("自测题：unique_ptr 何时释放资源？\n参考答案：离开作用域时自动释放。"));
        if (!repo.saveSections(lessonId, sections, QStringLiteral("fixture"),
                               QStringLiteral("programming")).isOk())
            return false;
        return repo.setLessonStatus(lessonId, LessonStatus::Ready).isOk();
    }
};

} // namespace

class TestE12ReStudyUi : public QObject
{
    Q_OBJECT

private slots:
    void v29AddsCompletedSectionsColumnWithDefault();
    void v29FailedMigrationRollsBackWithoutBumpingVersion();
    void sessionShowsModuleAndRemainingTime();
    void completeSectionPersistsAcrossReload();
    void keyPointTogglePersistsToNotes();
};

void TestE12ReStudyUi::v29AddsCompletedSectionsColumnWithDefault()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("mig")));
    QCOMPARE(fx.db->schemaVersion(), 29);
    QCOMPARE(Database::latestSchemaVersion(), 29);

    QSqlQuery q(fx.db->acquireForCurrentThread());
    QVERIFY(q.exec(QStringLiteral("PRAGMA table_info(lesson_progress)")));
    bool hasColumn = false;
    while (q.next())
        if (q.value(1).toString() == QStringLiteral("completed_sections_json"))
            hasColumn = true;
    QVERIFY2(hasColumn, "v29 必须为 lesson_progress 增加 completed_sections_json 列");

    QVERIFY(fx.prepareLesson(QStringLiteral("C++ v29 迁移"), QStringLiteral("智能指针")));
    LessonProgressService service(*fx.db);
    domain::LessonProgressRecord record;
    QVERIFY(service.start(fx.lessonId, &record).isOk());
    // 老写法（不写新列）插入/更新必须依赖默认值 '[]' 正常工作。
    QSqlQuery legacy(fx.db->acquireForCurrentThread());
    QVERIFY(legacy.exec(QStringLiteral(
        "UPDATE lesson_progress SET accumulated_seconds=12 WHERE lesson_id=%1").arg(fx.lessonId)));
    QVERIFY(service.progressFor(fx.lessonId, &record).isOk());
    QCOMPARE(record.accumulatedSeconds, 12);
    QVERIFY(record.completedSections.isEmpty());
}

void TestE12ReStudyUi::v29FailedMigrationRollsBackWithoutBumpingVersion()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("rollback")));
    QVERIFY(fx.prepareLesson(QStringLiteral("C++ 迁移失败回滚"), QStringLiteral("智能指针")));
    LessonProgressService service(*fx.db);
    LessonProgressRecord record;
    QVERIFY(service.start(fx.lessonId, &record).isOk());
    const QString path = fx.dir.path() + QStringLiteral("/rollback.db");
    fx.db->close();

    // 把版本号退回 v28 但保留 v29 新列 → 重开时 v29 迁移必然因 duplicate column 失败。
    {
        QSqlDatabase raw = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                     QStringLiteral("kf-e12re-raw"));
        raw.setDatabaseName(path);
        QVERIFY(raw.open());
        QSqlQuery q(raw);
        QVERIFY(q.exec(QStringLiteral("PRAGMA user_version = 28")));
        raw.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("kf-e12re-raw"));

    Database reopened(QStringLiteral("e12re-reopen"));
    const AppError err = reopened.open(path);
    QVERIFY2(!err.isOk(), "迁移失败必须返回错误，不得静默跳过");
    QVERIFY2(err.message().contains(QStringLiteral("v29")), qPrintable(err.message()));

    // 迁移失败整体回滚：user_version 仍为 28，已有学习进度行完好。
    {
        QSqlDatabase raw = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                     QStringLiteral("kf-e12re-raw2"));
        raw.setDatabaseName(path);
        QVERIFY(raw.open());
        QSqlQuery q(raw);
        QVERIFY(q.exec(QStringLiteral("PRAGMA user_version")) && q.next());
        QCOMPARE(q.value(0).toInt(), 28);
        QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM lesson_progress WHERE lesson_id=%1")
                           .arg(fx.lessonId))
                && q.next());
        QCOMPARE(q.value(0).toInt(), 1);
        raw.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("kf-e12re-raw2"));
}

void TestE12ReStudyUi::sessionShowsModuleAndRemainingTime()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("module")));
    QVERIFY(fx.prepareLesson(QStringLiteral("C++ 学习界面"), QStringLiteral("智能指针")));
    QVERIFY(!fx.moduleTitle.isEmpty());

    LessonProgressService service(*fx.db);
    LessonSessionView view;
    QVERIFY(service.loadSession(fx.lessonId, &view).isOk());
    QCOMPARE(view.moduleTitle, fx.moduleTitle);

    presentation::StudySessionPage page(&service);
    QVERIFY(page.loadLesson(fx.lessonId));
    auto *meta = page.findChild<QLabel *>(QStringLiteral("sessionMetaLabel"));
    auto *remaining = page.findChild<QLabel *>(QStringLiteral("sessionRemainingLabel"));
    QVERIFY(meta && remaining);
    QVERIFY2(meta->text().contains(QStringLiteral("模块：")), qPrintable(meta->text()));
    QVERIFY2(meta->text().contains(fx.moduleTitle), qPrintable(meta->text()));
    QVERIFY2(remaining->text().contains(QStringLiteral("预计还需")), qPrintable(remaining->text()));

    // 顶部栏包含当前课程标题。
    auto *title = page.findChild<QLabel *>(QStringLiteral("sessionTitle"));
    QVERIFY(title && title->text() == QStringLiteral("智能指针"));
}

void TestE12ReStudyUi::completeSectionPersistsAcrossReload()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("complete")));
    QVERIFY(fx.prepareLesson(QStringLiteral("C++ 完成本节"), QStringLiteral("智能指针")));
    LessonProgressService service(*fx.db);
    presentation::StudySessionPage page(&service);
    QVERIFY(page.loadLesson(fx.lessonId));

    auto *completeBtn = page.findChild<QPushButton *>(QStringLiteral("sessionCompleteSectionButton"));
    QVERIFY(completeBtn != nullptr);
    QVERIFY(!completeBtn->isHidden());
    QCOMPARE(page.completedSectionCount(), 0);
    completeBtn->click();
    QCOMPARE(page.completedSectionCount(), 1);
    QVERIFY(completeBtn->text().contains(QStringLiteral("已完成")));

    // 重新加载（模拟关闭重开）：已完成模块标记从数据库恢复。
    presentation::StudySessionPage reopened(&service);
    QVERIFY(reopened.loadLesson(fx.lessonId));
    QCOMPARE(reopened.completedSectionCount(), 1);
    auto *list = reopened.findChild<QListWidget *>(QStringLiteral("sessionSectionList"));
    QVERIFY(list && list->count() > 0);
    QVERIFY2(list->item(0)->text().startsWith(QStringLiteral("✓ ")),
             qPrintable(list->item(0)->text()));

    // 再点一次取消完成标记，同样持久化。
    auto *again = reopened.findChild<QPushButton *>(QStringLiteral("sessionCompleteSectionButton"));
    QVERIFY(again != nullptr);
    again->click();
    QCOMPARE(reopened.completedSectionCount(), 0);
    domain::LessonProgressRecord record;
    QVERIFY(service.progressFor(fx.lessonId, &record).isOk());
    QVERIFY(record.completedSections.isEmpty());
}

void TestE12ReStudyUi::keyPointTogglePersistsToNotes()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("keypoint")));
    QVERIFY(fx.prepareLesson(QStringLiteral("C++ 标记重点"), QStringLiteral("智能指针")));
    LessonProgressService service(*fx.db);
    presentation::StudySessionPage page(&service);
    QVERIFY(page.loadLesson(fx.lessonId));

    auto *markBtn = page.findChild<QPushButton *>(QStringLiteral("sessionMarkKeyButton"));
    QVERIFY(markBtn != nullptr);
    QVERIFY(!page.currentSectionIsKeyPoint());
    markBtn->click();
    QVERIFY(page.currentSectionIsKeyPoint());
    QVERIFY(markBtn->text().contains(QStringLiteral("取消")));

    QList<LessonNote> notes;
    QVERIFY(service.listNotes(fx.lessonId, &notes).isOk());
    QCOMPARE(notes.size(), 1);
    QVERIFY(notes.first().isKeyPoint);
    QVERIFY(notes.first().content.contains(QStringLiteral("重点")));

    // 重新加载后重点标记与按钮状态恢复。
    presentation::StudySessionPage reopened(&service);
    QVERIFY(reopened.loadLesson(fx.lessonId));
    QVERIFY(reopened.currentSectionIsKeyPoint());
    auto *reopenedBtn = reopened.findChild<QPushButton *>(QStringLiteral("sessionMarkKeyButton"));
    QVERIFY(reopenedBtn && reopenedBtn->text().contains(QStringLiteral("取消")));

    // 再点一次取消重点标记。
    reopenedBtn->click();
    QVERIFY(!reopened.currentSectionIsKeyPoint());
    QVERIFY(service.listNotes(fx.lessonId, &notes).isOk());
    QVERIFY(notes.isEmpty());
}

QTEST_MAIN(TestE12ReStudyUi)
#include "test_e12r_e_study_ui.moc"
