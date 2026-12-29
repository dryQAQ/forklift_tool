#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <QTimer>

#include <memory>

#include "ant_ui/protocol/frame_queue.h"
#include "ant_ui/protocol/vehicle_client.h"
#include "ant_ui/protocol/vehicle_log_receiver.h"

using namespace ant_ui::protocol;

namespace {

QByteArray request(const QString& op, const QJsonObject& content)
{
  return QJsonDocument(QJsonObject{{QStringLiteral("op"), op}, {QStringLiteral("content"), content}})
      .toJson(QJsonDocument::Compact);
}

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);
  QTextStream output(stdout);
  QTextStream errors(stderr);
  output.setCodec("UTF-8");
  errors.setCodec("UTF-8");
  const auto args = app.arguments();
  const int port = args.value(2).toInt();
  const QString mode = args.value(5, QStringLiteral("download"));
  if (args.size() < 5 || port <= 0 || port > 65535 ||
      (mode != QLatin1String("download") && mode != QLatin1String("cancel") &&
       mode != QLatin1String("disconnect") && mode != QLatin1String("reject")))
  {
    errors << "vehicle_log_receive_smoke host port remote-path local-directory [download|cancel|disconnect|reject]\n";
    return 2;
  }
  VehicleClient client;
  client.setProtocolV2(true);
  const auto queue = std::make_shared<FrameQueue>();
  client.setInboundQueue(queue);
  VehicleLogReceiver receiver(&client);
  QElapsedTimer elapsed;
  QElapsedTimer clock;
  clock.start();
  qint64 maximumPing = 0;
  qint64 maximumFs = 0;
  qint64 saved = 0;
  int totalPongs = 0;
  int totalFs = 0;
  bool started = false;
  bool stopping = false;
  QTimer probe;
  QTimer drain;
  QTimer timeout;
  auto fail = [&](const QString& reason) {
    errors << reason << '\n';
    app.exit(1);
  };
  QObject::connect(&drain, &QTimer::timeout, &app, [&] {
    InboundFrame frame;
    while (queue->pop(&frame))
    {
      if (frame.body.startsWith("VLG1"))
      {
        fail(QStringLiteral("vehicle log data reached the ordinary frame queue"));
        return;
      }
      const auto envelope = QJsonDocument::fromJson(frame.body).object();
      const auto op = envelope.value(QStringLiteral("op")).toString();
      const auto content = envelope.value(QStringLiteral("content")).toObject();
      if (op == QLatin1String("pong"))
      {
        ++totalPongs;
        maximumPing = qMax(maximumPing, clock.elapsed() - content.value(QStringLiteral("ts_ms")).toVariant().toLongLong());
      }
      if (op == QLatin1String("fs") && content.value(QStringLiteral("ok")).toBool())
      {
        ++totalFs;
        maximumFs = qMax(maximumFs, clock.elapsed() - content.value(QStringLiteral("request_id")).toVariant().toLongLong());
      }
    }
  });
  drain.start(5);

  QObject::connect(&probe, &QTimer::timeout, &app, [&] {
    const double now = clock.elapsed();
    QString error;
    client.sendFrameOnChannel(request(QStringLiteral("ping"), {{QStringLiteral("ts_ms"), now}}),
                              Channel::Realtime, &error);
    client.sendFrameOnChannel(request(QStringLiteral("fs"), {{QStringLiteral("request_id"), now},
        {QStringLiteral("action"), QStringLiteral("list")}, {QStringLiteral("path"), QString()}}),
        Channel::File, &error);
  });
  QObject::connect(&client, &VehicleClient::channelConnectedChanged, &app, [&](int, bool) {
    const quint64 connection = client.vehicleLogConnection();
    if (!connection || started) return;
    started = true;
    probe.start(100);
    receiver.list(connection, {}, [&, connection](bool ok, const QList<ant_ui::view::FileEntry>& entries,
                                                   const QString& error) {
      if (!ok)
      {
        fail(error);
        return;
      }
      output << "Root entries: " << entries.size() << '\n';
      output.flush();
      elapsed.start();
      receiver.start(connection, args.at(3), args.at(4));
    });
  });
  QObject::connect(&receiver, &VehicleLogReceiver::progress, &app,
                   [&](qint64 completed, qint64, double) {
    saved = completed;
    if (completed > 0 && !stopping)
    {
      if (mode == QLatin1String("cancel"))
      {
        stopping = true;
        receiver.cancel();
      }
      else if (mode == QLatin1String("disconnect"))
      {
        stopping = true;
        client.disconnectFromPeer();
      }
    }
  });
  QObject::connect(&receiver, &VehicleLogReceiver::finished, &app,
                   [&](const QString& path, const QString& error) {
    const auto pending = QDir(args.at(4)).entryList({QStringLiteral(".ant-vehicle-logs-*")},
                                                    QDir::Dirs | QDir::Hidden);
    if (!pending.isEmpty())
    {
      fail(QStringLiteral("temporary log payload survived the transfer"));
      return;
    }
    output << QStringLiteral("ms=%1 bytes=%2 pongs=%3 max_ping_ms=%4 fs_replies=%5 max_fs_ms=%6 path=%7 error=%8")
        .arg(elapsed.elapsed()).arg(saved).arg(totalPongs).arg(maximumPing)
        .arg(totalFs).arg(maximumFs).arg(path, error) << '\n';
    const bool probesPassed = elapsed.elapsed() < 1000 ||
                              (totalPongs > 0 && totalFs > 0 && queue->droppedFrames() == 0);
    const bool success = mode == QLatin1String("download")
        ? error.isEmpty() && !path.isEmpty() && QFileInfo::exists(path) && probesPassed
        : path.isEmpty() && (mode == QLatin1String("cancel") ? stopping && error.isEmpty()
                                                           : !error.isEmpty());
    app.exit(success ? 0 : 1);
  });
  QObject::connect(&timeout, &QTimer::timeout, &app,
                   [&] { fail(QStringLiteral("vehicle log smoke test timed out")); });
  timeout.start(600000);
  client.startAutoReconnect(args.at(1), static_cast<quint16>(port));
  const int result = app.exec();
  client.disconnectFromPeer();
  client.setInboundQueue(nullptr);
  return result;
}
