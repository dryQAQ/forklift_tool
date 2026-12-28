/**
 * @file Header.h
 * @brief std_msgs/Header 的兼容定义（无 ROS 构建用）
 */
#ifndef ANT_UI_COMPAT_STD_MSGS_HEADER_H
#define ANT_UI_COMPAT_STD_MSGS_HEADER_H

#include <cstdint>
#include <string>

#include "ros/time.h"

namespace std_msgs
{

struct Header
{
  std::uint32_t seq{0};
  ros::Time stamp;
  std::string frame_id;
};

}  // namespace std_msgs

#endif  // ANT_UI_COMPAT_STD_MSGS_HEADER_H
