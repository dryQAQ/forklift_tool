/**
 * @file line_geometry.h
 * @brief 把线段展开成四边形（两个三角形），用于真正抗锯齿的线渲染
 *
 * 为什么不用 GL_LINES：OpenGL 3.3 Core 里 `glLineWidth > 1` 属于弃用/受限特性，
 * 多数驱动把宽线按**无抗锯齿**方式光栅化（即使开了 MSAA），结果就是台阶。
 * 展开成三角形后：
 *   - MSAA 对三角形边缘完全有效；
 *   - 线宽不再受 `GL_ALIASED_LINE_WIDTH_RANGE` 限制（通常只到 1~10 px）；
 *   - 粗细按世界单位给出，与相机的正交/透视投影自然一致。
 *
 * 纯几何、不依赖 GL，因此可以直接单测。
 */
#ifndef ANT_UI_VIEW_LINE_GEOMETRY_H
#define ANT_UI_VIEW_LINE_GEOMETRY_H

#include <algorithm>
#include <cmath>

#include <QVector>

#include "ant_ui/view/marker_types.h"

namespace ant_ui
{
namespace view
{

/**
 * @brief 一段线的四边形展开参数。
 *
 * - `minWorldWidth`：像素下限换算过来的世界宽度，保证缩小到全景时线仍可见；
 * - `extendCap`    ：拐角处沿切线外扩半个线宽，避免相邻段之间出现缺口。
 */
struct LineExpandOptions
{
  float minWorldWidth{0.0f};
  bool extendCap{true};
};

namespace detail
{

/** @brief 生成一段（或一个点对）线的两个三角形，共 6 个顶点。 */
inline void appendSegmentQuad(const QVector3D& a, const QVector3D& b, float halfWidth,
                              bool extendCap, const Rgba& colorA, const Rgba& colorB,
                              QVector<TriangleVertex>* out)
{
  // 只在 XY 平面内做法向：地图编辑永远是俯视/斜视，竖直方向的法向没有意义。
  const float dx = b.x() - a.x();
  const float dy = b.y() - a.y();
  const float length = std::sqrt(dx * dx + dy * dy);
  if (out == nullptr || length < 1e-6f || halfWidth <= 0.0f)
  {
    return;
  }
  const float ux = dx / length;
  const float uy = dy / length;
  const QVector3D normal(-uy * halfWidth, ux * halfWidth, 0.0f);

  QVector3D start = a;
  QVector3D end = b;
  if (extendCap)
  {
    // 外扩半个线宽：折线拐角处两条边互相覆盖，不会露出细缝。
    const QVector3D tangent(ux * halfWidth, uy * halfWidth, 0.0f);
    start -= tangent;
    end += tangent;
  }

  const QVector3D s0 = start + normal;
  const QVector3D s1 = start - normal;
  const QVector3D e0 = end + normal;
  const QVector3D e1 = end - normal;

  const auto push = [out](const QVector3D& position, const Rgba& color) {
    TriangleVertex vertex;
    vertex.position = position;
    vertex.color = color;
    out->append(vertex);
  };

  push(s0, colorA);
  push(s1, colorA);
  push(e1, colorB);

  push(s0, colorA);
  push(e1, colorB);
  push(e0, colorB);
}

}  // namespace detail

/**
 * @brief 把「两两成段」的线展开成三角形。
 *
 * @param vertices      顶点序列（长度必须是 2 的倍数）
 * @param options       展开参数（像素下限、是否外扩）
 * @param out           追加到这个三角形列表
 */
inline void appendLineListQuads(const QVector<LineVertex>& vertices,
                               const LineExpandOptions& options,
                               QVector<TriangleVertex>* out)
{
  for (int i = 0; i + 1 < vertices.size(); i += 2)
  {
    const LineVertex& first = vertices.at(i);
    const LineVertex& second = vertices.at(i + 1);
    const float width = std::max(options.minWorldWidth,
                                 std::max(first.width, second.width));
    detail::appendSegmentQuad(first.position, second.position, width * 0.5f,
                              options.extendCap, first.color, second.color, out);
  }
}

/**
 * @brief 把折线（LineStrip）展开成三角形。
 *
 * 每两相邻顶点生成一段四边形；`extendCap` 打开时相邻段在拐角处重叠半个线宽。
 */
inline void appendLineStripQuads(const LineStrip& strip, const LineExpandOptions& options,
                                QVector<TriangleVertex>* out)
{
  for (int i = 0; i + 1 < strip.vertices.size(); ++i)
  {
    const LineVertex& first = strip.vertices.at(i);
    const LineVertex& second = strip.vertices.at(i + 1);
    const float width = std::max(options.minWorldWidth,
                                 std::max(first.width, second.width));
    detail::appendSegmentQuad(first.position, second.position, width * 0.5f,
                              options.extendCap, first.color, second.color, out);
  }
}

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_LINE_GEOMETRY_H
