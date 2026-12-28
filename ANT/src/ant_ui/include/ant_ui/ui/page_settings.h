/**
 * @file page_settings.h
 * @brief 模块页签的启用与命名：内置默认 + ant_ui.json 的 display.pages 段。
 *
 * 现场可在统一配置里写：
 *
 *   "display": {
 *     "pages": {
 *       "deployment":  { "visible": true, "title": "部署工具" },
 *       "calibration": { "visible": false, "title": "标定工具" },
 *       "tool1":       { "visible": true, "title": "工具1" },
 *       "tool2":       { "visible": true, "title": "工具2" },
 *       "perception":  { "visible": true, "title": "感知控制台" }
 *     }
 *   }
 *
 * - key（deployment/calibration/tool1/tool2/perception）固定，不能改；
 * - visible=false 表示禁用该页：不创建页面对象/页签，也不启动该页的收帧、
 *   调试记录、点云/位姿处理、定时器与 worker；不是“创建后仅隐藏”；
 * - title 缺省/空串/非字符串时回退内置默认名；
 * - 所有模块页都禁用时强制启用 deployment 页，避免主窗口没有任何内容；
 * - 页面命名不影响 topic 前缀路由（/chassis/、/calib/、/tool1/、/tool2/ 等）。
 *
 * 配置查找顺序与其他 display 键一致：
 *   --display-config > --config > 程序目录/当前目录/用户配置目录的 ant_ui.json
 *   > 内置默认值。
 *
 * 实现放在头文件里内联（理由同 ui/app_title.h、ui/app_version.h）：主程序直接调用
 * 即可，不需要额外的 .cpp 进入 qmake / CMake 两份源文件清单，也不影响已有的
 * 测试目标；纯壳构建（ANT_UI_WITH_TOOL=OFF）同样可用。
 */
#ifndef ANT_UI_UI_PAGE_SETTINGS_H
#define ANT_UI_UI_PAGE_SETTINGS_H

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

/** @brief 模块页签的稳定身份；顺序必须与 MainWindow::moduleDocks_ 一致。 */
enum class ModulePage
{
  Deployment = 0,
  Calibration = 1,
  Tool1 = 2,
  Tool2 = 3,
  Perception = 4,
  Count = 5,
};

/** @brief 页面身份 → moduleDocks_ 下标。 */
inline int modulePageIndex(ModulePage page)
{
  return static_cast<int>(page);
}

/** @brief 页面身份 → display.pages 里的固定 key。 */
inline QString modulePageKey(ModulePage page)
{
  switch (page)
  {
    case ModulePage::Deployment:
      return QStringLiteral("deployment");
    case ModulePage::Calibration:
      return QStringLiteral("calibration");
    case ModulePage::Tool1:
      return QStringLiteral("tool1");
    case ModulePage::Tool2:
      return QStringLiteral("tool2");
    case ModulePage::Perception:
      return QStringLiteral("perception");
    case ModulePage::Count:
      break;
  }
  return QString();
}

/** @brief 没有配置覆盖时使用的页签名称。 */
inline QString defaultModulePageTitle(ModulePage page)
{
  switch (page)
  {
    case ModulePage::Deployment:
      return QStringLiteral("部署工具");
    case ModulePage::Calibration:
      return QStringLiteral("标定工具");
    case ModulePage::Tool1:
      return QStringLiteral("工具1");
    case ModulePage::Tool2:
      return QStringLiteral("工具2");
    case ModulePage::Perception:
      return QStringLiteral("感知控制台");
    case ModulePage::Count:
      break;
  }
  return QString();
}

/** @brief 一个模块页签的最终设置；visible=false 表示整页禁用。 */
struct ModulePageSetting
{
  ModulePage page{ModulePage::Deployment};
  QString title;
  bool visible{true};
};

/** @brief 内置默认：全部模块页显示、使用默认页名。 */
inline QVector<ModulePageSetting> defaultModulePageSettings()
{
  QVector<ModulePageSetting> settings;
  settings.reserve(modulePageIndex(ModulePage::Count));
  for (int i = 0; i < modulePageIndex(ModulePage::Count); ++i)
  {
    const ModulePage page = static_cast<ModulePage>(i);
    settings.append(ModulePageSetting{page, defaultModulePageTitle(page), true});
  }
  return settings;
}

/** @brief 读取模块页配置的文件路径；没有配置时返回空。 */
inline QString modulePageSettingsConfigPath(const QStringList& arguments)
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
 * 非法值保留默认并告警，不阻断启动（口径与 protocol.heartbeat_enabled 一致）。
 */
inline bool parsePageVisible(const QJsonValue& value, bool fallback, const QString& label)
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

  qWarning().noquote() << QStringLiteral("模块页配置 %1：visible 不是布尔值，保留默认 %2")
                              .arg(label, fallback ? QStringLiteral("true")
                                                   : QStringLiteral("false"));
  return fallback;
}

/** @brief 读 title：去首尾空白；空串/纯空白/非字符串告警并回退默认页名。 */
inline QString parsePageTitle(const QJsonValue& value, const QString& label,
                              const QString& fallback)
{
  if (value.isUndefined() || value.isNull())
  {
    return fallback;
  }
  if (!value.isString())
  {
    qWarning().noquote() << QStringLiteral("模块页配置 %1：title 不是字符串，使用默认页名「%2」")
                                .arg(label, fallback);
    return fallback;
  }
  const QString title = value.toString().trimmed();
  if (title.isEmpty())
  {
    qWarning().noquote() << QStringLiteral("模块页配置 %1：title 为空，使用默认页名「%2」")
                                .arg(label, fallback);
    return fallback;
  }
  return title;
}

/**
 * @brief 解析 display.pages，返回定长 5 项设置（与 ModulePage::Count 一致）。
 *
 * 配置缺失、没有 display 段或没有 pages 段时返回内置默认；字段非法时只告警。
 * 所有模块页全部 visible=false 时强制启用第一页（deployment），避免主窗口塌缩。
 *
 * @param arguments 命令行参数，默认取 QCoreApplication::arguments()；测试可注入。
 */
inline QVector<ModulePageSetting> resolveModulePageSettings(
    const QStringList& arguments = QCoreApplication::arguments())
{
  QVector<ModulePageSetting> settings = defaultModulePageSettings();

  const QString path = modulePageSettingsConfigPath(arguments);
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
        << QStringLiteral("模块页配置读取失败，使用默认页签：%1").arg(error);
    return settings;
  }
  if (result == protocol::ConfigSectionResult::Missing)
  {
    // 配置文件存在但没有 display 段：全部使用内置默认，不重复告警
    // （显示配置的加载入口已经会提示该文件不可用）。
    return settings;
  }

  const QJsonValue pagesValue = display.value(QStringLiteral("pages"));
  if (pagesValue.isUndefined() || pagesValue.isNull())
  {
    return settings;
  }
  if (!pagesValue.isObject())
  {
    qWarning().noquote()
        << QStringLiteral("显示配置 %1：pages 不是对象，使用默认页签").arg(path);
    return settings;
  }
  const QJsonObject pages = pagesValue.toObject();

  QStringList knownKeys;
  knownKeys.reserve(settings.size());
  for (int i = 0; i < settings.size(); ++i)
  {
    knownKeys.append(modulePageKey(settings.at(i).page));
  }
  for (auto it = pages.constBegin(); it != pages.constEnd(); ++it)
  {
    if (!knownKeys.contains(it.key()))
    {
      qWarning().noquote()
          << QStringLiteral("显示配置 %1：pages 里的 %2 不是已知页面 key"
                            "（可用：deployment/calibration/tool1/tool2/perception），已忽略")
                 .arg(path, it.key());
    }
  }

  for (int i = 0; i < settings.size(); ++i)
  {
    ModulePageSetting& setting = settings[i];
    const QString key = modulePageKey(setting.page);
    if (!pages.contains(key))
    {
      continue;
    }
    const QJsonValue entryValue = pages.value(key);
    if (!entryValue.isObject())
    {
      qWarning().noquote()
          << QStringLiteral("显示配置 %1：pages.%2 不是对象，使用默认页名与启用状态")
                 .arg(path, key);
      continue;
    }
    const QJsonObject entry = entryValue.toObject();
    setting.visible =
        parsePageVisible(entry.value(QStringLiteral("visible")), setting.visible,
                         QStringLiteral("%1.pages.%2.visible").arg(path, key));
    setting.title =
        parsePageTitle(entry.value(QStringLiteral("title")),
                       QStringLiteral("%1.pages.%2.title").arg(path, key), setting.title);
  }

  bool anyVisible = false;
  for (int i = 0; i < settings.size(); ++i)
  {
    if (settings.at(i).visible)
    {
      anyVisible = true;
      break;
    }
  }
  if (!anyVisible)
  {
    settings[0].visible = true;
    qWarning().noquote()
        << QStringLiteral("显示配置 %1：%2 个模块页都被禁用，强制启用「%3」页")
               .arg(path)
               .arg(modulePageIndex(ModulePage::Count))
               .arg(settings.at(0).title);
  }

  return settings;
}

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_PAGE_SETTINGS_H
