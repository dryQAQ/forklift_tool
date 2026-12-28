/**
 * @file link_health_test.cpp
 * @brief A3：链路健康判定（心跳 → RTT → 断链）
 *
 * 这些阈值直接决定现场"多久发现断网"，必须能被测试固定住，
 * 而不是靠调参试出来。
 */
#include <gtest/gtest.h>

#include <QCoreApplication>

#include "ant_ui/protocol/link_health.h"

using ant_ui::protocol::LinkHealth;
using ant_ui::protocol::LinkState;

TEST(LinkHealth, StartsUnknown)
{
  LinkHealth health(2000);
  EXPECT_EQ(health.stateAt(0), LinkState::Unknown);
  EXPECT_FALSE(health.hasPong());
}

TEST(LinkHealth, HealthyAfterPong)
{
  LinkHealth health(2000);
  health.onPingSent(1000);
  health.onPong(1010, 10, 0);

  EXPECT_TRUE(health.hasPong());
  EXPECT_EQ(health.lastRttMs(), 10);
  EXPECT_EQ(health.smoothedRttMs(), 10);
  EXPECT_EQ(health.stateAt(1100), LinkState::Healthy);
  EXPECT_EQ(health.stateAt(3000), LinkState::Healthy);  // 2 s 内仍算正常
}

TEST(LinkHealth, DegradedThenLostAfterMissedPongs)
{
  LinkHealth health(2000);
  health.onPingSent(1000);
  health.onPong(1010, 10, 0);

  // 一个周期 + 半周期内：正常
  EXPECT_EQ(health.stateAt(1010 + 2000 + 900), LinkState::Healthy);
  // 超过 3 s：延迟升高
  EXPECT_EQ(health.stateAt(1010 + 3500), LinkState::Degraded);
  // 超过 6 s（3 个周期）：判定断链
  EXPECT_EQ(health.stateAt(1010 + 6500), LinkState::Lost);
}

TEST(LinkHealth, NeverPongedButPingedIsLostAfterWindow)
{
  LinkHealth health(2000);
  health.onPingSent(1000);
  EXPECT_EQ(health.stateAt(2000), LinkState::Unknown);
  EXPECT_EQ(health.stateAt(1000 + 7000), LinkState::Lost);
}

TEST(LinkHealth, SmoothedRttFollowsChangesSlowly)
{
  LinkHealth health(2000);
  health.onPong(0, 100, 0);
  EXPECT_EQ(health.smoothedRttMs(), 100);

  health.onPong(100, 200, 0);
  // 0.8*100 + 0.2*200 = 120
  EXPECT_EQ(health.smoothedRttMs(), 120);

  health.onPong(200, 200, 0);
  // 0.8*120 + 0.2*200 = 136
  EXPECT_EQ(health.smoothedRttMs(), 136);
  EXPECT_EQ(health.lastRttMs(), 200);
}

TEST(LinkHealth, TracksDroppedCounter)
{
  LinkHealth health;
  health.onPong(0, 5, 42);
  EXPECT_EQ(health.dropped(), 42u);
  health.onPong(10, 5, 43);
  EXPECT_EQ(health.dropped(), 43u);
}

TEST(LinkHealth, ResetClearsEverything)
{
  LinkHealth health;
  health.onPingSent(0);
  health.onPong(5, 5, 7);
  ASSERT_TRUE(health.hasPong());

  health.reset();
  EXPECT_FALSE(health.hasPong());
  EXPECT_EQ(health.stateAt(10000), LinkState::Unknown);
  EXPECT_EQ(health.dropped(), 0u);
}

TEST(LinkHealth, DescribeIsStable)
{
  EXPECT_STREQ(LinkHealth::describe(LinkState::Healthy), "正常");
  EXPECT_STREQ(LinkHealth::describe(LinkState::Degraded), "延迟升高");
  EXPECT_STREQ(LinkHealth::describe(LinkState::Lost), "链路中断");
  EXPECT_STREQ(LinkHealth::describe(LinkState::Unknown), "等待心跳");
}

TEST(LinkHealth, DefaultWindowUnchanged)
{
  LinkHealth health;
  EXPECT_EQ(health.pingPeriodMs(), 2000);
  EXPECT_EQ(health.timeoutMs(), 6000);
  EXPECT_EQ(health.degradedAfterMs(), 3000);

  health.onPingSent(0);
  health.onPong(300, 300, 0);
  EXPECT_EQ(health.stateAt(3200), LinkState::Healthy);   // 2.9 s < 3 s
  EXPECT_EQ(health.stateAt(3400), LinkState::Degraded);  // 3.1 s
  EXPECT_EQ(health.stateAt(6300), LinkState::Degraded);  // 6.0 s，仍 <= 窗口
  EXPECT_EQ(health.stateAt(6301), LinkState::Lost);      // 6.001 s > 6 s
}

TEST(LinkHealth, ConfigurableWindowToleratesHighLatency)
{
  // 现场高延迟配置：2 s 周期、12 s 判失联、4 s 显示“延迟升高”。
  LinkHealth health(2000, 12000, 4000);
  health.onPingSent(0);
  health.onPong(300, 300, 0);

  EXPECT_EQ(health.stateAt(4200), LinkState::Healthy);   // 3.9 s
  EXPECT_EQ(health.stateAt(4400), LinkState::Degraded);  // 4.1 s
  EXPECT_EQ(health.stateAt(12300), LinkState::Degraded); // 12.0 s
  EXPECT_EQ(health.stateAt(12301), LinkState::Lost);     // 12.001 s
}

TEST(LinkHealth, SilentGatewayIsLostEvenWithRepeatedPings)
{
  // 旧实现只看 lastPingMs_，而心跳每 2 s 刷新它，导致“网关从不回 pong”永远 Unknown。
  LinkHealth health(2000, 6000, 3000);
  for (std::int64_t t = 0; t <= 6000; t += 2000)
  {
    health.onPingSent(t);
  }

  EXPECT_EQ(health.stateAt(6000), LinkState::Unknown);
  EXPECT_EQ(health.stateAt(6001), LinkState::Lost);
}

TEST(LinkHealth, TracksJitterAndRange)
{
  LinkHealth health(2000);
  health.onPong(0, 100, 0);
  EXPECT_EQ(health.jitterMs(), 0);  // 首包没有可比对象

  health.onPong(100, 200, 0);
  EXPECT_EQ(health.jitterMs(), 20);  // |200-100| * 0.2

  health.onPong(200, 100, 0);
  EXPECT_EQ(health.jitterMs(), 36);  // 0.8*20 + 0.2*100
  EXPECT_EQ(health.minRttMs(), 100);
  EXPECT_EQ(health.maxRttMs(), 200);
  EXPECT_EQ(health.lastRttMs(), 100);
  EXPECT_EQ(health.smoothedRttMs(), 116);  // 100 -> 120 -> 116
}

TEST(LinkHealth, CountsSentAndLost)
{
  LinkHealth health;
  health.onPingSent(0);
  health.onPingSent(2000);
  health.onPong(2100, 100, 0);

  EXPECT_EQ(health.pingsSent(), 2u);
  EXPECT_EQ(health.pongs(), 1u);
  EXPECT_EQ(health.pingsSent() - health.pongs(), 1u);
}

TEST(LinkHealth, ConfigureClampsWindowsAndResetsStats)
{
  LinkHealth health(2000);
  health.onPingSent(0);
  health.onPong(10, 10, 0);
  ASSERT_TRUE(health.hasPong());

  // degraded 大于 lost：压到 lost；lost 小于 period：压到 period。
  health.configure(2000, 1000, 9000);
  EXPECT_EQ(health.timeoutMs(), 2000);
  EXPECT_EQ(health.degradedAfterMs(), 2000);
  EXPECT_FALSE(health.hasPong());
  EXPECT_EQ(health.pingsSent(), 0u);
  EXPECT_EQ(health.pongs(), 0u);
  EXPECT_EQ(health.stateAt(20000), LinkState::Unknown);
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}
