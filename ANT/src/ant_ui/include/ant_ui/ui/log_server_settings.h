/**
 * @file log_server_settings.h
 * @brief 「日志 → 日志服务器」的入口/页签显示开关：ant_ui.json 的
 *        display.log_server.show_entry / show_retention。
 *
 * 示例（统一配置的 display 段内）：
 *
 *   "display": {
 *     "log_server": { "show_entry": true, "show_retention": true }
 *   }
 *
 * show_entry：
 * - true（默认）= 在菜单栏「日志」下拉菜单里显示「日志服务器」按钮；
 * - false = 隐藏「日志 → 日志服务器」按钮（只隐藏该入口，不删除 action：
 *   程序内部触发/测试仍可访问；网络与日志功能本身不受影响）。
 *
 * show_retention：
 * - true  = 显示「留存配置」页签（与「日志下载」一起）；
 * - false = 隐藏留存页签：LogServerDialog 不创建留存页对象、不添加 tab；
 * - 未写该键（或整个配置缺失）时默认 false，保持当前交付的隐藏状态；
 * - 接受 true/false、1/0、on/off、yes/no；非法值只告警并按 false；
 * - 查找顺序同其它 display 键：--display-config > --config >
 *   程序目录/当前目录/用户配置目录的 ant_ui.json > 内置默认；
 * - 改完重启程序生效（show_entry 在主窗口创建菜单时读取；show_retention 在
 *   LogServerDialog 构造时读取）；
 * - 兼容扁平别名 display.show_log_retention（未写嵌套键时读取）。
 *
 * 仅控制入口是否显示，不改留存配置接口/实现：隐藏时不会创建 LogRetentionDialog，
 * 因而也不会启动它的时钟/后台刷新或发出任何留存 HTTP 请求。
 */
#ifndef ANT_UI_UI_LOG_SERVER_SETTINGS_H
#define ANT_UI_UI_LOG_SERVER_SETTINGS_H

#include "ant_ui/protocol/config_file.h"

#include <QCoreApplication>
#include <QDebug>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>

namespace ant_ui
{
namespace ui
{

inline bool parseLogServerSettingBool(const QJsonValue& value, bool fallback,
                                      const QString& label)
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
  qWarning().noquote()
      << QStringLiteral("日志服务器配置 %1：布尔开关值无效，使用默认 %2")
             .arg(label, fallback ? QStringLiteral("true") : QStringLiteral("false"));
  return fallback;
}

/**
 * @brief 读 display.log_server.show_retention；默认 false（隐藏留存配置页签）。
 * @param arguments 命令行参数，默认取 QCoreApplication::arguments()；测试可注入。
 */
inline bool resolveLogServerShowRetention(
    const QStringList& arguments = QCoreApplication::arguments())
{
  QString path = protocol::configArgumentValue(arguments, QStringLiteral("--display-config"));
  if (path.isEmpty())
  {
    path = protocol::explicitUnifiedConfigPath(arguments);
  }
  if (path.isEmpty())
  {
    path = protocol::autoUnifiedConfigPath();
  }
  if (path.isEmpty())
  {
    return false;
  }

  QJsonObject display;
  QString error;
  const protocol::ConfigSectionResult result =
      protocol::readConfigSection(path, protocol::configSectionDisplay(), &display, &error);
  if (result == protocol::ConfigSectionResult::Failed)
  {
    qWarning().noquote()
        << QStringLiteral("日志服务器配置读取失败，保留默认隐藏：%1").arg(error);
    return false;
  }
  if (result != protocol::ConfigSectionResult::Loaded)
  {
    // 没有配置文件/没有 display 段：保持默认隐藏，不额外告警。
    return false;
  }

  const QJsonValue logServerValue = display.value(QStringLiteral("log_server"));
  if (logServerValue.isObject())
  {
    const QJsonObject logServer = logServerValue.toObject();
    if (logServer.contains(QStringLiteral("show_retention")))
    {
      return parseLogServerSettingBool(
          logServer.value(QStringLiteral("show_retention")), false,
          QStringLiteral("%1: display.log_server.show_retention").arg(path));
    }
  }
  else if (!logServerValue.isUndefined() && !logServerValue.isNull())
  {
    qWarning().noquote()
        << QStringLiteral("日志服务器配置 %1：display.log_server 不是对象，使用默认 false（隐藏）")
               .arg(path);
  }

  // 扁平别名：display.show_log_retention（没有嵌套键时才读取）。
  const QJsonValue flat = display.value(QStringLiteral("show_log_retention"));
  if (!flat.isUndefined() && !flat.isNull())
  {
    return parseLogServerSettingBool(
        flat, false, QStringLiteral("%1: display.show_log_retention").arg(path));
  }
  return false;
}

/**
 * @brief 读 display.log_server.show_entry：是否显示「日志 → 日志服务器」菜单按钮。
 * @return 默认 true（未写/配置缺失/读取失败/非法值时保持显示，不阻断入口）。
 * @param arguments 命令行参数，默认取 QCoreApplication::arguments()；测试可注入。
 */
inline bool resolveLogServerShowEntry(
    const QStringList& arguments = QCoreApplication::arguments())
{
  QString path = protocol::configArgumentValue(arguments, QStringLiteral("--display-config"));
  if (path.isEmpty())
  {
    path = protocol::explicitUnifiedConfigPath(arguments);
  }
  if (path.isEmpty())
  {
    path = protocol::autoUnifiedConfigPath();
  }
  if (path.isEmpty())
  {
    return true;
  }

  QJsonObject display;
  QString error;
  const protocol::ConfigSectionResult result =
      protocol::readConfigSection(path, protocol::configSectionDisplay(), &display, &error);
  if (result == protocol::ConfigSectionResult::Failed)
  {
    qWarning().noquote()
        << QStringLiteral("日志服务器配置读取失败，保留默认显示入口：%1").arg(error);
    return true;
  }
  if (result != protocol::ConfigSectionResult::Loaded)
  {
    return true;
  }

  const QJsonValue logServerValue = display.value(QStringLiteral("log_server"));
  if (logServerValue.isObject())
  {
    const QJsonObject logServer = logServerValue.toObject();
    if (logServer.contains(QStringLiteral("show_entry")))
    {
      return parseLogServerSettingBool(
          logServer.value(QStringLiteral("show_entry")), true,
          QStringLiteral("%1: display.log_server.show_entry").arg(path));
    }
  }
  else if (!logServerValue.isUndefined() && !logServerValue.isNull())
  {
    qWarning().noquote()
        << QStringLiteral("日志服务器配置 %1：display.log_server 不是对象，使用默认 true（显示入口）")
               .arg(path);
  }
  return true;
}

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_LOG_SERVER_SETTINGS_H
