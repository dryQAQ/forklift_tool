/**
 * @file keyboard_control_command_test.cpp
 * @brief 下行 warehouse_msgs/KeyboardControl 的 JSON 解析：纯 Qt Core。
 */
#include <gtest/gtest.h>

#include <QJsonObject>
#include <QJsonValue>

#include <cmath>
#include <limits>
#include <string>

#include "windows_bus_gateway/keyboard_control_command.h"

namespace {

QJsonObject makeMessage(double mode = 1.0, double lift = 1.0, double tilt = 1.0,
                        double liftPercent = 70.0, double tiltPercent = 30.0) {
  QJsonObject linear;
  linear.insert(QStringLiteral("x"), 1.26);  // km/h
  linear.insert(QStringLiteral("y"), 0.0);
  linear.insert(QStringLiteral("z"), 0.0);
  QJsonObject angular;
  angular.insert(QStringLiteral("x"), 0.0);
  angular.insert(QStringLiteral("y"), 0.0);
  angular.insert(QStringLiteral("z"), 1.5707963267948966);  // 90° 转向角，rad
  QJsonObject twist;
  twist.insert(QStringLiteral("linear"), linear);
  twist.insert(QStringLiteral("angular"), angular);
  QJsonObject header;
  header.insert(QStringLiteral("frame_id"), QStringLiteral("base_link"));
  QJsonObject msg;
  msg.insert(QStringLiteral("header"), header);
  msg.insert(QStringLiteral("twist"), twist);
  msg.insert(QStringLiteral("mode"), mode);
  msg.insert(QStringLiteral("lift"), lift);
  msg.insert(QStringLiteral("tilt"), tilt);
  msg.insert(QStringLiteral("lift_speed_percent"), liftPercent);
  msg.insert(QStringLiteral("tilt_speed_percent"), tiltPercent);
  return msg;
}

QJsonObject wrap(const QJsonObject& msg) {
  QJsonObject content;
  content.insert(QStringLiteral("mode"), QStringLiteral("data"));
  content.insert(QStringLiteral("msg"), msg);
  return content;
}

}  // namespace

TEST(KeyboardControlCommand, ParsesAllFields) {
  busgw::KeyboardControlCommand command;
  QString error;
  ASSERT_TRUE(busgw::parseKeyboardControlContent(wrap(makeMessage()), "base_link",
                                                 &command, &error))
      << error.toStdString();
  EXPECT_DOUBLE_EQ(command.linearX, 1.26);
  EXPECT_NEAR(command.angularZ, 1.5707963267948966, 1e-15);
  EXPECT_EQ(command.mode, 1);
  EXPECT_EQ(command.lift, 1);
  EXPECT_EQ(command.tilt, 1);
  EXPECT_EQ(command.liftSpeedPercent, 70);
  EXPECT_EQ(command.tiltSpeedPercent, 30);
  EXPECT_EQ(command.frameId, "base_link");
}

TEST(KeyboardControlCommand, UsesDefaultsForMissingOptionalFields) {
  QJsonObject msg = makeMessage(0.0);
  msg.remove(QStringLiteral("header"));
  msg.remove(QStringLiteral("lift"));
  msg.remove(QStringLiteral("tilt"));
  msg.remove(QStringLiteral("lift_speed_percent"));
  msg.remove(QStringLiteral("tilt_speed_percent"));
  busgw::KeyboardControlCommand command;
  QString error;
  ASSERT_TRUE(busgw::parseKeyboardControlContent(wrap(msg), "base_footprint",
                                                 &command, &error))
      << error.toStdString();
  EXPECT_EQ(command.frameId, "base_footprint");
  EXPECT_EQ(command.mode, 0);
  EXPECT_EQ(command.lift, 2);  // HOLD
  EXPECT_EQ(command.tilt, 3);  // TILT_STOP
  EXPECT_EQ(command.liftSpeedPercent, 0);
  EXPECT_EQ(command.tiltSpeedPercent, 0);
}

TEST(KeyboardControlCommand, RejectsMissingMessage) {
  QJsonObject content;
  content.insert(QStringLiteral("mode"), QStringLiteral("data"));
  busgw::KeyboardControlCommand command;
  QString error;
  EXPECT_FALSE(busgw::parseKeyboardControlContent(content, "base_link", &command, &error));
  EXPECT_NE(error.toStdString().find("msg"), std::string::npos) << error.toStdString();
}

TEST(KeyboardControlCommand, RejectsMissingMode) {
  QJsonObject msg = makeMessage();
  msg.remove(QStringLiteral("mode"));
  busgw::KeyboardControlCommand command;
  QString error;
  EXPECT_FALSE(busgw::parseKeyboardControlContent(wrap(msg), "base_link", &command, &error));
  EXPECT_NE(error.toStdString().find("mode"), std::string::npos) << error.toStdString();
}

TEST(KeyboardControlCommand, RejectsNonNumericLift) {
  QJsonObject msg = makeMessage();
  msg.insert(QStringLiteral("lift"), QStringLiteral("up"));
  busgw::KeyboardControlCommand command;
  QString error;
  EXPECT_FALSE(busgw::parseKeyboardControlContent(wrap(msg), "base_link", &command, &error));
  EXPECT_NE(error.toStdString().find("lift"), std::string::npos) << error.toStdString();
}

TEST(KeyboardControlCommand, RejectsOutOfRangeEnumsAndPercents) {
  const struct {
    const char* field;
    double value;
  } cases[] = {
      {"mode", 2.0},
      {"lift", 3.0},
      {"tilt", 4.0},
      {"lift_speed_percent", 101.0},
      {"tilt_speed_percent", -1.0},
  };
  for (const auto& item : cases) {
    QJsonObject msg = makeMessage();
    msg.insert(QLatin1String(item.field), item.value);
    busgw::KeyboardControlCommand command;
    QString error;
    EXPECT_FALSE(busgw::parseKeyboardControlContent(wrap(msg), "base_link", &command,
                                                     &error))
        << item.field << "=" << item.value;
    EXPECT_NE(error.toStdString().find(item.field), std::string::npos)
        << error.toStdString();
  }
}

TEST(KeyboardControlCommand, RejectsNonIntegerUint8) {
  QJsonObject msg = makeMessage();
  msg.insert(QStringLiteral("lift"), 1.5);
  busgw::KeyboardControlCommand command;
  QString error;
  EXPECT_FALSE(busgw::parseKeyboardControlContent(wrap(msg), "base_link", &command, &error));
  EXPECT_NE(error.toStdString().find("整数"), std::string::npos) << error.toStdString();
}

TEST(KeyboardControlCommand, RejectsNonFiniteTwist) {
  QJsonObject msg = makeMessage();
  msg.insert(QStringLiteral("twist"),
             QJsonValue(std::numeric_limits<double>::infinity()));
  busgw::KeyboardControlCommand command;
  QString error;
  EXPECT_FALSE(busgw::parseKeyboardControlContent(wrap(msg), "base_link", &command, &error));
  EXPECT_NE(error.toStdString().find("twist"), std::string::npos) << error.toStdString();
}
