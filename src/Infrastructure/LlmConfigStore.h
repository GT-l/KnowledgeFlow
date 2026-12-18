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
 * 读取顺序：默认值（智谱免费模型）→ 本机数据目录 `data/llm.json` → 环境变量 `KF_LLM_*` 覆盖。
 * API Key 只保存在本机数据目录的 llm.json 中（不写入数据库/日志/仓库，不随安装包分发）；
 * 设置页保存后由页面重新读取，不需要重启应用。
 */
struct LlmSettings
{
    domain::LlmConfig config;
    QString apiKey;
};

class LlmConfigStore
{
public:
    /// 默认配置：智谱 BigModel 免费模型（glm-4-flash-250414 主，glm-4.7-flash 备用），默认关闭。
    static LlmSettings defaults();

    /// llm.json 的完整路径（位于 AppPaths::dataDir()）。
    static QString configPath();

    /// 读取配置（默认值 + llm.json + 环境变量覆盖）。文件不存在/损坏时返回默认值。
    static LlmSettings load();

    /// 保存配置到本机数据目录；失败时 errorOut 给出原因（不含 Key）。
    static bool save(const LlmSettings &settings, QString *errorOut = nullptr);

    /// 已启用且配置完整时返回可用增强器，否则返回空（noteOut 给出原因，不含 Key）。
    static std::shared_ptr<OpenAiCompatibleEnhancer> makeEnhancer(QString *noteOut = nullptr);

    /// 本机是否已保存 API Key（不返回 Key 本身）。
    static bool hasSavedApiKey();
};

} // namespace infra
} // namespace kf
