/**
 * @file ColorRGBA.h
 * @brief std_msgs/ColorRGBA 的兼容定义（无 ROS 构建用）
 */
#ifndef ANT_UI_COMPAT_STD_MSGS_COLOR_RGBA_H
#define ANT_UI_COMPAT_STD_MSGS_COLOR_RGBA_H

namespace std_msgs
{

struct ColorRGBA
{
  float r{0.0f};
  float g{0.0f};
  float b{0.0f};
  float a{0.0f};
};

}  // namespace std_msgs

#endif  // ANT_UI_COMPAT_STD_MSGS_COLOR_RGBA_H
