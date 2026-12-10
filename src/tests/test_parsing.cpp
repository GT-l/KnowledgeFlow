#include <QtTest/QtTest>

#include <QSqlQuery>
#include <QTemporaryDir>

#include <memory>

#include "Application/ParseResourcesUseCase.h"
#include "Domain/AppPaths.h"
#include "Domain/CancellationToken.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/HtmlContentParser.h"
#include "Infrastructure/ResourceRepository.h"

using namespace kf;

/**
 * @brief A06 测试：固定 HTML fixture、去噪、实体解码、段落定位、
 *        空正文失败、持久化与去重。不访问外部网络。
 */
class TestParsing : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void parsesStandardArticleAndKeepsOffsets();
    void decodesEntitiesAndNormalizesWhitespace();
    void extractsListsAndPreBlocks();
    void emptyBodyFailsAndKeepsRawStatus();
    void parseAllPersistsCleanedSegments();
    void duplicateCleanedContentIsDeprecated();
    void doesNotOverwriteCleanedResource();
    void plainTextFallbackStillProducesContent();
    void cancelledBatchStops();

private:
    qint64 newSubject(const QString &name);
    qint64 insertRaw(qint64 subjectId, const QString &title, const QString &url,
                     const QString &html, const QString &rawHash);
    QString statusOf(qint64 resourceId);
    int segmentCount(qint64 resourceId);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<infra::ResourceRepository> m_repo;
    std::unique_ptr<infra::HtmlContentParser> m_parser;
    std::unique_ptr<application::ParseResourcesUseCase> m_useCase;
    int m_subjectSeq = 0;
};

void TestParsing::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY(m_db->open(m_dir.path() + QStringLiteral("/parsing-test.db")).isOk());
    m_repo = std::make_unique<infra::ResourceRepository>(*m_db);
    m_parser = std::make_unique<infra::HtmlContentParser>();
    m_useCase = std::make_unique<application::ParseResourcesUseCase>(*m_parser, *m_repo);
}

qint64 TestParsing::newSubject(const QString &name)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO subjects (name,keyword,description,status,created_at,updated_at) "
        "VALUES (:name,'','','active',:ts,:ts)"));
    q.bindValue(QStringLiteral(":name"), name);
    q.bindValue(QStringLiteral(":ts"), infra::Database::nowIsoUtc());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

qint64 TestParsing::insertRaw(qint64 subjectId, const QString &title, const QString &url,
                              const QString &html, const QString &rawHash)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO resources "
        "(subject_id,title,url,source_name,author,published_at,fetched_at,content,"
        "content_hash,language,status,error_message,created_at,updated_at) "
        "VALUES (:s,:t,:u,'fixture','','',:ts,:c,:h,'zh','raw','',:ts,:ts)"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":t"), title);
    q.bindValue(QStringLiteral(":u"), url);
    q.bindValue(QStringLiteral(":ts"), infra::Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":c"), html);
    q.bindValue(QStringLiteral(":h"), rawHash);
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

QString TestParsing::statusOf(qint64 resourceId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT status FROM resources WHERE id=:id"));
    q.bindValue(QStringLiteral(":id"), resourceId);
    if (!q.exec() || !q.next())
        return QString();
    return q.value(0).toString();
}

int TestParsing::segmentCount(qint64 resourceId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM resource_segments WHERE resource_id=:r"));
    q.bindValue(QStringLiteral(":r"), resourceId);
    if (!q.exec() || !q.next())
        return -1;
    return q.value(0).toInt();
}

void TestParsing::parsesStandardArticleAndKeepsOffsets()
{
    const QString html = QStringLiteral(
        "<html lang=\"zh-CN\"><head><title>  线程同步  </title>"
        "<style>.x{color:red}</style></head><body>"
        "<nav><a href=\"/\">首页 导航噪声</a></nav>"
        "<h1>Mutex 互斥锁</h1>"
        "<p>mutex 用于 <b>保护</b> 共享数据，避免竞态。</p>"
        "<script>alert('noise');</script>"
        "<p>lock_guard 是 RAII 封装。</p>"
        "<footer>版权所有 广告</footer></body></html>");

    domain::CleanDocument doc;
    const domain::AppError error = m_parser->parse(html, &doc);
    QVERIFY2(error.isOk(), qPrintable(error.message()));
    QCOMPARE(doc.title, QStringLiteral("线程同步"));
    QCOMPARE(doc.language, QStringLiteral("zh-CN"));
    QVERIFY(doc.segments.size() >= 3);
    QCOMPARE(doc.segments.first().heading, QStringLiteral("Mutex 互斥锁"));
    QVERIFY(doc.fullText.contains(QStringLiteral("mutex 用于 保护 共享数据")));
    QVERIFY(!doc.fullText.contains(QStringLiteral("导航噪声")));
    QVERIFY(!doc.fullText.contains(QStringLiteral("广告")));
    QVERIFY(!doc.fullText.contains(QStringLiteral("alert")));
    QVERIFY(!doc.contentHash.isEmpty());

    const domain::DocumentSegment &first = doc.segments.first();
    QVERIFY(first.startOffset >= 0);
    QVERIFY(first.endOffset > first.startOffset);
    QVERIFY(html.mid(first.startOffset, first.endOffset - first.startOffset)
                .contains(QStringLiteral("Mutex 互斥锁")));

    const qint64 subjectId = newSubject(QStringLiteral("A06-ARTICLE-%1").arg(++m_subjectSeq));
    const qint64 resourceId = insertRaw(subjectId, QStringLiteral("原文"),
                                        QStringLiteral("https://example.test/a"), html,
                                        QStringLiteral("raw-a"));
    QVERIFY(resourceId > 0);
    application::ParseResourcesUseCase::Result result;
    QVERIFY(m_useCase->parseOne(resourceId, &doc, &result).isOk());
    QCOMPARE(result.parsed, 1);
    QCOMPARE(statusOf(resourceId), QStringLiteral("cleaned"));
    QVERIFY(segmentCount(resourceId) >= 3);
}

void TestParsing::decodesEntitiesAndNormalizesWhitespace()
{
    const QString html = QStringLiteral(
        "<html><body><p>A &amp; B &lt; C &gt; D &quot;E&quot; &#39;F&#39; &nbsp;   G</p>"
        "</body></html>");
    domain::CleanDocument doc;
    QVERIFY(m_parser->parse(html, &doc).isOk());
    QCOMPARE(doc.fullText, QStringLiteral("A & B < C > D \"E\" 'F' G"));
}

void TestParsing::extractsListsAndPreBlocks()
{
    const QString html = QStringLiteral(
        "<html><body><ul><li>第一项 线程</li><li>第二项 锁</li></ul>"
        "<pre>int main() { return 0; }</pre>"
        "<blockquote>引用说明也要保留</blockquote></body></html>");
    domain::CleanDocument doc;
    QVERIFY(m_parser->parse(html, &doc).isOk());
    QVERIFY(doc.fullText.contains(QStringLiteral("第一项 线程")));
    QVERIFY(doc.fullText.contains(QStringLiteral("int main()")));
    QVERIFY(doc.fullText.contains(QStringLiteral("引用说明也要保留")));
    QVERIFY(doc.segments.size() >= 3);
}

void TestParsing::emptyBodyFailsAndKeepsRawStatus()
{
    const QString html = QStringLiteral(
        "<html><head><title>空页面</title></head><body>"
        "<nav>只有导航</nav><script>var x = 1;</script><footer>广告</footer>"
        "</body></html>");

    domain::CleanDocument doc;
    const domain::AppError error = m_parser->parse(html, &doc);
    QCOMPARE(error.code(), domain::ErrorCode::ParseError);

    const qint64 subjectId = newSubject(QStringLiteral("A06-EMPTY-%1").arg(++m_subjectSeq));
    const qint64 resourceId = insertRaw(subjectId, QStringLiteral("空页面"),
                                        QStringLiteral("https://example.test/empty"), html,
                                        QStringLiteral("raw-empty"));
    application::ParseResourcesUseCase::Result result;
    const domain::AppError useError = m_useCase->parseOne(resourceId, nullptr, &result);
    QCOMPARE(useError.code(), domain::ErrorCode::ParseError);
    QCOMPARE(result.failed, 1);
    QCOMPARE(statusOf(resourceId), QStringLiteral("failed"));
    QCOMPARE(segmentCount(resourceId), 0);

    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT error_message FROM resources WHERE id=:id"));
    q.bindValue(QStringLiteral(":id"), resourceId);
    QVERIFY(q.exec() && q.next());
    QVERIFY(q.value(0).toString().contains(QStringLiteral("no readable content")));
}

void TestParsing::parseAllPersistsCleanedSegments()
{
    const qint64 subjectId = newSubject(QStringLiteral("A06-BATCH-%1").arg(++m_subjectSeq));
    const QString html1 = QStringLiteral("<html><body><h1>主题一</h1><p>内容一说明。</p></body></html>");
    const QString html2 = QStringLiteral("<html><body><h1>主题二</h1><p>内容二说明。</p></body></html>");
    const qint64 id1 = insertRaw(subjectId, QStringLiteral("一"),
                                 QStringLiteral("https://example.test/1"), html1,
                                 QStringLiteral("raw-1"));
    const qint64 id2 = insertRaw(subjectId, QStringLiteral("二"),
                                 QStringLiteral("https://example.test/2"), html2,
                                 QStringLiteral("raw-2"));
    QVERIFY(id1 > 0 && id2 > 0);

    application::ParseResourcesUseCase::Result result;
    QVERIFY(m_useCase->parseAll(subjectId, domain::CancellationToken(), &result).isOk());
    QCOMPARE(result.parsed, 2);
    QCOMPARE(result.failed, 0);
    QCOMPARE(statusOf(id1), QStringLiteral("cleaned"));
    QCOMPARE(statusOf(id2), QStringLiteral("cleaned"));
    QVERIFY(segmentCount(id1) >= 2);
    QVERIFY(segmentCount(id2) >= 2);

    domain::ResourceRecord record;
    QVERIFY(m_repo->findById(id1, &record).isOk());
    QCOMPARE(record.status, QStringLiteral("cleaned"));
    QVERIFY(!record.contentHash.isEmpty());
    QVERIFY(record.contentHash != QStringLiteral("raw-1"));
}

void TestParsing::duplicateCleanedContentIsDeprecated()
{
    const qint64 subjectId = newSubject(QStringLiteral("A06-DUP-%1").arg(++m_subjectSeq));
    const QString text = QStringLiteral("<p>完全相同的正文内容用于去重检查</p>");
    const qint64 id1 = insertRaw(subjectId, QStringLiteral("原稿"),
                                 QStringLiteral("https://example.test/dup1"), text,
                                 QStringLiteral("raw-dup1"));
    const qint64 id2 = insertRaw(subjectId, QStringLiteral("镜像"),
                                 QStringLiteral("https://example.test/dup2"),
                                 QStringLiteral("<div>前缀</div>") + text,
                                 QStringLiteral("raw-dup2"));

    application::ParseResourcesUseCase::Result result;
    QVERIFY(m_useCase->parseAll(subjectId, domain::CancellationToken(), &result).isOk());
    QCOMPARE(result.parsed, 1);
    QCOMPARE(result.skipped, 1);
    const qint64 deprecatedId = statusOf(id1) == QStringLiteral("deprecated") ? id1 : id2;
    QCOMPARE(statusOf(deprecatedId), QStringLiteral("deprecated"));
    QCOMPARE(segmentCount(deprecatedId), 0);
}

void TestParsing::doesNotOverwriteCleanedResource()
{
    const qint64 subjectId = newSubject(QStringLiteral("A06-PROTECT-%1").arg(++m_subjectSeq));
    const qint64 id = insertRaw(subjectId, QStringLiteral("保护"),
                                QStringLiteral("https://example.test/protect"),
                                QStringLiteral("<p>用户已经确认的内容不应被覆盖</p>"),
                                QStringLiteral("raw-protect"));
    application::ParseResourcesUseCase::Result first;
    QVERIFY(m_useCase->parseOne(id, nullptr, &first).isOk());
    QCOMPARE(first.parsed, 1);
    QVERIFY(m_repo->updateStatus(id, QStringLiteral("confirmed"), QString()) .isOk());

    application::ParseResourcesUseCase::Result second;
    QVERIFY(m_useCase->parseOne(id, nullptr, &second).isOk());
    QCOMPARE(second.skipped, 1);
    QCOMPARE(second.parsed, 0);
    QCOMPARE(statusOf(id), QStringLiteral("confirmed"));
}

void TestParsing::plainTextFallbackStillProducesContent()
{
    domain::CleanDocument doc;
    const domain::AppError error =
        m_parser->parse(QStringLiteral("纯文本正文，没有 HTML 标签。"), &doc);
    QVERIFY2(error.isOk(), qPrintable(error.message()));
    QCOMPARE(doc.segments.size(), 1);
    QCOMPARE(doc.fullText, QStringLiteral("纯文本正文，没有 HTML 标签。"));
}

void TestParsing::cancelledBatchStops()
{
    const qint64 subjectId = newSubject(QStringLiteral("A06-CANCEL-%1").arg(++m_subjectSeq));
    const qint64 id = insertRaw(subjectId, QStringLiteral("取消"),
                                QStringLiteral("https://example.test/cancel"),
                                QStringLiteral("<p>不应被解析</p>"), QStringLiteral("raw-cancel"));
    domain::CancellationToken token;
    token.cancel();
    application::ParseResourcesUseCase::Result result;
    const domain::AppError error = m_useCase->parseAll(subjectId, token, &result);
    QCOMPARE(error.code(), domain::ErrorCode::UserCancelled);
    QCOMPARE(result.parsed, 0);
    QCOMPARE(statusOf(id), QStringLiteral("raw"));
}

QTEST_MAIN(TestParsing)
#include "test_parsing.moc"
