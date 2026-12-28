#include "forklift_nav_deploy/bus/gateway_server.h"

#include <utility>
#include <vector>

namespace forklift_nav {
namespace bus {

GatewayServer::GatewayServer() : server_(this) {}

GatewayServer::~GatewayServer() { stop(); }

bool GatewayServer::start(const BusConfig& config, Handlers handlers,
                          std::string* error) {
  if (running_.load()) return true;

  {
    std::lock_guard<std::mutex> lock(mutex_);
    handlers_ = std::move(handlers);
    conns_.clear();
    maxFrameBytes_ = config.maxFrameBytes;
  }

  server_->SetMaxConnectionCount(static_cast<DWORD>(config.maxClients));
  server_->SetNoDelay(TRUE);
  server_->SetKeepAliveTime(30000);
  server_->SetKeepAliveInterval(5000);
  // 三条连接 + 文件/点云并发：给 I/O 回调留足线程。
  server_->SetWorkerThreadCount(4);

  if (!server_->Start(config.bind.c_str(), static_cast<USHORT>(config.port))) {
    if (error != nullptr) {
      *error = "无法监听 " + config.bind + ":" + std::to_string(config.port) +
               "（端口可能被占用）";
    }
    return false;
  }
  running_.store(true);
  return true;
}

void GatewayServer::stop() {
  if (!running_.exchange(false)) return;
  server_->Stop();
  std::lock_guard<std::mutex> lock(mutex_);
  conns_.clear();
}

bool GatewayServer::sendFrame(ConnId connId, const FrameMeta& meta,
                              std::string_view body) {
  if (!running_.load()) return false;

  std::lock_guard<std::mutex> mapLock(mutex_);
  const auto it = conns_.find(connId);
  if (it == conns_.end()) return false;
  ConnState& state = *it->second;
  state.version = meta.version;
  state.channel = meta.channel;
  state.metaKnown = true;

  const std::string frame = meta.version == ProtocolVersion::V2
                                ? encodeFrameV2(body, meta.channel)
                                : encodeFrame(body);
  if (frame.empty()) return false;

  std::lock_guard<std::mutex> sendLock(state.sendMutex);
  return server_->Send(connId,
                       reinterpret_cast<const BYTE*>(frame.data()),
                       static_cast<int>(frame.size())) != FALSE;
}

bool GatewayServer::sendFrame(ConnId connId, std::string_view body) {
  FrameMeta meta;
  meta.version = ProtocolVersion::V1;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = conns_.find(connId);
    if (it == conns_.end()) return false;
    if (it->second->metaKnown) {
      meta.version = it->second->version;
      meta.channel = it->second->channel;
    }
  }
  return sendFrame(connId, meta, body);
}

std::size_t GatewayServer::pendingBytes(ConnId connId) const {
  int pending = 0;
  if (server_->GetPendingDataLength(connId, pending) && pending > 0) {
    return static_cast<std::size_t>(pending);
  }
  return 0;
}

std::size_t GatewayServer::connectionCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return conns_.size();
}

EnHandleResult GatewayServer::OnAccept(ITcpServer*, CONNID connId, UINT_PTR) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto state = std::make_unique<ConnState>();
    state->reader.setMaxFrameBytes(maxFrameBytes_);
    conns_[connId] = std::move(state);
  }
  Handlers handlers;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    handlers = handlers_;
  }
  if (handlers.onAccepted) handlers.onAccepted(connId);
  return HR_OK;
}

EnHandleResult GatewayServer::OnReceive(ITcpServer*, CONNID connId,
                                        const BYTE* data, int length) {
  if (data == nullptr || length <= 0) return HR_OK;

  Handlers handlers;
  std::vector<std::pair<FrameMeta, std::string>> frames;
  bool fatal = false;
  std::string errorCode;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = conns_.find(connId);
    if (it == conns_.end()) return HR_ERROR;
    ConnState& state = *it->second;
    const bool ok = state.reader.feed(
        reinterpret_cast<const char*>(data), static_cast<std::size_t>(length),
        [&frames, &state](const FrameMeta& meta, std::string_view body) {
          state.version = meta.version;
          state.channel = meta.channel;
          state.metaKnown = true;
          frames.emplace_back(meta, std::string(body));
        },
        &errorCode);
    fatal = !ok;
    handlers = handlers_;
  }

  if (fatal) {
    if (handlers.onProtocolError) handlers.onProtocolError(connId, errorCode);
    return HR_ERROR;
  }

  for (auto& item : frames) {
    if (handlers.onFrame) handlers.onFrame(connId, item.first, std::move(item.second));
  }
  return HR_OK;
}

EnHandleResult GatewayServer::OnClose(ITcpServer*, CONNID connId,
                                      EnSocketOperation, int) {
  Handlers handlers;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    conns_.erase(connId);
    handlers = handlers_;
  }
  if (handlers.onClosed) handlers.onClosed(connId);
  return HR_OK;
}

}  // namespace bus
}  // namespace forklift_nav
