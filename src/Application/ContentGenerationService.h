#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <memory>

#include "Domain/AppError.h"
#include "Domain/Curriculum.h"
#include "Domain/Llm.h"
#include "Domain/TeachingStrategy.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

/**
 * @brief E12-R-C 课程内容生成引擎（教学策略驱动的动态模块 + 分阶段生成 + 质量验证）。
 *
 * 职责：
 *  - 按 E12-C 落库的课程顺序（模块 order_index → 课时 order_index）消费课时，不重新引入 pack 顺序；
 *  - 按「六类教学策略」生成该策略自己的动态教学模块（不再固定 16 项）；
 *  - 分阶段生成：知识点分析 → 模块规划 → 讲解/示例/练习 → 质量验证 → 持久化；
 *  - 用 TeachingQualityValidator 做结构 + 实质 + 领域约束验证（通过=ready，不通过=draft）；
 *  - curriculum_generation_jobs(stage='content') 记录每课时生成任务：缓存命中不重复生成、
 *    中断后从 pending/running 任务断点续跑；
 *  - 支持按 days（3–7 天）× 每日分钟预算预生成最近若干天课程，供后台续生成 Job 调用；
 *  - LLM 可用时调用 ISemanticEnhancer::generateStructuredLesson（新 Schema），失败/未配置自动回落规则+证据。
 */
class ContentGenerationService
{
public:
    explicit ContentGenerationService(infra::Database &db,
                                      std::shared_ptr<domain::ISemanticEnhancer> enhancer = nullptr);

    static QString algorithmVersion();

    /// 主题/内容线索 → 教学策略（查策略注册表；核心逻辑不硬编码领域分支）。
    static domain::DomainTemplate detectTemplate(const QString &topic,
                                                 const QString &contentHint = QString());

    /// 指定策略的动态教学模块类型清单（按策略模块顺序）。
    static QList<domain::SectionType> moduleTypes(domain::DomainTemplate tmpl);

    /// 指定策略的动态教学模块数量（替代固定 16 项）。
    static int moduleCount(domain::DomainTemplate tmpl);

    /// 纯函数输入：一个课时的全部可用资料（不读库，便于单测）。
    struct LessonMaterial
    {
        QString lessonTitle;
        QString subjectName;
        QString knowledgeDescription;
        QString knowledgeContent;
        QStringList evidenceTexts;
        QStringList sourceLines;
        QStringList prerequisiteNames;
        QStringList successorNames;
        QStringList siblingTitles;
        QStringList evidenceRefs; ///< 证据引用（knowledge:<id> / URL），写入 evidence_json
    };

    /// 纯函数：按策略拼出该策略的动态教学模块；llmLesson 非空时用模型内容覆盖对应模块。
    static QList<domain::SectionDraft> composeSections(
        const LessonMaterial &material, domain::DomainTemplate tmpl,
        const domain::ResourceKnowledgePoint *llmLesson = nullptr);

    /// 单课时生成：生成策略模块、质量验证并更新状态；已有缓存且非 force 时跳过。
    domain::AppError generateLesson(qint64 lessonId,
                                    const domain::ContentGenerationOptions &options,
                                    domain::ContentGenerationReport *reportOut = nullptr);

    /// 批量预生成：按课程 DAG 顺序取 days 天预算内课时；缓存跳过，失败记录留待续跑。
    domain::AppError generateForSubject(qint64 subjectId,
                                        const domain::ContentGenerationOptions &options,
                                        domain::ContentGenerationReport *reportOut = nullptr);

private:
    /// 核心拼装：按策略模块顺序输出；llmOverrides 按模块类型覆盖内容并标记 ModelGenerated。
    static QList<domain::SectionDraft> composeSectionsFor(
        const LessonMaterial &material, const domain::TeachingStrategyProfile &profile,
        const QHash<domain::SectionType, QString> &llmOverrides);

    domain::AppError generateOne(const infra::CurriculumRepository::LessonRow &lesson,
                                 const QString &subjectName,
                                 domain::DomainTemplate tmpl,
                                 const domain::ContentGenerationOptions &options,
                                 const QList<infra::CurriculumRepository::JobRow> &jobs,
                                 const QHash<qint64, QStringList> &prerequisites,
                                 const QHash<qint64, QStringList> &successors,
                                 domain::ContentGenerationReport *report);

    infra::Database &m_db;
    std::shared_ptr<domain::ISemanticEnhancer> m_enhancer;
};

} // namespace application
} // namespace kf
