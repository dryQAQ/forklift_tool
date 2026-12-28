/**
 * @file map_data_markers.h
 * @brief TXT 地图（MapData）→ 视图层 Marker
 *
 * 工具自带的 `json_rviz_marker_builder` 只认 JSON v2 的 `JsonMapDocument`。
 * TXT 协议走 `MapData`，需要一条独立的转换路径；两者最终都产出
 * `ant_ui::view::MapMarker`，由同一个 `GlMapView` 渲染。
 *
 * 视觉规格对齐工具在 rviz 上的呈现：
 *   - 站点：球体（半径按世界米制），颜色区分普通/选中/库位/充电
 *   - 朝向：从站点指向 yaw 方向的箭头
 *   - 名称：站点名或 ID 的文字标签
 *   - 路径：线段；倒车/坡道/不避让用不同颜色
 *   - 区域：站点所属区域用半透明多边形提示（按站点包围盒近似）
 */
#ifndef ANT_UI_TOOL_MAP_DATA_MARKERS_H
#define ANT_UI_TOOL_MAP_DATA_MARKERS_H

#include <QVector>

#include "ant_ui/view/marker_types.h"

namespace forklift_nav
{
struct MapData;
struct Station;
}  // namespace forklift_nav

namespace ant_ui
{
namespace tool
{

/** @brief 生成一帧完整的 Marker 增量（含 DELETEALL 清场）。 */
QVector<view::MapMarker> buildMapDataMarkers(const forklift_nav::MapData& data, int floor,
                                            bool showAllFloors, int selectedStationId = -1,
                                            const QVector<int>& highlightedStationIds = {});

/** @brief 单个站点的 Marker（用于局部刷新：避免整图重建）。 */
QVector<view::MapMarker> buildStationMarkers(const forklift_nav::MapData& data,
                                            const forklift_nav::Station& station,
                                            int selectedStationId, bool highlighted);

/** @brief 清场帧（DELETEALL）。 */
QVector<view::MapMarker> buildClearAllMarker();

}  // namespace tool
}  // namespace ant_ui

#endif  // ANT_UI_TOOL_MAP_DATA_MARKERS_H
