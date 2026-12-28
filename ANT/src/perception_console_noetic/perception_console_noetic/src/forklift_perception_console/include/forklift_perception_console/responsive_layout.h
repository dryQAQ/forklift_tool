#pragma once

namespace forklift_perception_console {

struct SplitterSizes {
  int left{0};
  int center{0};
  int right{0};
};

enum class ConsoleLayoutMode {
  Wide,
  Compact,
};

constexpr int kMinimumConsoleWidth = 800;
constexpr int kMinimumConsoleHeight = 600;
constexpr int kWideLayoutMinimumWidth = 1366;
constexpr int kWideLayoutMinimumHeight = 720;
constexpr int kOperationDrawerMinimumWidth = 220;
constexpr int kParameterDrawerMinimumWidth = 300;
constexpr int kDefaultDrawerMinimumWidth = 320;
constexpr int kDefaultDrawerMaximumWidth = 620;

inline ConsoleLayoutMode consoleLayoutModeForSize(int width, int height) {
  return width < kWideLayoutMinimumWidth || height < kWideLayoutMinimumHeight
      ? ConsoleLayoutMode::Compact
      : ConsoleLayoutMode::Wide;
}

inline int defaultDrawerWidthForAvailableWidth(int availableWidth) {
  const int boundedAvailableWidth = availableWidth > 0 ? availableWidth : 1;
  const int scaledWidth = boundedAvailableWidth * 3 / 4;
  const int lowerBound = scaledWidth > kDefaultDrawerMinimumWidth
      ? scaledWidth : kDefaultDrawerMinimumWidth;
  return lowerBound < kDefaultDrawerMaximumWidth
      ? lowerBound : kDefaultDrawerMaximumWidth;
}

inline int constrainDrawerWidth(int requestedWidth, int maximumWidth,
                                int minimumWidth) {
  const int effectiveMaximum = maximumWidth > minimumWidth
      ? maximumWidth : minimumWidth;
  const int lowerBound = requestedWidth > minimumWidth
      ? requestedWidth : minimumWidth;
  return lowerBound < effectiveMaximum ? lowerBound : effectiveMaximum;
}

inline SplitterSizes proportionalSplitterSizes(
    int totalWidth, double leftRatio, double rightRatio,
    int leftMinimum, int centerMinimum, int rightMinimum) {
  const int minimumTotal = leftMinimum + centerMinimum + rightMinimum;
  const int usableWidth = totalWidth > minimumTotal ? totalWidth : minimumTotal;
  const double boundedLeftRatio = leftRatio > 0.0 ? leftRatio : 0.2;
  const double boundedRightRatio = rightRatio > 0.0 ? rightRatio : 0.3;

  int left = static_cast<int>(usableWidth * boundedLeftRatio);
  int right = static_cast<int>(usableWidth * boundedRightRatio);
  left = left < leftMinimum ? leftMinimum : left;
  right = right < rightMinimum ? rightMinimum : right;
  int center = usableWidth - left - right;

  if (center < centerMinimum) {
    const int deficit = centerMinimum - center;
    const int leftRoom = left - leftMinimum;
    const int rightRoom = right - rightMinimum;
    const int fromLeft = deficit < leftRoom ? deficit : leftRoom;
    left -= fromLeft;
    const int remaining = deficit - fromLeft;
    right -= remaining < rightRoom ? remaining : rightRoom;
    center = usableWidth - left - right;
  }

  return SplitterSizes{left, center, right};
}

}  // namespace forklift_perception_console
