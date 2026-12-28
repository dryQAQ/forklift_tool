/**
 * @file keyboard_control_command.h
 * @brief 下行 warehouse_msgs/KeyboardControl 的 JSON 内容解析（不依赖 ROS）。
 *
 * 传输层 `content.mode` 固定为 "data"；消息字段放在 `content.msg` 下，
 * 避免与消息自身的 `mode` 字段同名冲突。
 */
#ifndef WINDOWS_BUS_GATEWAY_KEYBOARD_CONTROL_COMMAND_H
#define WINDOWS_BUS_GATEWAY_KEYBOARD_CONTROL_COMMAND_H

#include <QJsonObject>
#include <QString>

#include <cstdint>
#include <string>

namespace busgw {

struct KeyboardControlCommand {
  double linearX{0.0};   // km/h（ant_ui 发送单位）
  double linearY{0.0};
  double linearZ{0.0};
  double angularX{0.0};
  double angularY{0.0};
  double angularZ{0.0};  // 转向角，rad
  std::uint8_t mode{0};  // MODE_DISABLE=0 / MODE_ENABLE=1
  std::uint8_t lift{2};  // LOWER=0 / RAISE=1 / HOLD=2
  std::uint8_t tilt{3};  // FORWARD=0 / BACKWARD=1 / ZERO=2 / STOP=3
  std::uint8_t liftSpeedPercent{0};  // 0–100
  std::uint8_t tiltSpeedPercent{0};  // 0–100
  std::string frameId;
};

/**
 * @brief 解析 `content`（含 `content.msg`）。
 *
 * - 必须存在 `msg` 对象；
 * - `msg.twist` 必须是对象，`linear/angular` 可省略（缺省 0）；
 *   `linear.x` 为 km/h，`angular.z` 为转向角 rad；
 * - `msg.mode` 必填，取值 0/1；
 * - `lift`（0–2）/`tilt`（0–3）/两个泵速百分比（0–100）可省略；
 * - 所有出现字段必须是有限数值；uint8 字段必须是非负整数；
 * - `msg.header.frame_id` 非空时优先，否则用 defaultFrameId。
 */
bool parseKeyboardControlContent(const QJsonObject& content,
                                 const std::string& defaultFrameId,
                                 KeyboardControlCommand* command, QString* error);

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_KEYBOARD_CONTROL_COMMAND_H
