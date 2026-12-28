/**
 * @file app_title.h
 * @brief 主窗口（自绘标题栏/任务栏）标题文字：内置默认 + ant_ui.json 的 display 段覆盖。
 *
 * 默认标题由「部署工具」和当前版本组成。现场可在统一配置里写：
 *
 *   "display": { "window_title": "自定义标题" }
 *
 * 查找顺序与其他 display 配置一致：
 *   --display-config > --config > 程序目录/当前目录/用户配置目录的 ant_ui.json
 *   > 内置默认值。
 *
 * 空串/纯空白视为未配置，回退默认值；非字符串只告警并回退，不阻断启动。
 * 改完重启生效（主窗口只在构造时设置一次标题）。
 *
 * 实现放在头文件里内联（理由同 ui/app_version.h）：主程序直接调用即可，
 * 不需要额外的 .cpp 进入 qmake / CMake 两份源文件清单，也不影响已有的
 * 测试目标；纯壳构建（ANT_UI_WITH_TOOL=OFF）同样可用。
 */
#ifndef ANT_UI_UI_APP_TITLE_H
#define ANT_UI_UI_APP_TITLE_H

#include "ant_ui/protocol/config_file.h"
#include "ant_ui/ui/app_version.h"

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

/** @brief display 段里的标题键名。 */
inline QString windowTitleConfigKey()
{
  return QStringLiteral("window_title");
}

/** @brief 没有配置覆盖时使用的系统窗体标题。 */
inline QString defaultWindowTitle()
{
  return QStringLiteral("部署工具 %1").arg(applicationVersion());
}

/**
 * @brief 从指定配置文件的 display 段读取 window_title。
 *
 * @param path 统一配置文件路径；为空、读不到、没有 display 段时返回空串。
 * @return 去掉首尾空白后的标题；未配置或值非法时返回空串。
 */
inline QString windowTitleFromConfigFile(const QString& path)
{
  if (path.isEmpty())
  {
    return {};
  }

  QJsonObject display;
  if (protocol::readConfigSection(path, protocol::configSectionDisplay(), &display, nullptr) !=
      protocol::ConfigSectionResult::Loaded)
  {
    return {};
  }

  const QJsonValue value = display.value(windowTitleConfigKey());
  if (value.isUndefined() || value.isNull())
  {
    return {};
  }
  if (!value.isString())
  {
    qWarning().noquote() << QStringLiteral("显示配置 %1：%2 不是字符串，窗口标题回退默认值")
                                .arg(path, windowTitleConfigKey());
    return {};
  }
  return value.toString().trimmed();
}

/**
 * @brief 启动时解析主窗口标题；配置缺失或非法时回退默认值。
 *
 * @param arguments 命令行参数，默认取 QCoreApplication::arguments()；测试可注入。
 */
inline QString resolveWindowTitle(const QStringList& arguments = QCoreApplication::arguments())
{
  // 与 ConfigStore::displayConfigPath() 的优先级保持一致：
  // 显式 --display-config 后不再自动改找别的文件。
  QString path = protocol::configArgumentValue(arguments, QStringLiteral("--display-config"));
  if (path.isEmpty())
  {
    const QString explicitUnified = protocol::explicitUnifiedConfigPath(arguments);
    path = explicitUnified.isEmpty() ? protocol::autoUnifiedConfigPath() : explicitUnified;
  }

  const QString configured = windowTitleFromConfigFile(path);
  return configured.isEmpty() ? defaultWindowTitle() : configured;
}

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_APP_TITLE_H
