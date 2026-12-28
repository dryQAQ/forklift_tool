/**
 * @file menu_settings.h
 * @brief 全局菜单栏各项的显示/隐藏：内置默认 + ant_ui.json 的 display.menus 段。
 *
 * 现场可在统一配置里写：
 *
 *   "display": {
 *     "menus": {
 *       "file": true,
 *       "export": false,
 *       "run": false,
 *       "vehicle_file": true,
 *       "window": true,
 *       "log": true,
 *       "settings": true,
 *       "shortcuts": true,
 *       "help": true
 *     }
 *   }
 *
 * - key 固定，不能改；未写的项使用内置默认；
 * - 内置默认与修改前行为一致：`export`/`run` 默认隐藏（代码中保留 action，
 *   不对用户显示），其余默认显示；
 * - `visible=false` 只隐藏菜单栏入口，不销毁菜单/action：程序内触发、
 *   快捷键与测试仍可访问（与 `display.pages` 的“整页禁用”不同）；
 * - 所有项都隐藏时，整个菜单栏一起隐藏（不留下空条）。
 *
 * 配置查找顺序与其他 display 键一致：
 *   --display-config > --config > 程序目录/当前目录/用户配置目录的 ant_ui.json
 *   > 内置默认值。
 *
 * 头文件内联实现，不需要新增 .cpp 进入 qmake / CMake 清单。
 */
#ifndef ANT_UI_UI_MENU_SETTINGS_H
#define ANT_UI_UI_MENU_SETTINGS_H

#include "ant_ui/protocol/config_file.h"

#include <QCoreApplication>
#include <QDebug>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QVector>

namespace ant_ui
{
namespace ui
{

/** @brief 全局菜单栏各项的稳定身份；顺序 = 菜单栏从左到右的创建顺序。 */
enum class MenuBarItem
{
  File = 0,
  Export = 1,
  Run = 2,
  VehicleFile = 3,
  Window = 4,
  Log = 5,
  Settings = 6,
  Shortcuts = 7,
  Help = 8,
  Count = 9,
};

/** @brief 菜单项身份 → display.menus 里的固定 key。 */
inline QString menuBarItemKey(MenuBarItem item)
{
  switch (item)
  {
    case MenuBarItem::File:
      return QStringLiteral("file");
    case MenuBarItem::Export:
      return QStringLiteral("export");
    case MenuBarItem::Run:
      return QStringLiteral("run");
    case MenuBarItem::VehicleFile:
      return QStringLiteral("vehicle_file");
    case MenuBarItem::Window:
      return QStringLiteral("window");
    case MenuBarItem::Log:
      return QStringLiteral("log");
    case MenuBarItem::Settings:
      return QStringLiteral("settings");
    case MenuBarItem::Shortcuts:
      return QStringLiteral("shortcuts");
    case MenuBarItem::Help:
      return QStringLiteral("help");
    case MenuBarItem::Count:
      break;
  }
  return QString();
}

/** @brief 没有配置覆盖时某项是否显示（必须与修改前的菜单栏行为一致）。 */
inline bool defaultMenuBarItemVisible(MenuBarItem item)
{
  // 导出/运行入口此前只保留 action、不在菜单栏显示；其余默认可见。
  return item != MenuBarItem::Export && item != MenuBarItem::Run &&
         item != MenuBarItem::Count;
}

/** @brief 一个菜单项的最终设置。 */
struct MenuBarItemSetting
{
  MenuBarItem item{MenuBarItem::File};
  bool visible{true};
};

/** @brief 内置默认：导出/运行隐藏，其余显示。 */
inline QVector<MenuBarItemSetting> defaultMenuBarSettings()
{
  QVector<MenuBarItemSetting> settings;
  settings.reserve(static_cast<int>(MenuBarItem::Count));
  for (int i = 0; i < static_cast<int>(MenuBarItem::Count); ++i)
  {
    const MenuBarItem item = static_cast<MenuBarItem>(i);
    settings.append(MenuBarItemSetting{item, defaultMenuBarItemVisible(item)});
  }
  return settings;
}

/** @brief 读取菜单配置的文件路径；没有配置时返回空。 */
inline QString menuSettingsConfigPath(const QStringList& arguments)
{
  const QString explicitDisplay =
      protocol::configArgumentValue(arguments, QStringLiteral("--display-config"));
  if (!explicitDisplay.isEmpty())
  {
    return explicitDisplay;
  }
  const QString explicitUnified = protocol::explicitUnifiedConfigPath(arguments);
  if (!explicitUnified.isEmpty())
  {
    return explicitUnified;
  }
  return protocol::autoUnifiedConfigPath();
}

/**
 * @brief 读 visible 开关：true/false 最规范，现场手写的 0/1、on/off 也接受。
 *
 * 非法值保留默认并告警，不阻断启动（口径与 display.pages.visible 一致）。
 */
inline bool parseMenuBarVisible(const QJsonValue& value, bool fallback, const QString& label)
{
  if (value.isUndefined() || value.isNull())
  {
    return fallback;
  }
  if (value.isBool())
  {
    return value.toBool();
  }
  if (value.isDouble())
  {
    return value.toDouble() != 0.0;
  }
  if (value.isString())
  {
    const QString text = value.toString().trimmed().toLower();
    if (text == QStringLiteral("true") || text == QStringLiteral("1") ||
        text == QStringLiteral("on") || text == QStringLiteral("yes"))
    {
      return true;
    }
    if (text == QStringLiteral("false") || text == QStringLiteral("0") ||
        text == QStringLiteral("off") || text == QStringLiteral("no"))
    {
      return false;
    }
  }

  qWarning().noquote() << QStringLiteral("菜单栏配置 %1：visible 不是布尔值，保留默认 %2")
                              .arg(label, fallback ? QStringLiteral("true")
                                                   : QStringLiteral("false"));
  return fallback;
}

/**
 * @brief 解析 display.menus，返回定长菜单项设置。
 *
 * 配置缺失、没有 display 段或没有 menus 段时返回内置默认；字段非法时只告警。
 * 允许把所有项都隐藏（此时调用方应把整个菜单栏一起隐藏）。
 *
 * @param arguments 命令行参数，默认取 QCoreApplication::arguments()；测试可注入。
 */
inline QVector<MenuBarItemSetting> resolveMenuBarSettings(
    const QStringList& arguments = QCoreApplication::arguments())
{
  QVector<MenuBarItemSetting> settings = defaultMenuBarSettings();

  const QString path = menuSettingsConfigPath(arguments);
  if (path.isEmpty())
  {
    return settings;
  }

  QJsonObject display;
  QString error;
  const protocol::ConfigSectionResult result =
      protocol::readConfigSection(path, protocol::configSectionDisplay(), &display, &error);
  if (result == protocol::ConfigSectionResult::Failed)
  {
    qWarning().noquote()
        << QStringLiteral("菜单栏配置读取失败，使用默认可见性：%1").arg(error);
    return settings;
  }
  if (result == protocol::ConfigSectionResult::Missing)
  {
    // 配置文件存在但没有 display 段：全部使用内置默认，不重复告警。
    return settings;
  }

  const QJsonValue menusValue = display.value(QStringLiteral("menus"));
  if (menusValue.isUndefined() || menusValue.isNull())
  {
    return settings;
  }
  if (!menusValue.isObject())
  {
    qWarning().noquote()
        << QStringLiteral("显示配置 %1：menus 不是对象，使用默认可见性").arg(path);
    return settings;
  }
  const QJsonObject menus = menusValue.toObject();

  QStringList knownKeys;
  knownKeys.reserve(settings.size());
  for (int i = 0; i < settings.size(); ++i)
  {
    knownKeys.append(menuBarItemKey(settings.at(i).item));
  }
  for (auto it = menus.constBegin(); it != menus.constEnd(); ++it)
  {
    if (!knownKeys.contains(it.key()))
    {
      qWarning().noquote()
          << QStringLiteral("显示配置 %1：menus 里的 %2 不是已知菜单 key"
                            "（可用：file/export/run/vehicle_file/window/log/"
                            "settings/shortcuts/help），已忽略")
                 .arg(path, it.key());
    }
  }

  for (int i = 0; i < settings.size(); ++i)
  {
    MenuBarItemSetting& setting = settings[i];
    const QString key = menuBarItemKey(setting.item);
    if (!menus.contains(key))
    {
      continue;
    }
    setting.visible =
        parseMenuBarVisible(menus.value(key), setting.visible,
                            QStringLiteral("%1.menus.%2").arg(path, key));
  }

  return settings;
}

/** @brief 是否至少有一项可见；全隐藏时调用方应隐藏整个菜单栏。 */
inline bool anyMenuBarItemVisible(const QVector<MenuBarItemSetting>& settings)
{
  for (const MenuBarItemSetting& setting : settings)
  {
    if (setting.visible)
    {
      return true;
    }
  }
  return false;
}

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_MENU_SETTINGS_H
