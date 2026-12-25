#include "Application/KnowledgeCandidateExtractor.h"

#include <QRegularExpression>
#include <QSet>
#include <QUrl>

#include <algorithm>

#include "Infrastructure/HtmlContentParser.h"
#include "Infrastructure/HtmlLinkExtractor.h"
#include "Infrastructure/TermNormalizer.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::DiscoveredCandidate;
using domain::ErrorCode;

namespace
{

QString decodeEntities(QString text)
{
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    text.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return text;
}

QString cleanMarkupText(QString fragment)
{
    fragment.remove(QRegularExpression(QStringLiteral("<[^>]*>")));
    fragment = decodeEntities(fragment);
    fragment.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    return fragment.trimmed();
}

/// 模板标题比较键：小写、去空白与常见标点、去尾部冒号。
QString templateKey(const QString &title)
{
    QString key = title.trimmed().toLower();
    key.remove(QRegularExpression(QStringLiteral("[\\s\\p{P}\\p{S}]+")));
    return key;
}

bool isGenericLinkText(const QString &text)
{
    static const QSet<QString> kGeneric = {
        QStringLiteral("这里"), QStringLiteral("点击"), QStringLiteral("点击这里"),
        QStringLiteral("更多"), QStringLiteral("了解更多"), QStringLiteral("详情"),
        QStringLiteral("返回"), QStringLiteral("首页"), QStringLiteral("登录"),
        QStringLiteral("注册"), QStringLiteral("编辑"), QStringLiteral("跳转"),
        QStringLiteral("here"), QStringLiteral("clickhere"), QStringLiteral("click"),
        QStringLiteral("more"), QStringLiteral("readmore"), QStringLiteral("details"),
        QStringLiteral("edit"), QStringLiteral("permalink"), QStringLiteral("login"),
        QStringLiteral("register"), QStringLiteral("back"), QStringLiteral("home"),
        QStringLiteral("next"), QStringLiteral("previous"), QStringLiteral("prev"),
        QStringLiteral("top"), QStringLiteral("jump")};
    return kGeneric.contains(templateKey(text));
}

bool isMeaningfulKeyword(const QString &keyword, const CandidateExtractionOptions &options)
{
    const QString trimmed = keyword.trimmed();
    if (trimmed.size() < options.minKeywordLength || trimmed.size() > options.maxKeywordLength)
        return false;
    // 纯数字/纯符号/仅空白视为噪声。
    bool hasLetterOrCjk = false;
    for (const QChar ch : trimmed)
    {
        if (ch.isLetter())
        {
            hasLetterOrCjk = true;
            break;
        }
    }
    return hasLetterOrCjk;
}

/// GitHub 仓库页的导航/页脚套话标题：不是知识点，抽取时按页面域名过滤。
bool isGitHubChromeText(const QString &text)
{
    static const QSet<QString> kChrome = {
        QStringLiteral("navigationmenu"), QStringLiteral("repositorynavigation"),
        QStringLiteral("repositoryfilesnavigation"), QStringLiteral("footernavigation"),
        QStringLiteral("about"), QStringLiteral("latestcommit"), QStringLiteral("foldersandfiles"),
        QStringLiteral("features"), QStringLiteral("documentation"), QStringLiteral("contributions"),
        QStringLiteral("sponsorthisproject"), QStringLiteral("usedby"),
        QStringLiteral("contributors"), QStringLiteral("languages"), QStringLiteral("footer"),
        QStringLiteral("topics"), QStringLiteral("resources"), QStringLiteral("codeofconduct"),
        QStringLiteral("contributing"), QStringLiteral("stars"), QStringLiteral("watchers"),
        QStringLiteral("forks"), QStringLiteral("signin"), QStringLiteral("signup"),
        QStringLiteral("releases"), QStringLiteral("packages"), QStringLiteral("security"),
        QStringLiteral("insights"), QStringLiteral("actions"), QStringLiteral("projects"),
        QStringLiteral("wiki"), QStringLiteral("discussions"), QStringLiteral("issues"),
        QStringLiteral("pullrequests"), QStringLiteral("commits"), QStringLiteral("branches"),
        QStringLiteral("tags"), QStringLiteral("readme"), QStringLiteral("license"),
        QStringLiteral("activity"), QStringLiteral("customproperties")};
    return kChrome.contains(templateKey(text));
}

struct RawHit
{
    QString keyword;
    QString origin;
    QString reason;
    double priority = 0.5;
    int order = 0;
};

} // namespace

QString KnowledgeCandidateExtractor::algorithmVersion()
{
    return QStringLiteral("e11-extract-v1");
}

QString KnowledgeCandidateExtractor::normalizeKeyword(const QString &keyword)
{
    return infra::TermNormalizer::normalize(keyword, false).normalized;
}

bool KnowledgeCandidateExtractor::isTemplateSectionTitle(const QString &title)
{
    static const QSet<QString> kTemplates = {
        QStringLiteral("概述"), QStringLiteral("简介"), QStringLiteral("概览"),
        QStringLiteral("概要"), QStringLiteral("历史"), QStringLiteral("背景"),
        QStringLiteral("参见"), QStringLiteral("另见"), QStringLiteral("相关条目"),
        QStringLiteral("参考文献"), QStringLiteral("参考资料"), QStringLiteral("参考"),
        QStringLiteral("外部链接"), QStringLiteral("外部連結"), QStringLiteral("进一步阅读"),
        QStringLiteral("延伸阅读"), QStringLiteral("注释"), QStringLiteral("备注"),
        QStringLiteral("脚注"), QStringLiteral("分类"), QStringLiteral("导航"),
        QStringLiteral("目录"), QStringLiteral("相关页面"), QStringLiteral("来源"),
        QStringLiteral("overview"), QStringLiteral("introduction"), QStringLiteral("summary"),
        QStringLiteral("history"), QStringLiteral("background"), QStringLiteral("seealso"),
        QStringLiteral("references"), QStringLiteral("reference"), QStringLiteral("externallinks"),
        QStringLiteral("furtherreading"), QStringLiteral("notes"), QStringLiteral("bibliography"),
        QStringLiteral("categories"), QStringLiteral("contents"), QStringLiteral("navigation"),
        QStringLiteral("relatedarticles"), QStringLiteral("sources")};
    const QString key = templateKey(title);
    if (key.isEmpty())
        return true;
    return kTemplates.contains(key);
}

AppError KnowledgeCandidateExtractor::extract(const QString &content, const QString &baseUrl,
                                              const QString &parentKeyword,
                                              const CandidateExtractionOptions &options,
                                              QList<DiscoveredCandidate> *out)
{
    if (out)
        out->clear();
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("null extraction output"));

    const QString parentNorm = normalizeKeyword(parentKeyword);
    QSet<QString> excluded = {};
    for (const QString &item : options.excludedTitles)
    {
        const QString key = templateKey(item);
        if (!key.isEmpty())
            excluded.insert(key);
    }

    const QString host = QUrl(baseUrl).host().toLower();
    const bool githubPage = host == QStringLiteral("github.com") || host.endsWith(QStringLiteral(".github.com"));
    QList<RawHit> hits;
    int order = 0;
    const bool looksHtml = content.contains(QLatin1Char('<')) && content.contains(QLatin1Char('>'));
    domain::CleanDocument cleanDoc;
    QList<domain::DocumentSegment> segments;
    QString fullPlain;
    if (looksHtml && infra::HtmlContentParser().parse(content, &cleanDoc).isOk())
    {
        segments = cleanDoc.segments;
        fullPlain = cleanDoc.fullText;
    }
    const QString pageTitleNorm = normalizeKeyword(cleanDoc.title);
    const auto addHit = [&](const QString &rawKeyword, const QString &origin,
                            const QString &reason, double priority) {
        const QString keyword = decodeEntities(rawKeyword).trimmed();
        if (!isMeaningfulKeyword(keyword, options))
            return;
        // GitHub 仓库页的「Navigation Menu / About / Stars / Sign in」等是页面框架，
        // 不是知识点：只对 github.com 页面过滤，避免误伤普通文档里的同名标题。
        if (githubPage && isGitHubChromeText(keyword))
            return;
        if (isTemplateSectionTitle(keyword))
            return;
        if (excluded.contains(templateKey(keyword)))
            return;
        const QString norm = normalizeKeyword(keyword);
        if (norm.isEmpty() || norm == parentNorm)
            return;
        // 页面自身主标题（如「XX 完全指南」）是容器而非子知识点，避免套娃式目录节点。
        if (!pageTitleNorm.isEmpty() && norm == pageTitleNorm)
            return;
        RawHit hit;
        hit.keyword = keyword;
        hit.origin = origin;
        hit.reason = reason;
        hit.priority = priority;
        hit.order = order++;
        hits.append(hit);
    };

    if (looksHtml)
    {
        QString stripped = content;
        stripped.remove(QRegularExpression(
            QStringLiteral("<!--.*?-->|<script\\b[^>]*>.*?</script\\s*>|<style\\b[^>]*>.*?</style\\s*>"),
            QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption));

        if (options.includeHeadings)
        {
            QRegularExpression headingRe(
                QStringLiteral("<h([1-6])\\b[^>]*>(.*?)</h\\1\\s*>"),
                QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
            auto it = headingRe.globalMatch(stripped);
            while (it.hasNext())
            {
                const QRegularExpressionMatch m = it.next();
                const int level = m.captured(1).toInt();
                const QString text = cleanMarkupText(m.captured(2));
                const double priority = level <= 2 ? 1.0 : (level == 3 ? 0.9 : 0.8);
                addHit(text, QStringLiteral("heading"),
                       QStringLiteral("页面标题 h%1").arg(level), priority);
            }
        }
        if (options.includeLinks)
        {
            const QList<infra::HtmlLink> links =
                infra::HtmlLinkExtractor::extract(stripped, QUrl(baseUrl), 200);
            for (const infra::HtmlLink &link : links)
            {
                if (!baseUrl.trimmed().isEmpty() && !link.internal)
                    continue;
                const QString text = link.text.trimmed();
                if (text.isEmpty() || isGenericLinkText(text))
                    continue;
                addHit(text, QStringLiteral("link"),
                       QStringLiteral("同源内链 %1").arg(link.url), 0.65);
            }
        }
        if (options.includeTerms)
        {
            QRegularExpression termRe(
                QStringLiteral("<strong\\b[^>]*>(.*?)</strong\\s*>|<b\\b[^>]*>(.*?)</b\\s*>"),
                QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
            auto it = termRe.globalMatch(stripped);
            while (it.hasNext())
            {
                const QRegularExpressionMatch m = it.next();
                const QString raw = m.captured(1).isEmpty() ? m.captured(2) : m.captured(1);
                const QString text = cleanMarkupText(raw);
                addHit(text, QStringLiteral("term"), QStringLiteral("强调术语"), 0.45);
            }
        }
    }
    else
    {
        // 纯文本/Markdown：以 # 开头或短行（无句末标点）作为标题候选。
        const QStringList lines = content.split(QLatin1Char('\n'));
        for (QString line : lines)
        {
            line = line.trimmed();
            if (line.isEmpty())
                continue;
            bool markdownHeading = false;
            while (line.startsWith(QLatin1Char('#')))
            {
                line.remove(0, 1);
                markdownHeading = true;
            }
            line = line.trimmed();
            if (line.isEmpty() || line.size() > options.maxKeywordLength)
                continue;
            if (!markdownHeading)
            {
                if (line.size() < options.minKeywordLength)
                    continue;
                // 以句末标点结尾或过长视为正文句子，不是标题。
                const QString last = line.right(1);
                if (last == QStringLiteral("。") || last == QStringLiteral(".") ||
                    last == QStringLiteral("！") || last == QStringLiteral("!") ||
                    last == QStringLiteral("？") || last == QStringLiteral("?") ||
                    line.contains(QStringLiteral("，")))
                    continue;
            }
            addHit(line, QStringLiteral("text"),
                   markdownHeading ? QStringLiteral("Markdown 标题") : QStringLiteral("纯文本短行标题"),
                   markdownHeading ? 0.85 : 0.7);
        }
    }

    std::stable_sort(hits.begin(), hits.end(),
                     [](const RawHit &a, const RawHit &b) {
                         if (a.priority != b.priority)
                             return a.priority > b.priority;
                         return a.order < b.order;
                     });

    // 候选的证据必须是关键词所在的真实上下文段落，而不是把关键词名本身当作证据。
    if (fullPlain.trimmed().isEmpty())
    {
        if (looksHtml)
        {
            QString body = content;
            body.remove(QRegularExpression(
                QStringLiteral("<script\\b[^>]*>.*?</script\\s*>|<style\\b[^>]*>.*?</style\\s*>"),
                QRegularExpression::CaseInsensitiveOption
                    | QRegularExpression::DotMatchesEverythingOption));
            fullPlain = cleanMarkupText(body);
        }
        else
        {
            fullPlain = content;
        }
    }

    const auto passageForKeyword = [&segments, &fullPlain](const QString &keyword) -> QString {
        const QString term = keyword.trimmed();
        if (term.isEmpty())
            return QString();
        QStringList blocks;
        auto pushBlock = [&blocks](const QString &raw) {
            const QString t = raw.trimmed();
            if (t.size() < 12)
                return;
            for (const QString &existing : blocks)
                if (existing == t || existing.contains(t))
                    return;
            blocks.append(t);
        };

        // 1) 标题型候选：取该标题对应的正文段及紧随的同节段落（跳过纯标题行）。
        for (int i = 0; i < segments.size(); ++i)
        {
            const auto &seg = segments.at(i);
            const bool titleMatch = seg.heading.trimmed() == term
                || seg.sectionPath.section(QStringLiteral(" > "), -1).trimmed() == term;
            if (!titleMatch)
                continue;
            if (seg.text.trimmed() != seg.heading.trimmed())
                pushBlock(seg.text);
            for (int j = i + 1; j < segments.size() && blocks.size() < 3; ++j)
            {
                const auto &next = segments.at(j);
                if (next.heading.trimmed() != seg.heading.trimmed()
                    && next.sectionPath == seg.sectionPath)
                    break;
                if (!next.text.trimmed().isEmpty() && next.text.trimmed() != next.heading.trimmed())
                    pushBlock(next.text);
            }
            if (blocks.join(QStringLiteral("\n\n")).size() >= 80)
                break;
        }

        // 2) 正文/链接/强调词候选：取首次实质性提及该术语的段落，短段则补下一段。
        if (blocks.isEmpty())
        {
            for (int i = 0; i < segments.size(); ++i)
            {
                const QString text = segments.at(i).text.trimmed();
                if (text == segments.at(i).heading.trimmed()
                    || !text.contains(term, Qt::CaseInsensitive))
                    continue;
                pushBlock(text);
                if (text.size() < 160 && i + 1 < segments.size())
                    pushBlock(segments.at(i + 1).text);
                break;
            }
        }

        // 3) 纯文本窗口兜底（HTML 无段落或纯文本输入）。
        if (blocks.isEmpty())
        {
            const int pos = fullPlain.indexOf(term, 0, Qt::CaseInsensitive);
            if (pos >= 0)
            {
                int start = pos;
                while (start > 0 && pos - start < 80
                       && fullPlain.at(start - 1) != QLatin1Char('\n'))
                    --start;
                pushBlock(fullPlain.mid(start, 680));
            }
        }
        return blocks.join(QStringLiteral("\n\n")).trimmed();
    };

    QSet<QString> seen;
    for (const RawHit &hit : hits)
    {
        if (out->size() >= options.maxCandidates)
            break;
        const QString norm = normalizeKeyword(hit.keyword);
        if (seen.contains(norm))
            continue;
        seen.insert(norm);
        DiscoveredCandidate candidate;
        candidate.keyword = hit.keyword;
        candidate.normalizedKeyword = norm;
        QString evidence = passageForKeyword(hit.keyword);
        // 确实找不到上下文时保留标题本身（交由后续段落回填补正文），不伪造句子。
        if (evidence.isEmpty())
            evidence = hit.keyword;
        if (evidence.size() > options.maxEvidenceLength)
            evidence = evidence.left(options.maxEvidenceLength);
        candidate.evidenceText = evidence;
        candidate.sourceOrigin = hit.origin;
        candidate.reason = hit.reason;
        candidate.priority = hit.priority;
        candidate.depthHint = 0;
        out->append(candidate);
    }
    return AppError::ok();
}

} // namespace application
} // namespace kf
