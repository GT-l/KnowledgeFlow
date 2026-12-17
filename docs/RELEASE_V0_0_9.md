# v0.0.9 发版说明（界面缺陷修复补丁）

发布日期：2026-12-17。本版基于对 v0.0.8 最新代码的完整代码审查，修复 1 处布局硬缺陷与 2 处样式不一致；不涉及业务逻辑、数据库 schema 与接口变更。

## 1. 修复内容

| 问题 | 根因 | 修复 | 证据 |
|---|---|---|---|
| 小窗口下侧栏底部导航不可达 | `MainWindow::makeSidebar` 用纯 `QVBoxLayout` 承载 16 导航项 + 6 分组标题 + 品牌区，窗口 `setMinimumSize(960,600)`；内容最小高度约 828px > 600px，底部「设置」项被裁剪且无法点击 | 用无边框 `QScrollArea`（objectName `sidebarScroll`）包裹侧栏，垂直滚动按需、水平关闭、widgetResizable=true；正常尺寸下与原来完全一致 | offscreen 实渲染：修复前侧栏高 544px、第 16 项 bottom=560 被裁剪；修复后滚动到底「设置」完全可见、命中测试可点击（RESULT=PASS） |
| 主按钮按下态对比度不足 | 7 个主按钮 id 无专用 `:pressed`，套用通用浅色 `#CDD8FA` 背景配白字 | 补 `:pressed` 态为深主色 `#25399E` | Theme.cpp QSS 三态一致性核对 |
| 3 个主按钮禁用态显灰不一致 | `:disabled` 规则只列 4 个按钮，漏 `discStartButton`/`discAnalyzeButton`/`planGenerateButton` | 三态规则统一覆盖全部 7 个主按钮 id | Theme.cpp QSS 三态一致性核对 |

## 2. 变更文件
- `src/Presentation/MainWindow.cpp`：侧栏接入 QScrollArea（+14 行）。
- `src/Presentation/Theme.cpp`：补 pressed/disabled 规则（+8/-1 行）。
- `CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md`：版本号 v0.0.8 → v0.0.9 与下载链接、修复说明。

## 3. 验证
- 本地全量门禁（`BUILD_DIR=build-review`）：**0 warning、54/54 套件、757 项用例**；修复前后各跑一次均通过。
- 真实 `MainWindow` offscreen 命中测试：960×600 下 16 个导航项全部可达，`RESULT=PASS`。
- 审查明细见 `docs/CODE_REVIEW_2026-12-17.md`。

## 4. CI 与 GitHub Release（回填）
- 提交：`5850231`（fix(UX)，API 推送等价提交）。
- tag：`v0.0.9` → `5850231`（附注 tag）。
- main run：`50068525902`（2026-12-17T13:51:53Z，head `5850231`，branch main）三构建车道 success、release skipped。
- tag run：`50068544871`（2026-12-17T13:51Z ~ 14:09Z，总 17m28s）三车道 + release job 全 success。
- Release v0.0.9（2026-12-17T14:09:25Z 发布）仅 3 个安装包：
  - `KnowledgeFlow-0.0.9-macOS-arm64.dmg` — 29057269 字节
  - `KnowledgeFlow-0.0.9-macOS-x64.dmg` — 29121709 字节
  - `KnowledgeFlow-0.0.9-Windows-x64.zip` — 40357298 字节
- 产物验证：Release 说明标注 macOS x64 / Windows x64 / arm64 均已通过编译 + 0 warning + 全量回归门禁。
- 备注：arm64 runner 出现容量排队提示（D30 已知风险，不阻断）；三车道最终均 success。

## 5. 已知限制
- macOS 安装包未签名 / 未公证（首次打开需右键 → 打开）；Windows 便携包未做真机人工验收。
- 侧栏滚动在 offscreen 环境验证可达性，真机滚动条样式/手感请人工复核。
