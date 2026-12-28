#include "ant_ui/view/marker_sink.h"

#include <atomic>

#include <ros/marker_array_sink.h>

#include "ant_ui/view/marker_conversion.h"

namespace ant_ui
{
namespace view
{
namespace
{

QString& lastTopicStorage()
{
  static QString topic;
  return topic;
}

std::atomic<qint64> g_delivered{0};

}  // namespace

void MarkerSink::install(MarkerSinkHandler handler)
{
  if (!handler)
  {
    uninstall();
    return;
  }

  ::ant_ui::compat::setMarkerArrayHandler(
      [handler](const std::string& topic, const visualization_msgs::MarkerArray& markers) {
        lastTopicStorage() = QString::fromStdString(topic);
        g_delivered.fetch_add(1, std::memory_order_relaxed);
        // 工具 handler 的 Marker 一律进叠加层：它们的 DELETEALL 不能清掉底图。
        handler(lastTopicStorage(), fromRosMarkerArray(markers));
      });
}

void MarkerSink::uninstall()
{
  ::ant_ui::compat::setMarkerArrayHandler(nullptr);
  lastTopicStorage().clear();
}

QString MarkerSink::lastTopic()
{
  return lastTopicStorage();
}

qint64 MarkerSink::deliveredBatches()
{
  return g_delivered.load(std::memory_order_relaxed);
}

}  // namespace view
}  // namespace ant_ui
