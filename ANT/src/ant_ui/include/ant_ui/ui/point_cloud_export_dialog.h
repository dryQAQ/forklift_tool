/**
 * @file point_cloud_export_dialog.h
 * @brief 「导出图片」的参数/路径对话框（点云 → XY 障碍栅格 PNG）
 */
#ifndef ANT_UI_UI_POINT_CLOUD_EXPORT_DIALOG_H
#define ANT_UI_UI_POINT_CLOUD_EXPORT_DIALOG_H

#include <QString>

#include <cstddef>

#include "ant_ui/ui/ant_dialog.h"
#include "ant_ui/view/point_cloud_grid_export.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;

namespace ant_ui
{
namespace ui
{

class PointCloudExportDialog : public AntDialog
{
  Q_OBJECT

public:
  explicit PointCloudExportDialog(QWidget* parent = nullptr);
  ~PointCloudExportDialog() override = default;

  /** @brief 顶部摘要：数据来源、楼层、点数。 */
  void setPointCloudSummary(int floor, const QString& source, std::size_t points);
  /** @brief 预填输出路径（对话框内显示为系统原生分隔符）。 */
  void setDefaultOutputPath(const QString& path);

  /** @brief 规范化后的输出路径；未填返回空，缺扩展名时补 .png。 */
  QString outputPath() const;
  /** @brief 当前界面上的转换参数；maxCells=0（导出不限制像素数）。 */
  view::PointCloudGridOptions options() const;

private:
  void buildUi();
  void browseOutput();
  void updateGroundZEnabled();
  void updateMaxHeightEnabled();
  void confirmAndAccept();
  void setStatus(const QString& text, bool error);

  QLabel* summaryLabel_{nullptr};
  QLineEdit* pathEdit_{nullptr};
  QDoubleSpinBox* resolution_{nullptr};
  QComboBox* methodCombo_{nullptr};
  QDoubleSpinBox* groundZ_{nullptr};
  QDoubleSpinBox* groundThreshold_{nullptr};
  QDoubleSpinBox* groundGrid_{nullptr};
  QCheckBox* maxHeightCheck_{nullptr};
  QDoubleSpinBox* maxHeight_{nullptr};
  QDoubleSpinBox* padding_{nullptr};
  QLabel* statusLabel_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_POINT_CLOUD_EXPORT_DIALOG_H
