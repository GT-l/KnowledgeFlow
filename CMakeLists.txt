cmake_minimum_required(VERSION 3.21)

project(KnowledgeFlow VERSION 0.1.5 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 自动 moc/uic/rcc（AUTOUIC 暂未用到，先只开 moc）
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC OFF)

# --- 警告基线（ENGINEERING_RULES：CI 门禁必须 0 warning） ---
if(MSVC)
    add_compile_options(/W4 /permissive-)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# 出口设置：统一到出口头文件再开（A01 尚无导出类）
# set(CMAKE_CXX_VISIBILITY_PRESET hidden)

# ---------------------------------------------------------------
# kf_core：Domain + Application + Infrastructure（无 GUI 依赖）
# ---------------------------------------------------------------
add_library(kf_core STATIC
    src/Domain/AppError.h
    src/Domain/AppPaths.h
    src/Domain/AppPaths.cpp
    src/Domain/CancellationToken.h
    src/Domain/Curriculum.h
    src/Domain/TeachingStrategy.h
    src/Domain/TeachingStrategy.cpp
    src/Domain/LessonProgress.h
    src/Domain/Exercise.h
    src/Domain/LearningLoop.h
    src/Domain/Acquisition.h
    src/Domain/Discovery.h
    src/Domain/Llm.h
    src/Domain/Parsing.h
    src/Domain/Nlp.h
    src/Domain/Knowledge.h
    src/Domain/KnowledgeCard.h
    src/Domain/KnowledgeCard.cpp
    src/Domain/StudyPlan.h
    src/Domain/StudyPlan.cpp
    src/Domain/StudySession.h
    src/Domain/Question.h
    src/Domain/Stats.h
    src/Domain/Evaluation.h
    src/Domain/Evaluation.cpp
    src/Domain/Dedup.h
    src/Domain/Classification.h
    src/Domain/Relation.h
    src/Domain/DependencyGraph.h
    src/Domain/Effort.h
    src/Domain/Review.h
    src/Domain/Mastery.h
    src/Domain/AdaptivePlan.h
    src/Domain/QuizComposition.h
    src/Domain/Analysis.h
    src/Domain/Pacing.h
    src/Domain/CrossSubject.h
    src/Domain/LearningPath.h
    src/Domain/Exam.h
    src/Domain/Report.h
    src/Domain/Backup.h
    src/Domain/Sync.h
    src/Domain/Import.h
    src/Domain/Subject.h
    src/Application/SubjectService.h
    src/Application/SubjectService.cpp
    src/Application/CollectResourcesUseCase.h
    src/Application/CollectResourcesUseCase.cpp
    src/Application/AcquisitionJob.h
    src/Application/AcquisitionJob.cpp
    src/Application/AcquisitionService.h
    src/Application/AcquisitionService.cpp
    src/Application/TopicUnderstandingService.h
    src/Application/TopicUnderstandingService.cpp
    src/Application/QueryPlanner.h
    src/Application/QueryPlanner.cpp
    src/Application/DiscoveryPlanService.h
    src/Application/DiscoveryPlanService.cpp
    src/Application/CurriculumPlanner.h
    src/Application/CurriculumPlanner.cpp
    src/Application/CurriculumValidator.h
    src/Application/CurriculumValidator.cpp
    src/Application/TeachingQualityValidator.h
    src/Application/TeachingQualityValidator.cpp
    src/Application/CurriculumService.h
    src/Application/CurriculumService.cpp
    src/Application/CurriculumGenerationJob.h
    src/Application/CurriculumGenerationJob.cpp
    src/Application/ContentGenerationService.h
    src/Application/ContentGenerationService.cpp
    src/Application/KnowledgeCardBuilder.h
    src/Application/KnowledgeCardBuilder.cpp
    src/Application/StarterCourse.h
    src/Application/StarterCourse.cpp
    src/Application/ContentGenerationJob.h
    src/Application/ContentGenerationJob.cpp
    src/Application/GenerationOrchestrator.h
    src/Application/GenerationOrchestrator.cpp
    src/Application/GenerationOrchestratorJob.h
    src/Application/GenerationOrchestratorJob.cpp
    src/Infrastructure/GenerationTaskRepository.h
    src/Infrastructure/GenerationTaskRepository.cpp
    src/Domain/GenerationTask.h
    src/Application/ProviderRegistry.h
    src/Application/ProviderRegistry.cpp
    src/Application/SearchFusion.h
    src/Application/SearchFusion.cpp
    src/Application/DiscoveryControl.h
    src/Application/KnowledgeCandidateExtractor.h
    src/Application/KnowledgeCandidateExtractor.cpp
    src/Application/KnowledgeDiscoveryEngine.h
    src/Application/KnowledgeDiscoveryEngine.cpp
    src/Application/KnowledgeDiscoveryJob.h
    src/Application/KnowledgeDiscoveryJob.cpp
    src/Application/LessonGenerationJob.h
    src/Application/LessonGenerationJob.cpp
    src/Application/KnowledgeTreeBuilder.h
    src/Application/KnowledgeTreeBuilder.cpp
    src/Application/DiscoveryRelationInferrer.h
    src/Application/DiscoveryRelationInferrer.cpp
    src/Application/CoverageService.h
    src/Application/CoverageService.cpp
    src/Application/DiscoveryRuntime.h
    src/Application/DiscoveryRuntime.cpp
    src/Infrastructure/CoverageRepository.h
    src/Infrastructure/CoverageRepository.cpp
    src/Application/ParseResourcesUseCase.h
    src/Application/ParseResourcesUseCase.cpp
    src/Application/BuildKnowledgeCandidatesUseCase.h
    src/Application/BuildKnowledgeCandidatesUseCase.cpp
    src/Application/KnowledgeService.h
    src/Application/KnowledgeService.cpp
    src/Application/StudyPlanService.h
    src/Application/StudyPlanService.cpp
    src/Application/LessonProgressService.h
    src/Application/LessonProgressService.cpp
    src/Application/ExerciseService.h
    src/Application/ExerciseService.cpp
    src/Application/LearningLoopService.h
    src/Application/LearningLoopService.cpp
    src/Application/LearningService.h
    src/Application/LearningService.cpp
    src/Application/LearningContentService.h
    src/Application/LearningContentService.cpp
    src/Application/QuizService.h
    src/Application/QuizService.cpp
    src/Application/StatsService.h
    src/Application/StatsService.cpp
    src/Application/DuplicateService.h
    src/Application/DuplicateService.cpp
    src/Application/ClassificationService.h
    src/Application/ClassificationService.cpp
    src/Application/RelationService.h
    src/Application/RelationService.cpp
    src/Application/DependencyService.h
    src/Application/DependencyService.cpp
    src/Application/EffortService.h
    src/Application/EffortService.cpp
    src/Application/ReviewService.h
    src/Application/ReviewService.cpp
    src/Application/MasteryService.h
    src/Application/MasteryService.cpp
    src/Application/AdaptivePlanService.h
    src/Application/AdaptivePlanService.cpp
    src/Application/QuizCompositionService.h
    src/Application/QuizCompositionService.cpp
    src/Application/AnalysisService.h
    src/Application/AnalysisService.cpp
    src/Application/PacingService.h
    src/Application/PacingService.cpp
    src/Application/SubjectGuard.h
    src/Application/CrossSubjectService.h
    src/Application/CrossSubjectService.cpp
    src/Application/ImportService.h
    src/Application/ImportService.cpp
    src/Application/LearningPathService.h
    src/Application/LearningPathService.cpp
    src/Application/ExamService.h
    src/Application/ExamService.cpp
    src/Application/ReportService.h
    src/Application/ReportService.cpp
    src/Application/BackupService.h
    src/Application/BackupService.cpp
    src/Infrastructure/Config.h
    src/Infrastructure/Config.cpp
    src/Infrastructure/Database.h
    src/Infrastructure/Database.cpp
    src/Infrastructure/DataQualityAudit.h
    src/Infrastructure/DataQualityAudit.cpp
    src/Infrastructure/EvaluationMetrics.h
    src/Infrastructure/EvaluationMetrics.cpp
    src/Infrastructure/TermNormalizer.h
    src/Infrastructure/TermNormalizer.cpp
    src/Infrastructure/TextSimilarity.h
    src/Infrastructure/TextSimilarity.cpp
    src/Infrastructure/DuplicateDetector.h
    src/Infrastructure/DuplicateDetector.cpp
    src/Infrastructure/DuplicateRepository.h
    src/Infrastructure/DuplicateRepository.cpp
    src/Infrastructure/KnowledgeVectorizer.h
    src/Infrastructure/KnowledgeVectorizer.cpp
    src/Infrastructure/KnowledgeClusterer.h
    src/Infrastructure/KnowledgeClusterer.cpp
    src/Infrastructure/ClassificationRepository.h
    src/Infrastructure/ClassificationRepository.cpp
    src/Infrastructure/RelationExtractor.h
    src/Infrastructure/RelationExtractor.cpp
    src/Infrastructure/RelationRepository.h
    src/Infrastructure/RelationRepository.cpp
    src/Infrastructure/DependencyGraphBuilder.h
    src/Infrastructure/DependencyGraphBuilder.cpp
    src/Infrastructure/EffortEstimator.h
    src/Infrastructure/EffortEstimator.cpp
    src/Infrastructure/EffortRepository.h
    src/Infrastructure/EffortRepository.cpp
    src/Infrastructure/Sm2Scheduler.h
    src/Infrastructure/Sm2Scheduler.cpp
    src/Infrastructure/ReviewRepository.h
    src/Infrastructure/ReviewRepository.cpp
    src/Infrastructure/MasteryCalculator.h
    src/Infrastructure/MasteryCalculator.cpp
    src/Infrastructure/MasteryRepository.h
    src/Infrastructure/MasteryRepository.cpp
    src/Infrastructure/AdaptivePlanBuilder.h
    src/Infrastructure/AdaptivePlanBuilder.cpp
    src/Infrastructure/QuizComposer.h
    src/Infrastructure/QuizComposer.cpp
    src/Infrastructure/QuizPaperRepository.h
    src/Infrastructure/QuizPaperRepository.cpp
    src/Infrastructure/AnalysisRepository.h
    src/Infrastructure/AnalysisRepository.cpp
    src/Infrastructure/PacingSignalCollector.h
    src/Infrastructure/PacingSignalCollector.cpp
    src/Infrastructure/PacingEvaluator.h
    src/Infrastructure/PacingEvaluator.cpp
    src/Infrastructure/PacingRepository.h
    src/Infrastructure/PacingRepository.cpp
    src/Infrastructure/SubjectAccess.h
    src/Infrastructure/SubjectAccess.cpp
    src/Infrastructure/FileTypeDetector.h
    src/Infrastructure/FileTypeDetector.cpp
    src/Infrastructure/PlainTextParser.h
    src/Infrastructure/PlainTextParser.cpp
    src/Infrastructure/DeflateDecoder.h
    src/Infrastructure/DeflateDecoder.cpp
    src/Infrastructure/PdfTextExtractor.h
    src/Infrastructure/PdfTextExtractor.cpp
    src/Infrastructure/PdfDocumentParser.h
    src/Infrastructure/PdfDocumentParser.cpp
    src/Infrastructure/ZipArchive.h
    src/Infrastructure/ZipArchive.cpp
    src/Infrastructure/MarkupDocumentParser.h
    src/Infrastructure/MarkupDocumentParser.cpp
    src/Infrastructure/DocxTextExtractor.h
    src/Infrastructure/DocxTextExtractor.cpp
    src/Infrastructure/EpubTextExtractor.h
    src/Infrastructure/EpubTextExtractor.cpp
    src/Infrastructure/LearningPathBuilder.h
    src/Infrastructure/LearningPathBuilder.cpp
    src/Infrastructure/LearningPathRepository.h
    src/Infrastructure/LearningPathRepository.cpp
    src/Infrastructure/ExamRepository.h
    src/Infrastructure/ExamRepository.cpp
    src/Infrastructure/ReportExporter.h
    src/Infrastructure/ReportExporter.cpp
    src/Infrastructure/SyncConflictResolver.h
    src/Infrastructure/SyncConflictResolver.cpp
    src/Infrastructure/SyncQueue.h
    src/Infrastructure/SyncQueue.cpp
    src/Infrastructure/ImportRepository.h
    src/Infrastructure/ImportRepository.cpp
    src/Infrastructure/Logger.h
    src/Infrastructure/Logger.cpp
    src/Infrastructure/SubjectRepository.h
    src/Infrastructure/SubjectRepository.cpp
    src/Infrastructure/HttpFetcher.h
    src/Infrastructure/HttpFetcher.cpp
    src/Infrastructure/ProviderHttp.h
    src/Infrastructure/ProviderHttp.cpp
    src/Infrastructure/RobotsTxtCache.h
    src/Infrastructure/RobotsTxtCache.cpp
    src/Infrastructure/WikipediaSearchProvider.h
    src/Infrastructure/WikipediaSearchProvider.cpp
    src/Infrastructure/StackExchangeSearchProvider.h
    src/Infrastructure/StackExchangeSearchProvider.cpp
    src/Infrastructure/ArxivSearchProvider.h
    src/Infrastructure/ArxivSearchProvider.cpp
    src/Infrastructure/CrossrefSearchProvider.h
    src/Infrastructure/CrossrefSearchProvider.cpp
    src/Infrastructure/GitHubSearchProvider.h
    src/Infrastructure/GitHubSearchProvider.cpp
    src/Infrastructure/OfficialDocsSearchProvider.h
    src/Infrastructure/OfficialDocsSearchProvider.cpp
    src/Infrastructure/BraveSearchProvider.h
    src/Infrastructure/BraveSearchProvider.cpp
    src/Infrastructure/ResourceRepository.h
    src/Infrastructure/ResourceRepository.cpp
    src/Infrastructure/AcquisitionQueue.h
    src/Infrastructure/AcquisitionQueue.cpp
    src/Infrastructure/HtmlContentParser.h
    src/Infrastructure/HtmlContentParser.cpp
    src/Infrastructure/HtmlLinkExtractor.h
    src/Infrastructure/HtmlLinkExtractor.cpp
    src/Infrastructure/ChineseLexicon.h
    src/Infrastructure/ChineseLexicon.cpp
    src/Infrastructure/StopWordList.h
    src/Infrastructure/StopWordList.cpp
    src/Infrastructure/LanguageDetector.h
    src/Infrastructure/LanguageDetector.cpp
    src/Infrastructure/RuleTokenizer.h
    src/Infrastructure/RuleTokenizer.cpp
    src/Infrastructure/TermCorpusBuilder.h
    src/Infrastructure/TermCorpusBuilder.cpp
    src/Infrastructure/TfidfTermExtractor.h
    src/Infrastructure/TfidfTermExtractor.cpp
    src/Infrastructure/TextRankTermExtractor.h
    src/Infrastructure/TextRankTermExtractor.cpp
    src/Infrastructure/HybridTermExtractor.h
    src/Infrastructure/HybridTermExtractor.cpp
    src/Infrastructure/KnowledgeRepository.h
    src/Infrastructure/KnowledgeRepository.cpp
    src/Infrastructure/DiscoveryRepository.h
    src/Infrastructure/DiscoveryRepository.cpp
    src/Infrastructure/CurriculumRepository.h
    src/Infrastructure/CurriculumRepository.cpp
    src/Infrastructure/LessonProgressRepository.h
    src/Infrastructure/LessonProgressRepository.cpp
    src/Infrastructure/ExerciseRepository.h
    src/Infrastructure/ExerciseRepository.cpp
    src/Infrastructure/LearningLoopRepository.h
    src/Infrastructure/LearningLoopRepository.cpp
    src/Infrastructure/DomainProfileStore.h
    src/Infrastructure/DomainProfileStore.cpp
    src/Infrastructure/NullSemanticEnhancer.h
    src/Infrastructure/NullSemanticEnhancer.cpp
    src/Infrastructure/OpenAiCompatibleEnhancer.h
    src/Infrastructure/OpenAiCompatibleEnhancer.cpp
    src/Infrastructure/LlmConfigStore.h
    src/Infrastructure/LlmConfigStore.cpp
    src/Infrastructure/NetworkProxy.h
    src/Infrastructure/NetworkProxy.cpp
    resources/kf_resources.qrc
    src/Infrastructure/PlanRepository.h
    src/Infrastructure/PlanRepository.cpp
    src/Infrastructure/StudyRecordRepository.h
    src/Infrastructure/StudyRecordRepository.cpp
    src/Infrastructure/QuestionRepository.h
    src/Infrastructure/QuestionRepository.cpp
)
target_include_directories(kf_core PUBLIC src)
find_package(Qt6 REQUIRED COMPONENTS Core Sql Network Concurrent Gui)
# C06：QPdfWriter 属于 QtGui（无需 QtPdf 模块），用于零依赖 PDF 报告导出。
target_link_libraries(kf_core PUBLIC Qt6::Core Qt6::Sql Qt6::Network Qt6::Concurrent Qt6::Gui)

# ---------------------------------------------------------------
# kf_presentation：Presentation 层（Widgets，静态库便于 UI 测试复用）
# ---------------------------------------------------------------
add_library(kf_presentation STATIC
    src/Presentation/Theme.h
    src/Presentation/Theme.cpp
    src/Presentation/UiKit.h
    src/Presentation/UiKit.cpp
    src/Presentation/MainWindow.h
    src/Presentation/MainWindow.cpp
    src/Presentation/pages/HomePage.h
    src/Presentation/pages/HomePage.cpp
    src/Presentation/pages/ImportPage.h
    src/Presentation/pages/ImportPage.cpp
    src/Presentation/pages/AcquisitionPage.h
    src/Presentation/pages/AcquisitionPage.cpp
    src/Presentation/pages/LearningPathPage.h
    src/Presentation/pages/LearningPathPage.cpp
    src/Presentation/pages/KnowledgePage.h
    src/Presentation/pages/KnowledgePage.cpp
    src/Presentation/pages/DependencyPage.h
    src/Presentation/pages/DependencyPage.cpp
    src/Presentation/pages/QuizPage.h
    src/Presentation/pages/QuizPage.cpp
    src/Presentation/pages/ExamPage.h
    src/Presentation/pages/ExamPage.cpp
    src/Presentation/pages/MyLearningPage.h
    src/Presentation/pages/MyLearningPage.cpp
    src/Presentation/pages/PlanPage.h
    src/Presentation/pages/PlanPage.cpp
    src/Presentation/pages/TodayPage.h
    src/Presentation/pages/TodayPage.cpp
    src/Presentation/widgets/LearningContentPanel.h
    src/Presentation/widgets/LearningContentPanel.cpp
    src/Presentation/widgets/SectionCard.h
    src/Presentation/widgets/SectionCard.cpp
    src/Presentation/pages/WrongPage.h
    src/Presentation/pages/WrongPage.cpp
    src/Presentation/pages/StatsPage.h
    src/Presentation/pages/StatsPage.cpp
    src/Presentation/pages/ReportPage.h
    src/Presentation/pages/ReportPage.cpp
    src/Presentation/pages/SettingsPage.h
    src/Presentation/pages/SettingsPage.cpp
    src/Presentation/pages/StudySessionPage.h
    src/Presentation/pages/StudySessionPage.cpp
    src/Presentation/pages/ActivityHeatmap.h
    src/Presentation/pages/ActivityHeatmap.cpp
    src/Presentation/pages/DependencyGraphView.h
    src/Presentation/pages/DependencyGraphView.cpp
    src/Presentation/pages/SubjectsPage.h
    src/Presentation/pages/SubjectsPage.cpp
    src/Presentation/dialogs/SubjectDialog.h
    src/Presentation/dialogs/SubjectDialog.cpp
)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
target_link_libraries(kf_presentation PUBLIC kf_core Qt6::Widgets)
# Windows：DwmSetWindowAttribute 用于浅色标题栏，需链接 dwmapi。
if(WIN32)
    target_link_libraries(kf_presentation PUBLIC dwmapi)
endif()

# ---------------------------------------------------------------
# knowledgeflow：可执行
# ---------------------------------------------------------------
# 应用图标（窗口/Dock/任务栏 + 安装包）：ICNS 供 macOS bundle，ICO 供 Windows RC。
# 注意：KF_ICON_ICNS 必须在 add_executable 之前定义并列为源文件，
# MACOSX_PACKAGE_LOCATION 才会把它拷进 bundle 的 Resources。
set(KF_ICON_ICNS "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/appicon.icns")
set(KF_ICON_ICO  "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/appicon.ico")
set_source_files_properties(${KF_ICON_ICNS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

# WIN32：Windows 使用 GUI 子系统，避免双击便携包时额外弹出黑色控制台（用户反馈的「启动窗」）。
# MACOSX_BUNDLE：macOS 打包为 .app；两者可同时使用，不影响 macOS/Windows 之外的平台。
add_executable(knowledgeflow WIN32 MACOSX_BUNDLE
    src/Presentation/main.cpp
    ${KF_ICON_ICNS}
    $<$<PLATFORM_ID:Windows>:${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/appicon.rc>
)
target_link_libraries(knowledgeflow PRIVATE kf_presentation Qt6::Widgets)

# Bundle / 版本信息（发包用）
set_target_properties(knowledgeflow PROPERTIES
    OUTPUT_NAME "KnowledgeFlow"
    MACOSX_BUNDLE_BUNDLE_NAME "KnowledgeFlow"
    MACOSX_BUNDLE_GUI_IDENTIFIER "cn.immerzu.knowledgeflow"
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE_ICON_FILE "appicon.icns"
)

# macOS Bundle 信息（Windows RC 版本资源留给 A13 前置批次）
if(APPLE)
    set_target_properties(knowledgeflow PROPERTIES
        MACOSX_BUNDLE_BUNDLE_NAME "KnowledgeFlow"
        MACOSX_BUNDLE_GUI_IDENTIFIER "cn.immerzu.knowledgeflow"
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION})
endif()

# ---------------------------------------------------------------
# kf_tests：冒烟测试（Qt Test + CTest）
# ---------------------------------------------------------------
enable_testing()
find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(kf_tests
    src/tests/test_smoke.cpp
)
target_link_libraries(kf_tests PRIVATE kf_core Qt6::Test Qt6::Widgets)

add_test(NAME kf_smoke COMMAND kf_tests)

# ---------------------------------------------------------------
# kf_db_tests：数据库层测试（A02）
# ---------------------------------------------------------------
add_executable(kf_db_tests
    src/tests/test_database.cpp
)
target_link_libraries(kf_db_tests PRIVATE kf_core Qt6::Test)

add_test(NAME kf_database COMMAND kf_db_tests)

# ---------------------------------------------------------------
# kf_ui_tests：主窗口导航（A03）
# ---------------------------------------------------------------
add_executable(kf_ui_tests
    src/tests/test_ui.cpp
)
target_link_libraries(kf_ui_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets)

add_test(NAME kf_ui COMMAND kf_ui_tests)

# ---------------------------------------------------------------
# kf_subject_tests：主题管理用例与页面（A04）
# ---------------------------------------------------------------
add_executable(kf_subject_tests
    src/tests/test_subjects.cpp
)
target_link_libraries(kf_subject_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets)

add_test(NAME kf_subjects COMMAND kf_subject_tests)

# ---------------------------------------------------------------
# kf_acquisition_tests：A05 网络采集管线（本地 fixture 服务，不访问外网）
# ---------------------------------------------------------------
add_executable(kf_acquisition_tests
    src/tests/test_acquisition.cpp
)
target_link_libraries(kf_acquisition_tests PRIVATE kf_core Qt6::Test Qt6::Network Qt6::Concurrent)

add_test(NAME kf_acquisition COMMAND kf_acquisition_tests)

# ---------------------------------------------------------------
# kf_acquisition_service_tests：E04 联网获取知识链路
# （Wikipedia 搜索 → 抓取所选 → 清洗解析 → 候选知识点；本地 fixture，不访问外网）
# ---------------------------------------------------------------
add_executable(kf_acquisition_service_tests
    src/tests/test_acquisition_service.cpp
)
target_link_libraries(kf_acquisition_service_tests PRIVATE kf_core Qt6::Test Qt6::Network Qt6::Sql)

add_test(NAME kf_acquisition_service COMMAND kf_acquisition_service_tests)

# ---------------------------------------------------------------
# kf_discovery_repo_tests：E11-A 知识发现基础设施（schema v20 + DiscoveryRepository）
# ---------------------------------------------------------------
add_executable(kf_discovery_repo_tests
    src/tests/test_discovery_repo.cpp
)
target_link_libraries(kf_discovery_repo_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_discovery_repo COMMAND kf_discovery_repo_tests)

# ---------------------------------------------------------------
# kf_discovery_understanding_tests：E11-B 主题理解、关键词扩展与查询规划
# （8 领域包数据驱动 + 通用维度模板 + 可选 LLM 端口 + 查询预算/去重/来源适配）
# ---------------------------------------------------------------
add_executable(kf_discovery_understanding_tests
    src/tests/test_discovery_understanding.cpp
)
target_link_libraries(kf_discovery_understanding_tests PRIVATE kf_core Qt6::Test)

add_test(NAME kf_discovery_understanding COMMAND kf_discovery_understanding_tests)

# ---------------------------------------------------------------
# kf_discovery_sources_tests：E11-C 多来源 Provider 架构
# （Provider 本地 fixture 解析/重试/取消/配额 + 注册表 + 多来源隔离 + robots）
# ---------------------------------------------------------------
add_executable(kf_discovery_sources_tests
    src/tests/test_discovery_sources.cpp
)
target_link_libraries(kf_discovery_sources_tests PRIVATE kf_core Qt6::Test Qt6::Network Qt6::Sql)

add_test(NAME kf_discovery_sources COMMAND kf_discovery_sources_tests)

# ---------------------------------------------------------------
# kf_discovery_engine_tests：E11-E 递归式知识发现引擎
# （BFS/优先级/预算停止/候选提取/断点续跑/取消保留/用户数据保护）
# ---------------------------------------------------------------
add_executable(kf_discovery_engine_tests
    src/tests/test_discovery_engine.cpp
)
target_link_libraries(kf_discovery_engine_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_discovery_engine COMMAND kf_discovery_engine_tests)

# ---------------------------------------------------------------
# kf_discovery_relations_tests：E11-F 知识分类、关系推理与树构建（v21）
# ---------------------------------------------------------------
add_executable(kf_discovery_relations_tests
    src/tests/test_discovery_relations.cpp
)
target_link_libraries(kf_discovery_relations_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_discovery_relations COMMAND kf_discovery_relations_tests)

# ---------------------------------------------------------------
# kf_discovery_coverage_tests：E11-G 估计覆盖度评估与知识缺口（v22）
# ---------------------------------------------------------------
add_executable(kf_discovery_coverage_tests
    src/tests/test_discovery_coverage.cpp
)
target_link_libraries(kf_discovery_coverage_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_discovery_coverage COMMAND kf_discovery_coverage_tests)

# ---------------------------------------------------------------
# kf_discovery_llm_tests：E11-H 可选 LLM 增强与无 AI 降级（本地 fixture）
# ---------------------------------------------------------------
add_executable(kf_discovery_llm_tests
    src/tests/test_discovery_llm.cpp
)
target_link_libraries(kf_discovery_llm_tests PRIVATE kf_core Qt6::Test Qt6::Sql Qt6::Network)

add_test(NAME kf_discovery_llm COMMAND kf_discovery_llm_tests)

# ---------------------------------------------------------------
# kf_discovery_async_tests：E11-I 异步发现任务、暂停/继续/取消与断点续跑
# ---------------------------------------------------------------
add_executable(kf_discovery_async_tests
    src/tests/test_discovery_async.cpp
)
target_link_libraries(kf_discovery_async_tests PRIVATE kf_core Qt6::Test Qt6::Sql Qt6::Concurrent)

add_test(NAME kf_discovery_async COMMAND kf_discovery_async_tests)

# ---------------------------------------------------------------
# kf_parsing_tests：A06 正文解析与内容清洗（固定 HTML fixture）
# ---------------------------------------------------------------
add_executable(kf_parsing_tests
    src/tests/test_parsing.cpp
)
target_link_libraries(kf_parsing_tests PRIVATE kf_core Qt6::Test Qt6::Network)

add_test(NAME kf_parsing COMMAND kf_parsing_tests)

# ---------------------------------------------------------------
# kf_nlp_tests：A07 分词 / 停用词 / 术语抽取 / 候选知识点（固定样本集）
# ---------------------------------------------------------------
add_executable(kf_nlp_tests
    src/tests/test_nlp.cpp
)
target_link_libraries(kf_nlp_tests PRIVATE kf_core Qt6::Test)

add_test(NAME kf_nlp COMMAND kf_nlp_tests)

# ---------------------------------------------------------------
# kf_knowledge_tests：A08 知识树整理、持久化与来源查看
# ---------------------------------------------------------------
add_executable(kf_knowledge_tests
    src/tests/test_knowledge.cpp
)
target_link_libraries(kf_knowledge_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets)

add_test(NAME kf_knowledge COMMAND kf_knowledge_tests)

# ---------------------------------------------------------------
# kf_plan_tests：A09 学习计划生成 V1（核心逻辑 + 持久化 + 边界）
# ---------------------------------------------------------------
add_executable(kf_plan_tests
    src/tests/test_plan.cpp
)
target_link_libraries(kf_plan_tests PRIVATE kf_core Qt6::Test)

add_test(NAME kf_plan COMMAND kf_plan_tests)

# ---------------------------------------------------------------
# kf_learning_tests：A10 每日学习与学习记录
# ---------------------------------------------------------------
add_executable(kf_learning_tests
    src/tests/test_learning.cpp
)
target_link_libraries(kf_learning_tests PRIVATE kf_core Qt6::Test)

add_test(NAME kf_learning COMMAND kf_learning_tests)

# ---------------------------------------------------------------
# kf_quiz_tests：A11 题库与随堂测试
# ---------------------------------------------------------------
add_executable(kf_quiz_tests
    src/tests/test_quiz.cpp
)
target_link_libraries(kf_quiz_tests PRIVATE kf_core Qt6::Test)

add_test(NAME kf_quiz COMMAND kf_quiz_tests)

# ---------------------------------------------------------------
# kf_stats_tests：A12 错题本与学习统计
# ---------------------------------------------------------------
add_executable(kf_stats_tests
    src/tests/test_stats.cpp
)
target_link_libraries(kf_stats_tests PRIVATE kf_core Qt6::Test)

add_test(NAME kf_stats COMMAND kf_stats_tests)

# ---------------------------------------------------------------
# kf_integration_tests：A13 阶段一端到端集成
# ---------------------------------------------------------------
add_executable(kf_integration_tests
    src/tests/test_integration.cpp
)
target_link_libraries(kf_integration_tests PRIVATE kf_core Qt6::Test)

add_test(NAME kf_integration COMMAND kf_integration_tests)

# ---------------------------------------------------------------
# kf_evaluation_tests：B00 数据与算法评估基线
# ---------------------------------------------------------------
add_executable(kf_evaluation_tests
    src/tests/test_evaluation.cpp
)
target_link_libraries(kf_evaluation_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_evaluation COMMAND kf_evaluation_tests)

# ---------------------------------------------------------------
# kf_dedup_tests：B01 术语归一、相似度、重复候选与人工审核
# ---------------------------------------------------------------
add_executable(kf_dedup_tests
    src/tests/test_dedup.cpp
    src/tests/EvaluationSample.h
)
target_link_libraries(kf_dedup_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_dedup COMMAND kf_dedup_tests)

# ---------------------------------------------------------------
# kf_classification_tests：B02 文档向量、聚类、分类建议与人工确认
# ---------------------------------------------------------------
add_executable(kf_classification_tests
    src/tests/test_classification.cpp
)
target_link_libraries(kf_classification_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_classification COMMAND kf_classification_tests)

# ---------------------------------------------------------------
# kf_relation_tests：B03 知识关系抽取、证据与人工审核
# ---------------------------------------------------------------
add_executable(kf_relation_tests
    src/tests/test_relation.cpp
)
target_link_libraries(kf_relation_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_relation COMMAND kf_relation_tests)

# ---------------------------------------------------------------
# kf_dependency_tests：B04 依赖图准入、环检测、拓扑排序与分层布局
# ---------------------------------------------------------------
add_executable(kf_dependency_tests
    src/tests/test_dependency.cpp
)
target_link_libraries(kf_dependency_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_dependency COMMAND kf_dependency_tests)


# ---------------------------------------------------------------
# kf_effort_tests：B05 难度与工作量评估（特征 / 单调性 / 不确定性 / 人工覆盖）
# ---------------------------------------------------------------
add_executable(kf_effort_tests
    src/tests/test_effort.cpp
)
target_link_libraries(kf_effort_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_effort COMMAND kf_effort_tests)

# ---------------------------------------------------------------
# kf_review_tests：B06 SM-2 复习引擎（间隔 / EF 下限 / 失败重置 / 到期队列）
# ---------------------------------------------------------------
add_executable(kf_review_tests
    src/tests/test_review.cpp
)
target_link_libraries(kf_review_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_review COMMAND kf_review_tests)

# ---------------------------------------------------------------
# kf_mastery_tests：B07 掌握度模型（证据不足 / 近期表现 / 衰减 / 薄弱项）
# ---------------------------------------------------------------
add_executable(kf_mastery_tests
    src/tests/test_mastery.cpp
)
target_link_libraries(kf_mastery_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_mastery COMMAND kf_mastery_tests)

# ---------------------------------------------------------------
# kf_adaptive_tests：B08 自适应计划 V2（依赖 / 掌握度 / 复习 / 预算 / 差异预览）
# ---------------------------------------------------------------
add_executable(kf_adaptive_tests
    src/tests/test_adaptive.cpp
)
target_link_libraries(kf_adaptive_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_adaptive COMMAND kf_adaptive_tests)

# ---------------------------------------------------------------
# kf_quizengine_tests：B09 组卷引擎（四种模式 / 覆盖率 / 难度蓝图 / 种子复现 / 缺口）
# ---------------------------------------------------------------
add_executable(kf_quizengine_tests
    src/tests/test_quizengine.cpp
)
target_link_libraries(kf_quizengine_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_quizengine COMMAND kf_quizengine_tests)

# ---------------------------------------------------------------
# kf_analysis_tests：B10 学习分析（热力图 / 正确率趋势 / 薄弱项 / 复习统计 + 真实页面）
# ---------------------------------------------------------------
add_executable(kf_analysis_tests
    src/tests/test_analysis.cpp
)
target_link_libraries(kf_analysis_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_analysis COMMAND kf_analysis_tests)

# ---------------------------------------------------------------
# kf_integration_phase2_tests：B11 阶段二整阶段集成（全链路 / 级联 / 隔离 / 重开）
# ---------------------------------------------------------------
add_executable(kf_integration_phase2_tests
    src/tests/test_integration_phase2.cpp
)
target_link_libraries(kf_integration_phase2_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_integration_phase2 COMMAND kf_integration_phase2_tests)

# ---------------------------------------------------------------
# kf_pacing_tests：B12 学习状态识别与动态调量（S1–S7 / 分类 / 落库 / 隔离）
# ---------------------------------------------------------------
add_executable(kf_pacing_tests
    src/tests/test_pacing.cpp
)
target_link_libraries(kf_pacing_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_pacing COMMAND kf_pacing_tests)

# ---------------------------------------------------------------
# kf_multi_tests：C00 多主题与数据隔离（隔离 / 受控跨主题引用 / 归档只读 / 当前主题）
# ---------------------------------------------------------------
add_executable(kf_multi_tests
    src/tests/test_multi.cpp
)
target_link_libraries(kf_multi_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_multi COMMAND kf_multi_tests)

# ---------------------------------------------------------------
# kf_import_tests：C01 本地文件导入框架（识别 / 状态机 / 失败原因 / 去重 / 复用 A06）
# ---------------------------------------------------------------
add_executable(kf_import_tests
    src/tests/test_import.cpp
)
target_link_libraries(kf_import_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_import COMMAND kf_import_tests)

# ---------------------------------------------------------------
# kf_import_formats_tests：C02 各格式的章节 / 段落 / 页码定位与来源追溯
# ---------------------------------------------------------------
add_executable(kf_import_formats_tests
    src/tests/test_import_formats.cpp
)
target_link_libraries(kf_import_formats_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_import_formats COMMAND kf_import_formats_tests)

# ---------------------------------------------------------------
# kf_import_docs_tests：C03 DOCX / EPUB 扩展格式导入
# ---------------------------------------------------------------
add_executable(kf_import_docs_tests
    src/tests/test_import_docs.cpp
)
target_link_libraries(kf_import_docs_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_import_docs COMMAND kf_import_docs_tests)

# ---------------------------------------------------------------
# kf_exam_ui_tests：D04 限时考试界面（开考 / 作答 / 交卷 / 超时 / 历史恢复）
# ---------------------------------------------------------------
add_executable(kf_exam_ui_tests
    src/tests/test_exam_ui.cpp
)
target_link_libraries(kf_exam_ui_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_exam_ui COMMAND kf_exam_ui_tests)

# ---------------------------------------------------------------
# kf_report_ui_tests：D04 学习报告与导出界面（预览 / 样本不足 / CSV/PDF）
# ---------------------------------------------------------------
add_executable(kf_report_ui_tests
    src/tests/test_report_ui.cpp
)
target_link_libraries(kf_report_ui_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_report_ui COMMAND kf_report_ui_tests)

# ---------------------------------------------------------------
# kf_learning_path_ui_tests：D03 学习路径界面（预览 / 保存快照 / 撤销 / 归档只读）
# ---------------------------------------------------------------
add_executable(kf_learning_path_ui_tests
    src/tests/test_learning_path_ui.cpp
)
target_link_libraries(kf_learning_path_ui_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_learning_path_ui COMMAND kf_learning_path_ui_tests)

# ---------------------------------------------------------------
# kf_import_ui_tests：D02 资料导入界面（服务接入 / 列表状态 / 重试 / 取消）
# ---------------------------------------------------------------
add_executable(kf_import_ui_tests
    src/tests/test_import_ui.cpp
)
target_link_libraries(kf_import_ui_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_import_ui COMMAND kf_import_ui_tests)

# ---------------------------------------------------------------
# kf_acquisition_ui_tests：E04 网络采集界面
# （搜索 / 全选 / 抓取并提取候选 / 候选进入知识体系 / 失败原因 / 归档只读）
# ---------------------------------------------------------------
add_executable(kf_acquisition_ui_tests
    src/tests/test_acquisition_ui.cpp
)
target_link_libraries(kf_acquisition_ui_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_acquisition_ui COMMAND kf_acquisition_ui_tests)

# ---------------------------------------------------------------
# kf_discovery_ui_tests：E11-J 知识发现界面（五区/计划/进度/树预览/手动干预/候选审核）
# ---------------------------------------------------------------
add_executable(kf_discovery_ui_tests
    src/tests/test_discovery_ui.cpp
)
target_link_libraries(kf_discovery_ui_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_discovery_ui COMMAND kf_discovery_ui_tests)

# ---------------------------------------------------------------
# kf_quick_discovery_tests：一步式知识发现验收（输入主题 → 自动生成知识体系）
# ---------------------------------------------------------------
add_executable(kf_quick_discovery_tests
    src/tests/test_quick_discovery.cpp
)
target_link_libraries(kf_quick_discovery_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_quick_discovery COMMAND kf_quick_discovery_tests)

# ---------------------------------------------------------------
# kf_learning_content_tests：今日学习内容（标题/内容/示例）与任务呈现（标题+预计时间）
# ---------------------------------------------------------------
add_executable(kf_learning_content_tests
    src/tests/test_learning_content.cpp
)
target_link_libraries(kf_learning_content_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_learning_content COMMAND kf_learning_content_tests)

# ---------------------------------------------------------------
# kf_discovery_benchmark_tests：E11-J 离线发现质量基准（C++ 21 节点 + 7 主题）
# ---------------------------------------------------------------
add_executable(kf_discovery_benchmark_tests
    src/tests/test_discovery_benchmark.cpp
)
target_link_libraries(kf_discovery_benchmark_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_discovery_benchmark COMMAND kf_discovery_benchmark_tests)

# ---------------------------------------------------------------
# kf_settings_tests：D01 设置页与备份/恢复界面（校验 / 预览 / 恢复到新文件）
# ---------------------------------------------------------------
add_executable(kf_settings_tests
    src/tests/test_settings.cpp
)
target_link_libraries(kf_settings_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)

add_test(NAME kf_settings COMMAND kf_settings_tests)

# ---------------------------------------------------------------
# kf_learningpath_tests：C04 个性化学习路径（目标 / 前置闭包 / 跳掌握 / 预览 / 撤销）
# ---------------------------------------------------------------
add_executable(kf_learningpath_tests
    src/tests/test_learningpath.cpp
)
target_link_libraries(kf_learningpath_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_learningpath COMMAND kf_learningpath_tests)

# ---------------------------------------------------------------
# kf_exam_tests：C05 限时考试与组卷（开考 / 交卷 / 超时 / 成绩分析 / 题库不足）
# ---------------------------------------------------------------
add_executable(kf_exam_tests
    src/tests/test_exam.cpp
)
target_link_libraries(kf_exam_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_exam COMMAND kf_exam_tests)

# ---------------------------------------------------------------
# kf_report_tests：C06 学习报告与导出（周期 / CSV 转义 / PDF / 数据一致性 / 空数据）
# ---------------------------------------------------------------
add_executable(kf_report_tests
    src/tests/test_report.cpp
)
target_link_libraries(kf_report_tests PRIVATE kf_core Qt6::Test Qt6::Sql Qt6::Gui)

add_test(NAME kf_report COMMAND kf_report_tests)

# ---------------------------------------------------------------
# kf_backup_tests：C07 备份与恢复（一致性快照 / 完整性校验 / 恢复演练 / 回滚）
# ---------------------------------------------------------------
add_executable(kf_backup_tests
    src/tests/test_backup.cpp
)
target_link_libraries(kf_backup_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_backup COMMAND kf_backup_tests)

# ---------------------------------------------------------------
# kf_sync_tests：C08 同步扩展设计（协议 / 版本向量 / 三方合并 / 离线队列）
# ---------------------------------------------------------------
add_executable(kf_sync_tests
    src/tests/test_sync.cpp
)
target_link_libraries(kf_sync_tests PRIVATE kf_core Qt6::Test)

add_test(NAME kf_sync COMMAND kf_sync_tests)

# ---------------------------------------------------------------
# kf_perf_tests：C09 性能回归护栏（优化前后数据 + 大数据量上界）
# ---------------------------------------------------------------
add_executable(kf_perf_tests
    src/tests/test_perf.cpp
)
target_link_libraries(kf_perf_tests PRIVATE kf_core Qt6::Test Qt6::Sql)

add_test(NAME kf_perf COMMAND kf_perf_tests)

# ---------------------------------------------------------------
# E12-B：课程体系 / QueryPlanner 接线 / 首屏性能预算
# ---------------------------------------------------------------
add_executable(kf_e12b_curriculum_tests
    src/tests/test_e12b_curriculum.cpp
)
target_link_libraries(kf_e12b_curriculum_tests PRIVATE kf_core Qt6::Test Qt6::Sql)
add_test(NAME kf_e12b_curriculum COMMAND kf_e12b_curriculum_tests)

add_executable(kf_e12b_query_planner_tests
    src/tests/test_e12b_query_planner.cpp
)
target_link_libraries(kf_e12b_query_planner_tests PRIVATE kf_core Qt6::Test Qt6::Sql)
add_test(NAME kf_e12b_query_planner COMMAND kf_e12b_query_planner_tests)

add_executable(kf_e12b_perf_tests
    src/tests/test_e12b_perf.cpp
)
target_link_libraries(kf_e12b_perf_tests PRIVATE kf_core Qt6::Test Qt6::Sql)
add_test(NAME kf_e12b_perf COMMAND kf_e12b_perf_tests)

# ---------------------------------------------------------------
# E12-C：知识体系 → 课程模块（依赖 DAG 排序）
# ---------------------------------------------------------------
add_executable(kf_e12c_curriculum_tests
    src/tests/test_e12c_curriculum_service.cpp
)
target_link_libraries(kf_e12c_curriculum_tests PRIVATE kf_core Qt6::Test Qt6::Sql)
add_test(NAME kf_e12c_curriculum COMMAND kf_e12c_curriculum_tests)

# ---------------------------------------------------------------
# E12-D：课程内容结构化（16 项教学章节 + 分领域模板 + 预生成/缓存）
# ---------------------------------------------------------------
add_executable(kf_e12d_content_generation_tests
    src/tests/test_e12d_content_generation.cpp
)
target_link_libraries(kf_e12d_content_generation_tests PRIVATE kf_core Qt6::Test Qt6::Sql)
add_test(NAME kf_e12d_content_generation COMMAND kf_e12d_content_generation_tests)

# ---------------------------------------------------------------
# E12-E：每日课程编排（课时级排课：new/practice/quiz/review）
# ---------------------------------------------------------------
add_executable(kf_e12e_curriculum_plan_tests
    src/tests/test_e12e_curriculum_plan.cpp
)
target_link_libraries(kf_e12e_curriculum_plan_tests PRIVATE kf_core Qt6::Test Qt6::Sql)
add_test(NAME kf_e12e_curriculum_plan COMMAND kf_e12e_curriculum_plan_tests)

# ---------------------------------------------------------------
# E12-F：独立沉浸式学习界面（真实计时 / 16 项章节导航 / 笔记）
# ---------------------------------------------------------------
add_executable(kf_e12f_study_session_tests
    src/tests/test_e12f_study_session.cpp
)
target_link_libraries(kf_e12f_study_session_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)
add_test(NAME kf_e12f_study_session COMMAND kf_e12f_study_session_tests)

# ---------------------------------------------------------------
# E12-G：练习、自测与结果反馈（六种题型 / 判分 / 错因 / 重学推荐）
# ---------------------------------------------------------------
add_executable(kf_e12g_exercise_tests
    src/tests/test_e12g_exercise.cpp
)
target_link_libraries(kf_e12g_exercise_tests PRIVATE kf_core Qt6::Test Qt6::Sql)
add_test(NAME kf_e12g_exercise COMMAND kf_e12g_exercise_tests)

# ---------------------------------------------------------------
# E12-H：掌握度、复习与自适应闭环（作答→掌握度→复习→重排→每日总结）
# ---------------------------------------------------------------
add_executable(kf_e12h_learning_loop_tests
    src/tests/test_e12h_learning_loop.cpp
)
target_link_libraries(kf_e12h_learning_loop_tests PRIVATE kf_core Qt6::Test Qt6::Sql)
add_test(NAME kf_e12h_learning_loop COMMAND kf_e12h_learning_loop_tests)

add_executable(kf_e12i_main_ia_tests
    src/tests/test_e12i_main_ia.cpp
)
target_link_libraries(kf_e12i_main_ia_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)
add_test(NAME kf_e12i_main_ia COMMAND kf_e12i_main_ia_tests)

# ---------------------------------------------------------------
# E12-J：全流程真实验收（端到端学习闭环 / 错题闭环 / 30 天模拟 / 紧凑窗口与降级）
# ---------------------------------------------------------------
add_executable(kf_e12j_acceptance_tests
    src/tests/test_e12j_acceptance.cpp
)
target_link_libraries(kf_e12j_acceptance_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)
add_test(NAME kf_e12j_acceptance COMMAND kf_e12j_acceptance_tests)

# ---------------------------------------------------------------
# E12-R-B：生产课程内容生成链路（唯一编排层 / 状态机 / 幂等 / 重试 / 恢复 / 无 AI 降级）
# ---------------------------------------------------------------
add_executable(kf_e12rb_production_chain_tests
    src/tests/test_e12r_b_production_chain.cpp
)
target_link_libraries(kf_e12rb_production_chain_tests PRIVATE kf_core Qt6::Test Qt6::Sql)
add_test(NAME kf_e12rb_production_chain COMMAND kf_e12rb_production_chain_tests)

add_executable(kf_e12rb_ui_e2e_tests
    src/tests/test_e12r_b_ui_e2e.cpp
)
target_link_libraries(kf_e12rb_ui_e2e_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)
add_test(NAME kf_e12rb_ui_e2e COMMAND kf_e12rb_ui_e2e_tests)

# ---------------------------------------------------------------
# E12-R-C：教学内容引擎（六类策略注册 / 动态模块 / 结构化 LLM 协议 / 质量验证 / 三主题质量）
# ---------------------------------------------------------------
add_executable(kf_e12rc_teaching_engine_tests
    src/tests/test_e12r_c_teaching_engine.cpp
)
target_link_libraries(kf_e12rc_teaching_engine_tests PRIVATE kf_core Qt6::Test Qt6::Sql)
add_test(NAME kf_e12rc_teaching_engine COMMAND kf_e12rc_teaching_engine_tests)

add_executable(kf_e12rd_curriculum_plan_tests
    src/tests/test_e12r_d_curriculum_plan.cpp
)
target_link_libraries(kf_e12rd_curriculum_plan_tests PRIVATE kf_core Qt6::Test Qt6::Sql)
add_test(NAME kf_e12rd_curriculum_plan COMMAND kf_e12rd_curriculum_plan_tests)

add_executable(kf_e12re_study_ui_tests
    src/tests/test_e12r_e_study_ui.cpp
)
target_link_libraries(kf_e12re_study_ui_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)
add_test(NAME kf_e12re_study_ui COMMAND kf_e12re_study_ui_tests)

add_executable(kf_e12rf_mastery_review_tests
    src/tests/test_e12r_f_mastery_review.cpp
)
target_link_libraries(kf_e12rf_mastery_review_tests PRIVATE kf_presentation Qt6::Test Qt6::Widgets Qt6::Sql)
add_test(NAME kf_e12rf_mastery_review COMMAND kf_e12rf_mastery_review_tests)

add_executable(kf_e12rg_final_acceptance_tests
    src/tests/test_e12r_g_final_acceptance.cpp
)
target_link_libraries(kf_e12rg_final_acceptance_tests PRIVATE kf_core Qt6::Test Qt6::Sql)
add_test(NAME kf_e12rg_final_acceptance COMMAND kf_e12rg_final_acceptance_tests)
