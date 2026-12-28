#include <gtest/gtest.h>

#include "forklift_perception_console/snapshot_conversion.h"
#include "forklift_perception_console/vehicle_model.h"

using forklift_perception_console::VehicleModel;
using forklift_perception_console::VehicleReference;

TEST(ReferenceResolver, UsesOneVehicleGeometryFormula) {
  VehicleModel model;
  model.length = 1.65;
  model.width = 0.87;
  model.height = 1.5;
  model.rearOverhang = 0.3;
  const auto front = model.referencePoint(VehicleReference::Front);
  const auto rear = model.referencePoint(VehicleReference::Rear);
  const auto left = model.referencePoint(VehicleReference::Left);
  const auto right = model.referencePoint(VehicleReference::Right);
  EXPECT_DOUBLE_EQ(1.35, front.x); EXPECT_DOUBLE_EQ(0.0, front.y); EXPECT_DOUBLE_EQ(0.75, front.z);
  EXPECT_DOUBLE_EQ(-0.3, rear.x); EXPECT_DOUBLE_EQ(0.0, rear.y); EXPECT_DOUBLE_EQ(0.75, rear.z);
  EXPECT_DOUBLE_EQ(0.525, left.x); EXPECT_DOUBLE_EQ(0.435, left.y); EXPECT_DOUBLE_EQ(0.75, left.z);
  EXPECT_DOUBLE_EQ(0.525, right.x); EXPECT_DOUBLE_EQ(-0.435, right.y); EXPECT_DOUBLE_EQ(0.75, right.z);
}

TEST(ReferenceResolver, RearReferenceIsSharedAndOldCustomIsMigrated) {
  VehicleModel model;
  model.vehicleId = "test"; model.length = 1.65; model.width = 0.87;
  model.height = 1.5; model.rearOverhang = 0.3;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot snapshot;
  snapshot.identity.profile_id = "p"; snapshot.identity.profile_version = 2;
  snapshot.body_3d.enabled = true;
  forklift_perception_business::DirectionConfig rear;
  rear.direction = "rear"; rear.enabled = true; rear.reference_point_mode = "custom";
  rear.reference_point_x = -0.33; rear.reference_point_y = 0.0; rear.reference_point_z = 1.0;
  forklift_perception_business::RegionGroupConfig left;
  left.group_id = "rear_left_fork"; left.enabled = true; left.cloud_source = "bleft";
  forklift_perception_business::SafetyBox box;
  box.id = "rear_decel"; box.enabled = true; box.center_x = -3.0; box.center_y = 0.0;
  box.center_z = 0.75; box.length = 2.0; box.width = 1.0; box.height = 1.5;
  left.decel_boxes.push_back(box); rear.groups.push_back(left);
  snapshot.directions.push_back(rear);
  snapshot.body_3d.directions = snapshot.directions;
  const auto profile = forklift_perception_console::protectionProfileFromSnapshot(snapshot, model);
  EXPECT_DOUBLE_EQ(0.0, profile.rearReferenceOffset.x);
  EXPECT_DOUBLE_EQ(-0.3, profile.rearLeftFork.referencePoint.x);
  EXPECT_DOUBLE_EQ(-0.3, profile.rearRightFork.referencePoint.x);
  EXPECT_DOUBLE_EQ(profile.rearLeftFork.referencePoint.x,
                   profile.rearRightFork.referencePoint.x);
  EXPECT_DOUBLE_EQ(-3.0, profile.rearLeftFork.referencePoint.x +
      profile.rearLeftFork.decelBoxes.front().box.x);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
