/**
 * @file topic_table_test.cpp
 * @brief bus.yaml 解析/校验：默认值、bus.self_ip 规则与 YAML 回写。
 */
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "windows_bus_gateway/topic_table.h"

namespace {

const char* kTopics = R"(
topics:
  - {tid: 1, name: /current_pose, type: auto, rate_hz: 10}
)";

std::string configWithBus(const std::string& extra) {
  return std::string("bus:\n  bind: 0.0.0.0\n  port: 9100\n") + extra + kTopics;
}

}  // namespace

TEST(TopicTableConfig, ParsesSelfIp) {
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(configWithBus("  self_ip: 192.168.1.185\n"), &error))
      << error.toStdString();
  EXPECT_EQ(table.config().selfIp, "192.168.1.185");
}

TEST(TopicTableConfig, SelfIpDefaultsEmpty) {
  const std::vector<std::string> extras = {
      std::string(),
      "  self_ip: \"\"\n",
      "  self_ip: ~\n",
  };
  for (const auto& extra : extras) {
    busgw::TopicTable table;
    QString error;
    EXPECT_TRUE(table.loadFromText(configWithBus(extra), &error))
        << "extra=" << extra << " error=" << error.toStdString();
    EXPECT_TRUE(table.config().selfIp.empty()) << "extra=" << extra;
  }
}

TEST(TopicTableConfig, RejectsInvalidSelfIp) {
  // 前导 0 / 越界 / 非 IPv4 / 0.0.0.0 / 广播地址 / 带端口 都必须拒绝。
  const std::vector<std::string> invalid = {
      "192.168.1.999",
      "192.168.1",
      "192.168.01.5",
      "not-an-ip",
      "0.0.0.0",
      "255.255.255.255",
      "::1",
      "192.168.1.5:9100",
      "1234.1.1.1",
  };
  for (const auto& value : invalid) {
    busgw::TopicTable table;
    QString error;
    EXPECT_FALSE(table.loadFromText(configWithBus("  self_ip: \"" + value + "\"\n"), &error))
        << "value=" << value;
    EXPECT_TRUE(error.contains(QStringLiteral("self_ip")))
        << "value=" << value << " error=" << error.toStdString();
  }
}

TEST(TopicTableConfig, WritesSelfIpToYaml) {
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(configWithBus("  self_ip: 10.0.0.5\n"), &error))
      << error.toStdString();

  const std::string yaml = table.toYamlText();
  EXPECT_NE(yaml.find("self_ip: \"10.0.0.5\""), std::string::npos) << yaml;

  busgw::TopicTable reloaded;
  ASSERT_TRUE(reloaded.loadFromText(yaml, &error)) << error.toStdString();
  EXPECT_EQ(reloaded.config().selfIp, "10.0.0.5");
}

TEST(TopicTableConfig, LoadsLegacyConfigWithoutSelfIp) {
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(configWithBus(std::string()), &error))
      << error.toStdString();
  EXPECT_TRUE(table.config().selfIp.empty());
}

// signal_config 是**顶层**段（与 bus: 同级）：解析只做取值与去空白，
// ~/ 展开与成对校验在运行期做（依赖 $HOME）。
TEST(TopicTableConfig, ParsesTopLevelSignalConfig) {
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(
                  configWithBus(
                      "signal_config:\n"
                      "  outputs: ~/work/workspace/config/sensor/signal_outputs_light_strip.yaml\n"
                      "  constraints: /home/ant/work/workspace/config/sensor/"
                      "legacy_state_constraints.yaml\n"),
                  &error))
      << error.toStdString();
  EXPECT_EQ(table.config().signalOutputs,
            "~/work/workspace/config/sensor/signal_outputs_light_strip.yaml");
  EXPECT_EQ(table.config().signalConstraints,
            "/home/ant/work/workspace/config/sensor/legacy_state_constraints.yaml");
}

TEST(TopicTableConfig, SignalConfigDefaultsEmpty) {
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(configWithBus(std::string()), &error))
      << error.toStdString();
  EXPECT_TRUE(table.config().signalOutputs.empty());
  EXPECT_TRUE(table.config().signalConstraints.empty());
}

// topic_allowlist 是顶层段：关闭时忽略本模块，打开时只允许精确名单内话题。
TEST(TopicTableConfig, TopicAllowlistDefaultsDisabledAndEmpty) {
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(configWithBus(std::string()), &error))
      << error.toStdString();
  EXPECT_FALSE(table.config().topicAllowlist.enabled);
  EXPECT_TRUE(table.config().topicAllowlist.topics.empty());
  EXPECT_TRUE(table.config().topicAllowlist.allows("/anything"));
}

TEST(TopicTableConfig, ParsesTopicAllowlist) {
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(
                  configWithBus(std::string()) +
                      R"(
topic_allowlist:
  enabled: true
  topics:
    - /current_pose
    - /task/state/vehicle
)",
                  &error))
      << error.toStdString();
  EXPECT_TRUE(table.config().topicAllowlist.enabled);
  ASSERT_EQ(table.config().topicAllowlist.topics.size(), 2u);
  EXPECT_EQ(table.config().topicAllowlist.topics[0], "/current_pose");
  EXPECT_EQ(table.config().topicAllowlist.topics[1], "/task/state/vehicle");
  EXPECT_TRUE(table.config().topicAllowlist.allows("/current_pose"));
  EXPECT_FALSE(table.config().topicAllowlist.allows("/tf"));
}

TEST(TopicTableConfig, RejectsEnabledEmptyTopicAllowlist) {
  const std::vector<std::string> emptyForms = {
      "topic_allowlist:\n  enabled: true\n",
      "topic_allowlist:\n  enabled: true\n  topics:\n",
      "topic_allowlist:\n  enabled: true\n  topics: []\n",
  };
  for (const auto& section : emptyForms) {
    busgw::TopicTable table;
    QString error;
    EXPECT_FALSE(table.loadFromText(configWithBus(std::string()) + section, &error))
        << "section=" << section;
    EXPECT_TRUE(error.contains(QStringLiteral("topic_allowlist"))) << error.toStdString();
  }
}

TEST(TopicTableConfig, RejectsInvalidTopicAllowlistEntries) {
  const std::vector<std::string> invalid = {
      "not-absolute",
      "/has space",
      "/wild/*",
      "/too/long/" + std::string(250, 'a'),
  };
  for (const auto& entry : invalid) {
    busgw::TopicTable table;
    QString error;
    EXPECT_FALSE(table.loadFromText(configWithBus(std::string()) +
                                        "topic_allowlist:\n  enabled: true\n  topics:\n"
                                        "    - \"" +
                                        entry + "\"\n",
                                    &error))
        << "entry=" << entry;
    EXPECT_TRUE(error.contains(QStringLiteral("topic_allowlist")))
        << "entry=" << entry << " error=" << error.toStdString();
  }

  busgw::TopicTable duplicate;
  QString duplicateError;
  EXPECT_FALSE(duplicate.loadFromText(
      configWithBus(std::string()) +
          "topic_allowlist:\n  enabled: true\n  topics:\n"
          "    - /a\n    - /a\n",
      &duplicateError));
  EXPECT_TRUE(duplicateError.contains(QStringLiteral("topic_allowlist")))
      << duplicateError.toStdString();
}

TEST(TopicTableConfig, DisabledTopicAllowlistSkipsSemanticValidation) {
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(
                  configWithBus(std::string()) +
                      "topic_allowlist:\n  enabled: false\n  topics:\n"
                      "    - not-absolute\n    - \"/wild/*\"\n",
                  &error))
      << error.toStdString();
  EXPECT_FALSE(table.config().topicAllowlist.enabled);
  EXPECT_EQ(table.config().topicAllowlist.topics.size(), 2u);
  EXPECT_TRUE(table.config().topicAllowlist.allows("/anything"));
}

TEST(TopicTableConfig, WritesTopicAllowlistToYaml) {
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(
                  configWithBus(std::string()) +
                      "topic_allowlist:\n  enabled: true\n  topics:\n"
                      "    - /current_pose\n    - /tracked_objects\n",
                  &error))
      << error.toStdString();

  const std::string yaml = table.toYamlText();
  EXPECT_NE(yaml.find("topic_allowlist:"), std::string::npos) << yaml;
  EXPECT_NE(yaml.find("\"/current_pose\""), std::string::npos) << yaml;

  busgw::TopicTable reloaded;
  ASSERT_TRUE(reloaded.loadFromText(yaml, &error)) << error.toStdString();
  EXPECT_TRUE(reloaded.config().topicAllowlist.enabled);
  ASSERT_EQ(reloaded.config().topicAllowlist.topics.size(), 2u);
  EXPECT_EQ(reloaded.config().topicAllowlist.topics[1], "/tracked_objects");
}

TEST(TopicTableConfig, DefaultsMatchV2Standard)
{
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(configWithBus(std::string()), &error))
      << error.toStdString();
  EXPECT_EQ(table.config().maxClients, 24);
  EXPECT_EQ(table.config().maxFrameBytes, 1024u * 1024u);
  EXPECT_EQ(table.config().firstFrameTimeoutMs, 500);
  EXPECT_EQ(table.config().realtimeBodyBytes, 64u * 1024u);
  EXPECT_EQ(table.config().fileBodyBytes, 1024u * 1024u);
  EXPECT_EQ(table.config().cloudBodyBytes, 4u * 1024u * 1024u);
}

TEST(TopicTableConfig, ParsesV2LimitsAndFirstFrameTimeout)
{
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(
                  configWithBus(
                      "  first_frame_timeout_ms: 1200\n"
                      "  limits:\n"
                      "    realtime_body_bytes: 131072\n"
                      "    file_body_bytes: 2097152\n"
                      "    cloud_body_bytes: 8388608\n"),
                  &error))
      << error.toStdString();
  EXPECT_EQ(table.config().firstFrameTimeoutMs, 1200);
  EXPECT_EQ(table.config().realtimeBodyBytes, 128u * 1024u);
  EXPECT_EQ(table.config().fileBodyBytes, 2u * 1024u * 1024u);
  EXPECT_EQ(table.config().cloudBodyBytes, 8u * 1024u * 1024u);
}

TEST(TopicTableConfig, RejectsInvalidV2Limits)
{
  // 超范围
  {
    busgw::TopicTable table;
    QString error;
    EXPECT_FALSE(table.loadFromText(
        configWithBus("  limits: {realtime_body_bytes: 1, file_body_bytes: 1024, "
                      "cloud_body_bytes: 1024}\n"),
        &error));
    EXPECT_TRUE(error.contains(QStringLiteral("realtime_body_bytes")))
        << error.toStdString();
  }
  // 非单调：realtime > file
  {
    busgw::TopicTable table;
    QString error;
    EXPECT_FALSE(table.loadFromText(
        configWithBus("  limits: {realtime_body_bytes: 4096, file_body_bytes: 2048, "
                      "cloud_body_bytes: 4096}\n"),
        &error));
    EXPECT_TRUE(error.contains(QStringLiteral("realtime_body_bytes")))
        << error.toStdString();
  }
  // 首帧超时越界
  {
    busgw::TopicTable table;
    QString error;
    EXPECT_FALSE(table.loadFromText(
        configWithBus("  first_frame_timeout_ms: 6000\n"), &error));
    EXPECT_TRUE(error.contains(QStringLiteral("first_frame_timeout_ms")))
        << error.toStdString();
  }
}

TEST(TopicTableConfig, WritesV2FieldsToYaml)
{
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(
                  configWithBus(
                      "  first_frame_timeout_ms: 800\n"
                      "  limits: {realtime_body_bytes: 131072, file_body_bytes: 1048576, "
                      "cloud_body_bytes: 4194304}\n"),
                  &error))
      << error.toStdString();
  const std::string yaml = table.toYamlText();
  EXPECT_NE(yaml.find("first_frame_timeout_ms: 800"), std::string::npos) << yaml;
  EXPECT_NE(yaml.find("realtime_body_bytes: 131072"), std::string::npos) << yaml;

  busgw::TopicTable reloaded;
  ASSERT_TRUE(reloaded.loadFromText(yaml, &error)) << error.toStdString();
  EXPECT_EQ(reloaded.config().firstFrameTimeoutMs, 800);
  EXPECT_EQ(reloaded.config().realtimeBodyBytes, 128u * 1024u);
}

TEST(TopicTableConfig, WritesAllConfigSectionsToYaml) {
  const std::string yaml = R"(
bus:
  bind: 0.0.0.0
  port: 9100
  fs_root: ~/work
signal_config:
  outputs: /tmp/signal_outputs.yaml
  constraints: /tmp/state_constraints.yaml
topics:
  - {tid: 1, name: /current_pose, type: auto, rate_hz: 10}
publish:
  - /ant_ui/command
  - /task/dispatch
  - name: /twist_deploy
    type: warehouse_msgs/KeyboardControl
    frame_id: base_link
)";

  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(yaml, &error)) << error.toStdString();

  const std::string out = table.toYamlText();
  busgw::TopicTable reloaded;
  ASSERT_TRUE(reloaded.loadFromText(out, &error)) << error.toStdString();
  EXPECT_EQ(reloaded.config().fsRoot, "~/work");
  EXPECT_EQ(reloaded.config().signalOutputs, "/tmp/signal_outputs.yaml");
  EXPECT_EQ(reloaded.config().signalConstraints, "/tmp/state_constraints.yaml");
  ASSERT_EQ(reloaded.config().publishSpecs.size(), 3u);
  EXPECT_EQ(reloaded.config().publishSpecs[0].name, "/ant_ui/command");
  EXPECT_EQ(reloaded.config().publishSpecs[0].type, "std_msgs/String");
  EXPECT_EQ(reloaded.config().publishSpecs[1].name, "/task/dispatch");
  EXPECT_EQ(reloaded.config().publishSpecs[2].name, "/twist_deploy");
  EXPECT_EQ(reloaded.config().publishSpecs[2].type, "warehouse_msgs/KeyboardControl");
  EXPECT_EQ(reloaded.config().publishSpecs[2].frameId, "base_link");
}

TEST(TopicTableConfig, RejectsUnsupportedPublishType) {
  const std::string yaml = R"(
bus: {bind: 0.0.0.0, port: 9100}
topics:
  - {tid: 1, name: /current_pose, type: auto, rate_hz: 10}
publish:
  - {name: /bad, type: sensor_msgs/Image}
)";
  busgw::TopicTable table;
  QString error;
  EXPECT_FALSE(table.loadFromText(yaml, &error));
  EXPECT_NE(error.toStdString().find("类型不支持"), std::string::npos)
      << error.toStdString();
}

TEST(TopicTableConfig, MigratesLegacyCalibrationCloudsOnly) {
  const std::string text = R"(
topics:
  - {tid: 20, name: /forklift_perception/debug/bleft/calibration, type: auto, rate_hz: 1}
  - {tid: 26, name: /forklift_perception/debug/points_fused, type: sensor_msgs/PointCloud2, rate_hz: 1}
  - {tid: 27, name: /forklift_perception/debug/other/calibration, type: auto, rate_hz: 1}
  - {tid: 28, name: /forklift_perception/debug/main/calibration, type: sensor_msgs/PointCloud2, channel: 3, rate_hz: 7}
)";
  busgw::TopicTable table;
  QString error;
  ASSERT_TRUE(table.loadFromText(text, &error)) << error.toStdString();
  for (int tid : {20, 26}) {
    ASSERT_NE(table.findByTid(tid), nullptr);
    EXPECT_TRUE(table.findByTid(tid)->cloudChannel);
    EXPECT_EQ(table.findByTid(tid)->type, "sensor_msgs/PointCloud2");
    EXPECT_EQ(table.findByTid(tid)->rateHz, 10);
  }
  EXPECT_FALSE(table.findByTid(27)->cloudChannel);
  EXPECT_EQ(table.findByTid(27)->rateHz, 1);
  EXPECT_EQ(table.findByTid(28)->rateHz, 7);
}
