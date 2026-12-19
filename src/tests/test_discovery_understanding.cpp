#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QTemporaryDir>

#include "Application/QueryPlanner.h"
#include "Application/TopicUnderstandingService.h"
#include "Domain/AppPaths.h"
#include "Domain/Discovery.h"
#include "Domain/Llm.h"
#include "Infrastructure/DomainProfileStore.h"
#include "Infrastructure/NullSemanticEnhancer.h"
#include "Infrastructure/TermNormalizer.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

namespace
{

QString missingUserPath(const QTemporaryDir &dir)
{
    return dir.path() + QStringLiteral("/no-such-user-profiles.json");
}

const ExpandedKeyword *findKeyword(const TopicUnderstandingResult &result, const QString &keyword)
{
    const QString key = TermNormalizer::normalize(keyword, false).normalized;
    for (const ExpandedKeyword &item : result.keywords)
    {
        if (item.normalizedKey == key || item.keyword == keyword)
            return &item;
    }
    return nullptr;
}

const DiscoveryDimension *findDim(const TopicUnderstandingResult &result, const QString &key)
{
    for (const DiscoveryDimension &dim : result.dimensions)
    {
        if (dim.key == key)
            return &dim;
    }
    return nullptr;
}

int countDimNames(const TopicUnderstandingResult &result, const QString &name)
{
    const QString key = TermNormalizer::normalize(name, false).normalized;
    int count = 0;
    for (const DiscoveryDimension &dim : result.dimensions)
    {
        if (TermNormalizer::normalize(dim.name, false).normalized == key)
            ++count;
    }
    return count;
}

/// 可编程的假 LLM 增强器（只用于端口契约与回落测试，不访问网络）。
class FakeEnhancer : public ISemanticEnhancer
{
public:
    bool availableFlag = true;
    bool failAll = false;
    QString extraDimKey = QStringLiteral("llm-entanglement");
    mutable int topicCalls = 0;
    mutable int dimCalls = 0;
    mutable int keywordCalls = 0;

    bool available() const override { return availableFlag; }
    QString name() const override { return QStringLiteral("fake-llm"); }

    AppError enhanceTopic(const QString &,
                          const QStringList &,
                          TopicProfile *out) const override
    {
        ++topicCalls;
        if (failAll)
        {
            if (out)
                *out = TopicProfile();
            return AppError(ErrorCode::LlmUnavailable, QStringLiteral("fake topic timeout"));
        }
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null out"));
        *out = TopicProfile();
        out->primaryDomain = QStringLiteral("物理学");
        out->direction = QStringLiteral("量子信息");
        out->specificField = QStringLiteral("量子基础");
        out->knowledgeTypes = QStringList{QStringLiteral("量子力学基础")};
        out->synonyms = QStringList{QStringLiteral("量子物理")};
        out->englishNames = QStringList{QStringLiteral("quantum mechanics")};
        out->advanced = QStringList{QStringLiteral("量子隧穿")};
        return AppError();
    }

    AppError suggestDimensions(const TopicProfile &,
                               QList<DiscoveryDimension> *out) const override
    {
        ++dimCalls;
        if (failAll)
        {
            if (out)
                out->clear();
            return AppError(ErrorCode::LlmUnavailable, QStringLiteral("fake dim failure"));
        }
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null out"));
        out->clear();
        DiscoveryDimension dim;
        dim.key = extraDimKey;
        dim.name = QStringLiteral("量子纠缠专题");
        dim.description = QStringLiteral("LLM 建议维度");
        dim.weight = 0.8;
        dim.origin = QStringLiteral("llm");
        dim.knowledgeType = QStringLiteral("量子专题");
        dim.seedKeywords = QStringList{QStringLiteral("贝尔不等式")};
        dim.queryTemplates.clear(); // 由服务复制通用模板，避免无效查询
        dim.appliesToRoot = true;   // 服务必须强制为 false（不污染根查询）
        out->append(dim);
        return AppError();
    }

    AppError suggestKeywords(const TopicProfile &,
                             const QList<ExpandedKeyword> &,
                             QList<ExpandedKeyword> *out) const override
    {
        ++keywordCalls;
        if (failAll)
        {
            if (out)
                out->clear();
            return AppError(ErrorCode::LlmUnavailable, QStringLiteral("fake keyword failure"));
        }
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null out"));
        out->clear();
        ExpandedKeyword first;
        first.keyword = QStringLiteral("量子退相干");
        first.dimension.clear();
        first.knowledgeType = QStringLiteral("LLM 概念");
        first.source = KeywordSource::DomainPack; // 服务必须强制改为 llm
        first.relationToRoot = KeywordRelationKind::Subtopic;
        first.priority = 0.99; // 服务必须压到低优先级
        first.reason = QStringLiteral("模型建议");
        first.validationStatus = KeywordValidationStatus::Verified; // 服务必须改为 unverified
        out->append(first);

        ExpandedKeyword second;
        second.keyword = QStringLiteral("量子隐形传态");
        second.dimension = QStringLiteral("llm-entanglement");
        second.relationToRoot = KeywordRelationKind::Related;
        second.reason = QStringLiteral("模型建议的关联概念");
        out->append(second);
        return AppError();
    }

    AppError summarize(const QString &, const QStringList &, QString *summary) const override
    {
        if (summary)
            summary->clear();
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("not supported"));
    }

    AppError suggestRelations(const QList<SemanticNodeRef> &,
                              QList<SemanticRelationSuggestion> *out) const override
    {
        if (out)
            out->clear();
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("not supported"));
    }
};

const char *const kUserProfilesJson = R"JSON({
  "schema": "kf.discovery.domain-profiles",
  "version": "user-1",
  "generic": {
    "dimensions": [
      {
        "key": "custom-dim",
        "name": "自定义维度",
        "weight": 1.0,
        "queryTemplates": [
          { "text": "{keyword} 自定义", "language": "zh", "intent": "custom" }
        ]
      }
    ]
  },
  "profiles": [
    {
      "id": "qt",
      "name": "Qt 自定义包",
      "primaryDomain": "软件开发",
      "direction": "界面框架",
      "specificField": "用户覆盖后的 Qt 描述",
      "aliases": ["Qt"],
      "dimensions": [
        {
          "key": "core",
          "name": "核心机制",
          "weight": 1.2,
          "root": false,
          "queryTemplates": [
            { "text": "{keyword} 核心", "language": "zh", "intent": "tutorial" }
          ],
          "keywords": ["QObject"]
        }
      ]
    },
    {
      "id": "quantum",
      "name": "量子计算",
      "primaryDomain": "物理学",
      "direction": "量子信息",
      "specificField": "量子算法与硬件",
      "aliases": ["quantum computing", "量子计算"],
      "knowledgeTypes": ["量子比特", "量子门", "量子算法"],
      "synonyms": ["量子计算技术"],
      "englishNames": ["Quantum Computing"],
      "dimensions": [
        {
          "key": "qubits",
          "name": "量子比特",
          "weight": 1.1,
          "root": false,
          "queryTemplates": [
            { "text": "{keyword} 原理", "language": "zh", "intent": "mechanism" },
            { "text": "{keyword} explained", "language": "en", "intent": "mechanism" }
          ],
          "keywords": ["量子比特", "qubit"]
        }
      ]
    },
    { "name": "缺少 id 的无效领域包" }
  ]
})JSON";

} // namespace

class TestDiscoveryUnderstanding : public QObject
{
    Q_OBJECT

private slots:
    void genericTemplatesAndEightDomainPacksAreLoaded();
    void eightTopicsMatchExpectedDomainPacksWithoutCrossTopicConfusion();
    void unmatchedTopicFallsBackToGenericDimensionsWithoutFabricatingProfile();
    void cppProfileContainsSemanticFieldsAndMetadata();
    void keywordPlanCoversMultipleDimensionsRelationsAndMetadata();
    void keywordDeduplicationNormalizesCaseWidthAndSpaces();
    void sourceStructureHintsDeriveDimensionsAndUnverifiedKeywords();
    void relationAndValidationMappingsAreDistinctFromTreeParentChild();
    void nullSemanticEnhancerReturnsUnavailableAndClearsOutputs();
    void nullEnhancerCanBeInjectedAndOptOutSkipsEnhancer();
    void llmSuggestionsAreMarkedUnverifiedAndFailuresFallBack();
    void domainProfileStoreUserFileOverridesAndExtends();
    void queryPlannerGeneratesMultiDimensionQueriesWithinBudget();
    void queryPlannerAdaptsToProviderLanguagesCapabilitiesAndSourceMetadata();
    void queryPlannerDeduplicatesBudgetAndIsDeterministic();
    void queryPlannerValidatesArgumentsAndHandlesEmptyInputs();
    void discoveryConfigDefaultsAreReasonable();
};

void TestDiscoveryUnderstanding::genericTemplatesAndEightDomainPacksAreLoaded()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));
    QVERIFY(store.loadError().isOk());
    QVERIFY(store.warnings().isEmpty());
    QCOMPARE(store.version(), QStringLiteral("3"));
    QVERIFY(!store.userOverrideLoaded());

    QCOMPARE(store.genericDimensions().size(), 12);
    const QStringList expectedDims{
        QStringLiteral("definition"), QStringLiteral("composition"), QStringLiteral("classification"),
        QStringLiteral("mechanism"), QStringLiteral("process"), QStringLiteral("tools"),
        QStringLiteral("standards"), QStringLiteral("advanced"), QStringLiteral("practice"),
        QStringLiteral("pitfalls"), QStringLiteral("comparison"), QStringLiteral("history")};
    for (const QString &key : expectedDims)
    {
        const DiscoveryDimension *dim = nullptr;
        for (const DiscoveryDimension &item : store.genericDimensions())
        {
            if (item.key == key)
            {
                dim = &item;
                break;
            }
        }
        QVERIFY2(dim != nullptr, qPrintable(key));
        QVERIFY(!dim->name.isEmpty());
        QVERIFY(dim->weight > 0.0);
        QCOMPARE(dim->origin, QStringLiteral("generic"));
        QVERIFY(dim->appliesToRoot);
        QVERIFY(!dim->queryTemplates.isEmpty());
        bool hasZh = false;
        bool hasEn = false;
        for (const QueryTemplate &tpl : dim->queryTemplates)
        {
            QVERIFY(!tpl.text.isEmpty());
            QVERIFY(!tpl.intent.isEmpty());
            QVERIFY(tpl.weight > 0.0);
            hasZh = hasZh || tpl.language == QStringLiteral("zh");
            hasEn = hasEn || tpl.language == QStringLiteral("en");
        }
        QVERIFY2(hasZh, qPrintable(key));
        QVERIFY2(hasEn, qPrintable(key));
    }

    QCOMPARE(store.profiles().size(), 14);
    const QStringList expectedIds{QStringLiteral("cpp"),          QStringLiteral("python"),
                                  QStringLiteral("data-structures"), QStringLiteral("operating-system"),
                                  QStringLiteral("machine-learning"), QStringLiteral("qt"),
                                  QStringLiteral("neural-network"), QStringLiteral("database")};
    for (const QString &id : expectedIds)
    {
        const DomainProfile *profile = nullptr;
        for (const DomainProfile &item : store.profiles())
        {
            if (item.id == id)
            {
                profile = &item;
                break;
            }
        }
        QVERIFY2(profile != nullptr, qPrintable(id));
        QVERIFY(!profile->name.isEmpty());
        QVERIFY(!profile->primaryDomain.isEmpty());
        QVERIFY(!profile->direction.isEmpty());
        QVERIFY(!profile->specificField.isEmpty());
        QVERIFY(!profile->aliases.isEmpty());
        QVERIFY(!profile->knowledgeTypes.isEmpty());
        QVERIFY(!profile->dimensions.isEmpty());
        int seedCount = 0;
        for (const DiscoveryDimension &dim : profile->dimensions)
        {
            QVERIFY(!dim.key.isEmpty());
            QVERIFY(!dim.name.isEmpty());
            QCOMPARE(dim.origin, QStringLiteral("domain-pack"));
            QVERIFY(!dim.queryTemplates.isEmpty());
            seedCount += dim.seedKeywords.size();
        }
        QVERIFY2(seedCount >= 20, qPrintable(id));
    }
}

void TestDiscoveryUnderstanding::eightTopicsMatchExpectedDomainPacksWithoutCrossTopicConfusion()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));

    struct Case
    {
        QString topic;
        QString profileId;
    };
    const QList<Case> cases{
        {QStringLiteral("C++"), QStringLiteral("cpp")},
        {QStringLiteral("Python"), QStringLiteral("python")},
        {QStringLiteral("数据结构"), QStringLiteral("data-structures")},
        {QStringLiteral("操作系统"), QStringLiteral("operating-system")},
        {QStringLiteral("机器学习"), QStringLiteral("machine-learning")},
        {QStringLiteral("Qt"), QStringLiteral("qt")},
        {QStringLiteral("神经网络"), QStringLiteral("neural-network")},
        {QStringLiteral("数据库"), QStringLiteral("database")},
        {QStringLiteral("C++ 智能指针"), QStringLiteral("cpp")},
        {QStringLiteral("Python 装饰器"), QStringLiteral("python")},
        {QStringLiteral("数据结构与算法"), QStringLiteral("data-structures")},
        {QStringLiteral("操作系统原理"), QStringLiteral("operating-system")},
        {QStringLiteral("机器学习算法"), QStringLiteral("machine-learning")},
        {QStringLiteral("Qt 信号槽"), QStringLiteral("qt")},
        {QStringLiteral("神经网络训练"), QStringLiteral("neural-network")},
        {QStringLiteral("数据库索引"), QStringLiteral("database")},
        {QStringLiteral("Database System"), QStringLiteral("database")},
        {QStringLiteral("Operating System"), QStringLiteral("operating-system")}};

    for (const Case &item : cases)
    {
        const DomainProfile *matched = store.match(item.topic);
        QVERIFY2(matched != nullptr, qPrintable(item.topic));
        QCOMPARE(matched->id, item.profileId);
        for (const DomainProfile &other : store.profiles())
        {
            if (other.id != item.profileId)
                QVERIFY2(other.id != matched->id, qPrintable(item.topic));
        }
    }

    QVERIFY(store.match(QStringLiteral("C#")) == nullptr);
    QVERIFY(store.match(QStringLiteral("C")) == nullptr);
    QVERIFY(store.match(QStringLiteral("量子力学")) == nullptr);
    QVERIFY(store.match(QStringLiteral("")) == nullptr);
    QVERIFY(store.match(QStringLiteral("   ")) == nullptr);
}

void TestDiscoveryUnderstanding::unmatchedTopicFallsBackToGenericDimensionsWithoutFabricatingProfile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));
    TopicUnderstandingService service(store);

    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("量子力学");
    TopicUnderstandingResult result;
    QVERIFY(service.analyze(request, &result).isOk());
    QVERIFY(result.warnings.isEmpty());

    QCOMPARE(result.profile.topic, QStringLiteral("量子力学"));
    QVERIFY(result.profile.primaryDomain.isEmpty());
    QVERIFY(result.profile.direction.isEmpty());
    QVERIFY(result.profile.specificField.isEmpty());
    QVERIFY(result.profile.domainPackId.isEmpty());
    QCOMPARE(result.profile.generatedBy, QStringLiteral("rule-v1"));
    QCOMPARE(result.profile.algorithmVersion, QStringLiteral("e11-topic-v1"));
    QVERIFY(result.profile.confidence > 0.0);
    QVERIFY(result.profile.confidence < 0.5);

    QCOMPARE(result.dimensions.size(), 12);
    for (const DiscoveryDimension &dim : result.dimensions)
    {
        QCOMPARE(dim.origin, QStringLiteral("generic"));
        QVERIFY(dim.appliesToRoot);
    }

    QCOMPARE(result.keywords.size(), 1);
    QCOMPARE(result.keywords.first().keyword, QStringLiteral("量子力学"));
    QCOMPARE(result.keywords.first().relationToRoot, KeywordRelationKind::Root);
    QCOMPARE(result.keywords.first().validationStatus, KeywordValidationStatus::Verified);
    QCOMPARE(result.keywords.first().source, KeywordSource::User);
    QCOMPARE(result.keywords.first().priority, 1.0);
    QCOMPARE(result.keywords.first().recommendedQuery, QStringLiteral("量子力学"));
}

void TestDiscoveryUnderstanding::cppProfileContainsSemanticFieldsAndMetadata()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));
    TopicUnderstandingService service(store);

    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("C++");
    TopicUnderstandingResult result;
    QVERIFY(service.analyze(request, &result).isOk());
    const TopicProfile &profile = result.profile;

    QCOMPARE(profile.topic, QStringLiteral("C++"));
    QCOMPARE(profile.primaryDomain, QStringLiteral("计算机科学"));
    QCOMPARE(profile.direction, QStringLiteral("程序设计语言"));
    QVERIFY(profile.specificField.contains(QStringLiteral("C++")));
    QCOMPARE(profile.domainPackId, QStringLiteral("cpp"));
    QCOMPARE(profile.generatedBy, QStringLiteral("rule-v1"));
    QCOMPARE(profile.algorithmVersion, QStringLiteral("e11-topic-v1"));
    QVERIFY(profile.confidence >= 0.7);
    QVERIFY(profile.confidence < 0.9);

    QVERIFY(profile.knowledgeTypes.contains(QStringLiteral("内存管理")));
    QVERIFY(profile.relatedFields.contains(QStringLiteral("C 语言")));
    QVERIFY(profile.synonyms.contains(QStringLiteral("CPP")));
    QVERIFY(profile.englishNames.contains(QStringLiteral("C++")));
    QVERIFY(profile.abbreviations.contains(QStringLiteral("cpp")));
    QVERIFY(profile.broader.contains(QStringLiteral("编程语言")));
    QVERIFY(profile.narrower.contains(QStringLiteral("C++17")));
    QVERIFY(profile.adjacent.contains(QStringLiteral("Rust")));
    QVERIFY(profile.basics.contains(QStringLiteral("函数")));
    QVERIFY(profile.advanced.contains(QStringLiteral("模板元编程")));
    QVERIFY(profile.practical.contains(QStringLiteral("CMake 构建")));
    QVERIFY(profile.confusable.contains(QStringLiteral("C#")));

    const DiscoveryDimension *memory = findDim(result, QStringLiteral("memory"));
    QVERIFY(memory != nullptr);
    QCOMPARE(memory->name, QStringLiteral("内存管理"));
    QCOMPARE(memory->origin, QStringLiteral("domain-pack"));
    QCOMPARE(memory->weight, 1.3);
    QVERIFY(!memory->appliesToRoot);
    QVERIFY(memory->seedKeywords.contains(QStringLiteral("智能指针")));
    QVERIFY(!memory->queryTemplates.isEmpty());

    QVERIFY(findDim(result, QStringLiteral("definition")) != nullptr);
    QVERIFY(findDim(result, QStringLiteral("definition"))->appliesToRoot);
    QVERIFY(result.dimensions.size() >= 18);
}

void TestDiscoveryUnderstanding::keywordPlanCoversMultipleDimensionsRelationsAndMetadata()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));
    TopicUnderstandingService service(store);

    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("C++");
    TopicUnderstandingResult result;
    QVERIFY(service.analyze(request, &result).isOk());

    QSet<QString> normalizedKeys;
    QSet<QString> dimensions;
    bool hasZh = false;
    bool hasEn = false;
    for (const ExpandedKeyword &kw : result.keywords)
    {
        QVERIFY(!kw.keyword.isEmpty());
        QVERIFY(!kw.normalizedKey.isEmpty());
        QVERIFY(!kw.dimension.isEmpty());
        QVERIFY(!kw.knowledgeType.isEmpty());
        QVERIFY(!kw.reason.isEmpty());
        QVERIFY(!kw.recommendedQuery.isEmpty());
        QVERIFY(!kw.recommendedQuery.contains(QLatin1Char('{')));
        QVERIFY(!kw.recommendedQuery.contains(QLatin1Char('}')));
        QVERIFY(!kw.language.isEmpty());
        QVERIFY(kw.priority > 0.0);
        QVERIFY(kw.priority <= 1.0);
        QVERIFY2(!normalizedKeys.contains(kw.normalizedKey), qPrintable(kw.keyword));
        normalizedKeys.insert(kw.normalizedKey);
        dimensions.insert(kw.dimension);
        hasZh = hasZh || kw.language == QStringLiteral("zh");
        hasEn = hasEn || kw.language == QStringLiteral("en");
        if (kw.relationToRoot != KeywordRelationKind::Root)
            QCOMPARE(kw.validationStatus, KeywordValidationStatus::Unverified);
    }
    QVERIFY(dimensions.size() >= 6);
    QVERIFY(hasZh);
    QVERIFY(hasEn);

    const ExpandedKeyword *root = findKeyword(result, QStringLiteral("C++"));
    QVERIFY(root != nullptr);
    QCOMPARE(root->relationToRoot, KeywordRelationKind::Root);
    QCOMPARE(root->source, KeywordSource::User);
    QCOMPARE(root->validationStatus, KeywordValidationStatus::Verified);
    QCOMPARE(root->priority, 1.0);

    const ExpandedKeyword *synonym = findKeyword(result, QStringLiteral("CPP"));
    QVERIFY(synonym != nullptr);
    QCOMPARE(synonym->relationToRoot, KeywordRelationKind::Synonym);
    QCOMPARE(synonym->source, KeywordSource::DomainPack);
    QCOMPARE(synonym->validationStatus, KeywordValidationStatus::Unverified);
    QCOMPARE(synonym->dimension, QStringLiteral("definition"));

    const ExpandedKeyword *basic = findKeyword(result, QStringLiteral("函数"));
    QVERIFY(basic != nullptr);
    QCOMPARE(basic->relationToRoot, KeywordRelationKind::Subtopic);
    QCOMPARE(basic->dimension, QStringLiteral("definition"));

    const ExpandedKeyword *narrower = findKeyword(result, QStringLiteral("C++14"));
    QVERIFY(narrower != nullptr);
    QCOMPARE(narrower->relationToRoot, KeywordRelationKind::Narrower);
    QCOMPARE(narrower->dimension, QStringLiteral("classification"));

    const ExpandedKeyword *broader = findKeyword(result, QStringLiteral("编程语言"));
    QVERIFY(broader != nullptr);
    QCOMPARE(broader->relationToRoot, KeywordRelationKind::Broader);

    const ExpandedKeyword *sibling = findKeyword(result, QStringLiteral("Rust"));
    QVERIFY(sibling != nullptr);
    QCOMPARE(sibling->relationToRoot, KeywordRelationKind::Sibling);
    QCOMPARE(sibling->dimension, QStringLiteral("comparison"));

    const ExpandedKeyword *confusable = findKeyword(result, QStringLiteral("C#"));
    QVERIFY(confusable != nullptr);
    QCOMPARE(confusable->relationToRoot, KeywordRelationKind::Related);
    QCOMPARE(confusable->validationStatus, KeywordValidationStatus::Unverified);

    const ExpandedKeyword *memorySeed = findKeyword(result, QStringLiteral("智能指针"));
    QVERIFY(memorySeed != nullptr);
    QCOMPARE(memorySeed->relationToRoot, KeywordRelationKind::Subtopic);
    QCOMPARE(memorySeed->dimension, QStringLiteral("memory"));
    QCOMPARE(memorySeed->source, KeywordSource::DomainPack);
    QVERIFY(memorySeed->reason.contains(QStringLiteral("内存管理")));
    QVERIFY(memorySeed->recommendedQuery.contains(QStringLiteral("智能指针")));

    const ExpandedKeyword *englishSeed = findKeyword(result, QStringLiteral("smart pointer"));
    QVERIFY(englishSeed != nullptr);
    QCOMPARE(englishSeed->language, QStringLiteral("en"));
    QCOMPARE(englishSeed->dimension, QStringLiteral("memory"));
    QCOMPARE(englishSeed->source, KeywordSource::DomainPack);
    QVERIFY(englishSeed->validationStatus == KeywordValidationStatus::Unverified);
    QVERIFY(englishSeed->recommendedQuery.contains(QStringLiteral("smart pointer")));
}

void TestDiscoveryUnderstanding::keywordDeduplicationNormalizesCaseWidthAndSpaces()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));
    TopicUnderstandingService service(store);

    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("C++");
    request.sourceHints.relatedTerms = QStringList{
        QStringLiteral("CPP"), QStringLiteral("cpp"), QStringLiteral("Cpp"),
        QStringLiteral(" 智能指针 "), QStringLiteral("智能指针"),
        QStringLiteral("Ｃ＋＋"), QStringLiteral("C++")};
    TopicUnderstandingResult result;
    QVERIFY(service.analyze(request, &result).isOk());

    QSet<QString> seen;
    int rootCount = 0;
    int cppCount = 0;
    for (const ExpandedKeyword &kw : result.keywords)
    {
        QVERIFY2(!seen.contains(kw.normalizedKey), qPrintable(kw.keyword));
        seen.insert(kw.normalizedKey);
        if (kw.keyword == QStringLiteral("C++"))
            ++rootCount;
        if (kw.normalizedKey == QStringLiteral("cpp"))
            ++cppCount;
    }
    QCOMPARE(rootCount, 1);
    QCOMPARE(cppCount, 1);

    // 归一后与既有领域包词重复的候选不会覆盖更高优先级的来源。
    const ExpandedKeyword *cpp = findKeyword(result, QStringLiteral("CPP"));
    QVERIFY(cpp != nullptr);
    QCOMPARE(cpp->source, KeywordSource::DomainPack);
    QCOMPARE(cpp->relationToRoot, KeywordRelationKind::Synonym);
    const ExpandedKeyword *smart = findKeyword(result, QStringLiteral("智能指针"));
    QVERIFY(smart != nullptr);
    QCOMPARE(smart->source, KeywordSource::DomainPack);

    const QString fullWidth = TermNormalizer::normalize(QStringLiteral("Ｃ＋＋"), false).normalized;
    QCOMPARE(fullWidth, TermNormalizer::normalize(QStringLiteral("C++"), false).normalized);
    QVERIFY(findKeyword(result, QStringLiteral("Ｃ＋＋")) == findKeyword(result, QStringLiteral("C++")));
}

void TestDiscoveryUnderstanding::sourceStructureHintsDeriveDimensionsAndUnverifiedKeywords()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));
    TopicUnderstandingService service(store);

    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("C++");
    request.sourceHints.categories = QStringList{QStringLiteral("编程语言"), QStringLiteral("系统编程")};
    request.sourceHints.sectionTitles = QStringList{QStringLiteral("异常处理"), QStringLiteral("内存管理")};
    request.sourceHints.relatedTerms = QStringList{QStringLiteral("左值右值")};
    request.sourceHints.suggestionTerms = QStringList{QStringLiteral("C++ 教程")};

    TopicUnderstandingResult result;
    QVERIFY(service.analyze(request, &result).isOk());
    QVERIFY(result.warnings.isEmpty());

    QVERIFY(result.profile.knowledgeTypes.contains(QStringLiteral("编程语言")));
    QVERIFY(result.profile.knowledgeTypes.contains(QStringLiteral("系统编程")));

    const DiscoveryDimension *exceptionDim = nullptr;
    for (const DiscoveryDimension &dim : result.dimensions)
    {
        if (dim.name == QStringLiteral("异常处理"))
        {
            exceptionDim = &dim;
            break;
        }
    }
    QVERIFY(exceptionDim != nullptr);
    QCOMPARE(exceptionDim->origin, QStringLiteral("source-derived"));
    QVERIFY(!exceptionDim->appliesToRoot);
    QVERIFY(!exceptionDim->queryTemplates.isEmpty());

    // 章节标题「内存管理」与领域包既有维度同名：复用 memory 维度，不重复建维度。
    QCOMPARE(countDimNames(result, QStringLiteral("内存管理")), 1);
    QVERIFY(findDim(result, QStringLiteral("memory")) != nullptr);

    const ExpandedKeyword *section = findKeyword(result, QStringLiteral("异常处理"));
    QVERIFY(section != nullptr);
    QCOMPARE(section->source, KeywordSource::SourceStructure);
    QCOMPARE(section->relationToRoot, KeywordRelationKind::Subtopic);
    QCOMPARE(section->dimension, exceptionDim->key);
    QVERIFY(section->validationStatus == KeywordValidationStatus::Unverified);
    QVERIFY(section->recommendedQuery.contains(QStringLiteral("异常处理")));

    const ExpandedKeyword *reused = findKeyword(result, QStringLiteral("内存管理"));
    QVERIFY(reused != nullptr);
    QCOMPARE(reused->source, KeywordSource::SourceStructure);
    QCOMPARE(reused->dimension, QStringLiteral("memory"));

    const ExpandedKeyword *related = findKeyword(result, QStringLiteral("左值右值"));
    QVERIFY(related != nullptr);
    QCOMPARE(related->source, KeywordSource::SourceStructure);
    QCOMPARE(related->relationToRoot, KeywordRelationKind::Related);
    QCOMPARE(related->dimension, QStringLiteral("source-related"));
    QVERIFY(related->validationStatus == KeywordValidationStatus::Unverified);
    QVERIFY(related->reason.contains(QStringLiteral("未验证")));
    QVERIFY(findDim(result, QStringLiteral("source-related")) != nullptr);
    QCOMPARE(findDim(result, QStringLiteral("source-related"))->origin, QStringLiteral("source-derived"));

    const ExpandedKeyword *suggestion = findKeyword(result, QStringLiteral("C++ 教程"));
    QVERIFY(suggestion != nullptr);
    QCOMPARE(suggestion->source, KeywordSource::SourceStructure);
    QCOMPARE(suggestion->relationToRoot, KeywordRelationKind::Related);
    QCOMPARE(suggestion->dimension, QStringLiteral("source-suggestion"));
    QVERIFY(suggestion->validationStatus == KeywordValidationStatus::Unverified);
    QVERIFY(findDim(result, QStringLiteral("source-suggestion")) != nullptr);
}

void TestDiscoveryUnderstanding::relationAndValidationMappingsAreDistinctFromTreeParentChild()
{
    QCOMPARE(keywordRelationKindToString(KeywordRelationKind::Root), QStringLiteral("root"));
    QCOMPARE(keywordRelationKindToString(KeywordRelationKind::Synonym), QStringLiteral("synonym"));
    QCOMPARE(keywordRelationKindToString(KeywordRelationKind::Broader), QStringLiteral("broader"));
    QCOMPARE(keywordRelationKindToString(KeywordRelationKind::Narrower), QStringLiteral("narrower"));
    QCOMPARE(keywordRelationKindToString(KeywordRelationKind::Sibling), QStringLiteral("sibling"));
    QCOMPARE(keywordRelationKindToString(KeywordRelationKind::Related), QStringLiteral("related"));
    QCOMPARE(keywordRelationKindToString(KeywordRelationKind::Subtopic), QStringLiteral("subtopic"));
    for (KeywordRelationKind kind :
         {KeywordRelationKind::Root, KeywordRelationKind::Synonym, KeywordRelationKind::Broader,
          KeywordRelationKind::Narrower, KeywordRelationKind::Sibling, KeywordRelationKind::Related,
          KeywordRelationKind::Subtopic})
    {
        QCOMPARE(keywordRelationKindFromString(keywordRelationKindToString(kind)), kind);
        QVERIFY(!keywordRelationKindLabel(kind).isEmpty());
    }
    QCOMPARE(keywordRelationKindFromString(QStringLiteral("unknown-kind")), KeywordRelationKind::Related);

    QCOMPARE(keywordValidationStatusToString(KeywordValidationStatus::Unverified),
             QStringLiteral("unverified"));
    QCOMPARE(keywordValidationStatusToString(KeywordValidationStatus::Verified),
             QStringLiteral("verified"));
    QCOMPARE(keywordValidationStatusToString(KeywordValidationStatus::Failed),
             QStringLiteral("failed"));
    QCOMPARE(keywordValidationStatusFromString(QStringLiteral("unverified")),
             KeywordValidationStatus::Unverified);
    QCOMPARE(keywordValidationStatusFromString(QStringLiteral("verified")),
             KeywordValidationStatus::Verified);
    QCOMPARE(keywordValidationStatusFromString(QStringLiteral("failed")),
             KeywordValidationStatus::Failed);
    QCOMPARE(keywordValidationStatusFromString(QStringLiteral("weird")),
             KeywordValidationStatus::Unverified);

    QCOMPARE(keywordSourceToString(KeywordSource::Template), QStringLiteral("template"));
    QCOMPARE(keywordSourceToString(KeywordSource::DomainPack), QStringLiteral("domain-pack"));
    QCOMPARE(keywordSourceToString(KeywordSource::SourceStructure), QStringLiteral("source-structure"));
    QCOMPARE(keywordSourceToString(KeywordSource::User), QStringLiteral("user"));
    QCOMPARE(keywordSourceToString(KeywordSource::Llm), QStringLiteral("llm"));
    for (KeywordSource source :
         {KeywordSource::Template, KeywordSource::DomainPack, KeywordSource::SourceStructure,
          KeywordSource::User, KeywordSource::Llm})
    {
        QCOMPARE(keywordSourceFromString(keywordSourceToString(source)), source);
        QVERIFY(!keywordSourceLabel(source).isEmpty());
    }
    QCOMPARE(keywordSourceFromString(QStringLiteral("weird")), KeywordSource::Template);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));
    TopicUnderstandingService service(store);
    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("C++");
    TopicUnderstandingResult result;
    QVERIFY(service.analyze(request, &result).isOk());

    int rootCount = 0;
    for (const ExpandedKeyword &kw : result.keywords)
    {
        if (kw.relationToRoot == KeywordRelationKind::Root)
        {
            ++rootCount;
            QCOMPARE(kw.keyword, QStringLiteral("C++"));
            QCOMPARE(kw.dimension, QStringLiteral("core"));
        }
        else
        {
            QVERIFY(kw.relationToRoot != KeywordRelationKind::Root);
        }
    }
    QCOMPARE(rootCount, 1);

    // 易混淆概念只是 related，不会混入子主题；同义词不会标成上下位。
    const ExpandedKeyword *confusable = findKeyword(result, QStringLiteral("C#"));
    QVERIFY(confusable != nullptr);
    QCOMPARE(confusable->relationToRoot, KeywordRelationKind::Related);
    QVERIFY(confusable->relationToRoot != KeywordRelationKind::Subtopic);
    const ExpandedKeyword *synonym = findKeyword(result, QStringLiteral("CPP"));
    QVERIFY(synonym != nullptr);
    QCOMPARE(synonym->relationToRoot, KeywordRelationKind::Synonym);
    const ExpandedKeyword *subtopic = findKeyword(result, QStringLiteral("智能指针"));
    QVERIFY(subtopic != nullptr);
    QCOMPARE(subtopic->relationToRoot, KeywordRelationKind::Subtopic);
    QVERIFY(subtopic->dimension == QStringLiteral("memory"));
}

void TestDiscoveryUnderstanding::nullSemanticEnhancerReturnsUnavailableAndClearsOutputs()
{
    NullSemanticEnhancer enhancer;
    QVERIFY(!enhancer.available());
    QCOMPARE(enhancer.name(), QStringLiteral("null"));

    TopicProfile profile;
    profile.topic = QStringLiteral("dirty");
    profile.primaryDomain = QStringLiteral("dirty");
    AppError error = enhancer.enhanceTopic(QStringLiteral("C++"), {QStringLiteral("编程")}, &profile);
    QCOMPARE(error.code(), ErrorCode::LlmUnavailable);
    QVERIFY(profile.topic.isEmpty());
    QVERIFY(profile.primaryDomain.isEmpty());

    QList<DiscoveryDimension> dims;
    DiscoveryDimension dim;
    dim.key = QStringLiteral("dirty");
    dims.append(dim);
    error = enhancer.suggestDimensions(TopicProfile(), &dims);
    QCOMPARE(error.code(), ErrorCode::LlmUnavailable);
    QVERIFY(dims.isEmpty());

    QList<ExpandedKeyword> keywords;
    ExpandedKeyword kw;
    kw.keyword = QStringLiteral("dirty");
    keywords.append(kw);
    error = enhancer.suggestKeywords(TopicProfile(), QList<ExpandedKeyword>(), &keywords);
    QCOMPARE(error.code(), ErrorCode::LlmUnavailable);
    QVERIFY(keywords.isEmpty());

    QString summary = QStringLiteral("dirty");
    error = enhancer.summarize(QStringLiteral("主题"), {QStringLiteral("证据")}, &summary);
    QCOMPARE(error.code(), ErrorCode::LlmUnavailable);
    QVERIFY(summary.isEmpty());

    QList<SemanticRelationSuggestion> relations;
    SemanticRelationSuggestion suggestion;
    suggestion.relationType = QStringLiteral("is_a");
    relations.append(suggestion);
    error = enhancer.suggestRelations(QList<SemanticNodeRef>(), &relations);
    QCOMPARE(error.code(), ErrorCode::LlmUnavailable);
    QVERIFY(relations.isEmpty());

    QCOMPARE(enhancer.enhanceTopic(QStringLiteral("x"), {}, nullptr).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(enhancer.suggestDimensions(TopicProfile(), nullptr).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(enhancer.suggestKeywords(TopicProfile(), {}, nullptr).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(enhancer.summarize(QStringLiteral("x"), {}, nullptr).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(enhancer.suggestRelations({}, nullptr).code(), ErrorCode::InvalidArgument);
}

void TestDiscoveryUnderstanding::nullEnhancerCanBeInjectedAndOptOutSkipsEnhancer()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));
    NullSemanticEnhancer nullEnhancer;
    TopicUnderstandingService service(store, &nullEnhancer);

    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("C++");
    request.llmEnhanced = true;
    TopicUnderstandingResult enabled;
    QVERIFY(service.analyze(request, &enabled).isOk());
    QCOMPARE(enabled.profile.generatedBy, QStringLiteral("rule-v1"));
    QVERIFY(!enabled.warnings.isEmpty());
    bool warned = false;
    for (const QString &warning : enabled.warnings)
        warned = warned || warning.contains(QStringLiteral("LLM 增强未启用"));
    QVERIFY(warned);
    QVERIFY(findKeyword(enabled, QStringLiteral("智能指针")) != nullptr);
    for (const ExpandedKeyword &kw : enabled.keywords)
    {
        if (kw.relationToRoot != KeywordRelationKind::Root)
            QVERIFY(kw.source != KeywordSource::Llm);
    }

    // llmEnhanced=false 且注入 Fake 时，增强器完全不被调用。
    FakeEnhancer fake;
    TopicUnderstandingService fakeService(store, &fake);
    request.llmEnhanced = false;
    TopicUnderstandingResult plain;
    QVERIFY(fakeService.analyze(request, &plain).isOk());
    QCOMPARE(fake.topicCalls, 0);
    QCOMPARE(fake.dimCalls, 0);
    QCOMPARE(fake.keywordCalls, 0);
    QCOMPARE(plain.profile.generatedBy, QStringLiteral("rule-v1"));
    QVERIFY(plain.warnings.isEmpty());
}

void TestDiscoveryUnderstanding::llmSuggestionsAreMarkedUnverifiedAndFailuresFallBack()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));

    // ---- 成功路径：未匹配主题经 LLM 补全画像/维度/关键词 ----
    FakeEnhancer fake;
    TopicUnderstandingService service(store, &fake);
    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("量子力学");
    request.llmEnhanced = true;
    TopicUnderstandingResult result;
    QVERIFY(service.analyze(request, &result).isOk());
    QVERIFY(result.warnings.isEmpty());
    QCOMPARE(fake.topicCalls, 1);
    QCOMPARE(fake.dimCalls, 1);
    QCOMPARE(fake.keywordCalls, 1);

    QCOMPARE(result.profile.generatedBy, QStringLiteral("llm+rule-v1"));
    QCOMPARE(result.profile.primaryDomain, QStringLiteral("物理学"));
    QCOMPARE(result.profile.direction, QStringLiteral("量子信息"));
    QCOMPARE(result.profile.specificField, QStringLiteral("量子基础"));
    QVERIFY(result.profile.knowledgeTypes.contains(QStringLiteral("量子力学基础")));
    QVERIFY(result.profile.synonyms.contains(QStringLiteral("量子物理")));
    QVERIFY(result.profile.confidence > 0.25);
    QVERIFY(result.profile.confidence <= 0.95);

    const DiscoveryDimension *llmDim = findDim(result, QStringLiteral("llm-entanglement"));
    QVERIFY(llmDim != nullptr);
    QCOMPARE(llmDim->name, QStringLiteral("量子纠缠专题"));
    QCOMPARE(llmDim->origin, QStringLiteral("llm"));
    QVERIFY(!llmDim->appliesToRoot);
    QVERIFY(!llmDim->queryTemplates.isEmpty());

    const ExpandedKeyword *llmSynonym = findKeyword(result, QStringLiteral("量子物理"));
    QVERIFY(llmSynonym != nullptr);
    QCOMPARE(llmSynonym->source, KeywordSource::Llm);
    QCOMPARE(llmSynonym->validationStatus, KeywordValidationStatus::Unverified);
    QCOMPARE(llmSynonym->relationToRoot, KeywordRelationKind::Synonym);

    const ExpandedKeyword *llmKeyword = findKeyword(result, QStringLiteral("量子退相干"));
    QVERIFY(llmKeyword != nullptr);
    QCOMPARE(llmKeyword->source, KeywordSource::Llm);
    QCOMPARE(llmKeyword->validationStatus, KeywordValidationStatus::Unverified);
    QCOMPARE(llmKeyword->dimension, QStringLiteral("llm"));
    QVERIFY(!llmKeyword->knowledgeType.isEmpty());
    QVERIFY(llmKeyword->priority > 0.0);
    QVERIFY(llmKeyword->priority <= 0.5);
    QVERIFY(llmKeyword->reason.contains(QStringLiteral("LLM 建议")));
    QVERIFY(llmKeyword->reason.contains(QStringLiteral("未验证")));
    QVERIFY(!llmKeyword->recommendedQuery.isEmpty());
    QVERIFY(findDim(result, QStringLiteral("llm")) != nullptr);

    const ExpandedKeyword *llmSeed = findKeyword(result, QStringLiteral("贝尔不等式"));
    QVERIFY(llmSeed != nullptr);
    QCOMPARE(llmSeed->source, KeywordSource::Llm);
    QCOMPARE(llmSeed->validationStatus, KeywordValidationStatus::Unverified);
    QCOMPARE(llmSeed->dimension, QStringLiteral("llm-entanglement"));

    const ExpandedKeyword *root = findKeyword(result, QStringLiteral("量子力学"));
    QVERIFY(root != nullptr);
    QCOMPARE(root->source, KeywordSource::User);
    QCOMPARE(root->validationStatus, KeywordValidationStatus::Verified);

    // 已有领域包维度不被 LLM 覆盖（同 key 建议被忽略）。
    FakeEnhancer overriding;
    overriding.extraDimKey = QStringLiteral("memory");
    TopicUnderstandingService overrideService(store, &overriding);
    TopicUnderstandingRequest cppRequest;
    cppRequest.topic = QStringLiteral("C++");
    cppRequest.llmEnhanced = true;
    TopicUnderstandingResult cppResult;
    QVERIFY(overrideService.analyze(cppRequest, &cppResult).isOk());
    const DiscoveryDimension *memory = findDim(cppResult, QStringLiteral("memory"));
    QVERIFY(memory != nullptr);
    QCOMPARE(memory->name, QStringLiteral("内存管理"));
    QCOMPARE(memory->origin, QStringLiteral("domain-pack"));
    QCOMPARE(cppResult.profile.primaryDomain, QStringLiteral("计算机科学")); // 规则/领域包字段不被覆盖

    // ---- 失败路径：全部 LLM 调用失败 → 自动回落规则结果 ----
    FakeEnhancer failing;
    failing.failAll = true;
    TopicUnderstandingService fallbackService(store, &failing);
    TopicUnderstandingRequest failRequest;
    failRequest.topic = QStringLiteral("C++");
    failRequest.llmEnhanced = true;
    TopicUnderstandingResult failResult;
    QVERIFY(fallbackService.analyze(failRequest, &failResult).isOk());
    QCOMPARE(failing.topicCalls, 1);
    QCOMPARE(failing.dimCalls, 1);
    QCOMPARE(failing.keywordCalls, 1);
    QCOMPARE(failResult.profile.generatedBy, QStringLiteral("rule-v1"));
    QVERIFY(failResult.warnings.size() >= 3);
    bool fallbackWarned = false;
    for (const QString &warning : failResult.warnings)
        fallbackWarned = fallbackWarned || warning.contains(QStringLiteral("回退规则结果"));
    QVERIFY(fallbackWarned);
    const ExpandedKeyword *ruleKeyword = findKeyword(failResult, QStringLiteral("智能指针"));
    QVERIFY(ruleKeyword != nullptr);
    QCOMPARE(ruleKeyword->source, KeywordSource::DomainPack);
    for (const ExpandedKeyword &kw : failResult.keywords)
        QVERIFY(kw.source != KeywordSource::Llm);
    QVERIFY(findDim(failResult, QStringLiteral("llm-entanglement")) == nullptr);
}

void TestDiscoveryUnderstanding::domainProfileStoreUserFileOverridesAndExtends()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString discoveryDir = dir.path() + QStringLiteral("/discovery");
    QVERIFY(QDir().mkpath(discoveryDir));
    const QString path = discoveryDir + QStringLiteral("/domain_profiles.json");
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(kUserProfilesJson);
        file.close();
    }

    DomainProfileStore store(path);
    QVERIFY(store.loadError().isOk());
    QVERIFY(store.userOverrideLoaded());
    QCOMPARE(store.version(), QStringLiteral("user-1"));
    QCOMPARE(store.genericDimensions().size(), 13); // 12 内置 + 1 用户新增
    QCOMPARE(store.profiles().size(), 15);           // 14 内置（qt 被覆盖）+ 1 新增（无效包被跳过）
    bool warnedInvalid = false;
    for (const QString &warning : store.warnings())
        warnedInvalid = warnedInvalid || warning.contains(QStringLiteral("缺少 id/name"));
    QVERIFY(warnedInvalid);

    const DomainProfile *qt = store.match(QStringLiteral("Qt"));
    QVERIFY(qt != nullptr);
    QCOMPARE(qt->id, QStringLiteral("qt"));
    QCOMPARE(qt->name, QStringLiteral("Qt 自定义包"));
    QCOMPARE(qt->specificField, QStringLiteral("用户覆盖后的 Qt 描述"));
    QCOMPARE(qt->dimensions.size(), 1);
    QCOMPARE(qt->dimensions.first().key, QStringLiteral("core"));

    const DomainProfile *quantum = store.match(QStringLiteral("量子计算"));
    QVERIFY(quantum != nullptr);
    QCOMPARE(quantum->id, QStringLiteral("quantum"));
    QCOMPARE(quantum->primaryDomain, QStringLiteral("物理学"));

    TopicUnderstandingService service(store);
    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("量子计算");
    TopicUnderstandingResult result;
    QVERIFY(service.analyze(request, &result).isOk());
    QCOMPARE(result.profile.primaryDomain, QStringLiteral("物理学"));
    QCOMPARE(result.profile.domainPackId, QStringLiteral("quantum"));
    QVERIFY(findDim(result, QStringLiteral("custom-dim")) != nullptr);
    QVERIFY(findDim(result, QStringLiteral("qubits")) != nullptr);
    const ExpandedKeyword *qubit = findKeyword(result, QStringLiteral("量子比特"));
    QVERIFY(qubit != nullptr);
    QCOMPARE(qubit->dimension, QStringLiteral("qubits"));
    QCOMPARE(qubit->source, KeywordSource::DomainPack);
    QVERIFY(qubit->recommendedQuery.contains(QStringLiteral("原理")));
    const ExpandedKeyword *qubitEn = findKeyword(result, QStringLiteral("qubit"));
    QVERIFY(qubitEn != nullptr);
    QCOMPARE(qubitEn->language, QStringLiteral("en"));
    QCOMPARE(qubitEn->recommendedQuery, QStringLiteral("qubit explained"));

    // ---- 用户文件损坏：只记 warning，内置数据仍可用 ----
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("{ this is not valid json ");
        file.close();
    }
    DomainProfileStore broken(path);
    QVERIFY(broken.loadError().isOk());
    QVERIFY(!broken.userOverrideLoaded());
    QCOMPARE(broken.profiles().size(), 14);
    QVERIFY(!broken.warnings().isEmpty());
    bool parseWarned = false;
    for (const QString &warning : broken.warnings())
        parseWarned = parseWarned || warning.contains(QStringLiteral("用户领域配置加载失败"));
    QVERIFY(parseWarned);
    const DomainProfile *cpp = broken.match(QStringLiteral("C++"));
    QVERIFY(cpp != nullptr);
    QCOMPARE(cpp->id, QStringLiteral("cpp"));

    // ---- 默认用户路径遵循 AppPaths（测试覆盖根目录，不碰真实用户目录）----
    QTemporaryDir defaultDir;
    QVERIFY(defaultDir.isValid());
    QVERIFY(QDir().mkpath(defaultDir.path() + QStringLiteral("/data/discovery")));
    {
        QFile file(defaultDir.path() + QStringLiteral("/data/discovery/domain_profiles.json"));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(kUserProfilesJson);
        file.close();
    }
    struct OverrideGuard
    {
        ~OverrideGuard() { AppPaths::clearOverrideRoot(); }
    } guard;
    AppPaths::setOverrideRoot(defaultDir.path());
    DomainProfileStore defaultStore;
    QVERIFY(defaultStore.userOverrideLoaded());
    QCOMPARE(defaultStore.profiles().size(), 15);
    QCOMPARE(defaultStore.userProfilesPath(),
             defaultDir.path() + QStringLiteral("/data/discovery/domain_profiles.json"));
}

void TestDiscoveryUnderstanding::queryPlannerGeneratesMultiDimensionQueriesWithinBudget()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));
    TopicUnderstandingService service(store);

    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("C++");
    TopicUnderstandingResult understanding;
    QVERIFY(service.analyze(request, &understanding).isOk());

    DiscoveryConfig config;
    config.maxQueriesPerNode = 8;

    QList<QueryProviderTarget> targets;
    QueryProviderTarget target;
    target.providerId = QStringLiteral("demo");
    target.sourceType = QStringLiteral("encyclopedia");
    target.languages = QStringList{QStringLiteral("zh"), QStringLiteral("en")};
    target.credibility = 0.7;
    targets.append(target);

    QueryPlanner planner;
    QList<PlannedQuery> plan;
    QVERIFY(planner.plan(understanding, targets, config, &plan).isOk());
    QVERIFY(!plan.isEmpty());

    QSet<QString> dimensions;
    QSet<QString> rootDimensions;
    bool hasZh = false;
    bool hasEn = false;
    bool hasRootQuery = false;
    const QString topicNorm = TermNormalizer::normalize(QStringLiteral("C++"), false).normalized;
    QHash<QString, int> perKeyword;
    int selectedCount = 0;

    for (const PlannedQuery &query : plan)
    {
        QVERIFY(!query.keyword.isEmpty());
        QVERIFY(!query.normalizedKeyword.isEmpty());
        QVERIFY(!query.queryText.isEmpty());
        QVERIFY(!query.normalizedQuery.isEmpty());
        QVERIFY(!query.language.isEmpty());
        QVERIFY(!query.dimension.isEmpty());
        QVERIFY(!query.intent.isEmpty());
        QVERIFY(!query.reason.isEmpty());
        QCOMPARE(query.providerId, QStringLiteral("demo"));
        QCOMPARE(query.sourceType, QStringLiteral("encyclopedia"));
        QVERIFY(query.priority > 0.0);
        QVERIFY(query.priority <= 1.0);
        QVERIFY(!query.queryText.contains(QLatin1Char('{')));
        QVERIFY(!query.queryText.contains(QLatin1Char('}')));
        perKeyword[query.normalizedKeyword] += 1;
        dimensions.insert(query.dimension);
        hasZh = hasZh || query.language == QStringLiteral("zh");
        hasEn = hasEn || query.language == QStringLiteral("en");
        if (query.normalizedKeyword == topicNorm)
        {
            hasRootQuery = true;
            rootDimensions.insert(query.dimension);
        }
        ++selectedCount;
    }
    QCOMPARE(selectedCount, plan.size());
    QVERIFY(hasZh);
    QVERIFY(hasEn);
    QVERIFY(dimensions.size() >= 4);
    QVERIFY(hasRootQuery);
    QVERIFY(rootDimensions.size() >= 3);
    for (auto it = perKeyword.constBegin(); it != perKeyword.constEnd(); ++it)
        QVERIFY2(it.value() <= config.maxQueriesPerNode, qPrintable(it.key()));
    // 根主题预算饱和：至少达到 8 条（默认预算）以内的高优先级查询。
    QCOMPARE(perKeyword.value(topicNorm), 8);

    bool rootZh = false;
    bool rootEn = false;
    for (const PlannedQuery &query : plan)
    {
        if (query.normalizedKeyword == topicNorm)
        {
            rootZh = rootZh || query.language == QStringLiteral("zh");
            rootEn = rootEn || query.language == QStringLiteral("en");
        }
    }
    QVERIFY(rootZh);
    QVERIFY(rootEn);

    // 查询文本不含未替换占位符，且推荐查询/维度查询都来自已生成的维度模板。
    for (const PlannedQuery &query : plan)
    {
        QVERIFY(!query.queryText.contains(QStringLiteral("{topic}")));
        QVERIFY(!query.queryText.contains(QStringLiteral("{keyword}")));
        QVERIFY(!query.queryText.contains(QStringLiteral("{dimension}")));
    }
}

void TestDiscoveryUnderstanding::queryPlannerAdaptsToProviderLanguagesCapabilitiesAndSourceMetadata()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));
    TopicUnderstandingService service(store);

    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("C++");
    TopicUnderstandingResult understanding;
    QVERIFY(service.analyze(request, &understanding).isOk());

    DiscoveryConfig config;
    config.maxQueriesPerNode = 6;
    QList<QueryProviderTarget> targets;

    QueryProviderTarget enAcademic;
    enAcademic.providerId = QStringLiteral("en-academic");
    enAcademic.sourceType = QStringLiteral("academic");
    enAcademic.languages = QStringList{QStringLiteral("en")};
    enAcademic.credibility = 0.8;
    targets.append(enAcademic);

    QueryProviderTarget zhEncyclopedia;
    zhEncyclopedia.providerId = QStringLiteral("zh-encyclopedia");
    zhEncyclopedia.sourceType = QStringLiteral("encyclopedia");
    zhEncyclopedia.languages = QStringList{QStringLiteral("zh")};
    zhEncyclopedia.credibility = 0.7;
    targets.append(zhEncyclopedia);

    QueryProviderTarget disabled;
    disabled.providerId = QStringLiteral("no-search");
    disabled.sourceType = QStringLiteral("other");
    disabled.languages = QStringList{QStringLiteral("zh"), QStringLiteral("en")};
    disabled.keywordSearch = false;
    targets.append(disabled);

    QueryProviderTarget anyLanguage;
    anyLanguage.providerId = QStringLiteral("any-lang");
    anyLanguage.sourceType = QStringLiteral("general_web");
    anyLanguage.languages.clear();
    anyLanguage.credibility = 0.5;
    targets.append(anyLanguage);

    QueryPlanner planner;
    QList<PlannedQuery> plan;
    QVERIFY(planner.plan(understanding, targets, config, &plan).isOk());
    QVERIFY(!plan.isEmpty());

    QSet<QString> providersSeen;
    bool anyLangZh = false;
    bool anyLangEn = false;
    for (const PlannedQuery &query : plan)
    {
        providersSeen.insert(query.providerId);
        QVERIFY(query.providerId != QStringLiteral("no-search"));
        if (query.providerId == QStringLiteral("en-academic"))
        {
            QCOMPARE(query.language, QStringLiteral("en"));
            QCOMPARE(query.sourceType, QStringLiteral("academic"));
        }
        else if (query.providerId == QStringLiteral("zh-encyclopedia"))
        {
            QCOMPARE(query.language, QStringLiteral("zh"));
            QCOMPARE(query.sourceType, QStringLiteral("encyclopedia"));
        }
        else if (query.providerId == QStringLiteral("any-lang"))
        {
            QCOMPARE(query.sourceType, QStringLiteral("general_web"));
            anyLangZh = anyLangZh || query.language == QStringLiteral("zh");
            anyLangEn = anyLangEn || query.language == QStringLiteral("en");
        }
        else
        {
            QFAIL(qPrintable(QStringLiteral("unexpected provider: %1").arg(query.providerId)));
        }
    }
    QVERIFY(providersSeen.contains(QStringLiteral("en-academic")));
    QVERIFY(providersSeen.contains(QStringLiteral("zh-encyclopedia")));
    QVERIFY(providersSeen.contains(QStringLiteral("any-lang")));
    QVERIFY(anyLangZh);
    QVERIFY(anyLangEn);

    // 所有来源都不支持关键词搜索 → 合法空计划。
    QList<QueryProviderTarget> none;
    none.append(disabled);
    QList<PlannedQuery> emptyPlan;
    emptyPlan.append(PlannedQuery());
    QVERIFY(planner.plan(understanding, none, config, &emptyPlan).isOk());
    QVERIFY(emptyPlan.isEmpty());

    // 目标为空 → 使用虚拟默认来源（providerId 为空）仍能规划。
    QList<PlannedQuery> defaultPlan;
    QVERIFY(planner.plan(understanding, {}, config, &defaultPlan).isOk());
    QVERIFY(!defaultPlan.isEmpty());
    for (const PlannedQuery &query : defaultPlan)
    {
        QVERIFY(query.providerId.isEmpty());
        QVERIFY(!query.reason.contains(QStringLiteral("→")));
    }
}

void TestDiscoveryUnderstanding::queryPlannerDeduplicatesBudgetAndIsDeterministic()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));
    TopicUnderstandingService service(store);

    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("C++");
    TopicUnderstandingResult understanding;
    QVERIFY(service.analyze(request, &understanding).isOk());

    QList<QueryProviderTarget> targets;
    QueryProviderTarget target;
    target.providerId = QStringLiteral("demo");
    target.sourceType = QStringLiteral("encyclopedia");
    target.languages = QStringList{QStringLiteral("zh"), QStringLiteral("en")};
    targets.append(target);

    QueryPlanner planner;
    DiscoveryConfig smallConfig;
    smallConfig.maxQueriesPerNode = 2;
    DiscoveryConfig mediumConfig;
    mediumConfig.maxQueriesPerNode = 8;
    DiscoveryConfig singleConfig;
    singleConfig.maxQueriesPerNode = 1;

    QList<PlannedQuery> smallPlan;
    QList<PlannedQuery> mediumPlan;
    QList<PlannedQuery> singlePlan;
    QVERIFY(planner.plan(understanding, targets, smallConfig, &smallPlan).isOk());
    QVERIFY(planner.plan(understanding, targets, mediumConfig, &mediumPlan).isOk());
    QVERIFY(planner.plan(understanding, targets, singleConfig, &singlePlan).isOk());
    QVERIFY(!mediumPlan.isEmpty());
    QVERIFY(mediumPlan.size() > smallPlan.size());
    QVERIFY(mediumPlan.size() > singlePlan.size());

    QHash<QString, int> singleCounts;
    for (const PlannedQuery &query : singlePlan)
        singleCounts[query.normalizedKeyword] += 1;
    for (auto it = singleCounts.constBegin(); it != singleCounts.constEnd(); ++it)
        QVERIFY(it.value() <= 1);

    QHash<QString, int> smallCounts;
    for (const PlannedQuery &query : smallPlan)
        smallCounts[query.normalizedKeyword] += 1;
    for (auto it = smallCounts.constBegin(); it != smallCounts.constEnd(); ++it)
        QVERIFY(it.value() <= 2);

    QSet<QString> dedupeKeys;
    QHash<QString, int> mediumCounts;
    for (const PlannedQuery &query : mediumPlan)
    {
        const QString key = query.providerId + QLatin1Char('|') + query.normalizedQuery;
        QVERIFY2(!dedupeKeys.contains(key), qPrintable(key));
        dedupeKeys.insert(key);
        mediumCounts[query.normalizedKeyword] += 1;
    }
    for (auto it = mediumCounts.constBegin(); it != mediumCounts.constEnd(); ++it)
        QVERIFY(it.value() <= 8);

    // 优先级降序（允许浮点相等）与确定性复现。
    for (int i = 1; i < mediumPlan.size(); ++i)
        QVERIFY(mediumPlan.at(i - 1).priority + 1e-9 >= mediumPlan.at(i).priority);

    QList<PlannedQuery> repeated;
    QVERIFY(planner.plan(understanding, targets, mediumConfig, &repeated).isOk());
    QCOMPARE(repeated.size(), mediumPlan.size());
    for (int i = 0; i < mediumPlan.size(); ++i)
    {
        const PlannedQuery &a = mediumPlan.at(i);
        const PlannedQuery &b = repeated.at(i);
        QCOMPARE(a.keyword, b.keyword);
        QCOMPARE(a.normalizedKeyword, b.normalizedKeyword);
        QCOMPARE(a.queryText, b.queryText);
        QCOMPARE(a.normalizedQuery, b.normalizedQuery);
        QCOMPARE(a.language, b.language);
        QCOMPARE(a.dimension, b.dimension);
        QCOMPARE(a.intent, b.intent);
        QCOMPARE(a.providerId, b.providerId);
        QCOMPARE(a.sourceType, b.sourceType);
        QCOMPARE(a.reason, b.reason);
        QCOMPARE(a.priority, b.priority);
    }
}

void TestDiscoveryUnderstanding::queryPlannerValidatesArgumentsAndHandlesEmptyInputs()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    DomainProfileStore store(missingUserPath(dir));
    TopicUnderstandingService service(store);
    QueryPlanner planner;
    DiscoveryConfig config;
    QList<QueryProviderTarget> targets;
    QueryProviderTarget target;
    target.providerId = QStringLiteral("p");
    targets.append(target);

    TopicUnderstandingRequest request;
    request.topic = QStringLiteral("C++");
    TopicUnderstandingResult understanding;
    QVERIFY(service.analyze(request, &understanding).isOk());

    // null 输出
    QCOMPARE(planner.plan(understanding, targets, config, nullptr).code(),
             ErrorCode::InvalidArgument);

    // 空主题
    TopicUnderstandingResult emptyTopic;
    QList<PlannedQuery> plan;
    plan.append(PlannedQuery());
    QCOMPARE(planner.plan(emptyTopic, targets, config, &plan).code(), ErrorCode::InvalidArgument);
    QVERIFY(plan.isEmpty());

    // 非法预算
    DiscoveryConfig zeroBudget;
    zeroBudget.maxQueriesPerNode = 0;
    QCOMPARE(planner.plan(understanding, targets, zeroBudget, &plan).code(),
             ErrorCode::InvalidArgument);
    QVERIFY(plan.isEmpty());
    DiscoveryConfig negativeBudget;
    negativeBudget.maxQueriesPerNode = -3;
    QCOMPARE(planner.plan(understanding, targets, negativeBudget, &plan).code(),
             ErrorCode::InvalidArgument);
    QVERIFY(plan.isEmpty());

    // 关键词为空但画像主题有效 → 自动补充根主题查询
    TopicUnderstandingResult keywordsEmpty;
    keywordsEmpty.profile.topic = QStringLiteral("C++");
    QVERIFY(planner.plan(keywordsEmpty, targets, config, &plan).isOk());
    QVERIFY(!plan.isEmpty());
    const QString topicNorm = TermNormalizer::normalize(QStringLiteral("C++"), false).normalized;
    bool rootPresent = false;
    for (const PlannedQuery &query : plan)
        rootPresent = rootPresent || query.normalizedKeyword == topicNorm;
    QVERIFY(rootPresent);

    // 主题理解参数校验
    TopicUnderstandingRequest emptyRequest;
    TopicUnderstandingResult result;
    QCOMPARE(service.analyze(emptyRequest, &result).code(), ErrorCode::InvalidArgument);
    QVERIFY(result.keywords.isEmpty());
    QCOMPARE(service.analyze(request, nullptr).code(), ErrorCode::InvalidArgument);
}

void TestDiscoveryUnderstanding::discoveryConfigDefaultsAreReasonable()
{
    const DiscoveryConfig config;
    QCOMPARE(config.maxDepth, 3);
    QCOMPARE(config.maxNodes, 80);
    QCOMPARE(config.maxPages, 60);
    QCOMPARE(config.maxQueriesPerNode, 8);
    QCOMPARE(config.maxResultsPerQuery, 10);
    QCOMPARE(config.maxRuntimeSeconds, 300);
    QCOMPARE(config.minPriority, 0.0);
    QCOMPARE(config.staleRoundsToStop, 2);
    QCOMPARE(config.minNewNodesPerRound, 1);
    QVERIFY(config.providers.isEmpty());
    QVERIFY(!config.useLlmEnhancement);

    const ExpandedKeyword keyword;
    QCOMPARE(keyword.validationStatus, KeywordValidationStatus::Unverified);
    QCOMPARE(keyword.relationToRoot, KeywordRelationKind::Related);

    const TopicProfile profile;
    QCOMPARE(profile.generatedBy, QStringLiteral("rule-v1"));
    QCOMPARE(profile.algorithmVersion, QStringLiteral("e11-topic-v1"));
    QCOMPARE(profile.confidence, 0.0);

    const TopicUnderstandingResult result;
    QVERIFY(result.dimensions.isEmpty());
    QVERIFY(result.keywords.isEmpty());
    QVERIFY(result.warnings.isEmpty());
}

QTEST_MAIN(TestDiscoveryUnderstanding)
#include "test_discovery_understanding.moc"
