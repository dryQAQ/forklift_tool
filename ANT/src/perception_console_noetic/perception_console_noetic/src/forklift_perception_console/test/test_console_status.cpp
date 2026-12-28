#include <gtest/gtest.h>
#include <QTemporaryDir>
#include <QFile>
#include <QApplication>
#include <QGridLayout>
#include "forklift_perception_console/console_indicator_ui.h"
#include "forklift_perception_console/console_status.h"
#include "forklift_perception_console/console_messages.h"
using namespace forklift_perception_console;
TEST(ConsoleStatus, VersionFiles) {
  QTemporaryDir dir;
  const QString path = dir.path() + "/VERSION";
  EXPECT_TRUE(readConsoleVersion(path) == QStringLiteral("未知版本"));
  QFile file(path);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write(" 2.1.1\n"); file.close();
  EXPECT_TRUE(readConsoleVersion(path) == QStringLiteral("2.1.1"));
  ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  file.write(" \n"); file.close();
  EXPECT_TRUE(readConsoleVersion(path) == QStringLiteral("未知版本"));
}
TEST(ConsoleStatus, GroupsAndRearForks) {
  forklift_3d_protection::SafetyFeedback feedback;
  EXPECT_EQ(0, directionIndicators(feedback)[1].color);
  forklift_3d_protection::RegionFeedback region;
  region.direction = "rear"; region.enabled = true;
  region.data_valid = true; region.level = "CLEAR";
  feedback.regions.push_back(region);
  EXPECT_EQ(1, directionIndicators(feedback)[1].color);
  region.group_id = "rear_right_fork";
  for (const std::string level : {"STOP", "DECELERATE", "UNKNOWN", "unexpected"}) {
    region.level = level; feedback.regions.push_back(region);
    EXPECT_EQ(level == "DECELERATE" ? 2 : 3, directionIndicators(feedback)[1].color);
    EXPECT_EQ(0, directionIndicators(feedback)[0].color);
    feedback.regions.pop_back();
  }
  region.level = "CLEAR"; region.data_valid = false;
  feedback.regions.push_back(region);
  EXPECT_EQ(3, directionIndicators(feedback)[1].color);
  feedback.regions.back().enabled = false;
  EXPECT_EQ(1, directionIndicators(feedback)[1].color);
  feedback.regions.front().enabled = false;
  EXPECT_EQ(0, directionIndicators(feedback)[1].color);
}
TEST(ConsoleStatus, OverallAndTranslation) {
  EXPECT_EQ(0, safetyIndicator("DISABLED", "HEALTH_OK", "ACTION_NONE", true).color);
  EXPECT_EQ(1, safetyIndicator("CLEAR", "HEALTH_OK", "ACTION_NONE", true).color);
  EXPECT_EQ(3, safetyIndicator("STOP", "HEALTH_OK", "ACTION_STOP", true).color);
  EXPECT_EQ(3, safetyIndicator("CLEAR", "HEALTH_FAULT", "ACTION_NONE", true).color);
  EXPECT_TRUE(translateConsoleMessage("REVISION_CONFLICT").contains(QStringLiteral("运行参数")));
  EXPECT_TRUE(translateConsoleMessage("UNEXPECTED_ERROR").contains(QStringLiteral("操作未完成")));
}

TEST(ConsoleStatus, FixedGeometryUnderHighRateFeedback) {
  int argc = 1;
  char name[] = "console_status_test";
  char* argv[] = {name, nullptr};
  QApplication application(argc, argv);
  for (const QSize resolution : {QSize(800, 600), QSize(1366, 768), QSize(1920, 1080)}) {
    QWidget window;
    QGridLayout layout(&window);
    std::array<QLabel, 8> lamps;
    const bool compact = resolution.width() < 1366 || resolution.height() < 720;
    for (int i = 0; i < 8; ++i) {
      lamps[i].setProperty("lampName", QString::number(i));
      lamps[i].setFixedSize(104, 28);
      layout.addWidget(&lamps[i], compact ? i / 4 : 0, compact ? i % 4 : i);
    }
    window.resize(resolution); window.show(); application.processEvents();
    std::array<QRect, 8> before;
    for (int i = 0; i < 8; ++i) before[i] = lamps[i].geometry();
    for (int tick = 0; tick < 1000; ++tick) {
      for (int i = 0; i < 8; ++i) updateIndicatorLabel(&lamps[i],
          {tick % 4, QString(tick % 300, QChar('x'))});
      application.processEvents();
      for (int i = 0; i < 8; ++i) EXPECT_TRUE(before[i] == lamps[i].geometry());
    }
    // 栈对象先移出父对象，避免父窗口重复销毁。 / Remove stack widgets before parent destruction.
    for (auto& lamp : lamps) { layout.removeWidget(&lamp); lamp.setParent(nullptr); }
  }
}

// 独立测试入口。 / Standalone test entry point.
int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
