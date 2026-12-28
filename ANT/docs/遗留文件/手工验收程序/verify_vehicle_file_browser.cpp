// 本地验证（不进入仓库）：假网关 -> RemoteVehicleFs -> VehicleFileBrowserDialog。
#include <QApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <cstdio>

#include "ant_ui/protocol/vehicle_client.h"
#include "ant_ui/protocol/vehicle_server.h"
#include "ant_ui/ui/vehicle_file_browser_dialog.h"
#include "ant_ui/storage/remote_vehicle_fs.h"

namespace
{

int failures = 0;

void check(bool ok, const char* what)
{
  if (!ok)
  {
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
  }
}

QByteArray fsResponse(const QJsonObject& requestEnvelope)
{
  const QJsonObject content = requestEnvelope.value(QStringLiteral("content")).toObject();
  const QString action = content.value(QStringLiteral("action")).toString();

  QJsonObject response;
  response.insert(QStringLiteral("request_id"), content.value(QStringLiteral("request_id")).toInt());
  if (action == QStringLiteral("list"))
  {
    QJsonObject dir;
    dir.insert(QStringLiteral("name"), QStringLiteral("load"));
    dir.insert(QStringLiteral("dir"), true);
    dir.insert(QStringLiteral("size"), 0.0);
    dir.insert(QStringLiteral("mtime_ms"), 1600000000000.0);

    QJsonObject file;
    file.insert(QStringLiteral("name"), QStringLiteral("nodes.json"));
    file.insert(QStringLiteral("dir"), false);
    file.insert(QStringLiteral("size"), 4321.0);
    file.insert(QStringLiteral("mtime_ms"), 1600000001000.0);

    QJsonArray entries;
    entries.append(dir);
    entries.append(file);
    response.insert(QStringLiteral("ok"), true);
    response.insert(QStringLiteral("entries"), entries);
  }
  else if (action == QStringLiteral("read"))
  {
    response.insert(QStringLiteral("ok"), true);
    response.insert(QStringLiteral("total"), 2.0);
    response.insert(QStringLiteral("data"),
                    QString::fromLatin1(QByteArray("[]").toBase64()));
  }
  else
  {
    response.insert(QStringLiteral("ok"), false);
    response.insert(QStringLiteral("error"), QStringLiteral("unexpected-action"));
  }

  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/fs"));
  envelope.insert(QStringLiteral("op"), QStringLiteral("fs"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/FsResponse"));
  envelope.insert(QStringLiteral("content"), response);
  return QJsonDocument(envelope).toJson(QJsonDocument::Compact);
}

}  // namespace

int main(int argc, char** argv)
{
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  QApplication app(argc, argv);

  ant_ui::protocol::VehicleServer server;
  QObject::connect(&server, &ant_ui::protocol::VehicleServer::frameReceived, &app,
                   [&server](int id, const QByteArray&, const QByteArray& body, quint16, int) {
                     const QJsonDocument request = QJsonDocument::fromJson(body);
                     if (!request.isObject()) return;
                     if (request.object().value(QStringLiteral("op")).toString() != QStringLiteral("fs"))
                       return;
                     server.sendTo(id, fsResponse(request.object()), 0, nullptr);
                   });

  QString error;
  if (!server.start(QStringLiteral("127.0.0.1"), 19203, &error))
  {
    std::fprintf(stderr, "server start failed: %s\n", error.toLocal8Bit().constData());
    return 2;
  }

  ant_ui::protocol::VehicleClient client;
  if (!client.connectTo(QStringLiteral("127.0.0.1"), 19203, &error))
  {
    std::fprintf(stderr, "client connect failed: %s\n", error.toLocal8Bit().constData());
    return 2;
  }
  QElapsedTimer timer;
  timer.start();
  while (!client.connected() && timer.elapsed() < 5000)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
  }
  if (!client.connected())
  {
    std::fprintf(stderr, "client not connected\n");
    return 2;
  }

  ant_ui::view::RemoteVehicleFs fs(&client);
  QList<ant_ui::view::FileEntry> entries;
  QString listError;
  check(fs.listEntries(QString(), &entries, &listError), "listEntries ok");
  check(listError.isEmpty(), "listEntries no error");
  check(entries.size() == 2, "listEntries two items");
  if (entries.size() == 2)
  {
    check(entries.at(0).path == QStringLiteral("load"), "dir path relative");
    check(entries.at(0).isDirectory, "dir flag");
    check(entries.at(1).path == QStringLiteral("nodes.json"), "file path relative");
    check(entries.at(1).size == 4321, "file size");
    check(entries.at(1).modified.toMSecsSinceEpoch() == 1600000001000LL, "file mtime");
  }

  ant_ui::ui::VehicleFileBrowserDialog dialog(
      &fs, ant_ui::ui::VehicleFileBrowserDialog::Purpose::ImportMap, QString(), nullptr);
  dialog.show();
  QTableWidget* table = dialog.findChild<QTableWidget*>(QStringLiteral("vehicleFileTable"));
  check(table != nullptr, "table exists");
  for (int i = 0; i < 100 && (table == nullptr || table->rowCount() == 0); ++i)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
  }
  check(table != nullptr && table->rowCount() == 2, "table filled");
  QLabel* pathLabel = dialog.findChild<QLabel*>(QStringLiteral("vehicleFilePathLabel"));
  check(pathLabel != nullptr && pathLabel->text() == QStringLiteral("vehicle:/"), "root path label");
  QPushButton* importButton =
      dialog.findChild<QPushButton*>(QStringLiteral("vehicleFileImportButton"));
  check(importButton != nullptr, "import button exists");
  check(importButton != nullptr && importButton->text() == QStringLiteral("导入当前目录"),
        "root import text");
  check(importButton != nullptr && importButton->isEnabled(), "root import enabled");
  check(dialog.importPath().isEmpty(), "root import path empty");
  if (table != nullptr && table->rowCount() == 2)
  {
    table->selectRow(0);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    check(dialog.importPath() == QStringLiteral("load"), "selected dir import path");
    check(importButton != nullptr &&
              importButton->text() == QStringLiteral("导入选中目录"),
          "dir import text");
    table->selectRow(1);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    check(importButton != nullptr && !importButton->isEnabled(),
          "file selection disables map import");
  }

  check(ant_ui::ui::VehicleFileBrowserDialog::normalizeRemotePath(QStringLiteral("../x")).isEmpty(),
        "reject traversal");
  check(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
            ant_ui::ui::VehicleFileBrowserDialog::Purpose::ImportModel,
            QStringLiteral("forklift.STL"), false),
        "accept uppercase stl");
  check(!ant_ui::ui::VehicleFileBrowserDialog::isImportable(
            ant_ui::ui::VehicleFileBrowserDialog::Purpose::ImportPointCloud,
            QStringLiteral("floor.pcd"), true),
        "reject point cloud dir");

  dialog.close();
  client.disconnectFromPeer();
  server.stop();

  if (failures != 0)
  {
    std::fprintf(stderr, "%d checks failed\n", failures);
    return 1;
  }
  std::printf("all vehicle-file-browser checks passed\n");
  return 0;
}
