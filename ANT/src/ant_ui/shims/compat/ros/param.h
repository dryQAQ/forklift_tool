/**
 * @file param.h
 * @brief 无 ROS 构建下的 ros::param 命名空间
 */
#ifndef ANT_UI_COMPAT_ROS_PARAM_H
#define ANT_UI_COMPAT_ROS_PARAM_H

#include <string>

#include <ros/node_handle.h>

namespace ros
{
namespace param
{

inline bool has(const std::string& name)
{
  return NodeHandle().hasParam(name);
}

template <typename T>
bool get(const std::string& name, T& out)
{
  return NodeHandle().getParam(name, out);
}

template <typename T>
bool get(const std::string& name, T& out, const T& /*defaultValue*/)
{
  return NodeHandle().getParam(name, out);
}

}  // namespace param
}  // namespace ros

#endif  // ANT_UI_COMPAT_ROS_PARAM_H
