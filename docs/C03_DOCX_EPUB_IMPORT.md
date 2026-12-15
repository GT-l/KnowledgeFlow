# C03 DOCX/EPUB 扩展格式导入 · 交付说明

> 批次：C03（阶段三第四批）。依赖 C01 导入框架 + C02 ZIP/定位基础设施。
> 门禁：本地 **30/30 套件、0 warning、464 项用例**（445 → 464，新增 `kf_import_docs` 19 项）。
> 未验证：真实世界 DOCX/EPUB 的覆盖面（测试用自造最小容器）、加密文档的真实形态、大文件性能、真机文件对话框。

## 1. 依赖评估结论（批次前置要求）

C03 提示词要求「评估依赖许可证和平台兼容性后接入」。结论：**不引入第三方依赖**，用 Qt Core 自带能力 + 项目自研代码。

| 候选依赖 | 许可证 | 平台兼容性 | 结论 |
|---|---|---|---|
| `QXmlStreamReader`（Qt Core） | Qt（LGPLv3/商业） | 三平台原生 | ✅ 采用，已在项目 Qt6::Core 依赖内 |
| `zlib`（解压 ZIP 条目） | zlib License | 需打包原生库，Windows/macOS 工具链不一 | ❌ 不引入；复用 C02 自研 `DeflateDecoder`（新增 `inflateRaw`） |
| ICU / iconv（GBK 等中文编码） | ICU License / 系统库 | Windows 无系统 iconv，ICU 体积大 | ❌ 不引入；DOCX/EPUB 的 XML 规范强制 UTF-8/UTF-16，天然可用，GBK 文档明确失败 |
| libzip / minizip | BSD/ zlib | 需打包 | ❌ 不引入；自研 `ZipArchive` 只实现「读条目」子集 |

理由与项目一贯原则一致（A07 弃 cppjieba、C02 自研 PDF 抽取）：核心链路零第三方依赖、可离线复现。代价是覆盖面有限（§6 已知缺口如实登记）。

## 2. 交付内容

| 层 | 文件 | 说明 |
|---|---|---|
| Infrastructure | `DeflateDecoder.{h,cpp}` | v2：抽出 `inflateCore`，新增 `inflateRaw`（RFC1951 裸流，ZIP 条目用）；`inflateZlib` 语义不变 |
| Infrastructure | `ZipArchive.{h,cpp}` | ZIP 容器读取：EOCD + 中央目录 → 按名读条目；stored / raw deflate；加密、ZIP64、不支持压缩、损坏一律明确失败 |
| Infrastructure | `DocxTextExtractor.{h,cpp}` | DOCX：`word/document.xml`（OOXML），段落/标题（w:pStyle + outlineLvl）/表格文字/图片计数 |
| Infrastructure | `EpubTextExtractor.{h,cpp}` | EPUB：container.xml → OPF → spine 顺序 → 逐 XHTML；h1–h6 章节锚点、图片计数 |
| Infrastructure | `MarkupDocumentParser.{h,cpp}` | 实现 `IDocumentParser`：按锚点切段、生成 headingLevel/sectionPath、偏移回指入库正文 |
| Application | `ImportService` | 新增 DOCX/EPUB 分支 + 失败分类映射 + 抽取局限标注 |
| Infrastructure | `FileTypeDetector` | `isSupportedForImport` 放行 DOCX/EPUB |
| 测试 | `src/tests/test_import_docs.cpp` | `kf_import_docs` 19 项 |

**无 schema 变更**：章节层级复用 v17 的 `heading_level` / `section_path`，页码列保持 NULL（DOCX/EPUB 无页码概念，不写 0 冒充）。

## 3. 类型识别与格式判定

识别顺序仍是 C01 的 **魔数 → 二进制 → 扩展名**。DOCX 与 EPUB 魔数相同（都是 `PK\x03\x04` 的 ZIP 容器），因此靠扩展名区分（`.docx` / `.epub`）。伪装扩展名不会被当成另一种格式成功导入：

- 把 EPUB 改名 `.docx` → 按 DOCX 解析，找不到 `word/document.xml` → 明确失败；
- 把 DOCX 改名 `.txt` → 文件头识别为 ZIP → 归为 DOCX（`FileTypeDetector` 的默认 ZIP 归属），解析成功后在任务里标注「扩展名与文件头不一致，按文件头处理」。

## 4. DOCX 抽取口径

- 段落取 `w:p` 内所有 `w:t` 文本，按阅读顺序拼接；**表格单元格内的 `w:p` 同样抽取**（表格文字不丢）。
- 标题层级只来自 `w:pStyle`（`Heading1`–`Heading6` / `标题 1`–`6`）或 `w:outlineLvl`（0 基 → 1–6），且锚点偏移指向该段在拼接正文中的位置；不按字号/加粗猜章节。
- 图片（`w:drawing` / `w:pict`）不做 OCR，计数并在导入任务 `errorMessage` 如实标注「跳过 N 张图片」。
- 表格结构（行列）不保留，只保留文字，任务里标注「含 N 个表格，结构未保留」。
- 明确失败：加密 / 损坏 / 缺 `word/document.xml` / 主文档无文本（扫描件或空文档）。

## 5. EPUB 抽取口径

- 解析链：`META-INF/container.xml`（取 `rootfile full-path`）→ OPF 的 `manifest`(id→href) + `spine`(itemref 顺序) → 按 spine 顺序逐 XHTML 抽取。**阅读顺序严格按 spine，不按 ZIP 条目顺序**。
- `h1`–`h6` 作为章节锚点，层级即标题级别；锚点偏移在追加段落时直接计算（不做事后字符串反查，避免重复标题定位错误）。
- 图片（`<img>` / `<svg>`）不做 OCR，计数标注。
- spine 指向的文档缺失时跳过该章，不伪造内容；全部无文本则明确失败。
- 明确失败：加密 / 损坏 / 缺 container.xml / OPF 无 spine / 所有文档无文本。

## 6. 失败分类映射（落库 `import_jobs.error_code`）

| ZIP 层失败 | `ImportError` | 错误码 |
|---|---|---|
| 条目加密（general purpose flag 加密位） | `Encrypted` | `encrypted` |
| 不支持的压缩方法（非 stored/deflate） | `UnsupportedFormat` | `unsupported_format` |
| 不是 ZIP / 损坏 / ZIP64 / 缺关键条目 / 无文本 | `ParseFailed` | `parse_failed` |

与 C01/C02 的既有分类词表兼容，UI 无需新增分支即可展示。

## 7. 测试（`kf_import_docs` 19 项）

ZIP 层：stored / deflate 条目读取、文件列表、加密拒绝、缺条目、垃圾输入拒绝、raw DEFLATE 往返与上限。
DOCX：Heading 层级与锚点偏移、`outlineLvl` 回退、表格文字 + 图片计数、缺 document.xml 失败、空文档失败。
EPUB：spine 顺序与章节锚点、图片计数、缺 container.xml 失败、无 spine 失败。
导入链路：DOCX/EPUB 落库后 `heading_level`/`section_path` 可回读且内容哈希非空、伪装扩展名按文件头识别并标注、加密 DOCX 失败分类落库。

## 8. 已知缺口与取舍

1. **覆盖面未经真实文档验证**：测试用自造最小 DOCX/EPUB（含 deflate 条目），真实文档的复杂形态（嵌套样式、分节、DRM、EPUB3 导航文档、多字节路径）失败率未知，留 C09/C10 用真实样本补测。
2. **不做 OCR**：DOCX/EPUB 内嵌图片文字不抽取，计数如实标注。
3. **不解析主文档流之外的内容**：页眉页脚、脚注、批注、文本框不在 `w:document.xml` 主段落流中，不抽取。
4. **表格结构不保留**：单元格文字已抽取，行列结构丢弃。
5. **EPUB DRM / 加密内容明确失败**：不绕过任何版权保护。
6. **没有导入界面**：仍是服务层 + 落库，UI 留 C09。
7. **非 UTF-8 编码文本导入仍不支持**（GBK 等），但 DOCX/EPUB 的 XML 规范强制 UTF-8/UTF-16，不受影响；纯文本导入的 GBK 支持依赖评估结论见 §1（不引入 ICU/iconv）。
