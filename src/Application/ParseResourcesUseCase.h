#pragma once

#include <QStringList>

#include "Domain/CancellationToken.h"
#include "Domain/Parsing.h"
#include "Infrastructure/ResourceRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief A06 清洗用例：把 A05 保存的 raw 资料解析为段落化 CleanDocument。
 *
 * 只处理 status='raw' 的资源，不覆盖用户已确认/已归档内容；解析失败写真实
 * 错误原因并把资源标为 failed，绝不把空正文保存为 cleaned。
 */
class ParseResourcesUseCase
{
public:
    struct Result
    {
        int parsed = 0;
        int skipped = 0;
        int failed = 0;
        QStringList errors;
    };

    ParseResourcesUseCase(const domain::IDocumentParser &parser,
                          infra::ResourceRepository &repository);

    domain::AppError parseOne(qint64 resourceId, domain::CleanDocument *out, Result *result);
    domain::AppError parseAll(qint64 subjectId, domain::CancellationToken token, Result *result);

private:
    const domain::IDocumentParser &m_parser;
    infra::ResourceRepository &m_repository;
};

} // namespace application
} // namespace kf
