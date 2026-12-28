#include "forklift_perception_console/snapshot_conversion.h"
#include "forklift_perception_console/display_pointcloud.h"
#include "forklift_perception_console/intrusion_pointcloud.h"
#include "forklift_perception_console/point_cloud_topics.h"
#include "forklift_perception_console/route_attribute_display.h"
#include "forklift_perception_console/status_display.h"
#include "forklift_perception_console/route_path_utils.h"

#include <gtest/gtest.h>

#include <array>
#include <geometry_msgs/PoseStamped.h>
#include <limits>
#include <nav_msgs/Path.h>
#include <pcl_conversions/pcl_conversions.h>
#include <QTemporaryFile>
#include <string>

namespace {

forklift_perception_business::SafetyBox box(
    const std::string& id, double x, double y, double z,
    double length, double width, double height) {
  forklift_perception_business::SafetyBox result;
  result.id = id;
  result.enabled = true;
  result.center_x = x;
  result.center_y = y;
  result.center_z = z;
  result.length = length;
  result.width = width;
  result.height = height;
  return result;
}

forklift_perception_business::Forklift3DProtectionConfigSnapshot snapshot() {
  forklift_perception_business::Forklift3DProtectionConfigSnapshot result;
  result.identity.profile_id = "warehouse_low_speed";
  result.identity.profile_version = 2;
  result.base_frame = "base_link";
  result.sensor_receive_timeout_ms = 2000;
  result.source_timestamp_future_tolerance_ms = 50;
  result.body_3d.enabled = true;
  result.body_3d.clear_ms = 300;
  const std::array<std::string, 4> directions{{
      "front", "rear", "left", "right"}};
  const std::array<std::string, 4> sources{{
      "fused", "main", "left", "bright"}};
  for (std::size_t index = 0; index < directions.size(); ++index) {
    forklift_perception_business::DirectionConfig direction;
    direction.direction = directions[index];
    direction.enabled = index != 2;
    direction.reference_point_mode = "vehicle_model";
    forklift_perception_business::RegionGroupConfig group;
    group.group_id = index == 1 ? "rear_left_fork" : "default";
    group.enabled = true;
    group.cloud_source = sources[index];
    group.decel_boxes.push_back(box(
        directions[index] + "_decel", 1.0 + index, 2.0 + index,
        0.7, 2.0, 1.4, 1.5));
    group.decel_boxes.push_back(box(
        directions[index] + "_decel2", 3.0 + index, 4.0 + index,
        0.8, 1.0, 1.2, 1.4));
    group.stop_boxes.push_back(box(
        directions[index] + "_stop", 0.5 + index, 1.0 + index,
        0.6, 0.8, 1.0, 1.2));
    direction.groups.push_back(group);
    if (index == 1) {
      auto right_group = group;
      right_group.group_id = "rear_right_fork";
      right_group.cloud_source = "bright";
      direction.groups.push_back(right_group);
    }
    result.directions.push_back(direction);
  }
  result.body_3d.directions = result.directions;
  return result;
}

forklift_perception_console::VehicleModel vehicle() {
  forklift_perception_console::VehicleModel result;
  result.vehicleId = "forklift-test";
  result.length = 4.0;
  result.width = 2.0;
  result.height = 2.4;
  result.rearOverhang = 0.5;
  return result;
}

nav_msgs::Path routePath() {
  nav_msgs::Path path;
  for (int x = 0; x <= 2; ++x) {
    geometry_msgs::PoseStamped pose;
    pose.pose.position.x = x;
    path.poses.push_back(pose);
  }
  return path;
}

sensor_msgs::PointCloud2 cloudFromPoints(
    const std::initializer_list<pcl::PointXYZ>& points,
    const std::string& frame = "base_link") {
  pcl::PointCloud<pcl::PointXYZ> cloud;
  for (const auto& point : points) cloud.push_back(point);
  sensor_msgs::PointCloud2 result;
  pcl::toROSMsg(cloud, result);
  result.header.frame_id = frame;
  result.header.stamp = ros::Time(42.0);
  return result;
}

forklift_perception_console::Profile intrusionProfile() {
  forklift_perception_console::Profile profile;
  profile.vehicleId = "forklift-test";
  profile.bodyEnabled = true;
  profile.routeEnabled = false;
  // Keep the test region anchored at base_link origin while exercising the
  // production resolver (vehicle base point plus editable offset).
  profile.frontReferenceOffset = {-3.5, 0.0, -1.2};
  profile.front.decelBoxes.clear();
  profile.front.stopBoxes.clear();
  profile.front.decelBoxes.append({"decel", true,
      {2.0, 2.0, 2.0, 1.0, 0.0, 0.0}});
  profile.rearLeftFork.enabled = false;
  profile.left.enabled = false;
  profile.right.enabled = false;
  return profile;
}

}  // namespace

TEST(PointCloudTopics, FusedSelectionUsesFusionTopic) {
  EXPECT_EQ("/forklift_perception/points_fused",
            forklift_perception_console::pointCloudTopicForSelection("fused")
                .toStdString());
  EXPECT_EQ("/forklift_perception/main/filtered",
            forklift_perception_console::pointCloudTopicForSelection("main")
                .toStdString());
}

TEST(DisplayPointCloud, VoxelDownsamplePreservesHeader) {
  pcl::PointCloud<pcl::PointXYZ> source;
  pcl::PointXYZ point;
  point.x = 0.01F;
  point.y = 0.01F;
  point.z = 0.01F;
  source.push_back(point);
  point.x = 0.02F;
  point.y = 0.02F;
  point.z = 0.02F;
  source.push_back(point);
  point.x = 0.31F;
  point.y = 0.01F;
  point.z = 0.01F;
  source.push_back(point);
  sensor_msgs::PointCloud2 input;
  pcl::toROSMsg(source, input);
  input.header.frame_id = "base_link";
  input.header.stamp = ros::Time(123.0);

  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(forklift_perception_console::downsamplePointCloudForDisplay(
      input, 0.10, &output, &error)) << error;
  EXPECT_LT(output.width * output.height, input.width * input.height);
  EXPECT_EQ(input.header.frame_id, output.header.frame_id);
  EXPECT_EQ(input.header.stamp, output.header.stamp);
}

TEST(DisplayPointCloud, InvalidLeafAndMalformedInputAreRejectedSafely) {
  sensor_msgs::PointCloud2 output;
  std::string error;
  sensor_msgs::PointCloud2 empty;
  ASSERT_TRUE(forklift_perception_console::downsamplePointCloudForDisplay(
      empty, 0.10, &output, &error)) << error;
  EXPECT_EQ(0U, output.width);
  EXPECT_EQ(1U, output.height);

  sensor_msgs::PointCloud2 input;
  input.header.frame_id = "base_link";
  EXPECT_FALSE(forklift_perception_console::downsamplePointCloudForDisplay(
      input, 0.0, &output, &error));
  EXPECT_EQ("DISPLAY_VOXEL_LEAF_INVALID", error);

  input.width = 1;
  input.height = 1;
  input.point_step = 12;
  input.row_step = 12;
  input.data.resize(12, 0);
  EXPECT_FALSE(forklift_perception_console::downsamplePointCloudForDisplay(
      input, 0.10, &output, &error));
  EXPECT_FALSE(error.empty());
}

TEST(IntrusionPointCloud, KeepsOnlyPointsInsideEnabledSafetyBoxes) {
  auto profile = intrusionProfile();
  const sensor_msgs::PointCloud2 input = cloudFromPoints({
      pcl::PointXYZ{1.0F, 0.0F, 0.0F},
      pcl::PointXYZ{3.0F, 0.0F, 0.0F},
      pcl::PointXYZ{1.0F, 2.0F, 0.0F}});
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(forklift_perception_console::filterIntrusionPointCloud(
      input, profile, vehicle(), {}, 0.0, &output, &error)) << error;
  pcl::PointCloud<pcl::PointXYZ> points;
  pcl::fromROSMsg(output, points);
  ASSERT_EQ(1U, points.size());
  EXPECT_FLOAT_EQ(1.0F, points.front().x);
  EXPECT_EQ(input.header.frame_id, output.header.frame_id);
  EXPECT_EQ(input.header.stamp, output.header.stamp);
}

TEST(IntrusionPointCloud, PublishesEmptyCloudWhenNoRegionContainsAPoint) {
  auto profile = intrusionProfile();
  const sensor_msgs::PointCloud2 input = cloudFromPoints({
      pcl::PointXYZ{5.0F, 0.0F, 0.0F}});
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(forklift_perception_console::filterIntrusionPointCloud(
      input, profile, vehicle(), {}, 0.0, &output, &error)) << error;
  EXPECT_EQ(0U, output.width * output.height);
  EXPECT_EQ(input.header.frame_id, output.header.frame_id);
  EXPECT_EQ(input.header.stamp, output.header.stamp);
}

TEST(IntrusionPointCloud, LimitsDisplayPointCountWithoutChangingFrame) {
  auto profile = intrusionProfile();
  const sensor_msgs::PointCloud2 input = cloudFromPoints({
      pcl::PointXYZ{1.0F, 0.0F, 0.0F},
      pcl::PointXYZ{1.1F, 0.0F, 0.0F},
      pcl::PointXYZ{1.2F, 0.0F, 0.0F}});
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(forklift_perception_console::filterIntrusionPointCloud(
      input, profile, vehicle(), {}, 0.0, &output, &error, 1U)) << error;
  EXPECT_EQ(1U, output.width * output.height);
  EXPECT_EQ(input.header.frame_id, output.header.frame_id);
  EXPECT_EQ(input.header.stamp, output.header.stamp);
}

TEST(IntrusionPointCloud, AcceptsRouteStopAndDecelerationRegions) {
  auto profile = intrusionProfile();
  profile.bodyEnabled = false;
  profile.routeEnabled = true;
  profile.startOffset = 0.0;
  profile.routeStop = {2.0, 2.0, 2.0, 0.0, 0.0, 0.0};
  profile.routeDecel = {2.0, 2.0, 2.0, 0.0, 0.0, 0.0};
  const std::vector<forklift_perception_console::IntrusionRoutePoint> route{
      {0.0, 0.0, 0.0, 0.0}, {5.0, 0.0, 0.0, 5.0}};
  const sensor_msgs::PointCloud2 input = cloudFromPoints({
      pcl::PointXYZ{1.0F, 0.0F, 0.0F},
      pcl::PointXYZ{3.0F, 0.0F, 0.0F},
      pcl::PointXYZ{4.5F, 0.0F, 0.0F}});
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(forklift_perception_console::filterIntrusionPointCloud(
      input, profile, vehicle(), route, 0.0, &output, &error)) << error;
  pcl::PointCloud<pcl::PointXYZ> points;
  pcl::fromROSMsg(output, points);
  ASSERT_EQ(2U, points.size());
  EXPECT_FLOAT_EQ(1.0F, points[0].x);
  EXPECT_FLOAT_EQ(3.0F, points[1].x);
}

TEST(IntrusionPointCloud, RejectsCloudOutsideBaseLinkWithoutFallback) {
  auto profile = intrusionProfile();
  const sensor_msgs::PointCloud2 input = cloudFromPoints({
      pcl::PointXYZ{1.0F, 0.0F, 0.0F}}, "map");
  sensor_msgs::PointCloud2 output;
  std::string error;
  EXPECT_FALSE(forklift_perception_console::filterIntrusionPointCloud(
      input, profile, vehicle(), {}, 0.0, &output, &error));
  EXPECT_EQ("DISPLAY_POINTCLOUD_FRAME_INVALID", error);
}

TEST(RoutePathUtils, ExtractsPathPosesAndRejectsInvalidGeometry) {
  std::vector<geometry_msgs::Point> points;
  std::string error;
  const nav_msgs::Path valid = routePath();
  ASSERT_TRUE(forklift_perception_console::extractRoutePathPoints(
      valid, &points, &error)) << error;
  ASSERT_EQ(3U, points.size());
  EXPECT_DOUBLE_EQ(0.0, points.front().x);
  EXPECT_DOUBLE_EQ(2.0, points.back().x);

  nav_msgs::Path empty;
  EXPECT_FALSE(forklift_perception_console::extractRoutePathPoints(
      empty, &points, &error));
  EXPECT_EQ("ROUTE_UNAVAILABLE", error);

  empty.poses.resize(1);
  EXPECT_FALSE(forklift_perception_console::extractRoutePathPoints(
      empty, &points, &error));
  EXPECT_EQ("ROUTE_GEOMETRY_INVALID", error);

  nav_msgs::Path nonFinite = valid;
  nonFinite.poses[1].pose.position.x =
      std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(forklift_perception_console::extractRoutePathPoints(
      nonFinite, &points, &error));
  EXPECT_EQ("ROUTE_GEOMETRY_INVALID", error);
}

TEST(RouteAttributeDisplay, FormatsRouteAndBusinessAttributeStates) {
  forklift_perception_business::RouteAttributeStatus status;
  status.state = "WAITING_ROUTE";
  auto display = forklift_perception_console::formatRouteAttributeStatus(status);
  EXPECT_EQ("等待路线", display.received.toStdString());
  EXPECT_EQ("默认属性", display.accepted.toStdString());
  EXPECT_EQ("等待路线", display.state.toStdString());
  EXPECT_FALSE(display.fault);

  status.received_name.clear();
  status.accepted_name.clear();
  status.state = "APPLIED";
  display = forklift_perception_console::formatRouteAttributeStatus(status);
  EXPECT_EQ("默认属性", display.received.toStdString());
  EXPECT_EQ("默认属性", display.accepted.toStdString());
  EXPECT_EQ("已采用", display.state.toStdString());
  EXPECT_FALSE(display.fault);

  status.received_name = "two";
  status.accepted_name = "one";
  status.state = "MANUAL_APPLIED";
  display = forklift_perception_console::formatRouteAttributeStatus(status);
  EXPECT_EQ("two", display.received.toStdString());
  EXPECT_EQ("one", display.accepted.toStdString());
  EXPECT_EQ("手动提交已采用", display.state.toStdString());
  EXPECT_FALSE(display.fault);

  status.state = "UNMAPPED";
  status.reason = "ROUTE_ATTRIBUTE_UNMAPPED:two";
  display = forklift_perception_console::formatRouteAttributeStatus(status);
  EXPECT_EQ("two", display.received.toStdString());
  EXPECT_EQ("one", display.accepted.toStdString());
  EXPECT_EQ("未映射：ROUTE_ATTRIBUTE_UNMAPPED:two",
            display.state.toStdString());
  EXPECT_TRUE(display.fault);

  status.state = "PUBLISH_FAILED";
  status.reason = "BUILD_FAILED";
  display = forklift_perception_console::formatRouteAttributeStatus(status);
  EXPECT_EQ("发布失败：BUILD_FAILED", display.state.toStdString());
  EXPECT_TRUE(display.fault);
}

TEST(SnapshotConversion, PreservesFourDirectionsSourcesAndBoxes) {
  const auto original = snapshot();
  const auto profile =
      forklift_perception_console::protectionProfileFromSnapshot(
          original, vehicle());
  EXPECT_EQ("warehouse_low_speed", profile.profileId.toStdString());
  EXPECT_EQ(QStringList{"fused"}, profile.front.cloudSources);
  EXPECT_EQ(QStringList{"main"}, profile.rearLeftFork.cloudSources);
  EXPECT_EQ(QStringList{"bright"}, profile.rearRightFork.cloudSources);
  EXPECT_EQ(QStringList{"left"}, profile.left.cloudSources);
  EXPECT_EQ(QStringList{"bright"}, profile.right.cloudSources);
  EXPECT_EQ(2, profile.front.decelBoxes.size());
  EXPECT_FALSE(profile.left.enabled);

  auto round_trip = original;
  forklift_perception_console::applyProfileToProtectionSnapshot(
      profile, vehicle(), &round_trip);
  ASSERT_EQ(original.directions.size(), round_trip.directions.size());
  for (std::size_t index = 0; index < original.directions.size(); ++index) {
    const auto& expected = original.directions[index];
    const auto& actual = round_trip.directions[index];
    EXPECT_EQ(expected.direction, actual.direction);
    EXPECT_EQ(expected.enabled, actual.enabled);
    if (expected.direction == "rear") {
      ASSERT_EQ(2U, actual.groups.size());
      EXPECT_EQ("rear_left_fork", actual.groups[0].group_id);
      EXPECT_EQ("rear_right_fork", actual.groups[1].group_id);
    } else {
      ASSERT_EQ(expected.groups.size(), actual.groups.size());
      EXPECT_EQ(expected.groups.front().cloud_source,
                actual.groups.front().cloud_source);
      EXPECT_EQ(expected.groups.front().group_id,
                actual.groups.front().group_id);
    }
    ASSERT_EQ(expected.groups.front().decel_boxes.size(),
              actual.groups.front().decel_boxes.size());
    ASSERT_EQ(expected.groups.front().stop_boxes.size(),
              actual.groups.front().stop_boxes.size());
    for (std::size_t box_index = 0;
         box_index < expected.groups.front().decel_boxes.size(); ++box_index) {
      EXPECT_EQ(expected.groups.front().decel_boxes[box_index].id,
                actual.groups.front().decel_boxes[box_index].id);
      EXPECT_DOUBLE_EQ(expected.groups.front().decel_boxes[box_index].center_x,
                       actual.groups.front().decel_boxes[box_index].center_x);
      EXPECT_DOUBLE_EQ(expected.groups.front().decel_boxes[box_index].center_y,
                       actual.groups.front().decel_boxes[box_index].center_y);
      EXPECT_DOUBLE_EQ(expected.groups.front().decel_boxes[box_index].center_z,
                       actual.groups.front().decel_boxes[box_index].center_z);
      EXPECT_DOUBLE_EQ(expected.groups.front().decel_boxes[box_index].recommended_speed_kmh,
                       actual.groups.front().decel_boxes[box_index].recommended_speed_kmh);
    }
  }
  EXPECT_EQ(round_trip.directions, round_trip.body_3d.directions);
}

TEST(SnapshotConversion, LegacyCustomReferenceResetsAndOffsetMovesOnlyItsDirection) {
  auto original = snapshot();
  auto& front = original.directions.front();
  front.reference_point_mode = "custom";
  front.reference_point_x = 1.0;
  front.reference_point_y = 2.0;
  front.reference_point_z = 3.0;
  original.body_3d.directions = original.directions;

  auto profile = forklift_perception_console::protectionProfileFromSnapshot(
      original, vehicle());
  const auto expectedFront = vehicle().referencePoint(
      forklift_perception_console::VehicleReference::Front);
  EXPECT_DOUBLE_EQ(expectedFront.x, profile.front.referencePoint.x);
  EXPECT_DOUBLE_EQ(expectedFront.y, profile.front.referencePoint.y);
  EXPECT_DOUBLE_EQ(expectedFront.z, profile.front.referencePoint.z);
  EXPECT_DOUBLE_EQ(0.0, profile.frontReferenceOffset.x);
  EXPECT_DOUBLE_EQ(0.0, profile.frontReferenceOffset.y);
  EXPECT_DOUBLE_EQ(0.0, profile.frontReferenceOffset.z);

  const double originalFrontX =
      original.directions.front().groups.front().decel_boxes.front().center_x;
  const double originalRearX =
      original.directions[1].groups.front().decel_boxes.front().center_x;
  profile.frontReferenceOffset.x += 0.4;
  auto changed = original;
  forklift_perception_console::applyProfileToProtectionSnapshot(
      profile, vehicle(), &changed);
  EXPECT_DOUBLE_EQ(originalFrontX + 0.4,
                   changed.directions.front().groups.front().decel_boxes.front().center_x);
  EXPECT_DOUBLE_EQ(originalRearX,
                   changed.directions[1].groups.front().decel_boxes.front().center_x);
  EXPECT_DOUBLE_EQ(expectedFront.x + 0.4,
                   changed.directions.front().reference_point_x);
  EXPECT_EQ("custom", changed.directions.front().reference_point_mode);
}

TEST(SnapshotConversion, LegacyReferencePointDefaultsToVehicleModel) {
  auto original = snapshot();
  for (auto& direction : original.directions)
    direction.reference_point_mode.clear();
  original.body_3d.directions = original.directions;

  const auto profile = forklift_perception_console::protectionProfileFromSnapshot(
      original, vehicle());
  const auto expected = vehicle().referencePoint(
      forklift_perception_console::VehicleReference::Front);
  EXPECT_DOUBLE_EQ(expected.x, profile.front.referencePoint.x);
  EXPECT_DOUBLE_EQ(expected.y, profile.front.referencePoint.y);
  EXPECT_DOUBLE_EQ(expected.z, profile.front.referencePoint.z);

  auto restored = original;
  forklift_perception_console::applyProfileToProtectionSnapshot(
      profile, vehicle(), &restored);
  for (const auto& direction : restored.directions) {
    EXPECT_EQ("custom", direction.reference_point_mode);
  }
}

TEST(SnapshotConversion, SelectedSourcesGenerateMatchingBackendGroups) {
  auto original = snapshot();
  auto& front = original.directions.front();
  front.groups.front().group_id = "default";
  front.groups.front().cloud_source = "top";
  auto main = front.groups.front();
  main.group_id = "main_group";
  main.cloud_source = "main";
  front.groups.push_back(main);
  original.body_3d.directions = original.directions;

  QString warning;
  auto profile = forklift_perception_console::protectionProfileFromSnapshot(
      original, vehicle(), &warning);
  EXPECT_TRUE(warning.isEmpty());
  EXPECT_EQ((QStringList{"main", "top"}), profile.front.cloudSources);
  auto restored = original;
  forklift_perception_console::applyProfileToProtectionSnapshot(
      profile, vehicle(), &restored);
  ASSERT_EQ(2U, restored.directions.front().groups.size());
  EXPECT_EQ("default", restored.directions.front().groups[0].group_id);
  EXPECT_EQ("main_group", restored.directions.front().groups[1].group_id);
  EXPECT_EQ(restored.directions.front().groups[0].decel_boxes,
            restored.directions.front().groups[1].decel_boxes);
  EXPECT_EQ(restored.directions.front().groups[0].stop_boxes,
            restored.directions.front().groups[1].stop_boxes);
  EXPECT_EQ(restored.directions, restored.body_3d.directions);
}

TEST(SnapshotConversion, HeterogeneousGroupsPreserveIndependentGeometry) {
  auto original = snapshot();
  auto duplicate = original.directions.front().groups.front();
  duplicate.group_id = "other";
  duplicate.cloud_source = "main";
  duplicate.stop_boxes.front().center_x += 0.5;
  original.directions.front().groups.push_back(duplicate);
  QString warning;
  const auto profile = forklift_perception_console::protectionProfileFromSnapshot(
      original, vehicle(), &warning);
  EXPECT_TRUE(warning.isEmpty());
  auto restored = original;
  forklift_perception_console::applyProfileToProtectionSnapshot(profile, vehicle(), &restored);
  EXPECT_EQ(original.directions.front().groups, restored.directions.front().groups);
  EXPECT_DOUBLE_EQ(original.directions.front().groups.front().stop_boxes.front().center_x -
                       profile.front.referencePoint.x,
                   profile.front.stopBoxes.front().box.x);
}

TEST(ProfileModel, RejectsEnabledDirectionWithoutCloudSource) {
  forklift_perception_console::Profile profile;
  profile.front.cloudSources.clear();
  QString error;
  EXPECT_FALSE(forklift_perception_console::ProfileModel::validate(profile, error));
  EXPECT_EQ("front.cloud_sources: 至少选择一个点云来源", error.toStdString());
}

TEST(ProfileModel, PersistsBaseLinkReferencePoint) {
  forklift_perception_console::Profile profile;
  profile.front.referencePoint.x = 1.25;
  profile.front.referencePoint.y = -0.5;
  profile.front.referencePoint.z = 0.75;
  QTemporaryFile file;
  ASSERT_TRUE(file.open());
  QString error;
  ASSERT_TRUE(forklift_perception_console::ProfileModel::saveFile(
      file.fileName(), profile, error)) << error.toStdString();
  forklift_perception_console::Profile loaded;
  ASSERT_TRUE(forklift_perception_console::ProfileModel::loadFile(
      file.fileName(), loaded, error)) << error.toStdString();
  EXPECT_DOUBLE_EQ(1.25, loaded.front.referencePoint.x);
  EXPECT_DOUBLE_EQ(-0.5, loaded.front.referencePoint.y);
  EXPECT_DOUBLE_EQ(0.75, loaded.front.referencePoint.z);
}

TEST(ProfileModel, AllowsDisabledDirectionWithoutSafetyBoxes) {
  forklift_perception_console::Profile profile;
  profile.left.enabled = false;
  profile.left.cloudSources.clear();
  profile.left.decelBoxes.clear();
  profile.left.stopBoxes.clear();
  QString error;
  EXPECT_TRUE(forklift_perception_console::ProfileModel::validate(profile, error))
      << error.toStdString();
}

TEST(ProfileModel, AllowsAnyIndependentDirectionCombination) {
  forklift_perception_console::Profile profile;
  profile.front.enabled = false;
  profile.rearLeftFork.enabled = false;
  profile.right.enabled = false;
  QString error;
  EXPECT_TRUE(forklift_perception_console::ProfileModel::validate(profile, error))
      << error.toStdString();

  profile.left.enabled = false;
  EXPECT_TRUE(forklift_perception_console::ProfileModel::validate(profile, error))
      << error.toStdString();
}

TEST(ProfileModel, DisabledDirectionIgnoresInvalidValues) {
  forklift_perception_console::Profile profile;
  profile.front.enabled = false;
  profile.front.cloudSources = QStringList{QStringLiteral("invalid")};
  profile.front.decelBoxes.clear();
  profile.front.stopBoxes.clear();
  profile.front.decelBoxes.append(forklift_perception_console::NamedBox{
      QStringLiteral("bad"), true,
      forklift_perception_console::BoxConfig{0.0, -1.0, 0.0, 0.0, 0.0, 0.0}});
  QString error;
  EXPECT_TRUE(forklift_perception_console::ProfileModel::validate(profile, error))
      << error.toStdString();
}

TEST(ProfileModel, AllowsIndependentSafetyBoxCategories) {
  forklift_perception_console::Profile profile;
  profile.left.decelBoxes.clear();
  profile.left.stopBoxes.clear();
  QString error;
  EXPECT_TRUE(forklift_perception_console::ProfileModel::validate(profile, error))
      << error.toStdString();
  profile.left.decelBoxes.push_back(
      forklift_perception_console::NamedBox{
          QStringLiteral("decel"), true,
          forklift_perception_console::BoxConfig{1.0, 1.0, 1.0, 0.0, 0.0, 0.0}});
  EXPECT_TRUE(forklift_perception_console::ProfileModel::validate(profile, error))
      << error.toStdString();
  profile.left.decelBoxes.clear();
  profile.left.stopBoxes.push_back(
      forklift_perception_console::NamedBox{
          QStringLiteral("stop"), true,
          forklift_perception_console::BoxConfig{1.0, 1.0, 1.0, 0.0, 0.0, 0.0}});
  EXPECT_TRUE(forklift_perception_console::ProfileModel::validate(profile, error))
      << error.toStdString();
  profile.left.stopBoxes.front().enabled = false;
  EXPECT_TRUE(forklift_perception_console::ProfileModel::validate(profile, error))
      << error.toStdString();
}

TEST(ProfileModel, ReportsMissingSafetyBoxWarningsWithoutRejecting) {
  forklift_perception_console::Profile profile;
  profile.rearLeftFork.stopBoxes.clear();
  QString error;
  EXPECT_TRUE(forklift_perception_console::ProfileModel::validate(profile, error))
      << error.toStdString();
  const auto warnings =
      forklift_perception_console::ProfileModel::missingSafetyBoxWarnings(profile);
  ASSERT_EQ(1, warnings.size());
  EXPECT_EQ("rear.left_fork_tip：缺少启用的停车框", warnings.front().toStdString());
}

TEST(ProfileModel, WarnsWhenRearForkInputsAreShared) {
  forklift_perception_console::Profile profile;
  profile.rearLeftFork.cloudSources = QStringList{"bleft"};
  profile.rearRightFork.cloudSources = QStringList{"bleft"};
  const auto warnings =
      forklift_perception_console::ProfileModel::rearForkInputWarnings(profile);
  ASSERT_EQ(1, warnings.size());
  EXPECT_NE(QString::fromUtf8(warnings.front().toUtf8()).indexOf("bleft"), -1);
}

TEST(SnapshotConversion, KeepsRearForkGroupsIndependent) {
  auto original = snapshot();
  QString warning;
  const auto profile = forklift_perception_console::protectionProfileFromSnapshot(
      original, vehicle(), &warning);
  EXPECT_TRUE(warning.isEmpty());
  auto restored = original;
  forklift_perception_console::applyProfileToProtectionSnapshot(
      profile, vehicle(), &restored);
  ASSERT_EQ(2U, restored.directions[1].groups.size());
  EXPECT_EQ("rear_left_fork", restored.directions[1].groups[0].group_id);
  EXPECT_EQ("rear_right_fork", restored.directions[1].groups[1].group_id);
  EXPECT_EQ("main", restored.directions[1].groups[0].cloud_source);
  EXPECT_EQ("bright", restored.directions[1].groups[1].cloud_source);
  EXPECT_NE(restored.directions[1].groups[0].cloud_source,
            restored.directions[1].groups[1].cloud_source);
}

TEST(ProfileModel, PreservesEmptySafetyCategoryOnYamlRoundTrip) {
  forklift_perception_console::Profile original;
  original.front.stopBoxes.clear();
  original.right.decelBoxes.clear();
  original.right.stopBoxes.clear();

  QTemporaryFile file;
  ASSERT_TRUE(file.open());
  const QString path = file.fileName();
  file.close();
  QString error;
  ASSERT_TRUE(forklift_perception_console::ProfileModel::saveFile(
      path, original, error)) << error.toStdString();

  forklift_perception_console::Profile restored;
  ASSERT_TRUE(forklift_perception_console::ProfileModel::loadFile(
      path, restored, error)) << error.toStdString();
  ASSERT_TRUE(restored.front.stopBoxes.isEmpty());
  EXPECT_TRUE(restored.right.decelBoxes.isEmpty());
  EXPECT_TRUE(restored.right.stopBoxes.isEmpty());
}

TEST(ProfileModel, ReportsInvalidBoxField) {
  forklift_perception_console::Profile profile;
  profile.left.decelBoxes[0].box.length = 0.0;
  QString error;
  EXPECT_FALSE(forklift_perception_console::ProfileModel::validate(profile, error));
  EXPECT_EQ("left.decel.decel.length: 必须为有限正数", error.toStdString());
}

TEST(ProfileModel, ReportsNonFiniteOffset) {
  forklift_perception_console::Profile profile;
  profile.right.stopBoxes[0].box.y = std::numeric_limits<double>::quiet_NaN();
  QString error;
  EXPECT_FALSE(forklift_perception_console::ProfileModel::validate(profile, error));
  EXPECT_EQ("right.stop.stop.offset: 必须为有限数", error.toStdString());
}

TEST(SnapshotConversion, PreservesRouteEvaluatorParameters) {
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot original;
  original.enabled = true;
  original.start_offset_m = 0.4;
  original.input_timeout_ms = 2000;
  original.vehicle_status_timeout_ms = 2000;
  original.source_timestamp_future_tolerance_ms = 40;
  original.clear_ms = 250;
  original.stop_zone.length = 1.5;
  original.stop_zone.width = 0.8;
  original.stop_zone.height = 2.0;
  original.stop_zone.offset_y = 0.1;
  original.stop_zone.offset_z = 1.0;
  original.decel_zone.length = 3.5;
  original.decel_zone.width = 1.0;
  original.decel_zone.height = 2.2;
  original.decel_zone.offset_y = -0.2;
  original.decel_zone.offset_z = 1.1;
  forklift_perception_console::Profile profile;
  forklift_perception_console::applyEvaluatorSnapshotToProfile(
      original, &profile);
  auto round_trip = original;
  forklift_perception_console::applyProfileToEvaluatorSnapshot(
      profile, &round_trip);
  EXPECT_EQ(original.enabled, round_trip.enabled);
  EXPECT_EQ(original.input_timeout_ms, round_trip.input_timeout_ms);
  EXPECT_EQ(original.vehicle_status_timeout_ms, round_trip.vehicle_status_timeout_ms);
  EXPECT_DOUBLE_EQ(original.start_offset_m, round_trip.start_offset_m);

  for (const uint32_t timeout_ms : {2000u, 5000u, 10000u}) {
    auto timeout_snapshot = original;
    timeout_snapshot.input_timeout_ms = timeout_ms;
    timeout_snapshot.vehicle_status_timeout_ms = timeout_ms;
    forklift_perception_console::applyEvaluatorSnapshotToProfile(
        timeout_snapshot, &profile);
    auto timeout_round_trip = timeout_snapshot;
    forklift_perception_console::applyProfileToEvaluatorSnapshot(
        profile, &timeout_round_trip);
    EXPECT_EQ(timeout_ms, timeout_round_trip.input_timeout_ms);
    EXPECT_EQ(timeout_ms, timeout_round_trip.vehicle_status_timeout_ms);
  }
  EXPECT_DOUBLE_EQ(original.stop_zone.length, round_trip.stop_zone.length);
  EXPECT_DOUBLE_EQ(original.stop_zone.width, round_trip.stop_zone.width);
  EXPECT_DOUBLE_EQ(original.stop_zone.offset_y, round_trip.stop_zone.offset_y);
  EXPECT_DOUBLE_EQ(original.decel_zone.length, round_trip.decel_zone.length);
  EXPECT_DOUBLE_EQ(original.decel_zone.offset_z, round_trip.decel_zone.offset_z);
}

TEST(StatusDisplay, AcceptsKnownReadableStates) {
  EXPECT_TRUE(forklift_perception_console::isKnownSafetyLevel("CLEAR"));
  EXPECT_TRUE(forklift_perception_console::isKnownSafetyLevel("STOP"));
  EXPECT_TRUE(forklift_perception_console::isHealthyProtectionInput(
      "CLEAR", "HEALTH_OK", "ACTION_NONE", true));
  EXPECT_TRUE(forklift_perception_console::isHealthyProtectionInput(
      "DECELERATE", "HEALTH_DEGRADED", "ACTION_DECELERATE", true));
  EXPECT_TRUE(forklift_perception_console::isActiveRegionLevel("STOP"));
  EXPECT_TRUE(forklift_perception_console::isActiveRegionLevel("DECELERATE"));
  EXPECT_TRUE(forklift_perception_console::isAbnormalRegionLevel("UNKNOWN"));
}

TEST(StatusDisplay, UnknownValuesAreNotTreatedAsHealthyOrActive) {
  EXPECT_FALSE(forklift_perception_console::isKnownSafetyLevel("3"));
  EXPECT_FALSE(forklift_perception_console::isHealthyProtectionInput(
      "CLEAR", "UNRECOGNIZED", "ACTION_NONE", true));
  EXPECT_FALSE(forklift_perception_console::isHealthyProtectionInput(
      "3", "HEALTH_OK", "ACTION_NONE", true));
  EXPECT_FALSE(forklift_perception_console::isHealthyProtectionInput(
      "CLEAR", "HEALTH_OK", "2", true));
  EXPECT_FALSE(forklift_perception_console::isHealthyProtectionInput(
      "CLEAR", "HEALTH_OK", "ACTION_NONE", false));
  EXPECT_FALSE(forklift_perception_console::isActiveRegionLevel("UNRECOGNIZED"));
  EXPECT_TRUE(forklift_perception_console::isAbnormalRegionLevel(
      "UNRECOGNIZED"));
  EXPECT_FALSE(forklift_perception_console::isAbnormalRegionLevel("CLEAR"));
}

// 独立几何和运行追加组均不能被固定叉臂 UI 截断。 / Distinct and composed groups must survive conversion.
TEST(SnapshotConversion, PreservesUnknownRearGroupsAndGroupEnableState) {
  auto original = snapshot();
  auto extra = original.directions[1].groups.front();
  extra.group_id = "rotation__rear_bumper";
  extra.cloud_source = "top";
  extra.stop_boxes.front().id = "bumper_stop";
  extra.stop_boxes.front().center_x = -3.2;
  extra.enabled = false;
  original.directions[1].groups.push_back(extra);
  auto profile = forklift_perception_console::protectionProfileFromSnapshot(original, vehicle());
  ASSERT_EQ(3, profile.directionGroups[1].groups.size());
  auto restored = original;
  forklift_perception_console::applyProfileToProtectionSnapshot(profile, vehicle(), &restored);
  EXPECT_EQ(original.directions[1].groups, restored.directions[1].groups);
  profile.directionGroups[1].groups[2].zone.enabled = true;
  forklift_perception_console::applyProfileToProtectionSnapshot(profile, vehicle(), &restored);
  EXPECT_TRUE(restored.directions[1].groups[2].enabled);
  EXPECT_FALSE(restored.directions[1].groups[0].stop_boxes.empty());
}

TEST(ProfileModel, TrueGroupsAndConditionMetadataSurviveStandaloneYaml) {
  auto profile = forklift_perception_console::protectionProfileFromSnapshot(snapshot(), vehicle());
  profile.profileId = "special_rotation";
  profile.suiteMetadata.suite_kind = "rotation";
  profile.suiteMetadata.condition_enabled = true;
  profile.suiteMetadata.affected_directions = {"rear", "left"};
  profile.suiteMetadata.pickup_distance_threshold_m = 0.7;
  profile.directionGroups[1].groups[0].zone.stopBoxes.front().box.x = -8.0;
  profile.directionGroups[2].enabled = true;
  QTemporaryFile file; ASSERT_TRUE(file.open()); file.close();
  QString error;
  ASSERT_TRUE(forklift_perception_console::ProfileModel::saveFile(file.fileName(), profile, error)) << error.toStdString();
  forklift_perception_console::Profile restored;
  ASSERT_TRUE(forklift_perception_console::ProfileModel::loadFile(file.fileName(), restored, error)) << error.toStdString();
  ASSERT_EQ(profile.directionGroups.size(), restored.directionGroups.size());
  EXPECT_EQ("rotation", restored.suiteMetadata.suite_kind);
  EXPECT_TRUE(restored.suiteMetadata.condition_enabled);
  EXPECT_EQ(profile.suiteMetadata.affected_directions, restored.suiteMetadata.affected_directions);
  EXPECT_DOUBLE_EQ(0.7, restored.suiteMetadata.pickup_distance_threshold_m);
  bool foundRear = false;
  for (const auto& direction : restored.directionGroups) if (direction.direction == "rear") {
    foundRear = true;
    ASSERT_EQ(2, direction.groups.size());
    EXPECT_DOUBLE_EQ(-8.0, direction.groups[0].zone.stopBoxes.front().box.x);
  }
  EXPECT_TRUE(foundRear);
}

TEST(ProfileModel, EnabledConditionRejectsEmptyOrDisabledAffectedDirections) {
  auto profile = forklift_perception_console::protectionProfileFromSnapshot(snapshot(), vehicle());
  profile.profileId = "special_rotation";
  profile.suiteMetadata.condition_enabled = true;
  profile.suiteMetadata.affected_directions = {"left"};
  QString error;
  EXPECT_FALSE(forklift_perception_console::ProfileModel::validate(profile, error));
  EXPECT_TRUE(error.contains(QStringLiteral("至少包含一个启用框")));
  profile.suiteMetadata.affected_directions = {"rear"};
  EXPECT_TRUE(forklift_perception_console::ProfileModel::validate(profile, error));
  profile.suiteMetadata.affected_directions.clear();
  EXPECT_FALSE(forklift_perception_console::ProfileModel::validate(profile, error));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
