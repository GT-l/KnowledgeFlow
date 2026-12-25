#pragma once

#include <QString>
#include <QStringList>

#include "Domain/KnowledgeCard.h"
#include "Domain/TeachingStrategy.h"

namespace kf
{
namespace application
{

/**
 * @brief 结构化知识点卡片的输入上下文。
 *
 * passages 与 sourceLines 一一对应，用于把抽取出的每条命题回溯到具体资料。
 */
struct KnowledgeCardInput
{
    QString title;
    QString subject;
    QString description;            ///< 已有简介（若非占位）
    QStringList passages;           ///< 按相关度排序的清洗段落
    QStringList sourceLines;        ///< 与 passages 对应的来源标签《标题》URL · 段落
    QStringList prerequisiteNames;
    QStringList successorNames;
    QStringList siblingNames;
    domain::DomainTemplate domain = domain::DomainTemplate::Theory;
};

/**
 * @brief 从资料中规则化抽取命题，组装完整可学的知识点卡片。
 *
 * 设计原则（对照知识图谱与教学设计规范）：
 *  - 知识点表现形式为「命题」，不是一句半句的术语解释；
 *  - 每条实质内容可回溯到 sourceQuotes / sourceLines，不凭空编造事实；
 *  - 覆盖定义、关键属性、因果、机制步骤、正例、反例、误区、先修关系、
 *    ABCD 学习目标、分层练习与带参考答案的自测；
 *  - 资料缺失的维度如实写入 missingAspects，不拿模板套话冒充知识点。
 */
class KnowledgeCardBuilder
{
public:
    static domain::KnowledgeCard build(const KnowledgeCardInput &input);

    /// 把旧版纯文本讲义/正文解析为结构化卡片（保留原始段落作为证据）。
    static domain::KnowledgeCard fromPlainText(const QString &text, const QString &title,
                                                const QString &subject = QString(),
                                                domain::DomainTemplate domain = domain::DomainTemplate::Theory);

    /// 把卡片展开为面向课程内容生成的教学素材，避免上下层重复实现抽取规则。
    static QStringList propositions(const domain::KnowledgeCard &card);
};

} // namespace application
} // namespace kf
