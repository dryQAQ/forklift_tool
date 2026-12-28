/**
 * @file vehicle_server.h
 * @brief HP-Socket TCP 服务端：按协议 v1 分帧并回传 JSON body
 *
 * HP-Socket 回调运行在工作线程，所有 Qt signal 都通过 queued invoke 投递，
 * 调用方可在 GUI 线程安全接收。
 */
#ifndef ANT_UI_PROTOCOL_VEHICLE_SERVER_H
#define ANT_UI_PROTOCOL_VEHICLE_SERVER_H

#include <QByteArray>
#include <QObject>
#include <QString>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "ant_ui/protocol/frame_codec.h"
#include "ant_ui/protocol/tcp_socket.h"

namespace ant_ui
{
namespace protocol
{

class FrameQueue;

class VehicleServer final : public QObject
{
  Q_OBJECT

public:
  explicit VehicleServer(QObject* parent = nullptr);
  ~VehicleServer() override;

  bool start(const QString& bindAddress, quint16 port, QString* error);
  void stop();
  bool listening() const { return running_.load(); }
  QString bindAddress() const { return bindAddress_; }
  quint16 port() const { return port_; }

  int clientCount() const;
  bool sendTo(int connectionId, const QByteArray& body, quint16 reserved, QString* error);
  int broadcast(const QByteArray& body, quint16 reserved);

  /** @brief 设置收帧队列；未设置时保留 frameReceived 旧路径（测试/兼容）。 */
  void setInboundQueue(std::shared_ptr<FrameQueue> queue);

signals:
  void frameReceived(int connectionId, const QByteArray& raw, const QByteArray& body,
                     quint16 reserved, int frameBytes);
  void clientConnected(int connectionId, const QString& peer);
  void clientDisconnected(int connectionId);
  void protocolError(int connectionId, const QString& error);
  void statusChanged(const QString& text);

private:
  void installHooks();
  QString peerAddress(hp::ConnId connId) const;
  hp::HandleResult onAccept(hp::ConnId connId, std::uintptr_t socket);
  hp::HandleResult onReceive(hp::ConnId connId, const unsigned char* data, int length);
  void onClose(hp::ConnId connId, int errorCode);

  std::unique_ptr<hp::TcpServer> server_;
  std::shared_ptr<FrameQueue> inboundQueue_;
  std::atomic<FrameQueue*> inboundQueueRaw_{nullptr};
  mutable std::mutex mutex_;
  std::mutex sendMutex_;
  std::unordered_map<hp::ConnId, std::unique_ptr<FrameDecoder>> decoders_;
  std::atomic<bool> running_{false};
  QString bindAddress_;
  quint16 port_{0};
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_VEHICLE_SERVER_H
