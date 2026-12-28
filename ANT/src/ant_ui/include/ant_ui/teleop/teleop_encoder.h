/**
 * @file teleop_encoder.h
 * @brief 把 TeleopCommand 编码为协议 v1/v2 的 JSON body。
 */
#ifndef ANT_UI_TELEOP_TELEOP_ENCODER_H
#define ANT_UI_TELEOP_TELEOP_ENCODER_H

#include <QByteArray>

#include "ant_ui/teleop/teleop_types.h"

namespace ant_ui
{
namespace teleop
{

class TeleopEncoder
{
public:
  /**
   * @brief 生成完整 body：
   *   {"topic":"/twist_deploy","op":"publish",
   *    "msg_type":"warehouse_msgs/KeyboardControl",
   *    "content":{"mode":"data","msg":{
   *       "header":{"frame_id":"base_link"},
   *       "twist":{"linear":{"x":vx_kmh,"y":0,"z":0},
   *                "angular":{"x":0,"y":0,"z":steering_rad}},
   *       "mode":1,"lift":2,"tilt":3,
   *       "lift_speed_percent":50,"tilt_speed_percent":50}}}
   *
   * 传输层 `content.mode` 固定 "data"；消息自身的 `mode` 在 `content.msg.mode`。
   * `TeleopCommand.vx` 是 m/s，写入 `linear.x` 前乘 `kKmhPerMps` 转 km/h；
   * `steeringAngleRad` 写入 `twist.angular.z`；lift/tilt/百分比为 uint8。
   * `mode` 为 1（控制中）或 0（退出控制）。
   */
  static QByteArray encode(const TeleopCommand& command, const TeleopLimits& limits,
                           std::uint8_t mode);
};

}  // namespace teleop
}  // namespace ant_ui

#endif  // ANT_UI_TELEOP_TELEOP_ENCODER_H
