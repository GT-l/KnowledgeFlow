#pragma once

#include <QWidget>

namespace kf
{
namespace presentation
{

/**
 * @brief 未实现页面的显式占位（A03）。
 * 规范要求：可以显示明确的"开发中"占位，但不得伪装完成、不得出现假数据/假按钮。
 */
class PlaceholderPage : public QWidget
{
    Q_OBJECT

public:
    PlaceholderPage(const QString &title, const QString &batchInfo, QWidget *parent = nullptr);
};

} // namespace presentation
} // namespace kf
