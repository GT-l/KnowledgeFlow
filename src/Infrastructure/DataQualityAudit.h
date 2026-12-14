#pragma once

#include <QHash>
#include <QStringList>

#include "Domain/AppError.h"

namespace kf
{
namespace infra
{

class Database;

/**
 * @brief B00 阶段一数据质量只读审计结果。
 *
 * 审计不改数据库；orphanCounts / duplicate* 非零即视为需要修复的数据问题。
 * pointsWithoutEvidence 是观察指标：自动候选可能尚未确认，不直接判失败。
 */
struct DataQualityReport
{
    int schemaVersion = -1;
    QHash<QString, int> rowCounts;
    QHash<QString, int> orphanCounts;
    /// FIX-05 F-42：knowledge_duplicates 的 status 分布（四个合法状态都会出现，
    /// 没有记录的状态填 0），用于发现 suggested 长期堆积。
    QHash<QString, int> duplicateStatusCounts;
    int pointsWithoutEvidence = 0;
    int duplicateSubjectNames = 0;
    int duplicateKnowledgeNames = 0;
    int emptyResources = 0;
    QStringList issues;

    bool ok() const { return issues.isEmpty(); }
};

class DataQualityAudit
{
public:
    static domain::AppError run(Database &db, DataQualityReport *out);
};

} // namespace infra
} // namespace kf
