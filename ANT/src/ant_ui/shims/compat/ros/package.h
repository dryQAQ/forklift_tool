/**
 * @file package.h
 * @brief 无 ROS 构建下的 ros::package::getPath
 *
 * 工具用它定位包内资源（config/、PARAM/、maps/）。
 * 单进程形态下由 ant_ui 启动时把「数据根目录」写进 packagePath()。
 */
#ifndef ANT_UI_COMPAT_ROS_PACKAGE_H
#define ANT_UI_COMPAT_ROS_PACKAGE_H

#include <string>

#include <ros/marker_array_sink.h>

namespace ros
{
namespace package
{

inline std::string getPath(const std::string& /*packageName*/)
{
  return ::ant_ui::compat::packagePath();
}

}  // namespace package
}  // namespace ros

#endif  // ANT_UI_COMPAT_ROS_PACKAGE_H
