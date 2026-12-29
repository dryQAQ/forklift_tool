/**
 * @file gateway_server.h
 * @brief HP-Socket CTcpServer 封装：同端口 v1/v2、每连接版本/通道、自定义分帧
 *
 * 默认标准是 v2（16 字节头）；v1（8 字节头）仅作旧客户端兼容。
 * 连接按首帧判定版本与 channel，之后回帧一律使用该连接的版本/通道。
 *
 * 注意：所有监听器回调都在 HP-Socket 工作线程中执行，回调内禁止调用
 * start()/stop()，也禁止直接操作 QWidget。
 */
#ifndef WINDOWS_BUS_GATEWAY_GATEWAY_SERVER_H
#define WINDOWS_BUS_GATEWAY_GATEWAY_SERVER_H

#include <hpsocket/HPSocket.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include "windows_bus_gateway/frame.h"
#include "windows_bus_gateway/topic_spec.h"

namespace busgw {

using ConnId = CONNID;

class GatewayServer final : public CTcpServerListener {
 public:
  struct Handlers {
    std::function<void(ConnId, const FrameMeta&, std::string)> onFrame;
    /** @brief 分帧不可恢复（如帧超限/非法通道）；调用后 HP-Socket 会关闭连接。 */
    std::function<void(ConnId, const std::string&)> onProtocolError;
    std::function<void(ConnId)> onClosed;
    std::function<void(ConnId)> onAccepted;
  };

  GatewayServer();
  ~GatewayServer() override;

  bool start(const BusConfig& config, Handlers handlers, std::string* error);
  /** @brief 热更新单帧上限；已存在的连接也立即生效。 */
  void updateLimits(const BusConfig& config);
  void stop();
  bool running() const { return running_.load(); }

  /**
   * @brief 按该连接已判定的版本/通道回一帧。
   *
   * 首帧尚未到达（v1 超时兜底连接）时按 v1 编码。
   */
  bool sendFrame(ConnId connId, std::string_view body);

  std::size_t pendingBytes(ConnId connId) const;
  std::size_t connectionCount() const;

  // ---- 监听器回调 ----
  EnHandleResult OnAccept(ITcpServer* sender, CONNID connId, UINT_PTR socket) override;
  EnHandleResult OnReceive(ITcpServer* sender, CONNID connId, const BYTE* data,
                           int length) override;
  EnHandleResult OnClose(ITcpServer* sender, CONNID connId,
                         EnSocketOperation operation, int errorCode) override;

 private:
  struct ConnState {
    FrameReader reader;
    ProtocolVersion version{ProtocolVersion::V1};
    Channel channel{Channel::None};
    bool metaKnown{false};
    /** 每连接发送锁：保证整帧不会与另一线程的帧交错。 */
    std::mutex sendMutex;
  };

  CTcpServerPtr server_;
  Handlers handlers_;
  mutable std::mutex mutex_;
  std::unordered_map<CONNID, std::shared_ptr<ConnState>> conns_;
  std::size_t maxFrameBytes_{kDefaultMaxFrameBytes};
  std::size_t realtimeBodyBytes_{kMaxRealtimeBodyBytes};
  std::size_t fileBodyBytes_{kMaxFileBodyBytes};
  std::size_t cloudBodyBytes_{kMaxCloudBodyBytes};
  std::atomic<bool> running_{false};
};

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_GATEWAY_SERVER_H
