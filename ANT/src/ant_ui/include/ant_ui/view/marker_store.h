/**
 * @file marker_store.h
 * @brief Marker 增量状态 + 图元构建
 *
 * 工具的业务层以 MarkerArray 表达"要画什么"，并且依赖 ADD/MODIFY/DELETE/DELETEALL
 * 的增量语义（同一 ns+id 反复覆盖）。因此渲染层必须维护一份状态，而不能
 * 每帧把收到的数组直接画出来。
 */
#ifndef ANT_UI_VIEW_MARKER_STORE_H
#define ANT_UI_VIEW_MARKER_STORE_H

#include <QHash>
#include <QVector>

#include "ant_ui/view/marker_types.h"

namespace ant_ui
{
namespace view
{

class MarkerStore
{
public:
  /** @brief 应用一批 Marker（保持 ADD/MODIFY/DELETE/DELETEALL 语义）。 */
  void apply(const QVector<MapMarker>& batch);

  void clear();

  int markerCount() const { return markers_.size(); }
  bool contains(const QString& key) const { return markers_.contains(key); }

  /** @brief 构建渲染几何。调用方负责把它交给渲染器。 */
  MarkerGeometry build() const;

  /** @brief 只读访问，便于测试与调试。 */
  QVector<MapMarker> markers() const;

private:
  static void appendMarkerGeometry(const MapMarker& marker, MarkerGeometry* geometry,
                                   StationIconKind stationIcon = StationIconKind::None,
                                   const Rgba& stationIconColor = Rgba(),
                                   const QVector3D& stationIconWorld = QVector3D());

  QHash<QString, MapMarker> markers_;
  QVector<QString> order_;  // 保持插入顺序，保证绘制顺序稳定
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_MARKER_STORE_H
