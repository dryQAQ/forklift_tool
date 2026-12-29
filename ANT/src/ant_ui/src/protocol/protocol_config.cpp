#include "ant_ui/protocol/protocol_config.h"

#include "ant_ui/protocol/config_file.h"

#include <QDebug>
#include <QFileInfo>
#include <QJsonObject>
#include <QJsonValue>

#include <algorithm>

namespace ant_ui
{
namespace protocol
{
namespace
{

std::size_t positiveSize(const QJsonObject& object, const QString& key, std::size_t fallback,
                         std::size_t maxValue)
{
  if (!object.contains(key)) return fallback;
  const double value = object.value(key).toDouble(-1);
  if (value <= 0) return fallback;
  return std::min(static_cast<std::size_t>(value), maxValue);
}

int positiveInt(const QJsonObject& object, const QString& key, int fallback, int maxValue)
{
  if (!object.contains(key)) return fallback;
  const int value = object.value(key).toInt(-1);
  if (value <= 0) return fallback;
  return std::min(value, maxValue);
}

/**
 * @brief 读布尔开关（如 heartbeat_enabled）。
 *
 * JSON 里的 true/false 最规范；现场手写配置常带引号或写 0/1，这里一并接受，
 * 免得"看起来关了其实还开着"。非法值保留默认并 warning，不阻断启动。
 */
bool boolFlag(const QJsonObject& object, const QString& key, bool fallback)
{
  if (!object.contains(key)) return fallback;

  const QJsonValue value = object.value(key);
  if (value.isBool()) return value.toBool();
  if (value.isDouble()) return value.toDouble() != 0.0;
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

  qWarning().noquote() << QStringLiteral("协议配置：%1 不是布尔值，保留默认 %2")
                              .arg(key, fallback ? QStringLiteral("true")
                                                 : QStringLiteral("false"));
  return fallback;
}

/**
 * @brief 归一化监听地址：空串、"*"、"all"、"auto" 都按全部网卡（0.0.0.0）处理。
 *
 * 现场手写配置时这几种写法都有人用；统一成 Qt 认的 0.0.0.0，
 * 否则会被当成主机名去解析，结果是"监听失败"而不是"监听全部网卡"。
 */
QString normalisedBind(const QString& text)
{
  const QString value = text.trimmed();
  if (value.isEmpty() || value == QStringLiteral("*") ||
      value.compare(QStringLiteral("all"), Qt::CaseInsensitive) == 0 ||
      value.compare(QStringLiteral("auto"), Qt::CaseInsensitive) == 0)
  {
    return QStringLiteral("0.0.0.0");
  }
  return value;
}

}  // namespace

ProtocolConfig::ProtocolConfig() = default;

ProtocolConfig& ProtocolConfig::instance()
{
  static ProtocolConfig config;
  return config;
}

bool ProtocolConfig::load(const QStringList& arguments, QString* error)
{
  if (error != nullptr) error->clear();
  ProtocolConfig& config = instance();
  config = ProtocolConfig();

  // 解析顺序（只认统一配置，见 config_file.h）：
  //   --protocol-config > --config > 程序目录/当前目录/用户目录的 ant_ui.json
  //   > 内置默认值。旧的 protocol.json 不再读取。
  const QString sectionFlag =
      configArgumentValue(arguments, QStringLiteral("--protocol-config"));
  const QString explicitConfig = explicitUnifiedConfigPath(arguments);

  QJsonObject root;
  QString path;
  bool loaded = false;
  if (!sectionFlag.isEmpty())
  {
    if (!QFileInfo::exists(sectionFlag))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("协议配置文件不存在：%1").arg(sectionFlag);
      }
      return false;
    }
    const ConfigSectionResult result =
        readConfigSection(sectionFlag, configSectionProtocol(), &root, error);
    if (result == ConfigSectionResult::Failed)
    {
      return false;
    }
    if (result == ConfigSectionResult::Missing)
    {
      qWarning().noquote()
          << QStringLiteral("%1 没有 protocol 段，使用内置默认值").arg(sectionFlag);
      return true;
    }
    path = sectionFlag;
    loaded = true;
  }
  else if (!explicitConfig.isEmpty())
  {
    if (!QFileInfo::exists(explicitConfig))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("统一配置不存在：%1").arg(explicitConfig);
      }
      return false;
    }
    const ConfigSectionResult result =
        readConfigSection(explicitConfig, configSectionProtocol(), &root, error);
    if (result == ConfigSectionResult::Failed)
    {
      return false;
    }
    if (result == ConfigSectionResult::Missing)
    {
      qWarning().noquote()
          << QStringLiteral("%1 没有 protocol 段，使用内置默认值").arg(explicitConfig);
      return true;
    }
    path = explicitConfig;
    loaded = true;
  }
  else
  {
    const QString unified = autoUnifiedConfigPath();
    if (!unified.isEmpty())
    {
      const ConfigSectionResult result =
          readConfigSection(unified, configSectionProtocol(), &root, error);
      if (result == ConfigSectionResult::Failed)
      {
        return false;
      }
      if (result == ConfigSectionResult::Loaded)
      {
        path = unified;
        loaded = true;
      }
    }
    // 没有统一配置 / 统一配置里没有 protocol 段：使用内置默认值。
    // 旧 protocol.json 不再读取（启动时由 MainWindow 统一提示）。
  }

  if (!loaded)
  {
    return true;  // 默认值
  }

  const QString mode = root.value(QStringLiteral("mode")).toString().trimmed().toLower();
  if (mode == QStringLiteral("v1") || mode == QStringLiteral("v2") ||
      mode == QStringLiteral("auto"))
  {
    config.mode_ = mode;
  }
  else if (root.contains(QStringLiteral("mode")))
  {
    qWarning("协议配置：mode 非法，保留默认 v2");
  }

  config.heartbeatEnabled_ =
      boolFlag(root, QStringLiteral("heartbeat_enabled"), config.heartbeatEnabled_);

  // 可选：心跳周期与判定窗口。缺省保持协议规范的 2 s / 6 s / 3 s，
  // 高延迟现场可放宽 lost_after_ms（ant_ui.json 的 protocol 模块里有参考值），
  // 避免尖峰误判断链。
  const QJsonObject heartbeat = root.value(QStringLiteral("heartbeat")).toObject();
  if (!heartbeat.isEmpty())
  {
    config.heartbeatPeriodMs_ =
        positiveInt(heartbeat, QStringLiteral("period_ms"), config.heartbeatPeriodMs_, 60000);
    if (config.heartbeatPeriodMs_ < 500)
    {
      qWarning("协议配置：heartbeat.period_ms 小于 500，按 500 ms 处理");
      config.heartbeatPeriodMs_ = 500;
    }

    config.heartbeatLostAfterMs_ =
        positiveInt(heartbeat, QStringLiteral("lost_after_ms"),
                    config.heartbeatPeriodMs_ * 3, 300000);
    if (config.heartbeatLostAfterMs_ < config.heartbeatPeriodMs_)
    {
      qWarning("协议配置：heartbeat.lost_after_ms 小于 period_ms，按 period_ms 处理");
      config.heartbeatLostAfterMs_ = config.heartbeatPeriodMs_;
    }

    config.heartbeatDegradedAfterMs_ =
        positiveInt(heartbeat, QStringLiteral("degraded_after_ms"),
                    config.heartbeatPeriodMs_ + config.heartbeatPeriodMs_ / 2, 300000);
    if (config.heartbeatDegradedAfterMs_ > config.heartbeatLostAfterMs_)
    {
      qWarning("协议配置：heartbeat.degraded_after_ms 大于 lost_after_ms，"
               "按 lost_after_ms 处理");
      config.heartbeatDegradedAfterMs_ = config.heartbeatLostAfterMs_;
    }
  }

  if (root.contains(QStringLiteral("fallback_to_v1")))
  {
    config.fallbackToV1_ = root.value(QStringLiteral("fallback_to_v1")).toBool(true);
  }
  config.fallbackFailures_ =
      positiveInt(root, QStringLiteral("fallback_failures"), config.fallbackFailures_, 10);

  // 服务端监听端点（可选）：现场改 IP/端口不必重新编译，也不用去翻注册表里的 QSettings。
  // 非法值只告警并保留默认 0.0.0.0:9201，不阻断启动。
  const QJsonObject server = root.value(QStringLiteral("server")).toObject();
  if (!server.isEmpty())
  {
    config.hasServerSection_ = true;

    if (server.contains(QStringLiteral("bind")))
    {
      config.serverBind_ = normalisedBind(server.value(QStringLiteral("bind")).toString());
    }

    if (server.contains(QStringLiteral("port")))
    {
      // 端口接受数字与数字字符串（现场手写常带引号）；越界按默认处理。
      const QJsonValue portValue = server.value(QStringLiteral("port"));
      int port = portValue.toInt(-1);
      if (port < 0 && portValue.isString())
      {
        bool ok = false;
        const int parsed = portValue.toString().trimmed().toInt(&ok);
        port = ok ? parsed : -1;
      }
      if (port > 0 && port < 65536)
      {
        config.serverPort_ = static_cast<quint16>(port);
      }
      else
      {
        qWarning("协议配置：server.port 非法（需 1-65535），保留默认 %u",
                 static_cast<unsigned>(config.serverPort_));
      }
    }

    // 只影响界面提示，不改变实际绑定：填了就用它告诉车体侧该连哪个地址。
    const QString advertise = server.value(QStringLiteral("advertise_ip")).toString().trimmed();
    if (!advertise.isEmpty())
    {
      config.serverAdvertiseIp_ = advertise;
    }
  }

  const QJsonObject fileObject = root.value(QStringLiteral("file")).toObject();
  config.fileChunkBytes_ =
      positiveInt(fileObject, QStringLiteral("chunk_bytes"), config.fileChunkBytes_,
                  4 * 1024 * 1024);
  config.fileWindow_ =
      positiveInt(fileObject, QStringLiteral("window"), config.fileWindow_, 16);
  config.requestTimeoutMs_ =
      positiveInt(fileObject, QStringLiteral("request_timeout_ms"),
                  config.requestTimeoutMs_, 60000);
  config.totalTimeoutMs_ =
      positiveInt(fileObject, QStringLiteral("total_timeout_ms"),
                  config.totalTimeoutMs_, 300000);
  if (config.totalTimeoutMs_ < config.requestTimeoutMs_)
  {
    config.totalTimeoutMs_ = config.requestTimeoutMs_;
  }
  config.vehicleLogRateMiB_ = positiveInt(root.value(QStringLiteral("vehicle_log")).toObject(),
                                         QStringLiteral("rate_mib_s"), config.vehicleLogRateMiB_, 1024);

  const QJsonObject limits = root.value(QStringLiteral("limits")).toObject();
  config.realtimeBodyBytes_ =
      positiveSize(limits, QStringLiteral("realtime_body_bytes"), config.realtimeBodyBytes_,
                   4 * 1024 * 1024);
  config.fileBodyBytes_ =
      positiveSize(limits, QStringLiteral("file_body_bytes"), config.fileBodyBytes_,
                   8 * 1024 * 1024);
  config.cloudBodyBytes_ =
      positiveSize(limits, QStringLiteral("cloud_body_bytes"), config.cloudBodyBytes_,
                   16 * 1024 * 1024);
  config.cloudInlineBytes_ =
      positiveSize(limits, QStringLiteral("cloud_inline_bytes"), config.cloudInlineBytes_,
                   8 * 1024 * 1024);

  config.sourcePath_ = path;
  return true;
}

std::size_t ProtocolConfig::maxBodyBytes(int channel) const
{
  switch (channel)
  {
    case 1: return realtimeBodyBytes_;
    case 2: return fileBodyBytes_;
    case 3: return cloudBodyBytes_;
    default: return cloudBodyBytes_;
  }
}

}  // namespace protocol
}  // namespace ant_ui
