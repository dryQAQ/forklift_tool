/**
 * @file main.cpp
 * @brief 复现/验证：v2 客户端遇到 v1-only 网关时"连上就断"的循环。
 *
 * 默认模式模拟现场车体网关：accept 后立刻用 v1 帧头（byte6=0）推一帧话题数据。
 * 修复前：客户端反复 连接→解析错误→断开→重连，protocolV2 永远为 true；
 * 修复后：识别到 v1 帧后回退成 v1 单连接，连接保持。
 *
 * 加 --v2 参数则模拟真正的 v2 网关（16 字节头、channel=1），用来确认
 * 正常 v2 链路不会被误判回退。
 * 加 --drop 参数则模拟"accept 后立刻关闭"的坏网关，用来确认主连接连续
 * 断链 3 次后仍能回退 v1（失败计数不能被"连上"清零）。
 */
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <cstdio>

#include "ant_ui/protocol/vehicle_client.h"

namespace
{

QByteArray v1Frame(const QByteArray& body, quint16 reserved = 0)
{
  QByteArray out;
  out.append(char(0xAA));
  out.append(char(0x55));
  const quint32 length = static_cast<quint32>(body.size());
  out.append(char((length >> 24) & 0xFF));
  out.append(char((length >> 16) & 0xFF));
  out.append(char((length >> 8) & 0xFF));
  out.append(char(length & 0xFF));
  out.append(char((reserved >> 8) & 0xFF));
  out.append(char(reserved & 0xFF));
  out.append(body);
  return out;
}

QByteArray v2Frame(const QByteArray& body, quint8 channel = 1)
{
  QByteArray out;
  out.append(char(0xAA));
  out.append(char(0x55));
  const quint32 length = static_cast<quint32>(body.size());
  out.append(char((length >> 24) & 0xFF));
  out.append(char((length >> 16) & 0xFF));
  out.append(char((length >> 8) & 0xFF));
  out.append(char(length & 0xFF));
  out.append(char(channel));
  out.append(QByteArray(9, '\0'));
  out.append(body);
  return out;
}

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);
  const bool simulateV2 = app.arguments().contains(QStringLiteral("--v2"));
  const bool closeImmediately = app.arguments().contains(QStringLiteral("--drop"));
  const bool refusedGateway = app.arguments().contains(QStringLiteral("--refused"));
  const int realIndex = app.arguments().indexOf(QStringLiteral("--real"));
  const bool useRealGateway = realIndex >= 0 && realIndex + 1 < app.arguments().size();
  const bool forceV2 = app.arguments().contains(QStringLiteral("--force-v2"));

  QString realHost;
  quint16 realPort = 9100;
  if (useRealGateway)
  {
    const QString endpoint = app.arguments().at(realIndex + 1);
    const QStringList parts = endpoint.split(QLatin1Char(':'));
    realHost = parts.value(0);
    if (parts.size() > 1)
    {
      realPort = static_cast<quint16>(parts.at(1).toUShort());
    }
  }

  QTcpServer server;
  quint16 refusedPort = 0;
  if (!useRealGateway && !refusedGateway && !server.listen(QHostAddress::LocalHost, 0))
  {
    std::fprintf(stderr, "probe: 无法监听本地端口\n");
    return 2;
  }
  if (refusedGateway)
  {
    // 拿一个刚释放的端口来模拟"网关没起来/拒绝连接"。
    QTcpServer probe;
    probe.listen(QHostAddress::LocalHost, 0);
    refusedPort = probe.serverPort();
    probe.close();
  }

  int accepted = 0;
  const QByteArray payload =
      QByteArrayLiteral("{\"topic\":\"/current_pose\",\"op\":\"publish\","
                        "\"msg_type\":\"geometry_msgs/PoseStamped\",\"content\":{}}");

  QObject::connect(&server, &QTcpServer::newConnection, &app, [&]() {
    while (QTcpSocket* socket = server.nextPendingConnection())
    {
      ++accepted;
      if (closeImmediately)
      {
        // 模拟坏网关：accept 后立刻断开，一帧都不发。
        socket->abort();
        socket->deleteLater();
        continue;
      }
      // 模拟网关 accept 即推送：v1 网关用 8 字节头，v2 网关用 16 字节头。
      socket->write(simulateV2 ? v2Frame(payload) : v1Frame(payload));
      socket->flush();
      QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    }
  });

  ant_ui::protocol::VehicleClient client;
  // 本地模拟始终强制 v2（最坏情况）；--real 默认按 v1 直连（等价 auto 探测前），
  // 加 --force-v2 才强制三连接。
  client.setProtocolV2(useRealGateway ? forceV2 : true);
  client.setV2FallbackPolicy(true, 3);

  int connectedSignals = 0;
  int disconnectedSignals = 0;
  int protocolErrors = 0;
  int downgrades = 0;
  quint64 frames = 0;
  QElapsedTimer clock;
  clock.start();

  QObject::connect(&client, &ant_ui::protocol::VehicleClient::frameReceived, &app,
                   [&](const QByteArray&, quint16, int) { ++frames; });
  QObject::connect(&client, &ant_ui::protocol::VehicleClient::connectedToPeer, &app,
                   [&](const QString& host, quint16 port) {
                     ++connectedSignals;
                     std::printf("[%6lld ms] connectedToPeer %s:%u (v2=%d)\n",
                                 static_cast<long long>(clock.elapsed()),
                                 qPrintable(host), unsigned(port), int(client.protocolV2()));
                   });
  QObject::connect(&client, &ant_ui::protocol::VehicleClient::disconnectedFromPeer, &app, [&]() {
    ++disconnectedSignals;
    std::printf("[%6lld ms] disconnectedFromPeer (v2=%d closeError=%d)\n",
                static_cast<long long>(clock.elapsed()), int(client.protocolV2()),
                client.lastCloseError());
  });
  QObject::connect(&client, &ant_ui::protocol::VehicleClient::protocolError, &app,
                   [&](const QString& text) {
                     ++protocolErrors;
                     std::printf("[%6lld ms] protocolError: %s\n",
                                 static_cast<long long>(clock.elapsed()),
                                 qPrintable(text));
                   });
  QObject::connect(&client, &ant_ui::protocol::VehicleClient::protocolDowngraded, &app,
                   [&](const QString& reason) {
                     ++downgrades;
                     std::printf("[%6lld ms] protocolDowngraded: %s\n",
                                 static_cast<long long>(clock.elapsed()),
                                 qPrintable(reason));
                   });

  if (useRealGateway)
  {
    client.startAutoReconnect(realHost, realPort);
  }
  else if (refusedGateway)
  {
    client.startAutoReconnect(QStringLiteral("127.0.0.1"), refusedPort);
  }
  else
  {
    client.startAutoReconnect(QStringLiteral("127.0.0.1"), server.serverPort());
  }

  int exitCode = 1;
  QTimer::singleShot(9000, &app, [&]() {
    const bool v2 = client.protocolV2();
    const bool connected = client.connected();
    bool pass = false;
    if (useRealGateway)
    {
      // 真机：9 s 内必须稳定在线且真的收到帧；强制 v2 时允许一次自动回退。
      pass = connected && frames > 0 && disconnectedSignals <= 1 &&
             (forceV2 ? (downgrades == 1 && !v2) : (downgrades == 0 && !v2));
    }
    else if (refusedGateway)
    {
      // 网关离线/拒绝连接不属于 v2 失败：必须保持 v2 继续重试，绝不降级。
      pass = v2 && downgrades == 0 && connectedSignals == 0 && protocolErrors == 0;
    }
    else if (closeImmediately)
    {
      // v2 主连接连续断 3 次 → 回退 v1；之后 v1 也连不上属坏网关，不要求 connected。
      pass = !v2 && downgrades == 1;
    }
    else if (simulateV2)
    {
      pass = v2 && connected && downgrades == 0 && connectedSignals == 1;
    }
    else
    {
      // 首轮 v2 会建 3 条连接，回退后 1 条 v1：accept 次数略多于 1 属正常。
      pass = !v2 && connected && downgrades == 1 && accepted <= 6 && protocolErrors >= 1;
    }

    if (useRealGateway)
    {
      std::printf("\n===== 9 s 汇总（真机 %s:%u）=====\n", qPrintable(realHost),
                  unsigned(realPort));
    }
    else
    {
      std::printf("\n===== 9 s 汇总（%s 网关）=====\n",
                  refusedGateway
                      ? "端口无人监听"
                      : (closeImmediately ? "accept 后立刻关闭" : (simulateV2 ? "v2" : "v1")));
    }
    std::printf("网关 accept 次数：%d\n", accepted);
    std::printf("客户端 connectedToPeer：%d\n", connectedSignals);
    std::printf("客户端 disconnectedFromPeer：%d\n", disconnectedSignals);
    std::printf("协议错误：%d，回退次数：%d\n", protocolErrors, downgrades);
    std::printf("收到合法帧：%llu\n", static_cast<unsigned long long>(frames));
    std::printf("最终 protocolV2=%d connected=%d\n", int(v2), int(connected));
    std::printf("结论：%s\n", pass ? "PASS" : "FAIL");
    exitCode = pass ? 0 : 1;
    app.quit();
  });

  app.exec();
  client.disconnectFromPeer();
  return exitCode;
}
