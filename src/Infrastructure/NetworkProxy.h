#pragma once

namespace kf
{
namespace infra
{

/// 将 HTTP_PROXY / HTTPS_PROXY / ALL_PROXY 环境变量应用到 Qt 网络栈。
///
/// Qt 在 Windows 上默认只读取系统（IE）代理设置，不读取环境变量；当用户或
/// 运行环境通过环境变量指定代理时，应用内所有 QNetworkAccessManager 请求
/// （大模型 API、资料抓取、搜索来源）都会走该代理。本机回环地址始终直连。
/// 返回 true 表示已成功安装环境代理；未配置或配置非法时返回 false。
bool applyEnvironmentProxy();

} // namespace infra
} // namespace kf
