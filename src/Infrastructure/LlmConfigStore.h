#pragma once

#include <memory>

#include "Domain/Llm.h"

namespace kf
{
namespace infra
{

class OpenAiCompatibleEnhancer;

/**
 * @brief 应用内 LLM 配置存储（免费大模型 API：智谱 GLM 等 OpenAI 兼容端点）。
 *
 * 非敏感配置读取顺序：默认值（智谱免费模型）→ 本机数据目录 `data/llm.json`
 *   → 环境变量 `KF_LLM_*` 覆盖。
 *
 * 安全约束（E12-R-B 决策 #4）：API Key **只能**来自环境变量 `KF_LLM_API_KEY`，
 *   绝不写入 llm.json / 数据库 / 日志 / 源码 / 仓库。`LlmSettings::apiKey` 是内存中的
 *   运行时值（由 load() 从环境读取），save() 不会把它持久化，仅保存非敏感配置。
 */
struct LlmSettings
{
    domain::LlmConfig config;
    /// 运行时 Key，仅来自环境变量 KF_LLM_API_KEY；不参与持久化。
    QString apiKey;
};

class LlmConfigStore
{
public:
    /// 默认配置：智谱 BigModel 免费模型（glm-4-flash-250414 主，glm-4.7-flash 备用），默认关闭。
    static LlmSettings defaults();

    /// llm.json 的完整路径（位于 AppPaths::dataDir()）。
    static QString configPath();

    /// 读取配置（默认值 + llm.json 非敏感项 + 环境变量覆盖）。文件不存在/损坏时返回默认值。
    /// apiKey 字段仅来自环境变量 KF_LLM_API_KEY。
    static LlmSettings load();

    /// 仅保存非敏感配置到本机数据目录（不含 API Key）；失败时 errorOut 给出原因。
    static bool save(const LlmSettings &settings, QString *errorOut = nullptr);

    /// 已启用且配置完整时返回可用增强器，否则返回空（noteOut 给出原因，不含 Key）。
    static std::shared_ptr<OpenAiCompatibleEnhancer> makeEnhancer(QString *noteOut = nullptr);

    /// 是否已通过环境变量 KF_LLM_API_KEY 提供 Key（不返回 Key 本身）。
    static bool hasEnvironmentApiKey();
};

} // namespace infra
} // namespace kf
