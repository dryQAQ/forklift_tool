// 协议 v2 帧编解码 + 最小 mock 网关测试。
#include <gtest/gtest.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>
#include <QThread>

#include <functional>
#include <string>
#include <vector>

#include "ant_ui/protocol/frame_codec.h"
#include "support/mock_gateway_server.h"

using ant_ui::protocol::Channel;
using ant_ui::protocol::Frame;
using ant_ui::protocol::FrameDecoder;
using ant_ui::protocol::ProtocolVersion;
using ant_ui::protocol::detectProtocolVersion;
using ant_ui::protocol::encodeFrame;
using ant_ui::protocol::encodeFrameV2;
using ant_ui::protocol::kHeaderSizeV1;
using ant_ui::protocol::kHeaderSizeV2;

namespace
{

bool waitUntil(const std::function<bool()>& predicate, int timeoutMs = 3000)
{
  QElapsedTimer timer;
  timer.start();
  while (!predicate() && timer.elapsed() < timeoutMs)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QThread::msleep(1);
  }
  return predicate();
}

std::vector<Frame> decodeAll(FrameDecoder* decoder, const std::string& bytes, bool* ok,
                             std::string* error = nullptr)
{
  std::vector<Frame> frames;
  const bool result = decoder->feed(bytes.data(), bytes.size(),
                                    [&frames](const Frame& frame) { frames.push_back(frame); },
                                    error);
  if (ok != nullptr) *ok = result;
  return frames;
}

QByteArray makePingBody(int seq)
{
  QJsonObject content;
  content.insert(QStringLiteral("seq"), seq);
  content.insert(QStringLiteral("ts_ms"), 1234567890.0);

  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/link"));
  envelope.insert(QStringLiteral("op"), QStringLiteral("ping"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/Ping"));
  envelope.insert(QStringLiteral("content"), content);
  return QJsonDocument(envelope).toJson(QJsonDocument::Compact);
}

QByteArray waitForResponseFrame(QTcpSocket* socket, ProtocolVersion version)
{
  const int header = version == ProtocolVersion::V2 ? static_cast<int>(kHeaderSizeV2)
                                                    : static_cast<int>(kHeaderSizeV1);
  QByteArray buffer;
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < 3000)
  {
    buffer += socket->readAll();
    if (buffer.size() >= header)
    {
      const auto* p = reinterpret_cast<const unsigned char*>(buffer.constData());
      const std::uint32_t length = (static_cast<std::uint32_t>(p[2]) << 24) |
                                   (static_cast<std::uint32_t>(p[3]) << 16) |
                                   (static_cast<std::uint32_t>(p[4]) << 8) |
                                   static_cast<std::uint32_t>(p[5]);
      if (buffer.size() >= header + static_cast<int>(length))
      {
        return buffer.left(header + static_cast<int>(length));
      }
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QThread::msleep(1);
  }
  return {};
}

}  // namespace

TEST(FrameCodecV2, HeaderLayoutIsSixteenBytesAndReservedIsZero)
{
  const std::string body = "{\"a\":1}";
  const std::string frame = encodeFrameV2(body, Channel::File);
  ASSERT_EQ(frame.size(), kHeaderSizeV2 + body.size());

  const auto* p = reinterpret_cast<const unsigned char*>(frame.data());
  EXPECT_EQ(p[0], 0xAA);
  EXPECT_EQ(p[1], 0x55);
  EXPECT_EQ(p[2], 0x00);
  EXPECT_EQ(p[3], 0x00);
  EXPECT_EQ(p[4], 0x00);
  EXPECT_EQ(p[5], static_cast<unsigned char>(body.size()));
  EXPECT_EQ(p[6], static_cast<unsigned char>(Channel::File));
  for (int i = 7; i < static_cast<int>(kHeaderSizeV2); ++i)
  {
    EXPECT_EQ(p[i], 0) << "offset " << i;
  }
}

TEST(FrameCodecV2, RoundTripPreservesChannelAndVersion)
{
  FrameDecoder decoder;
  decoder.setVersion(ProtocolVersion::V2);
  const std::string frame = encodeFrameV2("{\"n\":2}", Channel::Cloud);

  bool ok = false;
  const auto frames = decodeAll(&decoder, frame, &ok);
  ASSERT_TRUE(ok);
  ASSERT_EQ(frames.size(), 1u);
  EXPECT_EQ(frames.front().version, ProtocolVersion::V2);
  EXPECT_EQ(frames.front().channel, Channel::Cloud);
  EXPECT_EQ(frames.front().body, "{\"n\":2}");
  EXPECT_EQ(frames.front().frameBytes, static_cast<int>(kHeaderSizeV2 + 7));
}

TEST(FrameCodecV2, HalfPacketThenRest)
{
  FrameDecoder decoder;
  decoder.setVersion(ProtocolVersion::V2);
  const std::string frame = encodeFrameV2("{\"topic\":\"/chassis/battery\"}", Channel::Realtime);

  bool ok = true;
  auto first = decodeAll(&decoder, frame.substr(0, 5), &ok);
  EXPECT_TRUE(ok);
  EXPECT_TRUE(first.empty());

  auto second = decodeAll(&decoder, frame.substr(5), &ok);
  EXPECT_TRUE(ok);
  ASSERT_EQ(second.size(), 1u);
  EXPECT_EQ(second.front().body, "{\"topic\":\"/chassis/battery\"}");
}

TEST(FrameCodecV2, StickyPacketsYieldMultipleFrames)
{
  FrameDecoder decoder;
  decoder.setVersion(ProtocolVersion::V2);
  const std::string bytes =
      encodeFrameV2("{\"n\":1}", Channel::Realtime) +
      encodeFrameV2("{\"n\":2}", Channel::File) +
      encodeFrameV2("{\"n\":3}", Channel::Cloud);

  bool ok = false;
  const auto frames = decodeAll(&decoder, bytes, &ok);
  ASSERT_TRUE(ok);
  ASSERT_EQ(frames.size(), 3u);
  EXPECT_EQ(frames[0].channel, Channel::Realtime);
  EXPECT_EQ(frames[1].channel, Channel::File);
  EXPECT_EQ(frames[2].channel, Channel::Cloud);
}

TEST(FrameCodecV2, RejectsNonZeroReserved)
{
  std::string frame = encodeFrameV2("{}", Channel::Realtime);
  ASSERT_EQ(frame.size(), kHeaderSizeV2 + 2);
  frame[7] = 1;

  FrameDecoder decoder;
  decoder.setVersion(ProtocolVersion::V2);
  std::string error;
  bool ok = true;
  const auto frames = decodeAll(&decoder, frame, &ok, &error);
  EXPECT_FALSE(ok);
  EXPECT_TRUE(frames.empty());
  EXPECT_EQ(error, "RESERVED_NONZERO");
}

TEST(FrameCodecV2, RejectsInvalidChannel)
{
  EXPECT_TRUE(encodeFrameV2("{}", Channel::None).empty());
  EXPECT_TRUE(encodeFrameV2("{}", static_cast<Channel>(4)).empty());

  std::string frame = encodeFrameV2("{}", Channel::Realtime);
  frame[6] = 0;

  FrameDecoder decoder;
  decoder.setVersion(ProtocolVersion::V2);
  std::string error;
  bool ok = true;
  const auto frames = decodeAll(&decoder, frame, &ok, &error);
  EXPECT_FALSE(ok);
  EXPECT_TRUE(frames.empty());
  EXPECT_EQ(error, "INVALID_CHANNEL");
}

TEST(FrameCodecV2, OversizeBodyIsRejected)
{
  FrameDecoder decoder(4);
  decoder.setVersion(ProtocolVersion::V2);
  const std::string frame = encodeFrameV2(std::string(8, 'x'), Channel::File);

  std::string error;
  bool ok = true;
  const auto frames = decodeAll(&decoder, frame, &ok, &error);
  EXPECT_FALSE(ok);
  EXPECT_EQ(error, "PAYLOAD_TOO_LARGE");
  EXPECT_TRUE(frames.empty());
}

TEST(FrameCodecV2, DetectV1AndV2)
{
  const std::string v1 = encodeFrame("{}");
  const std::string v2 = encodeFrameV2("{}", Channel::Realtime);

  ProtocolVersion version = ProtocolVersion::V1;
  std::string error;
  ASSERT_TRUE(detectProtocolVersion(
      reinterpret_cast<const unsigned char*>(v1.data()), v1.size(), &version, &error));
  EXPECT_EQ(version, ProtocolVersion::V1);

  version = ProtocolVersion::V1;
  ASSERT_TRUE(detectProtocolVersion(
      reinterpret_cast<const unsigned char*>(v2.data()), v2.size(), &version, &error));
  EXPECT_EQ(version, ProtocolVersion::V2);

  std::string broken = v2;
  broken[7] = 1;
  version = ProtocolVersion::V1;
  EXPECT_FALSE(detectProtocolVersion(
      reinterpret_cast<const unsigned char*>(broken.data()), broken.size(), &version, &error));
  EXPECT_EQ(error, "RESERVED_NONZERO");
}

TEST(FrameCodecV2, V1CompatibilityStillWorks)
{
  FrameDecoder decoder;
  const std::string frame = encodeFrame("{\"v\":1}", 0x1234);
  bool ok = false;
  const auto frames = decodeAll(&decoder, frame, &ok);
  ASSERT_TRUE(ok);
  ASSERT_EQ(frames.size(), 1u);
  EXPECT_EQ(frames.front().version, ProtocolVersion::V1);
  EXPECT_EQ(frames.front().reserved, 0x1234);
  EXPECT_EQ(frames.front().channel, Channel::None);
}

TEST(MockGateway, V2PingPongUsesSameChannel)
{
  MockGatewayServer server;
  server.setCapabilities({QStringLiteral("v2-multichannel")});
  ASSERT_TRUE(server.listen(0)) << server.lastError().toStdString();
  ASSERT_GT(server.port(), 0);

  QTcpSocket socket;
  socket.connectToHost(QHostAddress::LocalHost, server.port());
  ASSERT_TRUE(waitUntil([&socket]() {
    return socket.state() == QAbstractSocket::ConnectedState;
  })) << socket.errorString().toStdString();

  const QByteArray body = makePingBody(7);
  const std::string frame =
      encodeFrameV2(std::string(body.constData(), static_cast<std::size_t>(body.size())),
                    Channel::Realtime);
  ASSERT_EQ(socket.write(frame.data(), static_cast<qint64>(frame.size())),
            static_cast<qint64>(frame.size()));
  socket.flush();

  const QByteArray response = waitForResponseFrame(&socket, ProtocolVersion::V2);
  ASSERT_FALSE(response.isEmpty());

  FrameDecoder decoder;
  decoder.setVersion(ProtocolVersion::V2);
  bool ok = false;
  const auto frames = decodeAll(
      &decoder, std::string(response.constData(), static_cast<std::size_t>(response.size())), &ok);
  ASSERT_TRUE(ok);
  ASSERT_EQ(frames.size(), 1u);
  EXPECT_EQ(frames.front().channel, Channel::Realtime);

  const QJsonDocument document = QJsonDocument::fromJson(
      QByteArray::fromStdString(frames.front().body));
  ASSERT_TRUE(document.isObject());
  const QJsonObject envelope = document.object();
  EXPECT_EQ(envelope.value(QStringLiteral("op")).toString(), QStringLiteral("pong"));
  const QJsonObject content = envelope.value(QStringLiteral("content")).toObject();
  EXPECT_EQ(content.value(QStringLiteral("seq")).toInt(), 7);
  const QJsonArray capabilities = content.value(QStringLiteral("capabilities")).toArray();
  ASSERT_EQ(capabilities.size(), 1);
  EXPECT_EQ(capabilities.at(0).toString(), QStringLiteral("v2-multichannel"));

  socket.disconnectFromHost();
  ASSERT_TRUE(waitUntil([&server]() { return server.connectionCount() == 0; }));
  QCoreApplication::processEvents();
}

TEST(MockGateway, ThreeChannelsCanConnectInParallel)
{
  MockGatewayServer server;
  server.setCapabilities({QStringLiteral("v2-multichannel")});
  ASSERT_TRUE(server.listen(0)) << server.lastError().toStdString();

  const Channel channels[] = {Channel::Realtime, Channel::File, Channel::Cloud};
  std::vector<QTcpSocket*> sockets;
  for (int i = 0; i < 3; ++i)
  {
    auto* socket = new QTcpSocket();
    socket->connectToHost(QHostAddress::LocalHost, server.port());
    sockets.push_back(socket);
  }

  ASSERT_TRUE(waitUntil([&server]() { return server.connectionCount() == 3; }));
  ASSERT_TRUE(waitUntil([&sockets]() {
    for (QTcpSocket* socket : sockets)
    {
      if (socket->state() != QAbstractSocket::ConnectedState) return false;
    }
    return true;
  }));
  for (int i = 0; i < 3; ++i)
  {
    const QByteArray body = makePingBody(10 + i);
    const std::string frame =
        encodeFrameV2(std::string(body.constData(), static_cast<std::size_t>(body.size())),
                      channels[i]);
    ASSERT_EQ(sockets[i]->write(frame.data(), static_cast<qint64>(frame.size())),
              static_cast<qint64>(frame.size()));
    sockets[i]->flush();
  }

  for (int i = 0; i < 3; ++i)
  {
    ASSERT_TRUE(waitUntil([&sockets, i]() { return sockets[i]->bytesAvailable() > 0; }));
    const QByteArray response = waitForResponseFrame(sockets[i], ProtocolVersion::V2);
    ASSERT_FALSE(response.isEmpty());

    FrameDecoder decoder;
    decoder.setVersion(ProtocolVersion::V2);
    bool ok = false;
    const auto frames = decodeAll(
        &decoder, std::string(response.constData(), static_cast<std::size_t>(response.size())),
        &ok);
    ASSERT_TRUE(ok);
    ASSERT_EQ(frames.size(), 1u);
    EXPECT_EQ(frames.front().channel, channels[i]);
  }

  for (QTcpSocket* socket : sockets)
  {
    socket->disconnectFromHost();
    delete socket;
  }
}

TEST(FrameCodecV2, CloudCallbackSkipsHistoryAndLeavesOtherFramesIntact)
{
  const std::string cloud = "ANTROS1\n/forklift_perception/debug/points_fused" +
                            std::string(1, '\0') + std::string(65536, 'x');
  const auto frame = encodeFrameV2(cloud, Channel::Cloud);
  const auto status = encodeFrameV2("status", Channel::Cloud);
  const auto data = frame + status + frame;
  FrameDecoder decoder;
  decoder.setVersion(ProtocolVersion::V2);
  int clouds = 0, ordinary = 0;
  const auto receive = [&](const Frame& item) {
    ++ordinary;
    EXPECT_EQ(item.raw, status);
    EXPECT_EQ(item.body, "status");
  };
  const auto receiveCloud = [&](const char* ptr, std::size_t size) {
    ++clouds;
    EXPECT_EQ(std::string(ptr, size), cloud);
  };
  std::string error;
  ASSERT_TRUE(decoder.feed(data.data(), 21, receive, &error, receiveCloud));
  EXPECT_EQ(clouds, 0);
  ASSERT_TRUE(decoder.feed(data.data() + 21, data.size() - 21, receive, &error, receiveCloud));
  EXPECT_EQ(clouds, 2);
  EXPECT_EQ(ordinary, 1);
  EXPECT_EQ(decoder.bufferedBytes(), 0u);
}

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
