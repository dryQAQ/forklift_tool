/**
 * @file vehicle_perception_config_io.h
 * @brief 车体感知配置模板（runtime.yaml）的 pong 解析与读取计划
 *
 * 与「车体配置」的 `signal_config` 同一套思路（header-only，无新增 .cpp）：
 *   - 网关 pong 上报 `perception_config.path` 时优先用它（车体绝对路径，
 *     网关已把该文件加入文件服务白名单，可以在 fs_root 之外）；
 *   - 没上报（旧网关/未配置）时用 `ant_ui.json` 的
 *     `deployment.perception_profile_vehicle_path`，再退到内置
 *     fs_root 相对路径 `workspace/config/perception/runtime.yaml`；
 *   - 未连接车体时 `remote=false`，由页面回退本机文件（部署工具页不读车体）。
 *
 * 路径口径：
 *   - `perception_profile_vehicle_path` 的相对路径相对网关 `fs_root`；
 *     绝对路径原样作为文件服务请求（通常需要在 fs_root 内或被网关白名单放行）；
 *   - 客户端不知道车体 HOME，因此配置里写 `~/...` 视为非法并回退默认。
 */
#ifndef ANT_UI_TOOL_VEHICLE_PERCEPTION_CONFIG_IO_H
#define ANT_UI_TOOL_VEHICLE_PERCEPTION_CONFIG_IO_H

#include <QDir>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>

namespace ant_ui
{
namespace tool
{

/** @brief 车体统一布局下 runtime.yaml 的显示/默认路径。 */
inline QString defaultVehiclePerceptionConfigPath()
{
  return QStringLiteral("~/work/workspace/config/perception/runtime.yaml");
}

/** @brief fs_root 相对请求路径（fs_root=~/work 时落到同一个文件）。 */
inline QString defaultVehiclePerceptionRequestPath()
{
  return QStringLiteral("workspace/config/perception/runtime.yaml");
}

/** @brief 整个感知配置目录的默认显示路径（与 runtime.yaml 的默认目录一致）。 */
inline QString defaultVehiclePerceptionConfigDirectory()
{
  return QStringLiteral("~/work/workspace/config/perception");
}

/** @brief 整个感知配置目录的 fs_root 相对请求路径。 */
inline QString defaultVehiclePerceptionRequestDirectory()
{
  return QStringLiteral("workspace/config/perception");
}

/** @brief 本机默认目录：$HOME/work/workspace/config/perception。 */
inline QString defaultLocalPerceptionConfigDirectory()
{
  return QDir(QDir::homePath()).filePath(QStringLiteral("work/workspace/config/perception"));
}

/**
 * @brief 判断是否是车体上的绝对路径。
 *
 * ant_ui 可能运行在 Windows，而车体路径是 `/home/robot/...`：Qt 在 Windows 上
 * 对单斜杠开头的路径是否算绝对并不稳定，这里显式兼容以 `/` 开头的车体路径。
 */
inline bool isVehiclePerceptionAbsolutePath(const QString& path)
{
  if (path.isEmpty())
  {
    return false;
  }
  if (path.startsWith(QLatin1Char('/')))
  {
    return true;
  }
  return QDir::isAbsolutePath(path);
}

/**
 * @brief 解析 pong.content.perception_config。
 *
 * 兼容对象 `{"path": "..."}` 与纯字符串两种写法；只接受车体绝对路径，
 * 非绝对/缺字段/类型不对返回空（调用方回退配置/内置默认）。
 */
inline QString parseVehiclePerceptionConfig(const QJsonObject& pongContent)
{
  const QJsonValue value = pongContent.value(QStringLiteral("perception_config"));
  QString path;
  if (value.isString())
  {
    path = value.toString();
  }
  else if (value.isObject())
  {
    path = value.toObject().value(QStringLiteral("path")).toString();
  }
  path = path.trimmed();
  if (!isVehiclePerceptionAbsolutePath(path))
  {
    return {};
  }
  return QDir::fromNativeSeparators(path);
}

/**
 * @brief 规范化 `ant_ui.json` 配置的车体路径（空 = 未配置）。
 *
 * @param error 配置被忽略的原因（可为空）。
 */
inline QString normalizeConfiguredVehiclePerceptionPath(const QString& configured, QString* error)
{
  if (error != nullptr)
  {
    error->clear();
  }
  const QString path = configured.trimmed();
  if (path.isEmpty())
  {
    return {};
  }
  // 客户端不知道车体 HOME：~/... 无法安全展开，按非法处理。
  if (path.startsWith(QLatin1Char('~')) || path.startsWith(QLatin1Char('\\')))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("车体路径不支持 ~ 或反斜杠开头：%1").arg(configured.trimmed());
    }
    return {};
  }
  if (path.contains(QStringLiteral("..")))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("车体路径不能包含 ..：%1").arg(configured.trimmed());
    }
    return {};
  }
  const QString normalized = QDir::fromNativeSeparators(path);
  return QDir::cleanPath(normalized);
}

/** @brief 一次感知配置模板读取计划：显示路径 + 文件服务请求路径。 */
struct VehiclePerceptionConfigPlan
{
  /** 日志/提示用路径：上报绝对路径、配置绝对路径或 `~/work/<相对>`。 */
  QString displayPath;
  /** 文件服务请求路径：上报/配置绝对路径，或 fs_root 相对路径。 */
  QString requestPath;
  /** 走车体文件服务（链路已连接且文件系统可用）。 */
  bool remote{false};
  /** 路径来自网关 pong（false = 配置/内置默认）。 */
  bool gatewayReported{false};
  /** 使用了 ant_ui.json 的配置路径。 */
  bool configuredUsed{false};
  /** 配置了车体路径但被忽略（原因见 configuredError）。 */
  bool invalidConfigured{false};
  QString configuredError;
};

/**
 * @brief 规划读取路径：pong 上报 > ant_ui.json 配置 > 内置相对路径。
 *
 * @param reportedPath    pong 上报路径（parseVehiclePerceptionConfig 的结果）。
 * @param configuredPath  ant_ui.json 的 deployment.perception_profile_vehicle_path。
 * @param linked          链路是否已连接。
 * @param hasFileSystem   车体文件服务对象是否可用。
 */
inline VehiclePerceptionConfigPlan planVehiclePerceptionConfig(
    const QString& reportedPath, const QString& configuredPath, bool linked, bool hasFileSystem)
{
  VehiclePerceptionConfigPlan plan;
  plan.remote = linked && hasFileSystem;

  const QString reported = reportedPath.trimmed();
  if (isVehiclePerceptionAbsolutePath(reported))
  {
    plan.requestPath = QDir::fromNativeSeparators(reported);
    plan.displayPath = plan.requestPath;
    plan.gatewayReported = true;
    return plan;
  }

  QString configuredError;
  const QString configured =
      normalizeConfiguredVehiclePerceptionPath(configuredPath, &configuredError);
  plan.invalidConfigured = !configuredPath.trimmed().isEmpty() && configured.isEmpty();
  plan.configuredError = configuredError;
  if (!configured.isEmpty())
  {
    plan.requestPath = configured;
    plan.configuredUsed = true;
    plan.displayPath = isVehiclePerceptionAbsolutePath(configured)
                           ? configured
                           : QStringLiteral("~/work/") + configured;
    return plan;
  }

  plan.requestPath = defaultVehiclePerceptionRequestPath();
  plan.displayPath = defaultVehiclePerceptionConfigPath();
  return plan;
}

}  // namespace tool
}  // namespace ant_ui

#endif  // ANT_UI_TOOL_VEHICLE_PERCEPTION_CONFIG_IO_H
