#pragma once

#include <QString>
#include <QStringList>

#include "Domain/TeachingStrategy.h"

namespace kf
{
namespace domain
{

/**
 * @brief 结构化知识点卡片（知识图谱本体中的最小可教学、可测评单元）。
 *
 * 参考《基础教育知识图谱建设技术规范》与布鲁姆二维分类：
 *  - 身份与边界：title / subject / cognitiveLevel / knowledgeType
 *  - 内容与命题：definition / keyPropositions / why / mechanism
 *  - 示例与辨析：examples / counterExamples / misconceptions
 *  - 语义关系：prerequisites / successors / related
 *  - 教学与评价：objective / practice / selfCheck
 *  - 证据与溯源：sourceLines / sourceQuotes / missingAspects
 *
 * 以 JSON 形式存放在 KnowledgeNode.content 中（schema = kf.knowledge-card.v1），
 * 兼容旧版纯文本正文；所有实质内容均可回溯到 sourceQuotes，不凭空编造事实。
 */
struct KnowledgeCard
{
    QString schema = QStringLiteral("kf.knowledge-card.v1");
    QString title;
    QString subject;
    QString definition;
    QStringList keyPropositions;
    QString why;
    QStringList mechanism;
    QStringList examples;
    QStringList counterExamples;
    QStringList misconceptions;
    QString objective;
    QStringList prerequisites;
    QStringList successors;
    QStringList related;
    QString cognitiveLevel = QStringLiteral("理解");
    QString knowledgeType = QStringLiteral("概念性知识");
    DomainTemplate domain = DomainTemplate::Theory;
    QStringList practice;
    QString selfCheck;
    QStringList sourceLines;
    QStringList sourceQuotes;
    QStringList missingAspects;

    bool isValid() const { return schema == QStringLiteral("kf.knowledge-card.v1"); }

    /// 已具备实质资料的维度数量（0–10），用于质量评估与界面提示。
    int completeness() const;

    /// 序列化为可存入 KnowledgeNode.content 的 JSON 文本。
    QString toContent() const;

    /// 解析 content；非卡片 JSON 返回 isValid()==false 的空卡片。
    static KnowledgeCard fromContent(const QString &content, const QString &fallbackTitle = QString());

    /// 渲染为面向用户的完整讲义文本（知识页 / 今日任务 / 学习页共用）。
    QString toReadableText() const;

    /// 渲染为面向阅读界面的分段 Markdown 风格文本（带小标题与条目）。
    QString toMarkdown() const;
};

} // namespace domain
} // namespace kf
