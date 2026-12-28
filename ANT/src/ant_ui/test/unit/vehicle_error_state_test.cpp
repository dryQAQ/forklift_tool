/**
 * @file vehicle_error_state_test.cpp
 * @brief 声光实时状态解析（与工具 VehicleErrorMonitor 共用）：字段与兜底规则。
 */
#include <gtest/gtest.h>

#include <QString>

#include "forklift_nav_deploy/ui/vehicle_error_state.h"

#include "../support/signal_config_fixtures.h"

using forklift_nav::VehicleErrorCatalog;
using forklift_nav::VehicleErrorLevel;
using forklift_nav::VehicleErrorState;
using forklift_nav::makeVehicleErrorCatalog;
using forklift_nav::resolveVehicleErrorState;

namespace
{

QString screenshotOutputsYaml()
{
  QString yaml = ant_ui::test::signalOutputsYaml();
  yaml.replace(QStringLiteral("C2500007: {rank: 1, light_mode: 1, horn_sound: 1, description: 测试}"),
               QStringLiteral("C1121002: {rank: 1, light_mode: 1, horn_sound: 1, "
                              "description: 叉车防撞条触发}"));
  return yaml;
}

}  // namespace

TEST(VehicleErrorState, ResolvesScreenshotFields)
{
  const VehicleErrorCatalog catalog =
      makeVehicleErrorCatalog(screenshotOutputsYaml().toUtf8());
  ASSERT_TRUE(catalog.configError.isEmpty()) << catalog.configError.toStdString();
  ASSERT_TRUE(catalog.definitions.contains(QStringLiteral("C1121002")));

  const VehicleErrorState state =
      resolveVehicleErrorState(true, QStringLiteral("C1121002"), catalog, 2000);
  EXPECT_TRUE(state.connected);
  EXPECT_EQ(state.code, QStringLiteral("C1121002"));
  EXPECT_EQ(state.level, VehicleErrorLevel::Error);
  EXPECT_EQ(state.alertLevel, QStringLiteral("ERROR"));
  EXPECT_EQ(state.name, QStringLiteral("叉车防撞条触发"));
  EXPECT_EQ(state.description, QStringLiteral("叉车防撞条触发"));
  EXPECT_EQ(state.source, QStringLiteral("outputs.C1121002"));
  EXPECT_FALSE(state.receivedAt.isValid()) << "接收时间由调用方维护，解析函数不写";
}

TEST(VehicleErrorState, EmptyAndUnknownCodesHaveExplicitFallbacks)
{
  const VehicleErrorCatalog catalog =
      makeVehicleErrorCatalog(screenshotOutputsYaml().toUtf8());
  ASSERT_TRUE(catalog.configError.isEmpty());

  const VehicleErrorState normal = resolveVehicleErrorState(true, QString(), catalog, 2000);
  EXPECT_TRUE(normal.connected);
  EXPECT_TRUE(normal.code.isEmpty());
  EXPECT_EQ(normal.level, VehicleErrorLevel::Normal);
  EXPECT_EQ(normal.alertLevel, QStringLiteral("NORMAL"));
  EXPECT_EQ(normal.name, QStringLiteral("无激活状态"));
  EXPECT_TRUE(normal.source.isEmpty());

  const VehicleErrorState unknown =
      resolveVehicleErrorState(true, QStringLiteral("C9999999"), catalog, 2000);
  EXPECT_EQ(unknown.level, VehicleErrorLevel::Unknown);
  EXPECT_EQ(unknown.alertLevel, QStringLiteral("UNKNOWN"));
  EXPECT_EQ(unknown.name, QStringLiteral("未登记状态：C9999999"));
  EXPECT_EQ(unknown.description, unknown.name);
  EXPECT_TRUE(unknown.source.isEmpty());
}

TEST(VehicleErrorState, DisconnectedAndConfigErrorsDoNotUseStaleDefinitions)
{
  const VehicleErrorCatalog catalog =
      makeVehicleErrorCatalog(screenshotOutputsYaml().toUtf8());
  ASSERT_TRUE(catalog.configError.isEmpty());

  const VehicleErrorState disconnected =
      resolveVehicleErrorState(false, QStringLiteral("C1121002"), catalog, 3500);
  EXPECT_FALSE(disconnected.connected);
  EXPECT_TRUE(disconnected.code.isEmpty());
  EXPECT_EQ(disconnected.level, VehicleErrorLevel::Disconnected);
  EXPECT_EQ(disconnected.alertLevel, QStringLiteral("DISCONNECTED"));
  EXPECT_EQ(disconnected.name, QStringLiteral("声光状态未连接"));
  EXPECT_TRUE(disconnected.description.contains(QStringLiteral("3500 毫秒")));
  EXPECT_TRUE(disconnected.description.contains(QStringLiteral("/signal_controller/active_code")));

  const VehicleErrorCatalog invalid = makeVehicleErrorCatalog(QByteArrayLiteral("outputs: ["));
  ASSERT_FALSE(invalid.configError.isEmpty());
  EXPECT_TRUE(invalid.definitions.isEmpty());
  const VehicleErrorState bad = resolveVehicleErrorState(true, QStringLiteral("C1121002"),
                                                          invalid, 2000);
  EXPECT_EQ(bad.level, VehicleErrorLevel::Unknown);
  EXPECT_EQ(bad.name, QStringLiteral("声光配置错误"));
  EXPECT_EQ(bad.description, invalid.configError);
  EXPECT_TRUE(bad.source.isEmpty());
}

TEST(VehicleErrorState, WarningLevelComesFromFourthCodeCharacter)
{
  QString yaml = ant_ui::test::signalOutputsYaml();
  yaml.replace(QStringLiteral("C2500007: {rank: 1, light_mode: 1, horn_sound: 1, description: 测试}"),
               QStringLiteral("C1111002: {rank: 1, light_mode: 1, horn_sound: 1, "
                              "description: 警告状态}"));
  const VehicleErrorCatalog catalog = makeVehicleErrorCatalog(yaml.toUtf8());
  ASSERT_TRUE(catalog.configError.isEmpty()) << catalog.configError.toStdString();
  const VehicleErrorState warning =
      resolveVehicleErrorState(true, QStringLiteral("C1111002"), catalog, 2000);
  EXPECT_EQ(warning.level, VehicleErrorLevel::Warning);
  EXPECT_EQ(warning.alertLevel, QStringLiteral("WARNING"));
  EXPECT_EQ(warning.name, QStringLiteral("警告状态"));
}
