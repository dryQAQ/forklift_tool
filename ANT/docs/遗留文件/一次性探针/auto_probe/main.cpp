/**
 * @file main.cpp
 * @brief 回归：auto 探测升级 v2 后三条连接都可用（不误触发回退）。
 */
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QThread>

#include <cstdio>
#include <functional>

#include "ant_ui/protocol/vehicle_client.h"
#include "support/mock_gateway_server.h"

using namespace ant_ui::protocol;

namespace
{

bool waitUntil(const std::function<bool()>& predicate, int timeoutMs = 5000)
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

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);

  MockGatewayServer server;
  server.setCapabilities({QStringLiteral("v2-multichannel")});
  if (!server.listen(0))
  {
    return 1;
  }

  VehicleClient client;
  QString error;
  if (!client.connectTo(QStringLiteral("127.0.0.1"), server.port(), &error))
  {
    return 2;
  }
  if (!waitUntil([&]() { return client.connected(); }))
  {
    return 3;
  }
  client.enableV2FromProbe();
  if (!waitUntil([&]() {
        return client.protocolV2() && client.channelConnected(Channel::File) &&
               client.channelConnected(Channel::Cloud);
      }))
  {
    return 4;
  }
  std::printf("AUTO_PROBE_SELFTEST_PASS\n");
  client.disconnectFromPeer();
  return 0;
}
