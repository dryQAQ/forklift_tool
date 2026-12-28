/**
 * @file link_integration_test.cpp
 * @brief A3/A5：与真实网关的端到端集成测试
 *
 * 默认**跳过**：只有检测到 `ANT_UI_GATEWAY_HOST:PORT` 可连接时才执行，
 * 避免在没有 ROS 环境的机器上把 CI 弄红。
 *
 * 运行方式：
 *   rosrun forklift_nav_deploy forklift_bus_gateway &
 *   ANT_UI_GATEWAY=127.0.0.1:9100 ./ant_ui_link_integration_test
 */
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>

#include <string>

#include "ant_ui/protocol/frame_codec.h"
#include "ant_ui/protocol/vehicle_client.h"

namespace
{

struct Endpoint
{
  QString host;
  quint16 port{9100};
  bool valid{false};
};

Endpoint endpointFromEnv()
{
  Endpoint endpoint;
  const QString raw = qEnvironmentVariable("ANT_UI_GATEWAY");
  if (raw.isEmpty())
  {
    return endpoint;
  }
  const QStringList parts = raw.split(QLatin1Char(':'));
  if (parts.size() != 2)
  {
    return endpoint;
  }
  endpoint.host = parts.at(0);
  bool ok = false;
  const int port = parts.at(1).toInt(&ok);
  if (!ok || port <= 0 || port > 65535)
  {
    return endpoint;
  }
  endpoint.port = static_cast<quint16>(port);
  endpoint.valid = true;
  return endpoint;
}

/** @brief 用阻塞 socket 探一次端口，决定是否跳过。 */
bool portOpen(const Endpoint& endpoint)
{
  QTcpSocket socket;
  socket.connectToHost(endpoint.host, endpoint.port);
  return socket.waitForConnected(500);
}

QByteArray controlFrame(const QString& op, const QString& msgType, const QJsonObject& content)
{
  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/link"));
  envelope.insert(QStringLiteral("op"), op);
  envelope.insert(QStringLiteral("msg_type"), msgType);
  envelope.insert(QStringLiteral("content"), content);
  return QJsonDocument(envelope).toJson(QJsonDocument::Compact);
}

}  // namespace

TEST(LinkIntegration, HeartbeatAndControlFrames)
{
  const Endpoint endpoint = endpointFromEnv();
  if (!endpoint.valid)
  {
    GTEST_SKIP() << "未设置 ANT_UI_GATEWAY=host:port";
  }
  if (!portOpen(endpoint))
  {
    GTEST_SKIP() << "网关不可达：" << endpoint.host.toStdString() << ":" << endpoint.port;
  }

  ant_ui::protocol::VehicleClient client;
  QString error;
  ASSERT_TRUE(client.connectTo(endpoint.host, endpoint.port, &error)) << error.toStdString();

  QElapsedTimer timer;
  timer.start();
  while (!client.connected() && timer.elapsed() < 3000)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
  }
  ASSERT_TRUE(client.connected()) << "3 s 内未连上";

  // 收集收到的帧
  QVector<QJsonObject> received;
  QObject::connect(&client, &ant_ui::protocol::VehicleClient::frameReceived,
                   [&received](const QByteArray& body, quint16, int) {
                     const QJsonDocument document = QJsonDocument::fromJson(body);
                     if (document.isObject())
                     {
                       received.append(document.object());
                     }
                   });

  const qint64 sentAt = QDateTime::currentMSecsSinceEpoch();
  QJsonObject pingContent;
  pingContent.insert(QStringLiteral("seq"), 1);
  pingContent.insert(QStringLiteral("ts_ms"), static_cast<double>(sentAt));
  ASSERT_TRUE(client.sendFrame(controlFrame(QStringLiteral("ping"), QStringLiteral("ant_ui/Ping"),
                                            pingContent),
                              0, &error))
      << error.toStdString();

  timer.restart();
  bool gotPong = false;
  while (timer.elapsed() < 3000 && !gotPong)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    for (const auto& object : received)
    {
      if (object.value(QStringLiteral("op")).toString() == QStringLiteral("pong"))
      {
        gotPong = true;
        const QJsonObject content = object.value(QStringLiteral("content")).toObject();
        EXPECT_EQ(content.value(QStringLiteral("seq")).toInt(), 1);
        EXPECT_GT(content.value(QStringLiteral("uptime_ms")).toDouble(), 0.0);
        EXPECT_TRUE(content.contains(QStringLiteral("topics")));
      }
    }
  }
  EXPECT_TRUE(gotPong) << "3 s 内未收到 pong";

  // 下行发布：未声明话题必须被拒绝（返回 status，不是静默丢弃）
  received.clear();
  QJsonObject publishContent;
  publishContent.insert(QStringLiteral("data"), QStringLiteral("integration-test"));
  QJsonObject publishEnvelope;
  publishEnvelope.insert(QStringLiteral("topic"), QStringLiteral("/definitely-not-declared"));
  publishEnvelope.insert(QStringLiteral("op"), QStringLiteral("publish"));
  publishEnvelope.insert(QStringLiteral("msg_type"), QStringLiteral("std_msgs/String"));
  publishEnvelope.insert(QStringLiteral("content"), publishContent);

  ASSERT_TRUE(client.sendFrame(QJsonDocument(publishEnvelope).toJson(QJsonDocument::Compact), 0,
                               &error))
      << error.toStdString();

  timer.restart();
  bool gotReject = false;
  while (timer.elapsed() < 3000 && !gotReject)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    for (const auto& object : received)
    {
      if (object.value(QStringLiteral("op")).toString() == QStringLiteral("status"))
      {
        gotReject = true;
        const QJsonObject content = object.value(QStringLiteral("content")).toObject();
        EXPECT_FALSE(content.value(QStringLiteral("ok")).toBool(true));
        EXPECT_EQ(content.value(QStringLiteral("state")).toString(),
                  QStringLiteral("publish-rejected"));
      }
    }
  }
  EXPECT_TRUE(gotReject) << "未收到拒绝说明（不能静默丢弃）";

  client.disconnectFromPeer();
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}
