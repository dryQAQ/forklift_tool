/**
 * @file twist_command_test.cpp
 * @brief 下行 TwistStamped JSON 解析：纯 Qt Core，不依赖 ROS。
 */
#include <gtest/gtest.h>

#include <QJsonObject>
#include <QJsonValue>

#include <cmath>
#include <limits>

#include "windows_bus_gateway/twist_command.h"

namespace {

QJsonObject makeTwist(double lx = 0.0, double ly = 0.0, double lz = 0.0,
                      double ax = 0.0, double ay = 0.0, double az = 0.0) {
  QJsonObject linear;
  linear.insert(QStringLiteral("x"), lx);
  linear.insert(QStringLiteral("y"), ly);
  linear.insert(QStringLiteral("z"), lz);
  QJsonObject angular;
  angular.insert(QStringLiteral("x"), ax);
  angular.insert(QStringLiteral("y"), ay);
  angular.insert(QStringLiteral("z"), az);
  QJsonObject twist;
  twist.insert(QStringLiteral("linear"), linear);
  twist.insert(QStringLiteral("angular"), angular);
  return twist;
}

}  // namespace

TEST(TwistCommand, ParsesAllSixAxesAndFrame) {
  QJsonObject header;
  header.insert(QStringLiteral("frame_id"), QStringLiteral("base_footprint"));
  QJsonObject content;
  content.insert(QStringLiteral("header"), header);
  content.insert(QStringLiteral("twist"), makeTwist(0.35, -0.1, 0.02, 0.03, -0.04, 0.25));

  busgw::TwistCommand command;
  QString error;
  ASSERT_TRUE(busgw::parseTwistStampedContent(content, "base_link", &command, &error))
      << error.toStdString();
  EXPECT_DOUBLE_EQ(command.linearX, 0.35);
  EXPECT_DOUBLE_EQ(command.linearY, -0.1);
  EXPECT_DOUBLE_EQ(command.linearZ, 0.02);
  EXPECT_DOUBLE_EQ(command.angularX, 0.03);
  EXPECT_DOUBLE_EQ(command.angularY, -0.04);
  EXPECT_DOUBLE_EQ(command.angularZ, 0.25);
  EXPECT_EQ(command.frameId, "base_footprint");
}

TEST(TwistCommand, UsesDefaultFrameAndMissingAxesAsZero) {
  QJsonObject twist;
  QJsonObject linear;
  linear.insert(QStringLiteral("x"), 0.2);
  twist.insert(QStringLiteral("linear"), linear);
  QJsonObject content;
  content.insert(QStringLiteral("twist"), twist);

  busgw::TwistCommand command;
  QString error;
  ASSERT_TRUE(busgw::parseTwistStampedContent(content, "base_link", &command, &error))
      << error.toStdString();
  EXPECT_DOUBLE_EQ(command.linearX, 0.2);
  EXPECT_DOUBLE_EQ(command.linearY, 0.0);
  EXPECT_DOUBLE_EQ(command.linearZ, 0.0);
  EXPECT_DOUBLE_EQ(command.angularX, 0.0);
  EXPECT_DOUBLE_EQ(command.angularZ, 0.0);
  EXPECT_EQ(command.frameId, "base_link");
}

TEST(TwistCommand, RejectsMissingTwist) {
  QJsonObject content;
  QJsonObject header;
  header.insert(QStringLiteral("frame_id"), QStringLiteral("base_link"));
  content.insert(QStringLiteral("header"), header);

  busgw::TwistCommand command;
  QString error;
  EXPECT_FALSE(busgw::parseTwistStampedContent(content, "base_link", &command, &error));
  EXPECT_NE(error.toStdString().find("twist"), std::string::npos) << error.toStdString();
}

TEST(TwistCommand, RejectsNonNumericAxis) {
  QJsonObject twist = makeTwist();
  QJsonObject linear = twist.value(QStringLiteral("linear")).toObject();
  linear.insert(QStringLiteral("x"), QStringLiteral("fast"));
  twist.insert(QStringLiteral("linear"), linear);
  QJsonObject content;
  content.insert(QStringLiteral("twist"), twist);

  busgw::TwistCommand command;
  QString error;
  EXPECT_FALSE(busgw::parseTwistStampedContent(content, "base_link", &command, &error));
  EXPECT_NE(error.toStdString().find("必须是数值"), std::string::npos)
      << error.toStdString();
}

TEST(TwistCommand, RejectsNonFiniteAxis) {
  QJsonObject twist = makeTwist();
  QJsonObject angular = twist.value(QStringLiteral("angular")).toObject();
  angular.insert(QStringLiteral("z"),
                 QJsonValue(std::numeric_limits<double>::infinity()));
  twist.insert(QStringLiteral("angular"), angular);
  QJsonObject content;
  content.insert(QStringLiteral("twist"), twist);

  busgw::TwistCommand command;
  QString error;
  EXPECT_FALSE(busgw::parseTwistStampedContent(content, "base_link", &command, &error));
  EXPECT_NE(error.toStdString().find("有限"), std::string::npos) << error.toStdString();
}

TEST(TwistCommand, RejectsNonStringFrameId) {
  QJsonObject content;
  content.insert(QStringLiteral("twist"), makeTwist());
  QJsonObject header;
  header.insert(QStringLiteral("frame_id"), 42);
  content.insert(QStringLiteral("header"), header);

  busgw::TwistCommand command;
  QString error;
  EXPECT_FALSE(busgw::parseTwistStampedContent(content, "base_link", &command, &error));
  EXPECT_NE(error.toStdString().find("frame_id"), std::string::npos)
      << error.toStdString();
}
