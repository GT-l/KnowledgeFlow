#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "Domain/AppError.h"
#include "Domain/Curriculum.h"
#include "Domain/Llm.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

/**
 * E12-B 课程体系规划编排：pack/领域种子 → 大纲 → 模块细化 → 课时 → 校验 → 落库。
 * LLM 可用时分阶段调用并计 token；否则用资料证据做规则式整理，证据不足保持 draft 禁止排课。
 */
class CurriculumPlanner
{
public:
    CurriculumPlanner(infra::Database &db, infra::CurriculumRepository *repository,
                      domain::ISemanticEnhancer *enhancer = nullptr);

    domain::AppError build(qint64 subjectId, const QString &topic,
                           const QStringList &seedTexts, const QStringList &evidenceTexts,
                           QString *statusOut, domain::ValidationReport *reportOut);

    static QString algorithmVersion();

private:
    infra::Database &m_db;
    infra::CurriculumRepository *m_repository;
    domain::ISemanticEnhancer *m_enhancer;
};

} // namespace application
} // namespace kf
