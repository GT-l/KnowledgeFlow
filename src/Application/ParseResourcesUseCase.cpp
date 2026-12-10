#include "ParseResourcesUseCase.h"

#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

ParseResourcesUseCase::ParseResourcesUseCase(const domain::IDocumentParser &parser,
                                             infra::ResourceRepository &repository)
    : m_parser(parser), m_repository(repository)
{
}

domain::AppError ParseResourcesUseCase::parseOne(qint64 resourceId,
                                                 domain::CleanDocument *out,
                                                 Result *result)
{
    if (out)
        *out = domain::CleanDocument();

    domain::ResourceRecord record;
    const domain::AppError found = m_repository.findById(resourceId, &record);
    if (!found.isOk())
    {
        if (result)
        {
            ++result->failed;
            result->errors.append(found.message());
        }
        return found;
    }
    if (record.id <= 0)
    {
        const domain::AppError err(domain::ErrorCode::NotFound,
                                   QStringLiteral("resource %1 not found").arg(resourceId));
        if (result)
        {
            ++result->failed;
            result->errors.append(err.message());
        }
        return err;
    }
    if (record.status != QStringLiteral("raw"))
    {
        if (result)
            ++result->skipped;
        return domain::AppError::ok(); // 保护已清洗/已确认内容
    }

    domain::CleanDocument document;
    const domain::AppError parseError = m_parser.parse(record.content, &document);
    if (!parseError.isOk())
    {
        m_repository.updateStatus(resourceId, QStringLiteral("failed"), parseError.message());
        if (result)
        {
            ++result->failed;
            result->errors.append(QStringLiteral("%1: %2")
                                      .arg(record.url, parseError.message()));
        }
        return parseError;
    }

    document.resourceId = resourceId;
    if (document.title.isEmpty())
        document.title = record.title;
    if (document.language.isEmpty())
        document.language = record.language;

    bool duplicate = false;
    const domain::AppError hashError = m_repository.existsByHashExcluding(
        record.subjectId, document.contentHash, resourceId, &duplicate);
    if (!hashError.isOk())
    {
        if (result)
        {
            ++result->failed;
            result->errors.append(hashError.message());
        }
        return hashError;
    }
    if (duplicate)
    {
        m_repository.updateStatus(resourceId, QStringLiteral("deprecated"),
                                  QStringLiteral("duplicate cleaned content"));
        if (result)
            ++result->skipped;
        if (out)
            *out = document;
        return domain::AppError::ok();
    }

    const domain::AppError saveError = m_repository.applyCleaned(
        resourceId, document.title, document.language, document.contentHash, document.segments);
    if (!saveError.isOk())
    {
        m_repository.updateStatus(resourceId, QStringLiteral("failed"), saveError.message());
        if (result)
        {
            ++result->failed;
            result->errors.append(saveError.message());
        }
        return saveError;
    }

    if (result)
        ++result->parsed;
    if (out)
        *out = document;
    return domain::AppError::ok();
}

domain::AppError ParseResourcesUseCase::parseAll(qint64 subjectId,
                                                 domain::CancellationToken token,
                                                 Result *result)
{
    if (result)
        *result = Result();

    QList<domain::ResourceRecord> pending;
    const domain::AppError listError = m_repository.listByStatus(
        subjectId, QStringLiteral("raw"), &pending);
    if (!listError.isOk())
    {
        if (result)
        {
            ++result->failed;
            result->errors.append(listError.message());
        }
        return listError;
    }

    for (const domain::ResourceRecord &record : pending)
    {
        if (token.isCancelled())
        {
            const domain::AppError cancelled(domain::ErrorCode::UserCancelled,
                                             QStringLiteral("parsing cancelled"));
            if (result)
                result->errors.append(cancelled.message());
            return cancelled;
        }
        domain::CleanDocument ignored;
        parseOne(record.id, &ignored, result); // 单条失败不阻断后续资料
    }
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
