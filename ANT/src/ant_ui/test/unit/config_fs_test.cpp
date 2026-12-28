/**
 * @file config_fs_test.cpp
 * @brief W2/W5：配置替代与文件读写
 */
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QMap>
#include <QTemporaryDir>

#include "ant_ui/ui/app_title.h"
#include "ant_ui/ui/app_version.h"
#include "ant_ui/ui/app_theme.h"
#include "ant_ui/ui/menu_settings.h"
#include "ant_ui/ui/page_settings.h"
#include "ant_ui/protocol/config_edit.h"
#include "ant_ui/protocol/config_file.h"
#include "ant_ui/storage/config_store.h"
#include "ant_ui/storage/remote_fs.h"

using ant_ui::protocol::DisplayFontSetting;
using ant_ui::protocol::readDisplayFontSetting;
using ant_ui::protocol::unifiedConfigWritePath;
using ant_ui::protocol::writeDisplayFontSetting;
using ant_ui::ui::ModulePage;
using ant_ui::ui::ModulePageSetting;
using ant_ui::ui::MenuBarItem;
using ant_ui::ui::MenuBarItemSetting;
using ant_ui::ui::anyMenuBarItemVisible;
using ant_ui::ui::defaultMenuBarItemVisible;
using ant_ui::ui::defaultModulePageTitle;
using ant_ui::ui::defaultWindowTitle;
using ant_ui::ui::resolveMenuBarSettings;
using ant_ui::ui::resolveModulePageSettings;
using ant_ui::ui::resolveWindowTitle;
using ant_ui::ui::versionLabelTextForKey;
using ant_ui::view::ConfigStore;
using ant_ui::view::FileEntry;
using ant_ui::view::LocalFs;

namespace
{

bool writeText(const QString& path, const QByteArray& content)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly))
  {
    return false;
  }
  file.write(content);
  return true;
}

QByteArray readBytes(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    return {};
  }
  return file.readAll();
}

/** @brief 按页面身份找设置项；找不到返回 nullptr（测试辅助）。 */
const ModulePageSetting* findPageSetting(const QVector<ModulePageSetting>& settings,
                                         ModulePage page)
{
  for (const ModulePageSetting& setting : settings)
  {
    if (setting.page == page)
    {
      return &setting;
    }
  }
  return nullptr;
}

/** @brief 按菜单项身份找设置项；找不到返回 nullptr（测试辅助）。 */
const MenuBarItemSetting* findMenuSetting(const QVector<MenuBarItemSetting>& settings,
                                          MenuBarItem item)
{
  for (const MenuBarItemSetting& setting : settings)
  {
    if (setting.item == item)
    {
      return &setting;
    }
  }
  return nullptr;
}

}  // namespace

TEST(ConfigStore, InstallsDefaultsAndPackagePath)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());

  ConfigStore::install(root.path());

  EXPECT_EQ(ConfigStore::dataRoot(), QDir(root.path()).absolutePath());
  // 与工具 launch 默认值一致
  EXPECT_EQ(ConfigStore::value(QStringLiteral("pointcloud_decimation")), QStringLiteral("5"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("canvas_background")), QStringLiteral("#ffffff"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("label_color")), QStringLiteral("#396059"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("vehicle_display_mode")), QStringLiteral("png"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("vehicle_image")), QStringLiteral(":/agv-6.png"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("vehicle_image_length_m")), QStringLiteral("2.0"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("max_backup_count")), QStringLiteral("10"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("missing"), QStringLiteral("dflt")),
            QStringLiteral("dflt"));
}

TEST(ConfigStore, JsonOverridesDefaults)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  const QString path = root.filePath(QStringLiteral("params.json"));
  ASSERT_TRUE(writeText(path, R"({"pointcloud_decimation": 2, "enable_log_print": false, "custom": "x"})"));

  QString error;
  ASSERT_TRUE(ConfigStore::loadJsonFile(path, &error)) << error.toStdString();

  EXPECT_EQ(ConfigStore::value(QStringLiteral("pointcloud_decimation")), QStringLiteral("2"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("enable_log_print")), QStringLiteral("false"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("custom")), QStringLiteral("x"));

  const QJsonObject snapshot = ConfigStore::snapshot();
  EXPECT_TRUE(snapshot.contains(QStringLiteral("custom")));
}

TEST(ConfigStore, BoolValueAcceptsDocumentedForms)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  const auto setFlag = [](const QString& value) {
    ConfigStore::setValue(QStringLiteral("flag"), value);
  };
  // 真值：true/false、1/0、on/off、yes/no（大小写与首尾空格都不敏感）。
  for (const QString& value : {QStringLiteral("true"), QStringLiteral("TRUE"),
                               QStringLiteral("1"), QStringLiteral("on"),
                               QStringLiteral("yes"), QStringLiteral(" On ")})
  {
    setFlag(value);
    EXPECT_TRUE(ConfigStore::boolValue(QStringLiteral("flag"), false))
        << "value=" << value.toStdString();
  }
  for (const QString& value : {QStringLiteral("false"), QStringLiteral("FALSE"),
                               QStringLiteral("0"), QStringLiteral("off"),
                               QStringLiteral("no"), QStringLiteral("")})
  {
    setFlag(value);
    EXPECT_FALSE(ConfigStore::boolValue(QStringLiteral("flag"), true))
        << "value=" << value.toStdString();
  }

  // 非法值：告警并按 fallback 处理（两个方向都要能回退）。
  setFlag(QStringLiteral("maybe"));
  EXPECT_TRUE(ConfigStore::boolValue(QStringLiteral("flag"), true));
  EXPECT_FALSE(ConfigStore::boolValue(QStringLiteral("flag"), false));

  // 键不存在：直接用 fallback。
  EXPECT_TRUE(ConfigStore::boolValue(QStringLiteral("missing_flag"), true));
  EXPECT_FALSE(ConfigStore::boolValue(QStringLiteral("missing_flag"), false));
}

TEST(ConfigStore, IntValueClampsAndFallsBack)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  const auto setNumber = [](const QString& value) {
    ConfigStore::setValue(QStringLiteral("number"), value);
  };
  setNumber(QStringLiteral("5"));
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("number"), 2, 1, 1440), 5);
  // 允许首尾空格（配置里常见 "2 " 这种写法）。
  setNumber(QStringLiteral(" 7 "));
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("number"), 2, 1, 1440), 7);
  // 越界/非数字：告警并回退 fallback，不夹取到边界。
  setNumber(QStringLiteral("0"));
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("number"), 2, 1, 1440), 2);
  setNumber(QStringLiteral("1441"));
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("number"), 2, 1, 1440), 2);
  setNumber(QStringLiteral("abc"));
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("number"), 2, 1, 1440), 2);
  setNumber(QStringLiteral("1.5"));
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("number"), 2, 1, 1440), 2);

  // 键不存在：用 fallback；fallback 本身越界时按范围夹取。
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("missing_number"), 2, 1, 1440), 2);
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("missing_number"), 0, 1, 1440), 1);
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("missing_number"), 9999, 1, 1440), 1440);
}

TEST(ConfigStore, DeploymentKeysHaveDocumentedDefaults)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

#ifdef ANT_UI_CONFIG_JSON
  // 直接读仓库里的 ant_ui.json：deployment 段默认隐藏来源切换、提示间隔 2 分钟。
  QString error;
  ASSERT_TRUE(ConfigStore::loadDeploymentConfig(QStringLiteral(ANT_UI_CONFIG_JSON), &error))
      << error.toStdString();
  EXPECT_FALSE(ConfigStore::boolValue(QStringLiteral("show_file_scope_switch"), true));
  // 需求 4：导出图片默认显示（ant_ui.json 显式 true）；橡皮擦仍默认隐藏。
  EXPECT_FALSE(ConfigStore::boolValue(QStringLiteral("show_eraser"), true));
  EXPECT_TRUE(ConfigStore::boolValue(QStringLiteral("show_export_image"), false));
  // 导出点云默认忽略车体，可在配置文件中显式开启。
  EXPECT_FALSE(ConfigStore::boolValue(
      QStringLiteral("export_pointcloud_include_vehicle"), true));
  // 车体图标调整入口默认隐藏，可在配置文件中开启。
  EXPECT_FALSE(ConfigStore::boolValue(QStringLiteral("show_vehicle_icon_adjust"), true));
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("connection_prompt_interval_minutes"), 0, 1,
                                 1440),
           2);
  // 感知控制台的默认配置目录位于 ~/work/workspace/config/perception。
  EXPECT_EQ(ConfigStore::value(QStringLiteral("perception_profile_vehicle_path")),
            QStringLiteral("workspace/config/perception/runtime.yaml"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("perception_profile_local_path")),
            QStringLiteral("work/workspace/config/perception/runtime.yaml"));
  // 管理员解锁密码属于本项目 ant_ui.json（默认 "1"），不再读取车端 ROS 参数。
  EXPECT_EQ(ConfigStore::value(QStringLiteral("perception_admin_password")),
            QStringLiteral("1"));
  // 地图组 6 个按钮文案在 deployment 段，可用配置覆盖；空串回退由调用方兜底。
  EXPECT_EQ(ConfigStore::value(QStringLiteral("button_import_map")),
            QStringLiteral("导入地图"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("button_import_pcd")),
            QStringLiteral("导入点云"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("button_eraser")), QStringLiteral("橡皮擦"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("button_export_pointcloud")),
            QStringLiteral("导出点云"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("button_export_map")),
            QStringLiteral("导出地图"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("button_pcd_to_png")),
            QStringLiteral("pcd转png"));
#endif
}

TEST(ConfigStore, PointCloudImageImportFormatOption)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());
  ConfigStore::removeValue(QStringLiteral("pointcloud_image_import_format"));

  // 缺省 = 1（只接收 pcd转png 生成的 PNG）。
  EXPECT_EQ(ConfigStore::pointCloudImageImportFormat(), 1);
  ConfigStore::setValue(QStringLiteral("pointcloud_image_import_format"),
                        QStringLiteral("0"));
  EXPECT_EQ(ConfigStore::pointCloudImageImportFormat(), 0);
  ConfigStore::setValue(QStringLiteral("pointcloud_image_import_format"),
                        QStringLiteral("1"));
  EXPECT_EQ(ConfigStore::pointCloudImageImportFormat(), 1);
  // 只允许 0/1；越界或非数字告警并回退 1。
  ConfigStore::setValue(QStringLiteral("pointcloud_image_import_format"),
                        QStringLiteral("2"));
  EXPECT_EQ(ConfigStore::pointCloudImageImportFormat(), 1);
  ConfigStore::setValue(QStringLiteral("pointcloud_image_import_format"),
                        QStringLiteral("abc"));
  EXPECT_EQ(ConfigStore::pointCloudImageImportFormat(), 1);
#ifdef ANT_UI_CONFIG_JSON
  ConfigStore::removeValue(QStringLiteral("pointcloud_image_import_format"));
  QString error;
  ASSERT_TRUE(ConfigStore::loadDeploymentConfig(QStringLiteral(ANT_UI_CONFIG_JSON), &error))
      << error.toStdString();
  EXPECT_EQ(ConfigStore::pointCloudImageImportFormat(), 1)
      << "随包 ant_ui.json 默认只接收 pcd转png 生成的 PNG";
#endif
}

TEST(ConfigStore, DisplayRequirementValuesFromRepositoryConfig)
{
#ifdef ANT_UI_CONFIG_JSON
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());
  QString error;
  ASSERT_TRUE(ConfigStore::loadDisplayConfig(QStringLiteral(ANT_UI_CONFIG_JSON), &error))
      << error.toStdString();
  EXPECT_EQ(ConfigStore::value(QStringLiteral("station_color")), QStringLiteral("#396059"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("route_color")), QStringLiteral("#7A7F7B"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("label_color")), QStringLiteral("#396059"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("arrow_color")), QStringLiteral("#AB63B0"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("charge_box_color")), QStringLiteral("#17a673"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("stop_box_color")), QStringLiteral("#d9534f"));
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("charge_box_alpha")).toDouble(), 0.5, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("stop_box_alpha")).toDouble(), 0.5, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("charge_box_size_m")).toDouble(), 1.0, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("stop_box_size_m")).toDouble(), 1.0, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("connect_box_alpha")).toDouble(), 1.0, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("door_box_alpha")).toDouble(), 0.5, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("elevator_box_alpha")).toDouble(), 0.5, 1e-9);
  EXPECT_TRUE(ConfigStore::value(QStringLiteral("attribute_box_alpha")).isEmpty());
  // 随包 ant_ui.json 里显式写了 icon_size / toolbar_icon_size 的实际值，
  // 生效值以配置文件为准（内置缺省值 36 / 44 只在键缺省、0 或非法时兜底）。
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("toolbar_icon_size"), 0, 8, 64), 24);
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("icon_size"), 0, 8, 64), 24);
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("sidebar_text_size"), 0, 8, 32), 12);
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("style"), 1, 0, 1), 0);
  EXPECT_FALSE(ConfigStore::boolValue(QStringLiteral("show_station_icons"), true));
#endif
}

TEST(ConfigStore, DisplayStyleDefaultsMatchRequirement)
{
  // 需求 7/8/9/15：没有配置文件时，内置默认值必须与需求给的颜色/尺寸一致，
  // 否则旧部署现场（无新键）看到的站点/路线颜色会与验收截图不符。
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  EXPECT_EQ(ConfigStore::value(QStringLiteral("station_color")), QStringLiteral("#396059"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("route_color")), QStringLiteral("#7A7F7B"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("arrow_color")), QStringLiteral("#AB63B0"));
  EXPECT_FALSE(ConfigStore::boolValue(QStringLiteral("route_type_color_enabled"), true));
  EXPECT_TRUE(ConfigStore::boolValue(QStringLiteral("station_label_bold"), false));
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("line_width")).toDouble(), 0.024, 1e-9);
  EXPECT_EQ(ConfigStore::value(QStringLiteral("charge_color")), QStringLiteral("#17a673"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("stop_color")), QStringLiteral("#d9534f"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("charge_box_color")), QStringLiteral("#17a673"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("stop_box_color")), QStringLiteral("#d9534f"));
  EXPECT_TRUE(ConfigStore::value(QStringLiteral("attribute_box_alpha")).isEmpty());
  EXPECT_FALSE(ConfigStore::boolValue(QStringLiteral("show_station_icons"), true));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("connect_box_color")), QStringLiteral("#ff9a2e"));
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("connect_box_size_m")).toDouble(), 1.2, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("charge_box_size_m")).toDouble(), 1.0, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("stop_box_size_m")).toDouble(), 1.0, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("charge_box_alpha")).toDouble(), 0.5, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("stop_box_alpha")).toDouble(), 0.5, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("connect_box_alpha")).toDouble(), 1.0, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("door_box_size_m")).toDouble(), 1.2, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("elevator_box_size_m")).toDouble(), 1.2, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("door_box_alpha")).toDouble(), 0.5, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("elevator_box_alpha")).toDouble(), 0.5, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("connect_label_text_height")).toDouble(), 0.35,
              1e-9);
  EXPECT_EQ(ConfigStore::value(QStringLiteral("zone_highlight_color")),
            QStringLiteral("#000000"));
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("station_route_panel_width"), 420, 280, 420),
            420);
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("route_list_height"), 90, 40, 300), 90);
  // 左侧 action 按钮文字缺省为 12px，显式配置仅在 8–32 内生效。
  for (const ant_ui::ui::ToolbarMetricOption& option : ant_ui::ui::toolbarMetricOptions())
  {
    if (option.key == QStringLiteral("sidebar_text_size"))
    {
      EXPECT_EQ(option.defaultValue, 12);
      EXPECT_EQ(ant_ui::ui::toolbarMetricValue(option), 12);
    }
  }
  EXPECT_EQ(ConfigStore::value(QStringLiteral("theme_top_bar_bg")), QStringLiteral("#ffffff"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("theme_tool_menu_bar_bg")),
            QStringLiteral("#2e3235"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("theme_station_route_bg")),
            QStringLiteral("#2b2f33"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("theme_tool_sidebar_bg")),
            QStringLiteral("#262a2d"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("theme_status_bar_bg")), QStringLiteral("#ffffff"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("theme_accent")), QStringLiteral("#4a90d9"));
  // 界面风格缺省为 0（沿用原有 theme_* 设置）；只有显式配置 1 才启用风格 1。
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("style"), 1, 0, 1), 0);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("zone_highlight_alpha")).toDouble(), 0.4, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("zone_highlight_scale")).toDouble(), 3.2, 1e-9);
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("zone_flash_period_ms"), 800, 100, 10000), 800);
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("canvas_hint_font_size"), 20, 10, 40), 20);
  // 需求 5/16：导出与批量点云预算默认值。
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("export_image_long_side"), 1, 1, 100000), 4096);
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("export_image_max_pixels"), 1, 1, 1000000000),
            25000000);
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("pointcloud_batch_cache_floors"), 1, 1, 8), 2);
  EXPECT_EQ(ConfigStore::intValue(QStringLiteral("pointcloud_batch_points_per_floor_limit"), 1, 1,
                                  1000000000),
            6000000);
}

TEST(ConfigStore, BoxAlphaDefaultsAreHalfAndConfigFileValuesWin)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  // 没有配置文件时：充电点/停止点/门控/梯控默认 0.5（半透明），普通对接点仍默认 1.0。
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("charge_box_alpha")).toDouble(), 0.5, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("stop_box_alpha")).toDouble(), 0.5, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("door_box_alpha")).toDouble(), 0.5, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("elevator_box_alpha")).toDouble(), 0.5, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("connect_box_alpha")).toDouble(), 1.0, 1e-9);

  // 配置文件里存在的同名键必须优先：加载后是配置值，不能被默认 0.5 盖回去。
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      "charge_box_alpha": 0.2,
      "stop_box_alpha": 0.3,
      "door_box_alpha": 0.4,
      "elevator_box_alpha": 0.6
    }
  })"));
  QString error;
  ASSERT_TRUE(ConfigStore::loadDisplayConfig(path, &error)) << error.toStdString();
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("charge_box_alpha")).toDouble(), 0.2, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("stop_box_alpha")).toDouble(), 0.3, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("door_box_alpha")).toDouble(), 0.4, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("elevator_box_alpha")).toDouble(), 0.6, 1e-9);
  // 文件里没有写的键才回退默认；门控/梯控也不再跟着 connect_box_alpha 走。
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("connect_box_alpha")).toDouble(), 1.0, 1e-9);

  // 保存其它显示项（界面字体、界面配色）只改各自键，不透明度配置必须原样保留，
  // 下次启动仍然读到配置文件里的值。
  DisplayFontSetting font;
  font.family = QStringLiteral("SimSun");
  font.size = 14;
  ASSERT_TRUE(writeDisplayFontSetting(path, font, &error)) << error.toStdString();
  QMap<QString, QString> theme;
  theme.insert(QStringLiteral("theme_accent"), QStringLiteral("#123456"));
  ASSERT_TRUE(ant_ui::protocol::writeDisplayThemeColors(path, theme, &error))
      << error.toStdString();

  ConfigStore::reset();
  ConfigStore::install(root.path());
  ASSERT_TRUE(ConfigStore::loadDisplayConfig(path, &error)) << error.toStdString();
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("charge_box_alpha")).toDouble(), 0.2, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("stop_box_alpha")).toDouble(), 0.3, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("door_box_alpha")).toDouble(), 0.4, 1e-9);
  EXPECT_NEAR(ConfigStore::value(QStringLiteral("elevator_box_alpha")).toDouble(), 0.6, 1e-9);
}

TEST(ConfigStore, DisplayConfigLoadsDecimationAndTheme)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  const QString path = root.filePath(QStringLiteral("display.json"));
  ASSERT_TRUE(writeText(path, R"({"pointcloud_decimation": 2, "canvas_background": "#101418"})"));

  QString error;
  ASSERT_TRUE(ConfigStore::loadJsonFile(path, &error)) << error.toStdString();
  EXPECT_EQ(ConfigStore::value(QStringLiteral("pointcloud_decimation")), QStringLiteral("2"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("canvas_background")), QStringLiteral("#101418"));

  // 非法 JSON 不能改动已有值
  const QString bad = root.filePath(QStringLiteral("display-bad.json"));
  ASSERT_TRUE(writeText(bad, "{ not json"));
  error.clear();
  EXPECT_FALSE(ConfigStore::loadJsonFile(bad, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_EQ(ConfigStore::value(QStringLiteral("pointcloud_decimation")), QStringLiteral("2"));
}

TEST(ConfigStore, JsonAllowsComments)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  const QString path = root.filePath(QStringLiteral("display-comments.json"));
  ASSERT_TRUE(writeText(path, R"({
    // 行注释：全局 UI 字体
    "font_family": "SimSun",
    /* 块注释：字号 */ "font_size": 14,
    // 字符串里的双斜杠不能被吃掉
    "note": "http://example.com/a//b",
    "station_size": 0.24 // 站点直径（米）
  })"));

  QString error;
  ASSERT_TRUE(ConfigStore::loadJsonFile(path, &error)) << error.toStdString();
  EXPECT_EQ(ConfigStore::value(QStringLiteral("font_family")), QStringLiteral("SimSun"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("font_size")), QStringLiteral("14"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("note")),
            QStringLiteral("http://example.com/a//b"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("station_size")), QStringLiteral("0.24"));
}

TEST(ConfigStore, InvalidJsonIsReported)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("bad.json"));
  ASSERT_TRUE(writeText(path, "{ not json"));

  QString error;
  EXPECT_FALSE(ConfigStore::loadJsonFile(path, &error));
  EXPECT_FALSE(error.isEmpty());
}

TEST(ConfigStore, UnifiedDisplaySectionIsLoaded)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  // 统一配置：只取 display 段，protocol/topics 的键不能混进显示参数。
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    // ===== 统一配置 =====
    "version": 1,
    "protocol": { "mode": "v1" },
    "display": {
      "pointcloud_decimation": 2,   // 抽稀
      "canvas_background": "#101418",
      "label_color": "#112233"
    },
    "topics": { "version": 1, "mode": "all" }
  })"));

  QString error;
  ASSERT_TRUE(ConfigStore::loadDisplayConfig(path, &error)) << error.toStdString();
  EXPECT_EQ(ConfigStore::value(QStringLiteral("pointcloud_decimation")), QStringLiteral("2"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("canvas_background")), QStringLiteral("#101418"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("label_color")), QStringLiteral("#112233"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("mode"), QStringLiteral("unset")),
            QStringLiteral("unset"));
}

TEST(ConfigStore, UnifiedWithoutDisplaySectionIsReported)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());

  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({"version": 1, "protocol": {"mode": "v1"}})"));

  QString error;
  EXPECT_FALSE(ConfigStore::loadDisplayConfig(path, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("display"))) << error.toStdString();
}

TEST(ConfigStore, UnifiedConfigPathFoundInWorkingDirectory)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  // 统一配置 + 旧 display.json 同时存在：只认 ant_ui.json，旧文件被忽略。
  ASSERT_TRUE(writeText(root.filePath(QStringLiteral("ant_ui.json")),
                        R"({"version": 1, "display": {"font_size": 12}})"));
  ASSERT_TRUE(writeText(root.filePath(QStringLiteral("display.json")),
                        R"({"font_size": 20})"));

  const QString previous = QDir::currentPath();
  ASSERT_TRUE(QDir::setCurrent(root.path()));
  const QString resolved = ConfigStore::displayConfigPath();
  QDir::setCurrent(previous);

  EXPECT_EQ(resolved, QDir(root.path()).filePath(QStringLiteral("ant_ui.json")));
}

TEST(ConfigStore, LegacyDisplayFileIsIgnored)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString legacy = root.filePath(QStringLiteral("display.json"));
  ASSERT_TRUE(writeText(legacy, R"({"font_size": 20})"));

  const QString previous = QDir::currentPath();
  ASSERT_TRUE(QDir::setCurrent(root.path()));
  const QString resolved = ConfigStore::displayConfigPath();
  QDir::setCurrent(previous);

  EXPECT_TRUE(resolved.isEmpty()) << "旧 display.json 不再参与自动查找";

  // 显式把旧文件交给加载入口也应被拒绝：只认统一配置的 display 段。
  QString error;
  EXPECT_FALSE(ConfigStore::loadDisplayConfig(legacy, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("统一配置"))) << error.toStdString();
}

TEST(ConfigStore, AcceptsUtf8Bom)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  // Windows 记事本默认写 UTF-8 BOM：解析前必须剥掉，否则现场手改的配置会"无效"。
  const QString path = root.filePath(QStringLiteral("bom.json"));
  const QByteArray content =
      QByteArray("\xEF\xBB\xBF") + R"({"version": 1, "display": {"font_size": 13}})";
  ASSERT_TRUE(writeText(path, content));

  QString error;
  ASSERT_TRUE(ConfigStore::loadDisplayConfig(path, &error)) << error.toStdString();
  EXPECT_EQ(ConfigStore::value(QStringLiteral("font_size")), QStringLiteral("13"));
}

TEST(ConfigStore, TeleopSectionLoadsSpeedAndPumpLimits)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "teleop": {
      "hard_max_linear_speed_kmh": 4.0,
      "max_linear_speed_kmh": 3.6,
      "lift_speed_percent": 80,
      "tilt_speed_percent": 20
    }
  })"));

  QString error;
  ASSERT_TRUE(ConfigStore::loadTeleopConfig(path, &error)) << error.toStdString();
  EXPECT_EQ(ConfigStore::value(QStringLiteral("hard_max_linear_speed_kmh")),
            QStringLiteral("4.0"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("max_linear_speed_kmh")), QStringLiteral("3.6"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("lift_speed_percent")), QStringLiteral("80"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("tilt_speed_percent")), QStringLiteral("20"));
}

TEST(ConfigStore, TeleopOnlyConfigIsUnifiedAndFindable)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({"version": 1, "teleop": {"max_linear_speed_kmh": 2.4}})"));

  QJsonObject section;
  QString error;
  EXPECT_EQ(ant_ui::protocol::readConfigSection(
                path, ant_ui::protocol::configSectionTeleop(), &section, &error),
            ant_ui::protocol::ConfigSectionResult::Loaded)
      << error.toStdString();
  EXPECT_DOUBLE_EQ(section.value(QStringLiteral("max_linear_speed_kmh")).toDouble(), 2.4);

  const QString previous = QDir::currentPath();
  ASSERT_TRUE(QDir::setCurrent(root.path()));
  const QString resolved = ConfigStore::teleopConfigPath();
  QDir::setCurrent(previous);
  EXPECT_EQ(resolved, path) << "自动查找应接受只含 teleop 段的统一配置";
}

TEST(ConfigStore, TeleopConfigReportsMissingSection)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  const QString path = root.filePath(QStringLiteral("protocol-only.json"));
  ASSERT_TRUE(writeText(path, R"({"version": 1, "protocol": {"mode": "v1"}})"));

  QString error;
  EXPECT_FALSE(ConfigStore::loadTeleopConfig(path, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("teleop"))) << error.toStdString();
}

TEST(ConfigStore, TeleopDefaultsMatchPointSoundSpeed)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  EXPECT_EQ(ConfigStore::value(QStringLiteral("hard_max_linear_speed_kmh")),
            QStringLiteral("6.5"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("max_linear_speed_kmh")), QStringLiteral("1.8"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("lift_speed_percent")), QStringLiteral("50"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("tilt_speed_percent")), QStringLiteral("50"));
}

TEST(ConfigStore, InstallLoadsTeleopFromUnifiedConfig)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ASSERT_TRUE(writeText(root.filePath(QStringLiteral("ant_ui.json")), R"({
    "version": 1,
    "display": { "pointcloud_decimation": 2 },
    "teleop": {
      "hard_max_linear_speed_kmh": 5.0,
      "max_linear_speed_kmh": 2.7,
      "lift_speed_percent": 70,
      "tilt_speed_percent": 30
    }
  })"));

  const QString previous = QDir::currentPath();
  ASSERT_TRUE(QDir::setCurrent(root.path()));
  ConfigStore::install(root.path());
  QDir::setCurrent(previous);

  EXPECT_EQ(ConfigStore::value(QStringLiteral("hard_max_linear_speed_kmh")),
            QStringLiteral("5.0"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("max_linear_speed_kmh")), QStringLiteral("2.7"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("lift_speed_percent")), QStringLiteral("70"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("tilt_speed_percent")), QStringLiteral("30"));
  ConfigStore::reset();
}

TEST(ConfigStore, DeploymentSectionLoadsPerceptionProfilePaths)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "deployment": {
      "perception_profile_vehicle_path": "config/perception/runtime.yaml",
      "perception_profile_local_path": "/opt/ant/perception/runtime.yaml"
    }
  })"));

  QString error;
  ASSERT_TRUE(ConfigStore::loadDeploymentConfig(path, &error)) << error.toStdString();
  EXPECT_EQ(ConfigStore::value(QStringLiteral("perception_profile_vehicle_path")),
            QStringLiteral("config/perception/runtime.yaml"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("perception_profile_local_path")),
            QStringLiteral("/opt/ant/perception/runtime.yaml"));
  ConfigStore::reset();
}

TEST(ConfigStore, DeploymentOnlyConfigIsUnifiedAndFindable)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "deployment": {
      "perception_profile_vehicle_path": "maps/perception.yaml"
    }
  })"));

  QJsonObject section;
  QString error;
  EXPECT_EQ(ant_ui::protocol::readConfigSection(
                path, ant_ui::protocol::configSectionDeployment(), &section, &error),
            ant_ui::protocol::ConfigSectionResult::Loaded)
      << error.toStdString();
  EXPECT_EQ(section.value(QStringLiteral("perception_profile_vehicle_path")).toString(),
            QStringLiteral("maps/perception.yaml"));

  const QString previous = QDir::currentPath();
  ASSERT_TRUE(QDir::setCurrent(root.path()));
  const QString resolved = ConfigStore::deploymentConfigPath();
  QDir::setCurrent(previous);
  EXPECT_EQ(resolved, path) << "自动查找应接受只含 deployment 段的统一配置";
  ConfigStore::reset();
}

TEST(ConfigStore, DeploymentConfigReportsMissingSection)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  const QString path = root.filePath(QStringLiteral("protocol-only.json"));
  ASSERT_TRUE(writeText(path, R"({"version": 1, "protocol": {"mode": "v1"}})"));

  QString error;
  EXPECT_FALSE(ConfigStore::loadDeploymentConfig(path, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("deployment"))) << error.toStdString();
  ConfigStore::reset();
}

TEST(ConfigStore, InstallLoadsDeploymentFromUnifiedConfig)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ASSERT_TRUE(writeText(root.filePath(QStringLiteral("ant_ui.json")), R"({
    "version": 1,
    "deployment": {
      "perception_profile_local_path": "custom/runtime.yaml"
    }
  })"));

  const QString previous = QDir::currentPath();
  ASSERT_TRUE(QDir::setCurrent(root.path()));
  ConfigStore::install(root.path());
  QDir::setCurrent(previous);

  EXPECT_EQ(ConfigStore::value(QStringLiteral("perception_profile_local_path")),
            QStringLiteral("custom/runtime.yaml"));
  ConfigStore::reset();
}

TEST(DisplayFontSetting, ReadsFamilyAndSize)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      "font_family": "Microsoft YaHei, SimSun",
      "font_size": "14"
    }
  })"));

  DisplayFontSetting setting;
  QString error;
  ASSERT_TRUE(readDisplayFontSetting(path, &setting, &error)) << error.toStdString();
  EXPECT_EQ(setting.family, QStringLiteral("Microsoft YaHei"))
      << "多个字体候选取第一个，与 FontSettings 一致";
  EXPECT_EQ(setting.size, 14) << "字符串形式的字号也要能读回";
}

TEST(DisplayFontSetting, MissingEmptyOrNoDisplayUsesDefaults)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());

  DisplayFontSetting setting;
  setting.family = QStringLiteral("stale");
  setting.size = 9;
  QString error;
  ASSERT_TRUE(readDisplayFontSetting(root.filePath(QStringLiteral("missing.json")),
                                     &setting, &error))
      << error.toStdString();
  EXPECT_TRUE(setting.family.isEmpty());
  EXPECT_EQ(setting.size, 0);

  const QString empty = root.filePath(QStringLiteral("empty.json"));
  ASSERT_TRUE(writeText(empty, QByteArray()));
  ASSERT_TRUE(readDisplayFontSetting(empty, &setting, &error)) << error.toStdString();
  EXPECT_TRUE(setting.family.isEmpty());
  EXPECT_EQ(setting.size, 0);

  const QString noDisplay = root.filePath(QStringLiteral("no-display.json"));
  ASSERT_TRUE(writeText(noDisplay, R"({"version": 1, "protocol": {"mode": "v1"}})"));
  ASSERT_TRUE(readDisplayFontSetting(noDisplay, &setting, &error)) << error.toStdString();
  EXPECT_TRUE(setting.family.isEmpty());
  EXPECT_EQ(setting.size, 0);
}

TEST(DisplayFontSetting, InvalidValuesUseDefaults)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      "font_family": 5,
      "font_size": "abc"
    }
  })"));

  DisplayFontSetting setting;
  QString error;
  ASSERT_TRUE(readDisplayFontSetting(path, &setting, &error)) << error.toStdString();
  EXPECT_TRUE(setting.family.isEmpty());
  EXPECT_EQ(setting.size, 0);
}

TEST(DisplayFontSetting, WriteReplacesValuesAndKeepsComments)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    // 统一配置头注释
    "version": 1,
    "protocol": { "mode": "v1" },
    "display": {
      // 字体注释
      "font_family": "SimSun", // 旧字体
      "font_size": 12,
      "canvas_background": "#101418"
    },
    "topics": { "mode": "all" }
  })"));

  DisplayFontSetting setting;
  setting.family = QStringLiteral("Microsoft YaHei");
  setting.size = 16;
  QString error;
  ASSERT_TRUE(writeDisplayFontSetting(path, setting, &error)) << error.toStdString();

  const QByteArray updated = readBytes(path);
  EXPECT_TRUE(updated.contains("// 统一配置头注释"));
  EXPECT_TRUE(updated.contains("// 字体注释"));
  EXPECT_TRUE(updated.contains("// 旧字体")) << "行内注释不能丢";
  EXPECT_TRUE(updated.contains("\"protocol\": { \"mode\": \"v1\" }"));
  EXPECT_TRUE(updated.contains("\"topics\": { \"mode\": \"all\" }"));
  EXPECT_TRUE(updated.contains("\"canvas_background\": \"#101418\""));
  EXPECT_TRUE(updated.contains("\"font_family\": \"Microsoft YaHei\""));
  EXPECT_TRUE(updated.contains("\"font_size\": 16"));

  DisplayFontSetting readBack;
  ASSERT_TRUE(readDisplayFontSetting(path, &readBack, &error)) << error.toStdString();
  EXPECT_EQ(readBack.family, QStringLiteral("Microsoft YaHei"));
  EXPECT_EQ(readBack.size, 16);
}

TEST(DisplayFontSetting, WriteInsertsMissingKeys)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      // 只有画布键，字体键缺失
      "canvas_background": "#101418"
    }
  })"));

  DisplayFontSetting setting;
  setting.family = QStringLiteral("SimSun");
  setting.size = 15;
  QString error;
  ASSERT_TRUE(writeDisplayFontSetting(path, setting, &error)) << error.toStdString();

  const QByteArray updated = readBytes(path);
  EXPECT_TRUE(updated.contains("// 只有画布键，字体键缺失"));
  EXPECT_TRUE(updated.contains("\"canvas_background\": \"#101418\""));
  DisplayFontSetting readBack;
  ASSERT_TRUE(readDisplayFontSetting(path, &readBack, &error)) << error.toStdString();
  EXPECT_EQ(readBack.family, QStringLiteral("SimSun"));
  EXPECT_EQ(readBack.size, 15);
}

TEST(DisplayFontSetting, WriteAddsDisplaySection)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    // 没有 display 段的统一配置
    "version": 1,
    "protocol": { "mode": "v1" },
    "topics": { "mode": "all" }
  })"));

  DisplayFontSetting setting;
  setting.family = QStringLiteral("SimSun");
  setting.size = 13;
  QString error;
  ASSERT_TRUE(writeDisplayFontSetting(path, setting, &error)) << error.toStdString();

  const QByteArray updated = readBytes(path);
  EXPECT_TRUE(updated.contains("// 没有 display 段的统一配置"));
  EXPECT_TRUE(updated.contains("\"protocol\": { \"mode\": \"v1\" }"));
  EXPECT_TRUE(updated.contains("\"topics\": { \"mode\": \"all\" }"));
  DisplayFontSetting readBack;
  ASSERT_TRUE(readDisplayFontSetting(path, &readBack, &error)) << error.toStdString();
  EXPECT_EQ(readBack.family, QStringLiteral("SimSun"));
  EXPECT_EQ(readBack.size, 13);
}

TEST(DisplayFontSetting, WriteCreatesUnifiedConfig)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_FALSE(QFileInfo::exists(path));

  DisplayFontSetting setting;
  setting.family = QStringLiteral("Microsoft YaHei");
  setting.size = 14;
  QString error;
  ASSERT_TRUE(writeDisplayFontSetting(path, setting, &error)) << error.toStdString();
  ASSERT_TRUE(QFileInfo::exists(path));

  const QByteArray created = readBytes(path);
  EXPECT_TRUE(created.contains("\"version\": 1"));
  EXPECT_TRUE(created.contains("\"display\""));
  DisplayFontSetting readBack;
  ASSERT_TRUE(readDisplayFontSetting(path, &readBack, &error)) << error.toStdString();
  EXPECT_EQ(readBack.family, QStringLiteral("Microsoft YaHei"));
  EXPECT_EQ(readBack.size, 14);
}

TEST(DisplayFontSetting, WriteEmptyFamilyAndZeroSizeResets)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      "font_family": "SimSun",
      "font_size": 16,
      "canvas_background": "#101418"
    }
  })"));

  DisplayFontSetting setting;
  QString error;
  ASSERT_TRUE(writeDisplayFontSetting(path, setting, &error)) << error.toStdString();
  DisplayFontSetting readBack;
  ASSERT_TRUE(readDisplayFontSetting(path, &readBack, &error)) << error.toStdString();
  EXPECT_TRUE(readBack.family.isEmpty());
  EXPECT_EQ(readBack.size, 0);
  EXPECT_TRUE(readBytes(path).contains("\"canvas_background\": \"#101418\""));
}

TEST(DisplayFontSetting, WriteRejectsInvalidJsonWithoutTouchingFile)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  const QByteArray original("{ this is not json // broken\n}");
  ASSERT_TRUE(writeText(path, original));

  DisplayFontSetting setting;
  setting.family = QStringLiteral("SimSun");
  setting.size = 12;
  QString error;
  EXPECT_FALSE(writeDisplayFontSetting(path, setting, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_EQ(readBytes(path), original) << "写入失败不能改动原文件";
}

TEST(DisplayFontSetting, WritePathPrefersExplicitArguments)
{
  const QStringList both{QStringLiteral("ant_ui_config_test"), QStringLiteral("--config"),
                         QStringLiteral("unified.json"),
                         QStringLiteral("--display-config"),
                         QStringLiteral("display.json")};
  EXPECT_EQ(unifiedConfigWritePath(both), QStringLiteral("display.json"))
      << "--display-config 优先于 --config";

  const QStringList unifiedOnly{QStringLiteral("ant_ui_config_test"),
                                QStringLiteral("--config"),
                                QStringLiteral("unified.json")};
  EXPECT_EQ(unifiedConfigWritePath(unifiedOnly), QStringLiteral("unified.json"));
}

TEST(AppTitle, DefaultsToNewDeploymentToolTitle)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  // 显式指定的文件不存在：与 display 配置的优先级一致，不再自动改找
  // 程序目录/当前目录里的 ant_ui.json，直接回退默认标题。
  const QString missing = root.filePath(QStringLiteral("missing.json"));
  const QStringList arguments{QStringLiteral("ant_ui_config_test"),
                              QStringLiteral("--display-config"), missing};

  EXPECT_EQ(resolveWindowTitle(arguments), QStringLiteral("部署工具 v2.3.0"));
  EXPECT_EQ(resolveWindowTitle(arguments), defaultWindowTitle());
}

TEST(AppTitle, ReadsDisplaySectionFromExplicitDisplayConfig)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("title.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": { "window_title": "  测试标题  " }
  })"));

  const QStringList arguments{QStringLiteral("ant_ui_config_test"),
                              QStringLiteral("--display-config"), path};
  EXPECT_EQ(resolveWindowTitle(arguments), QStringLiteral("测试标题"));
}

TEST(AppTitle, ReadsDisplaySectionFromExplicitUnifiedConfig)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "protocol": { "mode": "v1" },
    "display": { "window_title": "统一配置标题" }
  })"));

  const QStringList arguments{QStringLiteral("ant_ui_config_test"), QStringLiteral("--config"),
                              path};
  EXPECT_EQ(resolveWindowTitle(arguments), QStringLiteral("统一配置标题"));
}

TEST(AppTitle, ExplicitConfigWithoutDisplaySectionFallsBack)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("protocol-only.json"));
  ASSERT_TRUE(writeText(path, R"({"version": 1, "protocol": {"mode": "v1"}})"));

  const QStringList arguments{QStringLiteral("ant_ui_config_test"), QStringLiteral("--config"),
                              path};
  EXPECT_EQ(resolveWindowTitle(arguments), defaultWindowTitle());
}

TEST(AppTitle, EmptyWhitespaceOrNonStringFallsBack)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QByteArray payloads[] = {
      R"({"version": 1, "display": {"window_title": ""}})",
      R"({"version": 1, "display": {"window_title": "   "}})",
      R"({"version": 1, "display": {"window_title": 123}})"};

  int index = 0;
  for (const QByteArray& payload : payloads)
  {
    const QString path = root.filePath(QStringLiteral("title-%1.json").arg(index++));
    ASSERT_TRUE(writeText(path, payload));
    const QStringList arguments{QStringLiteral("ant_ui_config_test"),
                                QStringLiteral("--display-config"), path};
    EXPECT_EQ(resolveWindowTitle(arguments), defaultWindowTitle()) << payload.constData();
  }
}

TEST(ModulePages, DefaultsWhenConfigMissing)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString missing = root.filePath(QStringLiteral("missing.json"));
  const QStringList arguments{QStringLiteral("ant_ui_config_test"),
                              QStringLiteral("--display-config"), missing};

  const QVector<ModulePageSetting> settings = resolveModulePageSettings(arguments);
  ASSERT_EQ(settings.size(), 5);
  for (const ModulePageSetting& setting : settings)
  {
    EXPECT_TRUE(setting.visible);
    EXPECT_EQ(setting.title, defaultModulePageTitle(setting.page));
  }
  const ModulePageSetting* perception = findPageSetting(settings, ModulePage::Perception);
  ASSERT_NE(perception, nullptr);
  EXPECT_TRUE(perception->visible);
  EXPECT_EQ(perception->title, QStringLiteral("感知控制台"));
}

TEST(ModulePages, ReadsDisplayPagesVisibilityAndTitles)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      "pages": {
        "deployment":  { "visible": false, "title": "  地图编辑  " },
        "calibration": { "visible": "false", "title": "标定" },
        "tool1":       { "visible": 1, "title": "协议调试台" },
        "tool2":       { "visible": 0 },
        "perception":  { "visible": "on", "title": "  感知  " }
      }
    }
  })"));

  const QStringList arguments{QStringLiteral("ant_ui_config_test"), QStringLiteral("--config"),
                              path};
  const QVector<ModulePageSetting> settings = resolveModulePageSettings(arguments);
  ASSERT_EQ(settings.size(), 5);

  const ModulePageSetting* deployment = findPageSetting(settings, ModulePage::Deployment);
  const ModulePageSetting* calibration = findPageSetting(settings, ModulePage::Calibration);
  const ModulePageSetting* tool1 = findPageSetting(settings, ModulePage::Tool1);
  const ModulePageSetting* tool2 = findPageSetting(settings, ModulePage::Tool2);
  const ModulePageSetting* perception = findPageSetting(settings, ModulePage::Perception);
  ASSERT_NE(deployment, nullptr);
  ASSERT_NE(calibration, nullptr);
  ASSERT_NE(tool1, nullptr);
  ASSERT_NE(tool2, nullptr);
  ASSERT_NE(perception, nullptr);

  EXPECT_FALSE(deployment->visible);
  EXPECT_EQ(deployment->title, QStringLiteral("地图编辑"));
  EXPECT_FALSE(calibration->visible);
  EXPECT_EQ(calibration->title, QStringLiteral("标定"));
  EXPECT_TRUE(tool1->visible);
  EXPECT_EQ(tool1->title, QStringLiteral("协议调试台"));
  EXPECT_FALSE(tool2->visible);
  EXPECT_EQ(tool2->title, QStringLiteral("工具2"));  // 缺 title：回退默认
  EXPECT_TRUE(perception->visible);
  EXPECT_EQ(perception->title, QStringLiteral("感知"));
}

TEST(ModulePages, PerceptionPageCanBeDisabledIndependently)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      "pages": {
        "deployment": { "visible": true, "title": "部署工具" },
        "perception": { "visible": false, "title": "感知控制台" }
      }
    }
  })"));

  const QStringList arguments{QStringLiteral("ant_ui_config_test"), QStringLiteral("--config"),
                              path};
  const QVector<ModulePageSetting> settings = resolveModulePageSettings(arguments);
  ASSERT_EQ(settings.size(), 5);
  const ModulePageSetting* deployment = findPageSetting(settings, ModulePage::Deployment);
  const ModulePageSetting* perception = findPageSetting(settings, ModulePage::Perception);
  ASSERT_NE(deployment, nullptr);
  ASSERT_NE(perception, nullptr);
  EXPECT_TRUE(deployment->visible);
  EXPECT_FALSE(perception->visible);
  EXPECT_EQ(perception->title, QStringLiteral("感知控制台"));
  // 其余没写的页仍按缺省 true 处理，不受 perception=false 影响。
  EXPECT_TRUE(findPageSetting(settings, ModulePage::Calibration)->visible);
  EXPECT_TRUE(findPageSetting(settings, ModulePage::Tool1)->visible);
  EXPECT_TRUE(findPageSetting(settings, ModulePage::Tool2)->visible);
}

TEST(ModulePages, InvalidValuesFallBackToDefaults)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());

  // pages 不是对象：全部使用默认值。
  {
    const QString path = root.filePath(QStringLiteral("pages-array.json"));
    ASSERT_TRUE(writeText(path, R"({
      "version": 1,
      "display": { "pages": [] }
    })"));
    const QStringList arguments{QStringLiteral("ant_ui_config_test"),
                                QStringLiteral("--display-config"), path};
    const QVector<ModulePageSetting> settings = resolveModulePageSettings(arguments);
    ASSERT_EQ(settings.size(), 5);
    for (const ModulePageSetting& setting : settings)
    {
      EXPECT_TRUE(setting.visible);
      EXPECT_EQ(setting.title, defaultModulePageTitle(setting.page));
    }
  }

  // 单个页面的 visible/title 非法：只回退该页，其它页不受影响。
  {
    const QString path = root.filePath(QStringLiteral("pages-invalid.json"));
    ASSERT_TRUE(writeText(path, R"({
      "version": 1,
      "display": {
        "pages": {
          "deployment":  { "visible": "maybe", "title": 123 },
          "calibration": "not-an-object",
          "tool1":       { "title": "   " },
          "perception":  { "visible": "maybe", "title": 456 }
        }
      }
    })"));
    const QStringList arguments{QStringLiteral("ant_ui_config_test"),
                                QStringLiteral("--display-config"), path};
    const QVector<ModulePageSetting> settings = resolveModulePageSettings(arguments);
    ASSERT_EQ(settings.size(), 5);
    for (const ModulePageSetting& setting : settings)
    {
      EXPECT_TRUE(setting.visible);
      EXPECT_EQ(setting.title, defaultModulePageTitle(setting.page))
          << "非法字段应回退内置默认";
    }
  }
}

TEST(ModulePages, AllDisabledForcesDeploymentEnabled)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("all-hidden.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      "pages": {
        "deployment":  { "visible": false, "title": "地图编辑" },
        "calibration": { "visible": false },
        "tool1":       { "visible": false },
        "tool2":       { "visible": false },
        "perception":  { "visible": false }
      }
    }
  })"));

  const QStringList arguments{QStringLiteral("ant_ui_config_test"), QStringLiteral("--config"),
                              path};
  const QVector<ModulePageSetting> settings = resolveModulePageSettings(arguments);
  ASSERT_EQ(settings.size(), 5);
  EXPECT_TRUE(settings.at(0).visible) << "所有模块页全禁用时必须强制启用第一页";
  EXPECT_EQ(settings.at(0).title, QStringLiteral("地图编辑"));
  EXPECT_FALSE(settings.at(1).visible);
  EXPECT_FALSE(settings.at(2).visible);
  EXPECT_FALSE(settings.at(3).visible);
  EXPECT_FALSE(settings.at(4).visible);
}

TEST(ModulePages, ExplicitDisplayConfigWinsOverUnifiedConfig)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString unified = root.filePath(QStringLiteral("ant_ui.json"));
  const QString display = root.filePath(QStringLiteral("display-only.json"));
  ASSERT_TRUE(writeText(unified, R"({
    "version": 1,
    "display": { "pages": { "deployment": { "visible": false, "title": "统一配置" } } }
  })"));
  ASSERT_TRUE(writeText(display, R"({
    "version": 1,
    "display": { "pages": { "deployment": { "visible": true, "title": "显示配置" } } }
  })"));

  const QStringList arguments{QStringLiteral("ant_ui_config_test"), QStringLiteral("--config"),
                              unified, QStringLiteral("--display-config"), display};
  const QVector<ModulePageSetting> settings = resolveModulePageSettings(arguments);
  ASSERT_EQ(settings.size(), 5);
  EXPECT_TRUE(settings.at(0).visible);
  EXPECT_EQ(settings.at(0).title, QStringLiteral("显示配置"));
}

TEST(ModulePages, NestedPagesKeepFlatDisplayKeys)
{
  ConfigStore::reset();
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ConfigStore::install(root.path());

  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      "pointcloud_decimation": 2,
      "pages": { "deployment": { "title": "地图编辑" } }
    }
  })"));

  QString error;
  ASSERT_TRUE(ConfigStore::loadDisplayConfig(path, &error)) << error.toStdString();
  EXPECT_EQ(ConfigStore::value(QStringLiteral("pointcloud_decimation")), QStringLiteral("2"));
  EXPECT_EQ(ConfigStore::value(QStringLiteral("pages"), QStringLiteral("unset")),
            QStringLiteral("unset"))
      << "嵌套 pages 不应被当成平铺字符串写进 paramStore";

  const QStringList arguments{QStringLiteral("ant_ui_config_test"),
                              QStringLiteral("--display-config"), path};
  const QVector<ModulePageSetting> settings = resolveModulePageSettings(arguments);
  EXPECT_EQ(settings.at(0).title, QStringLiteral("地图编辑"));
}

TEST(ModulePages, VersionLabelFollowsPageKeyNotTitle)
{
  EXPECT_EQ(versionLabelTextForKey(QStringLiteral("deployment")),
            QStringLiteral("版本号：v2.3.0"));
  EXPECT_EQ(versionLabelTextForKey(QStringLiteral("tool1")), QStringLiteral("版本号：待定"));
  EXPECT_EQ(versionLabelTextForKey(QString()), QStringLiteral("版本号：待定"));
}

TEST(MenuBarSettings, DefaultsMatchCurrentBehavior)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString missing = root.filePath(QStringLiteral("missing.json"));
  const QStringList arguments{QStringLiteral("ant_ui_config_test"),
                              QStringLiteral("--display-config"), missing};

  const QVector<MenuBarItemSetting> settings = resolveMenuBarSettings(arguments);
  ASSERT_EQ(settings.size(), static_cast<int>(MenuBarItem::Count));
  const MenuBarItem visibleItems[] = {
      MenuBarItem::File,      MenuBarItem::VehicleFile, MenuBarItem::Window,
      MenuBarItem::Log,       MenuBarItem::Settings,    MenuBarItem::Shortcuts,
      MenuBarItem::Help,
  };
  for (const MenuBarItem item : visibleItems)
  {
    const MenuBarItemSetting* setting = findMenuSetting(settings, item);
    ASSERT_NE(setting, nullptr) << ant_ui::ui::menuBarItemKey(item).toStdString();
    EXPECT_TRUE(setting->visible) << ant_ui::ui::menuBarItemKey(item).toStdString();
    EXPECT_TRUE(defaultMenuBarItemVisible(item));
  }
  const MenuBarItemSetting* exportSetting = findMenuSetting(settings, MenuBarItem::Export);
  const MenuBarItemSetting* runSetting = findMenuSetting(settings, MenuBarItem::Run);
  ASSERT_NE(exportSetting, nullptr);
  ASSERT_NE(runSetting, nullptr);
  EXPECT_FALSE(exportSetting->visible);
  EXPECT_FALSE(runSetting->visible);
  EXPECT_TRUE(anyMenuBarItemVisible(settings));
}

TEST(MenuBarSettings, ReadsDisplayMenusVisibility)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      "menus": {
        "file": false,
        "export": "on",
        "run": 1,
        "vehicle_file": "false",
        "window": 0,
        "log": true,
        "settings": false,
        "shortcuts": "yes",
        "help": false
      }
    }
  })"));

  const QStringList arguments{QStringLiteral("ant_ui_config_test"), QStringLiteral("--config"),
                              path};
  const QVector<MenuBarItemSetting> settings = resolveMenuBarSettings(arguments);
  const struct
  {
    MenuBarItem item;
    bool visible;
  } expected[] = {
      {MenuBarItem::File, false},        {MenuBarItem::Export, true},
      {MenuBarItem::Run, true},          {MenuBarItem::VehicleFile, false},
      {MenuBarItem::Window, false},      {MenuBarItem::Log, true},
      {MenuBarItem::Settings, false},    {MenuBarItem::Shortcuts, true},
      {MenuBarItem::Help, false},
  };
  for (const auto& item : expected)
  {
    const MenuBarItemSetting* setting = findMenuSetting(settings, item.item);
    ASSERT_NE(setting, nullptr) << ant_ui::ui::menuBarItemKey(item.item).toStdString();
    EXPECT_EQ(setting->visible, item.visible)
        << ant_ui::ui::menuBarItemKey(item.item).toStdString();
  }
  EXPECT_TRUE(anyMenuBarItemVisible(settings));
}

TEST(MenuBarSettings, InvalidValuesFallBackToDefaults)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      "menus": "not-an-object"
    }
  })"));
  QStringList arguments{QStringLiteral("ant_ui_config_test"), QStringLiteral("--config"), path};
  QVector<MenuBarItemSetting> settings = resolveMenuBarSettings(arguments);
  ASSERT_EQ(settings.size(), static_cast<int>(MenuBarItem::Count));
  EXPECT_TRUE(findMenuSetting(settings, MenuBarItem::File)->visible);
  EXPECT_FALSE(findMenuSetting(settings, MenuBarItem::Run)->visible);

  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      "menus": {
        "file": "maybe",
        "export": "maybe"
      }
    }
  })"));
  settings = resolveMenuBarSettings(arguments);
  EXPECT_TRUE(findMenuSetting(settings, MenuBarItem::File)->visible)
      << "非法值保留默认（file 默认显示）";
  EXPECT_FALSE(findMenuSetting(settings, MenuBarItem::Export)->visible)
      << "非法值保留默认（export 默认隐藏）";
}

TEST(MenuBarSettings, AllHiddenHidesWholeMenuBar)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString path = root.filePath(QStringLiteral("ant_ui.json"));
  ASSERT_TRUE(writeText(path, R"({
    "version": 1,
    "display": {
      "menus": {
        "file": false, "export": false, "run": false,
        "vehicle_file": false, "window": false, "log": false,
        "settings": false, "shortcuts": false, "help": false
      }
    }
  })"));
  const QStringList arguments{QStringLiteral("ant_ui_config_test"), QStringLiteral("--config"),
                              path};
  const QVector<MenuBarItemSetting> settings = resolveMenuBarSettings(arguments);
  for (const MenuBarItemSetting& setting : settings)
  {
    EXPECT_FALSE(setting.visible);
  }
  EXPECT_FALSE(anyMenuBarItemVisible(settings));
}

TEST(LocalFs, AtomicWriteAndRead)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  LocalFs fs(root.path());

  QString error;
  ASSERT_TRUE(fs.writeAtomically(QStringLiteral("a/b.txt"), "hello", {}, &error))
      << error.toStdString();

  EXPECT_TRUE(fs.exists(QStringLiteral("a/b.txt")));
  EXPECT_EQ(fs.read(QStringLiteral("a/b.txt")), QByteArray("hello"));

  FileEntry entry;
  ASSERT_TRUE(fs.stat(QStringLiteral("a/b.txt"), &entry));
  EXPECT_EQ(entry.size, 5);
  EXPECT_FALSE(entry.isDirectory);
}

TEST(LocalFs, ConflictDetectionRefusesStaleWrite)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  LocalFs fs(root.path());

  QString error;
  ASSERT_TRUE(fs.writeAtomically(QStringLiteral("map.json"), "v1", {}, &error));

  const QByteArray goodHash = LocalFs::sha256Of("v1");
  ASSERT_TRUE(fs.writeAtomically(QStringLiteral("map.json"), "v2", goodHash, &error))
      << error.toStdString();
  EXPECT_EQ(fs.read(QStringLiteral("map.json")), QByteArray("v2"));

  // 用过期 hash 再写：必须拒绝，且文件保持 v2
  ASSERT_FALSE(fs.writeAtomically(QStringLiteral("map.json"), "v3", goodHash, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_EQ(fs.read(QStringLiteral("map.json")), QByteArray("v2"));
}

TEST(LocalFs, BackupCopiesDirectoryTree)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  LocalFs fs(root.path());

  QString error;
  ASSERT_TRUE(fs.writeAtomically(QStringLiteral("maps/nodes.json"), "[]", {}, &error));
  ASSERT_TRUE(fs.writeAtomically(QStringLiteral("maps/edges.json"), "[]", {}, &error));

  ASSERT_TRUE(fs.backupDirectory(QStringLiteral("maps"), QStringLiteral("backups/b1"), &error))
      << error.toStdString();

  LocalFs raw(root.path());
  EXPECT_TRUE(raw.exists(QStringLiteral("backups/b1/nodes.json")));
  EXPECT_TRUE(raw.exists(QStringLiteral("backups/b1/edges.json")));
}

TEST(LocalFs, BackupOfMissingDirectoryFails)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  LocalFs fs(root.path());

  QString error;
  EXPECT_FALSE(fs.backupDirectory(QStringLiteral("nope"), QStringLiteral("b"), &error));
  EXPECT_FALSE(error.isEmpty());
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}
