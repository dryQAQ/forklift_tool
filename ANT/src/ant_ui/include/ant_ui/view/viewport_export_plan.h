/**
 * @file viewport_export_plan.h
 * @brief 视野导出的目标像素尺寸与冻结导出规格（纯数学，可脱离窗口单测）
 *
 * 俯视正交导出按固定米制比例（1 m = 80 输出像素）记录画布范围，输出尺寸只由
 * 范围大小决定，不再随屏幕 DPR、4K 下限或点云图原生分辨率变化。透视视角没有
 * 统一 m/px，继续用旧的按屏幕投影尺寸计算。
 *
 * 这里不做像素上限，也不在尺寸无效时静默放大/缩成另一比例。
 */
#ifndef ANT_UI_VIEW_VIEWPORT_EXPORT_PLAN_H
#define ANT_UI_VIEW_VIEWPORT_EXPORT_PLAN_H

#include <QSize>
#include <QSizeF>
#include <QtGlobal>

#include "ant_ui/view/camera.h"
#include "ant_ui/view/ruler_ticks.h"

namespace ant_ui
{
namespace view
{

/** @brief 标准点云导出比例：1 m = 80 个输出像素（与标尺主刻度目标间距共用）。 */
constexpr double kPointCloudExportPixelsPerMeter = kRulerTargetMajorSpacingPx;

/**
 * @brief 一次点云导出冻结下来的全部渲染参数。
 *
 * 点击导出时捕获，文件对话框和渲染期间都不再读取实时相机/控件尺寸。标准比例
 * 路径的 camera 已经是目标相机（俯视、比例 80 px/m、视口等于输出像素尺寸），
 * logicalViewport == 输出像素尺寸且 pixelRatio == 1，因而不继承屏幕缩放或 DPI。
 * 透视回退路径保留捕获时的相机、控件逻辑视口与旧的输出/逻辑像素比。
 */
struct PointCloudExportSpec
{
  QSize outputSize;
  Camera camera;
  QSize logicalViewport;
  qreal pixelRatio{1.0};
  bool standardMeters{false};
  /** @brief 记录的标准导出范围（米）；透视回退时无效。 */
  QSizeF rangeMeters;
  /**
   * @brief 导出图是否绘制车体（PNG 图标、STL、箭头方块和中心红点）。
   *
   * 由 deployment.export_pointcloud_include_vehicle 在捕获规格时写入，默认
   * false：即使当前画布有车体位姿/车体图片，导出图也忽略车体。旧的
   * beginViewportSnapshot 兼容路径会显式设为 true，保持旧快照行为。
   */
  bool includeVehicle{false};
};

/** @brief 计算目标尺寸所需的当前视野与内容质量指标。 */
struct ViewportExportInput
{
  /** @brief 画布控件逻辑尺寸（像素）。 */
  QSize viewportSize;
  /** @brief 画布当前设备像素比；无效时按 1 处理。 */
  qreal devicePixelRatio{1.0};
  /** @brief 当前是否为正交俯视。 */
  bool orthographic{true};
  /** @brief 当前正交画布的逻辑 px/m；非正交或无效时为 0。 */
  double screenPixelsPerMeter{0.0};
  /** @brief 与当前视野相交的点云图最高原生 px/m；无点云图或非正交时为 0。 */
  double nativePointCloudPixelsPerMeter{0.0};
};

/** @brief 长边清晰度下限（像素）。 */
constexpr int kViewportExportMinimumLongEdge = 3840;
/** @brief 相对当前屏幕物理像素的清晰度倍数下限。 */
constexpr double kViewportExportPhysicalScale = 2.0;

/**
 * @brief 按当前相机投影导出时的目标像素尺寸（透视回退仍用此规则）。
 *
 * 所有方向使用同一个比例，保证输出与画布纵横比一致。输入尺寸无效、比例为
 * 非有限值或结果超出 QImage 的 int 尺寸范围时返回空 QSize。
 */
QSize viewportExportPixelSize(const ViewportExportInput& input);

/**
 * @brief 标准比例导出：把世界范围（米）换算为输出像素尺寸。
 *
 * 宽高都按 80 px/m 计算并四舍五入；输入无效、结果小于 1 px 或超出 int 范围时
 * 返回空 QSize。
 */
QSize pointCloudExportPixelSize(const QSizeF& visibleMeters);

/**
 * @brief 由当前视图相机构造标准比例导出相机。
 *
 * 保留源相机的中心和平面旋转，固定为俯视正交、80 px/m，视口等于输出像素尺寸。
 * 源相机不是正交俯视或参数无效时返回 false。
 */
bool standardPointCloudExportCamera(const Camera& sourceView, const QSize& outputSize,
                                    Camera* exportCamera);

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_VIEWPORT_EXPORT_PLAN_H
