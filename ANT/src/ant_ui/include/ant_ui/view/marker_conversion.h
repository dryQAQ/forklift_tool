/**
 * @file marker_conversion.h
 * @brief visualization_msgs::MarkerArray → 视图层 MapMarker
 *
 * 这是唯一需要认识 ROS 消息类型的视图文件；
 * 有 ROS 时解析到真消息，无 ROS 时解析到 compat/ 下的同名 POD。
 * 两种情况下字段布局一致，因此不需要 #ifdef。
 */
#ifndef ANT_UI_VIEW_MARKER_CONVERSION_H
#define ANT_UI_VIEW_MARKER_CONVERSION_H

#include <QVector>

#include <visualization_msgs/MarkerArray.h>

#include "ant_ui/view/marker_types.h"

namespace ant_ui
{
namespace view
{

QVector<MapMarker> fromRosMarkerArray(const visualization_msgs::MarkerArray& array);

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_MARKER_CONVERSION_H
