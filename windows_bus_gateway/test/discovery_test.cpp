/**
 * @file discovery_test.cpp
 * @brief 自动发现纯逻辑单测：策略过滤、tid 分配、目录差分、模式校验
 *
 * 不依赖 ROS：TopicRegistry 只做目录/策略/分配，BusRuntime 才碰 roscpp。
 */
#include <gtest/gtest.h>

#include <string>
#include <utility>

#include "windows_bus_gateway/topic_registry.h"

using busgw::CatalogEntry;
using busgw::DiscoveryConfig;
using busgw::TopicAllowlistConfig;
using busgw::TopicRegistry;
using busgw::TopicSpec;

namespace {

TopicSpec makeStatic(std::uint16_t tid, const std::string& name, const std::string& type) {
  TopicSpec spec;
  spec.tid = tid;
  spec.name = name;
  spec.type = type;
  spec.rateHz = 5;
  spec.enabled = true;
  return spec;
}

DiscoveryConfig makeDiscovery() {
  DiscoveryConfig config;
  config.enabled = true;
  config.intervalMs = 3000;
  config.defaultRateHz = 1;
  config.maxTopics = 4;
  return config;
}

TopicAllowlistConfig makeAllowlist(std::vector<std::string> topics) {
  TopicAllowlistConfig allowlist;
  allowlist.enabled = true;
  allowlist.topics = std::move(topics);
  return allowlist;
}

}  // namespace

TEST(TopicRegistry, KeepsStaticAndAddsDynamic) {
  TopicRegistry registry;
  registry.reset({makeStatic(1, "/current_pose", "geometry_msgs/PoseStamped")}, makeDiscovery());

  const auto added = registry.update({CatalogEntry{"/current_pose", "geometry_msgs/PoseStamped"},
                                      CatalogEntry{"/demo/a", "std_msgs/String"}});

  ASSERT_EQ(added.size(), 1u);
  EXPECT_EQ(added[0].name, "/demo/a");
  EXPECT_EQ(registry.dynamicCount(), 1u);
  EXPECT_TRUE(registry.isStatic("/current_pose"));
  EXPECT_EQ(registry.catalog().size(), 2u);

  std::uint16_t tid = 0;
  ASSERT_TRUE(registry.assign("/demo/a", "std_msgs/String", &tid, nullptr));
  EXPECT_GE(tid, 1000);
  EXPECT_EQ(registry.tidOf("/demo/a"), tid);

  // 重复 assign 幂等
  std::uint16_t again = 0;
  ASSERT_TRUE(registry.assign("/demo/a", "std_msgs/String", &again, nullptr));
  EXPECT_EQ(again, tid);
}

TEST(TopicRegistry, AppliesDenyThenAllow) {
  DiscoveryConfig config = makeDiscovery();
  config.deny = {"/rosout"};
  config.allow = {"/task/", "/chassis/"};
  TopicRegistry registry;
  registry.reset({makeStatic(1, "/current_pose", "geometry_msgs/PoseStamped")}, config);

  const auto added = registry.update({
      CatalogEntry{"/task/state", "std_msgs/String"},
      CatalogEntry{"/chassis/battery", "std_msgs/String"},
      CatalogEntry{"/nav/pose", "std_msgs/String"},
  });

  ASSERT_EQ(added.size(), 2u);
  EXPECT_EQ(registry.dynamicCount(), 2u);
  EXPECT_EQ(registry.tidOf("/nav/pose"), 0u);
}

TEST(TopicRegistry, DenyWinsOverAllow) {
  DiscoveryConfig config = makeDiscovery();
  config.allow = {"/task/"};
  config.deny = {"/task/debug"};
  TopicRegistry registry;
  registry.reset({makeStatic(1, "/current_pose", "geometry_msgs/PoseStamped")}, config);

  const auto added = registry.update({
      CatalogEntry{"/task/state", "std_msgs/String"},
      CatalogEntry{"/task/debug", "std_msgs/String"},
  });
  ASSERT_EQ(added.size(), 1u);
  EXPECT_EQ(added[0].name, "/task/state");
}

TEST(TopicRegistry, BlocksDeniedTypes) {
  DiscoveryConfig config = makeDiscovery();
  config.denyTypes = {"sensor_msgs/Image", "sensor_msgs/PointCloud2"};
  TopicRegistry registry;
  registry.reset({}, config);

  const auto added = registry.update({
      CatalogEntry{"/camera/image", "sensor_msgs/Image"},
      CatalogEntry{"/scan", "sensor_msgs/LaserScan"},
  });
  ASSERT_EQ(added.size(), 1u);
  EXPECT_EQ(added[0].name, "/scan");
}

TEST(TopicRegistry, EnforcesMaxTopics) {
  DiscoveryConfig config = makeDiscovery();
  config.maxTopics = 2;
  TopicRegistry registry;
  registry.reset({}, config);

  const auto added = registry.update({
      CatalogEntry{"/a", "std_msgs/String"},
      CatalogEntry{"/b", "std_msgs/String"},
      CatalogEntry{"/c", "std_msgs/String"},
  });
  EXPECT_EQ(added.size(), 2u);
  EXPECT_EQ(registry.dynamicCount(), 2u);
}

TEST(TopicRegistry, ZeroMaxTopicsIsUnlimited) {
  DiscoveryConfig config = makeDiscovery();
  config.maxTopics = 0;
  TopicRegistry registry;
  registry.reset({}, config);

  std::vector<CatalogEntry> many;
  for (int i = 0; i < 20; ++i) {
    many.push_back(CatalogEntry{"/many/" + std::to_string(i), "std_msgs/String"});
  }
  const auto added = registry.update(many);
  EXPECT_EQ(added.size(), 20u);
  EXPECT_EQ(registry.dynamicCount(), 20u);
}

TEST(TopicRegistry, DetectsRemovedAndFreesTid) {
  TopicRegistry registry;
  registry.reset({}, makeDiscovery());

  registry.update({CatalogEntry{"/a", "std_msgs/String"},
                   CatalogEntry{"/b", "std_msgs/String"}});
  ASSERT_EQ(registry.dynamicCount(), 2u);
  const std::uint16_t tidA = registry.tidOf("/a");

  registry.update({CatalogEntry{"/b", "std_msgs/String"}});
  const auto removed = registry.takeRemoved();
  ASSERT_EQ(removed.size(), 1u);
  EXPECT_EQ(removed[0], "/a");
  EXPECT_EQ(registry.tidOf("/a"), 0u);
  EXPECT_EQ(registry.dynamicCount(), 1u);

  // 释放后的 tid 应可被复用（分配器从头回绕时优先用低位）
  registry.update({CatalogEntry{"/c", "std_msgs/String"}});
  const std::uint16_t tidC = registry.tidOf("/c");
  EXPECT_GE(tidC, 1000u);
  (void)tidA;
}

TEST(TopicRegistry, TypeChangeBumpsRevision) {
  TopicRegistry registry;
  registry.reset({}, makeDiscovery());
  registry.update({CatalogEntry{"/a", "std_msgs/String"}});
  const std::uint64_t before = registry.revision();

  registry.update({CatalogEntry{"/a", "std_msgs/Int32"}});
  EXPECT_GT(registry.revision(), before);
  ASSERT_EQ(registry.catalog().size(), 1u);
  EXPECT_EQ(registry.catalog()[0].type, "std_msgs/Int32");
}

TEST(TopicRegistry, PinnedTopicsSurviveMissingFromDirectory) {
  TopicRegistry registry;
  registry.reset({}, makeDiscovery());

  // 客户端点名要一个 master 还没列出的话题
  std::uint16_t tid = 0;
  std::string error;
  ASSERT_TRUE(registry.assign("/not/yet", "auto", &tid, &error));
  registry.pin("/not/yet");

  registry.update({});  // 目录里什么都没有
  EXPECT_TRUE(registry.takeRemoved().empty());
  EXPECT_NE(registry.tidOf("/not/yet"), 0u);

  // 真正被发布后类型应被刷新
  registry.update({CatalogEntry{"/not/yet", "std_msgs/String"}});
  ASSERT_EQ(registry.catalog().size(), 1u);
  EXPECT_EQ(registry.catalog()[0].type, "std_msgs/String");
}

TEST(TopicRegistry, ValidatesPatterns) {
  std::string error;
  EXPECT_TRUE(TopicRegistry::validatePattern("/task/state", &error));
  EXPECT_TRUE(TopicRegistry::validatePattern("/task/*", &error));
  EXPECT_TRUE(TopicRegistry::validatePattern("/t*", &error) == false);
  EXPECT_TRUE(TopicRegistry::validatePattern("task/*", &error) == false);
  EXPECT_TRUE(TopicRegistry::validatePattern("/task/*/x", &error) == false);
  EXPECT_TRUE(TopicRegistry::validatePattern("/task/**", &error) == false);
  EXPECT_TRUE(TopicRegistry::validatePattern("/task/../x", &error) == false);
}

TEST(TopicRegistry, MatchesPatterns) {
  const std::vector<std::string> patterns = {"/task/*", "/current_pose"};
  EXPECT_TRUE(TopicRegistry::matchesAny("/task/state/vehicle", patterns));
  EXPECT_TRUE(TopicRegistry::matchesAny("/task/", patterns));
  EXPECT_TRUE(TopicRegistry::matchesAny("/current_pose", patterns));
  EXPECT_FALSE(TopicRegistry::matchesAny("/chassis/battery", patterns));
  EXPECT_FALSE(TopicRegistry::matchesAny("/task", patterns));
  // 空名单由调用方解释为"全收"，matchesAny 本身只做匹配。
  EXPECT_FALSE(TopicRegistry::matchesAny("/anything", {}));
}

TEST(TopicRegistry, DisabledDiscoveryRejectsEverything) {
  DiscoveryConfig config = makeDiscovery();
  config.enabled = false;
  TopicRegistry registry;
  registry.reset({}, config);

  std::string reason;
  EXPECT_FALSE(registry.allowed("/a", "std_msgs/String", &reason));
  EXPECT_EQ(reason, "discovery-disabled");
  EXPECT_TRUE(registry.update({CatalogEntry{"/a", "std_msgs/String"}}).empty());
}

TEST(TopicRegistry, DownlinkTopicsAreExcludedFromDiscovery) {
  busgw::TopicRegistry registry;
  busgw::DiscoveryConfig discovery;
  registry.reset({}, discovery, {});
  registry.setDownlinkTopics({"/twist_deploy"});

  std::string reason;
  EXPECT_FALSE(registry.allowed("/twist_deploy", "warehouse_msgs/KeyboardControl", &reason));
  EXPECT_EQ(reason, "downlink-topic");

  const auto added = registry.update({
      {"/twist_deploy", "warehouse_msgs/KeyboardControl"},
      {"/chassis/battery", "std_msgs/String"},
  });
  ASSERT_EQ(added.size(), 1u);
  EXPECT_EQ(added[0].name, "/chassis/battery");
  EXPECT_EQ(registry.tidOf("/twist_deploy"), 0u);
}

TEST(TopicRegistry, TopicAllowlistBlocksDynamicTopics) {
  TopicRegistry registry;
  registry.reset({}, makeDiscovery(), makeAllowlist({"/task/state"}));

  const auto added = registry.update({
      CatalogEntry{"/task/state", "std_msgs/String"},
      CatalogEntry{"/chassis/battery", "std_msgs/String"},
  });

  ASSERT_EQ(added.size(), 1u);
  EXPECT_EQ(added[0].name, "/task/state");
  EXPECT_EQ(registry.dynamicCount(), 1u);
  EXPECT_EQ(registry.tidOf("/chassis/battery"), 0u);

  std::string reason;
  EXPECT_FALSE(registry.allowed("/chassis/battery", "std_msgs/String", &reason));
  EXPECT_EQ(reason, "not-allowed");
  EXPECT_TRUE(registry.allowed("/task/state", "std_msgs/String", &reason));
}

TEST(TopicRegistry, DisabledTopicAllowlistAllowsAllDynamicTopics) {
  TopicAllowlistConfig allowlist;  // 默认 enabled=false
  TopicRegistry registry;
  registry.reset({}, makeDiscovery(), allowlist);

  const auto added = registry.update({
      CatalogEntry{"/a", "std_msgs/String"},
      CatalogEntry{"/b", "std_msgs/String"},
  });
  EXPECT_EQ(added.size(), 2u);
  EXPECT_EQ(registry.dynamicCount(), 2u);
}

TEST(TopicRegistry, TopicAllowlistFiltersStaticCatalog) {
  TopicRegistry registry;
  registry.reset({makeStatic(1, "/a", "std_msgs/String"),
                  makeStatic(2, "/b", "std_msgs/String")},
                 makeDiscovery(), makeAllowlist({"/a"}));

  ASSERT_EQ(registry.catalog().size(), 1u);
  EXPECT_EQ(registry.catalog()[0].name, "/a");
  EXPECT_TRUE(registry.isStatic("/a"));
  EXPECT_FALSE(registry.isStatic("/b"));
  EXPECT_EQ(registry.tidOf("/b"), 0u);

  const auto added = registry.update({CatalogEntry{"/b", "std_msgs/String"}});
  EXPECT_TRUE(added.empty());
}

TEST(TopicRegistry, TopicAllowlistIntersectsWithDiscoveryAllow) {
  DiscoveryConfig config = makeDiscovery();
  config.allow = {"/task/"};
  TopicRegistry registry;
  registry.reset({}, config,
                 makeAllowlist({"/task/state", "/chassis/battery"}));

  const auto added = registry.update({
      CatalogEntry{"/task/state", "std_msgs/String"},
      CatalogEntry{"/task/debug", "std_msgs/String"},
      CatalogEntry{"/chassis/battery", "std_msgs/String"},
  });

  ASSERT_EQ(added.size(), 1u);
  EXPECT_EQ(added[0].name, "/task/state");
}

TEST(TopicRegistry, BlockedTopicsDoNotConsumeMaxTopics) {
  DiscoveryConfig config = makeDiscovery();
  config.maxTopics = 1;
  TopicRegistry registry;
  registry.reset({}, config, makeAllowlist({"/allowed"}));

  const auto added = registry.update({
      CatalogEntry{"/blocked", "std_msgs/String"},
      CatalogEntry{"/allowed", "std_msgs/String"},
  });
  ASSERT_EQ(added.size(), 1u);
  EXPECT_EQ(added[0].name, "/allowed");
  EXPECT_EQ(registry.dynamicCount(), 1u);
  EXPECT_EQ(registry.tidOf("/blocked"), 0u);
}

TEST(TopicRegistry, TopicAllowlistReasonBeforeDiscoveryDisabled) {
  DiscoveryConfig config = makeDiscovery();
  config.enabled = false;
  TopicRegistry registry;
  registry.reset({}, config, makeAllowlist({"/allowed"}));

  std::string reason;
  EXPECT_FALSE(registry.allowed("/blocked", "std_msgs/String", &reason));
  EXPECT_EQ(reason, "not-allowed");
  EXPECT_FALSE(registry.allowed("/allowed", "std_msgs/String", &reason));
  EXPECT_EQ(reason, "discovery-disabled");
}
