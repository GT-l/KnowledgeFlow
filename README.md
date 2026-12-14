# KnowledgeFlow

**不依赖生成式 AI 的本地知识学习软件。** 输入学习主题，软件通过网络资料采集、传统 NLP、规则引擎与可解释算法整理知识体系，生成学习计划、学习内容与测试，并按表现安排复习。核心判定全部可追溯、可离线复现——生成式模型仅作为**默认关闭**的可选增强，拔掉也能用。

C++17 / Qt 6 · Qt Widgets · CMake · SQLite ｜ 已发布 **v0.3.0**（阶段一完整闭环）｜ 当前 `main` 推进到阶段二 **B10**

- 测试与门禁：[`docs/TEST_AUTOMATION.md`](docs/TEST_AUTOMATION.md)（24 套件 / 369 项用例）｜ 批次与验收记录：[`PROJECT_PLAN.md`](PROJECT_PLAN.md)
- 给 AI 开发者的仓库说明：[`README_FIRST.md`](README_FIRST.md)

---

## 现在能做什么

| 阶段 | 能力 | 状态 |
|---|---|---|
| 一（A01–A13） | 主题管理、资料采集/解析、候选知识点、知识树、计划、每日学习、题库测试、错题统计、双平台集成 | ✅ 已发布 v0.3.0 |
| 二（B00–B10） | 评估基线、去重与相似度、自动分类、关系抽取、依赖图与 DAG、难度与估时、SM-2 复习、掌握度、自适应计划 V2、组卷测试、学习分析可视化与真实页面接入 | ✅ 已实现（未发版） |
| 二（B11–B12） | 阶段二集成验收、学习状态识别与动态调量 | ⬜ 未开始 |
| 三（C00–C10） | 多主题、文件导入、个性化路径、高级考试、报告导出、备份恢复、同步设计、发布验收 | ⬜ 未开始 |

用户可直接操作的界面：学习主题、知识体系（候选确认/知识树/来源）、知识依赖图、
学习计划（生成/重排/取消）、今日任务（开始/完成/放弃）、组卷测试（四种取池 + 作答判分）、
错题本、我的学习、学习统计（热力图 / 正确率趋势 / 薄弱项 / 复习统计）。仅「设置」仍是显式占位页。

阶段二每一项都有算法文档与**能力边界**说明（`docs/B0*.md`）：哪些事刻意不做、缺什么金标准——不把启发式算法写成「已验证准确率」。

## 安装

在 [Releases](https://github.com/GT-l/KnowledgeFlow/releases/latest) 下载：

- **macOS（Apple Silicon）**：打开 DMG → 拖入「应用程序」→ 从启动台运行。**不要直接从 DMG 运行**（会触发路径随机化）。未签名/未公证，首次打开请**右键 → 打开**。
- **Windows x64**：解压 zip 到可写目录，运行 `KnowledgeFlow.exe`。便携版免安装、无需管理员权限；正式安装器计划在 C10 提供。

## 数据与隐私

- **全部数据只存本机**，无账号、无遥测、无上传：
  - macOS `~/Library/Application Support/KnowledgeFlow/`
  - Windows `%APPDATA%\KnowledgeFlow\`
- 备份 = 复制上述目录；数据库随版本自动迁移，请勿手改 `.db`。
- **默认不调用任何大模型**。采集只访问 Wikipedia/Wikimedia 公开 API（合规 User-Agent，不绕过登录/付费墙）。可选 LLM 增强默认关闭、只做表达润色，不参与知识判定。

## 已知限制

- 采集与解析仍是**库级管线**，尚未接入「一键采集」界面；知识点页面只展示已落库的真实数据。
- 学习统计的趋势是**每日答题正确率**，不是掌握度历史（B07 只保存当前快照）；一天少于 3 次答题不出点、不插值，缺口会在页面上写明。热力图按 UTC 日期聚合，跨时区可能有 ±1 天偏移。
- 规则式解析与自研分词在冷门领域边界不准；算法输出一律标记为**候选**，用户确认后才转为已确认。基线 F1=0.2703 见 B00 文档。
- 阶段二算法均**未做金标准评估**：分类/关系/依赖顺序/估时/掌握度/组卷质量缺人工标注或真实结果对照，文档中已逐项声明。
- 组卷只保证「规则按说明执行 + 缺口如实报告」，**不做试卷效度/区分度评估**；难度取自题目自身字段，不是实测难度。
- Windows 包由 CI 产出但**尚未真机验证**（DPI、文件对话框、退出清理仍需人工验收）；macOS 包未签名未公证。
- 卸载：删除应用本体 + 上述数据目录即完全清除。

## 从源码构建

依赖 CMake ≥ 3.21、Ninja、Qt 6.9.x。

```bash
bash scripts/build.sh          # 开发构建（自动跑测试）
bash scripts/run_tests.sh      # 完整门禁：配置 → 构建 → 0 warning → CTest → 报告
bash scripts/package_mac.sh    # 发版打包（Release → 门禁 → DMG）
```

Qt 不在默认位置时：`QT_DIR=/path/to/Qt/6.9.3/macos bash scripts/build.sh`。
Windows：`cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=<Qt/msvc>` 后 `cmake --build build --parallel`。

**门禁硬规则**：0 编译告警、全量套件通过；CI 在 Windows x64 / macOS Intel / macOS arm64 三车道复验，不过不打包、不发版。

## 发版流程

1. 同步改版本号：`CMakeLists.txt` 的 `project(... VERSION ...)` 与本 README 顶部。
2. 更新「现在能做什么」与「已知限制」——只写真实交付。
3. `git tag vX.Y.Z && git push origin main --tags`；CI 三车道 + 打包 + 创建 Release 资产。
4. 回写 CI run / Release 链接到 `PROJECT_PLAN.md`。
