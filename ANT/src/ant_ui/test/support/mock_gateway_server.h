/**
 * @file mock_gateway_server.h
 * @brief 测试用最小网关：同端口 v1/v2、三连接、channel、ping/pong、fs stub。
 *
 * 不依赖 ROS / HP-Socket，只用 Qt Network，便于在任意开发机跑客户端协议测试。
 *
 * 协议口径（与 docs/ 中的 v2 方案一致）：
 *   v1：8 字节头 AA 55 + uint32 len + uint16 reserved
 *   v2：16 字节头 AA 55 + uint32 len + channel(1B) + 9 字节全 0
 *   v2 channel：1 实时 / 2 文件 / 3 点云
 */
#ifndef ANT_UI_TEST_MOCK_GATEWAY_SERVER_H
#define ANT_UI_TEST_MOCK_GATEWAY_SERVER_H

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

class QTcpServer;
class QTcpSocket;

class MockGatewayServer : public QObject
{
public:
  explicit MockGatewayServer(QObject* parent = nullptr);
  ~MockGatewayServer() override;

  bool listen(quint16 port = 0);
  quint16 port() const;
  void stop();

  int connectionCount() const;
  QString lastError() const;

  void setCapabilities(const QStringList& capabilities);
  QStringList capabilities() const;

  void setTopics(const QStringList& topics);
  QStringList topics() const;

  /**
   * @brief 可选：接管 op=fs 的请求。
   *
   * 返回完整的 fs 响应 body（JSON）；为空则使用默认 stub 响应。
   * channel 为请求所在连接绑定的通道。
   */
  void setFileRequestHandler(
      std::function<QByteArray(const QByteArray& body, int channel)> handler);

  /** @brief 供测试主动推一帧（例如模拟话题帧）。 */
  bool sendFrameToFirstConnection(int version, int channel, const QByteArray& body);

private:
  struct Conn
  {
    QByteArray buffer;
    int version{0};  // 0=未判定，1=v1，2=v2
    int channel{0};  // v2: 1/2/3；v1: 0
  };

  void onNewConnection();
  void onReadyRead(QTcpSocket* socket);
  void processBuffer(QTcpSocket* socket, Conn& conn);
  void handleFrame(QTcpSocket* socket, Conn& conn, const QByteArray& body);
  bool sendFrame(QTcpSocket* socket, int version, int channel, const QByteArray& body);
  void sendStatus(QTcpSocket* socket, Conn& conn, const QString& code, bool ok,
                  const QString& message = QString());
  void closeSocket(QTcpSocket* socket);

  QTcpServer* server_{nullptr};
  QHash<QTcpSocket*, Conn> conns_;
  QStringList capabilities_;
  QStringList topics_;
  std::function<QByteArray(const QByteArray&, int)> fileHandler_;
  QString lastError_;
};

#endif  // ANT_UI_TEST_MOCK_GATEWAY_SERVER_H
