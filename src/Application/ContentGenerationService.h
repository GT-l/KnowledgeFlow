#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <memory>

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
 * @brief E12-D 课程内容生成引擎（16 项结构化教学章节 + 分领域教学模板）。
 *
 * 职责：
 *  - 按 E12-C 落库的课程顺序（模块 order_index → 课时 order_index）消费课时，不重新引入 pack 顺序；
 *  - 为每个课时生成 16 项 lesson_sections（concept/objective/why/principle/formula/steps/
 *    example/example_walkthrough/comparison/pitfall/relation/practice/self_check/summary/
 *    further/source）；
 *  - 按主题判定分领域模板（编程/数学/理论/工程）：同样 16 项结构，示例/公式/步骤写法与门槛不同；
 *  - 跑 CurriculumValidator::checkLearnability 更新 lesson 状态（通过=ready，不通过=draft）；
 *  - curriculum_generation_jobs(stage='content') 记录每课时生成任务：缓存命中不重复生成、
 *    中断后从 pending/running 任务断点续跑；
 *  - 支持按 days（3–7 天）× 每日分钟预算预生成最近若干天课程，供后台续生成 Job 调用；
 *  - LLM 可用时调用 ISemanticEnhancer::generateLesson 增强，失败/未配置自动回落规则+证据。
 */
class ContentGenerationService
{
public:
    explicit ContentGenerationService(infra::Database &db,
                                      std::shared_ptr<domain::ISemanticEnhancer> enhancer = nullptr);

    static QString algorithmVersion();

    /// 主题/内容线索 → 分领域教学模板。
    static domain::DomainTemplate detectTemplate(const QString &topic,
                                                 const QString &contentHint = QString());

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

    /// 纯函数：由资料 + 模板拼出 16 项教学章节；llmLesson 非空时用模型内容覆盖对应小节。
    static QList<domain::SectionDraft> composeSections(
        const LessonMaterial &material, domain::DomainTemplate tmpl,
        const domain::ResourceKnowledgePoint *llmLesson = nullptr);

    /// 单课时生成：生成 16 项章节、门槛判定并更新状态；已有缓存且非 force 时跳过。
    domain::AppError generateLesson(qint64 lessonId,
                                    const domain::ContentGenerationOptions &options,
                                    domain::ContentGenerationReport *reportOut = nullptr);

    /// 批量预生成：按课程 DAG 顺序取 days 天预算内课时；缓存跳过，失败记录留待续跑。
    domain::AppError generateForSubject(qint64 subjectId,
                                        const domain::ContentGenerationOptions &options,
                                        domain::ContentGenerationReport *reportOut = nullptr);

private:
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
