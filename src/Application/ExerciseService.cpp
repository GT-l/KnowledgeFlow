#include "Application/ExerciseService.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <cmath>

#include "Application/SubjectGuard.h"
#include "Domain/Curriculum.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::ErrorCode;
using domain::Exercise;
using domain::ExerciseResult;
using domain::ExerciseType;
using domain::SectionType;

namespace
{

// ---------- 文本工具 ----------

QString normalizedText(const QString &text)
{
    QString out;
    out.reserve(text.size());
    for (const QChar ch : text)
    {
        if (ch.isLetterOrNumber())
            out.append(ch.toLower());
    }
    return out;
}

QString stripMarkdown(QString text)
{
    text.remove(QStringLiteral("**"));
    text.remove(QStringLiteral("`"));
    return text.trimmed();
}

/// 去掉口语/模板化前后缀，保留要点词。
QString stripFiller(QString text)
{
    text = text.trimmed();
    static const QStringList prefixes = {
        QStringLiteral("参考答案："), QStringLiteral("参考答案:"),
        QStringLiteral("答："),       QStringLiteral("答:"),
        QStringLiteral("能说明"),     QStringLiteral("能够说明"),
        QStringLiteral("可说明"),     QStringLiteral("说明"),
        QStringLiteral("可对照"),     QStringLiteral("对照"),
        QStringLiteral("只要"),       QStringLiteral("只需要"),
        QStringLiteral("结合"),       QStringLiteral("通过"),
        QStringLiteral("用自己的话"), QStringLiteral("其")
    };
    bool changed = true;
    while (changed)
    {
        changed = false;
        for (const QString &p : prefixes)
        {
            if (!p.isEmpty() && text.startsWith(p) && text.size() > p.size())
            {
                text = text.mid(p.size()).trimmed();
                changed = true;
                break;
            }
        }
    }
    static const QStringList suffixes = {
        QStringLiteral("即可"), QStringLiteral("就行"), QStringLiteral("就可以了"),
        QStringLiteral("即可。"), QStringLiteral("等"), QStringLiteral("。")
    };
    for (const QString &s : suffixes)
    {
        if (text.endsWith(s) && text.size() > s.size())
            text.chop(s.size());
    }
    return text.trimmed();
}

/// 参考答案要点词：按标点切分 + 去模板前缀，长度 ≥ 2 的词段。
QStringList extractKeywords(const QString &reference)
{
    static const QRegularExpression sep(QStringLiteral("[，。；、,;：:！？!?\n\r]+"));
    const QStringList rawParts = reference.split(sep, Qt::SkipEmptyParts);
    QStringList out;
    for (const QString &raw : rawParts)
    {
        QString part = stripFiller(stripMarkdown(raw));
        // 去掉序号前缀（1. / ① / - 等）。
        static const QRegularExpression bullet(QStringLiteral("^\\s*(?:[-*•]|\\d+[.)、]|[①-⑩])\\s*"));
        part.remove(bullet);
        part = part.trimmed();
        if (part.size() < 2)
            continue;
        // 含「与/和/及/并」的短语拆成独立要点（只在两侧都 ≥ 2 字时拆）。
        QStringList pieces{ part };
        static const QRegularExpression conj(QStringLiteral("(?:以及|并且|与|和|及|并)"));
        if (conj.match(part).hasMatch())
        {
            const QStringList split = part.split(conj, Qt::SkipEmptyParts);
            if (split.size() > 1)
            {
                bool allLong = true;
                for (const QString &s : split)
                    if (s.trimmed().size() < 2)
                        allLong = false;
                if (allLong)
                    pieces = split;
            }
        }
        for (QString piece : pieces)
        {
            piece = stripFiller(piece.trimmed());
            if (piece.size() >= 2 && !out.contains(piece))
                out.append(piece);
            if (out.size() >= 6)
                return out;
        }
    }
    return out;
}

/// 关键词在回答中的覆盖度（0–1）：原文命中记 1，否则按字符二元组覆盖率。
double keywordMatchRatio(const QString &keyword, const QString &normResponse)
{
    const QString normKey = normalizedText(keyword);
    if (normKey.isEmpty())
        return 0.0;
    if (normKey.size() == 1)
        return normResponse.contains(normKey) ? 1.0 : 0.0;
    if (normResponse.contains(normKey))
        return 1.0;
    QSet<QString> bigrams;
    for (int i = 0; i + 1 < normKey.size(); ++i)
        bigrams.insert(normKey.mid(i, 2));
    if (bigrams.isEmpty())
        return 0.0;
    int hit = 0;
    for (const QString &bg : bigrams)
        if (normResponse.contains(bg))
            ++hit;
    return static_cast<double>(hit) / static_cast<double>(bigrams.size());
}

double bigramOverlapRatio(const QString &reference, const QString &response)
{
    const QString ref = normalizedText(reference);
    const QString resp = normalizedText(response);
    if (ref.isEmpty() || resp.isEmpty())
        return 0.0;
    if (ref.size() == 1)
        return resp.contains(ref) ? 1.0 : 0.0;
    QSet<QString> bigrams;
    for (int i = 0; i + 1 < ref.size(); ++i)
        bigrams.insert(ref.mid(i, 2));
    if (bigrams.isEmpty())
        return 0.0;
    int hit = 0;
    for (const QString &bg : bigrams)
        if (resp.contains(bg))
            ++hit;
    return static_cast<double>(hit) / static_cast<double>(bigrams.size());
}

QString letterForIndex(int index)
{
    return index >= 0 && index < 26 ? QString(QChar('A' + index)) : QString::number(index);
}

/// 从内容提取 ``` 围栏代码块（去掉语言标识行）。
QStringList extractCodeBlocks(const QString &text)
{
    QStringList blocks;
    const QStringList lines = text.split(QLatin1Char('\n'));
    QStringList current;
    bool inCode = false;
    for (const QString &line : lines)
    {
        if (line.trimmed().startsWith(QStringLiteral("```")))
        {
            if (inCode)
            {
                QString code = current.join(QLatin1Char('\n')).trimmed();
                blocks.append(code);
                current.clear();
                inCode = false;
            }
            else
            {
                current.clear();
                inCode = true;
            }
            continue;
        }
        if (inCode)
            current.append(line);
    }
    // 未闭合围栏：不当作可复制代码（避免半截示例被拿来出编程题）。
    return blocks;
}

/// 概念对：术语 + 定义/解释（只从真实章节文字提取）。
struct ConceptPair
{
    QString term;
    QString definition;
};

QList<ConceptPair> extractConcepts(const QString &text)
{
    QList<ConceptPair> out;
    const QString clean = stripMarkdown(text);
    const QStringList lines = clean.split(QRegularExpression(QStringLiteral("[。\n]")),
                                          Qt::SkipEmptyParts);
    static const QRegularExpression quoted(
        QStringLiteral("[「『]([^」』]{2,40})[」』]\\s*(?:——|—|--|-|：|:)\\s*(.{2,120})"));
    static const QRegularExpression copula(
        QStringLiteral("^\\s*([^\\s，。；：,;]{2,24})\\s*(?:是|指的是|是指)\\s*(.{4,120})"));
    for (const QString &rawLine : lines)
    {
        const QString line = rawLine.trimmed();
        if (line.isEmpty())
            continue;
        QRegularExpressionMatch m = quoted.match(line);
        if (m.hasMatch())
        {
            ConceptPair p;
            p.term = m.captured(1).trimmed();
            p.definition = m.captured(2).trimmed();
            out.append(p);
            continue;
        }
        m = copula.match(line);
        if (m.hasMatch())
        {
            ConceptPair p;
            p.term = m.captured(1).trimmed();
            p.definition = m.captured(2).trimmed();
            // 排除模板句（如「本节围绕…」）。
            if (p.term.size() >= 2 && p.definition.size() >= 4 && !p.term.contains(QStringLiteral("本节")))
                out.append(p);
        }
    }
    return out;
}

/// 把一段章节文字拆成可读的要点句（去标题前缀，长度 8–90）。
QStringList extractStatements(const QString &text)
{
    QStringList out;
    const QString clean = stripMarkdown(text);
    static const QRegularExpression heading(QStringLiteral("^[^\\n：:]{1,12}[：:]\\s*"));
    static const QRegularExpression bullet(QStringLiteral("^\\s*(?:[-*•]|\\d+[.)、]|[①-⑩])\\s*"));
    const QStringList lines = clean.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &rawLine : lines)
    {
        QString line = rawLine.trimmed();
        if (line.contains(QStringLiteral("```")))
            continue;
        if (line.size() > 12)
            line.remove(heading);
        line.remove(bullet);
        const QStringList sentences = line.split(QRegularExpression(QStringLiteral("[。；;]")),
                                                 Qt::SkipEmptyParts);
        for (QString s : sentences)
        {
            s = s.trimmed();
            if (s.size() < 8 || s.size() > 90)
                continue;
            if (s.contains(QStringLiteral("资料不足")) || s.contains(QStringLiteral("暂无")))
                continue;
            if (!out.contains(s))
                out.append(s);
        }
    }
    return out;
}

/// 常见误区条目（去掉「常见误区：」标题与列表符号）。
QStringList extractPitfalls(const QString &text)
{
    QStringList out;
    const QString clean = stripMarkdown(text);
    static const QRegularExpression bullet(QStringLiteral("^\\s*(?:[-*•]|\\d+[.)、]|[①-⑩])\\s*"));
    for (const QString &rawLine : clean.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        QString line = rawLine.trimmed();
        if (line.startsWith(QStringLiteral("常见误区")))
            continue;
        line.remove(bullet);
        line = line.trimmed();
        if (line.size() < 4)
            continue;
        // 去掉句末句号，便于拼成判断句/选项。
        while (line.endsWith(QStringLiteral("。")) || line.endsWith(QStringLiteral("；")))
            line.chop(1);
        if (!out.contains(line))
            out.append(line);
    }
    return out;
}

QStringList sectionText(const QList<infra::CurriculumRepository::SectionRow> &rows,
                        SectionType type)
{
    QStringList out;
    for (const auto &row : rows)
        if (row.type == type && !row.content.trimmed().isEmpty())
            out.append(row.content.trimmed());
    return out;
}

bool isKeywordToken(const QString &token)
{
    static const QSet<QString> stop = {
        QStringLiteral("int"), QStringLiteral("void"), QStringLiteral("return"),
        QStringLiteral("const"), QStringLiteral("auto"), QStringLiteral("using"),
        QStringLiteral("namespace"), QStringLiteral("include"), QStringLiteral("struct"),
        QStringLiteral("class"), QStringLiteral("public"), QStringLiteral("private"),
        QStringLiteral("protected"), QStringLiteral("std"), QStringLiteral("for"),
        QStringLiteral("while"), QStringLiteral("if"), QStringLiteral("else"),
        QStringLiteral("true"), QStringLiteral("false"), QStringLiteral("nullptr"),
        QStringLiteral("new"), QStringLiteral("delete"), QStringLiteral("main"),
        QStringLiteral("define"), QStringLiteral("sizeof"), QStringLiteral("char"),
        QStringLiteral("bool"), QStringLiteral("float"), QStringLiteral("double")
    };
    return !stop.contains(token);
}

QStringList extractRequiredTokens(const QString &code)
{
    QStringList out;
    // 1. 函数调用/声明名（identifier 后紧跟 '('）。
    static const QRegularExpression call(QStringLiteral("\\b([A-Za-z_][A-Za-z0-9_]*)\\s*\\("));
    auto it = call.globalMatch(code);
    while (it.hasNext() && out.size() < 3)
    {
        const QString token = it.next().captured(1);
        if (token.size() >= 2 && isKeywordToken(token) && !out.contains(token))
            out.append(token);
    }
    // 2. 类型/结构名（class/struct 后）。
    if (out.size() < 4)
    {
        static const QRegularExpression typeDecl(
            QStringLiteral("\\b(?:class|struct|enum)\\s+([A-Za-z_][A-Za-z0-9_]*)"));
        auto tit = typeDecl.globalMatch(code);
        while (tit.hasNext() && out.size() < 4)
        {
            const QString token = tit.next().captured(1);
            if (token.size() >= 2 && isKeywordToken(token) && !out.contains(token))
                out.append(token);
        }
    }
    return out;
}

bool bracesBalanced(const QString &code)
{
    int curly = 0;
    int round = 0;
    bool inString = false;
    QChar quote;
    for (int i = 0; i < code.size(); ++i)
    {
        const QChar ch = code.at(i);
        if (inString)
        {
            if (ch == QLatin1Char('\\'))
                ++i;
            else if (ch == quote)
                inString = false;
            continue;
        }
        if (ch == QLatin1Char('"') || ch == QLatin1Char('\''))
        {
            inString = true;
            quote = ch;
            continue;
        }
        if (ch == QLatin1Char('{')) ++curly;
        else if (ch == QLatin1Char('}')) --curly;
        else if (ch == QLatin1Char('(')) ++round;
        else if (ch == QLatin1Char(')')) --round;
        if (curly < 0 || round < 0)
            return false;
    }
    return curly == 0 && round == 0;
}

QJsonObject parseJsonObject(const QString &text)
{
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8());
    return doc.isObject() ? doc.object() : QJsonObject();
}

QString toJson(const QJsonObject &obj)
{
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

} // namespace

ExerciseService::ExerciseService(infra::Database &db)
    : m_db(db), m_curriculum(db), m_repo(db)
{
}

QString ExerciseService::algorithmVersion()
{
    return QStringLiteral("e12g-exercise-v1");
}

AppError ExerciseService::resolveWritableLesson(
    qint64 lessonId, infra::CurriculumRepository::LessonRow *out) const
{
    if (lessonId <= 0 || !out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lessonId 非法"));
    const AppError err = m_curriculum.findLesson(lessonId, out);
    if (!err.isOk())
        return err;
    return guard::requireWritableSubject(m_db, out->subjectId);
}

bool ExerciseService::isValidResponse(ExerciseType type, const QString &responseJson)
{
    const QJsonDocument doc = QJsonDocument::fromJson(responseJson.toUtf8());
    if (!doc.isObject())
        return false;
    const QJsonObject obj = doc.object();
    switch (type)
    {
    case ExerciseType::Single:
    case ExerciseType::Multiple:
    {
        const QJsonValue v = obj.value(QStringLiteral("options"));
        if (!v.isArray())
            return false;
        const QJsonArray arr = v.toArray();
        if (arr.isEmpty() || (type == ExerciseType::Single && arr.size() != 1))
            return false;
        for (const QJsonValue &item : arr)
        {
            if (!item.isDouble())
                return false;
            const double d = item.toDouble();
            if (d < 0 || std::floor(d) != d)
                return false;
        }
        return true;
    }
    case ExerciseType::Judge:
        return obj.value(QStringLiteral("value")).isBool();
    case ExerciseType::Blank:
    case ExerciseType::ShortAnswer:
    {
        const QJsonValue v = obj.value(QStringLiteral("text"));
        return v.isString() && !v.toString().trimmed().isEmpty();
    }
    case ExerciseType::Coding:
    {
        const QJsonValue v = obj.value(QStringLiteral("code"));
        return v.isString() && !v.toString().trimmed().isEmpty();
    }
    }
    return false;
}

AppError ExerciseService::listForLesson(qint64 lessonId, bool includeAnswers,
                                        QList<Exercise> *out) const
{
    if (!out || lessonId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lessonId 非法"));
    QList<Exercise> rows;
    const AppError err = m_repo.listForLesson(lessonId, &rows);
    if (!err.isOk())
        return err;
    if (!includeAnswers)
    {
        // 自测默认不显示答案：答案 / 解析 / 错因一律不下发。
        for (Exercise &e : rows)
        {
            e.answerJson.clear();
            e.explanation.clear();
            e.wrongReason.clear();
        }
    }
    *out = rows;
    return AppError::ok();
}

AppError ExerciseService::generateForLesson(qint64 lessonId, QList<Exercise> *out)
{
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;

    QList<infra::CurriculumRepository::SectionRow> rows;
    const AppError secErr = m_curriculum.listSections(lessonId, &rows);
    if (!secErr.isOk())
        return secErr;
    if (rows.isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("课时尚无章节内容，无法出题：%1").arg(lessonId));

    QList<qint64> knowledgeIds;
    (void)m_curriculum.listLessonKnowledgeIds(lessonId, &knowledgeIds);
    const qint64 knowledgeId = knowledgeIds.isEmpty() ? 0 : knowledgeIds.first();
    const int difficulty = qBound(1, lesson.difficulty, 5);

    // 章节原文素材（全部来自已落库的真实内容，不补造）。
    const QStringList conceptTexts = sectionText(rows, SectionType::Concept);
    const QStringList principleTexts = sectionText(rows, SectionType::Principle);
    const QStringList pitfallTexts = sectionText(rows, SectionType::Pitfall);
    const QStringList selfCheckTexts = sectionText(rows, SectionType::SelfCheck);
    QStringList exampleTexts = sectionText(rows, SectionType::Example);
    if (exampleTexts.isEmpty())
        exampleTexts = sectionText(rows, SectionType::ExampleWalkthrough);

    QStringList conceptTerms;
    QStringList correctStatements;
    QList<ConceptPair> concepts;
    for (const QString &text : conceptTexts)
    {
        const QList<ConceptPair> pairs = extractConcepts(text);
        for (const ConceptPair &p : pairs)
        {
            concepts.append(p);
            if (!conceptTerms.contains(p.term))
                conceptTerms.append(p.term);
            const QString stmt = QStringLiteral("「%1」：%2").arg(p.term, p.definition);
            if (!correctStatements.contains(stmt))
                correctStatements.append(stmt);
        }
        for (const QString &s : extractStatements(text))
            if (!correctStatements.contains(s))
                correctStatements.append(s);
    }
    for (const QString &text : principleTexts)
        for (const QString &s : extractStatements(text))
            if (!correctStatements.contains(s))
                correctStatements.append(s);
    // 概念卡没解析出术语时用课时标题兜底（只用于陈述句，不编造定义）。
    QStringList pitfalls;
    for (const QString &text : pitfallTexts)
        for (const QString &p : extractPitfalls(text))
            if (!pitfalls.contains(p))
                pitfalls.append(p);

    QList<Exercise> generated;
    auto makeBase = [&](ExerciseType type, const QString &stem) {
        Exercise e;
        e.lessonId = lessonId;
        e.knowledgeId = knowledgeId;
        e.type = type;
        e.stem = stem;
        e.difficulty = difficulty;
        e.source = QStringLiteral("generated");
        return e;
    };

    // ---- 1. 单选题：从常见误区取 1 条作正确项，概念/原理陈述作干扰项 ----
    if (!pitfalls.isEmpty() && correctStatements.size() >= 2)
    {
        const QString pitfall = pitfalls.first();
        Exercise e = makeBase(
            ExerciseType::Single,
            QStringLiteral("学习「%1」时，下列哪一项是本节指出的常见误区？").arg(lesson.title));
        // 选项顺序按 lessonId 轮转，避免正确答案恒为 A。
        const int correctCount = qMin<qsizetype>(2, correctStatements.size());
        const int rotate = static_cast<int>(lessonId % (correctCount + 1));
        QStringList opts;
        for (int i = 0; i <= correctCount; ++i)
        {
            if (i == rotate)
                opts.append(pitfall);
            else
                opts.append(correctStatements.at(i < rotate ? i : i - 1));
        }
        e.options = opts;
        QJsonObject ans;
        ans.insert(QStringLiteral("answers"), QJsonArray{ rotate });
        e.answerJson = toJson(ans);
        e.explanation = QStringLiteral(
            "「%1」是本节「常见误区」原文列出的做法；其余选项来自本节「概念卡/核心原理」。")
                            .arg(pitfall);
        e.wrongReason = QStringLiteral("把常见误区当成正确做法");
        generated.append(e);
    }

    // ---- 2. 多选题：概念/原理陈述作正确项 + 常见误区作错误项（至少 2 对 1 错）----
    if (correctStatements.size() >= 2 && !pitfalls.isEmpty())
    {
        Exercise e = makeBase(
            ExerciseType::Multiple,
            QStringLiteral("关于「%1」，下列说法正确的有？").arg(lesson.title));
        const int correctCount = qMin<qsizetype>(2, correctStatements.size());
        const int wrongCount = qMin<qsizetype>(2, pitfalls.size());
        QStringList opts;
        QJsonArray answersArr;
        for (int i = 0; i < correctCount; ++i)
        {
            opts.append(correctStatements.at(i));
            answersArr.append(i);
        }
        for (int i = 0; i < wrongCount; ++i)
            opts.append(pitfalls.at(i));
        e.options = opts;
        QJsonObject ans;
        ans.insert(QStringLiteral("answers"), answersArr);
        e.answerJson = toJson(ans);
        e.explanation = QStringLiteral(
            "正确项来自本节「概念卡/核心原理」原文；错误项来自「常见误区」原文。");
        e.wrongReason = QStringLiteral("概念与误区混淆（漏选或多选）");
        generated.append(e);
    }

    // ---- 3. 判断题：概念陈述为真 + 常见误区为假 ----
    if (!concepts.isEmpty())
    {
        const ConceptPair &p = concepts.first();
        QString def = p.definition;
        if (!def.endsWith(QStringLiteral("。")))
            def += QStringLiteral("。");
        Exercise e = makeBase(ExerciseType::Judge,
                              QStringLiteral("判断：「%1」是%2").arg(p.term, def));
        QJsonObject ans;
        ans.insert(QStringLiteral("answer"), true);
        e.answerJson = toJson(ans);
        e.explanation = QStringLiteral("该说法与本节「概念卡」原文一致：「%1」——%2")
                            .arg(p.term, p.definition);
        e.wrongReason = QStringLiteral("把概念卡原文判成错误");
        generated.append(e);
    }
    if (!pitfalls.isEmpty())
    {
        const QString pitfall = pitfalls.first();
        Exercise e = makeBase(
            ExerciseType::Judge,
            QStringLiteral("判断：学习「%1」时，应当%2。").arg(lesson.title, pitfall));
        QJsonObject ans;
        ans.insert(QStringLiteral("answer"), false);
        e.answerJson = toJson(ans);
        e.explanation = QStringLiteral("该做法是本节「常见误区」原文列出的错误做法：%1").arg(pitfall);
        e.wrongReason = QStringLiteral("未识别常见误区");
        generated.append(e);
    }

    // ---- 4. 填空题：从概念对挖空术语 ----
    if (!concepts.isEmpty())
    {
        const ConceptPair &p = concepts.first();
        Exercise e = makeBase(ExerciseType::Blank,
                              QStringLiteral("填空：______ 是%1。").arg(p.definition));
        // 若定义句本身已带句号，避免双句号。
        e.stem.replace(QStringLiteral("。。"), QStringLiteral("。"));
        QJsonObject ans;
        ans.insert(QStringLiteral("answers"), QJsonArray{ p.term });
        e.answerJson = toJson(ans);
        e.explanation = QStringLiteral("术语来自本节「概念卡」原文：「%1」——%2")
                            .arg(p.term, p.definition);
        e.wrongReason = QStringLiteral("术语与定义对不上");
        generated.append(e);
    }

    // ---- 5. 简答题：自测题的参考答案 ----
    for (const QString &text : selfCheckTexts)
    {
        const QString clean = stripMarkdown(text);
        const int idx = clean.indexOf(QStringLiteral("参考答案"));
        if (idx <= 0)
            continue;
        QString question = clean.left(idx).trimmed();
        question.remove(QStringLiteral("自测题："));
        question.remove(QStringLiteral("自测："));
        question = question.trimmed();
        QString reference = clean.mid(idx + QStringLiteral("参考答案").size()).trimmed();
        if (reference.startsWith(QStringLiteral("：")) || reference.startsWith(QStringLiteral(":")))
            reference = reference.mid(1).trimmed();
        if (question.isEmpty() || reference.isEmpty())
            continue;
        Exercise e = makeBase(ExerciseType::ShortAnswer,
                              QStringLiteral("简答：%1").arg(question));
        QJsonObject ans;
        ans.insert(QStringLiteral("reference"), reference);
        const QStringList keywords = extractKeywords(reference);
        QJsonArray kwArr;
        for (const QString &k : keywords)
            kwArr.append(k);
        ans.insert(QStringLiteral("keywords"), kwArr);
        e.answerJson = toJson(ans);
        e.explanation = QStringLiteral("对照本节「自测」参考答案检查要点是否齐全：%1").arg(reference);
        e.wrongReason = QStringLiteral("回答缺少参考答案要点");
        generated.append(e);
        break; // 每课一条简答题，避免重复同一自测题。
    }

    // ---- 6. 编程题：示例围栏代码（结构判定，不编译运行）----
    for (const QString &text : exampleTexts)
    {
        const QStringList blocks = extractCodeBlocks(text);
        for (const QString &code : blocks)
        {
            if (code.trimmed().size() < 12)
                continue;
            const QStringList required = extractRequiredTokens(code);
            if (required.isEmpty())
                continue;
            Exercise e = makeBase(
                ExerciseType::Coding,
                QStringLiteral("编程题：参照本节「示例」代码，围绕「%1」独立写出实现"
                               "（需包含 %2，结构判定不实际编译运行）。")
                    .arg(lesson.title, required.join(QStringLiteral("、"))));
            QJsonObject ans;
            QJsonArray reqArr;
            for (const QString &t : required)
                reqArr.append(t);
            ans.insert(QStringLiteral("requiredTokens"), reqArr);
            ans.insert(QStringLiteral("reference"), code);
            e.answerJson = toJson(ans);
            e.explanation = QStringLiteral(
                "按「示例」代码检查关键标识符（%1）与括号配对，不实际编译运行。")
                                .arg(required.join(QStringLiteral("、")));
            e.wrongReason = QStringLiteral("关键结构缺失或括号不匹配");
            generated.append(e);
            break;
        }
        if (!generated.isEmpty() && generated.last().type == ExerciseType::Coding)
            break;
    }

    // ---- 落库：事务内先清旧自动生成题（保留 user/verified），再写入新题 ----
    // 事务必须开在 acquireForCurrentThread() 连接上（仓储也走该连接），否则锁库。
    const QSqlDatabase conn = m_db.acquireForCurrentThread();
    infra::DbTransaction tx(conn);
    if (!tx.isActive())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("generate exercises BEGIN failed: %1").arg(tx.errorText()));
    const AppError delErr = m_repo.removeGeneratedForLesson(lessonId);
    if (!delErr.isOk())
        return delErr;
    for (Exercise &e : generated)
    {
        qint64 newId = 0;
        const AppError insErr = m_repo.insert(e, &newId);
        if (!insErr.isOk())
            return insErr;
        e.id = newId;
    }
    if (!tx.commit())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("generate exercises COMMIT failed: %1").arg(tx.errorText()));
    if (out)
        *out = generated;
    return AppError::ok();
}

AppError ExerciseService::submitAnswer(qint64 exerciseId, const QString &responseJson,
                                       ExerciseResult *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("结果指针不能为空"));
    Exercise ex;
    const AppError findErr = m_repo.find(exerciseId, &ex);
    if (!findErr.isOk())
        return findErr;
    if (!isValidResponse(ex.type, responseJson))
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("作答响应格式非法（题型：%1）").arg(domain::exerciseTypeLabel(ex.type)));

    const QJsonObject response = parseJsonObject(responseJson);
    const QJsonObject answer = parseJsonObject(ex.answerJson);

    ExerciseResult r;
    r.exerciseId = ex.id;
    r.lessonId = ex.lessonId;
    r.knowledgeId = ex.knowledgeId;
    r.type = ex.type;
    r.explanation = ex.explanation;
    r.recommendedLessonId = ex.lessonId;
    r.recommendedKnowledgeId = ex.knowledgeId;

    switch (ex.type)
    {
    case ExerciseType::Single:
    {
        const int chosen = response.value(QStringLiteral("options")).toArray().at(0).toInt(-1);
        const QJsonArray answers = answer.value(QStringLiteral("answers")).toArray();
        const int expected = answers.isEmpty() ? -1 : answers.at(0).toInt(-1);
        if (chosen < 0 || chosen >= ex.options.size() || expected < 0 || expected >= ex.options.size())
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("选项下标越界"));
        r.correctAnswerText = QStringLiteral("%1. %2")
                                  .arg(letterForIndex(expected), ex.options.at(expected));
        if (chosen == expected)
        {
            r.correct = true;
            r.score = 100;
            r.feedback = QStringLiteral("答对了：%1").arg(ex.answerJson.isEmpty() ? QString() : ex.explanation);
        }
        else
        {
            r.score = 0;
            r.wrongReason = QStringLiteral("选项判断错误");
            r.feedback = QStringLiteral("你选择了 %1（%2），正确选项是 %3：%4。%5")
                             .arg(letterForIndex(chosen), ex.options.at(chosen),
                                  letterForIndex(expected), ex.options.at(expected), ex.explanation);
            r.recommendedSections = QStringList{ QStringLiteral("概念卡"), QStringLiteral("常见误区") };
        }
        break;
    }
    case ExerciseType::Multiple:
    {
        QSet<int> chosen;
        for (const QJsonValue &v : response.value(QStringLiteral("options")).toArray())
        {
            const int idx = v.toInt(-1);
            if (idx < 0 || idx >= ex.options.size())
                return AppError(ErrorCode::InvalidArgument, QStringLiteral("选项下标越界"));
            chosen.insert(idx);
        }
        QSet<int> expected;
        for (const QJsonValue &v : answer.value(QStringLiteral("answers")).toArray())
            expected.insert(v.toInt(-1));
        if (expected.isEmpty())
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("题目答案缺失"));

        QStringList answerTexts;
        for (int i = 0; i < ex.options.size(); ++i)
            if (expected.contains(i))
                answerTexts.append(QStringLiteral("%1. %2").arg(letterForIndex(i), ex.options.at(i)));
        r.correctAnswerText = answerTexts.join(QStringLiteral("；"));

        const QSet<int> inter = chosen & expected;
        const QSet<int> missing = expected - chosen;
        const QSet<int> extra = chosen - expected;
        if (missing.isEmpty() && extra.isEmpty())
        {
            r.correct = true;
            r.score = 100;
            r.feedback = QStringLiteral("全部选对。%1").arg(ex.explanation);
        }
        else
        {
            const int uni = (chosen | expected).size();
            const double ratio = uni > 0
                ? static_cast<double>(inter.size()) / static_cast<double>(uni) : 0.0;
            r.score = qBound(0, static_cast<int>(std::lround(ratio * 100.0)), 100);
            r.partial = inter.size() > 0;
            if (missing.isEmpty())
                r.wrongReason = QStringLiteral("多选（选了错误项）");
            else if (extra.isEmpty())
                r.wrongReason = QStringLiteral("漏选");
            else
                r.wrongReason = QStringLiteral("错选且漏选");
            QStringList bits;
            if (!missing.isEmpty())
            {
                QStringList letters;
                for (int idx : missing)
                    letters.append(letterForIndex(idx));
                bits.append(QStringLiteral("漏选：%1").arg(letters.join(QStringLiteral("、"))));
            }
            if (!extra.isEmpty())
            {
                QStringList letters;
                for (int idx : extra)
                    letters.append(letterForIndex(idx));
                bits.append(QStringLiteral("错选：%1").arg(letters.join(QStringLiteral("、"))));
            }
            r.feedback = QStringLiteral("%1。%2").arg(bits.join(QStringLiteral("；")), ex.explanation);
            r.recommendedSections = QStringList{ QStringLiteral("概念卡"), QStringLiteral("常见误区") };
        }
        break;
    }
    case ExerciseType::Judge:
    {
        const bool value = response.value(QStringLiteral("value")).toBool();
        const bool expected = answer.value(QStringLiteral("answer")).toBool(false);
        r.correctAnswerText = expected ? QStringLiteral("正确") : QStringLiteral("错误");
        if (value == expected)
        {
            r.correct = true;
            r.score = 100;
            r.feedback = QStringLiteral("判断正确。%1").arg(ex.explanation);
        }
        else
        {
            r.score = 0;
            r.wrongReason = QStringLiteral("判断错误");
            r.feedback = QStringLiteral("判断有误：该说法应为「%1」。%2")
                             .arg(r.correctAnswerText, ex.explanation);
            r.recommendedSections = QStringList{ QStringLiteral("常见误区"), QStringLiteral("概念卡") };
        }
        break;
    }
    case ExerciseType::Blank:
    {
        const QString text = response.value(QStringLiteral("text")).toString().trimmed();
        const QStringList accepted = [&]() {
            QStringList list;
            for (const QJsonValue &v : answer.value(QStringLiteral("answers")).toArray())
                if (v.isString())
                    list.append(v.toString());
            return list;
        }();
        if (accepted.isEmpty())
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("题目答案缺失"));
        const QString normResp = normalizedText(text);
        bool ok = false;
        for (const QString &a : accepted)
        {
            if (normResp == normalizedText(a))
            {
                ok = true;
                break;
            }
        }
        r.correctAnswerText = accepted.first();
        if (ok)
        {
            r.correct = true;
            r.score = 100;
            r.feedback = QStringLiteral("填空正确。%1").arg(ex.explanation);
        }
        else
        {
            r.score = 0;
            r.wrongReason = QStringLiteral("术语记错或写错");
            r.feedback = QStringLiteral("你的答案「%1」与参考答案不一致，参考答案：%2。%3")
                             .arg(text, r.correctAnswerText, ex.explanation);
            r.recommendedSections = QStringList{ QStringLiteral("概念卡") };
        }
        break;
    }
    case ExerciseType::ShortAnswer:
    {
        const QString text = response.value(QStringLiteral("text")).toString().trimmed();
        const QString reference = answer.value(QStringLiteral("reference")).toString().trimmed();
        if (reference.isEmpty())
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("题目参考答案缺失"));
        r.correctAnswerText = reference;
        const QString normResp = normalizedText(text);
        QStringList keywords;
        for (const QJsonValue &v : answer.value(QStringLiteral("keywords")).toArray())
            if (v.isString() && !v.toString().trimmed().isEmpty())
                keywords.append(v.toString().trimmed());
        if (keywords.isEmpty())
            keywords = extractKeywords(reference);

        double ratio = 0.0;
        QStringList missed;
        if (keywords.isEmpty())
        {
            // 没有可切分要点时用参考答案二元组覆盖率兜底。
            ratio = bigramOverlapRatio(reference, text);
            if (ratio < 0.6)
                missed.append(reference);
        }
        else
        {
            double sum = 0.0;
            for (const QString &k : keywords)
            {
                const double m = keywordMatchRatio(k, normResp);
                sum += m;
                if (m < 0.6)
                    missed.append(k);
            }
            ratio = sum / static_cast<double>(keywords.size());
        }
        r.score = qBound(0, static_cast<int>(std::lround(ratio * 100.0)), 100);
        if (ratio >= 0.6 && missed.isEmpty())
        {
            r.correct = true;
            r.score = qMax(r.score, 60);
            r.feedback = QStringLiteral("要点齐全。%1").arg(ex.explanation);
        }
        else if (r.score >= 25)
        {
            r.partial = true;
            r.wrongReason = QStringLiteral("要点不全");
            r.feedback = QStringLiteral("还缺少这些要点：%1。请对照参考答案补全后再作答。")
                             .arg(missed.isEmpty() ? reference : missed.join(QStringLiteral("、")));
            r.recommendedSections = QStringList{ QStringLiteral("自测"), QStringLiteral("概念卡") };
        }
        else
        {
            r.wrongReason = QStringLiteral("回答偏离参考答案");
            r.feedback = QStringLiteral("回答未覆盖参考要点（缺少：%1）。建议重看「自测」与「概念卡」。")
                             .arg(missed.isEmpty() ? reference : missed.join(QStringLiteral("、")));
            r.recommendedSections = QStringList{ QStringLiteral("自测"), QStringLiteral("概念卡") };
        }
        break;
    }
    case ExerciseType::Coding:
    {
        const QString code = response.value(QStringLiteral("code")).toString();
        QStringList required;
        for (const QJsonValue &v : answer.value(QStringLiteral("requiredTokens")).toArray())
            if (v.isString())
                required.append(v.toString());
        const QString reference = answer.value(QStringLiteral("reference")).toString();
        r.correctAnswerText = reference;
        if (required.isEmpty())
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("编程题缺少关键结构定义"));

        const QString trimmed = code.trimmed();
        QStringList missing;
        for (const QString &token : required)
        {
            // 标识符按词边界匹配，避免子串误判。
            const QRegularExpression re(QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(token)));
            if (!re.match(trimmed).hasMatch())
                missing.append(token);
        }
        const int matched = required.size() - missing.size();
        const bool balanced = bracesBalanced(trimmed);
        const int lines = trimmed.isEmpty() ? 0 : trimmed.count(QLatin1Char('\n')) + 1;
        const double tokenScore = static_cast<double>(matched) / static_cast<double>(required.size());
        double structureScore = 0.0;
        if (balanced && lines >= 2 && trimmed.size() >= 20)
            structureScore = 1.0;
        else if (balanced && trimmed.size() >= 10)
            structureScore = 0.5;
        r.score = qBound(0, static_cast<int>(std::lround(tokenScore * 70.0 + structureScore * 30.0)), 100);
        if (missing.isEmpty() && balanced && lines >= 2 && trimmed.size() >= 20)
        {
            r.correct = true;
            r.score = 100;
            r.feedback = QStringLiteral("结构检查通过：包含关键标识符 %1 且括号配对。%2")
                             .arg(required.join(QStringLiteral("、")), ex.explanation);
        }
        else
        {
            r.partial = r.score >= 40;
            if (!missing.isEmpty() && !balanced)
                r.wrongReason = QStringLiteral("关键结构缺失且括号不匹配");
            else if (!missing.isEmpty())
                r.wrongReason = QStringLiteral("关键结构缺失");
            else if (!balanced)
                r.wrongReason = QStringLiteral("括号不匹配");
            else
                r.wrongReason = QStringLiteral("实现过短，缺少可运行结构");
            QStringList bits;
            if (!missing.isEmpty())
                bits.append(QStringLiteral("缺少关键标识符：%1").arg(missing.join(QStringLiteral("、"))));
            if (!balanced)
                bits.append(QStringLiteral("花括号或圆括号未成对"));
            if (bits.isEmpty())
                bits.append(QStringLiteral("实现长度不足（需至少 2 行且 ≥ 20 字符）"));
            r.feedback = QStringLiteral("%1。请对照「示例」区代码补齐后再提交。")
                             .arg(bits.join(QStringLiteral("；")));
            r.recommendedSections = QStringList{ QStringLiteral("示例"), QStringLiteral("示例讲解") };
        }
        break;
    }
    }

    *out = r;
    return AppError::ok();
}

AppError ExerciseService::createExercise(const Exercise &exercise, qint64 *outId)
{
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(exercise.lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;
    if (!domain::allExerciseTypes().contains(exercise.type))
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("题型非法"));
    if (exercise.stem.trimmed().isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("题干不能为空"));

    const QString source = exercise.source.isEmpty() ? QStringLiteral("user") : exercise.source;
    if (source != QStringLiteral("generated") && source != QStringLiteral("user")
        && source != QStringLiteral("verified"))
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("题目来源只能是 generated/user/verified"));

    const QJsonObject ans = parseJsonObject(exercise.answerJson);
    if (ans.isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("答案 JSON 非法或为空"));

    switch (exercise.type)
    {
    case ExerciseType::Single:
    case ExerciseType::Multiple:
    {
        if (exercise.options.size() < 2)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("选择题至少需要 2 个选项"));
        for (const QString &o : exercise.options)
            if (o.trimmed().isEmpty())
                return AppError(ErrorCode::InvalidArgument, QStringLiteral("选项不能为空"));
        const QJsonArray arr = ans.value(QStringLiteral("answers")).toArray();
        if (arr.size() < 1 || (exercise.type == ExerciseType::Single && arr.size() != 1))
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("选择题答案下标数量非法"));
        for (const QJsonValue &v : arr)
        {
            const int idx = v.toInt(-1);
            if (!v.isDouble() || idx < 0 || idx >= exercise.options.size())
                return AppError(ErrorCode::InvalidArgument, QStringLiteral("选择题答案下标越界"));
        }
        break;
    }
    case ExerciseType::Judge:
        if (!ans.value(QStringLiteral("answer")).isBool())
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("判断题答案必须是布尔值"));
        break;
    case ExerciseType::Blank:
    {
        const QJsonArray arr = ans.value(QStringLiteral("answers")).toArray();
        if (arr.isEmpty())
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("填空题至少需要一个答案"));
        for (const QJsonValue &v : arr)
            if (!v.isString() || v.toString().trimmed().isEmpty())
                return AppError(ErrorCode::InvalidArgument, QStringLiteral("填空题答案不能为空"));
        break;
    }
    case ExerciseType::ShortAnswer:
        if (ans.value(QStringLiteral("reference")).toString().trimmed().isEmpty())
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("简答题需要参考答案"));
        break;
    case ExerciseType::Coding:
    {
        const QJsonArray arr = ans.value(QStringLiteral("requiredTokens")).toArray();
        if (arr.isEmpty())
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("编程题需要 requiredTokens"));
        for (const QJsonValue &v : arr)
            if (!v.isString() || v.toString().trimmed().isEmpty())
                return AppError(ErrorCode::InvalidArgument, QStringLiteral("编程题关键标识符不能为空"));
        break;
    }
    }

    Exercise toInsert = exercise;
    toInsert.stem = exercise.stem.trimmed();
    toInsert.source = source;
    toInsert.difficulty = qBound(1, exercise.difficulty, 5);
    qint64 newId = 0;
    const AppError insErr = m_repo.insert(toInsert, &newId);
    if (!insErr.isOk())
        return insErr;
    if (outId)
        *outId = newId;
    return AppError::ok();
}

AppError ExerciseService::removeExercise(qint64 exerciseId)
{
    if (exerciseId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("exerciseId 非法"));
    Exercise ex;
    const AppError findErr = m_repo.find(exerciseId, &ex);
    if (!findErr.isOk())
        return findErr;
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(ex.lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;
    return m_repo.remove(exerciseId);
}

} // namespace application
} // namespace kf
