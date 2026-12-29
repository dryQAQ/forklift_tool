/**
 * @file protocol_config.h
 * @brief 可现场修改的协议配置（ant_ui.json 的 protocol 模块）。
 *
 * 加载优先级（详见 config_file.h）：
 *   --protocol-config <文件> > --config <文件>
 *   > 程序目录/当前目录/用户配置目录的 ant_ui.json（protocol 段）> 内置默认值
 *
 * 旧的 protocol.json 不再读取。文件缺失/字段非法时使用默认值；
 * 非法字段会记录 warning，不影响启动。
 */
#ifndef ANT_UI_PROTOCOL_PROTOCOL_CONFIG_H
#define ANT_UI_PROTOCOL_PROTOCOL_CONFIG_H

#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <cstddef>
#include <cstdint>

namespace ant_ui
{
namespace protocol
{

class ProtocolConfig
{
public:
  static ProtocolConfig& instance();

  /** @brief 启动时加载一次；返回 false 表示显式指定的文件不可用。 */
  static bool load(const QStringList& arguments, QString* error = nullptr);

  bool loadedFromFile() const { return !sourcePath_.isEmpty(); }
  QString sourcePath() const { return sourcePath_; }

  QString mode() const { return mode_; }  // v2 / v1 / auto
  /**
   * @brief 心跳机制总开关（ant_ui.json 的 `protocol.heartbeat_enabled`，默认 true）。
   *
   * false：不发 ping、不做 pong 超时判定，也不因心跳超时重连。用于兼容
   * 不回 pong 的旧车体；代价是半开连接（拔网线）只有靠断开事件发现。
   */
  bool heartbeatEnabled() const { return heartbeatEnabled_; }
  /**
   * @brief 心跳周期与判定窗口（ant_ui.json 的 `protocol.heartbeat` 段，可选）。
   *
   * 默认 2000/6000/3000 ms，与协议规范一致；高延迟现场可放宽 lost_after_ms，
   * 避免 Wi-Fi 尖峰导致误判断链。只影响客户端本地判定，线缆帧不变。
   */
  int heartbeatPeriodMs() const { return heartbeatPeriodMs_; }
  int heartbeatLostAfterMs() const { return heartbeatLostAfterMs_; }
  int heartbeatDegradedAfterMs() const { return heartbeatDegradedAfterMs_; }
  bool fallbackToV1() const { return fallbackToV1_; }
  int fallbackFailures() const { return fallbackFailures_; }

  /**
   * @brief 服务端监听端点（ant_ui.json 的 `protocol.server` 段，可选）。
   *
   * 以前监听地址/端口写死在代码里，只能靠「监听设置」对话框存进 QSettings，
   * 换机器或换网段要重新点一遍。现在改成配置文件优先：
   *   bind         = 监听地址，默认 0.0.0.0（全部网卡）；写具体网卡 IP 则只监听该网卡。
   *   port         = 监听端口，默认 9201。
   *   advertise_ip = 界面/日志里对外显示的 IP（协议调试台「服务端：监听 x:x」）；
   *                  只影响提示文案，不改变实际绑定；留空 = 自动探测本机网卡。
   */
  QString serverBind() const { return serverBind_; }
  quint16 serverPort() const { return serverPort_; }
  QString serverAdvertiseIp() const { return serverAdvertiseIp_; }
  /** @brief 配置文件里是否真的写了 `server` 段（没写时由调用方回退到 QSettings）。 */
  bool hasServerSection() const { return hasServerSection_; }

  int fileChunkBytes() const { return fileChunkBytes_; }
  int fileWindow() const { return fileWindow_; }
  int requestTimeoutMs() const { return requestTimeoutMs_; }
  int totalTimeoutMs() const { return totalTimeoutMs_; }
  int vehicleLogRateMiB() const { return vehicleLogRateMiB_; }

  std::size_t realtimeBodyBytes() const { return realtimeBodyBytes_; }
  std::size_t fileBodyBytes() const { return fileBodyBytes_; }
  std::size_t cloudBodyBytes() const { return cloudBodyBytes_; }
  std::size_t cloudInlineBytes() const { return cloudInlineBytes_; }
  std::size_t maxBodyBytes(int channel) const;

private:
  ProtocolConfig();

  /** @brief 默认 v2（16 字节头/三连接）；旧 v1 网关由 VehicleClient 自动回退。 */
  QString mode_{QStringLiteral("v2")};
  bool heartbeatEnabled_{true};
  int heartbeatPeriodMs_{2000};
  int heartbeatLostAfterMs_{6000};
  int heartbeatDegradedAfterMs_{3000};
  bool fallbackToV1_{true};
  int fallbackFailures_{3};
  QString serverBind_{QStringLiteral("0.0.0.0")};
  quint16 serverPort_{9201};
  QString serverAdvertiseIp_;
  bool hasServerSection_{false};
  int fileChunkBytes_{384 * 1024};
  int fileWindow_{4};
  int requestTimeoutMs_{5000};
  int totalTimeoutMs_{30000};
  int vehicleLogRateMiB_{64};
  std::size_t realtimeBodyBytes_{64 * 1024};
  std::size_t fileBodyBytes_{1024 * 1024};
  std::size_t cloudBodyBytes_{4 * 1024 * 1024};
  std::size_t cloudInlineBytes_{1024 * 1024};
  QString sourcePath_;
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_PROTOCOL_CONFIG_H
