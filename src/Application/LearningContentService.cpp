#include "Application/LearningContentService.h"

#include <QRegularExpression>
#include <QSet>
#include <QUrl>

#include "Domain/KnowledgeCard.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/LlmConfigStore.h"
#include "Infrastructure/OpenAiCompatibleEnhancer.h"
#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::ErrorCode;

namespace
{

constexpr int kMaxSnippetLength = 180;
constexpr int kMaxSources = 5;

bool isGenericNodeDescription(const QString &text)
{
    const QString t = text.trimmed();
    if (t.isEmpty())
        return true;
    if (t.startsWith(QStringLiteral("知识发现候选")))
        return true;
    if (t.startsWith(QStringLiteral("来自知识发现任务")))
        return true;
    if (t == QStringLiteral("暂无") || t == QStringLiteral("暂无简介")
        || t == QStringLiteral("暂无内容") || t == QStringLiteral("无"))
        return true;
    return false;
}

bool isSystemTrace(const QString &text)
{
    return text.trimmed().startsWith(QStringLiteral("发现节点："));
}

QString clipped(QString text, int maxLength)
{
    text = text.simplified();
    if (text.size() > maxLength)
        text = text.left(maxLength - 1) + QStringLiteral("…");
    return text;
}

QString urlFromText(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("https?://[^\\s）)】\\]\"'<>]+"));
    const QRegularExpressionMatch m = re.match(text);
    return m.hasMatch() ? m.captured(0) : QString();
}

QString sourceLabel(const domain::DiscoveryResultRecord &r)
{
    QString title = r.title.trimmed();
    if (title.isEmpty())
    {
        const QUrl url(r.url);
        title = url.host().isEmpty() ? r.url.trimmed() : url.host();
    }
    return title;
}

/// 从已有正文中挑出「示例 / 例如」段落；找不到返回空。
QString extractExample(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return QString();

    // 1) 围栏代码块：若正文提到示例/例如，优先把代码块作为示例。
    static const QRegularExpression fenceRe(
        QStringLiteral("```[^\\n]*\\n(.*?)```"),
        QRegularExpression::DotMatchesEverythingOption);
    if (trimmed.contains(QStringLiteral("示例")) || trimmed.contains(QStringLiteral("例如"))
        || trimmed.contains(QStringLiteral("例子")))
    {
        const QRegularExpressionMatch fm = fenceRe.match(trimmed);
        if (fm.hasMatch())
        {
            const QString code = fm.captured(1).trimmed();
            if (code.size() >= 8)
                return code;
        }
    }

    const QStringList lines = trimmed.split(QLatin1Char('\n'));
    static const QRegularExpression sectionRe(
        QStringLiteral("^(常见误区|自测|小结|练习|注意|说明)[：:]"));
    static const QRegularExpression headerRe(
        QStringLiteral("^\\s*[#>*\\-]*\\s*(?:示例|示例代码|示例用法|例子)\\s*[：:]\\s*$"));
    static const QRegularExpression inlineRe(QStringLiteral(
        "^\\s*[#>*\\-]*\\s*(?:示例|例如|例)\\s*[一二三四五六七八九十0-9]*\\s*[：:，,]\\s*\\S"));

    // 收集「示例：」小节之后的整段内容（保留代码缩进与换行），
    // 遇到空行或下一个分节标题（常见误区/自测等）为止。
    const auto collectBlock = [&lines](int startLine) -> QString {
        QStringList collected;
        int totalChars = 0;
        for (int j = startLine; j < lines.size(); ++j)
        {
            const QString next = lines.at(j).trimmed();
            if (next.isEmpty())
                break;
            if (sectionRe.match(next).hasMatch())
                break;
            collected.append(lines.at(j));
            totalChars += next.size();
            if (totalChars >= 800)
                break;
        }
        return collected.join(QLatin1Char('\n')).trimmed();
    };

    // 2) 显式的「示例：」独立小节标题优先（微课正文统一使用这种结构）。
    for (int i = 0; i < lines.size(); ++i)
    {
        if (!headerRe.match(lines.at(i)).hasMatch())
            continue;
        const QString block = collectBlock(i + 1);
        if (!block.isEmpty())
            return block;
    }

    // 3) 行内以「示例：/例如：/例：」开头的句子。
    for (int i = 0; i < lines.size(); ++i)
    {
        const QString line = lines.at(i).trimmed();
        if (line.isEmpty() || line.size() < 8 || !inlineRe.match(line).hasMatch())
            continue;
        return line;
    }

    // 4) 较弱的线索：句中提到「示例/例如/举个例子」。
    for (int i = 0; i < lines.size(); ++i)
    {
        const QString line = lines.at(i).trimmed();
        if (line.isEmpty() || line.size() < 8)
            continue;
        const bool cue = line.contains(QStringLiteral("示例")) || line.contains(QStringLiteral("例如"))
                         || line.contains(QStringLiteral("举个例子"));
        if (cue)
            return line;
    }
    return QString();
}

} // namespace

LearningContentService::LearningContentService(infra::Database &db)
    : m_db(db)
{
}

AppError LearningContentService::titleFor(qint64 knowledgeId, QString *outTitle)
{
    if (!outTitle)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("null title output"));
    if (knowledgeId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("knowledge id must be positive"));
    infra::KnowledgeRepository repo(m_db);
    domain::KnowledgeNode node;
    const AppError err = repo.findNode(knowledgeId, &node);
    if (!err.isOk())
        return err;
    const QString name = node.name.trimmed();
    *outTitle = name.isEmpty() ? QStringLiteral("未命名知识点") : name;
    return AppError::ok();
}

AppError LearningContentService::forKnowledge(qint64 knowledgeId, domain::LearningContent *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("null learning content output"));
    if (knowledgeId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("knowledge id must be positive"));
    *out = domain::LearningContent();

    infra::KnowledgeRepository knowledgeRepo(m_db);
    domain::KnowledgeNode node;
    const AppError findErr = knowledgeRepo.findNode(knowledgeId, &node);
    if (!findErr.isOk())
        return findErr;

    QString subjectName;
    domain::Subject subject;
    if (infra::SubjectRepository(m_db).findById(node.subjectId, &subject).isOk())
        subjectName = subject.name.trimmed();

    QList<domain::KnowledgeEvidence> evidence;
    (void)knowledgeRepo.listEvidence(knowledgeId, &evidence);

    QList<domain::DiscoveryResultRecord> results;
    infra::DiscoveryRepository discoveryRepo(m_db);
    (void)discoveryRepo.listResultsByKnowledge(knowledgeId, &results);

    *out = compose(node, subjectName, evidence, results);
    return AppError::ok();
}

bool LearningContentService::hasLessonContent(const domain::KnowledgeNode &node)
{
    const QString content = node.content.trimmed();
    if (content.isEmpty())
        return false;
    if (node.contentOrigin == QStringLiteral("model_generated"))
        return content.size() >= 120;
    // 人工/导入的正文不自动覆盖：只要不是空壳占位就视为已有内容。
    return content.size() >= 40 || !isGenericNodeDescription(node.description);
}

AppError LearningContentService::generateLesson(qint64 knowledgeId,
                                                domain::LearningContent *out,
                                                bool *generated)
{
    if (generated)
        *generated = false;
    if (!out)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("null learning content output"));
    if (knowledgeId <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("knowledge id must be positive"));

    infra::KnowledgeRepository repo(m_db);
    domain::KnowledgeNode node;
    const AppError findErr = repo.findNode(knowledgeId, &node);
    if (!findErr.isOk())
        return findErr;
    if (hasLessonContent(node))
        return forKnowledge(knowledgeId, out);

    QString note;
    const std::shared_ptr<domain::ISemanticEnhancer> enhancer =
        infra::LlmConfigStore::makeEnhancer(&note);
    if (!enhancer)
    {
        return AppError(ErrorCode::LlmUnavailable,
                        note.isEmpty() ? QStringLiteral("AI 增强未启用") : note);
    }
    return generateLesson(knowledgeId, enhancer, out, generated);
}

AppError LearningContentService::generateLesson(
    qint64 knowledgeId, const std::shared_ptr<domain::ISemanticEnhancer> &enhancer,
    domain::LearningContent *out, bool *generated)
{
    if (generated)
        *generated = false;
    if (!out)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("null learning content output"));
    if (knowledgeId <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("knowledge id must be positive"));

    infra::KnowledgeRepository repo(m_db);
    domain::KnowledgeNode node;
    const AppError findErr = repo.findNode(knowledgeId, &node);
    if (!findErr.isOk())
        return findErr;
    if (hasLessonContent(node))
        return forKnowledge(knowledgeId, out);
    if (!enhancer || !enhancer->available())
    {
        return AppError(ErrorCode::LlmUnavailable,
                        QStringLiteral("AI 增强未启用或配置不完整"));
    }

    QString subjectName;
    domain::Subject subject;
    if (infra::SubjectRepository(m_db).findById(node.subjectId, &subject).isOk())
        subjectName = subject.name.trimmed();

    // 参考线索：已有简介 + 原文依据 + 公开资料摘要（模型可参考，不必照抄）。
    QStringList hints;
    if (!isGenericNodeDescription(node.description))
    {
        hints.append(QStringLiteral("已有简介：%1").arg(node.description.trimmed().left(200)));
    }
    QList<domain::KnowledgeEvidence> evidence;
    (void)repo.listEvidence(knowledgeId, &evidence);
    int evidenceCount = 0;
    for (const domain::KnowledgeEvidence &ev : evidence)
    {
        const QString t = ev.evidenceText.trimmed();
        if (t.isEmpty() || isSystemTrace(t))
            continue;
        hints.append(t.left(300));
        if (++evidenceCount >= 4)
            break;
    }
    QList<domain::DiscoveryResultRecord> results;
    (void)infra::DiscoveryRepository(m_db).listResultsByKnowledge(knowledgeId, &results);
    int resultCount = 0;
    for (const domain::DiscoveryResultRecord &r : results)
    {
        const QString snippet = r.snippet.trimmed();
        if (snippet.isEmpty() || snippet.startsWith(QStringLiteral("标签"))
            || snippet.startsWith(QStringLiteral("标签:")))
            continue;
        hints.append(QStringLiteral("《%1》：%2").arg(sourceLabel(r), clipped(snippet, 260)));
        if (++resultCount >= 4)
            break;
    }
    const QString hintText = hints.join(QLatin1Char('\n')).left(2500);

    domain::ResourceKnowledgePoint lesson;
    const AppError genErr = enhancer->generateLesson(subjectName, node.name, hintText, &lesson);
    if (!genErr.isOk())
        return genErr;
    const QString lessonText = domain::formatLessonContent(lesson);
    if (lessonText.trimmed().isEmpty())
    {
        return AppError(ErrorCode::LlmUnavailable,
                        QStringLiteral("模型未返回有效微课内容"));
    }

    const AppError updateErr = repo.applyGeneratedLesson(node.id, lesson.summary, lessonText);
    if (!updateErr.isOk())
        return updateErr;
    if (generated)
        *generated = true;
    return forKnowledge(knowledgeId, out);
}

domain::LearningContent LearningContentService::compose(
    const domain::KnowledgeNode &node,
    const QString &subjectName,
    const QList<domain::KnowledgeEvidence> &evidence,
    const QList<domain::DiscoveryResultRecord> &sources)
{
    domain::LearningContent result;
    result.knowledgeId = node.id;
    result.subjectName = subjectName;
    result.title = node.name.trimmed();
    if (result.title.isEmpty())
        result.title = QStringLiteral("未命名知识点");

    const QString subject = subjectName.trimmed().isEmpty() ? QStringLiteral("当前主题")
                                                            : subjectName.trimmed();

    // ---- 来源列表：先收集 URL，去重限量 ----
    QSet<QString> seenUrls;
    QSet<QString> seenLabels;
    const auto addSource = [&](const QString &title, const QString &url) {
        if (url.trimmed().isEmpty())
            return;
        const QString normUrl = url.trimmed();
        if (seenUrls.contains(normUrl))
            return;
        const QString label = title.trimmed().isEmpty() ? normUrl : title.trimmed();
        if (seenLabels.contains(label))
            return;
        if (result.sources.size() >= kMaxSources)
            return;
        seenUrls.insert(normUrl);
        seenLabels.insert(label);
        result.sources.append(QStringLiteral("《%1》%2").arg(label, normUrl));
    };

    // 公开资料摘要（过滤纯标签噪声）。
    QStringList materialLines;
    for (const domain::DiscoveryResultRecord &r : sources)
    {
        const QString label = sourceLabel(r);
        const QString url = r.url.trimmed();
        if (url.isEmpty() && label.isEmpty())
            continue;
        addSource(label, url);
        const QString snippet = r.snippet.trimmed();
        const bool usableSnippet = !snippet.isEmpty()
                                   && !snippet.startsWith(QStringLiteral("标签："))
                                   && !snippet.startsWith(QStringLiteral("标签:"))
                                   && snippet != label;
        if (usableSnippet && materialLines.size() < 4)
        {
            materialLines.append(QStringLiteral("《%1》：%2")
                                     .arg(label, clipped(snippet, kMaxSnippetLength)));
        }
    }

    // 证据里的来源页面（例如「xxx（来源页面：https://…）」）。
    QStringList evidenceLines;
    for (const domain::KnowledgeEvidence &ev : evidence)
    {
        const QString text = ev.evidenceText.trimmed();
        if (text.isEmpty())
            continue;
        const QString url = !ev.resourceUrl.trimmed().isEmpty() ? ev.resourceUrl.trimmed()
                                                                : urlFromText(text);
        if (!url.isEmpty())
        {
            QString label = ev.resourceTitle.trimmed();
            if (label.isEmpty())
                label = text.section(QStringLiteral("（来源页面"), 0, 0).trimmed();
            addSource(label, url);
        }
        if (isSystemTrace(text))
            continue;
        if (evidenceLines.size() < 4 && !evidenceLines.contains(text))
            evidenceLines.append(clipped(text, kMaxSnippetLength));
    }

    // ---- 内容：结构化知识卡 > 正文 > 有效简介 > 公开资料要点 > 证据 > 学习要点 ----
    const QString nodeContent = node.content.trimmed();
    const domain::KnowledgeCard card =
        domain::KnowledgeCard::fromContent(nodeContent, result.title);
    const QString readableContent = card.isValid() ? card.toReadableText() : nodeContent;
    const QString nodeDescription = node.description.trimmed();
    if (!readableContent.isEmpty())
    {
        result.content = readableContent;
        result.fromNodeContent = true;
    }
    else if (!isGenericNodeDescription(nodeDescription))
    {
        result.content = nodeDescription;
        result.fromNodeContent = true;
    }
    else if (!materialLines.isEmpty())
    {
        result.content = QStringLiteral("来自公开资料的相关内容：\n")
                         + materialLines.join(QLatin1Char('\n'));
    }
    else if (!evidenceLines.isEmpty())
    {
        result.content = QStringLiteral("来自来源页面的线索：\n")
                         + evidenceLines.join(QLatin1Char('\n'));
    }
    else
    {
        const bool isRoot = result.title.compare(subject, Qt::CaseInsensitive) == 0;
        if (isRoot)
        {
            result.content = QStringLiteral(
                                 "「%1」是你正在学习的主题。\n\n"
                                 "学习要点：\n"
                                 "1. 先弄清楚它包含哪些核心概念，以及这些概念之间的关系；\n"
                                 "2. 每学一个概念，都用一个具体例子说明它解决什么问题；\n"
                                 "3. 学完后尝试不看资料，把这个主题的要点讲给别人听。")
                                 .arg(result.title);
        }
        else
        {
            result.content = QStringLiteral(
                                 "「%1」是「%2」知识体系中的一个知识点。\n\n"
                                 "学习要点：\n"
                                 "1. 它是什么：先用自己的话给「%1」下一个定义；\n"
                                 "2. 它解决什么问题：结合「%2」的场景说明它的作用；\n"
                                 "3. 它和谁有关：找出与「%1」相关的已学知识点，说明联系与区别。")
                                 .arg(result.title, subject);
        }
        if (result.sources.isEmpty())
        {
            result.content += QStringLiteral(
                "\n\n（该知识点暂无更详细的正文，可到「知识体系」页补充内容后再回来学习。）");
        }
    }

    // ---- 示例：正文里的示例 > 资料里的示例 > 可操作的来源示例 > 通用自测示例 ----
    QString example;
    if (card.isValid() && !card.examples.isEmpty())
        example = clipped(card.examples.first(), 900);
    if (example.isEmpty())
        example = extractExample(readableContent);
    if (example.isEmpty())
        example = extractExample(nodeDescription);
    if (example.isEmpty())
    {
        for (const domain::DiscoveryResultRecord &r : sources)
        {
            const QString snippet = r.snippet.trimmed();
            if (snippet.contains(QStringLiteral("例如")) || snippet.contains(QStringLiteral("示例"))
                || snippet.contains(QStringLiteral("example"), Qt::CaseInsensitive))
            {
                example = clipped(snippet, kMaxSnippetLength);
                break;
            }
        }
    }
    if (example.isEmpty() && !result.sources.isEmpty())
    {
        const QString firstSource = result.sources.first();
        static const QRegularExpression labelRe(QStringLiteral("^《(.*?)》(.*)$"));
        const QRegularExpressionMatch m = labelRe.match(firstSource);
        const QString label = m.hasMatch() ? m.captured(1) : firstSource;
        const QString url = m.hasMatch() ? m.captured(2) : QString();
        example = QStringLiteral("打开来源资料《%1》%2，找到与「%3」相关的一段内容，"
                                 "用自己的话复述它，并写出一个你会用到「%3」的具体场景。")
                      .arg(label,
                           url.isEmpty() ? QString() : QStringLiteral("（%1）").arg(url),
                           result.title);
    }
    if (example.isEmpty())
    {
        example = QStringLiteral("假设同学问你「%1」是什么：请用一句话定义它，"
                                 "再举一个在「%2」中会用到它的具体场景；"
                                 "如果卡住了，回到上面的「内容」逐条对照。")
                      .arg(result.title, subject);
    }
    result.example = example;
    return result;
}

} // namespace application
} // namespace kf
