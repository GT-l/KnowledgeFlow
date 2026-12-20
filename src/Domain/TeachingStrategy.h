#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "Domain/Curriculum.h"

namespace kf
{
namespace domain
{

/**
 * @brief E12-R-C 教学策略：一个领域策略 = 关键词 + 动态教学模块清单 + 质量门槛。
 *
 * 设计约束（用户决策 #2 / #6）：
 *  - 不再固定 16 项章节；每个策略按知识类型定义自己的模块集合与顺序；
 *  - 领域判断与教学结构作为「策略数据」注册在注册表里，核心业务逻辑只查表，不硬编码领域分支；
 *  - 通过 TeachingStrategyRegistry::registerStrategy() 可扩展新策略或覆盖内置策略。
 */
struct TeachingModuleSpec
{
    SectionType type = SectionType::Concept;
    QString label;        ///< 策略内该模块的展示名（为空时回退 sectionTypeLabel）
    bool required = true; ///< 必学模块：缺失即质量门槛不通过
    int minChars = 0;     ///< 该模块最小字数要求（0 表示只要求非空）
};

struct TeachingStrategyProfile
{
    DomainTemplate id = DomainTemplate::Theory;
    QString key;          ///< 落库/协议键（programming/math/natural_science/theory/engineering/practice_skill）
    QString label;        ///< 展示名（中文）
    QStringList topicKeywords;
    /// 传给 LLM 的策略说明（数据驱动；核心生成逻辑不硬编码领域措辞）。
    QString llmGuidance;
    QList<TeachingModuleSpec> modules;
    bool requireCodeExample = false;
    int minTotalChars = 0;
};

/**
 * @brief 可扩展教学策略注册表（进程级单例，内置 6 类策略，支持运行时追加/覆盖）。
 *
 * 查找顺序：按注册顺序匹配主题关键词；主题未命中再匹配资料线索；仍未命中回退 Theory。
 */
class TeachingStrategyRegistry
{
public:
    static TeachingStrategyRegistry &instance();

    /// 注册/覆盖（按 id 覆盖）一个策略；核心生成逻辑无需改动。
    void registerStrategy(const TeachingStrategyProfile &profile);
    bool hasStrategy(DomainTemplate id) const;

    /// 取策略（未注册时返回回退策略，不崩溃）。
    TeachingStrategyProfile profile(DomainTemplate id) const;

    /// 主题/线索 → 策略。先主题后线索；未命中回退 Theory。
    DomainTemplate resolve(const QString &topic,
                           const QString &contentHint = QString()) const;

    /// E12-R-G：文本是否命中任一已注册策略的关键词。
    /// 未命中说明主题属于"域外"——用通用策略与真实资料组织基础内容时必须标记专业覆盖不足。
    bool matchesKnownDomain(const QString &text) const;

    QList<DomainTemplate> allStrategies() const;
    QList<TeachingStrategyProfile> allProfiles() const;

private:
    TeachingStrategyRegistry();
    void registerBuiltins();
    QList<TeachingStrategyProfile> m_profiles;
};

/// 模块的通用教学写作要求（供 LLM Prompt 使用；与领域无关）。
QString moduleDirective(SectionType type);

} // namespace domain
} // namespace kf
