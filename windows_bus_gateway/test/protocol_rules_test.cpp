/**
 * @file protocol_rules_test.cpp
 * @brief v2 通道/模式规则单测：content.mode 与帧头 channel 的一致性。
 *
 * 纯 Qt 依赖，不需要 ROS / HP-Socket；规则本身与 BusRuntime 共用同一份
 * header-only 实现，避免“文档一套、代码一套”。
 */
#include <gtest/gtest.h>

#include <QJsonObject>
#include <QString>

#include "windows_bus_gateway/protocol_rules.h"

namespace
{

QJsonObject contentWithMode(const QString& mode)
{
  QJsonObject content;
  content.insert(QStringLiteral("mode"), mode);
  return content;
}

}  // namespace

TEST(ProtocolRules, AcceptsMatchingModeAndChannel)
{
  EXPECT_EQ(busgw::validateV2BusinessMode(busgw::Channel::Realtime,
                                          contentWithMode(QStringLiteral("data"))),
            "");
  EXPECT_EQ(busgw::validateV2BusinessMode(busgw::Channel::File,
                                          contentWithMode(QStringLiteral("file"))),
            "");
  EXPECT_EQ(busgw::validateV2BusinessMode(busgw::Channel::Cloud,
                                          contentWithMode(QStringLiteral("cloud"))),
            "");
}

TEST(ProtocolRules, RejectsMissingMode)
{
  EXPECT_EQ(busgw::validateV2BusinessMode(busgw::Channel::Realtime, QJsonObject()),
            "missing-mode");
  EXPECT_EQ(busgw::validateV2BusinessMode(busgw::Channel::Realtime,
                                          contentWithMode(QString())),
            "missing-mode");
}

TEST(ProtocolRules, RejectsInvalidMode)
{
  EXPECT_EQ(busgw::validateV2BusinessMode(busgw::Channel::Realtime,
                                          contentWithMode(QStringLiteral("teleop"))),
            "invalid-mode");
  // 大小写不做放宽：规范值固定小写。
  EXPECT_EQ(busgw::validateV2BusinessMode(busgw::Channel::Realtime,
                                          contentWithMode(QStringLiteral("DATA"))),
            "invalid-mode");
}

TEST(ProtocolRules, RejectsChannelMismatch)
{
  EXPECT_EQ(busgw::validateV2BusinessMode(busgw::Channel::Realtime,
                                          contentWithMode(QStringLiteral("file"))),
            "mode-channel-mismatch");
  EXPECT_EQ(busgw::validateV2BusinessMode(busgw::Channel::File,
                                          contentWithMode(QStringLiteral("data"))),
            "mode-channel-mismatch");
  EXPECT_EQ(busgw::validateV2BusinessMode(busgw::Channel::Cloud,
                                          contentWithMode(QStringLiteral("file"))),
            "mode-channel-mismatch");
}

TEST(ProtocolRules, TopicDataOnlyOnV1OrRealtimeChannel)
{
  EXPECT_TRUE(busgw::channelCarriesTopicData(busgw::ProtocolVersion::V1,
                                             busgw::Channel::None, true));
  EXPECT_TRUE(busgw::channelCarriesTopicData(busgw::ProtocolVersion::V2,
                                             busgw::Channel::Realtime, true));
  EXPECT_FALSE(busgw::channelCarriesTopicData(busgw::ProtocolVersion::V2,
                                              busgw::Channel::File, true));
  EXPECT_FALSE(busgw::channelCarriesTopicData(busgw::ProtocolVersion::V2,
                                              busgw::Channel::Cloud, true));
  // 首帧未到：不承载任何话题。
  EXPECT_FALSE(busgw::channelCarriesTopicData(busgw::ProtocolVersion::V1,
                                              busgw::Channel::None, false));
  EXPECT_FALSE(busgw::channelCarriesTopicData(busgw::ProtocolVersion::V2,
                                              busgw::Channel::Realtime, false));
}
