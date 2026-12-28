#include <gtest/gtest.h>

#include "forklift_perception_console/display_pointcloud.h"
#include "forklift_perception_console/intrusion_pointcloud.h"

#include <limits>

namespace forklift_perception_console {
namespace {

sensor_msgs::PointCloud2 cloud(const pcl::PointCloud<pcl::PointXYZ>& points) {
  sensor_msgs::PointCloud2 result;
  pcl::toROSMsg(points, result);
  result.header.frame_id = "base_link";
  result.header.stamp = ros::Time(123, 456);
  return result;
}

Profile regionProfile() {
  Profile profile;
  profile.bodyEnabled = true;
  profile.routeEnabled = false;
  profile.front.enabled = true;
  profile.rearLeftFork.enabled = false;
  profile.rearRightFork.enabled = false;
  profile.left.enabled = false;
  profile.right.enabled = false;
  profile.front.stopBoxes.clear();
  profile.front.decelBoxes.clear();
  return profile;
}

void addBox(Profile* profile, const QString& name, double center, double length) {
  NamedBox box;
  box.key = name;
  box.enabled = true;
  box.box = {length, 2.0, 2.0, center, 0.0, 0.0};
  profile->front.stopBoxes.push_back(box);
}

TEST(DisplaySampling, BothStreamsUseTheSameVoxelSelectionAndHeader) {
  pcl::PointCloud<pcl::PointXYZ> points;
  points.push_back(pcl::PointXYZ{0.01F, 0.01F, 0.01F});
  points.push_back(pcl::PointXYZ{0.02F, 0.02F, 0.02F});
  points.push_back(pcl::PointXYZ{0.21F, 0.01F, 0.01F});
  points.push_back(pcl::PointXYZ{0.22F, 0.02F, 0.02F});
  auto input = cloud(points);
  auto profile = regionProfile();
  VehicleModel vehicle;
  const auto reference = resolveProfileReference(profile, vehicle, VehicleReference::Front);
  addBox(&profile, "all", -reference.x + 0.2, 2.0);
  sensor_msgs::PointCloud2 full, intrusion;
  std::string error;
  ASSERT_TRUE(downsamplePointCloudForDisplay(input, 0.10, &full, &error, 100U)) << error;
  ASSERT_TRUE(filterIntrusionPointCloud(input, profile, vehicle, {}, 0.0,
                                        &intrusion, &error, 100U, 0.10)) << error;
  EXPECT_EQ(2U, full.width);
  EXPECT_EQ(full.data, intrusion.data);
  EXPECT_EQ(input.header, full.header);
  EXPECT_EQ(input.header, intrusion.header);
  ASSERT_TRUE(downsamplePointCloudForDisplay(input, 0.50, &full, &error, 100U)) << error;
  EXPECT_EQ(1U, full.width);
}

TEST(DisplaySampling, FullCloudUsesStrictPointBudgetAndRetainsFarPoints) {
  pcl::PointCloud<pcl::PointXYZ> points;
  for (int index = 0; index < 1000; ++index)
    points.push_back(pcl::PointXYZ{10.0F + index * 0.2F, 0.0F, 0.0F});
  sensor_msgs::PointCloud2 output;
  std::string error;
  const auto input = cloud(points);
  ASSERT_TRUE(downsamplePointCloudForDisplay(input, 0.10, &output, &error, 17U)) << error;
  EXPECT_EQ(17U, output.width);
  pcl::PointCloud<pcl::PointXYZ> sampled;
  pcl::fromROSMsg(output, sampled);
  EXPECT_GT(sampled.front().x, 5.0F);
  EXPECT_GT(sampled.back().x, 100.0F);
  EXPECT_EQ(input.header, output.header);
}

TEST(DisplaySampling, RegionClassificationPrecedesVoxelsAndKeepsEveryHit) {
  auto profile = regionProfile();
  VehicleModel vehicle;
  const auto reference = resolveProfileReference(profile, vehicle, VehicleReference::Front);
  addBox(&profile, "left", -reference.x + 0.02, 0.02);
  addBox(&profile, "right", -reference.x + 0.08, 0.02);
  pcl::PointCloud<pcl::PointXYZ> points;
  points.push_back(pcl::PointXYZ{0.05F, 0.0F, 0.0F});  // 两框外同体素点。 / Outside both boxes.
  points.push_back(pcl::PointXYZ{0.02F, 0.0F, 0.0F});
  points.push_back(pcl::PointXYZ{0.08F, 0.0F, 0.0F});
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(filterIntrusionPointCloud(cloud(points), profile, vehicle, {}, 0.0,
                                        &output, &error, 1U, 1.0)) << error;
  pcl::PointCloud<pcl::PointXYZ> sampled;
  pcl::fromROSMsg(output, sampled);
  ASSERT_EQ(2U, sampled.size());  // 区域代表点优先于预算。 / Representatives outrank the display budget.
  EXPECT_FLOAT_EQ(0.02F, sampled[0].x);
  EXPECT_FLOAT_EQ(0.08F, sampled[1].x);
}

TEST(DisplaySampling, EmptyMalformedAndNonfiniteInputsDoNotRetainPreviousCloud) {
  pcl::PointCloud<pcl::PointXYZ> points;
  points.push_back(pcl::PointXYZ{0.1F, 0.2F, 0.3F});
  points.push_back(pcl::PointXYZ{std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F});
  sensor_msgs::PointCloud2 output;
  std::string error;
  ASSERT_TRUE(downsamplePointCloudForDisplay(cloud(points), 0.1, &output, &error, 10U));
  EXPECT_EQ(1U, output.width);
  const auto empty = cloud({});
  ASSERT_TRUE(downsamplePointCloudForDisplay(empty, 0.1, &output, &error, 10U));
  EXPECT_EQ(0U, output.width);
  EXPECT_EQ(1U, output.height);
  EXPECT_TRUE(output.data.empty());
  EXPECT_EQ(empty.header, output.header);
  auto malformed = cloud(points);
  malformed.data.clear();
  EXPECT_FALSE(downsamplePointCloudForDisplay(malformed, 0.1, &output, &error, 10U));
  EXPECT_TRUE(output.data.empty());
  EXPECT_EQ(malformed.header, output.header);
  EXPECT_FALSE(downsamplePointCloudForDisplay(empty, 0.0, &output, &error, 10U));
  EXPECT_EQ("DISPLAY_VOXEL_LEAF_INVALID", error);
}

}  // namespace
}  // namespace forklift_perception_console

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
