#pragma once

#include <QList>

#include "Domain/AppError.h"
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
