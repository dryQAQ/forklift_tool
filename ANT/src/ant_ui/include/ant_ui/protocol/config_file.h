/**
 * @file config_file.h
 * @brief 统一配置文件 ant_ui.json 的定位、读取与模块提取
 *
 * 客户端只使用一个 ant_ui.json：
 *
 *   {
 *     "version": 1,                       // 统一配置格式版本
 *     "protocol": { ... },                // 模块 1：通信协议
 *     "display":  { ... },                // 模块 2：显示
 *     "teleop":   { ... },                // 模块 3：点动控制
 *     "deployment": { ... },              // 模块 4：部署工具（感知配置模板路径等）
 *     "topics":   { ... },                // 模块 5：话题订阅
 *     "logging":  { ... }                 // 全局日志采集与导出（默认开启）
 *   }
 *
 * 加载顺序（逐模块判断）：
 *   1. `--protocol-config/--display-config/--topics-config <文件>` 显式指定，
 *      文件必须是统一格式，取对应模块（可以是只含该模块的部分文件）；
 *   2. `--config <文件>` 显式指定统一配置；
 *   3. 程序目录 > 当前目录 > 用户配置目录自动查找 `ant_ui.json`；
 *   4. 都不可用则该模块使用内置默认值。`teleop`/`deployment` 段没有专用命令行参数，
 *      随 `--config` 或自动查找的 `ant_ui.json` 一起读取。
 *
 * 旧的 `protocol.json` / `display.json` / `topics.json` **不再读取**；启动时如果
 * 在配置目录里发现它们，只打印提示（legacyConfigFilePresent），便于现场清理。
 *
 * 解析前统一剥离 UTF-8 BOM、`//` 行注释与块注释（现场可以直接写说明）。
 */
#ifndef ANT_UI_PROTOCOL_CONFIG_FILE_H
#define ANT_UI_PROTOCOL_CONFIG_FILE_H

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QStandardPaths>
#include <QString>
#include <QStringList>

#include "ant_ui/protocol/json_text.h"

namespace ant_ui
{
namespace protocol
{

/** @brief 统一配置文件名（放在程序目录/当前目录/用户配置目录）。 */
inline QString unifiedConfigFileName()
{
  return QStringLiteral("ant_ui.json");
}

/** @brief 统一配置里的模块名：通信协议。 */
inline QString configSectionProtocol()
{
  return QStringLiteral("protocol");
}

/** @brief 统一配置里的模块名：显示。 */
inline QString configSectionDisplay()
{
  return QStringLiteral("display");
}

/** @brief 统一配置里的模块名：点动控制（速度上限等）。 */
inline QString configSectionTeleop()
{
  return QStringLiteral("teleop");
}

/** @brief 统一配置里的模块名：部署工具（感知配置模板路径等）。 */
inline QString configSectionDeployment()
{
  return QStringLiteral("deployment");
}

/** @brief 统一配置里的模块名：话题订阅。 */
inline QString configSectionTopics()
{
  return QStringLiteral("topics");
}

/** @brief 统一配置里的模块名：全局日志采集与导出（默认开启）。 */
inline QString configSectionLogging()
{
  return QStringLiteral("logging");
}

/** @brief 取命令行 `--flag <值>`；没写返回空串。 */
inline QString configArgumentValue(const QStringList& arguments, const QString& flag)
{
  for (int i = 1; i + 1 < arguments.size(); ++i)
  {
    if (arguments.at(i) == flag)
    {
      return arguments.at(i + 1).trimmed();
    }
  }
  return {};
}

/** @brief 显式 `--config <文件>`；没写返回空串（不检查文件是否存在）。 */
inline QString explicitUnifiedConfigPath(const QStringList& arguments)
{
  return configArgumentValue(arguments, QStringLiteral("--config"));
}

/**
 * @brief 在配置目录里找文件：程序目录 > 当前目录 > 用户配置目录。
 *
 * @return 找到的绝对/相对路径；都没有返回空。
 */
inline QString findConfigFile(const QString& fileName)
{
  const QStringList candidates{
      QDir(QCoreApplication::applicationDirPath()).filePath(fileName),
      QDir::current().filePath(fileName)};
  for (const QString& path : candidates)
  {
    if (QFileInfo(path).isFile())
    {
      return path;
    }
  }
  const QString userDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
  if (!userDir.isEmpty())
  {
    const QString userFile = QDir(userDir).filePath(fileName);
    if (QFileInfo(userFile).isFile())
    {
      return userFile;
    }
  }
  return {};
}

/** @brief 自动查找 ant_ui.json；都没有返回空。 */
inline QString autoUnifiedConfigPath()
{
  return findConfigFile(unifiedConfigFileName());
}

/**
 * @brief 旧配置文件是否还在配置目录里（仅用于启动提示，不再读取内容）。
 *
 * @param fileName 旧文件名（protocol.json / display.json / topics.json）。
 */
inline bool legacyConfigFilePresent(const QString& fileName)
{
  return !findConfigFile(fileName).isEmpty();
}

/**
 * @brief 读一个 JSON 文件（剥离 UTF-8 BOM、`//` 与块注释）。
 *
 * 失败时写 error（含文件路径），成功时清空 error。
 */
inline bool readConfigObject(const QString& path, QJsonObject* object, QString* error)
{
  if (object == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("配置输出参数为空");
    }
    return false;
  }
  *object = QJsonObject();
  if (error != nullptr)
  {
    error->clear();
  }
  if (path.isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("配置路径为空");
    }
    return false;
  }

  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法读取 %1：%2").arg(path, file.errorString());
    }
    return false;
  }

  QByteArray content = file.readAll();
  // Windows 记事本等编辑器会写 UTF-8 BOM：不剥掉会被 JSON 解析器当成非法字符。
  if (content.startsWith("\xEF\xBB\xBF"))
  {
    content.remove(0, 3);
  }

  QJsonParseError parseError{};
  const QJsonDocument document = QJsonDocument::fromJson(stripJsonComments(content), &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    if (error != nullptr)
    {
      *error = parseError.error != QJsonParseError::NoError
                   ? QStringLiteral("%1 解析失败：%2").arg(path, parseError.errorString())
                   : QStringLiteral("%1 顶层必须是 JSON object").arg(path);
    }
    return false;
  }
  *object = document.object();
  return true;
}

/**
 * @brief 顶层是否带统一配置模块结构（protocol/display/teleop/deployment/topics/logging
 *        至少一个是对象）。
 *
 * 旧格式文件没有这些模块，会返回 false；调用方应视为格式不支持。
 */
inline bool isUnifiedConfigRoot(const QJsonObject& root)
{
  return root.value(configSectionProtocol()).isObject() ||
         root.value(configSectionDisplay()).isObject() ||
         root.value(configSectionTeleop()).isObject() ||
         root.value(configSectionDeployment()).isObject() ||
         root.value(configSectionTopics()).isObject() ||
         root.value(configSectionLogging()).isObject();
}

/** @brief 文件里是否有指定模块（读不到/没有该模块都返回 false）。 */
inline bool configFileHasSection(const QString& path, const QString& section)
{
  QJsonObject root;
  if (!readConfigObject(path, &root, nullptr))
  {
    return false;
  }
  return root.value(section).isObject();
}

/** @brief 取模块的结果：命中 / 统一配置里没有该模块 / 读或解析失败。 */
enum class ConfigSectionResult
{
  Loaded,
  Missing,
  Failed
};

/**
 * @brief 读文件并取出一个模块。
 *
 * 文件必须是统一配置格式（至少含一个 protocol/display/teleop/deployment/topics/logging
 * 对象段）；
 * 旧格式（整份就是某个模块的平铺键值）会返回 Failed 并说明原因。
 *
 * @param path 配置文件路径。
 * @param section 模块名（protocol/display/teleop/deployment/topics/logging）。
 * @param object 输出模块对象；Missing/失败时为空。
 * @param error 失败原因（Failed 时非空）。
 */
inline ConfigSectionResult readConfigSection(const QString& path, const QString& section,
                                             QJsonObject* object, QString* error)
{
  if (object != nullptr)
  {
    *object = QJsonObject();
  }
  QJsonObject root;
  if (!readConfigObject(path, &root, error))
  {
    return ConfigSectionResult::Failed;
  }
  if (!isUnifiedConfigRoot(root))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral(
                   "%1 不是统一配置格式（缺少 protocol/display/teleop/deployment/topics/logging 段）")
                   .arg(path);
    }
    return ConfigSectionResult::Failed;
  }
  const QJsonValue value = root.value(section);
  if (value.isObject())
  {
    if (object != nullptr)
    {
      *object = value.toObject();
    }
    return ConfigSectionResult::Loaded;
  }
  return ConfigSectionResult::Missing;
}

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_CONFIG_FILE_H
