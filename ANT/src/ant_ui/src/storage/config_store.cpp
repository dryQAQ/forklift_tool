#include "ant_ui/storage/config_store.h"

#include "ant_ui/protocol/config_file.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QJsonValue>
#include <QSettings>

#include <algorithm>

#include <ros/marker_array_sink.h>

namespace ant_ui
{
namespace view
{
namespace
{

QString& dataRootStorage()
{
  static QString root;
  return root;
}

/** 工具里用到的默认参数：与它的 launch 文件默认值保持一致。 */
void applyDefaults()
{
  auto& store = ::ant_ui::compat::paramStore();

  // forklift_nav_editor.launch 的默认值
  store["pointcloud_decimation"] = "5";
  store["canvas_background"] = defaultCanvasBackground().toStdString();
  // 站点名标签文字颜色（画布）；设置窗口保存的是 param/label_color 本机覆盖值。
  store["label_color"] = defaultStationLabelColor().toStdString();
  // 库位名称/编号默认不上画布（库位站点标签只显示站点 ID）；见 display.show_stock_label。
  store["show_stock_label"] = "false";
  // 右侧「站点/路线」页宽度（px，280–640）；缺省贴最小宽度 280。
  store["station_route_panel_width"] = "280";
  // ---- 需求 7/8/9/12/15：画布图元样式默认值 ----
  // 与 ant_ui.json 的 display 段同键；配置文件缺键时用这里的默认值。
  store["station_color"] = defaultStationColor().toStdString();
  store["route_color"] = defaultRouteColor().toStdString();
  store["arrow_color"] = defaultArrowColor().toStdString();
  store["line_width"] = "0.024";
  store["route_type_color_enabled"] = "false";
  store["station_label_bold"] = "true";
  store["charge_color"] = "#17a673";
  store["stop_color"] = "#d9534f";
  store["charge_box_color"] = "#17a673";
  store["stop_box_color"] = "#d9534f";
  // 充电点/停止点方框默认 1m 正方形、不透明度 0.5；边长配 0 时沿用库位几何/connect_box_size_m。
  store["charge_box_size_m"] = "1";
  store["stop_box_size_m"] = "1";
  // 各类属性点方框透明度独立配置（0.05–1.0）；旧 attribute_box_alpha 已废弃且不再读取。
  // 这里只是缺省值：ant_ui.json 的 display 段里存在同名键时，loadDisplayConfig
  // 会在后面用配置值覆盖，不能让默认值反过来盖住现场配置。
  store["charge_box_alpha"] = "0.5";
  store["stop_box_alpha"] = "0.5";
  store["show_station_icons"] = "false";
  store["connect_box_color"] = "#ff9a2e";
  store["connect_box_size_m"] = "1.2";
  store["connect_box_alpha"] = "1";
  // 门控/梯控方框显示大小（米）与默认不透明度 0.5；独立于普通对接点的配置，
  // 缺省不再回退 connect_box_alpha。
  store["door_box_size_m"] = "1.2";
  store["door_box_alpha"] = "0.5";
  store["elevator_box_size_m"] = "1.2";
  store["elevator_box_alpha"] = "0.5";
  // 兼容旧配置保留；对接点已不再在画布上显示属性文字标签，此值不参与渲染。
  store["connect_label_text_height"] = "0.35";
  // 右侧路线页「路线列表」下拉框高度（px，40–300）；缺省 90（原 180 的一半）。
  store["route_list_height"] = "90";
  // 需求 13：六个界面区域的皮肤配色（display.theme_*）；悬停/选中/边框等由背景、
  // 前景和强调色派生。缺省、非法的颜色值回退到这些默认值。
  store["theme_top_bar_bg"] = "#ffffff";
  store["theme_top_bar_fg"] = "#35475a";
  store["theme_tool_menu_bar_bg"] = "#2e3235";
  store["theme_tool_action_bar_fg"] = "#cfd7df";
  store["theme_station_route_bg"] = "#2b2f33";
  store["theme_station_route_fg"] = "#ffffff";
  store["theme_tool_sidebar_bg"] = "#262a2d";
  store["theme_tool_sidebar_fg"] = "#d6dde4";
  store["theme_status_bar_bg"] = "#ffffff";
  store["theme_status_bar_fg"] = "#526274";
  store["theme_accent"] = "#4a90d9";
  // 界面风格：0 = 保持 display.theme_* 的原有配色（默认）；1 = 使用风格 1 的
  // 六区背景与站点操作按钮配色（见 app_theme.h 的 styleOneRegionBackground）。
  store["style"] = "0";
  // 区域站点高亮（需求 12 修订）：默认半透明黑色圆形区域；颜色/透明度/尺寸/周期
  // 都可在 ant_ui.json 的 display 段覆盖。面积直径 = zone_highlight_scale × station_size。
  store["zone_highlight_color"] = "#000000";
  store["zone_highlight_alpha"] = "0.4";
  store["zone_highlight_scale"] = "3.2";
  store["zone_flash_period_ms"] = "800";
  store["canvas_hint_font_size"] = "20";
  // ---- 需求 5/16：导出与批量点云的预算（超界时使用点夹取/抽稀，不静默 OOM）----
  store["export_image_long_side"] = "4096";
  store["export_image_max_pixels"] = "25000000";
  store["pointcloud_batch_cache_floors"] = "2";
  store["pointcloud_batch_points_per_floor_limit"] = "6000000";
  store["pointcloud_display_mode"] = "auto";
  store["json_marker_render_mode"] = "batched";
  store["rviz_render_mode"] = "adaptive";
  store["rviz_idle_timeout_ms"] = "250";
  store["max_backup_count"] = "10";
  store["enable_log_print"] = "true";
  store["active_code_timeout_ms"] = "2000";
  store["external_pointcloud_topic"] = "/points_map";
  store["imported_pointcloud_topic"] = "/points_map_deploy_downsampled";
  // 车体默认用图片显示（详见 display.vehicle_display_mode）；缺图时回退 STL/方块+箭头。
  store["vehicle_display_mode"] = "png";
  store["vehicle_image"] = ":/agv-6.png";
  store["vehicle_image_length_m"] = "2.0";
  // 内部硬上限默认 6.5 km/h（配置只能调低）；控制页可选速度默认 1.8 km/h。
  store["hard_max_linear_speed_kmh"] = "6.5";
  store["max_linear_speed_kmh"] = "1.8";
  store["lift_speed_percent"] = "50";
  store["tilt_speed_percent"] = "50";
}

}  // namespace

void ConfigStore::install(const QString& dataRoot)
{
  const QString root = dataRoot.isEmpty() ? QCoreApplication::applicationDirPath() : dataRoot;
  dataRootStorage() = QDir(root).absolutePath();
  ::ant_ui::compat::setPackagePath(dataRootStorage().toStdString());

  auto& store = ::ant_ui::compat::paramStore();
  if (store.empty())
  {
    applyDefaults();
  }

  // 显示配置（抽稀系数/画布主题）：--display-config > ant_ui.json 的 display 段。
  // 必须在 QSettings 覆盖之前加载。区域配色与旧风格开关只读显示配置。
  const QString displayConfig = displayConfigPath();
  if (!displayConfig.isEmpty())
  {
    QString displayError;
    if (!loadDisplayConfig(displayConfig, &displayError))
    {
      qWarning().noquote() << QStringLiteral("显示配置无效，使用默认值：%1").arg(displayError);
    }
    else
    {
      qInfo().noquote() << QStringLiteral("显示配置：%1").arg(displayConfig);
    }
  }

  // 点动控制配置（速度上限）：与 display 分开加载，文件没有 teleop 段时保持默认。
  // 必须有段才读，避免显式 --config 里只写 protocol/display 时误报“缺少 teleop 段”。
  const QString teleopConfig = teleopConfigPath();
  if (!teleopConfig.isEmpty() &&
      protocol::configFileHasSection(teleopConfig, protocol::configSectionTeleop()))
  {
    QString teleopError;
    if (!loadTeleopConfig(teleopConfig, &teleopError))
    {
      qWarning().noquote() << QStringLiteral("点动配置无效，使用默认速度上限：%1")
                                  .arg(teleopError);
    }
    else
    {
      qInfo().noquote() << QStringLiteral("点动配置：%1").arg(teleopConfig);
    }
  }

  // 部署工具配置（感知配置模板路径等）：没有 deployment 段时全部用内置默认。
  const QString deploymentConfig = deploymentConfigPath();
  if (!deploymentConfig.isEmpty() &&
      protocol::configFileHasSection(deploymentConfig, protocol::configSectionDeployment()))
  {
    QString deploymentError;
    if (!loadDeploymentConfig(deploymentConfig, &deploymentError))
    {
      qWarning().noquote() << QStringLiteral("部署工具配置无效，使用默认路径：%1")
                                  .arg(deploymentError);
    }
    else
    {
      qInfo().noquote() << QStringLiteral("部署工具配置：%1").arg(deploymentConfig);
    }
  }

  // 允许用 QSettings 覆盖（现场可改，不必重编译）。
  //
  // 边界：QSettings 的默认构造函数按 organizationName/applicationName 定位设置。  // 两者为空时 Qt 会落到**与其他 Qt 程序共享的默认位置**，读写它等于越过本项目
  // 的边界（字体/参数会串到别的程序，或读到别人的值）。正常启动路径在 main.cpp
  // 里已设置 ANT / ANT UI；这里防的是"忘了设身份"的调用方与测试。
  if (QCoreApplication::organizationName().isEmpty() ||
      QCoreApplication::applicationName().isEmpty())
  {
    qWarning().noquote()
        << QStringLiteral("跳过 QSettings 参数覆盖：未设置 organizationName/applicationName"
                          "（避免读写与其他 Qt 程序共享的默认设置位置）");
    return;
  }

  QSettings settings;
  const QStringList keys = settings.allKeys();
  for (const QString& key : keys)
  {
    if (key.startsWith(QStringLiteral("param/")) &&
        !key.startsWith(QStringLiteral("param/theme_")) &&
        key != QLatin1String("param/style"))
    {
      store[key.mid(6).toStdString()] = settings.value(key).toString().toStdString();
    }
  }
}

QString ConfigStore::dataRoot()
{
  return dataRootStorage().isEmpty() ? QCoreApplication::applicationDirPath()
                                     : dataRootStorage();
}

QString ConfigStore::displayConfigPath()
{
  const QStringList arguments = QCoreApplication::arguments();
  const QString explicitDisplay =
      protocol::configArgumentValue(arguments, QStringLiteral("--display-config"));
  if (!explicitDisplay.isEmpty())
  {
    return explicitDisplay;
  }
  // --config > 程序目录/当前目录/用户目录的 ant_ui.json（display 段）。
  // 旧 display.json 不再读取。
  const QString explicitUnified = protocol::explicitUnifiedConfigPath(arguments);
  if (!explicitUnified.isEmpty())
  {
    return explicitUnified;
  }
  const QString unified = protocol::autoUnifiedConfigPath();
  if (!unified.isEmpty() &&
      protocol::configFileHasSection(unified, protocol::configSectionDisplay()))
  {
    return unified;
  }
  return {};
}

QString ConfigStore::value(const QString& key, const QString& fallback)
{
  const auto& store = ::ant_ui::compat::paramStore();
  const auto it = store.find(key.toStdString());
  if (it == store.end())
  {
    return fallback;
  }
  return QString::fromStdString(it->second);
}

bool ConfigStore::boolValue(const QString& key, bool fallback)
{
  const auto& store = ::ant_ui::compat::paramStore();
  const auto it = store.find(key.toStdString());
  if (it == store.end())
  {
    return fallback;
  }
  const QString text = QString::fromStdString(it->second).trimmed().toLower();
  // 与 display.pages / display.menus 的既有解析保持一致：true/1/on/yes。
  if (text == QLatin1String("true") || text == QLatin1String("1") ||
      text == QLatin1String("on") || text == QLatin1String("yes"))
  {
    return true;
  }
  if (text == QLatin1String("false") || text == QLatin1String("0") ||
      text == QLatin1String("off") || text == QLatin1String("no") ||
      text.isEmpty())
  {
    return false;
  }
  qWarning().noquote()
      << QStringLiteral("配置 %1=%2 不是布尔值（可用 true/false、1/0、on/off、yes/no），"
                        "使用默认 %3")
             .arg(key, text, fallback ? QStringLiteral("true") : QStringLiteral("false"));
  return fallback;
}

int ConfigStore::intValue(const QString& key, int fallback, int minValue, int maxValue)
{
  // fallback 本身也要在范围内，避免调用方传错默认值时越界。
  const int safeMin = std::min(minValue, maxValue);
  const int safeMax = std::max(minValue, maxValue);
  if (fallback < safeMin || fallback > safeMax)
  {
    qWarning().noquote() << QStringLiteral("配置 %1 的默认值 %2 超出范围 %3–%4，按范围夹取")
                                .arg(key)
                                .arg(fallback)
                                .arg(safeMin)
                                .arg(safeMax);
    fallback = std::clamp(fallback, safeMin, safeMax);
  }

  const auto& store = ::ant_ui::compat::paramStore();
  const auto it = store.find(key.toStdString());
  if (it == store.end())
  {
    return fallback;
  }
  const QString text = QString::fromStdString(it->second).trimmed();
  bool ok = false;
  const int parsed = text.toInt(&ok);
  if (!ok)
  {
    qWarning().noquote() << QStringLiteral("配置 %1=%2 不是整数，使用默认 %3")
                                .arg(key, text)
                                .arg(fallback);
    return fallback;
  }
  if (parsed < safeMin || parsed > safeMax)
  {
    qWarning().noquote() << QStringLiteral("配置 %1=%2 超出范围 %3–%4，使用默认 %5")
                                .arg(key)
                                .arg(parsed)
                                .arg(safeMin)
                                .arg(safeMax)
                                .arg(fallback);
    return fallback;
  }
  return parsed;
}

int ConfigStore::pointCloudImageImportFormat()
{
  return intValue(QStringLiteral("pointcloud_image_import_format"), 1, 0, 1);
}

void ConfigStore::setValue(const QString& key, const QString& value)
{
  ::ant_ui::compat::paramStore()[key.toStdString()] = value.toStdString();
}

void ConfigStore::writeParamOverride(QSettings& settings, const QString& key,
                                     const QString& value)
{
  // QSettings 使用 param/ 前缀，运行期 ConfigStore 始终使用裸键；两个命名空间不同，
  // 必须分别按各自的键写入，不能把带前缀的 QSettings 键直接塞给 ConfigStore。
  const QString settingsKey = QStringLiteral("param/") + key;
  if (value.isEmpty())
  {
    settings.remove(settingsKey);
  }
  else
  {
    settings.setValue(settingsKey, value);
  }
  setValue(key, value);
}

void ConfigStore::removeValue(const QString& key)
{
  ::ant_ui::compat::paramStore().erase(key.toStdString());
}

bool ConfigStore::loadJsonFile(const QString& path, QString* error)
{
  QJsonObject object;
  if (!protocol::readConfigObject(path, &object, error))
  {
    return false;
  }
  applyConfigObject(object);
  return true;
}

bool ConfigStore::loadDisplayConfig(const QString& path, QString* error)
{
  // 只认统一配置里的 display 段；旧 display.json 不再读取。
  QJsonObject section;
  const protocol::ConfigSectionResult result =
      protocol::readConfigSection(path, protocol::configSectionDisplay(), &section, error);
  if (result == protocol::ConfigSectionResult::Failed)
  {
    return false;
  }
  if (result == protocol::ConfigSectionResult::Missing)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("%1 没有 display 段").arg(path);
    }
    return false;
  }
  applyConfigObject(section);
  return true;
}

QString ConfigStore::teleopConfigPath()
{
  // --config 优先；自动查找只认带 teleop 段的 ant_ui.json，避免把只有
  // protocol/display 的文件误当成点动配置。没有专用 --teleop-config 参数。
  const QString explicitUnified =
      protocol::explicitUnifiedConfigPath(QCoreApplication::arguments());
  if (!explicitUnified.isEmpty())
  {
    return explicitUnified;
  }
  const QString unified = protocol::autoUnifiedConfigPath();
  if (!unified.isEmpty() &&
      protocol::configFileHasSection(unified, protocol::configSectionTeleop()))
  {
    return unified;
  }
  return {};
}

bool ConfigStore::loadTeleopConfig(const QString& path, QString* error)
{
  QJsonObject section;
  const protocol::ConfigSectionResult result =
      protocol::readConfigSection(path, protocol::configSectionTeleop(), &section, error);
  if (result == protocol::ConfigSectionResult::Failed)
  {
    return false;
  }
  if (result == protocol::ConfigSectionResult::Missing)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("%1 没有 teleop 段").arg(path);
    }
    return false;
  }
  applyConfigObject(section);
  return true;
}

QString ConfigStore::deploymentConfigPath()
{
  // --config 优先；自动查找只认带 deployment 段的 ant_ui.json，避免把只有
  // protocol/display 的文件误当成部署工具配置。没有专用 --deployment-config 参数。
  const QString explicitUnified =
      protocol::explicitUnifiedConfigPath(QCoreApplication::arguments());
  if (!explicitUnified.isEmpty())
  {
    return explicitUnified;
  }
  const QString unified = protocol::autoUnifiedConfigPath();
  if (!unified.isEmpty() &&
      protocol::configFileHasSection(unified, protocol::configSectionDeployment()))
  {
    return unified;
  }
  return {};
}

bool ConfigStore::loadDeploymentConfig(const QString& path, QString* error)
{
  QJsonObject section;
  const protocol::ConfigSectionResult result =
      protocol::readConfigSection(path, protocol::configSectionDeployment(), &section, error);
  if (result == protocol::ConfigSectionResult::Failed)
  {
    return false;
  }
  if (result == protocol::ConfigSectionResult::Missing)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("%1 没有 deployment 段").arg(path);
    }
    return false;
  }
  applyConfigObject(section);
  return true;
}

void ConfigStore::applyConfigObject(const QJsonObject& object)
{
  for (auto it = object.constBegin(); it != object.constEnd(); ++it)
  {
    const QJsonValue value = it.value();
    if (value.isString())
    {
      setValue(it.key(), value.toString());
    }
    else if (value.isDouble())
    {
      setValue(it.key(), QString::number(value.toDouble()));
    }
    else if (value.isBool())
    {
      setValue(it.key(), value.toBool() ? QStringLiteral("true") : QStringLiteral("false"));
    }
  }
}

QJsonObject ConfigStore::snapshot()
{
  QJsonObject object;
  for (const auto& entry : ::ant_ui::compat::paramStore())
  {
    object.insert(QString::fromStdString(entry.first), QString::fromStdString(entry.second));
  }
  return object;
}

void ConfigStore::reset()
{
  ::ant_ui::compat::paramStore().clear();
  dataRootStorage().clear();
  ::ant_ui::compat::setPackagePath(std::string());
}

}  // namespace view
}  // namespace ant_ui
