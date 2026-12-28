/**
 * @file marker_sink.h
 * @brief 进程内 Marker 汇聚点：工具 handler 的 publish() 落到这里
 *
 * 单进程形态下 Marker 不需要序列化，也不需要走网络：
 *   handler → ros::Publisher（compat）→ MarkerSink → 视图
 *
 * 之所以经过一层：视图是 QWidget，而工具库不认识 ant_ui 的视图类型；
 * 由应用启动时调用 install() 把两者接起来。
 */
#ifndef ANT_UI_VIEW_MARKER_SINK_H
#define ANT_UI_VIEW_MARKER_SINK_H

#include <QString>
#include <QVector>

#include <functional>

#include "ant_ui/view/marker_types.h"

namespace ant_ui
{
namespace view
{

/**
 * @brief Marker 接收回调。
 *
 * 约定：来自工具的 Marker 都是**叠加层**（Overlay）——它们的 DELETEALL 不能
 * 清掉地图底图，所以调用方应使用 `setMarkers(MarkerLayer::Overlay, ...)`。
 */
using MarkerSinkHandler = std::function<void(const QString& topic, const QVector<MapMarker>&)>;

class MarkerSink
{
public:
  /**
   * @brief 安装到 compat 的进程内 sink。
   *
   * 必须在创建任何工具 handler 之前调用，否则最早的一批 Marker 会丢失
   * （工具在 setRvizWidget 时 advertise，之后才 publish，实际不会丢，
   * 但早装早稳）。
   */
  static void install(MarkerSinkHandler handler);
  static void uninstall();

  /** @brief 最近一次收到 Marker 的话题（调试用）。 */
  static QString lastTopic();

  /** @brief 累计收到的批次数（用于确认链路是否真的通了）。 */
  static qint64 deliveredBatches();
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_MARKER_SINK_H
