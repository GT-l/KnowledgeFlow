# v0.1.4 发版说明（联网知识点正文回填与科技风系统主题）

发布日期：2026-12-24。本版为内容完整性与界面视觉的修复批次（基线 v0.1.3 `053cc57`）：修复非 LLM 模式下联网发现「只有知识点标题、缺少正文」的问题，充实默认课程内容，并重做科技风界面、自动跟随系统浅色/深色主题。版本号从 0.1.3 升为 **0.1.4**（修复/体验改进批次，按补丁版本发布）。**无 schema 迁移，沿用 v29**。

## 1. 更新总览

| 方向 | 改前问题 | v0.1.4 变更及验收依据 |
|---|---|---|
| 联网发现正文 | 只把知识点名与「来自知识发现任务」占位简介落库；段落回填依赖关键词整词精确命中，命中不到就只剩标题 | 重写 `attachPassages`：按整词 / 章节 / 分词 / 中文二元组 / 相邻代码给清洗段落打分，每节点取 4 段组成带来源标题与 URL 的可核对正文并写入证据；整词未命中时退回本次任务已抓取资料的段落 |
| 提取阶段依据 | 提取时仅保存检索摘要，正文留空 | `makeNodeCandidate` 同步把依据片段写成正文与简介；新增 `fillMissingCandidateBodies()` 在发现结束与首页知识树构建后兜底补齐仍缺正文的自动候选 |
| 默认课程内容偏少 | 课程生成只取正文或简介其一，证据最多 3 段 500 字 | 合并「简介 + 正文 + 最多 5 段证据」（上限 3600 字），核心原理上限 2600 字、示例 900 字；保护 `model_generated` 微课与用户修改过的正文/非占位简介 |
| 界面视觉 | 浅色平面风格，不随系统主题变化 | 重写 `Theme` 为 token 化浅/深两套科技风配色：冷蓝分层背景、电光蓝渐变主按钮、侧栏发光选中条、细描边与顶边高光卡片；新增深色箭头图标 |
| 系统主题跟随 | 固定在浅色，深色系统下对比度差 | `main.cpp` 安装 `SystemThemeWatcher`，监听 `ThemeChange` / `ApplicationPaletteChange`，实时刷新全局 QSS 与页面内联样式色值；支持 `KF_THEME=dark|light` 手动覆盖 |

## 2. 升级说明

- 数据库 schema **无迁移**（沿用 v29）；旧库、旧课程与已确认/归档数据照常读取。
- 已存在的旧版空白候选：在首页完成知识树构建 / 再次发现时自动尝试用已保存资料补齐正文；未抓取到资料的候选仍保留「缺正文」提示，不会被模板文案填充。
- AI 增强生成的微课（`model_generated`）正文与非占位简介不被自动回填覆盖。
- 无新增第三方依赖；系统主题跟随在 Windows / macOS 上由 Qt 颜色方案接口自动判定。

## 3. 验收证据摘要

- 本地全量门禁（Windows / Qt 6.9.1 / MSYS2 UCRT64 GCC / Ninja / Release）：`bash scripts/run_tests.sh` → **73/73 套件通过、0 warning**（Total 99.49s；报告 `build-release-e12r/test-results/`；中文仓库路径经 `subst K:` 映射后从 `/k` 执行）。
- 新增 3 个回归用例：`engineFillsVerifiableBodyForDiscoveredNodes`（每个联网知识点都有 ≥40 字可核对正文）、`defaultContentCombinesDescriptionContentAndEvidence`（默认课程总字数 ≥1200 且含简介/正文/证据）、`themeFollowsSystemColorScheme`（浅/深主题切换与 QSS 校验）。
- 离屏渲染浅色与深色首页截图，复核配色对比度与可读性。
- CI 与 GitHub Release：见 §4。

## 4. CI 与 GitHub Release

- 发布地址：https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.1.4（tag `v0.1.4` → 提交 `c9fd5aa`；附注标签经 GitHub API 创建，因本机到 github.com 的 git smart HTTP 代理持续 502）。
- 首轮 tag CI `51609164790`：`macos-15-intel (x64)`、`windows-latest (x64)` 均通过；`macos-latest (arm64)` 因 GitHub 托管 runner 容量排队取消（0 步执行），按 FIX-02 F-10 门禁跳过 Release 创建。
- 在 `v0.1.4` 上以 `workflow_dispatch` 勾选 `force_release_without_arm64=true` 触发发版 `51612201467`：**三平台车道 + release job 全部 success**，其中 arm64 本次实际完成编译与全量回归（14 步，非容量豁免）。
- Release 资产（3 个，齐全）：
  | 文件 | 大小（字节） |
  |---|---|
  | `KnowledgeFlow-0.1.4-macOS-arm64.dmg` | 29,710,543 |
  | `KnowledgeFlow-0.1.4-macOS-x64.dmg` | 29,880,396 |
  | `KnowledgeFlow-0.1.4-Windows-x64.zip` | 40,917,888 |

## 5. 本地打包产物（Windows x64 便携包，用于本机验收）

- 文件：`dist/KnowledgeFlow-0.1.4-Windows-x64.zip`
- 大小：36,730,164 字节；SHA-256：`d1817a604881d344a24993a3b0b2639be0ae2d128ac68d1fac125478240a2fcf`
- 内容：46 个文件（87 MB 解压后）—— `KnowledgeFlow.exe`、Qt 6.9.1 运行库（Core / Gui / Network / Sql / Widgets）、`platforms/qwindows.dll`、`sqldrivers/qsqlite.dll`（仅保留 SQLite 驱动），以及 `styles` / `imageformats` / `tls` / `networkinformation` / `generic` 插件与 MSYS2 UCRT64 运行库闭包；ldd 检查无缺失依赖，zip CRC 校验通过。
- 构建环境：Qt 6.9.1（`/c/msys64/ucrt64`）/ Ninja / Release；门禁命令 `cd /k && QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-release-e12r bash /k/scripts/run_tests.sh`。
- 启动冒烟：将 `PATH` 限制为「包目录 + `System32` + `Windows`」、`APPDATA` 指向临时目录后启动 `KnowledgeFlow.exe`，进程保持运行 8 秒（exit 124）；日志显示 `KnowledgeFlow starting` 与 `opened ... knowledgeflow.db (schemaVersion=29)`，无 Qt 平台插件错误。
- 使用：解压到可写目录 → 双击 `KnowledgeFlow.exe`；请保留同目录 DLL 与插件子目录，勿单独拷贝 exe。

## 6. 已知限制

- 真实在线服务与大规模公网资料未在本机验证；其他主题仍需要可读资料或本地导入。
- Windows / macOS 实机的高 DPI、字体渲染与人工操作体验建议最终人工复核。
- macOS 包未签名未公证，首次打开需右键 → 打开。
- 其余与 `docs/KNOWN_LIMITATIONS.md` 一致。

## 7. 主要修改文件

- 应用层：`src/Application/KnowledgeDiscoveryEngine.h/.cpp`、`ContentGenerationService.cpp`
- 表现层：`src/Presentation/Theme.h/.cpp`、`main.cpp`、`pages/HomePage.cpp`、`widgets/SectionCard.cpp`
- 资源：`resources/kf_resources.qrc`、`resources/icons/chevron-down-dark.png`、`resources/icons/chevron-up-dark.png`
- 测试：`src/tests/test_discovery_engine.cpp`、`test_e12d_content_generation.cpp`、`test_ui.cpp`
- 文档：`README.md`、`PROJECT_PLAN.md`、`docs/USER_GUIDE.md`、本文件
