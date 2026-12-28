/**
 * @file vehicle_icon_adjust_popup.h
 * @brief 车体 PNG 图标的旋转/前后左右调整弹出面板。
 *
 * 面板只发出步进请求并显示当前微调值；页面负责累计、应用和重置，不在这里
 * 修改地图或位姿。面板用 Qt::Popup 实现，点面板外或按 Esc 自动关闭，点击
 * 面板内按钮不会收起，便于连续微调。
 */
#ifndef ANT_UI_UI_VEHICLE_ICON_ADJUST_POPUP_H
#define ANT_UI_UI_VEHICLE_ICON_ADJUST_POPUP_H

#include <QFrame>

#include "ant_ui/view/vehicle_image.h"

class QKeyEvent;
class QLabel;
class QPushButton;

namespace ant_ui
{
namespace ui
{

class VehicleIconAdjustPopup final : public QFrame
{
  Q_OBJECT

public:
  explicit VehicleIconAdjustPopup(QWidget* parent = nullptr);

  /** @brief 更新读数与重置按钮状态。 */
  void setAdjust(const ant_ui::view::VehicleImageAdjust& adjust);

  /** @brief 显示在锚点控件正下方（空间不足时翻到上方），并限制在屏幕内。 */
  void showAnchoredTo(QWidget* anchor);

signals:
  /** @brief 请求增加旋转角（度，正 = 顺时针）。 */
  void rotateRequested(double deltaDegrees);
  /** @brief 请求增加车体坐标偏移（车头方向、车体左侧，米）。 */
  void moveRequested(double forwardMeters, double leftMeters);
  void resetRequested();

protected:
  void keyPressEvent(QKeyEvent* event) override;

private:
  void buildUi();
  static QPushButton* makeButton(const QString& text, const QString& objectName,
                                 QWidget* parent, const QString& tooltip);

  QLabel* rotationLabel_{nullptr};
  QLabel* positionLabel_{nullptr};
  QPushButton* resetButton_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_VEHICLE_ICON_ADJUST_POPUP_H
