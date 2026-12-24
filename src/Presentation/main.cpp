#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QIcon>
#include <QObject>

#include "Application/AcquisitionService.h"
#include "Application/AdaptivePlanService.h"
#include "Application/AnalysisService.h"
#include "Application/BackupService.h"
#include "Application/DependencyService.h"
#include "Application/DiscoveryRuntime.h"
#include "Application/ExamService.h"
#include "Application/GenerationOrchestrator.h"
#include "Application/GenerationOrchestratorJob.h"
#include "Application/ImportService.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningContentService.h"
#include "Application/ExerciseService.h"
#include "Application/LearningLoopService.h"
#include "Application/LessonProgressService.h"
#include "Application/LearningPathService.h"
#include "Application/LearningService.h"
#include "Application/MasteryService.h"
#include "Application/PacingService.h"
#include "Application/ProviderRegistry.h"
#include "Application/QuizCompositionService.h"
#include "Application/QuizService.h"
#include "Application/ReportService.h"
#include "Application/ReviewService.h"
#include "Application/StatsService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AppError.h"
#include "Domain/AppPaths.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/LlmConfigStore.h"
#include "Infrastructure/OpenAiCompatibleEnhancer.h"
#include "Infrastructure/Logger.h"
#include "Infrastructure/NetworkProxy.h"
#include "Presentation/MainWindow.h"
#include "Presentation/Theme.h"

namespace
{
/// 系统深浅色切换监听：收到 ThemeChange / ApplicationPaletteChange 时重刷全局 QSS。
class SystemThemeWatcher : public QObject
{
public:
    explicit SystemThemeWatcher(QObject *parent) : QObject(parent) {}
protected:
    bool eventFilter(QObject *obj, QEvent *ev) override
    {
        if (obj == qApp && (ev->type() == QEvent::ThemeChange
                            || ev->type() == QEvent::ApplicationPaletteChange))
        {
            kf::presentation::Theme::apply();
        }
        return QObject::eventFilter(obj, ev);
    }
};
} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    // 代理环境（HTTP_PROXY/HTTPS_PROXY）下让大模型与资料抓取请求走代理。
    kf::infra::applyEnvironmentProxy();
    QCoreApplication::setOrganizationName(kf::domain::AppPaths::organizationName());
    QCoreApplication::setApplicationName(kf::domain::AppPaths::applicationName());
    // 应用图标：窗口标题栏、任务栏/Dock、关于框统一使用（资源见 kf_resources.qrc）。
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/appicon.png")));
    SystemThemeWatcher themeWatcher(&app);
    app.installEventFilter(&themeWatcher);
    kf::presentation::Theme::apply();

    // ---- 日志初始化（失败不阻断：退化为 stderr） ----
    const QString logDir = kf::domain::AppPaths::logDir();
    kf::infra::Logger::init(logDir);
    kf::infra::Logger::info(QStringLiteral("app"),
        QStringLiteral("KnowledgeFlow starting, logDir=%1").arg(logDir));

    // ---- 数据库打开：失败必须可见，不静默继续 ----
    static kf::infra::Database db;
    const QString dbPath = kf::infra::Database::defaultDatabasePath();
    const kf::domain::AppError dbErr = db.open(dbPath);
    QString dataError;
    if (dbErr.isOk())
    {
        kf::infra::Logger::info(QStringLiteral("db"),
            QStringLiteral("opened %1 (schemaVersion=%2)")
                .arg(dbPath).arg(db.schemaVersion()));
    }
    else
    {
        // FIX-04 F-26：不再弹一次模态框就继续，改由主窗口常驻错误横幅
        // 显示原因 + 「重试」，并禁用数据相关页面。
        dataError = dbErr.userMessage();
        kf::infra::Logger::error(QStringLiteral("db"),
            QStringLiteral("open failed: %1 (%2)").arg(dbPath, dbErr.message()));
    }

    // ---- 应用服务（B10 起页面全部依赖服务，不再有「占位页假装可用」） ----
    kf::application::SubjectService subjects(db);
    kf::application::KnowledgeService knowledge(db);
    kf::application::DependencyService dependencies(db);
    kf::application::QuizCompositionService quizComposition(db);
    kf::application::QuizService quiz(db);
    kf::application::StudyPlanService plans(db);
    kf::application::LearningService learning(db);
    kf::application::LearningContentService learningContent(db);
    kf::application::LessonProgressService lessonProgress(db);
    kf::application::ExerciseService exercise(db);
    kf::application::LearningLoopService learningLoop(db);
    kf::application::StatsService stats(db);
    kf::application::ReviewService review(db);
    kf::application::MasteryService mastery(db);
    kf::application::AnalysisService analysis(db);
    kf::application::AdaptivePlanService adaptive(db);
    kf::application::PacingService pacing(db);
    kf::application::BackupService backups(db);
    kf::application::ImportService importer(db);
    // E11-C：默认搜索来源由注册表装配；任何密钥/邮箱只从环境变量读取（未配置时如实记录说明）。
    kf::application::ProviderRegistry providers;
    kf::application::DefaultProviderOptions providerOptions;
    providerOptions.braveApiKey = qEnvironmentVariable("KF_BRAVE_API_KEY");
    providerOptions.githubToken = qEnvironmentVariable("KF_GITHUB_TOKEN");
    providerOptions.crossrefMailto = qEnvironmentVariable("KF_CROSSREF_MAILTO");
    const kf::domain::AppError providerError =
        kf::application::registerDefaultProviders(&providers, providerOptions);
    if (!providerError.isOk())
    {
        kf::infra::Logger::error(QStringLiteral("discovery"),
            QStringLiteral("register default providers failed: %1").arg(providerError.message()));
    }
    else
    {
        kf::infra::Logger::info(QStringLiteral("discovery"),
            QStringLiteral("default providers registered: %1, notes=%2")
                .arg(providers.infos().size())
                .arg(providers.notes().join(QStringLiteral(" | "))));
    }
    kf::application::AcquisitionService acquisition(db, providers, QStringLiteral("wikipedia"));
    kf::application::LearningPathService learningPaths(db);
    kf::application::ExamService exams(db);
    kf::application::ReportService reports(db);
    // E12-R-B：课程内容生产唯一编排层 + 后台 Job（LLM 从本机配置/环境变量读取，Key 不入库不入码）。
    // enhancer 只在启用且配置完整时非空；无 Key 时编排层自动降级为规则+资料，不伪造 AI 完成。
    const std::shared_ptr<kf::domain::ISemanticEnhancer> generationEnhancer =
        kf::infra::LlmConfigStore::makeEnhancer();
    static kf::application::GenerationOrchestrator generation(db, generationEnhancer);

    kf::presentation::AppServices services;
    services.subjects = &subjects;
    services.knowledge = &knowledge;
    services.dependencies = &dependencies;
    services.quizComposition = &quizComposition;
    services.quiz = &quiz;
    services.plans = &plans;
    services.learning = &learning;
    services.learningContent = &learningContent;
    services.lessonProgress = &lessonProgress;
    services.exercise = &exercise;
    services.learningLoop = &learningLoop;
    services.stats = &stats;
    services.review = &review;
    services.mastery = &mastery;
    services.analysis = &analysis;
    services.adaptive = &adaptive;
    services.pacing = &pacing;
    services.backup = &backups;
    services.import = &importer;
    services.acquisition = &acquisition;
    services.learningPath = &learningPaths;
    services.exam = &exams;
    services.report = &reports;
    services.generation = &generation;
    services.enhancer = generationEnhancer;
    // E11-J：知识发现装配——后台任务/树预览使用数据库，网络回调复用已注册来源与 HttpFetcher。
    services.database = db.isOpen() ? &db : nullptr;
    services.discoveryCallbacks = kf::application::makeDiscoverySourceCallbacks(providers);
    services.databasePath = db.isOpen() ? db.connection().databaseName()
                                        : kf::infra::Database::defaultDatabasePath();

    kf::infra::Database *const dbPtr = &db;
    const auto retryDb = [dbPtr, dbPath](QString *outReason) -> bool {
        const kf::domain::AppError again = dbPtr->open(dbPath);
        if (again.isOk())
        {
            kf::infra::Logger::info(QStringLiteral("db"),
                QStringLiteral("retry open succeeded (schemaVersion=%1)")
                    .arg(dbPtr->schemaVersion()));
            return true;
        }
        if (outReason)
            *outReason = again.userMessage();
        kf::infra::Logger::error(QStringLiteral("db"),
            QStringLiteral("retry open failed: %1").arg(again.message()));
        return false;
    };

    kf::presentation::MainWindow window(services, dataError, retryDb);
    window.show();

    const int rc = app.exec();
    kf::infra::Logger::info(QStringLiteral("app"),
        QStringLiteral("KnowledgeFlow exited with code %1").arg(rc));
    return rc;
}
