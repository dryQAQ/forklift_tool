/**
 * @file ruler_ticks.h
 * @brief 地图标尺刻度计算（与绘制无关，可单测）
 *
 * 刻度取标尺所在画布边缘的世界坐标：上标尺沿画布顶边取世界 X，
 * 左标尺沿画布左边取世界 Y。俯视正交（含 Alt+左键平面旋转）用闭式反解，
 * 透视用边缘采样 + 二分；某一轴沿标尺几乎不变时退化为米制比例尺，
 * 保证任何视图状态下标尺都有刻度，而不是"旋转/透视后永久空白"。
 */
#ifndef ANT_UI_VIEW_RULER_TICKS_H
#define ANT_UI_VIEW_RULER_TICKS_H

#include <QString>
#include <QVector>
#include <QtCore/qnamespace.h>

namespace ant_ui
{
namespace view
{

class Camera;

/**
 * @brief 主刻度目标间距（逻辑像素）。
 *
 * 标尺按这个目标从 1/2/5 × 10^n 米中选择主步长；点云标准导出也使用同一
 * 数值，把 1 m 固定为 80 个输出像素，保证“1 m 刻度”只有一套比例。
 */
constexpr double kRulerTargetMajorSpacingPx = 80.0;

/** @brief 一条标尺刻度：世界值、控件内的像素位置、是否主刻度。 */
struct RulerTick
{
  /** 刻度对应的世界坐标（沿标尺所在画布边缘取值）；比例尺模式下为距标尺起点的米数。 */
  double world{0.0};
  int pixel{0};
  bool major{false};
  /** 主刻度显示的数字；次刻度为空。 */
  QString label;
};

/** @brief 标尺刻度生成结果。 */
struct RulerTicks
{
  QVector<RulerTick> ticks;
  /** true 表示视图无法给出线性坐标，退化为等间距米制比例尺（主刻度标签形如 "10 m"）。 */
  bool scaleBar{false};
  /** 非空表示相机/视图参数无效、无法生成任何刻度；绘制端应显示该提示而不是空白。 */
  QString hint;
};

/** @brief 把原始步长归一到 1/2/5 × 10^n（例如 0.9→1、2.1→5）。 */
double niceRulerStep(double rawStep);

/** @brief 按主步长选择小数位，生成刻度标签；零值固定显示 "0"。 */
QString formatRulerTick(double world, double majorStep);

/**
 * @brief 世界坐标 → 标尺像素（沿标尺所在画布边缘映射）。
 *
 * 上标尺取画布顶边（屏幕 y=0）的世界 X，左标尺取画布左边（屏幕 x=0）的世界 Y。
 * 俯视正交用闭式反解（支持平面旋转），透视用二分；结果按画布与标尺长度比例换算。
 *
 * @param camera        当前相机。
 * @param orientation   水平（上标尺）或垂直（左标尺）。
 * @param lengthPixels  标尺长度（逻辑像素）。
 * @param world         目标世界坐标（水平为 X，垂直为 Y）。
 * @param pixel         输出像素位置，范围 [0, lengthPixels-1]。
 * @return 该世界值不在标尺边缘可见范围内（或相机退化）时返回 false。
 */
bool rulerPixelForWorld(const Camera& camera, Qt::Orientation orientation, int lengthPixels,
                        double world, int* pixel);

/**
 * @brief 计算标尺刻度。
 *
 * 俯视正交（含平面旋转）按闭式计算；透视按边缘投影计算。刻度数值在标尺所在
 * 边缘上精确，离边缘越远偏差越大（角标会显示旋转角，提示这不是轴对齐视图）。
 * 某一轴沿标尺几乎不变时退化为比例尺；相机无效时返回 hint 而不是空结果。
 *
 * @param camera        当前相机（任意模式）。
 * @param orientation   水平（上标尺）或垂直（左标尺）。
 * @param lengthPixels  标尺长度（逻辑像素），应与地图画布同长。
 */
RulerTicks buildRulerTicks(const Camera& camera, Qt::Orientation orientation,
                           int lengthPixels);

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_RULER_TICKS_H
