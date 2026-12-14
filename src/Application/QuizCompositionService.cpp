#include "QuizCompositionService.h"

#include <QUuid>

#include "Infrastructure/QuizComposer.h"

namespace kf
{
namespace application
{

QuizCompositionService::QuizCompositionService(infra::Database &db) : m_papers(db)
{
}

domain::AppError QuizCompositionService::validate(const domain::QuizCompositionOptions &options)
{
    if (options.subjectId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subjectId is required"));
    }
    if (options.count <= 0 || options.count > 100)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("question count must be between 1 and 100"));
    }
    if (options.minDifficulty < 1 || options.maxDifficulty > 5
        || options.minDifficulty > options.maxDifficulty)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("difficulty range must be within 1-5 and ordered"));
    }
    if (options.coverageTarget < 0.0 || options.coverageTarget > 1.0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("coverage target must be within 0..1"));
    }
    if (options.mode == domain::QuizMode::Chapter && options.knowledgeId <= 0)
    {
        // 章节模式没有章节根时，与其默默当成整主题（会把「章节测试」变成「专项测试」），
        // 不如直接报参数错误。
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("chapter mode requires a knowledge root id"));
    }
    if (!options.difficultyMix.isEmpty() && options.difficultyMix.size() != 5)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("difficulty mix must have exactly 5 weights"));
    }
    return domain::AppError::ok();
}

domain::AppError QuizCompositionService::build(const domain::QuizCompositionOptions &options,
                                               domain::ComposedPaper *out)
{
    if (out)
        *out = domain::ComposedPaper();
    const domain::AppError invalid = validate(options);
    if (!invalid.isOk())
        return invalid;

    bool exists = false;
    domain::AppError err = m_papers.subjectExists(options.subjectId, &exists);
    if (!err.isOk())
        return err;
    if (!exists)
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("subject %1 not found").arg(options.subjectId));
    }

    int scopeKnowledge = 0;
    err = m_papers.countScopeKnowledge(options.subjectId, options.knowledgeId, &scopeKnowledge);
    if (!err.isOk())
        return err;

    QList<domain::Question> pool;
    if (options.mode == domain::QuizMode::WrongRetry)
        err = m_papers.listWrongRetryCandidates(options, &pool);
    else
        err = m_papers.listCandidates(options, &pool);
    if (!err.isOk())
        return err;

    domain::ComposedPaper paper =
        infra::QuizComposer::compose(pool, options, scopeKnowledge);
    paper.subjectId = options.subjectId;
    paper.knowledgeId = options.knowledgeId;

    // sessionId 内含模式与种子：答题记录按 session_id 就能追溯到「哪份卷、什么种子」，
    // 配合 quiz_papers 的卷面 JSON 可以完整复现（B09 验收点）。
    const QString nonce = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    paper.sessionId = QStringLiteral("quiz-%1-s%2-%3")
                          .arg(domain::quizModeToString(paper.mode))
                          .arg(paper.seed)
                          .arg(nonce);
    paper.createdAt = infra::Database::nowIsoUtc();
    if (out)
        *out = paper;
    return domain::AppError::ok();
}

domain::AppError QuizCompositionService::preview(const domain::QuizCompositionOptions &options,
                                                 domain::ComposedPaper *out)
{
    return build(options, out);
}

domain::AppError QuizCompositionService::compose(const domain::QuizCompositionOptions &options,
                                                 domain::ComposedPaper *out)
{
    domain::ComposedPaper paper;
    domain::AppError err = build(options, &paper);
    if (!err.isOk())
        return err;

    qint64 id = 0;
    err = m_papers.insertPaper(paper, &id);
    if (!err.isOk())
        return err;
    paper.id = id;
    if (out)
        *out = paper;
    return domain::AppError::ok();
}

domain::AppError QuizCompositionService::findPaper(const QString &sessionId,
                                                   domain::ComposedPaper *out)
{
    if (sessionId.trimmed().isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("sessionId is required"));
    }
    return m_papers.findPaper(sessionId, out);
}

domain::AppError QuizCompositionService::history(qint64 subjectId, int limit,
                                                 QList<domain::PaperSummary> *out)
{
    if (subjectId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subjectId is required"));
    }
    return m_papers.listPapers(subjectId, limit, out);
}

} // namespace application
} // namespace kf
