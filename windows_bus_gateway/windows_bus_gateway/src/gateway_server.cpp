#include "windows_bus_gateway/gateway_server.h"

#include <utility>
#include <vector>

namespace busgw {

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
    realtimeBodyBytes_ = config.realtimeBodyBytes;
    fileBodyBytes_ = config.fileBodyBytes;
    cloudBodyBytes_ = config.cloudBodyBytes;
  }

  server_->SetMaxConnectionCount(static_cast<DWORD>(config.maxClients));
  server_->SetNoDelay(TRUE);
  server_->SetKeepAliveTime(30000);
  server_->SetKeepAliveInterval(5000);
  // v2 三连接 + 文件/点云并发：给 I/O 回调留足线程。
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

void GatewayServer::updateLimits(const BusConfig& config) {
  std::lock_guard<std::mutex> lock(mutex_);
  maxFrameBytes_ = config.maxFrameBytes;
  realtimeBodyBytes_ = config.realtimeBodyBytes;
  fileBodyBytes_ = config.fileBodyBytes;
  cloudBodyBytes_ = config.cloudBodyBytes;
  for (auto& entry : conns_) {
    ConnState& state = *entry.second;
    state.reader.setMaxFrameBytes(maxFrameBytes_);
    state.reader.setChannelLimits(realtimeBodyBytes_, fileBodyBytes_, cloudBodyBytes_);
  }
}

void GatewayServer::stop() {
  if (!running_.exchange(false)) return;
  server_->Stop();
  std::lock_guard<std::mutex> lock(mutex_);
  conns_.clear();
}

bool GatewayServer::sendFrame(ConnId connId, std::string_view body) {
  if (!running_.load()) return false;

  // 先在锁内拿到连接状态并抄出版本/通道；发送期间连接可能被关闭，
  // shared_ptr 保证 ConnState 不悬空，Send 失败由调用方按丢帧处理。
  std::shared_ptr<ConnState> state;
  ProtocolVersion version = ProtocolVersion::V1;
  Channel channel = Channel::None;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = conns_.find(connId);
    if (it == conns_.end()) return false;
    state = it->second;
    if (state->metaKnown) {
      version = state->version;
      channel = state->channel;
    }
  }

  const std::string frame = version == ProtocolVersion::V2
                                ? encodeFrameV2(body, channel)
                                : encodeFrame(body);
  if (frame.empty()) return false;

  std::lock_guard<std::mutex> sendLock(state->sendMutex);
  return server_->Send(connId, reinterpret_cast<const BYTE*>(frame.data()),
                       static_cast<int>(frame.size())) != FALSE;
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
    auto state = std::make_shared<ConnState>();
    state->reader.setMaxFrameBytes(maxFrameBytes_);
    state->reader.setChannelLimits(realtimeBodyBytes_, fileBodyBytes_, cloudBodyBytes_);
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
    // 首帧写入连接版本/通道；后续帧不再覆盖，避免异常客户端把回帧通道改掉。
    // 跨版本/跨通道的帧由 BusRuntime 回 channel-mismatch。
    const bool ok = state.reader.feed(
        reinterpret_cast<const char*>(data), static_cast<std::size_t>(length),
        [&frames, &state](const FrameMeta& meta, std::string_view body) {
          if (!state.metaKnown) {
            state.version = meta.version;
            state.channel = meta.channel;
            state.metaKnown = true;
          }
          frames.emplace_back(meta, std::string(body));
        },
        &errorCode);
    fatal = !ok;
    handlers = handlers_;
  }

  if (fatal) {
    // 协议没有控制帧，超限/非法头只能上报并关闭连接；回调内不直接调用 Disconnect。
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

}  // namespace busgw
