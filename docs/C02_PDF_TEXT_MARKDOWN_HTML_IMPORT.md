# C02 PDF/TXT/Markdown/HTML 导入 · 交付说明

> 批次：C02（阶段三第三批）。门禁：本地 **29/29 套件、0 warning、445 项用例**（425 → 445，新增 `kf_import_formats` 20 项）；schema v16 → **v17**（`resource_segments` 补 `heading_level` / `section_path`）。
> 未验证：真实世界 PDF 的覆盖面（只用手工构造的最小 PDF 验证）、扫描件识别准确率、大文件性能、真机文件对话框。

## 1. 交付内容

| 层 | 文件 | 说明 |
|---|---|---|
| Domain | `Parsing.h` | `DocumentSegment` / `StoredSegment` 新增 `headingLevel`、`sectionPath`、`pageNo` |
| Domain | `Import.h` | 失败分类新增 `encrypted`、`no_text_layer` |
| Infrastructure | `DeflateDecoder.{h,cpp}` | 零依赖 zlib(DEFLATE) 解码（PDF `/FlateDecode` 必需） |
| Infrastructure | `PdfTextExtractor.{h,cpp}` | PDF 对象扫描、页树、内容流文本抽取、ToUnicode CMap、书签 |
| Infrastructure | `PdfDocumentParser.{h,cpp}` | 实现 `IDocumentParser`：段落不跨页、每段带页码、书签锚点成章节 |
| Infrastructure | `PlainTextParser` | v2：标题层级 + `sectionPath` + **补内容哈希** |
| Infrastructure | `HtmlContentParser` | v2：h1–h6 层级 + `sectionPath` |
| Infrastructure | `ResourceRepository` | 片段读写 `page_number` / `heading_level` / `section_path` |
| Infrastructure | `Database` | v17 迁移：两列 `ALTER TABLE` |
| Application | `ImportService` | PDF 分支（抽取 → 拼接正文 + 页跨度 → `PdfDocumentParser`），失败分类落库 |
| Infrastructure | `FileTypeDetector` | `isSupportedForImport` 放行 PDF |
| 测试 | `src/tests/test_import_formats.cpp` | `kf_import_formats` 20 项 |

## 2. 定位口径

1. **页码用已有列**：`resource_segments.page_number` 自 v1 就存在，但仓储一直写 `NULL`、从不读取——C02 起启用。没有页码概念的格式（TXT/Markdown/HTML）继续写 `NULL`，**不写 0 冒充第 0 页**。
2. **章节层级与路径是新列**（v17）：`heading_level`（0 = 无标题，1..6 = 层级）、`section_path`（`" > "` 连接的完整路径）。旧数据升级后为 0 / 空串——没有章节信息就是没有，不编造。
3. **章节层级不猜**：
   - Markdown：`#` 的个数；
   - HTML：h1–h6；
   - PDF：**只用 `/Outlines` 书签**，且必须能在正文中定位到标题文字；定位不到就丢弃该书签，不按字号、位置或换行猜章节。
4. **`heading` 语义保持不变**：HTML 只有标题段自带 `heading` 文本（既有来源展示与测试依赖这一点），正文段的章节上下文一律走 `headingLevel` / `sectionPath`。
5. **偏移回指入库正文**：段落 `startOffset/endOffset` 指向 `resources.content`（PDF 为抽取并按页拼接后的正文），页码单独存 `page_number`——「偏移 + 页码」可回指到具体页与位置。
6. **段落不跨页**：页边界强制切段，证据永远落在单页内。

## 3. PDF 支持范围与明确失败

零第三方依赖（A07 为此弃用 cppjieba），因此自研最小实现，边界刻意收窄：

**支持**

- 未加密、带文本层的 PDF；
- 内容流过滤器：`/FlateDecode`（zlib）与无过滤器；
- 字体映射：`/ToUnicode` CMap（`bfchar` / `bfrange`）、`/WinAnsiEncoding`（CP1252）、`/MacRomanEncoding`、纯 ASCII 的 `/StandardEncoding`；
- 文本算子：`Tj` / `TJ` / `'` / `"`，换行取自 `Td` / `TD` / `Tm` / `T*` / `ET`；
- 对象流（`/Type /ObjStm`）与无 xref 的文件（按对象扫描，不依赖 xref 表）；
- 书签（`/Outlines`）作为章节来源。

**明确失败（不猜、不返回空内容冒充成功）**

| 情况 | 分类 | 落库错误码 |
|---|---|---|
| 加密（trailer 含 `/Encrypt`） | `Encrypted` | `encrypted` |
| 抽不出任何文本（扫描件 / 纯图片） | `NoTextLayer` | `no_text_layer` |
| 不是 PDF / 结构损坏 / 找不到页 | `Malformed` | `parse_failed` |
| 不支持的过滤器（`/LZWDecode`、`/ASCII85Decode`、`/DCTDecode`…）或 `/DecodeParms` 预测器 | `UnsupportedFeature` | `unsupported_format` |
| 复合字体（`/Type0`）缺少 `/ToUnicode` | `UnsupportedFeature` | `unsupported_format` |
| 简单字体既无 `/ToUnicode`，`/Encoding` 又含 `/Differences` 或未知编码名 | `UnsupportedFeature` | `unsupported_format` |

**已知局限**（不掩盖）：

- 表单 XObject（`Do`）里的文字不递归抽取；
- 内联图片（`BI…ID…EI`）按二进制跳过；
- CMap 里映射不到的码位以 U+FFFD 占位并**计数**，导入完成时在任务里如实标注「有 N 个字符无法映射」，不假装完全干净；
- 不做 PDF 写入、不解密、不做 OCR。

## 4. 修掉一个 C01 遗留缺口

C01 的 `PlainTextParser` 没有设置 `contentHash`（只有 `HtmlContentParser` 设了），导致导入的 TXT/Markdown 在清洗后 `resources.content_hash` 被清空、**内容去重对导入资料失效**。C02 统一由解析器给出内容哈希（`plain-text-v2` / `pdf-text-v1`），并补了测试：清洗后哈希非空；相同内容不同路径必须如实标注重复。

## 5. 迁移与接口变化

- schema **v17**：`ALTER TABLE resource_segments ADD COLUMN heading_level / section_path`（带默认值，旧数据不报错）。
  `test_database` 的两条降级-升级路径同步 `DROP COLUMN` 并断言升级后三列都在；20 处 `schemaVersion` 断言升到 17。
- `ImportError` 新增 `Encrypted` / `NoTextLayer`（带字符串词表，可落库可回读）。
- `FileTypeDetector::isSupportedForImport` 放行 PDF；DOCX / EPUB 仍然明确拒绝（C03）。
- C01 用例口径同步：`disguisedPdfFailsWithUnsupportedFormat` 原先断言「伪装 PDF 报不支持格式」，PDF 支持后改为断言「按文件头识别为 PDF 且绝不按 .txt 当文本导入」（内容只有文件头 → 结构损坏失败）；「不支持格式」的验收改由 DOCX/EPUB 承担。

## 6. 测试（`kf_import_formats` 20 项）

章节：Markdown 层级与 `sectionPath`（含同级新标题弹出旧栈）、无标题文本不编造章节、HTML h1–h6 与正文段继承上下文、段落偏移可切回原文。
Deflate：与 `qCompress` 往返一致、手工构造的空 stored 块、垃圾输入被拒、解压上限生效（`OutOfCapacity`）。
PDF 抽取：未压缩内容流、Flate 压缩内容流、多页页码 1..3、ToUnicode CMap 映射、加密被拒、无文本层被拒、损坏被拒、不支持的过滤器被拒、无 ToUnicode 的复合字体被拒。
导入链路：PDF 导入后片段带页码 + 书签章节（落库可回读）、伪装成 `.txt` 的 PDF 走 PDF 路径、导入文本清洗后内容哈希非空且相同内容标重复。

## 7. 已知缺口与取舍

1. **PDF 覆盖面未经真实数据验证**：测试用手工构造的最小 PDF（含压缩流、CMap、书签、对象流未覆盖全部形态）。真实 PDF 的失败率与原因分布未知，需在 C09/C10 用真实文档集补测。
2. **没有导入界面**：仍是服务层 + 落库，UI 留后续 UI 批次。
3. **不支持加密 PDF、扫描件（无 OCR）、DOCX/EPUB**（C03）。
4. **不支持非 UTF-8 文本编码**（C01 已声明，GBK 等需 ICU/iconv，归 C03 依赖评估）。
5. **表单 XObject 文字不抽取**：部分排版把正文放在 XObject 里，这类 PDF 会被判为「无文本层」而明确失败——宁可失败也不产出残缺正文。
