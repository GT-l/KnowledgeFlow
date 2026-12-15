#pragma once

#include "Domain/AppError.h"
#include "Domain/Report.h"

namespace kf
{
namespace infra
{

/**
 * @brief C06 学习报告导出器（CSV + PDF）。
 *
 * 口径：
 *  - CSV 带 UTF-8 BOM（Excel 打开中文不乱码），字段含逗号/引号/换行按 RFC 4180 转义；
 *  - PDF 用 QtGui 的 QPdfWriter + QPainter 渲染（零第三方依赖，中文字体走系统）；
 *  - 导出数字直接来自 StudyReport（其来自 B10 真实聚合），不在导出层重算；
 *  - 空数据仍生成文件（写明区间与「无记录」），不写空文件冒充成功；
 *  - 样本不足的正确率在 CSV 写「样本不足」而非 0%，PDF 同样标注。
 */
class ReportExporter
{
public:
    static domain::AppError exportCsv(const domain::StudyReport &report,
                                      const QString &filePath,
                                      domain::ExportResult *out);
    static domain::AppError exportPdf(const domain::StudyReport &report,
                                      const QString &filePath,
                                      domain::ExportResult *out);

    /// CSV 单元格转义（公开以便单测特殊字符）。
    static QString escapeCsv(const QString &value);
};

} // namespace infra
} // namespace kf
