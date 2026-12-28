/**
 * @file map_properties.h
 * @brief 部署工具右侧「属性」栏的数据聚合（不依赖 UI）
 */
#ifndef ANT_UI_TOOL_MAP_PROPERTIES_H
#define ANT_UI_TOOL_MAP_PROPERTIES_H

#include <QString>

namespace forklift_nav
{
namespace jsonv2
{
struct JsonMapDocument;
}
}  // namespace forklift_nav

namespace ant_ui
{
namespace tool
{

/**
 * @brief 一次属性栏刷新需要的全部只读统计。
 *
 * 所有范围/面积都按「全部楼层站点的轴对齐包围盒」计算；JSON v2 没有栅格
 * 分辨率，因此 resolution 固定为占位值（"—"）。版本/分辨率以及区域/地标/
 * 反光板/二维码数量仍保留在快照中，界面按需求不再展示。
 */
struct MapProperties
{
  bool hasDocument{false};
  bool hasBounds{false};

  QString name;
  QString version;
  QString unit{QStringLiteral("米")};
  QString resolution{QStringLiteral("—")};
  QString directory;

  int floorCount{0};
  int nodeCount{0};
  int edgeCount{0};
  int zoneCount{0};
  int bindingCount{0};
  int stockCount{0};
  int landmarkCount{0};
  int reflectorCount{0};
  int qrCodeCount{0};

  double minX{0.0};
  double minY{0.0};
  double maxX{0.0};
  double maxY{0.0};

  double width() const { return hasBounds ? maxX - minX : 0.0; }
  double height() const { return hasBounds ? maxY - minY : 0.0; }
  double area() const { return hasBounds ? width() * height() : 0.0; }
};

/** @brief 从工具的内存文档生成属性栏快照。 */
MapProperties mapPropertiesFrom(const forklift_nav::jsonv2::JsonMapDocument& document,
                                const QString& directory);

}  // namespace tool
}  // namespace ant_ui

#endif  // ANT_UI_TOOL_MAP_PROPERTIES_H
