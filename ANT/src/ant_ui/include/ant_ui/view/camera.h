/**
 * @file camera.h
 * @brief 地图视图相机：正交俯视（编辑）+ 透视观察
 *
 * 世界坐标全程用 double 计算，只在交给 GPU 前转 float。
 * 这里不出现任何 GL 类型，因此可以在无显示环境里单元测试。
 *
 * 坐标约定（与工具一致）：
 *   - 世界坐标 = 地图坐标系，单位米，Z 向上（ROS REP-103）
 *   - 正交俯视：相机在高处朝 -Z，up = +Y（可绕 Z 轴做屏幕平面旋转）
 *   - 屏幕坐标：逻辑像素，原点左上，Y 向下
 *
 * 平面旋转（Alt+左键拖动）只影响正交俯视：世界里的点绕**视图中心**转到屏幕，
 * 拾取/框选/文字投影都走同一套换算，因此旋转后点击仍落在正确的站点上。
 */
#ifndef ANT_UI_VIEW_CAMERA_H
#define ANT_UI_VIEW_CAMERA_H

#include <QMatrix4x4>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVector3D>

namespace ant_ui
{
namespace view
{

enum class ViewMode
{
  TopDownOrtho,
  Perspective,
};

/** @brief 射线：世界坐标系下的起点与单位方向。 */
struct Ray
{
  QVector3D origin;
  QVector3D direction;
};

class Camera
{
public:
  Camera() = default;

  // ---- 视角 ----
  ViewMode mode() const { return mode_; }
  void setMode(ViewMode mode);
  QString viewTypeString() const;
  bool setViewTypeString(const QString& type);

  // ---- 视口 ----
  /** @param logicalSize 控件逻辑像素尺寸（不是物理像素）。 */
  void setViewport(const QSizeF& logicalSize);
  QSizeF viewport() const { return viewport_; }

  // ---- 正交参数 ----
  QPointF center() const { return center_; }
  void setCenter(double x, double y);
  /** 缩放：每米对应的逻辑像素数。 */
  double scale() const { return scale_; }
  void setScale(double pixelsPerMeter);
  void zoomBy(double factor);
  void panByPixels(double dx, double dy);

  // ---- 平面旋转（仅正交俯视）----
  /** @brief 画布绕视图中心的平面旋转角，逆时针为正，范围 [0, 360)。 */
  double planeRotationDegrees() const { return planeRotationDeg_; }
  /** @brief 是否处于平面旋转状态（标尺等轴对齐叠加层据此隐藏）。 */
  bool hasPlaneRotation() const;
  /** @brief 设置平面旋转角（度），内部归一化到 [0, 360)。 */
  void setPlaneRotation(double degrees);
  /** @brief 追加平面旋转（度），正值为逆时针。 */
  void rotateInPlaneBy(double deltaDegrees);

  // ---- 透视参数 ----
  double perspectiveDistance() const { return distance_; }
  void setPerspectiveDistance(double meters);
  double yawDegrees() const { return yawDeg_; }
  double pitchDegrees() const { return pitchDeg_; }
  void rotateBy(double deltaYaw, double deltaPitch);
  void setRotation(double yawDeg, double pitchDeg);

  // ---- 矩阵与投影 ----
  QMatrix4x4 viewMatrix() const;
  QMatrix4x4 projectionMatrix() const;
  QMatrix4x4 viewProjection() const;

  /** @brief 屏幕（逻辑像素）→ 世界 z=0 平面。 */
  QPointF screenToWorld(const QPointF& logicalPos) const;
  /** @brief 世界点 → 屏幕（逻辑像素）。 */
  QPointF worldToScreen(const QPointF& world) const;
  /** @brief 屏幕矩形 → 世界 z=0 平面上的四角多边形。 */
  QPolygonF screenRectToWorld(const QPointF& from, const QPointF& to) const;

  /** @brief 从屏幕位置出发的拾取射线。 */
  Ray rayFromScreen(const QPointF& logicalPos) const;

  /** @brief 当前可见的世界矩形。 */
  QRectF visibleWorldRect() const;

  /** @brief 让给定世界矩形铺满视口（带 margin 比例）。 */
  void focusOnRegion(const QRectF& worldRect, double marginRatio = 0.1);

  /** @brief 屏幕像素 → NDC。 */
  QVector3D screenToNdc(const QPointF& logicalPos, float ndcZ = 0.0f) const;

private:
  QVector3D eyePosition() const;
  /** @brief 由 NDC 反算世界射线。 */
  Ray rayFromNdc(const QVector3D& ndc) const;

  ViewMode mode_{ViewMode::TopDownOrtho};
  QSizeF viewport_{800.0, 600.0};
  QPointF center_{0.0, 0.0};
  double scale_{8.0};          // px per meter
  double distance_{80.0};      // 透视相机到目标的距离（米）
  double yawDeg_{0.0};
  double pitchDeg_{60.0};
  /** @brief 正交俯视的屏幕平面旋转角（度，逆时针为正）；透视视角不使用。 */
  double planeRotationDeg_{0.0};
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_CAMERA_H
