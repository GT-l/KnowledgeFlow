#pragma once

#include <QList>

#include <memory>

#include "Domain/AppError.h"
#include "Domain/Llm.h"
#include "Domain/Discovery.h"
#include "Domain/Knowledge.h"
#include "Domain/LearningContent.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

/**
 * @brief 把知识点 + 证据 + 公开资料整理成「标题 / 内容 / 示例」的学习内容。
 *
 * 只读、无副作用；不访问网络。无正文的知识点（例如一步式发现自动收录的候选）
 * 会退回到公开资料摘要与来源页面，再没有时给出明确的学习要点，
 * 保证今日任务页不会只显示一个「知识点 #175」而让用户不知道学什么。
 */
class LearningContentService
{
public:
    explicit LearningContentService(infra::Database &db);

    /// 读取知识点并组装学习内容；知识点不存在返回 NotFound。
    domain::AppError forKnowledge(qint64 knowledgeId, domain::LearningContent *out);

    /// 只取知识点标题（任务列表用，避免为每一行都拼完整内容）。
    domain::AppError titleFor(qint64 knowledgeId, QString *outTitle);

    /// 是否已有可直接学习的实质内容（达到微课深度，或用户自己填写的正文）。
    /// 空正文、只有通用占位简介的节点返回 false，由界面触发按需微课生成。
    static bool hasLessonContent(const domain::KnowledgeNode &node);

    /// 为缺少可学习正文的知识点调用 LLM 生成一节微课并写回知识点
    /// （正文 + 一句话定义，content_origin=model_generated）。
    /// 已有实质内容时不调用 LLM，直接返回当前内容且 *generated=false；
    /// LLM 未启用/失败时返回错误且不改库（调用方回落资料摘要展示）。
    domain::AppError generateLesson(qint64 knowledgeId, domain::LearningContent *out,
                                    bool *generated = nullptr);
    /// 同上，但使用调用方提供的增强器（测试或已持有 enhancer 的调用方）。
    domain::AppError generateLesson(qint64 knowledgeId,
                                    const std::shared_ptr<domain::ISemanticEnhancer> &enhancer,
                                    domain::LearningContent *out, bool *generated = nullptr);

    /// 纯函数：便于单元测试。sources 为关联的公开资料检索结果。
    static domain::LearningContent compose(
        const domain::KnowledgeNode &node,
        const QString &subjectName,
        const QList<domain::KnowledgeEvidence> &evidence,
        const QList<domain::DiscoveryResultRecord> &sources);

private:
    infra::Database &m_db;
};

} // namespace application
} // namespace kf
