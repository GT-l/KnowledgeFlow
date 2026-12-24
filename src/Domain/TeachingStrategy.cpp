#include "Domain/TeachingStrategy.h"

namespace kf
{
namespace domain
{

namespace
{

TeachingModuleSpec mod(SectionType type, bool required, int minChars)
{
    TeachingModuleSpec s;
    s.type = type;
    s.label = sectionTypeLabel(type);
    s.required = required;
    s.minChars = minChars;
    return s;
}

QList<TeachingModuleSpec> modules(std::initializer_list<TeachingModuleSpec> list)
{
    return QList<TeachingModuleSpec>(list);
}

} // namespace

TeachingStrategyRegistry::TeachingStrategyRegistry()
{
    registerBuiltins();
}

TeachingStrategyRegistry &TeachingStrategyRegistry::instance()
{
    static TeachingStrategyRegistry registry;
    return registry;
}

void TeachingStrategyRegistry::registerBuiltins()
{
    // 1. 编程与软件工程：围绕「概念 → 可运行示例 → 逐段解释 → 实现步骤 → 动手实践」组织。
    {
        TeachingStrategyProfile p;
        p.id = DomainTemplate::Programming;
        p.key = QStringLiteral("programming");
        p.label = QStringLiteral("编程与软件工程");
        p.topicKeywords = {
            QStringLiteral("c++"), QStringLiteral("cpp"), QStringLiteral("python"), QStringLiteral("java"),
            QStringLiteral("rust"), QStringLiteral("编程"), QStringLiteral("代码"),
            QStringLiteral("程序"), QStringLiteral("算法"), QStringLiteral("函数"),
            QStringLiteral("指针"), QStringLiteral("stl"), QStringLiteral("linux"),
            QStringLiteral("开发"), QStringLiteral("计算机"), QStringLiteral("操作系统"),
            QStringLiteral("机器学习"), QStringLiteral("深度学习"), QStringLiteral("神经网络"),
            QStringLiteral("人工智能")
        };
        p.llmGuidance = QStringLiteral(
            "用户正在学习编程与软件工程。讲解必须先说清概念，再给出完整、可运行、"
            "可复制的代码示例，并逐段解释每段代码在做什么；要指出边界条件、常见错误与调试方法。");
        p.requireCodeExample = true;
        p.modules = modules({
            mod(SectionType::Concept, true, 12),
            mod(SectionType::Objective, true, 20),
            mod(SectionType::Why, false, 10),
            mod(SectionType::Principle, true, 80),
            mod(SectionType::Example, true, 40),
            mod(SectionType::ExampleWalkthrough, false, 10),
            mod(SectionType::Steps, false, 10),
            mod(SectionType::Pitfall, true, 10),
            mod(SectionType::Practice, true, 10),
            mod(SectionType::SelfCheck, true, 20),
            mod(SectionType::Summary, false, 10),
            mod(SectionType::Source, false, 0),
        });
        p.minTotalChars = 400;
        registerStrategy(p);
    }

    // 2. 数学与计算：以公式、推导、计算步骤、典型例题与易错步骤为核心。
    {
        TeachingStrategyProfile p;
        p.id = DomainTemplate::Math;
        p.key = QStringLiteral("math");
        p.label = QStringLiteral("数学与计算");
        p.topicKeywords = {
            QStringLiteral("数学"), QStringLiteral("线性代数"), QStringLiteral("微积分"),
            QStringLiteral("概率"), QStringLiteral("统计"), QStringLiteral("矩阵"),
            QStringLiteral("导数"), QStringLiteral("积分"), QStringLiteral("公式"),
            QStringLiteral("梯度"), QStringLiteral("方程"), QStringLiteral("向量"),
            QStringLiteral("几何"), QStringLiteral("数论")
        };
        p.llmGuidance = QStringLiteral(
            "用户正在学习数学与计算。讲解必须给出公式或关系式，按步骤展示推导或计算过程，"
            "并给出典型例题、每一步的依据与易错步骤；能用简单数值例子验证结论。");
        p.modules = modules({
            mod(SectionType::Concept, true, 12),
            mod(SectionType::Objective, true, 20),
            mod(SectionType::Why, false, 10),
            mod(SectionType::Principle, true, 80),
            mod(SectionType::Formula, true, 8),
            mod(SectionType::Steps, true, 10),
            mod(SectionType::Example, true, 40),
            mod(SectionType::Pitfall, true, 10),
            mod(SectionType::Practice, true, 10),
            mod(SectionType::SelfCheck, true, 20),
            mod(SectionType::Summary, false, 10),
            mod(SectionType::Source, false, 0),
        });
        p.minTotalChars = 400;
        registerStrategy(p);
    }

    // 3. 自然科学：现象 → 原理机制 → 对照实例 → 实验/观察 → 应用。
    {
        TeachingStrategyProfile p;
        p.id = DomainTemplate::NaturalScience;
        p.key = QStringLiteral("natural_science");
        p.label = QStringLiteral("自然科学");
        p.topicKeywords = {
            QStringLiteral("物理"), QStringLiteral("化学"), QStringLiteral("生物"),
            QStringLiteral("天文"), QStringLiteral("地质"), QStringLiteral("自然科学"),
            QStringLiteral("分子"), QStringLiteral("细胞"), QStringLiteral("力学"),
            QStringLiteral("电磁"), QStringLiteral("量子"), QStringLiteral("遗传"),
            QStringLiteral("生态"), QStringLiteral("实验")
        };
        p.llmGuidance = QStringLiteral(
            "用户正在学习自然科学。讲解要从可观察的现象出发，说明背后的机制与因果关系，"
            "给出具体实例或实验过程、变量与条件变化带来的差异，并提醒常见误解。");
        p.modules = modules({
            mod(SectionType::Concept, true, 12),
            mod(SectionType::Objective, true, 20),
            mod(SectionType::Why, true, 10),
            mod(SectionType::Principle, true, 80),
            mod(SectionType::Steps, false, 10),
            mod(SectionType::Example, true, 40),
            mod(SectionType::Comparison, false, 10),
            mod(SectionType::Pitfall, true, 10),
            mod(SectionType::Practice, true, 10),
            mod(SectionType::SelfCheck, true, 20),
            mod(SectionType::Summary, false, 10),
            mod(SectionType::Source, false, 0),
        });
        p.minTotalChars = 400;
        registerStrategy(p);
    }

    // 4. 理论与人文知识：概念 → 论证结构 → 对比/脉络 → 案例 → 辨析 → 实践运用。
    {
        TeachingStrategyProfile p;
        p.id = DomainTemplate::Theory;
        p.key = QStringLiteral("theory");
        p.label = QStringLiteral("理论与人文知识");
        p.topicKeywords = {
            QStringLiteral("哲学"), QStringLiteral("认识论"), QStringLiteral("历史"),
            QStringLiteral("文学"), QStringLiteral("社会学"), QStringLiteral("心理学"),
            QStringLiteral("伦理"), QStringLiteral("理论"), QStringLiteral("人文"),
            QStringLiteral("逻辑"), QStringLiteral("政治"), QStringLiteral("经济"),
            QStringLiteral("法律")
        };
        p.llmGuidance = QStringLiteral(
            "用户正在学习理论与人文知识。讲解要说明概念的定义、产生背景与论证结构，"
            "通过正反案例与相近概念对比帮助理解，并指出容易混淆或误用的地方。");
        p.modules = modules({
            mod(SectionType::Concept, true, 12),
            mod(SectionType::Objective, true, 20),
            mod(SectionType::Why, true, 10),
            mod(SectionType::Principle, true, 80),
            mod(SectionType::Comparison, false, 10),
            mod(SectionType::Example, true, 40),
            mod(SectionType::Pitfall, true, 10),
            mod(SectionType::Relation, false, 10),
            mod(SectionType::Practice, true, 10),
            mod(SectionType::SelfCheck, true, 20),
            mod(SectionType::Summary, false, 10),
            mod(SectionType::Source, false, 0),
        });
        p.minTotalChars = 400;
        registerStrategy(p);
    }

    // 5. 工程技术：问题 → 约束 → 方案对比/选型 → 实施步骤 → 风险与回退。
    {
        TeachingStrategyProfile p;
        p.id = DomainTemplate::Engineering;
        p.key = QStringLiteral("engineering");
        p.label = QStringLiteral("工程技术");
        p.topicKeywords = {
            QStringLiteral("工程"), QStringLiteral("架构"), QStringLiteral("网络"),
            QStringLiteral("协议"), QStringLiteral("部署"), QStringLiteral("运维"),
            QStringLiteral("数据库"), QStringLiteral("测试"), QStringLiteral("系统设计"),
            QStringLiteral("微服务"), QStringLiteral("信号"), QStringLiteral("电路"),
            QStringLiteral("机械"), QStringLiteral("土木"), QStringLiteral("自动化")
        };
        p.llmGuidance = QStringLiteral(
            "用户正在学习工程技术。讲解要从实际工程问题和约束条件出发，"
            "说明实施步骤、方案对比与选型依据，并写明潜在风险、验证方式与回退策略。");
        p.modules = modules({
            mod(SectionType::Concept, true, 12),
            mod(SectionType::Objective, true, 20),
            mod(SectionType::Why, true, 10),
            mod(SectionType::Principle, true, 80),
            mod(SectionType::Steps, true, 10),
            mod(SectionType::Example, true, 40),
            mod(SectionType::ExampleWalkthrough, false, 10),
            mod(SectionType::Comparison, true, 10),
            mod(SectionType::Pitfall, true, 10),
            mod(SectionType::Practice, true, 10),
            mod(SectionType::SelfCheck, true, 20),
            mod(SectionType::Summary, false, 10),
            mod(SectionType::Source, false, 0),
        });
        p.minTotalChars = 400;
        registerStrategy(p);
    }

    // 6. 实践技能：目标 → 操作步骤 → 示范示例 → 动手练习 → 失误纠正 → 自测。
    {
        TeachingStrategyProfile p;
        p.id = DomainTemplate::PracticeSkill;
        p.key = QStringLiteral("practice_skill");
        p.label = QStringLiteral("实践技能");
        p.topicKeywords = {
            QStringLiteral("实践"), QStringLiteral("技能"), QStringLiteral("实操"),
            QStringLiteral("手工"), QStringLiteral("烹饪"), QStringLiteral("摄影"),
            QStringLiteral("绘画"), QStringLiteral("乐器"), QStringLiteral("游泳"),
            QStringLiteral("驾驶"), QStringLiteral("维修"), QStringLiteral("园艺"),
            QStringLiteral("健身"), QStringLiteral("急救")
        };
        p.llmGuidance = QStringLiteral(
            "用户正在学习一项实践技能。讲解要给出可照着做、可反复练习的操作步骤，"
            "说明每一步的动作要点与判断标准、常见失误及纠正方法，并安排可执行的练习任务。");
        p.modules = modules({
            mod(SectionType::Objective, true, 20),
            mod(SectionType::Why, false, 10),
            mod(SectionType::Principle, true, 80),
            mod(SectionType::Steps, true, 10),
            mod(SectionType::Example, true, 40),
            mod(SectionType::Practice, true, 10),
            mod(SectionType::Pitfall, true, 10),
            mod(SectionType::SelfCheck, true, 20),
            mod(SectionType::Summary, false, 10),
            mod(SectionType::Source, false, 0),
        });
        p.minTotalChars = 300;
        registerStrategy(p);
    }
}

void TeachingStrategyRegistry::registerStrategy(const TeachingStrategyProfile &profile)
{
    if (profile.key.trimmed().isEmpty())
        return;
    for (int i = 0; i < m_profiles.size(); ++i)
    {
        if (m_profiles.at(i).id == profile.id)
        {
            m_profiles[i] = profile;
            return;
        }
    }
    m_profiles.append(profile);
}

bool TeachingStrategyRegistry::hasStrategy(DomainTemplate id) const
{
    for (const auto &p : m_profiles)
        if (p.id == id)
            return true;
    return false;
}

TeachingStrategyProfile TeachingStrategyRegistry::profile(DomainTemplate id) const
{
    for (const auto &p : m_profiles)
        if (p.id == id)
            return p;
    return m_profiles.isEmpty() ? TeachingStrategyProfile() : m_profiles.first();
}

DomainTemplate TeachingStrategyRegistry::resolve(const QString &topic,
                                                 const QString &contentHint) const
{
    auto find = [this](const QString &rawText) -> const TeachingStrategyProfile * {
        const QString text = rawText.normalized(QString::NormalizationForm_KC).toLower();
        if (text.trimmed().isEmpty())
            return nullptr;
        for (const auto &p : m_profiles)
        {
            for (const QString &w : p.topicKeywords)
            {
                if (!w.isEmpty() && text.contains(w.toLower()))
                    return &p;
            }
        }
        return nullptr;
    };
    if (const TeachingStrategyProfile *p = find(topic))
        return p->id;
    if (const TeachingStrategyProfile *p = find(contentHint))
        return p->id;
    return DomainTemplate::Theory;
}

QList<DomainTemplate> TeachingStrategyRegistry::allStrategies() const
{
    QList<DomainTemplate> out;
    for (const auto &p : m_profiles)
        out.append(p.id);
    return out;
}

bool TeachingStrategyRegistry::matchesKnownDomain(const QString &text) const
{
    const QString lower = text.toLower();
    if (lower.trimmed().isEmpty())
        return false;
    for (const auto &p : m_profiles)
        for (const QString &w : p.topicKeywords)
            if (!w.isEmpty() && lower.contains(w.toLower()))
                return true;
    return false;
}

QList<TeachingStrategyProfile> TeachingStrategyRegistry::allProfiles() const
{
    return m_profiles;
}

QString moduleDirective(SectionType type)
{
    switch (type)
    {
    case SectionType::Concept:
        return QStringLiteral("是什么：先用直观解释，再给专业定义，点明关键术语。");
    case SectionType::Objective:
        return QStringLiteral("学习目标：学完能解释什么、能完成什么可验证任务。");
    case SectionType::Why:
        return QStringLiteral("为什么学：它解决什么实际问题、在知识体系中处于什么位置。");
    case SectionType::Principle:
        return QStringLiteral("工作原理：讲清机制/推导/步骤与前提条件，不要只给结论。");
    case SectionType::Formula:
        return QStringLiteral("公式/关系式：写出关键公式或关系式并解释各符号含义。");
    case SectionType::Steps:
        return QStringLiteral("操作/实现步骤：按顺序列出可执行的步骤与每步目的。");
    case SectionType::Example:
        return QStringLiteral("实际示例：完整具体（编程类给出可运行代码），能与本节目标对应。");
    case SectionType::ExampleWalkthrough:
        return QStringLiteral("示例讲解：逐段拆解示例的关键语句、执行过程与边界情况。");
    case SectionType::Comparison:
        return QStringLiteral("对比辨析：与相近概念/方案/条件下的差异和选择依据。");
    case SectionType::Pitfall:
        return QStringLiteral("常见误区：由本节知识产生的具体误区、原因与正确理解。");
    case SectionType::Relation:
        return QStringLiteral("前置知识与关联：学习前需具备的知识，或与后续课程的衔接。");
    case SectionType::Practice:
        return QStringLiteral("动手实践：给出一个可独立完成的实际任务与完成标准。");
    case SectionType::SelfCheck:
        return QStringLiteral("练习与自测：给出题目、参考答案与简要解析。");
    case SectionType::Summary:
        return QStringLiteral("本节总结：核心知识、关键关系与容易混淆之处。");
    case SectionType::Further:
        return QStringLiteral("延伸学习：下一步可继续深入的方向或关联课时。");
    case SectionType::Source:
        return QStringLiteral("资料来源：本节依据的资料或知识点来源（无来源时如实说明）。");
    }
    return QStringLiteral("围绕本节学习目标组织内容。");
}

} // namespace domain
} // namespace kf
