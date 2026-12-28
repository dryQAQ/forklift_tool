/**
 * @file gateway_server.h
 * @brief HP-Socket CTcpServer 封装：同端口 v1/v2、每连接版本/通道、自定义分帧
 *
 * 所有监听器回调都在 HP-Socket 工作线程中执行，回调内禁止调用 start()/stop()，
 * 也禁止直接操作 QWidget。
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_GATEWAY_SERVER_H
#define FORKLIFT_NAV_DEPLOY_BUS_GATEWAY_SERVER_H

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

#include "forklift_nav_deploy/bus/frame.h"
#include "forklift_nav_deploy/bus/topic_spec.h"

namespace forklift_nav {
namespace bus {

using ConnId = CONNID;

class GatewayServer final : public CTcpServerListener {
 public:
  struct Handlers {
    std::function<void(ConnId, const FrameMeta&, std::string)> onFrame;
    /** @brief 分帧不可恢复（如帧超限）；调用后 HP-Socket 会关闭连接。 */
    std::function<void(ConnId, const std::string&)> onProtocolError;
    std::function<void(ConnId)> onClosed;
    std::function<void(ConnId)> onAccepted;
  };

  GatewayServer();
  ~GatewayServer() override;

  bool start(const BusConfig& config, Handlers handlers, std::string* error);
  void stop();
  bool running() const { return running_.load(); }

  /** @brief 按该连接已判定的 v1/v2 + channel 回帧。 */
  bool sendFrame(ConnId connId, std::string_view body);
  /** @brief 显式指定版本/通道（握手/诊断用）。 */
  bool sendFrame(ConnId connId, const FrameMeta& meta, std::string_view body);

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
    std::mutex sendMutex;
  };

  CTcpServerPtr server_;
  Handlers handlers_;
  mutable std::mutex mutex_;
  std::unordered_map<CONNID, std::unique_ptr<ConnState>> conns_;
  std::size_t maxFrameBytes_{kDefaultMaxFrameBytes};
  std::atomic<bool> running_{false};
};

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_GATEWAY_SERVER_H
