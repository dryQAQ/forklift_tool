#include <gtest/gtest.h>

#include "forklift_perception_console/calibration_intrusion.h"

#include <boost/make_shared.hpp>

#include <initializer_list>
#include <limits>

namespace forklift_perception_console {
namespace {

// 构造不启用任何区域的基线，测试逐项启用。 / Build a baseline with every region disabled.
Profile emptyProfile() {
  Profile result;
  result.bodyEnabled = true;
  result.routeEnabled = false;
  result.front.enabled = false;
  result.rearLeftFork.enabled = false;
  result.rearRightFork.enabled = false;
  result.left.enabled = false;
  result.right.enabled = false;
  return result;
}

// 创建已标定消息及接收新鲜度，输入坐标不作外参变换。
// Create calibrated input and freshness flags, without changing point coordinates.
CalibrationIntrusionFrame frame(
    std::set<std::string> ids, std::initializer_list<pcl::PointXYZ> points,
    std::uint32_t seconds = 12U, bool body_fresh = true, bool route_fresh = true) {
  pcl::PointCloud<pcl::PointXYZ> source;
  for (const auto& point : points) source.push_back(point);
  auto cloud = boost::make_shared<sensor_msgs::PointCloud2>();
  pcl::toROSMsg(source, *cloud);
  cloud->header.frame_id = "base_link";
  cloud->header.stamp = ros::Time(seconds, 34U);
  return CalibrationIntrusionFrame{std::move(ids), cloud, body_fresh, route_fresh};
}

// 加入带明确来源的单组，默认关闭旧版框。 / Add an authoritative group with explicit sources.
void addGroup(Profile* profile, const QString& direction, const QStringList& sources,
              const std::initializer_list<BoxConfig>& boxes) {
  DirectionGroups entry;
  entry.direction = direction;
  RegionGroup group;
  group.id = QStringLiteral("test_group");
  group.zone.cloudSources = sources;
  group.zone.stopBoxes.clear();
  group.zone.decelBoxes.clear();
  std::size_t index = 0U;
  for (const auto& geometry : boxes) {
    NamedBox box;
    box.key = QString::number(index++);
    box.box = geometry;
    group.zone.stopBoxes.push_back(box);
  }
  entry.groups.push_back(group);
  profile->directionGroups.push_back(entry);
}

// 解码测试输出以检查真实点与坐标。 / Decode output to check original points and positions.
pcl::PointCloud<pcl::PointXYZ> points(const sensor_msgs::PointCloud2& cloud) {
  pcl::PointCloud<pcl::PointXYZ> result;
  pcl::fromROSMsg(cloud, result);
  return result;
}

TEST(CalibrationIntrusion, RearIndependentSensorIsVisibleAndWrongSourcesAreExcluded) {
  auto profile = emptyProfile();
  addGroup(&profile, "rear", {"bleft"}, {{2.0, 2.0, 2.0, -2.0, 0.0, 0.0}});
  const auto rear = frame({"bleft"}, {{-2.1F, 0.0F, 0.0F}}, 8U);
  const auto wrong = frame({"bright"}, {{-2.2F, 0.0F, 0.0F}}, 99U);
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({wrong, rear}, {"main"},
      profile, emptyProfile(), {}, {}, 0.0, &output, &error));
  ASSERT_EQ(1U, output.width);
  EXPECT_FLOAT_EQ(-2.1F, points(output).front().x);
  EXPECT_EQ(rear.cloud->header.stamp, output.header.stamp);
  EXPECT_EQ("base_link", output.header.frame_id);
}

TEST(CalibrationIntrusion, MultipleSourcesAndTopicAliasesDoNotDuplicateOverlappingHits) {
  auto profile = emptyProfile();
  const BoxConfig region{2.0, 2.0, 2.0, 0.0, 0.0, 0.0};
  addGroup(&profile, "front", {"left", "top"}, {region, region});
  const auto aliased = frame({"left", "top"}, {{0.10F, 0.0F, 0.0F}});
  const auto top = frame({"top"}, {{0.30F, 0.0F, 0.0F}}, 20U);
  const auto wrong = frame({"right"}, {{0.60F, 0.0F, 0.0F}}, 100U);
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({aliased, top, wrong}, {},
      profile, emptyProfile(), {}, {}, 0.0, &output, &error, 100U, 0.01));
  const auto result = points(output);
  ASSERT_EQ(2U, result.size());
  EXPECT_FLOAT_EQ(0.10F, result[0].x);
  EXPECT_FLOAT_EQ(0.30F, result[1].x);
  EXPECT_EQ(top.cloud->header.stamp, output.header.stamp);
}

TEST(CalibrationIntrusion, LegacyFusedSourceExpandsOnlyTheActiveFusionMembers) {
  auto profile = emptyProfile();
  addGroup(&profile, "front", {"fused"}, {{2.0, 2.0, 2.0, 0.0, 0.0, 0.0}});
  const auto main = frame({"main"}, {{0.2F, 0.0F, 0.0F}});
  const auto rear = frame({"bleft"}, {{0.4F, 0.0F, 0.0F}}, 90U);
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({rear, main}, {"main", "top"},
      profile, emptyProfile(), {}, {}, 0.0, &output, &error));
  ASSERT_EQ(1U, output.width);
  EXPECT_FLOAT_EQ(0.2F, points(output).front().x);
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({main}, {},
      profile, emptyProfile(), {}, {}, 0.0, &output, &error));
  EXPECT_EQ(0U, output.width);
  EXPECT_EQ(ros::Time(0), output.header.stamp);
}

TEST(CalibrationIntrusion, InvalidMembersAreIsolatedAndAllMissingClearsTheOutput) {
  auto profile = emptyProfile();
  addGroup(&profile, "front", {"main", "top", "left", "right"},
      {{2.0, 2.0, 2.0, 0.0, 0.0, 0.0}});
  const auto valid = frame({"main"}, {{0.2F, 0.0F, 0.0F},
      {std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F}}, 3U);
  auto malformed = frame({"top"}, {{0.4F, 0.0F, 0.0F}}, 50U);
  auto bad_layout = boost::make_shared<sensor_msgs::PointCloud2>(*malformed.cloud);
  bad_layout->data.clear();
  malformed.cloud = bad_layout;
  auto wrong_frame = frame({"left"}, {{0.6F, 0.0F, 0.0F}}, 60U);
  auto map_cloud = boost::make_shared<sensor_msgs::PointCloud2>(*wrong_frame.cloud);
  map_cloud->header.frame_id = "map";
  wrong_frame.cloud = map_cloud;
  CalibrationIntrusionFrame missing;
  missing.sensor_ids = {"right"};
  missing.body_fresh = true;
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({malformed, wrong_frame, missing, valid}, {},
      profile, emptyProfile(), {}, {}, 0.0, &output, &error));
  ASSERT_EQ(1U, output.width);
  EXPECT_EQ(valid.cloud->header.stamp, output.header.stamp);
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({malformed, wrong_frame, missing}, {},
      profile, emptyProfile(), {}, {}, 0.0, &output, &error));
  EXPECT_EQ(0U, output.width);
  EXPECT_EQ(1U, output.height);
  EXPECT_TRUE(output.data.empty());
  EXPECT_EQ("base_link", output.header.frame_id);
  EXPECT_EQ(ros::Time(0), output.header.stamp);
  EXPECT_TRUE(error.empty());
  const auto empty = frame({"main"}, {}, 70U);
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({empty}, {},
      profile, emptyProfile(), {}, {}, 0.0, &output, &error));
  EXPECT_EQ(empty.cloud->header.stamp, output.header.stamp);
}

TEST(CalibrationIntrusion, BodyAndRouteFreshnessAreIndependentAndRouteUsesFusionMembers) {
  auto body = emptyProfile();
  addGroup(&body, "front", {"main"}, {{0.5, 1.0, 1.0, 0.5, 0.0, 0.0}});
  auto route_profile = emptyProfile();
  route_profile.routeEnabled = true;
  route_profile.startOffset = 2.0;
  route_profile.routeStop = {1.0, 1.0, 1.0, 0.0, 0.0, 0.0};
  route_profile.routeDecel = route_profile.routeStop;
  const std::vector<IntrusionRoutePoint> route{{0.0, 0.0, 0.0, 0.0},
      {4.0, 0.0, 0.0, 4.0}};
  auto source = frame({"main"}, {{0.5F, 0.0F, 0.0F}, {2.5F, 0.0F, 0.0F}}, 1U,
      true, false);
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({source}, {"main"}, body,
      route_profile, {}, route, 0.0, &output, &error));
  ASSERT_EQ(1U, output.width);
  EXPECT_FLOAT_EQ(0.5F, points(output).front().x);
  source.body_fresh = false;
  source.route_fresh = true;
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({source}, {"main"}, body,
      route_profile, {}, route, 0.0, &output, &error));
  ASSERT_EQ(1U, output.width);
  EXPECT_FLOAT_EQ(2.5F, points(output).front().x);
  source.sensor_ids = {"bleft"};
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({source}, {"main"}, body,
      route_profile, {}, route, 0.0, &output, &error));
  EXPECT_EQ(0U, output.width);
  source.sensor_ids = {"main"};
  source.route_fresh = false;
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({source}, {"main"}, body,
      route_profile, {}, route, 0.0, &output, &error));
  EXPECT_EQ(0U, output.width);
}

TEST(CalibrationIntrusion, GlobalRegionRepresentativesSurviveSharedVoxelsAndBudget) {
  auto profile = emptyProfile();
  addGroup(&profile, "front", {"left"}, {{0.02, 1.0, 1.0, 0.02, 0.0, 0.0}});
  addGroup(&profile, "front", {"right"}, {{0.02, 1.0, 1.0, 0.08, 0.0, 0.0}});
  const auto left = frame({"left"}, {{0.08F, 0.0F, 0.0F}, {0.02F, 0.0F, 0.0F}});
  const auto right = frame({"right"}, {{0.02F, 0.0F, 0.0F}, {0.08F, 0.0F, 0.0F}});
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({left, right}, {}, profile,
      emptyProfile(), {}, {}, 0.0, &output, &error, 1U, 1.0));
  const auto result = points(output);
  ASSERT_EQ(2U, result.size());
  EXPECT_FLOAT_EQ(0.02F, result[0].x);
  EXPECT_FLOAT_EQ(0.08F, result[1].x);
}

TEST(CalibrationIntrusion, PointBudgetAndRegionRepresentationAreGlobalAcrossSources) {
  auto profile = emptyProfile();
  addGroup(&profile, "front", {"left", "right"}, {{10.0, 2.0, 2.0, 0.0, 0.0, 0.0}});
  std::vector<CalibrationIntrusionFrame> sources;
  for (const std::string& name : {std::string("left"), std::string("right")}) {
    auto input = frame({name}, {});
    pcl::PointCloud<pcl::PointXYZ> all;
    for (int index = 0; index < 100; ++index)
      all.push_back(pcl::PointXYZ{-4.5F + index * 0.09F,
          name == "left" ? -0.5F : 0.5F, 0.0F});
    auto message = boost::make_shared<sensor_msgs::PointCloud2>();
    pcl::toROSMsg(all, *message);
    message->header = input.cloud->header;
    input.cloud = message;
    sources.push_back(input);
  }
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud(sources, {}, profile,
      emptyProfile(), {}, {}, 0.0, &output, &error, 7U, 0.01));
  EXPECT_EQ(7U, output.width);
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud(sources, {}, profile,
      emptyProfile(), {}, {}, 0.0, &output, &error, 1U, 0.01));
  EXPECT_EQ(1U, output.width);  // 同一全局框不为每个传感器额外保留点。 / One global box representative.
}

TEST(CalibrationIntrusion, AuthoritativeGroupsAndLegacyRearSwitchHonorEveryEnableLevel) {
  auto profile = emptyProfile();
  profile.rearEnabled = false;
  profile.front.enabled = true;
  profile.front.cloudSources = QStringList{QStringLiteral("bleft")};
  profile.front.stopBoxes[0].box = {2.0, 2.0, 2.0, 0.0, 0.0, 0.0};
  addGroup(&profile, "rear", {"bleft"}, {{2.0, 2.0, 2.0, 0.0, 0.0, 0.0}});
  auto& direction = profile.directionGroups.front();
  const auto source = frame({"bleft"}, {{0.2F, 0.0F, 0.0F}});
  sensor_msgs::PointCloud2 output;
  std::string error;
  const auto check = [&](std::uint32_t count) {
    ASSERT_TRUE(filterCalibrationIntrusionPointCloud({source}, {}, profile,
        emptyProfile(), {}, {}, 0.0, &output, &error));
    EXPECT_EQ(count, output.width);
  };
  direction.enabled = false;
  check(0U);
  direction.enabled = true;
  direction.groups[0].zone.enabled = false;
  check(0U);
  direction.groups[0].zone.enabled = true;
  direction.groups[0].zone.stopBoxes[0].enabled = false;
  check(0U);
  direction.groups[0].zone.stopBoxes[0].enabled = true;
  check(1U);  // 权威方向开关优先于旧版 rearEnabled。 / Groups replace legacy switches.
  direction.direction = "unknown";
  check(0U);
  profile.directionGroups.clear();
  profile.front.enabled = false;
  profile.rearLeftFork = profile.front;
  profile.rearLeftFork.enabled = true;
  check(0U);
  profile.rearEnabled = true;
  check(1U);
  profile.bodyEnabled = false;
  check(0U);
}

TEST(CalibrationIntrusion, CalibratedCoordinatesAndGroundArePreservedWithinPreviewBounds) {
  auto profile = emptyProfile();
  VehicleModel vehicle;
  vehicle.length = 3.0;
  vehicle.width = 2.0;
  vehicle.height = 2.0;
  vehicle.rearOverhang = 0.5;
  profile.rearReferenceOffset = {0.1, 0.0, -1.0};
  addGroup(&profile, "rear", {"bleft"}, {{6.0, 2.0, 2.0, -3.0, 0.0, -0.1}});
  const auto source = frame({"bleft"}, {{-3.4F, 0.0F, -0.1F},
      {-5.1F, 0.0F, -0.1F}, {-3.4F, 5.1F, -0.1F}});
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({source}, {}, profile,
      emptyProfile(), vehicle, {}, 0.0, &output, &error));
  const auto result = points(output);
  ASSERT_EQ(1U, result.size());
  EXPECT_FLOAT_EQ(-3.4F, result.front().x);
  EXPECT_FLOAT_EQ(-0.1F, result.front().z);
}

TEST(CalibrationIntrusion, EmptySourcesAndInvalidSamplingParametersCannotKeepOldCloud) {
  auto profile = emptyProfile();
  addGroup(&profile, "front", {"main"}, {{2.0, 2.0, 2.0, 0.0, 0.0, 0.0}});
  const auto source = frame({"main"}, {{0.2F, 0.0F, 0.0F}});
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({source}, {}, profile,
      emptyProfile(), {}, {}, 0.0, &output, &error));
  EXPECT_EQ(1U, output.width);
  ASSERT_FALSE(filterCalibrationIntrusionPointCloud({source}, {}, profile,
      emptyProfile(), {}, {}, 0.0, &output, &error, 1U, 0.0));
  EXPECT_TRUE(output.data.empty());
  EXPECT_EQ("DISPLAY_VOXEL_LEAF_INVALID", error);
  EXPECT_EQ("base_link", output.header.frame_id);
  profile.directionGroups[0].groups[0].zone.cloudSources.clear();
  ASSERT_TRUE(filterCalibrationIntrusionPointCloud({source}, {"main"}, profile,
      emptyProfile(), {}, {}, 0.0, &output, &error));
  EXPECT_EQ(0U, output.width);
}

}  // namespace
}  // namespace forklift_perception_console

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
