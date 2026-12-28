#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QThread>
#include <QTimer>

#include "ant_ui/ui/ui_lag_monitor.h"

TEST(UiLagMonitor, DetectsBlockedEventLoop)
{
  ant_ui::ui::UiLagMonitor monitor;
  monitor.start(10);

  QTimer::singleShot(40, []() { QThread::msleep(150); });
  QTimer::singleShot(500, QCoreApplication::instance(), &QCoreApplication::quit);

  QCoreApplication::exec();

  EXPECT_GT(monitor.stallCount(), 0);
  EXPECT_GE(monitor.maxLagMs(), 100);
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}
