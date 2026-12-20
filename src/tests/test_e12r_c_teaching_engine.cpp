#include <QtTest/QtTest>

#include <QSqlQuery>
#include <QTemporaryDir>

#include <memory>

#include "Application/ContentGenerationService.h"
#include "Application/CurriculumService.h"
#include "Application/SubjectService.h"
#include "Application/TeachingQualityValidator.h"
#include "Domain/Curriculum.h"
#include "Domain/Llm.h"
#include "Domain/TeachingStrategy.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/SubjectRepository.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

namespace
{

/// Mock LLM：实现新结构协议，记录被调用的策略/模块键，返回可验证水印内容。
class FakeStructuredEnhancer : public ISemanticEnhancer
{
public:
    explicit FakeStructuredEnhancer(bool placeholder = false) : m_placeholder(placeholder) {}

    bool available() const override { return true; }
    QString name() const override { return QStringLiteral("mock-structured-llm"); }

    AppError enhanceTopic(const QString &, const QStringList &, TopicProfile *) const override
    {
        return AppError::ok();
    }
    AppError suggestDimensions(const TopicProfile &, QList<DiscoveryDimension> *) const override
    {
        return AppError::ok();
    }
    AppError suggestKeywords(const TopicProfile &, const QList<ExpandedKeyword> &,
                             QList<ExpandedKeyword> *) const override
    {
        return AppError::ok();
    }
    AppError summarize(const QString &, const QStringList &, QString *out) const override
    {
        if (out)
            *out = QStringLiteral("mock 摘要");
        return AppError::ok();
    }
    AppError suggestRelations(const QList<SemanticNodeRef> &,
                              QList<SemanticRelationSuggestion> *) const override
    {
        return AppError::ok();
    }

    AppError generateStructuredLesson(const QString &parentTopic, const QString &name,
                                      const QString &strategyKey,
                                      const QStringList &moduleKeys,
                                      const QString &hintText,
                                      StructuredLesson *out) const override
    {
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null out"));
        ++m_calls;
        m_strategyKey = strategyKey;
        m_moduleKeys = moduleKeys;
        m_topic = parentTopic;
        m_name = name;
        m_hint = hintText;

        StructuredLesson s;
        s.summary = QStringLiteral("【MOCK】%1 的概要").arg(name);
        s.knowledgeType = QStringLiteral("概念");
        for (const QString &key : moduleKeys)
        {
            if (m_placeholder && key == QStringLiteral("principle"))
                s.moduleContents.insert(key, QStringLiteral("TODO 占位内容"));
            else
                s.moduleContents.insert(
                    key, QStringLiteral("【MOCK-%1】围绕「%2」的模型生成内容：它解释了核心机制，"
                                        "给出可验证的示例与适用条件，并说明常见错误。")
                             .arg(key.toUpper(), name));
        }
        *out = s;
        return AppError::ok();
    }

    int calls() const { return m_calls; }
    QString strategyKey() const { return m_strategyKey; }
    QStringList moduleKeys() const { return m_moduleKeys; }
    QString topic() const { return m_topic; }
    QString lessonName() const { return m_name; }

private:
    bool m_placeholder = false;
    mutable int m_calls = 0;
    mutable QString m_strategyKey;
    mutable QStringList m_moduleKeys;
    mutable QString m_topic;
    mutable QString m_name;
    mutable QString m_hint;
};

QString richContent(const QString &topic, const QString &title)
{
    if (topic.contains(QStringLiteral("Python")))
    {
        return QStringLiteral(
                   "%1 是 Python 编程中的核心概念，用于组织可复用的逻辑并处理输入输出。\n"
                   "核心原理：%1 通过函数参数与返回值把一段计算封装起来，调用时按参数顺序传值，"
                   "函数体内的局部变量在返回后释放，从而避免重复代码并隔离状态。\n"
                   "```python\ndef %1(value):\n    return value * 2\nprint(%1(21))\n```\n"
                   "使用时注意：可变默认参数不要共享；异常要在调用处处理；留意缩进与作用域。")
            .arg(title);
    }
    if (topic.contains(QStringLiteral("机器学习")))
    {
        return QStringLiteral(
                   "%1 是机器学习中的核心概念，用于从数据中学习规律并预测未知样本。\n"
                   "核心原理：%1 通过定义损失函数衡量预测与真实标签的差距，再用梯度下降迭代更新模型参数，"
                   "使损失逐渐减小；训练时需要划分训练集与验证集，避免过拟合。\n"
                   "```python\nfrom sklearn.linear_model import LogisticRegression\n"
                   "model = LogisticRegression()\nmodel.fit(X_train, y_train)\nprint(model.score(X_val, y_val))\n```\n"
                   "使用时注意：特征要先标准化；类别不平衡要调整评估指标；不要用测试集调参。")
            .arg(title);
    }
    return QStringLiteral(
               "%1 是 C++ 编程中的核心概念，用于在对象作用域结束时自动管理资源并避免内存泄漏。\n"
               "核心原理：%1 通过 RAII（资源获取即初始化）把资源生命周期绑定到对象上，"
               "对象析构时自动释放持有的资源，从而避免忘记释放或异常路径下的泄漏。\n"
               "```cpp\n#include <memory>\nint main() { std::unique_ptr<int> p(new int(42)); return *p; }\n```\n"
               "使用时注意：不要手动释放同一资源；传入函数时留意所有权是否转移；多线程共享时保证访问安全。")
        .arg(title);
}

struct Fx
{
    QTemporaryDir dir;
    std::unique_ptr<Database> db;

    bool open(const QString &tag)
    {
        if (!dir.isValid())
            return false;
        db = std::make_unique<Database>(QStringLiteral("e12rc-%1").arg(tag));
        return db->open(dir.path() + QStringLiteral("/%1.db").arg(tag)).isOk();
    }

    qint64 newSubject(const QString &name)
    {
        qint64 id = 0;
        if (!SubjectService(*db).create(name, QString(), QString(), &id).isOk())
            return 0;
        return id;
    }

    qint64 addNode(qint64 subjectId, const QString &name, const QString &description,
                   const QString &content)
    {
        KnowledgeCandidate candidate;
        candidate.name = name;
        candidate.summary = description;
        candidate.score = 0.5;
        candidate.confidence = 0.5;
        candidate.algorithm = QStringLiteral("fixture");
        candidate.algorithmVersion = QStringLiteral("v1");
        qint64 id = 0;
        if (!KnowledgeRepository(*db).upsertCandidate(subjectId, candidate, nullptr, &id).isOk())
            return 0;
        QSqlQuery q(db->acquireForCurrentThread());
        if (!q.prepare(QStringLiteral("UPDATE knowledge_points SET description=?,content=? WHERE id=?")))
            return 0;
        q.addBindValue(description);
        q.addBindValue(content);
        q.addBindValue(id);
        if (!q.exec())
            return 0;
        return id;
    }

    bool buildCourse(qint64 subjectId, QList<qint64> *lessonIds)
    {
        CurriculumService service(*db);
        QList<ModuleDraft> modules;
        if (!service.preview(subjectId, {}, &modules).isOk())
            return false;
        return CurriculumRepository(*db)
            .rebuildFromKnowledge(subjectId, modules, CurriculumService::algorithmVersion(), lessonIds)
            .isOk();
    }
};

} // namespace

class TestE12RcTeachingEngine : public QObject
{
    Q_OBJECT

private slots:
    void sixStrategiesRegisteredWithDistinctStructures();
    void registryIsExtensible();
    void dynamicModulesDifferPerStrategy();
    void qualityValidatorRejectsFakeContent();
    void structuredLlmFeedsDynamicModules();
    void structuredLlmPlaceholderFailsQualityGate();
    void contentQualityForCppPythonMachineLearning();
};

void TestE12RcTeachingEngine::sixStrategiesRegisteredWithDistinctStructures()
{
    TeachingStrategyRegistry &reg = TeachingStrategyRegistry::instance();
    QCOMPARE(reg.allStrategies().size(), 6);
    QVERIFY(reg.hasStrategy(DomainTemplate::Programming));
    QVERIFY(reg.hasStrategy(DomainTemplate::Math));
    QVERIFY(reg.hasStrategy(DomainTemplate::NaturalScience));
    QVERIFY(reg.hasStrategy(DomainTemplate::Theory));
    QVERIFY(reg.hasStrategy(DomainTemplate::Engineering));
    QVERIFY(reg.hasStrategy(DomainTemplate::PracticeSkill));

    // 领域解析走注册表（不硬编码在业务逻辑）。
    QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("C++"))),
             static_cast<int>(DomainTemplate::Programming));
    QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("Python"))),
             static_cast<int>(DomainTemplate::Programming));
    QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("机器学习"))),
             static_cast<int>(DomainTemplate::Programming));
    QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("线性代数"))),
             static_cast<int>(DomainTemplate::Math));
    QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("物理学"))),
             static_cast<int>(DomainTemplate::NaturalScience));
    QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("认识论"))),
             static_cast<int>(DomainTemplate::Theory));
    QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("信号与系统"))),
             static_cast<int>(DomainTemplate::Engineering));
    QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("烹饪"))),
             static_cast<int>(DomainTemplate::PracticeSkill));

    // 六类策略的模块结构确实不同（不是同一套 16 项换标签）。
    const int prog = ContentGenerationService::moduleCount(DomainTemplate::Programming);
    const int math = ContentGenerationService::moduleCount(DomainTemplate::Math);
    const int science = ContentGenerationService::moduleCount(DomainTemplate::NaturalScience);
    const int theory = ContentGenerationService::moduleCount(DomainTemplate::Theory);
    const int eng = ContentGenerationService::moduleCount(DomainTemplate::Engineering);
    const int skill = ContentGenerationService::moduleCount(DomainTemplate::PracticeSkill);
    QVERIFY(prog > 0 && math > 0 && science > 0 && theory > 0 && eng > 0 && skill > 0);
    QVERIFY(skill < prog); // 实践技能更聚焦，模块更少
    QVERIFY(eng != prog);
    // 即使模块数量相同，模块集合/顺序也必须不同（真正不同的教学结构）。
    QVERIFY(ContentGenerationService::moduleTypes(DomainTemplate::Math)
            != ContentGenerationService::moduleTypes(DomainTemplate::NaturalScience));
    QVERIFY(ContentGenerationService::moduleTypes(DomainTemplate::Theory)
            != ContentGenerationService::moduleTypes(DomainTemplate::Math));
}

void TestE12RcTeachingEngine::registryIsExtensible()
{
    TeachingStrategyRegistry &reg = TeachingStrategyRegistry::instance();
    const TeachingStrategyProfile original = reg.profile(DomainTemplate::NaturalScience);

    // 运行时注册自定义策略（覆盖同 id）：核心业务逻辑无需改动即可生效。
    TeachingStrategyProfile custom = original;
    custom.key = QStringLiteral("natural_science_custom");
    custom.label = QStringLiteral("自定义自然科学");
    custom.topicKeywords = { QStringLiteral("量子占卜") };
    custom.modules = { { SectionType::Objective, QStringLiteral("目标"), true, 20 },
                       { SectionType::Example, QStringLiteral("示例"), true, 40 },
                       { SectionType::SelfCheck, QStringLiteral("自测"), true, 20 } };
    reg.registerStrategy(custom);

    // 关键词命中自定义策略（按 id 仍是 NaturalScience 槽位）。
    const DomainTemplate resolved = reg.resolve(QStringLiteral("量子占卜入门"));
    QCOMPARE(static_cast<int>(resolved), static_cast<int>(DomainTemplate::NaturalScience));
    QCOMPARE(ContentGenerationService::moduleCount(DomainTemplate::NaturalScience), 3);
    QCOMPARE(static_cast<int>(ContentGenerationService::moduleTypes(DomainTemplate::NaturalScience).at(1)),
             static_cast<int>(SectionType::Example));

    // 还原内置策略，避免影响其他测试。
    reg.registerStrategy(original);
    QVERIFY(ContentGenerationService::moduleCount(DomainTemplate::NaturalScience) > 3);
}

void TestE12RcTeachingEngine::dynamicModulesDifferPerStrategy()
{
    const QList<SectionType> prog = ContentGenerationService::moduleTypes(DomainTemplate::Programming);
    const QList<SectionType> math = ContentGenerationService::moduleTypes(DomainTemplate::Math);
    const QList<SectionType> science = ContentGenerationService::moduleTypes(DomainTemplate::NaturalScience);
    const QList<SectionType> theory = ContentGenerationService::moduleTypes(DomainTemplate::Theory);
    const QList<SectionType> eng = ContentGenerationService::moduleTypes(DomainTemplate::Engineering);
    const QList<SectionType> skill = ContentGenerationService::moduleTypes(DomainTemplate::PracticeSkill);

    // 编程：有示例讲解与步骤，无公式模块。
    QVERIFY(prog.contains(SectionType::Example));
    QVERIFY(prog.contains(SectionType::Steps));
    QVERIFY(prog.contains(SectionType::ExampleWalkthrough));
    QVERIFY(!prog.contains(SectionType::Formula));
    // 数学：有公式。
    QVERIFY(math.contains(SectionType::Formula));
    // 自然科学：有对比辨析。
    QVERIFY(science.contains(SectionType::Comparison));
    // 理论：有关联与对比。
    QVERIFY(theory.contains(SectionType::Relation));
    QVERIFY(theory.contains(SectionType::Comparison));
    // 工程：有对比与示例讲解。
    QVERIFY(eng.contains(SectionType::Comparison));
    QVERIFY(eng.contains(SectionType::Steps));
    // 实践技能：聚焦操作，不含概念卡，包含动手实践。
    QVERIFY(!skill.contains(SectionType::Concept));
    QVERIFY(skill.contains(SectionType::Practice));
    QVERIFY(skill.size() < prog.size());
}

void TestE12RcTeachingEngine::qualityValidatorRejectsFakeContent()
{
    const TeachingStrategyProfile profile =
        TeachingStrategyRegistry::instance().profile(DomainTemplate::Programming);

    // 1. 占位符内容必须被拒绝。
    QList<SectionDraft> placeholderSections;
    for (const TeachingModuleSpec &spec : profile.modules)
    {
        SectionDraft s;
        s.type = spec.type;
        s.content = QStringLiteral("TODO 占位 内容");
        placeholderSections.append(s);
    }
    const TeachingQualityReport placeholder =
        TeachingQualityValidator::evaluate(placeholderSections, profile, QStringLiteral("智能指针"));
    QVERIFY(!placeholder.passed);
    QVERIFY(placeholder.issues.join(QStringLiteral("；")).contains(QStringLiteral("占位")));

    // 2. 缺少必备模块必须被拒绝。
    QList<SectionDraft> missing;
    for (const TeachingModuleSpec &spec : profile.modules)
    {
        if (spec.type == SectionType::Principle)
            continue;
        SectionDraft s;
        s.type = spec.type;
        s.content = QStringLiteral("围绕「智能指针」的充分内容，长度足够并说明具体机制与示例。")
                        .repeated(2);
        missing.append(s);
    }
    const TeachingQualityReport missingReport =
        TeachingQualityValidator::evaluate(missing, profile, QStringLiteral("智能指针"));
    QVERIFY(!missingReport.passed);
    QVERIFY(missingReport.issues.join(QStringLiteral("；")).contains(QStringLiteral("缺少必备")));

    // 3. 编程示例缺代码必须被拒绝。
    QList<SectionDraft> noCode;
    for (const TeachingModuleSpec &spec : profile.modules)
    {
        SectionDraft s;
        s.type = spec.type;
        s.content = QStringLiteral("围绕「智能指针」的完整文字说明，描述它解决的问题、机制与使用条件。");
        if (spec.type == SectionType::SelfCheck)
            s.content += QStringLiteral("\n参考答案：离开作用域时自动释放。");
        noCode.append(s);
    }
    const TeachingQualityReport noCodeReport =
        TeachingQualityValidator::evaluate(noCode, profile, QStringLiteral("智能指针"));
    QVERIFY(!noCodeReport.passed);
    QVERIFY(noCodeReport.issues.join(QStringLiteral("；")).contains(QStringLiteral("代码")));

    // 4. 真实资料产出的内容应通过（与生成路径使用同一验证器）。
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("quality-ok")));
    const qint64 sid = fx.newSubject(QStringLiteral("C++ 质量验证"));
    QVERIFY(sid > 0);
    QVERIFY(fx.addNode(sid, QStringLiteral("智能指针"), QStringLiteral("内存管理"),
                       richContent(QStringLiteral("C++"), QStringLiteral("智能指针")))
            > 0);
    QList<qint64> lessonIds;
    QVERIFY(fx.buildCourse(sid, &lessonIds));
    ContentGenerationService service(*fx.db);
    ContentGenerationOptions options;
    options.allowLlm = false;
    ContentGenerationReport report;
    QVERIFY(service.generateForSubject(sid, options, &report).isOk());
    QCOMPARE(report.lessonsReady, 1);

    QList<CurriculumRepository::SectionRow> rows;
    QVERIFY(CurriculumRepository(*fx.db).listSections(lessonIds.first(), &rows).isOk());
    QList<SectionDraft> generated;
    for (const auto &r : rows)
    {
        SectionDraft d;
        d.type = r.type;
        d.content = r.content;
        generated.append(d);
    }
    const TeachingQualityReport ok =
        TeachingQualityValidator::evaluate(generated, profile, QStringLiteral("智能指针"));
    QVERIFY2(ok.passed, qPrintable(ok.issues.join(QStringLiteral("；"))));
}

void TestE12RcTeachingEngine::structuredLlmFeedsDynamicModules()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("structured-llm")));
    const qint64 sid = fx.newSubject(QStringLiteral("C++ 模型结构化"));
    QVERIFY(sid > 0);
    QVERIFY(fx.addNode(sid, QStringLiteral("智能指针"), QStringLiteral("内存管理"),
                       richContent(QStringLiteral("C++"), QStringLiteral("智能指针")))
            > 0);
    QList<qint64> lessonIds;
    QVERIFY(fx.buildCourse(sid, &lessonIds));

    auto mock = std::make_shared<FakeStructuredEnhancer>(false);
    ContentGenerationService service(*fx.db, mock);
    ContentGenerationOptions options;
    options.maxLessons = 1;
    ContentGenerationReport report;
    QVERIFY(service.generateForSubject(sid, options, &report).isOk());

    // 协议层：新结构化协议被调用，参数是策略键 + 该策略的动态模块键清单。
    QVERIFY(mock->calls() >= 1);
    QCOMPARE(mock->strategyKey(), QStringLiteral("programming"));
    const QList<SectionType> expected = ContentGenerationService::moduleTypes(DomainTemplate::Programming);
    QStringList expectedKeys;
    for (SectionType t : expected)
        expectedKeys.append(toString(t));
    QCOMPARE(mock->moduleKeys(), expectedKeys);

    // 内容层：模型内容进入请求的模块，来源标记为 model_generated。
    QCOMPARE(report.llmUsed, 1);
    QList<CurriculumRepository::SectionRow> rows;
    QVERIFY(CurriculumRepository(*fx.db).listSections(lessonIds.first(), &rows).isOk());
    QCOMPARE(rows.size(), expected.size());
    int modelSections = 0;
    for (const auto &row : rows)
    {
        QVERIFY2(row.content.startsWith(QStringLiteral("【MOCK-")),
                 qPrintable(QStringLiteral("模块 %1 未使用结构化模型内容：%2")
                                .arg(toString(row.type), row.content.left(30))));
        QCOMPARE(row.origin, QStringLiteral("model_generated"));
        ++modelSections;
    }
    QCOMPARE(modelSections, expected.size());
}

void TestE12RcTeachingEngine::structuredLlmPlaceholderFailsQualityGate()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("structured-placeholder")));
    const qint64 sid = fx.newSubject(QStringLiteral("C++ 占位检测"));
    QVERIFY(sid > 0);
    QVERIFY(fx.addNode(sid, QStringLiteral("智能指针"), QStringLiteral("内存管理"),
                       richContent(QStringLiteral("C++"), QStringLiteral("智能指针")))
            > 0);
    QList<qint64> lessonIds;
    QVERIFY(fx.buildCourse(sid, &lessonIds));

    auto mock = std::make_shared<FakeStructuredEnhancer>(true); // principle 返回 TODO
    ContentGenerationService service(*fx.db, mock);
    ContentGenerationOptions options;
    options.maxLessons = 1;
    ContentGenerationReport report;
    QVERIFY(service.generateForSubject(sid, options, &report).isOk());

    QCOMPARE(mock->calls(), 1);
    QCOMPARE(report.lessonsReady, 0);
    QCOMPARE(report.lessonsDraft, 1);
    CurriculumRepository::LessonRow lesson;
    QVERIFY(CurriculumRepository(*fx.db).findLesson(lessonIds.first(), &lesson).isOk());
    QCOMPARE(static_cast<int>(lesson.status), static_cast<int>(LessonStatus::Draft));
}

void TestE12RcTeachingEngine::contentQualityForCppPythonMachineLearning()
{
    struct Case { const char *subject; const char *point; };
    const Case cases[] = {
        { "C++ 编程", "智能指针" },
        { "Python 编程", "函数定义" },
        { "机器学习", "逻辑回归" },
    };
    for (int caseIndex = 0; caseIndex < 3; ++caseIndex)
    {
        const Case &c = cases[caseIndex];
        Fx fx;
        QVERIFY(fx.open(QStringLiteral("quality%1").arg(caseIndex)));
        const QString topic = QString::fromUtf8(c.subject);
        const qint64 sid = fx.newSubject(topic);
        QVERIFY(sid > 0);
        const QString point = QString::fromUtf8(c.point);
        QVERIFY(fx.addNode(sid, point, QStringLiteral("%1 核心知识").arg(point),
                           richContent(topic, point))
                > 0);
        QList<qint64> lessonIds;
        QVERIFY(fx.buildCourse(sid, &lessonIds));
        QVERIFY(!lessonIds.isEmpty());

        ContentGenerationService service(*fx.db);
        ContentGenerationOptions options;
        options.allowLlm = false; // 无 Key 降级：规则 + 真实资料
        ContentGenerationReport report;
        QVERIFY(service.generateForSubject(sid, options, &report).isOk());
        QCOMPARE(report.domainTemplate, QStringLiteral("programming"));
        QCOMPARE(report.lessonsReady, 1);
        QCOMPARE(report.lessonsDraft, 0);

        const TeachingStrategyProfile profile =
            TeachingStrategyRegistry::instance().profile(DomainTemplate::Programming);
        QList<CurriculumRepository::SectionRow> rows;
        QVERIFY(CurriculumRepository(*fx.db).listSections(lessonIds.first(), &rows).isOk());
        QCOMPARE(rows.size(), profile.modules.size());

        // 模块顺序 = 策略模块（动态结构），无空模块，示例含可运行代码，自测含答案。
        bool exampleHasCode = false;
        bool selfCheckHasAnswer = false;
        bool principleLongEnough = false;
        for (int i = 0; i < rows.size(); ++i)
        {
            QCOMPARE(static_cast<int>(rows.at(i).type),
                     static_cast<int>(profile.modules.at(i).type));
            QVERIFY2(!rows.at(i).content.trimmed().isEmpty(),
                     qPrintable(QStringLiteral("模块 %1 为空").arg(toString(rows.at(i).type))));
            const QString content = rows.at(i).content;
            QVERIFY2(!content.contains(QStringLiteral("TODO")), "内容不应包含占位符");
            if (rows.at(i).type == SectionType::Example && content.contains(QStringLiteral("```")))
                exampleHasCode = true;
            if (rows.at(i).type == SectionType::SelfCheck
                && (content.contains(QStringLiteral("答案")) || content.contains(QStringLiteral("参考"))))
                selfCheckHasAnswer = true;
            if (rows.at(i).type == SectionType::Principle && content.size() >= 80)
                principleLongEnough = true;
        }
        QVERIFY2(exampleHasCode, qPrintable(QStringLiteral("%1 示例缺少代码块").arg(topic)));
        QVERIFY(selfCheckHasAnswer);
        QVERIFY(principleLongEnough);
        // 课时本身应通过质量验证（ready）。
        CurriculumRepository::LessonRow lesson;
        QVERIFY(CurriculumRepository(*fx.db).findLesson(lessonIds.first(), &lesson).isOk());
        QCOMPARE(static_cast<int>(lesson.status), static_cast<int>(LessonStatus::Ready));
        QCOMPARE(lesson.contentOrigin, QStringLiteral("system_summary"));

        // 内容确实围绕本节知识点展开（标题出现在内容中）。
        bool titleSeen = false;
        for (const auto &r : rows)
            if (r.content.contains(point))
                titleSeen = true;
        QVERIFY(titleSeen);
    }
}

QTEST_MAIN(TestE12RcTeachingEngine)
#include "test_e12r_c_teaching_engine.moc"
