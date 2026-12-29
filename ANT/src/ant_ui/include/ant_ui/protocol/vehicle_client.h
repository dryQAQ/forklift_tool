/**
 * @file vehicle_client.h
 * @brief HP-Socket TCP 客户端：v1 单连接 / v2 同端口三连接
 *
 * v1：8 字节头，一条连接承载全部业务。
 * v2：16 字节头，channel 1/2/3 各一条连接；由 setProtocolV2(true) 开启。
 *
 * 应用层默认是 `auto`（先按 v1 连，pong 带 "v2-multichannel" 再升级），
 * 因为现场车体网关可能还没部署 v2。强制 v2 时若发现对端发的是 v1 帧，
 * 会立即回退 v1 单连接。
 */
#ifndef ANT_UI_PROTOCOL_VEHICLE_CLIENT_H
#define ANT_UI_PROTOCOL_VEHICLE_CLIENT_H

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>

class QTimer;

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>

#include "ant_ui/protocol/frame_codec.h"
#include "ant_ui/protocol/tcp_socket.h"

namespace ant_ui
{
namespace protocol
{

class FrameQueue;

class VehicleClient final : public QObject
{
  Q_OBJECT

public:
  explicit VehicleClient(QObject* parent = nullptr);
  ~VehicleClient() override;

  /**
   * @brief 是否使用 v2 三连接；必须在 connectTo/startAutoReconnect 之前调用。
   *
   * 默认 false（v1 单连接）。开启后 channel 1/2/3 各建一条连接；
   * channel 1 失败视为整体断开，2/3 失败只影响文件/PCD。
   */
  void setProtocolV2(bool enabled);
  bool protocolV2() const { return protocolV2_.load(); }

  /**
   * @brief v1 探测到网关支持 v2 后自动升级为三连接。
   *
   * 只执行一次；升级失败连续 3 次会回退 v1。调用方应先确认
   * pong.capabilities 含 "v2-multichannel"。
   *
   * 回退条件有两条：
   *   - v2 连接上收到 v1 帧（对端根本不是 v2 网关）→ 立即回退；
   *   - 主连接连续 fallback_failures 次断链 → 回退。
   * 注意：TCP 连上不算成功，只有收到合法帧才清零失败计数——旧网关
   * accept 后会立刻推 v1 帧，否则这里会被"连上又被本端关掉"无限循环。
   */
  void enableV2FromProbe();

  /** @brief 配置 v2 连续失败后的回退策略（来自 protocol.json）。 */
  void setV2FallbackPolicy(bool enabled, int failures);

  bool connectTo(const QString& host, quint16 port, QString* error);
  void disconnectFromPeer();
  bool connected() const;

  /**
   * @brief 设置收帧队列（生产路径）。
   *
   * 设置后 HP-Socket 回调只入队，不再为每帧 queued 到 GUI；未设置时保留
   * frameReceived 旧路径，供测试/兼容使用。必须在连接前设置；停止连接后
   * 再 setInboundQueue(nullptr) 清空。
   */
  void setInboundQueue(std::shared_ptr<FrameQueue> queue);

  /**
   * @brief 建立常连接：断线后按指数退避自动重连。
   *
   * 与 connectTo 的区别是记录目标端点，断线时自动重试；disconnectFromPeer
   * 会取消自动重连。
   */
  void startAutoReconnect(const QString& host, quint16 port);
  bool autoReconnectEnabled() const { return wanted_; }

  bool sendFrame(const QByteArray& body, quint16 reserved, QString* error);

  /**
   * @brief 指定 channel 发送。
   *
   * v1 下忽略 channel（固定走唯一连接）；v2 下 channel 1/2/3 各自连接。
   * 文件服务用 File，PCD 用 Cloud，控制/实时用 Realtime。
   */
  bool sendFrameOnChannel(const QByteArray& body, Channel channel, QString* error,
                          quint16 reserved = 0);

  /**
   * @brief 下发订阅规则（协议 v1.1 的 op=subscribe）。
   *
   * v2 下走 channel 1；file/cloud 连接在建立时会自动发空订阅，
   * 避免旧网关把全部话题推到三条连接。
   */
  bool subscribeTopics(const QStringList& entries, const QHash<QString, int>& rates,
                       QString* error = nullptr);

  quint64 txFrames() const { return txFrames_.load(); }
  quint64 rxFrames() const { return rxFrames_.load(); }

  /** @brief 最近一次连接关闭时 HP-Socket 上报的错误码（0 通常是我们主动关闭）。 */
  int lastCloseError() const { return lastCloseErrorCode_.load(); }

  /** @brief 只控制七路实时点云在接收端的过滤，保持车端订阅。 */
  void setPerceptionCloudDisplay(bool enabled) { perceptionCloudDisplay_.store(enabled); }
  /** @brief 更新通道 3 订阅列表及网关支持的接收窗口。 */
  bool subscribeCloudTopics(const QStringList& topics, QString* error, bool cloudWindow = false);

  /** @brief 指定通道是否已连接（v1 下只有 Realtime 有效）。 */
  bool channelConnected(Channel channel) const;
  quint64 vehicleLogConnection() const;
  bool sendVehicleLogFrame(quint64 connection, const QByteArray& body);

signals:
  void connectedToPeer(const QString& host, quint16 port);
  void disconnectedFromPeer();
  void frameReceived(const QByteArray& body, quint16 reserved, int frameBytes);
  void frameReceivedOnChannel(const QByteArray& body, int channel, quint16 reserved,
                              int frameBytes);
  void protocolError(const QString& error);
  void statusChanged(const QString& text);
  void channelConnectedChanged(int channel, bool connected);
  void vehicleLogFrame(quint64 connection, const QByteArray& body);
  /** @brief v2 不可用、自动回退到 v1 单连接（reason 可直接展示给用户）。 */
  void protocolDowngraded(const QString& reason);

private:
  struct Link
  {
    explicit Link(Channel value) : channel(value) {}
    Channel channel{Channel::Realtime};
    std::unique_ptr<hp::TcpClient> client;
    std::unique_ptr<FrameDecoder> decoder;
    std::mutex sendMutex;
    std::atomic<bool> connected{false};
    /** @brief 本次 startLink 是否真的连上过；没连上就关（网关离线/拒绝）不算 v2 失败。 */
    std::atomic<bool> attemptConnected{false};
    /** @brief 本连接是否已解出过合法帧；用来区分"对端是 v1"与"链路中途损坏"。 */
    std::atomic<bool> sawValidFrame{false};
    std::atomic<int> reconnectDelayMs{200};
    QTimer* reconnectTimer{nullptr};
  };

  void installHooks(Link& link);
  bool startLink(Link& link);
  void scheduleReconnect(Link& link);
  void onConnected(Link& link);
  hp::HandleResult onReceive(Link& link, const unsigned char* data, int length);
  void onClosed(Link& link, int errorCode);
  Link* linkFor(Channel channel);
  const Link* linkFor(Channel channel) const;
  void sendChannelSubscribe(Channel channel, const QStringList& entries,
                            const QHash<QString, int>& rates);
  /** @brief 工作线程调用：把回退请求连同会话代次投递到对象线程执行。 */
  void requestV1Fallback(const QString& reason);
  /** @brief 对象线程执行：切回 v1 并重建主连接；generation 不匹配说明会话已换，直接丢弃。 */
  void performV1Fallback(const QString& reason, quint64 generation);

  std::array<std::unique_ptr<Link>, 3> links_;
  std::shared_ptr<FrameQueue> inboundQueue_;
  /** @brief HP-Socket 回调线程读取；停止连接后、清除 shared_ptr 前置空。 */
  std::atomic<FrameQueue*> inboundQueueRaw_{nullptr};
  std::atomic<bool> connected_{false};
  std::atomic<quint64> txFrames_{0};
  std::atomic<quint64> rxFrames_{0};
  std::atomic<int> lastCloseErrorCode_{0};

  QString host_;
  quint16 port_{0};
  bool wanted_{false};
  std::atomic<bool> protocolV2_{false};
  std::atomic<bool> cloudWindow_{false};
  std::atomic<bool> perceptionCloudDisplay_{false};
  std::atomic<bool> v2ProbeTried_{false};
  std::atomic<bool> v2FallbackEnabled_{true};
  std::atomic<int> v2FallbackFailures_{3};
  std::atomic<int> v2Failures_{0};
  /** @brief 本连接上是否收到过 v1 帧（对端不是 v2 网关）。 */
  std::atomic<bool> v2PeerIsV1_{false};
  /** @brief 回退过程中主动关闭旧连接：抑制重复的断开事件。 */
  std::atomic<bool> fallbackInProgress_{false};
  /** @brief 本端主动 stop 连接（断开/换址/升级/回退）：这类关闭不计入 v2 失败。 */
  std::atomic<bool> closingByUs_{false};
  /** @brief 每次新会话/换址递增；排队的回退请求靠它丢弃过期请求。 */
  std::atomic<quint64> sessionGeneration_{0};
  std::atomic<quint64> vehicleLogGeneration_{1};
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_VEHICLE_CLIENT_H
