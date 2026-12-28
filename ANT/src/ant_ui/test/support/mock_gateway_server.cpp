#include "support/mock_gateway_server.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QTcpServer>
#include <QTcpSocket>

#include <cstring>

#include "ant_ui/protocol/frame_codec.h"

using ant_ui::protocol::Channel;
using ant_ui::protocol::encodeFrame;
using ant_ui::protocol::encodeFrameV2;
using ant_ui::protocol::isValidChannel;
using ant_ui::protocol::kHeaderSizeV1;
using ant_ui::protocol::kHeaderSizeV2;

namespace
{

constexpr qint64 kMaxBodyBytes = 4 * 1024 * 1024;

std::uint32_t readBigEndian32(const char* p)
{
  const auto* b = reinterpret_cast<const unsigned char*>(p);
  return (static_cast<std::uint32_t>(b[0]) << 24) |
         (static_cast<std::uint32_t>(b[1]) << 16) |
         (static_cast<std::uint32_t>(b[2]) << 8) |
         static_cast<std::uint32_t>(b[3]);
}

QJsonObject envelope(const QString& topic, const QString& op, const QString& msgType,
                     const QJsonObject& content)
{
  QJsonObject object;
  object.insert(QStringLiteral("topic"), topic);
  object.insert(QStringLiteral("op"), op);
  object.insert(QStringLiteral("msg_type"), msgType);
  object.insert(QStringLiteral("content"), content);
  return object;
}

QByteArray compact(const QJsonObject& object)
{
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

}  // namespace

MockGatewayServer::MockGatewayServer(QObject* parent) : QObject(parent)
{
  server_ = new QTcpServer(this);
  connect(server_, &QTcpServer::newConnection, this, &MockGatewayServer::onNewConnection);
}

MockGatewayServer::~MockGatewayServer()
{
  stop();
}

bool MockGatewayServer::listen(quint16 port)
{
  lastError_.clear();
  if (!server_->listen(QHostAddress::LocalHost, port))
  {
    lastError_ = server_->errorString();
    return false;
  }
  return true;
}

quint16 MockGatewayServer::port() const
{
  return server_->isListening() ? server_->serverPort() : 0;
}

void MockGatewayServer::stop()
{
  const auto sockets = conns_.keys();
  for (QTcpSocket* socket : sockets)
  {
    closeSocket(socket);
  }
  conns_.clear();
  if (server_ != nullptr)
  {
    server_->close();
  }
}

int MockGatewayServer::connectionCount() const
{
  return conns_.size();
}

QString MockGatewayServer::lastError() const
{
  return lastError_;
}

void MockGatewayServer::setCapabilities(const QStringList& capabilities)
{
  capabilities_ = capabilities;
}

QStringList MockGatewayServer::capabilities() const
{
  return capabilities_;
}

void MockGatewayServer::setTopics(const QStringList& topics)
{
  topics_ = topics;
}

QStringList MockGatewayServer::topics() const
{
  return topics_;
}

void MockGatewayServer::setFileRequestHandler(
    std::function<QByteArray(const QByteArray&, int)> handler)
{
  fileHandler_ = std::move(handler);
}

void MockGatewayServer::onNewConnection()
{
  while (server_->hasPendingConnections())
  {
    QTcpSocket* socket = server_->nextPendingConnection();
    if (socket == nullptr)
    {
      continue;
    }
    conns_.insert(socket, Conn{});
    connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { onReadyRead(socket); });
    connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
      conns_.remove(socket);
      socket->deleteLater();
    });
  }
}

void MockGatewayServer::onReadyRead(QTcpSocket* socket)
{
  const auto it = conns_.find(socket);
  if (it == conns_.end())
  {
    return;
  }
  it->buffer.append(socket->readAll());
  processBuffer(socket, *it);
}

void MockGatewayServer::processBuffer(QTcpSocket* socket, Conn& conn)
{
  while (true)
  {
    if (conn.version == 0)
    {
      if (conn.buffer.size() < static_cast<int>(kHeaderSizeV1))
      {
        return;
      }
      const auto* p = reinterpret_cast<const unsigned char*>(conn.buffer.constData());
      if (p[0] != 0xAA || p[1] != 0x55)
      {
        lastError_ = QStringLiteral("bad magic");
        closeSocket(socket);
        return;
      }
      const int channel = p[6];
      if (channel == 0)
      {
        conn.version = 1;
        conn.channel = 0;
      }
      else if (channel >= 1 && channel <= 3)
      {
        if (conn.buffer.size() < static_cast<int>(kHeaderSizeV2))
        {
          return;
        }
        for (int i = 7; i < static_cast<int>(kHeaderSizeV2); ++i)
        {
          if (p[i] != 0)
          {
            lastError_ = QStringLiteral("v2 reserved non-zero");
            closeSocket(socket);
            return;
          }
        }
        conn.version = 2;
        conn.channel = channel;
      }
      else
      {
        lastError_ = QStringLiteral("invalid channel");
        closeSocket(socket);
        return;
      }
    }

    const int header = conn.version == 2 ? static_cast<int>(kHeaderSizeV2)
                                        : static_cast<int>(kHeaderSizeV1);
    if (conn.buffer.size() < header)
    {
      return;
    }
    const std::uint32_t length = readBigEndian32(conn.buffer.constData() + 2);
    if (length > static_cast<std::uint32_t>(kMaxBodyBytes))
    {
      lastError_ = QStringLiteral("payload too large");
      closeSocket(socket);
      return;
    }
    const int frameBytes = header + static_cast<int>(length);
    if (conn.buffer.size() < frameBytes)
    {
      return;
    }

    const QByteArray body = conn.buffer.mid(header, static_cast<int>(length));
    conn.buffer.remove(0, frameBytes);
    handleFrame(socket, conn, body);

    if (!conns_.contains(socket))
    {
      return;
    }
  }
}

void MockGatewayServer::handleFrame(QTcpSocket* socket, Conn& conn, const QByteArray& body)
{
  QJsonParseError parseError{};
  const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    sendStatus(socket, conn, QStringLiteral("bad-json"), false, parseError.errorString());
    return;
  }

  const QJsonObject object = document.object();
  const QString op = object.value(QStringLiteral("op")).toString();
  const QJsonObject content = object.value(QStringLiteral("content")).toObject();

  if (op == QStringLiteral("ping"))
  {
    QJsonObject pong;
    pong.insert(QStringLiteral("seq"), content.value(QStringLiteral("seq")));
    pong.insert(QStringLiteral("ts_ms"), content.value(QStringLiteral("ts_ms")));
    pong.insert(QStringLiteral("rx_frames"), 0);
    pong.insert(QStringLiteral("dropped"), 0);
    pong.insert(QStringLiteral("uptime_ms"), 1);

    QJsonArray caps;
    for (const QString& capability : capabilities_)
    {
      caps.append(capability);
    }
    pong.insert(QStringLiteral("capabilities"), caps);

    QJsonArray topics;
    for (const QString& topic : topics_)
    {
      QJsonObject item;
      item.insert(QStringLiteral("topic"), topic);
      item.insert(QStringLiteral("rate_hz"), 0);
      topics.append(item);
    }
    pong.insert(QStringLiteral("topics"), topics);

    sendFrame(socket, conn.version, conn.channel,
              compact(envelope(QStringLiteral("/ant_ui/link"), QStringLiteral("pong"),
                               QStringLiteral("ant_ui/Pong"), pong)));
    return;
  }

  if (op == QStringLiteral("subscribe"))
  {
    sendStatus(socket, conn, QStringLiteral("subscribe-all"), true);
    return;
  }

  if (op == QStringLiteral("fs"))
  {
    if (fileHandler_)
    {
      const QByteArray response = fileHandler_(body, conn.channel);
      if (!response.isEmpty())
      {
        sendFrame(socket, conn.version, conn.channel, response);
        return;
      }
    }

    QJsonObject response;
    response.insert(QStringLiteral("request_id"), content.value(QStringLiteral("request_id")));
    response.insert(QStringLiteral("ok"), true);
    response.insert(QStringLiteral("action"), content.value(QStringLiteral("action")));
    response.insert(QStringLiteral("total"), 0);
    response.insert(QStringLiteral("data"), QString());
    response.insert(QStringLiteral("entries"), QJsonArray());
    sendFrame(socket, conn.version, conn.channel,
              compact(envelope(QStringLiteral("/ant_ui/fs"), QStringLiteral("fs"),
                               QStringLiteral("ant_ui/FsResponse"), response)));
    return;
  }

  if (op == QStringLiteral("publish"))
  {
    sendStatus(socket, conn, QStringLiteral("published"), true);
    return;
  }

  sendStatus(socket, conn, QStringLiteral("unknown-op"), false, op);
}

bool MockGatewayServer::sendFrame(QTcpSocket* socket, int version, int channel,
                                  const QByteArray& body)
{
  if (socket == nullptr || socket->state() != QAbstractSocket::ConnectedState)
  {
    return false;
  }

  std::string frame;
  if (version == 2)
  {
    const auto parsedChannel = static_cast<Channel>(channel);
    if (!isValidChannel(parsedChannel))
    {
      return false;
    }
    frame = encodeFrameV2(std::string(body.constData(), static_cast<std::size_t>(body.size())),
                          parsedChannel);
  }
  else
  {
    frame = encodeFrame(std::string(body.constData(), static_cast<std::size_t>(body.size())));
  }

  if (frame.empty())
  {
    return false;
  }
  const qint64 written = socket->write(frame.data(), static_cast<qint64>(frame.size()));
  return written == static_cast<qint64>(frame.size());
}

bool MockGatewayServer::sendFrameToFirstConnection(int version, int channel,
                                                   const QByteArray& body)
{
  if (conns_.isEmpty())
  {
    return false;
  }
  const auto it = conns_.constBegin();
  QTcpSocket* socket = it.key();
  const Conn& conn = it.value();
  const int effectiveVersion = version > 0 ? version : (conn.version > 0 ? conn.version : 1);
  const int effectiveChannel = channel > 0 ? channel : conn.channel;
  return sendFrame(socket, effectiveVersion, effectiveChannel, body);
}

void MockGatewayServer::sendStatus(QTcpSocket* socket, Conn& conn, const QString& code,
                                   bool ok, const QString& message)
{
  QJsonObject content;
  content.insert(QStringLiteral("state"), code);
  content.insert(QStringLiteral("ok"), ok);
  if (!message.isEmpty())
  {
    content.insert(QStringLiteral("error"), message);
  }
  sendFrame(socket, conn.version, conn.channel,
            compact(envelope(QStringLiteral("/ant_ui/link"), QStringLiteral("status"),
                             QStringLiteral("ant_ui/Status"), content)));
}

void MockGatewayServer::closeSocket(QTcpSocket* socket)
{
  if (socket == nullptr)
  {
    return;
  }
  conns_.remove(socket);
  socket->disconnectFromHost();
  socket->deleteLater();
}
