# 发布 v0.0.6（用户体验补丁）

> 批次：E11 之后的 UX 修复补丁（不新增功能面，不改变 schema）。
> 触发：用户反馈 v0.0.5「难用、得不到想要的东西、选项选不中、页面复杂找不到重点和用法、界面简陋、还保留启动窗」。
> 版本：**0.0.5 → 0.0.6**（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag `v0.0.6` 一致）。

## 1. 本版修复

1. **Windows 启动不再弹黑色控制台**（用户说的「启动窗」）
   - `CMakeLists.txt`：`add_executable(knowledgeflow WIN32 MACOSX_BUNDLE ...)`，Windows 使用 GUI 子系统；本地用 `objdump -p` 核对 `Subsystem 00000002 (Windows GUI)`。
   - 日志仍写 `AppPaths::logDir()`，不依赖控制台输出。

2. **首页给出明确的三步引导**
   - `HomePage` 顶部常驻「从这里开始 · 3 步拿到你要的知识」卡片：① 创建主题（已有可跳过）→ ② 打开网络采集，输入主题并分析 → ③ 到知识体系确认候选、到今日任务学习。
   - 新增「打开「网络采集」开始发现 →」按钮，MainWindow 直接导航到采集页，不再让用户自己找入口。
   - 保留原有「我的学习主题」列表与数据错误态（读不到数据仍如实显示原因 + 重试）。

3. **网络采集页重排，知识发现置顶**
   - 知识发现区从页面底部移到最顶部；旧 E04/E08/E10 采集工具放在下方「旧版资料采集工具（可选）」标题之后。
   - 一进页面的长段技术说明压缩成一句「推荐流程」，长说明放进「详细说明 ▾」折叠按钮。
   - 发现区顶部直接写出三步流程提示；「① 分析主题与关键词」「③ 开始发现」按钮用主色强调。

4. **选项勾选区域加大、交互更明确**
   - 来源列表由 `LeftToRight + 64px` 高度改为 `Adjust` 网格（`210×36` 每项、最小 80px / 最大 116px），整行可点；每个 item 显式设置 `ItemIsEnabled | ItemIsSelectable | ItemIsUserCheckable`。
   - 关键词项同样显式设置可勾选/可编辑/可启用标志；样式表统一 18px 勾选框与选中态底色。
   - 主题服务可用但还没有任何学习主题时，点「开始发现」会**用根主题自动创建学习主题并选中**，不再卡在「请先选择学习主题」；自动创建失败仍如实报错。

5. **界面样式统一**
   - `Theme::apply()` 补齐 QGroupBox（卡片边框 + 标题主色）、QComboBox/QSpinBox、列表项与勾选框、滚动条、工具提示、按钮按下态等样式；首页快速上手卡片使用独立 objectName 便于测试与后续调整。

## 2. 验证

- 本地全量门禁（`QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-e11d bash scripts/run_tests.sh`，在 ASCII 路径 `/k/KnowledgeFlow` 下执行）：**53/53 套件通过、0 warning、752 项用例**。`warnings.txt` 0 字节。
- 修复过程中发现并修正一处由引导文案引起的既有测试冲突：`test_subjects::homeShowsRealSubjects` 用「还没有学习主题」判断空状态，快速上手文案改词后 12/12 通过。
- 截图核对（离屏平台，仅看布局）：首页出现三步卡片与入口按钮；采集页首屏即知识发现区、来源勾选框成排可见。
- schema 无变更（仍 v22），本地门禁未新增套件/用例，测试口径保持 53 套件 752 项。

## 3. 升级说明

- 数据库 schema 不变，旧数据目录直接沿用（仍自动迁移到 v22）。
- Windows 便携包解压后用 `KnowledgeFlow.exe` 启动，**不会再多出一个黑色控制台窗口**；macOS DMG 行为不变。
- 本版只改 UI/交互与打包子系统，不改变发现算法、来源边界、LLM 默认关闭等既有口径。

## 4. CI 与 GitHub Release

- commit：`503eaad`（tag `v0.0.6` 指向 `503eaad`）
- tag：`v0.0.6`
- tag run：`49941807761`（2026-12-17T00:29:41Z ~ 00:40:02Z）三车道 + release job 全部 **success**（macOS arm64 00:29:45Z ~ 00:37:11Z；Windows x64 00:29:44Z ~ 00:38:19Z；macOS Intel x64 00:29:44Z ~ 00:39:39Z；release 00:39:45Z ~ 00:40:01Z）
- main run：`49940003768`（head `503eaad`，2026-12-17T00:18:13Z ~ 00:28:14Z）三车道 success、release skipped（macOS arm64 00:18:17Z ~ 00:25:39Z；macOS Intel x64 00:18:17Z ~ 00:26:24Z；Windows x64 00:18:16Z ~ 00:28:13Z）
- [Release v0.0.6](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.6)（2026-12-17T00:39:59Z 发布）资产：

| 资产 | 字节数 |
| --- | ---: |
| `KnowledgeFlow-0.0.6-macOS-arm64.dmg` | 29,025,478 |
| `KnowledgeFlow-0.0.6-macOS-x64.dmg` | 28,977,119 |
| `KnowledgeFlow-0.0.6-Windows-x64.zip` | 40,324,906 |

## 5. 已知限制

- 真实网络发现仍受来源可用性与网络环境影响；无 Key 时优先使用免 Key 来源，任何来源不可达会给出原因，不伪造结果。
- 「自动创建学习主题」创建的是普通主题，名称/关键词都取根主题；用户之后可在「学习主题」页编辑。
- macOS 安装包仍未签名 / 未公证（首次打开需右键 → 打开）；Windows 便携包未做真机人工验收。
- 本版没有改变「候选需要人工确认」的口径，也不会把离线模板建议冒充真实网页发现结果。
