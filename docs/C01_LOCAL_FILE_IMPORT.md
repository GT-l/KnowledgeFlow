# C01 本地文件导入框架 · 交付说明

> 批次：C01（阶段三第二批）。门禁：本地 **28/28 套件、0 warning、425 项用例**（412 → 425，新增 `kf_import` 13 项）；schema v15 → **v16**（`import_jobs`）。
> 未验证：真实用户文档规模与编码分布、真机文件对话框、大文件（接近 20 MB 上限）的耗时与内存。

## 1. 交付内容

| 层 | 文件 | 说明 |
|---|---|---|
| Domain | `src/Domain/Import.h` | `ImportState` 状态机、`ImportFileType` 类型、`ImportError` 失败原因分类、`ImportJob` 实体（全部带字符串词表，可落库可回读） |
| Infrastructure | `FileTypeDetector.{h,cpp}` | 文件类型识别：**魔数优先于扩展名**；无 BOM 且含 NUL 判为二进制 |
| Infrastructure | `PlainTextParser.{h,cpp}` | 纯文本 / Markdown 解析器，实现 A06 的 `IDocumentParser`（按空行切段、`#` 作 heading、偏移回指原文） |
| Infrastructure | `ImportRepository.{h,cpp}` | `import_jobs` 读写（insert / find / listBySubject / update / countBySubject） |
| Application | `ImportService.{h,cpp}` | 入队 / 执行 / 取消 / 重试 / 查询；解码、识别、落库、复用 A06 清洗 |
| Database | `Database.{h,cpp}` | v16 迁移：`import_jobs` + `idx_import_subject` + `idx_import_state` |
| 测试 | `src/tests/test_import.cpp` | `kf_import` 13 项 |

## 2. 状态机

```
            run()                     成功
  queued ─────────→ running ─────────────────→ completed（终态）
    │  │                │
    │  │ cancel()       │ 失败（原因落库）
    │  └──────────────┐ └──────────────→ failed
    │                 ↓                      │
    │              cancelled ←────────────────┘
    │                 │                      │
    └───── retry() ───┴──────────────────────┘   （回到 queued，attempts 不清零）
```

边界（均有测试）：

- **只有 `queued` 可以执行**；对 completed / failed / cancelled 调 `run` 一律 `InvalidArgument`。
- **只有 `queued` / `running` 可以取消**；`completed` 是终态，不可取消也不可重试。
- **只有 `failed` / `cancelled` 可以重试**；重试清空错误码/错误信息/产物 id 与重复标记，但**保留 `attempts` 计数**（重试次数是排查线索，不能被重试本身抹掉）。
- 每次 `run` 都会把 `attempts + 1` 并先落 `running`，因此「中途崩溃」的任务在库里可见，不会停在 queued 假装没跑过。

## 3. 类型识别：魔数优先

顺序固定为 **魔数 → 二进制判定 → 扩展名**：

1. `%PDF-` → PDF；`PK\x03\x04` → ZIP 容器（DOCX / EPUB 按扩展名区分，两者当前都不支持）；`<!doctype html` / `<html` → HTML。
2. 无 UTF-16 BOM 且含 NUL 字节 → **二进制**，直接拒绝。
3. 以上都不命中才按扩展名（txt/text、md/markdown、html/htm、pdf、docx、epub）。

理由：把 PDF 改名成 `.txt` 后按文本导入，会把二进制垃圾灌进知识库，而且失败发生在更晚、更难排查的环节。识别结果里 `extensionMismatch` 与 `reason` 都带人话解释，失败信息会写明「扩展名与文件头不一致，按文件头处理」。

**C01 当时可直接导入的类型只有 TXT / Markdown / HTML**；PDF / DOCX / EPUB 一律明确报「不支持的格式」并落库，绝不悄悄当文本导。

> **C02 起 PDF 已支持**（未加密 + 有文本层，零依赖抽取），见 `docs/C02_PDF_TEXT_MARKDOWN_HTML_IMPORT.md`；DOCX / EPUB 仍归 C03。

## 4. 失败原因分类（必须落库）

`import_jobs.error_code` + `error_message` 记录每一次失败，界面才能告诉用户「到底为什么没导进来」：

| 分类 | 触发条件 | 映射的 AppError |
|---|---|---|
| `file_not_found` | 入队后文件被删/移走 | NotFound |
| `permission_denied` | 无读取权限 / 打不开 | PermissionDenied |
| `too_large` | 超过单文件 **20 MB** 上限（入队与执行各查一次） | OutOfCapacity |
| `unsupported_format` | 类型不支持（含伪装扩展名、二进制内容） | ParseError |
| `encoding_unsupported` | 非 UTF-8 且无 BOM | ParseError |
| `parse_failed` | 空文件 / 解码后正文为空 / 解析器报错 | ParseError |
| `duplicate` | 路径或内容重复（**任务仍算 completed**，但明确标注） | AlreadyExists（仅落库分类用） |
| `cancelled` | 用户取消 | UserCancelled |
| `database_error` | 落库失败 | DatabaseError |

**编码不猜**：只接受 UTF-8（含 BOM）与带 BOM 的 UTF-16LE/BE，其余一律 `encoding_unsupported`。GBK / GB18030 等常见中文编码当前**不支持**——这是刻意的取舍：猜错编码会静默产出乱码知识，比明确失败更糟。补齐需要引入 ICU 或 iconv，属于 C03 依赖评估范围。

## 5. 与既有管线的复用关系

导入**不另写一套解析/清洗管线**：

1. `ResourceRepository::save` 落原始资料（`url = file://<绝对路径>`，`sourceName = 本地文件`，`status = raw`）；
2. 按类型选解析器（HTML → `HtmlContentParser`，其余 → `PlainTextParser`），交给 **A06 的 `ParseResourcesUseCase::parseOne`** 做清洗与分段落库；
3. 因此产物与网络采集的资料**完全同构**——A07 候选提取、A08 知识树、B 系列全部算法无需任何适配即可消费（`kf_import` 最后一个用例用 `BuildKnowledgeCandidatesUseCase` 实测验证了这条链路）。

**重复导入不伪装成新导入**：路径重复（`AlreadyExists`）时任务标 `completed` + `duplicate=1` + `error_code=duplicate`，并回指已有资料 id；清洗阶段发现内容重复同样标 `duplicate`。用户看到的是「重复，未重复落库」，而不是多出一条一模一样的资料。

## 6. 权限与隔离

- 入队与执行都过 `guard::requireWritableSubject`（C00 的 `SubjectGuard`）：**归档主题不能导入**，读路径不受影响。
- 任务按 `subject_id` 过滤，列表查询天然按主题隔离；`import_jobs.subject_id` 级联删除，删主题即清空导入记录。
- `resource_id` 用 `ON DELETE SET NULL`：资料被删后任务记录仍在，状态如实保留（历史不因产物消失而消失）。

## 7. 测试（`kf_import` 13 项）

识别：按扩展名识别 txt/md/html；魔数优先于扩展名；伪装成 `.txt` 的 PDF 报 `unsupported_format` 且带「按文件头识别」的解释；无 BOM 含 NUL 的内容被判二进制拒绝。
入队与状态机：主题不存在/归档/路径为空/文件不存在/超上限分别报错且**不落任务**；queued→running→completed 流转与 `attempts` 计数；非 queued 执行被拒。
取消与重试：queued 可取消、completed 不可取消、failed/cancelled 可重试且重试后 `attempts` 不清零、completed 不可重试。
失败与诚实性：失败原因落库可回读（分类 + 人话信息）；非 UTF-8 无 BOM 明确报编码不支持；重复导入标 `duplicate` 且不新增资料；导入产物可被 A07 候选提取消费。

## 8. 已知缺口与取舍

1. **没有界面**：C01 只交付框架（服务层 + 落库 + 测试），导入入口、任务列表与失败原因展示的 UI 留到 C02 与 C09。
2. **不支持非 UTF-8 编码**（GBK 等），见 §4；不做编码猜测。
3. **PDF / DOCX / EPUB 明确不支持**（C02 / C03），不是遗漏。
4. **章节、页码/段落定位与来源追溯尚未做**：当前段落偏移只回指「解码后的正文」，页码、章节层级、PDF 页定位属于 C02。
5. **单文件 20 MB 上限**：超限在读入内存前就拒绝（入队查 `QFileInfo::size()`，执行再查一次防文件被替换）；不做分块流式导入。
6. **未做导入效果评估**：没有真实用户文档集，解析质量只有规则级保证，不报准确率。
