/**
 * @file keyboard_control_message.h
 * @brief 下行 warehouse_msgs/KeyboardControl 的 ROS 线格式（不依赖编译期消息头）。
 *
 * 网关通过 ShapeShifter 发布该类型：MD5、完整消息定义与字节布局必须和
 * warehouse_msgs/KeyboardControl.msg 生成的结果完全一致，否则 ROS 订阅端
 * 会因为 MD5 不匹配而拒绝连接。消息定义变更时两端必须同步更新本文件与测试。
 */
#ifndef WINDOWS_BUS_GATEWAY_KEYBOARD_CONTROL_MESSAGE_H
#define WINDOWS_BUS_GATEWAY_KEYBOARD_CONTROL_MESSAGE_H

#include <cstdint>
#include <vector>

#include "windows_bus_gateway/keyboard_control_command.h"

namespace busgw {

constexpr const char* kKeyboardControlDatatype = "warehouse_msgs/KeyboardControl";
constexpr const char* kKeyboardControlMd5sum = "899060204782d9ef6d2ae06ce142c558";

/** @brief 完整 message_definition（含 std_msgs/Header、geometry_msgs/Twist 依赖）。 */
const char* keyboardControlMessageDefinition();

/**
 * @brief 按 ROS 序列化格式生成一条 KeyboardControl 消息。
 *
 * 字段顺序：header{seq, stamp{sec,nsec}, frame_id}、twist{linear, angular}、
 * mode、lift、tilt、lift_speed_percent、tilt_speed_percent。
 * @param command 已解析的指令（frameId 为空时为空字符串）
 * @param seq header.seq
 * @param stampSec header.stamp.sec
 * @param stampNsec header.stamp.nsec
 */
std::vector<std::uint8_t> serializeKeyboardControl(const KeyboardControlCommand& command,
                                                   std::uint32_t seq,
                                                   std::uint32_t stampSec,
                                                   std::uint32_t stampNsec);

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_KEYBOARD_CONTROL_MESSAGE_H
