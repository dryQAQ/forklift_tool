/**
 * @file keyboard_control_message_test.cpp
 * @brief 锁住 warehouse_msgs/KeyboardControl 的 MD5、完整定义与 ROS 字节布局。
 */
#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "windows_bus_gateway/keyboard_control_message.h"

TEST(KeyboardControlMessage, Md5AndDefinitionMatchGeneratedMessage) {
  EXPECT_STREQ(busgw::kKeyboardControlDatatype, "warehouse_msgs/KeyboardControl");
  EXPECT_STREQ(busgw::kKeyboardControlMd5sum, "899060204782d9ef6d2ae06ce142c558");

  const std::string definition = busgw::keyboardControlMessageDefinition();
  EXPECT_EQ(definition.rfind("# Keyboard vehicle control command.\n", 0), 0u);
  EXPECT_NE(definition.find("std_msgs/Header header"), std::string::npos);
  EXPECT_NE(definition.find("MSG: std_msgs/Header"), std::string::npos);
  EXPECT_NE(definition.find("MSG: geometry_msgs/Twist"), std::string::npos);
  EXPECT_NE(definition.find("MSG: geometry_msgs/Vector3"), std::string::npos);
  EXPECT_NE(definition.find("uint8 lift_speed_percent"), std::string::npos);
  EXPECT_EQ(definition.back(), 'z');
}

TEST(KeyboardControlMessage, SerializesRosWireFormat) {
  busgw::KeyboardControlCommand command;
  command.linearX = 1.5;
  command.linearY = -2.25;
  command.linearZ = 0.0;
  command.angularX = 0.0;
  command.angularY = 0.0;
  command.angularZ = 0.25;
  command.mode = 1;
  command.lift = 2;
  command.tilt = 3;
  command.liftSpeedPercent = 70;
  command.tiltSpeedPercent = 30;
  command.frameId = "base_link";

  const std::vector<std::uint8_t> bytes =
      busgw::serializeKeyboardControl(command, 7, 1700000000u, 500u);
  const std::vector<std::uint8_t> expected = {
      0x07, 0x00, 0x00, 0x00,  // header.seq
      0x00, 0xf1, 0x53, 0x65,  // header.stamp.sec
      0xf4, 0x01, 0x00, 0x00,  // header.stamp.nsec
      0x09, 0x00, 0x00, 0x00,  // frame_id 长度
      0x62, 0x61, 0x73, 0x65, 0x5f, 0x6c, 0x69, 0x6e, 0x6b,  // "base_link"
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x3f,  // linear.x = 1.5
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0xc0,  // linear.y = -2.25
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // linear.z = 0
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // angular.x = 0
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // angular.y = 0
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xd0, 0x3f,  // angular.z = 0.25
      0x01, 0x02, 0x03, 0x46, 0x1e  // mode, lift, tilt, lift/tilt speed
  };
  ASSERT_EQ(bytes.size(), 78u);
  EXPECT_EQ(bytes, expected);
}
