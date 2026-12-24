#include "Application/StarterCourse.h"

#include "Application/SubjectGuard.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/ResourceRepository.h"

static void initCourseResources()
{
    Q_INIT_RESOURCE(kf_resources);
}

namespace kf::application::StarterCourse
{
using namespace domain;

bool supports(const QString &topic)
{
    const auto name = topic.normalized(QString::NormalizationForm_KC).simplified().toLower();
    return name == QStringLiteral("c++") || name == QStringLiteral("cpp")
        || name == QStringLiteral("c++17") || name == QStringLiteral("c++ 入门")
        || name == QStringLiteral("c++入门") || name == QStringLiteral("c++基础");
}

namespace
{
const QJsonArray &lessons()
{
    static const QJsonArray data = [] {
        initCourseResources();
        QFile file(QStringLiteral(":/courses/cpp17.json"));
        if (!file.open(QIODevice::ReadOnly))
            return QJsonArray{};
        return QJsonDocument::fromJson(file.readAll()).array();
    }();
    return data;
}

QString article(const QJsonObject &lesson)
{
    return lesson.value("concept").toString() + QStringLiteral("\n\n")
        + lesson.value("why").toString() + QStringLiteral("\n\n")
        + lesson.value("body").toString() + QStringLiteral("\n\n```cpp\n")
        + lesson.value("code").toString() + QStringLiteral("\n```\n\n输出：")
        + lesson.value("output").toString() + QStringLiteral("\n")
        + lesson.value("explain").toString() + QStringLiteral("\n\n易错点：")
        + lesson.value("pitfall").toString() + QStringLiteral("\n\n动手练习：")
        + lesson.value("practice").toString() + QStringLiteral("\n\n自测：")
        + lesson.value("question").toString() + QStringLiteral("\n参考答案：")
        + lesson.value("answer").toString() + QStringLiteral("\n\n延伸阅读：")
        + lesson.value("reference").toString();
}
}

AppError prepare(infra::Database &db, qint64 subjectId)
{
    const auto access = guard::requireWritableSubject(db, subjectId);
    if (!access.isOk()) return access;
    // 保存课程快照及精确段落。新版课程使用新哈希，不替换旧课时引用的证据。
    ResourceRecord book;
    book.subjectId = subjectId;
    book.sourceName = QStringLiteral("KnowledgeFlow");
    book.title = QStringLiteral("C++17 入门 · 内置讲义");
    book.fetchedAt = infra::Database::nowIsoUtc();
    book.language = QStringLiteral("zh");
    QList<DocumentSegment> chapters;
    for (const auto &entry : lessons())
    {
        const auto lesson = entry.toObject();
        DocumentSegment segment;
        segment.index = chapters.size();
        segment.heading = lesson.value("title").toString();
        segment.headingLevel = lesson.value("module").toBool() ? 1 : 2;
        segment.sectionPath = segment.heading;
        segment.text = article(lesson);
        book.content += segment.heading + QLatin1Char('\n');
        segment.startOffset = book.content.size();
        book.content += segment.text;
        segment.endOffset = book.content.size();
        book.content += QStringLiteral("\n\n");
        chapters.append(segment);
    }
    if (chapters.isEmpty())
        return AppError(ErrorCode::ParseError, QStringLiteral("无法读取内置讲义，请检查安装文件。"));
    book.contentHash = infra::ResourceRepository::hashContent(book.content);
    book.url = QStringLiteral("qrc:/courses/cpp17.json#") + book.contentHash.left(12);
    infra::ResourceRepository resources(db);
    qint64 id = 0;
    auto err = resources.save(book, &id);
    if (err.code() == ErrorCode::AlreadyExists)
    {
        ResourceRecord old;
        err = resources.findByUrl(subjectId, book.url, &old);
        if (!err.isOk()) return err;
        id = old.id;
        book.status = old.status;
    }
    if (!err.isOk()) return err;
    if (book.status != QStringLiteral("cleaned"))
    {
        err = resources.applyCleaned(id, book.title, book.language, book.contentHash, chapters);
        if (!err.isOk()) return err;
    }
    QList<StoredSegment> saved;
    err = resources.listSegments(id, &saved);
    if (!err.isOk()) return err;
    if (saved.size() != chapters.size())
        return AppError(ErrorCode::ParseError, QStringLiteral("内置讲义段落不完整，请重新导入。"));
    infra::KnowledgeRepository knowledge(db);
    qint64 parent = 0;
    for (const auto &segment : saved)
    {
        if (segment.index < 0 || segment.index >= chapters.size()
            || segment.text != chapters.at(segment.index).text
            || segment.heading != chapters.at(segment.index).heading)
            return AppError(ErrorCode::ParseError, QStringLiteral("内置讲义与保存的段落不一致。"));
        const auto lesson = lessons().at(segment.index).toObject();
        KnowledgeCandidate candidate;
        candidate.name = segment.heading;
        candidate.parentId = lesson.value("module").toBool() ? 0 : parent;
        candidate.summary = lesson.value("goal").toString();
        candidate.content = segment.text;
        candidate.contentOrigin = QStringLiteral("source_quote");
        candidate.algorithm = QStringLiteral("starter-course");
        candidate.algorithmVersion = book.contentHash.left(12);
        candidate.keywords = {QStringLiteral("C++"), segment.heading};
        candidate.difficulty = 1 + segment.index / 3;
        CandidateEvidence evidence;
        evidence.resourceId = id;
        evidence.segmentId = segment.id;
        evidence.evidenceStart = 0;
        evidence.evidenceEnd = segment.text.size();
        evidence.evidenceText = segment.text;
        evidence.weight = 1.0;
        candidate.evidence.append(evidence);
        qint64 node = 0;
        infra::KnowledgeRepository::UpsertOutcome outcome;
        err = knowledge.upsertCandidate(subjectId, candidate, &outcome, &node);
        if (!err.isOk()) return err;
        if (lesson.value("module").toBool()) parent = node;
    }
    return AppError::ok();
}

QHash<SectionType, QString> sections(const QString &content)
{
    // 只有与内置讲义完全一致的正文才可复用配套讲解，用户编辑后走普通资料生成。
    for (const auto &entry : lessons())
    {
        const auto lesson = entry.toObject();
        if (!content.startsWith(lesson.value("concept").toString()) || article(lesson) != content)
            continue;
        const auto body = lesson.value("body").toString();
        const auto output = lesson.value("output").toString();
        return {
            {SectionType::Concept, lesson.value("concept").toString()},
            {SectionType::Objective, QStringLiteral("本课目标：") + lesson.value("goal").toString()},
            {SectionType::Why, lesson.value("why").toString()},
            {SectionType::Principle, body},
            {SectionType::Example, QStringLiteral("```cpp\n") + lesson.value("code").toString()
                + QStringLiteral("\n```\n\n预期输出：") + output},
            {SectionType::ExampleWalkthrough, lesson.value("explain").toString()},
            {SectionType::Steps, QStringLiteral("1. 把本课示例保存为 main.cpp。\n2. 使用 C++17 编译运行。\n3. 核对输出 %1，再尝试本课练习。").arg(output)},
            {SectionType::Pitfall, lesson.value("pitfall").toString()},
            {SectionType::Practice, lesson.value("practice").toString()},
            {SectionType::SelfCheck, lesson.value("question").toString() + QStringLiteral("\n参考答案：") + lesson.value("answer").toString()},
            {SectionType::Summary, QStringLiteral("回顾「%1」\n%2").arg(lesson.value("title").toString(), lesson.value("goal").toString())
                + QStringLiteral("\n延伸阅读：") + lesson.value("reference").toString()}
        };
    }
    return {};
}
}
