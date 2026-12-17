#include <QtTest/QtTest>

#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QUrl>

#include <memory>

#include "Application/KnowledgeCandidateExtractor.h"
#include "Application/KnowledgeService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Discovery.h"
#include "Domain/Knowledge.h"
#include "Infrastructure/Database.h"
#include "Presentation/pages/HomePage.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::infra;
using namespace kf::application;
using namespace kf::presentation;

namespace
{

QString fixtureUrl(const QString &slug)
{
    return QStringLiteral("https://docs.test/") + slug;
}

QString slugFor(const QString &keyword)
{
    const QString norm = KnowledgeCandidateExtractor::normalizeKeyword(keyword);
    if (norm == QStringLiteral("c++"))
        return QStringLiteral("cpp");
    if (norm == QStringLiteral("内存管理"))
        return QStringLiteral("memory");
    if (norm == QStringLiteral("智能指针"))
        return QStringLiteral("smart");
    return QString();
}

DiscoverySourceCallbacks makeOfflineCallbacks()
{
    const QHash<QString, QString> pages{
        {QStringLiteral("cpp"), QStringLiteral(
             "<html><body><h1>C++</h1><h2>内存管理</h2><h2>智能指针</h2></body></html>")},
        {QStringLiteral("memory"), QStringLiteral(
             "<html><body><h1>内存管理</h1><h2>智能指针</h2></body></html>")},
        {QStringLiteral("smart"), QStringLiteral(
             "<html><body><h1>智能指针</h1><p>智能指针用于自动释放内存。</p></body></html>")},
    };
    DiscoverySourceCallbacks cb;
    cb.search = [pages](const QString &keyword, const QString &, int,
                        const QStringList &, CancellationToken,
                        QList<SearchResultItem> *out) -> AppError {
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null output"));
        out->clear();
        const QString slug = slugFor(keyword);
        if (slug.isEmpty() || !pages.contains(slug))
            return AppError::ok();
        SearchResultItem item;
        item.providerId = QStringLiteral("fixture");
        item.sourceName = QStringLiteral("Fixture Docs");
        item.sourceType = QStringLiteral("official_docs");
        item.title = keyword;
        item.url = QUrl(fixtureUrl(slug));
        item.snippet = QStringLiteral("fixture %1").arg(keyword);
        out->append(item);
        return AppError::ok();
    };
    cb.fetch = [pages](const QString &url, CancellationToken, QString *content, QString *title,
                       QString *effectiveUrl) -> AppError {
        if (!content)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null content"));
        const QString prefix = QStringLiteral("https://docs.test/");
        const QString key = url.startsWith(prefix) ? url.mid(prefix.size()) : QString();
        if (key.isEmpty() || !pages.contains(key))
            return AppError(ErrorCode::NotFound, QStringLiteral("not found"));
        *content = pages.value(key);
        if (title)
            *title = key;
        if (effectiveUrl)
            *effectiveUrl = url;
        return AppError::ok();
    };
    return cb;
}

} // namespace

/**
 * 验收标准：用户输入 C++，一次点击后得到知识体系。
 * 过程不允许要求选择来源、勾选关键词或逐条确认候选。
 */
class TestQuickDiscovery : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void oneClickBuildsCppKnowledgeSystem();

private:
    QTemporaryDir m_dir;
    std::unique_ptr<Database> m_db;
    std::unique_ptr<SubjectService> m_subjects;
    std::unique_ptr<KnowledgeService> m_knowledge;
};

void TestQuickDiscovery::initTestCase()
{
    AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<Database>();
    QVERIFY(m_db->open(m_dir.path() + QStringLiteral("/quick.db")).isOk());
    m_subjects = std::make_unique<SubjectService>(*m_db);
    m_knowledge = std::make_unique<KnowledgeService>(*m_db);
}

void TestQuickDiscovery::oneClickBuildsCppKnowledgeSystem()
{
    QuickDiscoveryServices services;
    services.subjects = m_subjects.get();
    services.knowledge = m_knowledge.get();
    services.database = m_db.get();

    // 离线 fixture：完全不访问网络，证明一步式流程自身可用。
    services.discoveryCallbacks = makeOfflineCallbacks();

    HomePage page(services);
    page.show();
    QVERIFY(QTest::qWaitForWindowExposed(&page));

    auto *input = page.findChild<QLineEdit *>(QStringLiteral("topicInput"));
    auto *button = page.findChild<QPushButton *>(QStringLiteral("homeGenerateButton"));
    QVERIFY(input != nullptr);
    QVERIFY(button != nullptr);

    // 用户唯一操作：输入主题 + 点一次按钮。
    input->setText(QStringLiteral("C++"));
    QTest::mouseClick(button, Qt::LeftButton);

    auto *tree = page.findChild<QTreeWidget *>(QStringLiteral("quickResultTree"));
    QVERIFY(tree != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 20000);

    bool hasCpp = false;
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
    {
        if (tree->topLevelItem(i)->text(0).contains(QStringLiteral("C++")))
            hasCpp = true;
    }
    QVERIFY(hasCpp);

    QList<Subject> subjects;
    int count = 0;
    QVERIFY(m_subjects->list(&count, &subjects).isOk());
    QVERIFY(count >= 1);
    qint64 subjectId = 0;
    for (const Subject &s : subjects)
    {
        if (s.name == QStringLiteral("C++"))
            subjectId = s.id;
    }
    QVERIFY(subjectId > 0);

    QList<KnowledgeNode> nodes;
    QVERIFY(m_knowledge->list(subjectId, &nodes).isOk());
    QVERIFY2(nodes.size() >= 3, "one click must produce a knowledge system, not just a root node");
    int confirmed = 0;
    for (const KnowledgeNode &n : nodes)
    {
        if (n.reviewStatus == KnowledgeReviewStatus::Confirmed)
            ++confirmed;
    }
    QVERIFY2(confirmed >= 3, "generated knowledge points must be accepted automatically");
}

QTEST_MAIN(TestQuickDiscovery)
#include "test_quick_discovery.moc"
