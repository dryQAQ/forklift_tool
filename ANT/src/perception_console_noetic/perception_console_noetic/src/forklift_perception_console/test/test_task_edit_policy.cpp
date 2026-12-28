#include <gtest/gtest.h>

#include "forklift_perception_console/task_edit_policy.h"

using forklift_perception_console::TaskEditPolicy;
namespace {
const TaskEditPolicy::TimePoint kStart{};
const std::chrono::milliseconds kTimeout(2000);
}  // namespace

TEST(TaskEditPolicy, MissingAndUnknownVehicleStatesLockEditing) {
  TaskEditPolicy policy;
  EXPECT_FALSE(policy.tokenValid(policy.token(), kStart));
  policy.start(kTimeout);
  EXPECT_FALSE(policy.tokenValid(policy.token(), kStart));
  for (const int state : {-1, 0, 2, 13, 127}) {
    policy.observe(state, "空闲", kStart);
    EXPECT_FALSE(policy.snapshot(kStart).editable) << state;
  }
}

TEST(TaskEditPolicy, ExplicitFreshIdleAllowsEditing) {
  TaskEditPolicy policy;
  policy.start(kTimeout);
  policy.observe(1, "运行", kStart);
  EXPECT_TRUE(policy.snapshot(kStart).editable);
  EXPECT_TRUE(policy.tokenValid(policy.token(), kStart));
  EXPECT_FALSE(policy.observe(1, "空闲", kStart + std::chrono::milliseconds(1)));
  EXPECT_TRUE(policy.snapshot(kStart + std::chrono::milliseconds(1)).editable);
}

TEST(TaskEditPolicy, NonIdleInvalidatesQueuedEditsAndRecoveryCannotReviveOldToken) {
  for (const int state : {-1, 0, 2, 13, 127}) {
    TaskEditPolicy policy;
    policy.start(kTimeout);
    policy.observe(1, "空闲", kStart);
    const auto queued = policy.token();
    EXPECT_TRUE(policy.observe(state, "空闲", kStart));
    EXPECT_FALSE(policy.snapshot(kStart).editable) << state;
    EXPECT_FALSE(policy.tokenValid(queued, kStart));
    policy.observe(1, "空闲", kStart);
    EXPECT_TRUE(policy.snapshot(kStart).editable);
    EXPECT_FALSE(policy.tokenValid(queued, kStart));
    EXPECT_TRUE(policy.tokenValid(policy.token(), kStart));
  }
}

TEST(TaskEditPolicy, TimeoutLocksIdleAndHeartbeatRecoveryNeedsNewToken) {
  TaskEditPolicy policy;
  policy.start(kTimeout);
  policy.observe(1, "空闲", kStart);
  const auto token = policy.token();
  EXPECT_TRUE(policy.snapshot(kStart + kTimeout - std::chrono::milliseconds(1)).editable);
  EXPECT_FALSE(policy.snapshot(kStart + kTimeout).editable);
  EXPECT_TRUE(policy.snapshot(kStart + kTimeout).expired);
  EXPECT_TRUE(policy.refresh(kStart + kTimeout));
  EXPECT_FALSE(policy.refresh(kStart + kTimeout + std::chrono::milliseconds(1)));
  EXPECT_FALSE(policy.tokenValid(token, kStart + kTimeout));
  policy.observe(1, "空闲", kStart + kTimeout + std::chrono::milliseconds(1));
  EXPECT_TRUE(policy.snapshot(kStart + kTimeout + std::chrono::milliseconds(1)).editable);
  EXPECT_FALSE(policy.tokenValid(token, kStart + kTimeout + std::chrono::milliseconds(1)));
}

TEST(TaskEditPolicy, IdleAfterUnpolledTimeoutCannotReviveOldConfirmation) {
  TaskEditPolicy policy;
  policy.start(kTimeout);
  policy.observe(1, "空闲", kStart);
  const auto token = policy.token();
  EXPECT_TRUE(policy.observe(1, "空闲", kStart + kTimeout));
  EXPECT_TRUE(policy.snapshot(kStart + kTimeout).editable);
  EXPECT_FALSE(policy.tokenValid(token, kStart + kTimeout));
}

TEST(TaskEditPolicy, StopRestartInvalidatesTokensAndRequiresFreshIdle) {
  TaskEditPolicy policy;
  policy.start(kTimeout);
  policy.observe(1, "空闲", kStart);
  const auto token = policy.token();
  policy.stop();
  EXPECT_FALSE(policy.observe(1, "空闲", kStart));
  EXPECT_FALSE(policy.snapshot(kStart).live);
  EXPECT_FALSE(policy.tokenValid(token, kStart));
  policy.start(kTimeout);
  EXPECT_FALSE(policy.snapshot(kStart).received);
  EXPECT_FALSE(policy.tokenValid(policy.token(), kStart));
  policy.observe(1, "空闲", kStart);
  EXPECT_TRUE(policy.tokenValid(policy.token(), kStart));
  EXPECT_FALSE(policy.tokenValid(token, kStart));
}

TEST(TaskEditPolicy, InvalidTimeoutUsesTwoSecondDefault) {
  TaskEditPolicy policy;
  policy.start(std::chrono::milliseconds(0));
  policy.observe(1, "空闲", kStart);
  EXPECT_TRUE(policy.snapshot(kStart + std::chrono::milliseconds(1999)).editable);
  EXPECT_TRUE(policy.snapshot(kStart + kTimeout).expired);
  EXPECT_FALSE(policy.snapshot(kStart + kTimeout).editable);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
