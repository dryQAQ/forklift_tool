/**
 * @file String.h
 * @brief std_msgs/String 的兼容定义（无 ROS 构建用）
 */
#ifndef ANT_UI_COMPAT_STD_MSGS_STRING_H
#define ANT_UI_COMPAT_STD_MSGS_STRING_H

#include <string>

namespace std_msgs
{

struct String
{
  std::string data;
};

}  // namespace std_msgs

#endif  // ANT_UI_COMPAT_STD_MSGS_STRING_H
