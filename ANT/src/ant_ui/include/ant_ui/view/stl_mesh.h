/**
 * @file stl_mesh.h
 * @brief 车体 STL 模型：解析、包围盒、世界变换（不含 GL，可单测）
 *
 * 只做工具实际需要的事：
 *   - 读二进制 STL（80 字节头 + uint32 面数 + 每面 50 字节）与 ASCII STL；
 *   - 面数超上限时**明确报错**而不是悄悄丢掉一半（宁可提示，也不要画错的模型）；
 *   - 法向为 0 的面按顶点重算（生产 STL 里很常见）；
 *   - 给出车体显示变换：STL 单位 ×0.001 → 米，把车体锚点对齐到 base_link，
 *     再叠加「调整模型位置」的 offset / rpy / scale / baseLinkScale。
 *   - 锚点优先取叉臂接地轮组的中点（见 StlMesh::baseLinkAnchor）；识别不到轮组时
 *     兼容回退到模型包围盒中心，底面仍贴 z=0。
 *
 * 除锚点外，变换顺序与工具 `rviz_embed_widget.cpp` 的 ModelPosition 一致：
 *   world = pose(x,y,z) · Rz(yaw) · T(offset) · Rrpy · S(scale·0.001·baseLink)
 *           · T(-anchor.x, -anchor.y, -minZ)
 */
#ifndef ANT_UI_VIEW_STL_MESH_H
#define ANT_UI_VIEW_STL_MESH_H

#include <QMatrix4x4>
#include <QString>
#include <QVector3D>

#include <vector>

#include "ant_ui/view/vehicle_model.h"

namespace ant_ui
{
namespace view
{

/** @brief 解析结果：顶点为 `pos(3) + normal(3)` 交错，索引为顺序三角形。 */
struct StlMesh
{
  std::vector<float> vertices;   // 6 floats per vertex
  std::vector<unsigned int> indices;
  int triangleCount{0};
  QVector3D minCorner;
  QVector3D maxCorner;
  /**
   * @brief 模型坐标系中的 base_link 锚点（原始 STL 单位，通常为毫米）。
   *
   * `loadStlFile()` 会识别模型里独立、接地且尺寸接近球/短轮的部件（如
   * `叉车01.STL` 的两根叉臂下方的四只承重轮）；至少识别到两个时取这些轮
   * 中心（包围盒中点）的平均作为锚点。识别不到轮组时 hasBaseLinkAnchor=false，
   * 变换回退使用包围盒中心，兼容叉车模型之外的普通网格。
   */
  QVector3D baseLinkAnchor;
  bool hasBaseLinkAnchor{false};

  bool isEmpty() const { return indices.empty(); }
  int vertexCount() const { return static_cast<int>(vertices.size() / 6); }
  QVector3D center() const { return (minCorner + maxCorner) * 0.5f; }
  QVector3D size() const { return maxCorner - minCorner; }
  /** @brief 对齐 base_link 的锚点（变换只取 XY；无轮组时回退包围盒中心）。 */
  QVector3D anchor() const { return hasBaseLinkAnchor ? baseLinkAnchor : center(); }
};

struct StlLoadResult
{
  bool ok{false};
  StlMesh mesh;
  QString error;
  /** "stl-binary" / "stl-ascii" */
  QString format;
};

/**
 * @brief 读取 STL。
 *
 * @param maxTriangles 面数上限（默认 20 万）。超过时返回错误并说明方向：
 *        "模型有 N 个三角面，超过上限 M，请先抽稀"。
 */
StlLoadResult loadStlFile(const QString& path, int maxTriangles = 200000);

/**
 * @brief 车体模型的世界变换（见文件头注释）。
 *
 * @param mesh   解析后的 STL（包围盒用于单位/尺寸，轮组锚点用于对齐）
 * @param adjust 「调整模型位置」的 9 个参数
 * @param poseX/poseY/yawRadians 车体位姿（来自 `/current_pose`）
 */
QMatrix4x4 vehicleModelMatrix(const StlMesh& mesh, const VehicleModelAdjust& adjust,
                              double poseX, double poseY, double yawRadians);

/** @brief STL 原始单位 → 米：工具固定按毫米建模，界面倍数 ×0.001。 */
constexpr double kVehicleModelUnitScale = 0.001;

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_STL_MESH_H
