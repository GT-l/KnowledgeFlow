#include "Application/KnowledgeCandidateExtractor.h"

#include <QRegularExpression>
#include <QSet>
#include <QUrl>

#include <algorithm>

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
        RawHit hit;
        hit.keyword = keyword;
        hit.origin = origin;
        hit.reason = reason;
        hit.priority = priority;
        hit.order = order++;
        hits.append(hit);
    };

    const bool looksHtml = content.contains(QLatin1Char('<')) && content.contains(QLatin1Char('>'));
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
        QString evidence = hit.keyword;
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
