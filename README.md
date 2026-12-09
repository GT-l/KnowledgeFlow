# KnowledgeFlow

**不依赖生成式 AI 的本地知识学习软件。** 输入学习主题，软件通过网络资料采集、传统 NLP、规则引擎和可解释算法整理知识体系，生成学习计划、学习内容与测试，并根据学习表现安排复习。核心判定全部由可追溯、可离线复现的算法完成——生成式模型仅作为**默认关闭**的可选增强，拔掉也能用。

- 技术栈：C++17 / Qt 6.9.3 / Qt Widgets / CMake / SQLite
- 当前版本：**v0.1.0**（发版时必须与 `CMakeLists.txt` 的 `project(KnowledgeFlow VERSION ...)` 同步修改）
- 下载：[Releases 最新版本](https://github.com/GT-l/KnowledgeFlow/releases/latest)
- 给 AI 开发者看的仓库说明：[`README_FIRST.md`](README_FIRST.md)（本项目开发流程与批次纪律）

---

## 1. 下载与安装

每次发版在 **[Releases](https://github.com/GT-l/KnowledgeFlow/releases/latest)** 同时产出以下资产：

| 平台 | 资产 | 系统要求 |
|---|---|---|
| macOS | `KnowledgeFlow-<版本>-macOS-arm64.dmg` | macOS 14.0+，Apple Silicon |
| Windows | `KnowledgeFlow-<版本>-Windows-x64.zip`（便携版，免安装） | Windows 10 x64（首次真机验证安排在阶段一 A13 批次） |

### 1.1 macOS

1. 打开 DMG，把 **KnowledgeFlow 拖入「应用程序」**，再从启动台打开。
2. **不要直接从 DMG 里运行**：从只读 DMG 直接运行会触发 Gatekeeper 的 App Translocation（路径随机化），系统可能反复询问文件访问权限。
3. 构建目前**未做 Apple 签名与公证**（ad-hoc 签名）。首次打开若提示「无法验证开发者」：**右键 → 打开** 即可。重新安装新构建后，macOS 可能再要求确认一次权限。

### 1.2 Windows

1. 解压 zip 到任意可写目录，运行其中的 `KnowledgeFlow.exe`。
2. 当前版本为便携 zip，**无需管理员权限**；正式安装器（Inno Setup）计划在 C10 发版批次提供。
3. 如杀毒软件拦截未签名 exe，请选择「保留」——本应用为开源本地软件，不联网上传任何数据。

---

## 2. 本版本包含什么（v0.1.0）

v0.1.0 是项目的第一个可运行发版。**如实说明**：当前为早期版本，核心学习闭环仍在按批次开发中（见 §5 路线图）。

**已实现：**

- 主窗口与左侧导航（DesignToken 统一视觉，窗口 960×600 起步）
- 学习主题管理：新建、编辑、暂停/恢复、归档、删除
  - 主题名称必填、去首尾空白、重名拒绝（精确匹配）
  - 删除为物理删除，删除前展示真实影响计数（资料数 / 知识点数）并二次确认，子数据由数据库外键级联清理，不产生孤儿记录
- 本地 SQLite 存储：版本化迁移（schema v1，13 张表）、外键约束、WAL 模式；重启后数据完整保留
- 运行日志（按天滚动，写入本机日志目录，用于问题排查）
- 每次发布前跑全部自动化测试（4 个测试套件 37 个用例），测试不过不打包

**未实现（后续批次，当前页面显示"开发中"占位）：**

资料采集（A05）→ 网页解析（A06）→ 知识点提取与知识树（A07/A08）→ 学习计划（A09）→ 每日学习（A10）→ 题库测试（A11）→ 错题统计（A12）。占位页不显示任何虚假数据。

---

## 3. 数据与隐私

- **全部数据只存本机**，无账号、无遥测、无任何后台上传：

  | 平台 | 数据目录 |
  |---|---|
  | macOS | `~/Library/Application Support/KnowledgeFlow/`（`data/knowledgeflow.db` + `log/`） |
  | Windows | `%APPDATA%\KnowledgeFlow\` |

- **默认不调用任何大语言模型**，也不联网（当前版本甚至没有网络功能）。将来接入的可选 LLM 增强同样默认关闭，且仅做表达增强、不参与知识判定；未配置或调用失败时自动回落纯算法路径。
- **备份**：直接复制上面的数据目录即可完成全量备份。数据库 schema 版本随版本升级自动迁移，请勿手动修改 `.db` 文件。正式的备份/恢复功能属批次 C07。

---

## 4. 已知限制（如实标注）

- v0.1.0 仅主题管理可用，学习闭环（采集 → 知识点 → 计划 → 学习 → 测试）尚未实现。
- Windows 包由 CI 产出，**尚未在真机上验证**；Windows 侧 UI 行为（DPI、文件对话框、退出清理）计划在 A13 批次人工验证。
- macOS 包未签名未公证（见 §1.1 的 Gatekeeper 处理方式）。
- 卸载：删除应用本体 + 删除 §3 数据目录即完全清除。

---

## 5. 路线图

按 `PROJECT_PLAN.md` 批次推进：

- **阶段一**（A05–A13）：网络资料采集、网页解析、中文/英文知识点提取（可追溯证据）、知识树、学习计划生成、每日学习、题库测试、错题统计、双平台集成验收。
- **阶段二**（B00–B12）：知识点去重聚类、知识关系与依赖图（DAG）、SM-2 复习引擎、掌握度模型、自适应计划、**学习状态识别与动态调量**（识别倦怠/学习吃力后自动调整每日任务量并给出知识点简化建议，算法文档见 [`docs/ALGO_ADAPTIVE_PACING_V1.md`](docs/ALGO_ADAPTIVE_PACING_V1.md)）。
- **阶段三**（C00–C10）：多主题、本地文件导入（PDF/TXT/Markdown/DOCX/EPUB）、考试组卷、学习报告导出、备份恢复、正式安装器与发布验收。

---

## 6. 从源码构建

依赖：CMake ≥ 3.21、Ninja、Qt 6.9.3（官方安装器）。

```bash
# macOS 开发构建（自动跑全部测试；R1 风险：必须显式 CMAKE_PREFIX_PATH，脚本已内置）
bash scripts/build.sh

# 发版打包（Release 构建 → 测试门禁 → macdeployqt → DMG）
bash scripts/package_mac.sh
```

- Qt 安装在非默认位置时：`QT_DIR=/path/to/Qt/6.9.3/macos bash scripts/build.sh`
- Windows：`cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=<Qt/msvc 目录>` 后 `cmake --build build --parallel`。
- 测试：`ctest --test-dir build --output-on-failure`。

---

## 7. 发版流程（维护者）

1. **改版本号两处并保持一致**（不一致会导致应用内更新检查失效——参考少花点儿的历史教训）：
   - `CMakeLists.txt` → `project(KnowledgeFlow VERSION x.y.z)`（DMG 文件名、Bundle 版本均由此单源生成）
   - 本 README → 顶部「当前版本」行与 §2 版本说明
2. 更新 §2「本版本包含什么」与 §4「已知限制」——**只写真实交付内容**。
3. 提交后打 tag：`git tag vX.Y.Z && git push origin main --tags`。**tag 必须与版本号一致**。
4. CI（`.github/workflows/ci.yml`）自动执行：双平台构建 → 全部测试 → 打包（macOS DMG / Windows zip）→ 创建 GitHub Release 附资产。
5. 发布后把 CI run id / Release 链接回写 `PROJECT_PLAN.md`（D5 机制）。
6. 发版前本地快速自检：`bash scripts/package_mac.sh`（测试门禁失败会直接终止打包）。
