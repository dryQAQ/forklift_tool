#include <gtest/gtest.h>

#include "forklift_perception_console/responsive_layout.h"

namespace forklift_perception_console {
namespace {

TEST(ResponsiveLayout, UsesCompactModeAtMinimumSupportedResolution) {
  EXPECT_EQ(ConsoleLayoutMode::Compact, consoleLayoutModeForSize(800, 600));
}

TEST(ResponsiveLayout, UsesWideModeAtWideDesktopResolution) {
  EXPECT_EQ(ConsoleLayoutMode::Wide, consoleLayoutModeForSize(1366, 768));
  EXPECT_EQ(ConsoleLayoutMode::Wide, consoleLayoutModeForSize(1920, 1080));
}

TEST(ResponsiveLayout, UsesCompactModeWhenHeightIsTooSmall) {
  EXPECT_EQ(ConsoleLayoutMode::Compact, consoleLayoutModeForSize(1920, 719));
}

TEST(ResponsiveLayout, ComputesDefaultDrawerWidthFromAvailableSpace) {
  EXPECT_EQ(defaultDrawerWidthForAvailableWidth(764), 573);
  EXPECT_EQ(defaultDrawerWidthForAvailableWidth(400), 320);
  EXPECT_EQ(defaultDrawerWidthForAvailableWidth(1200), 620);
}

TEST(ResponsiveLayout, ConstrainsOperationDrawerWidth) {
  EXPECT_EQ(constrainDrawerWidth(100, 573, kOperationDrawerMinimumWidth), 220);
  EXPECT_EQ(constrainDrawerWidth(400, 573, kOperationDrawerMinimumWidth), 400);
  EXPECT_EQ(constrainDrawerWidth(800, 573, kOperationDrawerMinimumWidth), 573);
}

TEST(ResponsiveLayout, ConstrainsParameterDrawerWidth) {
  EXPECT_EQ(constrainDrawerWidth(100, 573, kParameterDrawerMinimumWidth), 300);
  EXPECT_EQ(constrainDrawerWidth(450, 573, kParameterDrawerMinimumWidth), 450);
  EXPECT_EQ(constrainDrawerWidth(800, 573, kParameterDrawerMinimumWidth), 573);
}

TEST(ResponsiveLayout, MinimumWidthWinsWhenWindowShrinks) {
  EXPECT_EQ(constrainDrawerWidth(500, 240, kOperationDrawerMinimumWidth), 240);
  EXPECT_EQ(constrainDrawerWidth(500, 240, kParameterDrawerMinimumWidth), 300);
}

TEST(ResponsiveLayout, ScalesSidePanelsWithWindowWidth) {
  const SplitterSizes large = proportionalSplitterSizes(
      1920, 0.2, 0.3, 220, 320, 300);
  const SplitterSizes smaller = proportionalSplitterSizes(
      1600, 0.2, 0.3, 220, 320, 300);

  EXPECT_EQ(large.left, 384);
  EXPECT_EQ(large.right, 576);
  EXPECT_EQ(large.center, 960);
  EXPECT_EQ(smaller.left, 320);
  EXPECT_EQ(smaller.right, 480);
  EXPECT_EQ(smaller.center, 800);
}

TEST(ResponsiveLayout, PreservesUserAdjustedRatios) {
  const SplitterSizes sizes = proportionalSplitterSizes(
      1600, 0.25, 0.25, 220, 320, 300);

  EXPECT_EQ(sizes.left, 400);
  EXPECT_EQ(sizes.right, 400);
  EXPECT_EQ(sizes.center, 800);
}

TEST(ResponsiveLayout, KeepsMinimumCenterWidthWhenSideRatioIsLarge) {
  const SplitterSizes sizes = proportionalSplitterSizes(
      900, 0.05, 0.8, 220, 320, 300);

  EXPECT_EQ(sizes.left, 220);
  EXPECT_EQ(sizes.center, 320);
  EXPECT_EQ(sizes.right, 360);
  EXPECT_EQ(sizes.left + sizes.center + sizes.right, 900);
}

}  // namespace
}  // namespace forklift_perception_console

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
