/**
 * @file marker_array_sink.h
 * @brief 无 ROS 构建下的「发布 Marker」去处
 *
 * 工具的 handler 用 `ros::Publisher` 发 `visualization_msgs::MarkerArray`。
 * 单进程形态下这些数据不需要序列化、也不需要网络，只需要交给视图层。
 * 因此 compat 提供一个进程内的 sink：publish() 直接回调到这里。
 *
 * 由 ant_ui 在启动时安装（见 ant_ui/view/marker_sink.h）。
 */
#ifndef ANT_UI_COMPAT_ROS_MARKER_ARRAY_SINK_H
#define ANT_UI_COMPAT_ROS_MARKER_ARRAY_SINK_H

#include <functional>
#include <map>
#include <string>

#include <visualization_msgs/MarkerArray.h>

namespace ant_ui
{
namespace compat
{

using MarkerArrayHandler =
    std::function<void(const std::string& topic, const visualization_msgs::MarkerArray& markers)>;

/** @brief 安装/替换 Marker 接收者（单例，进程内唯一）。 */
inline MarkerArrayHandler& markerArrayHandler()
{
  static MarkerArrayHandler handler;
  return handler;
}

inline void setMarkerArrayHandler(MarkerArrayHandler handler)
{
  markerArrayHandler() = std::move(handler);
}

/** @brief 参数存储：替代 rosparam（由启动时从 QSettings/配置文件装载）。 */
inline std::map<std::string, std::string>& paramStore()
{
  static std::map<std::string, std::string> store;
  return store;
}

/** @brief `ros::package::getPath` 的返回基准（程序目录或数据根目录）。 */
inline std::string& packagePath()
{
  static std::string path;
  return path;
}

inline void setPackagePath(const std::string& path)
{
  packagePath() = path;
}

}  // namespace compat
}  // namespace ant_ui

#endif  // ANT_UI_COMPAT_ROS_MARKER_ARRAY_SINK_H
