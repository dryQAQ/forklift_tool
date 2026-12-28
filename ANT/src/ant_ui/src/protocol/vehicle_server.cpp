#include "ant_ui/protocol/vehicle_server.h"

#include <QMetaObject>

#include "ant_ui/protocol/frame_queue.h"

namespace ant_ui
{
namespace protocol
{

VehicleServer::VehicleServer(QObject* parent)
  : QObject(parent)
  , server_(new hp::TcpServer())
{
  installHooks();
}

VehicleServer::~VehicleServer()
{
  stop();
}

void VehicleServer::installHooks()
{
  hp::TcpServer::Hooks hooks;
  hooks.onAccept = [this](hp::ConnId connId, std::uintptr_t socket) {
    return onAccept(connId, socket);
  };
  hooks.onReceive = [this](hp::ConnId connId, const unsigned char* data, int length) {
    return onReceive(connId, data, length);
  };
  hooks.onClose = [this](hp::ConnId connId, int errorCode) { onClose(connId, errorCode); };
  server_->setHooks(std::move(hooks));
}

bool VehicleServer::start(const QString& bindAddress, quint16 port, QString* error)
{
  if (running_.load())
  {
    return true;
  }

  bindAddress_ = bindAddress;
  port_ = port;

  server_->setMaxConnectionCount(32);
  server_->setNoDelay(true);
  server_->setKeepAlive(30000, 5000);
  server_->setWorkerThreadCount(2);

  if (!server_->start(bindAddress_.toStdString(), static_cast<unsigned short>(port)))
  {
    if (error != nullptr)
    {
      const QString detail = QString::fromStdString(server_->lastError());
      *error = detail.isEmpty()
                   ? QStringLiteral("无法监听 %1:%2（端口可能被占用）").arg(bindAddress_).arg(port)
                   : QStringLiteral("无法监听 %1:%2：%3").arg(bindAddress_).arg(port).arg(detail);
    }
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    decoders_.clear();
  }
  running_.store(true);

  QMetaObject::invokeMethod(
      this,
      [this]() {
        emit statusChanged(QStringLiteral("监听已启动 %1:%2").arg(bindAddress_).arg(port_));
      },
      Qt::QueuedConnection);
  return true;
}

void VehicleServer::stop()
{
  if (!running_.exchange(false))
  {
    return;
  }
  server_->stop();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    decoders_.clear();
  }
  // 排队发送：stop() 可能发生在析构链中，此时接收方控件可能已销毁，
  // 同步 emit 会让回调访问悬空指针。
  QMetaObject::invokeMethod(
      this, [this]() { emit statusChanged(QStringLiteral("监听已停止")); },
      Qt::QueuedConnection);
}

int VehicleServer::clientCount() const
{
  if (!running_.load())
  {
    return 0;
  }
  return static_cast<int>(server_->connectionCount());
}

void VehicleServer::setInboundQueue(std::shared_ptr<FrameQueue> queue)
{
  inboundQueueRaw_.store(nullptr);
  inboundQueue_ = std::move(queue);
  inboundQueueRaw_.store(inboundQueue_.get());
}

bool VehicleServer::sendTo(int connectionId, const QByteArray& body, quint16 reserved,
                           QString* error)
{
  if (!running_.load())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("服务端未监听");
    }
    return false;
  }

  const std::string frame =
      encodeFrame(std::string(body.constData(), static_cast<std::size_t>(body.size())), reserved);
  std::lock_guard<std::mutex> lock(sendMutex_);
  if (!server_->send(static_cast<hp::ConnId>(connectionId), frame.data(),
                     static_cast<int>(frame.size())))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("发送失败：连接 %1").arg(connectionId);
    }
    return false;
  }
  return true;
}

int VehicleServer::broadcast(const QByteArray& body, quint16 reserved)
{
  if (!running_.load())
  {
    return 0;
  }

  const std::string frame =
      encodeFrame(std::string(body.constData(), static_cast<std::size_t>(body.size())), reserved);
  std::vector<hp::ConnId> targets;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    targets.reserve(decoders_.size());
    for (const auto& entry : decoders_)
    {
      targets.push_back(entry.first);
    }
  }

  int sent = 0;
  std::lock_guard<std::mutex> lock(sendMutex_);
  for (const hp::ConnId id : targets)
  {
    if (server_->send(id, frame.data(), static_cast<int>(frame.size())))
    {
      ++sent;
    }
  }
  return sent;
}

QString VehicleServer::peerAddress(hp::ConnId connId) const
{
  const std::string peer = server_->peerAddress(connId);
  if (!peer.empty())
  {
    return QString::fromStdString(peer);
  }
  return QStringLiteral("连接 %1").arg(static_cast<qulonglong>(connId));
}

hp::HandleResult VehicleServer::onAccept(hp::ConnId connId, std::uintptr_t)
{
  {
    std::lock_guard<std::mutex> lock(mutex_);
    decoders_[connId] = std::unique_ptr<FrameDecoder>(new FrameDecoder());
  }

  const QString peer = peerAddress(connId);
  const int id = static_cast<int>(connId);
  QMetaObject::invokeMethod(
      this,
      [this, id, peer]() {
        emit clientConnected(id, peer);
        emit statusChanged(QStringLiteral("%1 已连接").arg(peer));
      },
      Qt::QueuedConnection);
  return hp::HandleResult::Ok;
}

hp::HandleResult VehicleServer::onReceive(hp::ConnId connId, const unsigned char* data,
                                          int length)
{
  if (data == nullptr || length <= 0)
  {
    return hp::HandleResult::Ok;
  }

  std::vector<Frame> frames;
  bool fatal = false;
  std::string errorCode;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = decoders_.find(connId);
    if (it == decoders_.end())
    {
      return hp::HandleResult::Error;
    }
    fatal = !it->second->feed(
        reinterpret_cast<const char*>(data), static_cast<std::size_t>(length),
        [&frames](const Frame& frame) { frames.push_back(frame); }, &errorCode);
  }

  const int id = static_cast<int>(connId);
  if (fatal)
  {
    const QString error = QString::fromStdString(errorCode);
    QMetaObject::invokeMethod(
        this, [this, id, error]() { emit protocolError(id, error); }, Qt::QueuedConnection);
    return hp::HandleResult::Error;
  }

  FrameQueue* inboundQueue = inboundQueueRaw_.load();
  for (const Frame& frame : frames)
  {
    if (inboundQueue != nullptr)
    {
      InboundFrame inbound;
      inbound.body = QByteArray(frame.body.data(), static_cast<int>(frame.body.size()));
      constexpr int kRawPreviewBytes = 64 * 1024;
      const int previewBytes = static_cast<int>(
          frame.raw.size() > static_cast<std::size_t>(kRawPreviewBytes)
              ? static_cast<std::size_t>(kRawPreviewBytes)
              : frame.raw.size());
      inbound.rawPreview = QByteArray(frame.raw.data(), previewBytes);
      inbound.rawTruncated = frame.raw.size() > static_cast<std::size_t>(previewBytes);
      inbound.reserved = frame.reserved;
      inbound.frameBytes = frame.frameBytes;
      inbound.channel = static_cast<int>(frame.channel);
      inbound.connectionId = id;
      inbound.fromClient = false;
      inbound.peer = peerAddress(connId);
      inboundQueue->push(std::move(inbound));
      continue;
    }

    const QByteArray raw(frame.raw.data(), static_cast<int>(frame.raw.size()));
    const QByteArray body(frame.body.data(), static_cast<int>(frame.body.size()));
    const quint16 reserved = frame.reserved;
    const int frameBytes = frame.frameBytes;
    QMetaObject::invokeMethod(
        this,
        [this, id, raw, body, reserved, frameBytes]() {
          emit frameReceived(id, raw, body, reserved, frameBytes);
        },
        Qt::QueuedConnection);
  }
  return hp::HandleResult::Ok;
}

void VehicleServer::onClose(hp::ConnId connId, int)
{
  {
    std::lock_guard<std::mutex> lock(mutex_);
    decoders_.erase(connId);
  }
  const int id = static_cast<int>(connId);
  QMetaObject::invokeMethod(
      this, [this, id]() { emit clientDisconnected(id); }, Qt::QueuedConnection);
}

}  // namespace protocol
}  // namespace ant_ui
