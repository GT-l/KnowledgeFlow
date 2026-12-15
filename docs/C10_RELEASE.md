# C10 最终发布验收 · v1.0.0

> 注（2026-12-15 D77）：v1.0.0 及此前全部 Release/tag 已按用户要求删除，版本号重置并从 **v0.0.1** 重新开始（见 `docs/E03_RELEASE_V0_0_1.md`）。本文仅保留当时验收历史。

> 批次：C10（阶段三收官）。无新增能力，完成版本、文档、打包与发布检查。
> 门禁：本地 **36/36 套件、0 warning、530 项用例**（无变更）；本地 macOS DMG 打包成功。

## 1. 版本

- `CMakeLists.txt`：`project(KnowledgeFlow VERSION 1.0.0)`（bundle version 同步）。
- README 顶部：已发布 v1.0.0。
- tag：`v1.0.0`（与版本号一致，CI release job 按 `refs/tags/v*` 触发）。

## 2. 发布检查清单

| 项 | 状态 | 证据 |
|---|---|---|
| 版本号一致（CMake / README / tag） | ✅ | CMake `VERSION 1.0.0`，tag `v1.0.0` |
| 本地全量门禁（构建 + 0 warning + 全套件） | ✅ | 36/36 套件、0 warning、530 项用例，`build-c09/test-results` |
| Release 构建 + 门禁 | ✅ | `scripts/package_mac.sh` 内 Release 构建 + ctest 全过 |
| macOS DMG 打包 | ✅ | `dist/KnowledgeFlow-1.0.0-macOS-arm64.dmg`（28 MB，含 macdeployqt 依赖） |
| Windows CI 门禁 | ✅ | 重打 tag 后 CI 三车道（Windows x64 / macOS Intel x64 / macOS arm64）全 success |
| CI 打包产物（DMG + Windows zip） | ✅ | Release `v1.0.0` 资产：macOS arm64/x64 DMG + Windows x64 zip |
| GitHub Release 自动创建 | ✅ | [v1.0.0 Release](https://github.com/GT-l/KnowledgeFlow/releases/tag/v1.0.0)（2026-12-15 03:28 UTC 发布，arm64 已验证） |
| 用户文档 | ✅ | `docs/USER_GUIDE.md`（安装/闭环/能力/隐私/FAQ） |
| 数据目录与迁移说明 | ✅ | README「数据与隐私」+ USER_GUIDE |
| 备份说明 | ✅ | USER_GUIDE + `docs/C07_BACKUP_RESTORE.md` |
| 已知限制如实登记 | ✅ | README「已知限制」逐批列出 |

> 全部检查项已通过。Release 资产：macOS arm64 DMG / macOS x64 DMG / Windows x64 zip + build.log / ctest.log / ctest.xml / summary.md。

## 3. 阶段三交付总览（C00–C10）

| 批次 | 能力 | 验收 |
|---|---|---|
| C00 | 多主题与数据隔离 | ✅ 三车道 |
| C01 | 本地文件导入框架 | ✅ 三车道 |
| C02 | PDF/TXT/MD/HTML 导入 | ✅ 三车道 |
| C03 | DOCX/EPUB 导入 | ✅ 三车道 |
| C04 | 个性化学习路径 | ✅ 三车道 |
| C05 | 限时考试与成绩分析 | ✅ 三车道 |
| C06 | 学习报告与导出 | ✅ 三车道（C10 tag run 统一验收） |
| C07 | 备份与恢复 | ✅ 三车道（C10 tag run 统一验收） |
| C08 | 同步扩展设计（仅设计） | ✅ 三车道（C10 tag run 统一验收） |
| C09 | 体验与性能 | ✅ 三车道（C10 tag run 统一验收） |
| C10 | 最终发布验收 | ✅ v1.0.0 Release 已发布 |

## 4. 已知限制（收官状态，非缺陷）

1. **无导入/报告/备考等阶段二三能力的图形界面**：C01–C09 按各批提示词以服务层 + 文档交付，界面入口留待专门的后续 UI 批次；主界面当前只覆盖阶段一 + 知识依赖图 + 组卷 + 统计等。
2. **同步只有协议设计**：没有服务端、不跨设备同步，是否实现需用户单独确认（C08）。
3. **算法输出均为候选/建议**：阶段二各算法未做金标准评估，文档逐项声明能力边界，不报准确率。
4. **导入格式覆盖面**：TXT/MD/HTML/PDF/DOCX/EPUB 用最小构造样例验证，真实文档集效果待后续样本补测；GBK 等非 UTF-8 文本明确不支持。
5. **macOS 包未签名未公证**（首次打开右键 → 打开）；Windows 包由 CI 产出但真机 UI 验收（DPI/文件对话框/退出清理）仍需人工。
6. **备份明文不加密**，整库快照，sidecar 需与 db 配套保存。

## 5. 首次 tag run 的 release 失败与修复（2026-12-15）

第一次打 tag 后，CI run `49452530052` 的**三车道全 success**（Windows x64 / macOS Intel x64 / macOS arm64），但 `release` job 的 "Create GitHub Release" 步骤失败。通过 check-run annotations 定位根因：

```
Validation Failed: {"resource":"ReleaseAsset","code":"custom","field":"size",
"message":"size must be greater than or equal to 1"}
```

`softprops/action-gh-release` 的 `files: dist/*` 把 `test-results-*` 里的 **0 字节文件**（如空 `warnings.txt`）也当发布资产上传，GitHub 拒绝。

**修复**：在 `Download artifacts` 后加 `Clean non-release files from dist` 步骤——删除 `dist/test-results-*` 目录与所有 0 字节文件，只留真正的安装包。随后重新提交、重新打 `v1.0.0` tag 触发干净的 release run。

> 教训：ReleaseAsset 不接受 0 字节文件；`files: dist/*` 这种宽 glob 必须与「发布前清理」配套，不能假设下载下来的全是有效资产。

## 6. 发版后动作

1. 重新打 tag 后 CI run 三车道 + release 结果回填本文件与 `PROJECT_PLAN.md`。
2. GitHub Release 链接回填 README。
3. 工作区记忆更新（阶段三收官 + v1.0.0 发版）。
