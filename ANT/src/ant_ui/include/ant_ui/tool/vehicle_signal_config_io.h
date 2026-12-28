/**
 * @file vehicle_signal_config_io.h
 * @brief 车体配置（声光输出/业务约束）在 ant_ui 侧的桥接
 *
 * 「车体配置」对话框由工具原码提供，但两份 YAML 在车体上。这里做三件事：
 *   1. 解析网关 pong 的 `signal_config`（车体侧绝对路径）；
 *   2. 规划打开时用哪条路径：网关上报了就用上报路径，没上报按车体统一布局
 *      `~/work/workspace/config/sensor/...`（经文件服务按 fs_root 相对路径读写）；
 *   3. 把 `IRemoteFs` 适配成工具的 `SignalConfigFileAccess`：
 *      初次加载用预载缓存（异步读取，不卡 GUI），其余读写走文件服务。
 *
 * 头文件实现（无新增 .cpp），qmake/CMake 的源文件清单不需要改。
 */
#ifndef ANT_UI_TOOL_VEHICLE_SIGNAL_CONFIG_IO_H
#define ANT_UI_TOOL_VEHICLE_SIGNAL_CONFIG_IO_H

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>

#include <memory>
#include <utility>

#include "ant_ui/storage/remote_fs.h"
#include "forklift_nav_deploy/ui/signal_config_document.h"

namespace ant_ui
{
namespace tool
{

/** @brief 车体上两份配置的路径；任一为空即视为未配置。 */
struct VehicleSignalConfigFiles
{
  QString outputs;
  QString constraints;

  bool valid() const { return !outputs.isEmpty() && !constraints.isEmpty(); }
};

/**
 * @brief 解析 pong.content.signal_config；缺字段/类型不对/只给一项返回空。
 *
 * 旧网关没有该字段：返回空，由 planVehicleSignalConfig() 按车体统一布局继续。
 */
inline VehicleSignalConfigFiles parseVehicleSignalConfig(const QJsonObject& pongContent)
{
  VehicleSignalConfigFiles files;
  const QJsonValue value = pongContent.value(QStringLiteral("signal_config"));
  if (!value.isObject())
  {
    return files;
  }
  const QJsonObject object = value.toObject();
  files.outputs = object.value(QStringLiteral("outputs")).toString().trimmed();
  files.constraints = object.value(QStringLiteral("constraints")).toString().trimmed();
  if (!files.valid())
  {
    return {};
  }
  return files;
}

/** @brief 车体统一布局在文件服务里的 fs_root 相对前缀（fs_root = ~/work 时落到同一文件）。 */
inline QString vehicleSignalWorkspacePrefix()
{
  return QStringLiteral("workspace/config/sensor/");
}

/**
 * @brief 车体统一布局（v2.2.14 起）：车体 HOME 下的两份部署配置。
 *
 * 与 forklift_nav_editor.launch、bus.yaml 的默认值一致；`~` 由文件服务/车体展开，
 * 客户端不再把它展开成本机 HOME（否则会显示成 `C:/Users/<用户>/...`）。
 */
inline VehicleSignalConfigFiles defaultVehicleSignalConfigFiles()
{
  const QString prefix = QStringLiteral("~/work/") + vehicleSignalWorkspacePrefix();
  return {prefix + QStringLiteral("signal_outputs_light_strip.yaml"),
          prefix + QStringLiteral("legacy_state_constraints.yaml")};
}

/**
 * @brief 「车体配置」打开计划：界面显示路径 + 文件服务请求路径。
 *
 * - 网关上报了两条路径：显示与请求都用上报路径（车体侧绝对路径）；
 * - 没上报但已连接：显示车体统一布局 `~/work/...`，请求用 fs_root 相对路径
 *   `workspace/config/sensor/...`（车体老网关也能解析，和「初始化位置」一致）；
 * - 未连接/没有文件服务：remote 为 false，显示路径仍按车体写法，调用方只提示不打开。
 */
struct VehicleSignalConfigPlan
{
  QString outputs;
  QString constraints;
  QString requestOutputs;
  QString requestConstraints;
  /** 走车体文件服务（链路已连接且文件系统可用）。 */
  bool remote{false};
  /** 路径来自网关 pong（false = 车体统一布局默认值）。 */
  bool gatewayReported{false};
};

inline VehicleSignalConfigPlan planVehicleSignalConfig(const VehicleSignalConfigFiles& reported,
                                                       bool linked, bool hasFileSystem)
{
  const VehicleSignalConfigFiles defaults = defaultVehicleSignalConfigFiles();
  VehicleSignalConfigPlan plan;
  plan.remote = linked && hasFileSystem;
  if (reported.valid())
  {
    plan.outputs = reported.outputs;
    plan.constraints = reported.constraints;
    plan.gatewayReported = true;
  }
  else
  {
    plan.outputs = defaults.outputs;
    plan.constraints = defaults.constraints;
  }
  if (!plan.remote)
  {
    return plan;
  }
  if (plan.gatewayReported)
  {
    plan.requestOutputs = plan.outputs;
    plan.requestConstraints = plan.constraints;
    return plan;
  }
  const QString prefix = vehicleSignalWorkspacePrefix();
  plan.requestOutputs = prefix + QStringLiteral("signal_outputs_light_strip.yaml");
  plan.requestConstraints = prefix + QStringLiteral("legacy_state_constraints.yaml");
  return plan;
}

/**
 * @brief 用文件服务构造工具的注入式文件访问。
 *
 * @param fs 已连接的车体文件系统（不接管所有权；为空返回无效 access）。
 * @param preloaded 初次加载用的预载缓存：命中时不再发请求，避免对话框构造时卡 GUI；
 *                  未命中（如「重新读取」）回退到 `fs->read`。key 是对话框里的显示路径。
 * @param requestPaths 显示路径 → 文件服务请求路径；空 = 原样使用显示路径。
 *                     网关没上报路径时用 fs_root 相对路径，界面仍显示 `~/work/...`。
 *
 * `write` 透传 `expectedSha256`，由网关做冲突检测与覆盖前备份。
 */
inline forklift_nav::SignalConfigFileAccess makeVehicleSignalConfigAccess(
    view::IRemoteFs* fs, std::shared_ptr<QHash<QString, QByteArray>> preloaded = {},
    QHash<QString, QString> requestPaths = {})
{
  forklift_nav::SignalConfigFileAccess access;
  if (fs == nullptr)
  {
    return access;
  }
  // 两份读写 lambda 都要用映射，这里各自持有一份（表很小）。
  const QHash<QString, QString> mapping = std::move(requestPaths);
  access.read = [fs, preloaded = std::move(preloaded), mapping](const QString& path,
                                                               QByteArray* bytes, QString* error) {
    if (preloaded && preloaded->contains(path))
    {
      *bytes = preloaded->value(path);
      return true;
    }
    QString message;
    const QByteArray content = fs->read(mapping.value(path, path), &message);
    if (!message.isEmpty())
    {
      if (error != nullptr)
      {
        *error = message;
      }
      return false;
    }
    *bytes = content;
    return true;
  };
  access.write = [fs, mapping](const QString& path, const QByteArray& bytes,
                               const QByteArray& expectedSha256, QString* error) {
    return fs->writeAtomically(mapping.value(path, path), bytes, expectedSha256, error);
  };
  return access;
}

}  // namespace tool
}  // namespace ant_ui

#endif  // ANT_UI_TOOL_VEHICLE_SIGNAL_CONFIG_IO_H
