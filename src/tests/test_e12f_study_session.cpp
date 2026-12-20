#include <QtTest/QtTest>

#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "Application/ContentGenerationService.h"
#include "Application/CurriculumService.h"
#include "Application/LessonProgressService.h"
#include "Application/SubjectService.h"
#include "Domain/Curriculum.h"
#include "Domain/LessonProgress.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/StudySessionPage.h"
#include "Presentation/widgets/SectionCard.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;
using namespace kf::presentation;

class TestE12FStudySession : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_db = new Database(QStringLiteral("e12f-session-test"));
        const AppError err = m_db->open(m_dir.path() + QStringLiteral("/session.db"));
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QCOMPARE(m_db->schemaVersion(), 29);
    }

    void cleanupTestCase()
    {
        delete m_db;
        m_db = nullptr;
    }

    void startCreatesLearningProgress()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 进度一"));
        QVERIFY(lessonId > 0);
        LessonProgressService service(*m_db);
        LessonProgressRecord record;
        QVERIFY(service.start(lessonId, &record).isOk());
        QCOMPARE(static_cast<int>(record.status), static_cast<int>(LessonProgressStatus::Learning));
        QVERIFY(!record.startedAt.isEmpty());
        QVERIFY(record.subjectId > 0);

        QList<LessonProgressRecord> rows;
        QVERIFY(service.listBySubject(record.subjectId, &rows).isOk());
        bool found = false;
        for (const auto &r : rows)
            if (r.lessonId == lessonId && r.status == LessonProgressStatus::Learning)
                found = true;
        QVERIFY(found);

        // 再次 start 不新建重复行、不重置已累计时长。
        QVERIFY(service.accumulateSeconds(lessonId, 60, &record).isOk());
        QCOMPARE(record.accumulatedSeconds, 60);
        QVERIFY(service.start(lessonId, &record).isOk());
        QCOMPARE(record.accumulatedSeconds, 60);
    }

    void accumulateSecondsRealTimingRules()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 计时规则"));
        QVERIFY(lessonId > 0);
        LessonProgressService service(*m_db);
        LessonProgressRecord record;

        // 未开始不能计时。
        AppError notStarted = service.accumulateSeconds(lessonId, 30, &record);
        QCOMPARE(static_cast<int>(notStarted.code()), static_cast<int>(ErrorCode::InvalidArgument));

        QVERIFY(service.start(lessonId, &record).isOk());
        AppError negative = service.accumulateSeconds(lessonId, -5, &record);
        QCOMPARE(static_cast<int>(negative.code()), static_cast<int>(ErrorCode::InvalidArgument));
        QVERIFY(service.accumulateSeconds(lessonId, 42, &record).isOk());
        QCOMPARE(record.accumulatedSeconds, 42);
        QVERIFY(service.accumulateSeconds(lessonId, 30, &record).isOk());
        QCOMPARE(record.accumulatedSeconds, 72);

        // pause = 累计秒数 + 保持学习中状态。
        QVERIFY(service.pause(lessonId, 8, &record).isOk());
        QCOMPARE(record.accumulatedSeconds, 80);
        QCOMPARE(static_cast<int>(record.status), static_cast<int>(LessonProgressStatus::Learning));

        QVERIFY(service.complete(lessonId, &record).isOk());
        QCOMPARE(static_cast<int>(record.status), static_cast<int>(LessonProgressStatus::Completed));
        QVERIFY(!record.completedAt.isEmpty());

        // 完成后不再接受计时（真实时长已封存）。
        AppError afterComplete = service.accumulateSeconds(lessonId, 5, &record);
        QCOMPARE(static_cast<int>(afterComplete.code()), static_cast<int>(ErrorCode::InvalidArgument));
        // 已完成再 start 不降级为 learning。
        QVERIFY(service.start(lessonId, &record).isOk());
        QCOMPARE(static_cast<int>(record.status), static_cast<int>(LessonProgressStatus::Completed));
    }

    void completionDoesNotMeanMastery()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 完成与掌握"));
        QVERIFY(lessonId > 0);
        LessonProgressService service(*m_db);
        LessonProgressRecord record;
        QVERIFY(service.start(lessonId, &record).isOk());
        QVERIFY(service.complete(lessonId, &record).isOk());
        QCOMPARE(static_cast<int>(record.status), static_cast<int>(LessonProgressStatus::Completed));
        QVERIFY(record.status != LessonProgressStatus::Mastered); // 完成 ≠ 掌握

        // 掌握态只能由自测/复习闭环写入 verified/mastered/needs_review。
        AppError badState = service.setMasteryState(lessonId, LessonProgressStatus::Learning, 80.0, &record);
        QCOMPARE(static_cast<int>(badState.code()), static_cast<int>(ErrorCode::InvalidArgument));
        AppError badScore = service.setMasteryState(lessonId, LessonProgressStatus::Verified, 180.0, &record);
        QCOMPARE(static_cast<int>(badScore.code()), static_cast<int>(ErrorCode::InvalidArgument));
        QVERIFY(service.setMasteryState(lessonId, LessonProgressStatus::Verified, 80.0, &record).isOk());
        QCOMPARE(static_cast<int>(record.status), static_cast<int>(LessonProgressStatus::Verified));
        QCOMPARE(record.masteryScore, 80.0);
        QVERIFY(service.setMasteryState(lessonId, LessonProgressStatus::Mastered, 92.0, &record).isOk());
        QCOMPARE(static_cast<int>(record.status), static_cast<int>(LessonProgressStatus::Mastered));
    }

    void positionAndNotesPersist()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 章节与笔记"));
        QVERIFY(lessonId > 0);
        LessonProgressService service(*m_db);
        LessonProgressRecord record;
        QVERIFY(service.start(lessonId, &record).isOk());
        QVERIFY(service.setPosition(lessonId, 5).isOk());
        QVERIFY(service.progressFor(lessonId, &record).isOk());
        QCOMPARE(record.lastPosition, 5);
        AppError badPos = service.setPosition(lessonId, -1);
        QCOMPARE(static_cast<int>(badPos.code()), static_cast<int>(ErrorCode::InvalidArgument));

        qint64 noteId = 0;
        QVERIFY(service.addNote(lessonId, QStringLiteral("unique_ptr 独占所有权"), true, 3, 0, &noteId).isOk());
        QVERIFY(noteId > 0);
        QVERIFY(service.addNote(lessonId, QStringLiteral("weak_ptr 打破循环引用"), false, 4, 0).isOk());
        AppError emptyNote = service.addNote(lessonId, QStringLiteral("   "), false, 0, 0);
        QCOMPARE(static_cast<int>(emptyNote.code()), static_cast<int>(ErrorCode::InvalidArgument));

        QList<LessonNote> notes;
        QVERIFY(service.listNotes(lessonId, &notes).isOk());
        QCOMPARE(notes.size(), 2);
        QVERIFY(notes.first().isKeyPoint);
        QCOMPARE(notes.first().sectionId, 3);

        QVERIFY(service.updateNote(noteId, QStringLiteral("unique_ptr 独占所有权（已修订）"), false).isOk());
        QVERIFY(service.listNotes(lessonId, &notes).isOk());
        QVERIFY(!notes.first().isKeyPoint);
        QVERIFY(notes.first().content.contains(QStringLiteral("已修订")));

        QVERIFY(service.removeNote(noteId).isOk());
        QVERIFY(service.listNotes(lessonId, &notes).isOk());
        QCOMPARE(notes.size(), 1);

        AppError missing = service.removeNote(999999);
        QCOMPARE(static_cast<int>(missing.code()), static_cast<int>(ErrorCode::NotFound));
    }

    void archivedSubjectIsReadOnly()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 归档只读"));
        QVERIFY(lessonId > 0);
        CurriculumRepository repo(*m_db);
        CurriculumRepository::LessonRow lesson;
        QVERIFY(repo.findLesson(lessonId, &lesson).isOk());
        QSqlQuery q(m_db->acquireForCurrentThread());
        q.prepare(QStringLiteral("UPDATE subjects SET status='archived' WHERE id=?"));
        q.addBindValue(lesson.subjectId);
        QVERIFY(q.exec());

        LessonProgressService service(*m_db);
        const AppError err = service.start(lessonId, nullptr);
        QVERIFY(!err.isOk());
        QCOMPARE(static_cast<int>(err.code()), static_cast<int>(ErrorCode::PermissionDenied));
        // 列表读取不受影响（读路径放开，只是写入被拒）。
        QList<LessonProgressRecord> rows;
        QVERIFY(service.listBySubject(lesson.subjectId, &rows).isOk());
    }

    void loadSessionReturnsSectionsProgressAndNotes()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 会话数据"));
        QVERIFY(lessonId > 0);
        LessonProgressService service(*m_db);
        LessonProgressRecord record;
        QVERIFY(service.start(lessonId, &record).isOk());
        QVERIFY(service.setPosition(lessonId, 2).isOk());
        QVERIFY(service.addNote(lessonId, QStringLiteral("关键：RAII"), true, 0, 0).isOk());

        LessonSessionView view;
        QVERIFY(service.loadSession(lessonId, &view).isOk());
        QCOMPARE(view.sections.size(), allSectionTypes().size());
        QCOMPARE(static_cast<int>(view.progress.status), static_cast<int>(LessonProgressStatus::Learning));
        QCOMPARE(view.progress.lastPosition, 2);
        QCOMPARE(view.notes.size(), 1);
        QCOMPARE(static_cast<int>(view.sections.first().type), static_cast<int>(SectionType::Concept));
        QVERIFY(!view.title.isEmpty());
    }

    void sectionCardRendersSixWidgetKinds()
    {
        SectionCard card;
        // 概念卡
        card.setSection(SectionType::Concept, QStringLiteral("**智能指针** 是自动管理内存的对象。"));
        QCOMPARE(static_cast<int>(card.sectionType()), static_cast<int>(SectionType::Concept));
        QVERIFY(card.findChild<QLabel *>(QStringLiteral("sectionText")) != nullptr);

        // 代码区（示例里的围栏代码块）+ 可复制
        card.setSection(SectionType::Example,
                        QStringLiteral("运行下面代码：\n```cpp\n#include <memory>\nint main() { return 0; }\n```\n"
                                       "说明：离开作用域自动释放。"));
        QCOMPARE(card.codeBlocks().size(), 1);
        QVERIFY(card.codeBlocks().first().contains(QStringLiteral("int main")));
        auto *copy = card.findChild<QPushButton *>(QStringLiteral("copyCodeButton"));
        QVERIFY(copy != nullptr);
        copy->click();
        QVERIFY(card.codeBlocks().first().contains(QStringLiteral("memory")));

        // 公式区
        card.setSection(SectionType::Formula, QStringLiteral("T(n) = O(n log n)"));
        QVERIFY(card.findChild<QLabel *>(QStringLiteral("formulaBlock")) != nullptr);

        // 步骤
        card.setSection(SectionType::Steps, QStringLiteral("1. 分配资源\n2. 使用资源\n3. 自动释放"));
        QVERIFY(card.findChild<QLabel *>(QStringLiteral("stepsList")) != nullptr);

        // 对比表
        card.setSection(SectionType::Comparison,
                        QStringLiteral("| 特性 | unique_ptr | shared_ptr |\n|---|---|---|\n| 所有权 | 独占 | 共享 |"));
        QVERIFY(card.findChild<QLabel *>(QStringLiteral("comparisonTable")) != nullptr);

        // 自测卡：默认不显示答案，点击后才展开
        card.setSection(SectionType::SelfCheck,
                        QStringLiteral("自测题：unique_ptr 何时释放资源？\n参考答案：离开作用域时自动释放。"));
        QVERIFY(card.isSelfCheckAnswerHidden());
        auto *reveal = card.findChild<QPushButton *>(QStringLiteral("showAnswerButton"));
        QVERIFY(reveal != nullptr);
        reveal->click();
        QVERIFY(!card.isSelfCheckAnswerHidden());
    }

    void sessionPageNavigatesSectionsAndKeepsProgress()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 页面导航"));
        QVERIFY(lessonId > 0);
        LessonProgressService service(*m_db);
        StudySessionPage page(&service);
        QVERIFY(page.loadLesson(lessonId));
        QCOMPARE(page.currentLessonId(), lessonId);
        QCOMPARE(page.sectionCount(), allSectionTypes().size());

        auto *list = page.findChild<QListWidget *>(QStringLiteral("sessionSectionList"));
        QVERIFY(list != nullptr);
        QCOMPARE(list->count(), allSectionTypes().size());
        QCOMPARE(page.currentSectionIndex(), 0);

        auto *next = page.findChild<QPushButton *>(QStringLiteral("sessionNextButton"));
        auto *prev = page.findChild<QPushButton *>(QStringLiteral("sessionPrevButton"));
        QVERIFY(next && prev);
        next->click();
        QCOMPARE(page.currentSectionIndex(), 1);
        auto *bar = page.findChild<QProgressBar *>(QStringLiteral("sessionProgressBar"));
        QVERIFY(bar != nullptr);
        QCOMPARE(bar->value(), 2);
        list->setCurrentRow(5);
        QCOMPARE(page.currentSectionIndex(), 5);

        // 断点续学：重新加载同一课时恢复到上次停留章节。
        StudySessionPage page2(&service);
        QVERIFY(page2.loadLesson(lessonId));
        QCOMPARE(page2.currentSectionIndex(), 5);

        // 章节切换 + 笔记保存。
        auto *noteEdit = page2.findChild<QPlainTextEdit *>(QStringLiteral("sessionNoteEdit"));
        auto *noteSave = page2.findChild<QPushButton *>(QStringLiteral("sessionNoteSave"));
        auto *noteList = page2.findChild<QListWidget *>(QStringLiteral("sessionNoteList"));
        QVERIFY(noteEdit && noteSave && noteList);
        noteEdit->setPlainText(QStringLiteral("对比表里速度那一行要看懂"));
        noteSave->click();
        QCOMPARE(noteList->count(), 1);
    }

    void sessionPageRealTimingAndComplete()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 真实计时"));
        QVERIFY(lessonId > 0);
        LessonProgressService service(*m_db);
        StudySessionPage page(&service);
        QVERIFY(page.loadLesson(lessonId));
        QVERIFY(!page.isPaused());
        QVERIFY(!page.isCompleted());

        QTest::qWait(1150); // 真实时钟累计 ≥ 1 秒
        page.pauseLearning();
        QVERIFY(page.isPaused());
        QVERIFY2(page.accumulatedSeconds() >= 1, "暂停后必须把真实计时秒数落库");
        const int afterPause = page.accumulatedSeconds();

        page.resumeLearning();
        QVERIFY(!page.isPaused());
        QSignalSpy finished(&page, &StudySessionPage::lessonFinished);
        page.completeLesson();
        QVERIFY(page.isCompleted());
        QCOMPARE(finished.size(), 1);
        QVERIFY(page.accumulatedSeconds() >= afterPause);

        LessonProgressRecord record;
        QVERIFY(service.progressFor(lessonId, &record).isOk());
        QCOMPARE(static_cast<int>(record.status), static_cast<int>(LessonProgressStatus::Completed));
        QVERIFY(record.accumulatedSeconds >= 1);
        QVERIFY(!record.completedAt.isEmpty());
    }

    void mainWindowOpensSessionAndHidesSidebar()
    {
        const qint64 lessonId = prepareLesson(QStringLiteral("C++ 主窗口会话"));
        QVERIFY(lessonId > 0);
        LessonProgressService progress(*m_db);
        AppServices services;
        services.subjects = new SubjectService(*m_db);
        services.lessonProgress = &progress;
        MainWindow window(services);
        QVERIFY(window.isDataAvailable());
        QVERIFY(window.isSidebarVisible());
        QVERIFY(window.openStudySession(lessonId));
        QCOMPARE(window.currentPageIndex(), static_cast<int>(MainWindow::PageStudySession));
        QVERIFY2(!window.isSidebarVisible(), "进入独立学习会话必须隐藏侧栏");
        window.navigateTo(MainWindow::PageHome);
        QVERIFY2(window.isSidebarVisible(), "离开会话页恢复侧栏");
        // 服务不可用时不假装进入会话。
        AppServices unavailable;
        unavailable.subjects = services.subjects;
        MainWindow noService(unavailable);
        QVERIFY(!noService.openStudySession(lessonId));
        delete services.subjects;
    }

private:
    qint64 prepareLesson(const QString &subjectName)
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

        QList<SectionDraft> sections;
        for (SectionType type : allSectionTypes())
        {
            SectionDraft draft;
            draft.type = type;
            switch (type)
            {
            case SectionType::Concept:
                draft.content = QStringLiteral("**智能指针** 是自动释放动态内存的 RAII 包装器。");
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
            case SectionType::SelfCheck:
                draft.content = QStringLiteral("自测题：unique_ptr 何时释放资源？\n参考答案：离开作用域时自动释放。");
                break;
            case SectionType::Example:
                draft.content = QStringLiteral("```cpp\n#include <memory>\nint main() { std::unique_ptr<int> p(new int(7)); return *p; }\n```\n"
                                               "示例说明：离开作用域后内存自动释放。");
                break;
            default:
                draft.content = QStringLiteral("这是「%1」章节的讲解内容，用于验证章节导航与渲染。")
                                    .arg(sectionTypeLabel(type));
                break;
            }
            draft.origin = ContentOrigin::SystemSummary;
            sections.append(draft);
        }
        if (!repo.saveSections(lessonId, sections, QStringLiteral("fixture"), QStringLiteral("programming")).isOk())
            return 0;
        if (!repo.setLessonStatus(lessonId, LessonStatus::Ready).isOk())
            return 0;
        return lessonId;
    }

    QTemporaryDir m_dir;
    Database *m_db = nullptr;
};

QTEST_MAIN(TestE12FStudySession)
#include "test_e12f_study_session.moc"
