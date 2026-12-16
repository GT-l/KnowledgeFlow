# 发布 v0.0.4（E08 关键词细化 + E10 知识点展开）

> 批次：E08 关键词细化 + E10 知识点展开 合并发版（阶段五「体验收口」）。
> 触发：用户 2026-12-16 指令「把 E08 合并发新版本 v0.0.4」；随后报告「只搜索了关键词，得到一些该关键词的解释，不包含该关键词下的所有知识点，也没办法形成知识体系」并选择「维基条目结构展开 + 暂缓 v0.0.4 合并修复」——本版同时包含 E08 与 E10。
> 版本：**0.0.3 → 0.0.4**（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag `v0.0.4` 一致）。

## 1. 本版变更（v0.0.3 → v0.0.4）

**新增 E10 知识点展开 + E08 关键词细化，无 schema 变更**（仍 v19，可直接沿用旧数据目录）：

- **E10「展开知识点」（解决只得到词条解释、凑不成知识体系）**：
  - 「网络采集」页新增 **「展开知识点」** 按钮：调维基 `action=parse&prop=sections|links` 取该关键词命中的**条目为根**，列出**章节大纲 + 内链相关条目**作为候选知识点清单（章节默认勾选、相关条目默认不勾选，子章节缩进显示层级）。
  - 勾选后点 **「抓取所选知识点」**：抓取根条目 + 所选相关条目 → 清洗解析 → 生成**父子结构的候选知识点树**（根条目 → 章节 / 相关条目，`parent_id` 真实写入），证据回指条目同名标题段与该章节正文 / 相关条目页面；不再只用扁平词频术语。
  - 只读维基公开结构、不落库；不接 LLM；页面不存在 / 非 JSON / 500 如实报错并给「直接粘贴网址」兜底；候选仍需到「知识体系」页人工确认；归档主题只读被拒。
  - 详细口径、测试与限制见 `docs/E10_KNOWLEDGE_EXPANSION.md`。
- **E08「细化关键词」（解决搜索到的内容和关键词关系不大）**：
  - 输入简单关键词 → 点「细化关键词」→ 维基 opensearch 取回更详细的候选词（含描述）→ 勾选后点「用所选词搜索」，勾选词以空格拼接、回填关键词框后走原正式搜索链路。
  - 不接 LLM；只建议、不落库；原「搜索」按钮保留，可直接用原词搜索。
  - 详见 `docs/E08_KEYWORD_REFINEMENT.md`。
- **包含 v0.0.3（E06 补丁）与 v0.0.2（E04 网络采集页）全部内容**：采集后切「知识体系」自动定位到采集主题并显示候选、搜索不可达兜底提示、16 个导航页等。
- **回归测试**：新增 E08 7 项 + E10 7 项（`kf_acquisition_service` 9 → 16、`kf_acquisition_ui` 13 → 20），总用例 602 → **616**；两批核心修复均经变异测试验证。本地门禁 **43/43 套件、0 warning、616 项用例**。

## 2. 本地门禁与打包

- 本地门禁：`QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-v004 bash scripts/run_tests.sh` → **43/43 套件通过、0 warning**（`warnings.txt` 0 字节，2026-12-16）。
- 本地 DMG：**未在本机产出**——当前开发机为 Windows / MinGW 环境，缺少 macOS 专有的 `hdiutil` / `macdeployqt`，`scripts/package_mac.sh` 无法在此运行。按诚实口径不虚报本地产物；安装包以 §4 的 CI 三车道产物为准。
- bundle 版本：`CMakeLists.txt` 已设为 `0.0.4`，CI 打包脚本读取该值命名产物（`KnowledgeFlow-0.0.4-*`）。

## 3. 升级说明与数据兼容

- 数据库 schema 仍为 v19，旧版数据目录可直接沿用，无需迁移。
- 候选知识点仍为候选、不会自动成为正式知识点；展开生成的是「根条目 → 章节 / 相关条目」结构候选，普通搜索抓取仍生成术语候选。
- 若展开 / 细化 / 搜索因维基百科不可达失败，请改用页面下方「直接粘贴网页地址」抓取任意可访问的 http/https 页面。

## 4. CI 与 GitHub Release

- 提交：commit `3d3dc14`（`feat(E10)+release(E09): 知识点展开（维基条目结构→候选知识点树）+ 合并发布 v0.0.4（含 E08）`）+ tag `v0.0.4`；main 已同步至 `3d3dc14`。
- tag `v0.0.4` 触发 CI run [`49698415976`](https://github.com/GT-l/KnowledgeFlow/actions/runs/49698415976)（event `push`，2026-12-16T02:05:30Z ~ 02:15:16Z）：三车道 + release job **全 success**——
  - `macos-latest (arm64)`：Full regression gate → Package macOS (DMG) → Upload artifacts success（含 `Verify arm64 lane outcome` success）；
  - `macos-15-intel (x64)`：Full regression gate → Package macOS (DMG) → Upload artifacts success；
  - `windows-latest (x64)`：Full regression gate → Package Windows (portable zip) → Upload artifacts success；
  - `release`：Check build lane results → Download artifacts → Clean non-release files from dist → Create GitHub Release 全 success。
- main 分支 run [`49698752289`](https://github.com/GT-l/KnowledgeFlow/actions/runs/49698752289)（2026-12-16T02:07:47Z ~ 02:15:57Z）：三车道 success、release skipped（非 tag）。
- [Release v0.0.4](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.4) 于 2026-12-16T02:15:13Z 创建，资产仅 3 个安装包：

| 资产 | 字节数 |
| --- | ---: |
| `KnowledgeFlow-0.0.4-macOS-arm64.dmg` | 28,496,972 |
| `KnowledgeFlow-0.0.4-macOS-x64.dmg` | 28,564,615 |
| `KnowledgeFlow-0.0.4-Windows-x64.zip` | 40,023,579 |

## 5. 下载与验证

- macOS：打开 `KnowledgeFlow-0.0.4-macOS-{arm64,x64}.dmg` → 拖入「应用程序」→ 从启动台运行（不要从 DMG 直接运行）。未签名 / 未公证，首次打开请**右键 → 打开**。
- Windows x64：解压 `KnowledgeFlow-0.0.4-Windows-x64.zip` 到可写目录 → 运行 `KnowledgeFlow.exe`（便携版；保留同目录 `platforms/`、`sqldrivers/` 等插件目录）。
- 验证 E10 知识点展开：左侧「网络采集」→ 选主题 → 输入简单关键词（如「互斥锁」）→ 点「展开知识点」→ 出现可勾选知识点列表（章节默认勾选 + 相关条目）→ 点「抓取所选知识点」→ 状态显示候选知识点树新建数量 → 切到「知识体系」页，应看到根条目下挂章节 / 相关条目候选节点。
- 验证 E08 关键词细化：输入简单关键词（如「锁」）→ 点「细化关键词」→ 出现候选词列表 → 勾选 → 点「用所选词搜索」→ 关键词框回填拼接词、结果列表刷新；原「搜索」仍可直接搜索。
- 验证 E06 修复：抓取任意可访问网页 → 不手动刷新直接切「知识体系」页，应定位到该主题并显示「候选」节点。

## 6. 已知限制

见 `docs/KNOWN_LIMITATIONS.md` §4（联网采集）与 §5（平台与发行）、`docs/E08_KEYWORD_REFINEMENT.md` §4、`docs/E10_KNOWLEDGE_EXPANSION.md` §4。本版仍开放：知识点展开只展开一层（根 → 章节 / 相关条目，未把相关条目页面的章节再挂子节点）；章节是维基条目大纲级而非完整课程大纲；候选词与结构质量取决于维基百科来源；维基百科在部分网络环境不可达（本机实测 TLS 握手失败）时细化 / 展开如实报错、改用直接粘贴网址；展开 / 细化 / 搜索主线程同步无进度/取消；同步服务端待单独决策；导入 / 采集 / 备份主线程执行；Windows 真机 UI 待人工验收；macOS 未签名未公证。
