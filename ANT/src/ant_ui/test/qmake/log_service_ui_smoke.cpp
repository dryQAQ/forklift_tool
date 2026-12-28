// 日志服务器窗口无显示器 UI→HTTP 冒烟：窗口只显示日志下载（留存配置已隐藏）；
// 留存实现另单独实例化验证。真实控件 + 真实 QNetworkAccessManager + 本机假服务。
#include "ant_ui/protocol/log_service_api.h"
#include "ant_ui/ui/log_service_connection_widget.h"
#include "ant_ui/ui/log_retention_dialog.h"
#include "ant_ui/ui/log_server_dialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QPointer>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QTreeWidget>
#include <QUrl>
#include <QUrlQuery>

#include <cstdio>
#include <functional>

using namespace ant_ui::protocol;

namespace
{
int checks = 0;
int failures = 0;

void check(bool ok, const QString& what)
{
  ++checks;
  if (!ok)
  {
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", what.toUtf8().constData());
  }
}

bool waitFor(const std::function<bool()>& condition, int timeoutMs = 15000)
{
  QElapsedTimer timer;
  timer.start();
  while (!condition() && timer.elapsed() < timeoutMs)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
    // 本地 processEvents 循环默认不派发 DeferredDelete；关闭窗口的 deleteLater 需要它。
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QThread::msleep(3);
  }
  QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  return condition();
}

struct Request
{
  QByteArray method;
  QByteArray rawTarget;
  QByteArray rawPath;
  QUrl url;
  QHash<QByteArray, QByteArray> headers;
  QByteArray body;
  QJsonObject json;
};

struct Response
{
  int status{200};
  QByteArray body;
  QByteArray contentType{"application/json"};
  QList<QPair<QByteArray, QByteArray>> headers;
  qint64 declaredLength{-1};  //!< >0 时故意声明更大的 Content-Length（模拟断流续传）
};

QByteArray reason(int status)
{
  if (status == 200)
  {
    return "OK";
  }
  if (status == 401)
  {
    return "Unauthorized";
  }
  if (status == 404)
  {
    return "Not Found";
  }
  if (status == 409)
  {
    return "Conflict";
  }
  return "Error";
}

QJsonDocument compactJson(const QJsonObject& object)
{
  return QJsonDocument(object);
}

QJsonObject jsonObject(const QByteArray& body)
{
  return QJsonDocument::fromJson(body).object();
}

class FakeLogServer : public QObject
{
public:
  FakeLogServer()
  {
    fileBody = QByteArray("fake-drive-json-gz-");
    fileBody.append('\0');
    fileBody.append("payload-\x01\x02\xff", 12);
    fileBody.append("-\xe8\xbd\xa6\xe8\xbe\x86\xe6\x97\xa5\xe5\xbf\x97");
    fileSha = QString::fromLatin1(QCryptographicHash::hash(fileBody, QCryptographicHash::Sha256).toHex());
    QObject::connect(&server_, &QTcpServer::newConnection, this, [this]() {
      while (QTcpSocket* socket = server_.nextPendingConnection())
      {
        buffers_.insert(socket, QByteArray());
        QObject::connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
          auto it = buffers_.find(socket);
          if (it == buffers_.end())
          {
            return;
          }
          it.value().append(socket->readAll());
          const int headerEnd = it.value().indexOf("\r\n\r\n");
          if (headerEnd < 0)
          {
            return;
          }
          const QList<QByteArray> lines = it.value().left(headerEnd).split('\n');
          if (lines.isEmpty())
          {
            return;
          }
          const QList<QByteArray> first = lines.at(0).trimmed().split(' ');
          if (first.size() < 2)
          {
            return;
          }
          Request request;
          request.method = first.at(0);
          request.rawTarget = first.at(1);
          request.url = QUrl::fromEncoded(request.rawTarget);
          const int question = request.rawTarget.indexOf('?');
          request.rawPath = question < 0 ? request.rawTarget : request.rawTarget.left(question);
          for (int i = 1; i < lines.size(); ++i)
          {
            const QByteArray line = lines.at(i).trimmed();
            const int colon = line.indexOf(':');
            if (colon > 0)
            {
              request.headers.insert(line.left(colon).trimmed().toLower(),
                                     line.mid(colon + 1).trimmed());
            }
          }
          bool ok = false;
          int length = request.headers.value("content-length").toInt(&ok);
          if (!ok)
          {
            length = 0;
          }
          const int bodyStart = headerEnd + 4;
          if (it.value().size() < bodyStart + length)
          {
            return;
          }
          request.body = it.value().mid(bodyStart, length);
          if (!request.body.isEmpty())
          {
            request.json = jsonObject(request.body);
          }
          buffers_.remove(socket);
          requests.append(request);
          Response response = handle(request);
          QByteArray raw = "HTTP/1.1 " + QByteArray::number(response.status) + " " +
                           reason(response.status) + "\r\n";
          raw += "Content-Type: " + response.contentType + "\r\n";
          const qint64 declared = response.declaredLength >= 0 ? response.declaredLength
                                                               : response.body.size();
          raw += "Content-Length: " + QByteArray::number(declared) + "\r\n";
          raw += "Connection: close\r\n";
          for (const auto& header : response.headers)
          {
            raw += header.first + ": " + header.second + "\r\n";
          }
          raw += "\r\n";
          raw += response.body;
          socket->write(raw);
          socket->flush();
          socket->disconnectFromHost();
        });
        QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
      }
    });
  }

  bool start() { return server_.listen(QHostAddress::LocalHost, 0); }
  quint16 port() const { return server_.serverPort(); }

  QByteArray fileBody;
  QString fileSha;
  QString fileDisposition;
  QVector<Request> requests;
  QVector<QJsonObject> preparePayloads;
  QVector<Request> fileRequests;
  QVector<Request> cancelRequests;
  QJsonObject firstPlan;
  QJsonObject secondPlan;
  int phase{0};          // retention：0 初始 → 1 等待 → 2 第一次生效 → 3 等待 → 4 第二次生效
  int pollsAfterPost{0};
  int downloadStatusPolls{0};
  int prepareCount{0};
  int fileCount{0};
  bool lastPrepareWasDirect{false};
  bool interruptNextFile{false};
  QString constantRev1{QString(32, QLatin1Char('1'))};
  QString constantRev2{QString(32, QLatin1Char('2'))};

  QJsonObject initialPolicy() const
  {
    QJsonObject policy;
    policy.insert(QStringLiteral("days"), 3.0);
    policy.insert(QStringLiteral("max_bytes"), static_cast<double>(kLogRetentionMaxBytes));
    policy.insert(QStringLiteral("revision"), QString());
    policy.insert(QStringLiteral("protection_min_free_bytes"), 0.0);
    return policy;
  }
  QJsonObject firstPolicy() const
  {
    QJsonObject policy = initialPolicy();
    policy.insert(QStringLiteral("days"), 7.0);
    policy.insert(QStringLiteral("max_bytes"), 21474836480.0);
    policy.insert(QStringLiteral("revision"), constantRev1);
    return policy;
  }
  QJsonObject secondPolicy() const
  {
    QJsonObject policy;
    policy.insert(QStringLiteral("days"), secondPlan.value(QStringLiteral("days")).toDouble());
    policy.insert(QStringLiteral("max_bytes"),
                  secondPlan.value(QStringLiteral("max_bytes")).toDouble());
    policy.insert(QStringLiteral("revision"), constantRev2);
    if (secondPlan.contains(QStringLiteral("module_retention")))
    {
      policy.insert(QStringLiteral("module_retention"),
                    secondPlan.value(QStringLiteral("module_retention")));
    }
    policy.insert(QStringLiteral("protection_min_free_bytes"),
                  secondPlan.value(QStringLiteral("protection_min_free_bytes")).toDouble());
    return policy;
  }
  QJsonObject initialRecording() const
  {
    QJsonObject rec;
    rec.insert(QStringLiteral("disabled_topics"), QJsonArray());
    rec.insert(QStringLiteral("idle_enabled"), false);
    rec.insert(QStringLiteral("idle_grace_minutes"), 0.0);
    rec.insert(QStringLiteral("idle_speed_threshold_mps"), 0.0);
    rec.insert(QStringLiteral("idle_topics"), QJsonArray());
    return rec;
  }
  QJsonObject updatedRecording() const
  {
    QJsonObject rec;
    QJsonArray disabled;
    for (const QJsonValue& value : secondPlan.value(QStringLiteral("disabled_topics")).toArray())
    {
      disabled.append(value.toString());
    }
    QJsonArray idle;
    for (const QJsonValue& value : secondPlan.value(QStringLiteral("idle_topics")).toArray())
    {
      idle.append(value.toString());
    }
    rec.insert(QStringLiteral("disabled_topics"), disabled);
    rec.insert(QStringLiteral("idle_enabled"),
               secondPlan.value(QStringLiteral("idle_enabled")).toBool());
    rec.insert(QStringLiteral("idle_grace_minutes"),
               secondPlan.value(QStringLiteral("idle_grace_minutes")).toDouble());
    rec.insert(QStringLiteral("idle_speed_threshold_mps"),
               secondPlan.value(QStringLiteral("idle_speed_threshold_mps")).toDouble());
    rec.insert(QStringLiteral("idle_topics"), idle);
    return rec;
  }

  QJsonObject snapshot(const QJsonObject& configured, const QJsonObject& applied,
                       const QJsonObject& recording, qint64 cpuActual) const
  {
    QJsonObject state;
    state.insert(QStringLiteral("configured"), configured);
    state.insert(QStringLiteral("applied"), applied);
    state.insert(QStringLiteral("applied_at"),
                 static_cast<double>(QDateTime::currentSecsSinceEpoch()));
    QJsonObject cpu;
    cpu.insert(QStringLiteral("maximum"), 200.0);
    cpu.insert(QStringLiteral("writable"), true);
    cpu.insert(QStringLiteral("busy"), false);
    cpu.insert(QStringLiteral("actual"), static_cast<double>(cpuActual));
    state.insert(QStringLiteral("cpu"), cpu);
    state.insert(QStringLiteral("recording_topics"), recording);
    QJsonObject root;
    root.insert(QStringLiteral("available"), true);
    root.insert(QStringLiteral("state"), state);
    root.insert(QStringLiteral("pending"), QJsonValue(QJsonValue::Null));
    return root;
  }

  Response jsonResponse(const QJsonObject& object) const
  {
    Response response;
    response.body = compactJson(object).toJson(QJsonDocument::Compact);
    return response;
  }

  QJsonObject pendingFor(const QJsonObject& policy, const QString& base) const
  {
    QJsonObject pending;
    pending.insert(QStringLiteral("base"), base);
    pending.insert(QStringLiteral("policy"), policy);
    pending.insert(QStringLiteral("expires"),
                   static_cast<double>(QDateTime::currentSecsSinceEpoch() + 120));
    return pending;
  }

  Response handle(const Request& request)
  {
    const QString path = request.url.path(QUrl::FullyDecoded);
    if (path.endsWith(QStringLiteral("/api/login")))
    {
      const QString user = request.json.value(QStringLiteral("username")).toString();
      Response response;
      QJsonObject body;
      body.insert(QStringLiteral("name"), user);
      body.insert(QStringLiteral("admin"), user == QStringLiteral("admin"));
      response.body = compactJson(body).toJson(QJsonDocument::Compact);
      response.headers.append(qMakePair(QByteArray("Set-Cookie"),
                                        QByteArray("session=abc123; Path=/; HttpOnly")));
      return response;
    }
    if (!request.headers.value("cookie").contains("session=abc123"))
    {
      Response response;
      response.status = 401;
      response.body = "{\"error\":\"no session\"}";
      return response;
    }
    if (path.endsWith(QStringLiteral("/api/devices")))
    {
      Response response;
      response.body = "[{\"id\":\"vehicle-03\",\"name\":\"三号测试车\"}]";
      return response;
    }
    if (path.endsWith(QStringLiteral("/api/catalog")))
    {
      QUrlQuery query(request.url);
      const QString device = query.queryItemValue(QStringLiteral("device"), QUrl::FullyDecoded);
      QJsonObject root;
      root.insert(QStringLiteral("device_id"), device);
      root.insert(QStringLiteral("online"), true);
      root.insert(QStringLiteral("server_archive_saving"), true);
      QJsonArray packages;
      QJsonObject modules1;
      modules1.insert(QStringLiteral("control"), 131072);
      modules1.insert(QStringLiteral("system"), 65536);
      QJsonObject p1;
      p1.insert(QStringLiteral("bucket"), 1795151400.0);
      p1.insert(QStringLiteral("start"), 1795151340.0);
      p1.insert(QStringLiteral("end"), 1795151700.0);
      p1.insert(QStringLiteral("modules"), modules1);
      packages.append(p1);
      QJsonArray oldModules;
      oldModules.append(QStringLiteral("system"));
      QJsonObject p2;
      p2.insert(QStringLiteral("bucket"), 1795151200.0);
      p2.insert(QStringLiteral("start"), 1795151000.0);
      p2.insert(QStringLiteral("end"), 1795151100.0);
      p2.insert(QStringLiteral("modules"), oldModules);
      packages.append(p2);
      root.insert(QStringLiteral("packages"), packages);
      return jsonResponse(root);
    }
    if (path.endsWith(QStringLiteral("/api/download/prepare")))
    {
      ++prepareCount;
      preparePayloads.append(request.json);
      downloadStatusPolls = 0;
      lastPrepareWasDirect = request.json.value(QStringLiteral("save_to_server")).toBool(false);
      Response response;
      response.body = "{\"id\":\"task-1\",\"url\":\"/api/download/file/task-1\",\"deferred\":true}";
      return response;
    }
    if (path.contains(QStringLiteral("/api/download/status/")))
    {
      ++downloadStatusPolls;
      Response response;
      if (lastPrepareWasDirect)
      {
        if (downloadStatusPolls < 2)
        {
          // ready:true 对直存只表示上传准备就绪，不能当作完成。
          response.body = "{\"state\":\"preparing\",\"ready\":true,\"error\":null,"
                          "\"progress\":{\"phase\":\"archiving\",\"files_total\":1}}";
        }
        else
        {
          QJsonObject saved;
          saved.insert(QStringLiteral("path"), QStringLiteral("/srv/logs/archive.drive.json.gz"));
          saved.insert(QStringLiteral("bytes"), 123.0);
          saved.insert(QStringLiteral("sha256"), fileSha);
          QJsonObject done;
          done.insert(QStringLiteral("state"), QStringLiteral("done"));
          done.insert(QStringLiteral("ready"), true);
          done.insert(QStringLiteral("error"), QJsonValue(QJsonValue::Null));
          done.insert(QStringLiteral("saved"), saved);
          response.body = compactJson(done).toJson(QJsonDocument::Compact);
        }
        return response;
      }
      if (downloadStatusPolls < 2)
      {
        response.body = "{\"state\":\"preparing\",\"ready\":false,\"error\":null,"
                        "\"progress\":{\"phase\":\"packing\",\"files_total\":1,"
                        "\"elapsed_seconds\":1,\"idle_seconds\":0}}";
      }
      else
      {
        response.body = "{\"state\":\"preparing\",\"ready\":true,\"error\":null,"
                        "\"progress\":{\"phase\":\"packing\",\"files_total\":1,"
                        "\"elapsed_seconds\":2,\"idle_seconds\":0}}";
      }
      return response;
    }
    if (path.contains(QStringLiteral("/api/download/cancel/")))
    {
      cancelRequests.append(request);
      Response response;
      response.body = "{\"ok\":true}";
      return response;
    }
    if (path.contains(QStringLiteral("/api/download/file/")))
    {
      ++fileCount;
      fileRequests.append(request);
      Response response;
      response.contentType = "application/gzip";
      response.headers.append(qMakePair(QByteArray("Content-Disposition"),
                                        QByteArray("attachment; filename=\"vehicle-03_system.drive.json.gz\"")));
      response.headers.append(qMakePair(QByteArray("Accept-Ranges"), QByteArray("bytes")));
      response.headers.append(qMakePair(QByteArray("ETag"),
                                        QByteArray("\"") + fileSha.toLatin1() + QByteArray("\"")));
      if (interruptNextFile)
      {
        const int cut = 40;
        if (request.headers.value("range").isEmpty())
        {
          // 首次 200：Content-Length 声称完整长度，只发前 40 字节就断流。
          response.body = fileBody.left(cut);
          response.declaredLength = fileBody.size();
          return response;
        }
        // 续传 206：只追加剩余部分，并用 Content-Range 告诉客户端起点/总长。
        response.status = 206;
        response.body = fileBody.mid(cut);
        response.declaredLength = response.body.size();
        response.headers.append(qMakePair(
            QByteArray("Content-Range"),
            QByteArray("bytes 40-") + QByteArray::number(fileBody.size() - 1) + "/" +
                QByteArray::number(fileBody.size())));
        interruptNextFile = false;
        return response;
      }
      response.body = fileBody;
      return response;
    }
    if (path.endsWith(QStringLiteral("/api/admin/retention")))
    {
      if (request.method == "POST")
      {
        Response response;
        if (phase == 0)
        {
          firstPlan = request.json;
          phase = 1;
          pollsAfterPost = 0;
          QJsonObject root;
          root.insert(QStringLiteral("pending"), pendingFor(firstPolicy(), QString()));
          return jsonResponse(root);
        }
        if (phase == 2)
        {
          secondPlan = request.json;
          phase = 3;
          pollsAfterPost = 0;
          QJsonObject root;
          root.insert(QStringLiteral("pending"), pendingFor(secondPolicy(), constantRev1));
          return jsonResponse(root);
        }
        response.status = 409;
        response.body = "{\"error\":\"unexpected retention POST\"}";
        return response;
      }
      if (phase == 0)
      {
        return jsonResponse(snapshot(initialPolicy(), initialPolicy(), initialRecording(), 50));
      }
      if (phase == 1)
      {
        ++pollsAfterPost;
        if (pollsAfterPost >= 2)
        {
          phase = 2;
          return jsonResponse(snapshot(firstPolicy(), firstPolicy(), initialRecording(), 50));
        }
        QJsonObject root = snapshot(firstPolicy(), initialPolicy(), initialRecording(), 50);
        root.insert(QStringLiteral("pending"), pendingFor(firstPolicy(), QString()));
        return jsonResponse(root);
      }
      if (phase == 2)
      {
        return jsonResponse(snapshot(firstPolicy(), firstPolicy(), initialRecording(), 50));
      }
      if (phase == 3)
      {
        ++pollsAfterPost;
        if (pollsAfterPost >= 2)
        {
          phase = 4;
          return jsonResponse(snapshot(secondPolicy(), secondPolicy(), updatedRecording(), 100));
        }
        QJsonObject root = snapshot(secondPolicy(), firstPolicy(), initialRecording(), 50);
        QJsonObject pending = pendingFor(secondPolicy(), constantRev1);
        pending.insert(QStringLiteral("result"), QStringLiteral("saved"));
        root.insert(QStringLiteral("pending"), pending);
        return jsonResponse(root);
      }
      return jsonResponse(snapshot(secondPolicy(), secondPolicy(), updatedRecording(), 100));
    }
    Response response;
    response.status = 404;
    response.body = "{\"error\":\"not found\"}";
    return response;
  }

private:
  QTcpServer server_;
  QHash<QTcpSocket*, QByteArray> buffers_;
};

}  // namespace

int main(int argc, char** argv)
{
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
  {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  QApplication app(argc, argv);
  QTemporaryDir temp;
  check(temp.isValid(), QStringLiteral("测试临时目录可用"));

  FakeLogServer server;
  check(server.start(), QStringLiteral("假日志服务监听成功"));
  const QString baseText = QStringLiteral("127.0.0.1:%1").arg(server.port());

  // 主窗口单实例默认走 QCoreApplication::arguments() 的配置读取；这里显式传
  // false 让“默认隐藏”的断言不受测试机用户配置影响，配置驱动另在下方验证。
  ant_ui::ui::LogServerDialog dialog(nullptr, false);
  dialog.show();
  QCoreApplication::processEvents();
  auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("logServerTabWidget"));
  check(tabs != nullptr && tabs->count() == 1 && tabs->tabText(0).contains(QStringLiteral("日志下载")) &&
            !tabs->tabText(0).contains(QStringLiteral("留存")),
        QStringLiteral("日志服务器窗口只显示日志下载，不含留存配置页签"));
  check(dialog.findChild<QWidget*>(QStringLiteral("logRetentionDialog")) == nullptr,
        QStringLiteral("留存配置页对象未创建、入口不存在"));
  QWidget* downloadPage = dialog.findChild<QWidget*>(QStringLiteral("logDownloadDialog"));
  check(downloadPage != nullptr, QStringLiteral("日志下载页对象已创建"));
  if (downloadPage == nullptr)
  {
    return 1;
  }

  auto findLine = [](QWidget* page, const char* name) {
    return page->findChild<QLineEdit*>(QString::fromLatin1(name));
  };
  auto findButton = [](QWidget* page, const char* name) {
    return page->findChild<QPushButton*>(QString::fromLatin1(name));
  };
  auto findLabel = [](QWidget* page, const char* name) {
    return page->findChild<QLabel*>(QString::fromLatin1(name));
  };

  // ============================================================ 已连接车体时自动填入车体 IP + 网线线路
  {
    ant_ui::ui::LogServerDialog autoFillDialog(nullptr, false);
    autoFillDialog.show();
    QCoreApplication::processEvents();
    auto* autoUrl = autoFillDialog.findChild<QLineEdit*>(QStringLiteral("logServiceBaseUrlEdit"));
    auto* autoEntry =
        autoFillDialog.findChild<QComboBox*>(QStringLiteral("logServiceEntryCombo"));
    auto* autoConn = autoFillDialog.findChild<ant_ui::ui::LogServiceConnectionWidget*>();
    check(autoUrl && autoEntry && autoConn, QStringLiteral("自动填 IP 测试控件存在"));
    if (autoUrl && autoEntry && autoConn)
    {
      check(autoEntry->count() == 3 &&
                autoEntry->findData(static_cast<int>(LogServiceEntry::VehicleLanWired)) >= 0 &&
                autoEntry->itemText(autoEntry->findData(
                    static_cast<int>(LogServiceEntry::VehicleLanWired))).contains(
                    QStringLiteral("网线传输")),
            QStringLiteral("传输线路提供中央/车端局域网/网线传输三种选择"));
      autoFillDialog.setConnectedVehicleHost(QStringLiteral("192.168.124.89"));
      check(autoEntry->currentData().toInt() ==
                static_cast<int>(LogServiceEntry::VehicleLan) &&
                autoUrl->text() == QStringLiteral("192.168.124.89"),
            QStringLiteral("连接车体后自动切到车端入口并填入车体 IP"));
      QString urlError;
      const QUrl normalized = autoConn->normalizedBaseUrl(&urlError);
      check(urlError.isEmpty() &&
                normalized.toString() == QStringLiteral("http://192.168.124.89:32181"),
            QStringLiteral("自动填入的车体 IP 默认使用车端日志端口 :32181"));
      autoEntry->setCurrentIndex(autoEntry->findData(
          static_cast<int>(LogServiceEntry::VehicleLanWired)));
      QCoreApplication::processEvents();
      check(autoConn->entry() == LogServiceEntry::VehicleLanWired,
            QStringLiteral("用户可选择网线传输线路"));
      autoFillDialog.setConnectedVehicleHost(QStringLiteral("10.1.2.3"));
      check(autoEntry->currentData().toInt() ==
                static_cast<int>(LogServiceEntry::VehicleLanWired) &&
                autoUrl->text() == QStringLiteral("10.1.2.3"),
            QStringLiteral("重连到新车体 IP 时更新自动填入值并保留网线传输选择"));
      autoUrl->setText(QStringLiteral("http://manual-host:4321/custom"));
      QMetaObject::invokeMethod(autoUrl, "textEdited", Q_ARG(QString, autoUrl->text()));
      autoFillDialog.setConnectedVehicleHost(QStringLiteral("10.9.9.9"));
      check(autoUrl->text() == QStringLiteral("http://manual-host:4321/custom"),
            QStringLiteral("用户手工填写的地址/代理入口不被车体 IP 覆盖"));
    }
    autoFillDialog.close();
    QCoreApplication::processEvents();
  }

  // ============================================================ 下载页签：登录与目录
  QLineEdit* dUrl = findLine(downloadPage, "logServiceBaseUrlEdit");
  QLineEdit* dUser = findLine(downloadPage, "logServiceUsernameEdit");
  QLineEdit* dPass = findLine(downloadPage, "logServicePasswordEdit");
  QPushButton* dLogin = findButton(downloadPage, "logServiceLoginButton");
  QLabel* dSession = findLabel(downloadPage, "logServiceSessionLabel");
  QComboBox* dDevice = downloadPage->findChild<QComboBox*>(QStringLiteral("logDownloadDeviceCombo"));
  QTreeWidget* dTree = downloadPage->findChild<QTreeWidget*>(QStringLiteral("logDownloadPackageTree"));
  QLabel* dCatalog = findLabel(downloadPage, "logDownloadCatalogStatus");
  QLabel* dSelected = findLabel(downloadPage, "logDownloadSelectedSummary");
  QLabel* dTask = findLabel(downloadPage, "logDownloadTaskStatus");
  QPushButton* dStart = findButton(downloadPage, "logDownloadStartButton");
  QRadioButton* dDirect = downloadPage->findChild<QRadioButton*>(QStringLiteral("logDownloadToServerRadio"));
  QLineEdit* dDir = findLine(downloadPage, "logDownloadDirectoryEdit");
  check(dUrl && dUser && dPass && dLogin && dSession && dDevice && dTree && dCatalog && dSelected &&
            dTask && dStart && dDirect && dDir,
        QStringLiteral("下载页签控件齐全"));
  if (!dUrl || !dUser || !dPass || !dLogin || !dSession || !dDevice || !dTree || !dCatalog ||
      !dSelected || !dTask || !dStart || !dDirect || !dDir)
  {
    return 1;
  }
  dUrl->setText(baseText);
  dUser->setText(QStringLiteral("reader"));
  dPass->setText(QStringLiteral("reader-password"));
  dLogin->click();
  check(waitFor([&]() { return dSession->text().contains(QStringLiteral("已登录")); }, 8000),
        QStringLiteral("下载页签登录 reader 成功"));
  check(waitFor([&]() { return dTree->topLevelItemCount() == 2; }, 10000),
        QStringLiteral("自动 GET 车辆/目录并填充 2 个时间包"));
  check(dDevice->count() == 1 && dDevice->currentData().toString() == QStringLiteral("vehicle-03"),
        QStringLiteral("车辆来自 GET /api/devices 且 device_id 原值保存"));
  check(dDirect->isEnabled(), QStringLiteral("中央目录 server_archive_saving=true 时直存单选可用"));
  check(!dStart->isEnabled(), QStringLiteral("未勾选模块时开始下载按钮禁用"));
  check(dCatalog->text().contains(QStringLiteral("2 个已结束时间包")) &&
            dCatalog->text().contains(QStringLiteral("server_archive_saving=true")),
        QStringLiteral("目录摘要显示时间包数量与直存能力"));
  check(dTree->topLevelItem(0)->text(1) == QStringLiteral("1795151400") &&
            dTree->topLevelItem(1)->text(1) == QStringLiteral("1795151200"),
        QStringLiteral("bucket 列显示服务端原值（最近优先）"));

  QTreeWidgetItem* systemChild = nullptr;
  for (int i = 0; i < dTree->topLevelItemCount(); ++i)
  {
    QTreeWidgetItem* parent = dTree->topLevelItem(i);
    for (int j = 0; j < parent->childCount(); ++j)
    {
      if (parent->child(j)->text(2) == QStringLiteral("system"))
      {
        systemChild = parent->child(j);
        break;
      }
    }
    if (systemChild != nullptr)
    {
      break;
    }
  }
  check(systemChild != nullptr, QStringLiteral("目录模块子项 system 可勾选"));
  if (systemChild == nullptr)
  {
    return 1;
  }
  systemChild->setCheckState(0, Qt::Checked);
  QCoreApplication::processEvents();
  check(dSelected->text().contains(QStringLiteral("已选 1 个模块")) &&
            dStart->isEnabled(),
        QStringLiteral("勾选模块后摘要更新且允许开始下载"));
  dDir->setText(QDir::toNativeSeparators(temp.path()));
  QCoreApplication::processEvents();

  // ============================================================ 下载：prepare → 状态 → 文件 → 校验落盘
  dStart->click();
  const bool downloadFinished =
      waitFor([&]() { return dTask->text().contains(QStringLiteral("下载完成")); }, 20000);
  check(downloadFinished, QStringLiteral("下载流程到达 下载完成（状态文本：%1）").arg(dTask->text()));
  if (!downloadFinished)
  {
    std::fprintf(stderr, "download task text: %s\n", dTask->text().toUtf8().constData());
  }
  const QString expectedPath =
      QDir(temp.path()).filePath(QStringLiteral("vehicle-03_system.drive.json.gz"));
  check(QFileInfo::exists(expectedPath), QStringLiteral("按 Content-Disposition 保存到本机目标目录"));
  if (QFileInfo::exists(expectedPath))
  {
    QFile file(expectedPath);
    file.open(QIODevice::ReadOnly);
    const QByteArray got = file.readAll();
    check(got == server.fileBody, QStringLiteral("落盘内容逐字节等于文件流"));
    check(got.size() == static_cast<int>(file.size()), QStringLiteral("本机文件大小正确"));
  }
  bool leftoverPart = false;
  for (const QString& name : QDir(temp.path()).entryList(QDir::Files | QDir::Hidden))
  {
    leftoverPart = leftoverPart || name.endsWith(QStringLiteral(".part"));
  }
  check(!leftoverPart, QStringLiteral("下载成功后不留下 .part 临时文件"));
  check(dTask->text().contains(QStringLiteral("Content-Length")) &&
            dTask->text().contains(QStringLiteral("SHA-256")) &&
            dTask->text().contains(server.fileSha),
        QStringLiteral("成功文本包含 Content-Length 核对与 SHA-256"));
  check(server.prepareCount == 1 && server.fileCount == 1,
        QStringLiteral("prepare 一次、文件 GET 一次"));
  if (!server.preparePayloads.isEmpty())
  {
    const QJsonObject payload = server.preparePayloads.first();
    check(payload.value(QStringLiteral("device_id")).toString() == QStringLiteral("vehicle-03"),
          QStringLiteral("prepare device_id 为所选车辆原值"));
    const QString rid = payload.value(QStringLiteral("request_id")).toString();
    check(isValidLogRequestId(rid), QStringLiteral("UI 生成的 request_id 是 32 位小写十六进制"));
    const QJsonArray files = payload.value(QStringLiteral("files")).toArray();
    check(files.size() == 1 && files.at(0).toObject().value(QStringLiteral("bucket")).toDouble() ==
                                   1795151400.0 &&
              files.at(0).toObject().value(QStringLiteral("module")).toString() ==
                  QStringLiteral("system"),
          QStringLiteral("prepare files 使用目录桶原值与勾选模块"));
    check(payload.size() == 3 && !payload.contains(QStringLiteral("save_to_server")) &&
              !payload.contains(QStringLiteral("prefer_closed_zip")),
          QStringLiteral("本机下载 prepare 不带直存开关"));
  }
  check(!server.fileRequests.isEmpty() &&
            !server.fileRequests.first().headers.contains("range") &&
            !server.fileRequests.first().headers.contains("if-range"),
        QStringLiteral("首次文件 GET 不带 Range / If-Range"));
  check(!server.fileRequests.isEmpty() &&
            server.fileRequests.first().headers.value("cookie").contains("session=abc123"),
        QStringLiteral("文件 GET 使用同一登录会话 Cookie"));
  check(!dStart->isEnabled() || dStart->text() == QStringLiteral("开始下载"),
        QStringLiteral("下载完成后按钮恢复（不处于进行中）"));
  check(waitFor([&]() { return dStart->isEnabled(); }, 2000),
        QStringLiteral("下载完成后仍选中模块，可开始下一次下载"));

  // ============================================================ 断流续传：只在 Accept-Ranges + ETag 都具备时 Range/If-Range
  server.interruptNextFile = true;
  dStart->click();
  const QString resumedPath =
      QDir(temp.path()).filePath(QStringLiteral("vehicle-03_system (1).drive.json.gz"));
  check(waitFor([&]() {
          return server.fileRequests.size() >= 3 && QFileInfo::exists(resumedPath) &&
                 dTask->text().contains(QStringLiteral("下载完成"));
        }, 25000),
        QStringLiteral("续传下载完成并按重名规则保存为 vehicle-03_system (1).drive.json.gz"));
  if (QFileInfo::exists(resumedPath))
  {
    QFile resumed(resumedPath);
    resumed.open(QIODevice::ReadOnly);
    check(resumed.readAll() == server.fileBody, QStringLiteral("206 续传后的文件逐字节完整"));
  }
  check(server.fileRequests.size() == 3, QStringLiteral("一次断流产生 200 + 206 两次文件请求"));
  if (server.fileRequests.size() >= 3)
  {
    const Request& firstPartial = server.fileRequests.at(1);
    const Request& resumedRequest = server.fileRequests.at(2);
    check(!firstPartial.headers.contains("range"), QStringLiteral("首次 200 仍不带 Range"));
    check(resumedRequest.headers.value("range") == "bytes 40-",
          QStringLiteral("断流后 Range 起点等于已写入的 40 字节"));
    check(resumedRequest.headers.value("if-range") ==
              QByteArray("\"") + server.fileSha.toLatin1() + QByteArray("\""),
          QStringLiteral("If-Range 原样保留上次响应的 ETag 引号与摘要"));
    check(QFileInfo::exists(expectedPath) && QFileInfo::exists(resumedPath),
          QStringLiteral("续传保存不会覆盖已有同名完成文件"));
  }
  check(waitFor([&]() { return dStart->isEnabled(); }, 2000),
        QStringLiteral("续传成功后按钮恢复可用"));

  // ============================================================ 中央直存：轮询到 done，核对 saved，不 GET 文件
  QCheckBox* preferZip = downloadPage->findChild<QCheckBox*>(QStringLiteral("logDownloadPreferZipCheck"));
  check(preferZip != nullptr, QStringLiteral("prefer_closed_zip 复选框存在"));
  dDirect->setChecked(true);
  if (preferZip != nullptr)
  {
    preferZip->setChecked(true);
  }
  QCoreApplication::processEvents();
  check(dDirect->isChecked() && dStart->isEnabled(),
        QStringLiteral("server_archive_saving=true 时可选直存并开始"));
  const int fileRequestsBeforeDirect = server.fileRequests.size();
  const int prepareCountBeforeDirect = server.prepareCount;
  dStart->click();
  const bool directDone =
      waitFor([&]() { return dTask->text().contains(QStringLiteral("服务器直存完成")); }, 20000);
  check(directDone, QStringLiteral("直存轮询到 state=done 并显示服务器直存完成"));
  check(server.prepareCount == prepareCountBeforeDirect + 1 && !server.preparePayloads.isEmpty() &&
            server.preparePayloads.last().value(QStringLiteral("save_to_server")).toBool() &&
            server.preparePayloads.last().value(QStringLiteral("prefer_closed_zip")).toBool(),
        QStringLiteral("直存 prepare 携带 save_to_server 与 prefer_closed_zip"));
  check(server.fileRequests.size() == fileRequestsBeforeDirect,
        QStringLiteral("直存全程不请求文件 URL（即使服务端返回 url 也不得 HTTP 取文件）"));
  check(dTask->text().contains(QStringLiteral("saved.path")) &&
            dTask->text().contains(QStringLiteral("/srv/logs/archive.drive.json.gz")) &&
            dTask->text().contains(QStringLiteral("saved.bytes：123")) &&
            dTask->text().contains(server.fileSha),
        QStringLiteral("直存完成文本核对并展示 saved.path/bytes/sha256"));
  check(!QFileInfo::exists(QDir(temp.path()).filePath(QStringLiteral("archive.drive.json.gz"))),
        QStringLiteral("直存不把服务器路径写入本机保存目录"));
  check(dDirect->isChecked() && dDirect->isEnabled() && dStart->isEnabled(),
        QStringLiteral("直存完成后仍保留中央直存选择且按钮状态正确"));

  // ============================================================ 配置文件开关：display.log_server.show_retention
  const QString showRetentionConfig = QDir(temp.path()).filePath(QStringLiteral("show_retention.json"));
  {
    QFile configFile(showRetentionConfig);
    check(configFile.open(QIODevice::WriteOnly | QIODevice::Truncate),
          QStringLiteral("可写显示留存的测试配置文件"));
    configFile.write("{\"display\":{\"log_server\":{\"show_retention\":true}}}");
    configFile.close();
  }
  const QStringList retentionArgs{QStringLiteral("log_service_ui_smoke"),
                                  QStringLiteral("--display-config"), showRetentionConfig};
  const bool retentionVisibleByConfig =
      ant_ui::ui::resolveLogServerShowRetention(retentionArgs);
  check(retentionVisibleByConfig,
        QStringLiteral("display.log_server.show_retention=true 被配置解析器读到"));
  {
    ant_ui::ui::LogServerDialog configuredDialog(
        nullptr, ant_ui::ui::resolveLogServerShowRetention(retentionArgs));
    configuredDialog.show();
    QCoreApplication::processEvents();
    auto* configuredTabs =
        configuredDialog.findChild<QTabWidget*>(QStringLiteral("logServerTabWidget"));
    check(configuredTabs != nullptr && configuredTabs->count() == 2 &&
              configuredTabs->tabText(0).contains(QStringLiteral("日志下载")) &&
              configuredTabs->tabText(1).contains(QStringLiteral("留存配置")) &&
              configuredDialog.findChild<QWidget*>(QStringLiteral("logRetentionDialog")) != nullptr,
          QStringLiteral("配置开关为 true 时窗口显示日志下载+留存配置两个页签并创建留存页"));
    configuredDialog.grab().save(
        QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("log_server_ui_config_true_smoke.png")));
    configuredTabs->setCurrentIndex(1);
    QCoreApplication::processEvents();
    configuredDialog.grab().save(
        QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("log_server_ui_retention_tab_smoke.png")));
    configuredDialog.close();
    QCoreApplication::processEvents();
  }

  // ============================================================ 留存实现仍单独测试（默认配置下窗口中不创建、不可达）
  ant_ui::ui::LogRetentionDialog retentionDialog;
  retentionDialog.show();
  QCoreApplication::processEvents();
  QWidget* retentionPage = &retentionDialog;
  QLineEdit* rUrl = findLine(retentionPage, "logServiceBaseUrlEdit");
  QLineEdit* rUser = findLine(retentionPage, "logServiceUsernameEdit");
  QLineEdit* rPass = findLine(retentionPage, "logServicePasswordEdit");
  QPushButton* rLogin = findButton(retentionPage, "logServiceLoginButton");
  QLabel* rSession = findLabel(retentionPage, "logServiceSessionLabel");
  QLabel* rForm = findLabel(retentionPage, "logRetentionFormMessage");
  QLabel* rReadiness = findLabel(retentionPage, "logRetentionReadinessLabel");
  QLabel* rSummary = findLabel(retentionPage, "logRetentionStateSummary");
  QLabel* rCpuStatus = findLabel(retentionPage, "logRetentionCpuStatusLabel");
  QComboBox* rDevice = retentionPage->findChild<QComboBox*>(QStringLiteral("logRetentionDeviceCombo"));
  QPushButton* rSubmit = findButton(retentionPage, "logRetentionSubmitButton");
  check(rUrl && rUser && rPass && rLogin && rSession && rForm && rReadiness && rSummary &&
            rCpuStatus && rDevice && rSubmit,
        QStringLiteral("留存页签控件齐全"));
  if (!rUrl || !rUser || !rPass || !rLogin || !rSession || !rForm || !rReadiness || !rSummary ||
      !rCpuStatus || !rDevice || !rSubmit)
  {
    return 1;
  }
  rUrl->setText(baseText);
  rUser->setText(QStringLiteral("reader"));
  rPass->setText(QStringLiteral("reader-password"));
  rLogin->click();
  check(waitFor([&]() { return rForm->text().contains(QStringLiteral("不是管理员")); }, 8000),
        QStringLiteral("普通账号 admin:false 被留存页签拒绝"));
  check(rDevice->count() == 0, QStringLiteral("admin:false 登录后不读取车辆、不显示可提交策略"));
  check(!rSubmit->isEnabled(), QStringLiteral("admin:false 时提交按钮保持禁用"));
  check(rLogin->text() == QStringLiteral("登录") && rUrl->isEnabled(),
        QStringLiteral("管理员拒绝后可重新输入账号并登录"));

  rUser->setText(QStringLiteral("admin"));
  rPass->setText(QStringLiteral("admin-password"));
  rLogin->click();
  check(waitFor([&]() { return rForm->text().contains(QStringLiteral("已读取当前策略")); }, 12000),
        QStringLiteral("admin:true 登录后自动读取当前策略"));
  check(rDevice->count() == 1 && rDevice->currentData().toString() == QStringLiteral("vehicle-03"),
        QStringLiteral("留存页签车辆也来自 /api/devices"));
  check(rSummary->text().contains(QStringLiteral("available=true")) &&
            rSummary->text().contains(QStringLiteral("pending：null")) &&
            rSummary->text().contains(QStringLiteral("protection_min_free_bytes：是")),
        QStringLiteral("只读摘要展示 available/pending/可选能力"));
  check(rReadiness->text().contains(QStringLiteral("提交前置条件已满足")),
        QStringLiteral("初始状态满足全部提交前置条件（中央 30 秒新鲜度）"));
  check(rSubmit->isEnabled(), QStringLiteral("初始状态提交按钮可用"));

  // ============================================================ 第一次留存提交：仅核心四项
  auto* daysSpin = retentionPage->findChild<QDoubleSpinBox*>(QStringLiteral("logRetentionDaysSpin"));
  auto* maxBytesSpin = retentionPage->findChild<QDoubleSpinBox*>(QStringLiteral("logRetentionMaxBytesSpin"));
  check(daysSpin && maxBytesSpin, QStringLiteral("留存全局天数/容量控件存在"));
  if (!daysSpin || !maxBytesSpin)
  {
    return 1;
  }
  daysSpin->setValue(7.0);
  maxBytesSpin->setValue(21474836480.0);
  QCoreApplication::processEvents();
  rSubmit->click();
  check(waitFor([&]() { return server.phase >= 1; }, 5000),
        QStringLiteral("第一次留存 POST 已到达服务器"));
  check(waitFor([&]() { return server.phase == 2 && rForm->text().contains(QStringLiteral("修改已生效")); }, 18000),
        QStringLiteral("第一次留存修改经 pending 轮询后确认生效"));
  if (!server.firstPlan.isEmpty())
  {
    check(server.firstPlan.size() == 4 &&
              server.firstPlan.value(QStringLiteral("device_id")).toString() ==
                  QStringLiteral("vehicle-03") &&
              server.firstPlan.value(QStringLiteral("revision")).toString().isEmpty() &&
              server.firstPlan.value(QStringLiteral("days")).toDouble() == 7.0 &&
              server.firstPlan.value(QStringLiteral("max_bytes")).toDouble() == 21474836480.0,
          QStringLiteral("第一次 POST 必带四项：device_id、初始 revision、days=7、max_bytes=20GiB"));
  }
  else
  {
    check(false, QStringLiteral("第一次留存 POST payload 已捕获"));
  }
  check(waitFor([&]() {
          return rSubmit->isEnabled() &&
                 rReadiness->text().contains(QStringLiteral("提交前置条件已满足"));
        }, 1500),
        QStringLiteral("第一次修改生效后恢复可编辑可提交状态（revision 更新）"));
  check(waitFor([&]() { return rSummary->text().contains(server.constantRev1); }, 1000),
        QStringLiteral("确认后摘要显示本次目标新 revision"));

  // ============================================================ 第二次留存提交：全部可选字段
  QTableWidget* moduleTable = retentionPage->findChild<QTableWidget*>(QStringLiteral("logRetentionModuleTable"));
  QCheckBox* idleCheck = retentionPage->findChild<QCheckBox*>(QStringLiteral("logRetentionIdleEnabledCheck"));
  auto* disabledEdit = retentionPage->findChild<QPlainTextEdit*>(QStringLiteral("logRetentionDisabledTopicsEdit"));
  auto* idleEdit = retentionPage->findChild<QPlainTextEdit*>(QStringLiteral("logRetentionIdleTopicsEdit"));
  auto* graceSpin = retentionPage->findChild<QDoubleSpinBox*>(QStringLiteral("logRetentionIdleGraceSpin"));
  auto* speedSpin = retentionPage->findChild<QDoubleSpinBox*>(QStringLiteral("logRetentionIdleSpeedSpin"));
  auto* protectionSpin = retentionPage->findChild<QDoubleSpinBox*>(QStringLiteral("logRetentionProtectionMinFreeSpin"));
  QCheckBox* cpuCheck = retentionPage->findChild<QCheckBox*>(QStringLiteral("logRetentionCpuChangeCheck"));
  QSpinBox* cpuSpin = retentionPage->findChild<QSpinBox*>(QStringLiteral("logRetentionCpuPercentSpin"));
  auto* moduleDays = retentionPage->findChild<QDoubleSpinBox*>(QStringLiteral("logRetentionModuleDays_perception"));
  auto* moduleBytes = retentionPage->findChild<QDoubleSpinBox*>(QStringLiteral("logRetentionModuleBytes_perception"));
  check(moduleTable && idleCheck && disabledEdit && idleEdit && graceSpin && speedSpin && protectionSpin &&
            cpuCheck && cpuSpin && moduleDays && moduleBytes,
        QStringLiteral("留存可选字段控件齐全"));
  if (!moduleTable || !idleCheck || !disabledEdit || !idleEdit || !graceSpin || !speedSpin ||
      !protectionSpin || !cpuCheck || !cpuSpin || !moduleDays || !moduleBytes)
  {
    return 1;
  }
  int perceptionRow = -1;
  for (int row = 0; row < moduleTable->rowCount(); ++row)
  {
    if (moduleTable->item(row, 0) != nullptr &&
        moduleTable->item(row, 0)->data(Qt::UserRole).toString() == QStringLiteral("perception"))
    {
      perceptionRow = row;
      break;
    }
  }
  check(perceptionRow >= 0, QStringLiteral("模块表含 perception 行"));
  if (perceptionRow < 0)
  {
    return 1;
  }
  moduleTable->item(perceptionRow, 1)->setCheckState(Qt::Checked);
  moduleDays->setValue(2.0);
  moduleBytes->setValue(4294967296.0);
  daysSpin->setValue(2.0);
  maxBytesSpin->setValue(4294967296.0);
  protectionSpin->setValue(3221225472.0);
  disabledEdit->setPlainText(QStringLiteral("/chassis/debug\n/old_topic"));
  idleCheck->setChecked(true);
  graceSpin->setValue(5.0);
  speedSpin->setValue(0.02);
  idleEdit->setPlainText(QStringLiteral("/mqtt/status\n/tool1/state"));
  cpuCheck->setChecked(true);
  cpuSpin->setValue(100);
  QCoreApplication::processEvents();
  check(rSubmit->isEnabled(), QStringLiteral("修改全部可选字段后提交按钮可用"));
  rSubmit->click();
  check(waitFor([&]() { return server.phase >= 3; }, 5000),
        QStringLiteral("第二次留存 POST 已到达服务器"));
  check(waitFor([&]() {
          return server.phase == 4 && rForm->text().contains(QStringLiteral("修改已生效")) &&
                 rForm->text().contains(server.constantRev2);
        }, 22000),
        QStringLiteral("第二次留存修改（含 CPU 上限）轮询确认生效"));
  const QJsonObject plan = server.secondPlan;
  check(plan.value(QStringLiteral("revision")).toString() == server.constantRev1 &&
            plan.value(QStringLiteral("days")).toDouble() == 2.0 &&
            plan.value(QStringLiteral("max_bytes")).toDouble() == 4294967296.0 &&
            plan.value(QStringLiteral("device_id")).toString() == QStringLiteral("vehicle-03"),
        QStringLiteral("第二次 POST 核心四项使用最新 revision 与目标值"));
  const QJsonObject moduleRetention = plan.value(QStringLiteral("module_retention")).toObject();
  const QJsonObject perception = moduleRetention.value(QStringLiteral("perception")).toObject();
  check(moduleRetention.size() == 1 && perception.value(QStringLiteral("days")).toDouble() == 2.0 &&
            perception.value(QStringLiteral("max_bytes")).toDouble() == 4294967296.0,
        QStringLiteral("第二次 POST module_retention 是整表（仅勾选 perception 生效）"));
  check(plan.value(QStringLiteral("protection_min_free_bytes")).toDouble() == 3221225472.0,
        QStringLiteral("第二次 POST 携带修改后的 protection_min_free_bytes"));
  QJsonArray disabled = plan.value(QStringLiteral("disabled_topics")).toArray();
  QJsonArray idleTopics = plan.value(QStringLiteral("idle_topics")).toArray();
  check(disabled.size() == 2 && disabled.at(0).toString() == QStringLiteral("/chassis/debug") &&
            disabled.at(1).toString() == QStringLiteral("/old_topic") &&
            idleTopics.size() == 2 && idleTopics.at(0).toString() == QStringLiteral("/mqtt/status") &&
            idleTopics.at(1).toString() == QStringLiteral("/tool1/state"),
        QStringLiteral("第二次 POST 两个话题列表按行解析并整体提交"));
  check(plan.value(QStringLiteral("idle_enabled")).toBool() &&
            plan.value(QStringLiteral("idle_grace_minutes")).toDouble() == 5.0 &&
            plan.value(QStringLiteral("idle_speed_threshold_mps")).toDouble() == 0.02,
        QStringLiteral("第二次 POST idle_ 字段一起提交"));
  check(plan.value(QStringLiteral("cpu_limit_percent")).toInt() == 100,
        QStringLiteral("第二次 POST 携带 cpu_limit_percent=100"));
  check(rCpuStatus->text().contains(QStringLiteral("actual=100")),
        QStringLiteral("确认后 state.cpu.actual 更新为 100 并显示"));

  // ============================================================ 关闭窗口的生命周期：WA_DeleteOnClose 立即释放
  {
    QPointer<ant_ui::ui::LogServerDialog> ephemeral =
        new ant_ui::ui::LogServerDialog(nullptr, true);
    ephemeral->setAttribute(Qt::WA_DeleteOnClose, true);
    ephemeral->show();
    QCoreApplication::processEvents();
    auto* ephemeralTabs =
        ephemeral->findChild<QTabWidget*>(QStringLiteral("logServerTabWidget"));
    check(ephemeralTabs != nullptr && ephemeralTabs->count() == 2 &&
              ephemeral->findChild<QWidget*>(QStringLiteral("logRetentionDialog")) != nullptr,
          QStringLiteral("生命周期测试窗口：两页签与留存页对象已创建"));
    ephemeral->close();
    check(waitFor([&]() { return ephemeral.isNull(); }, 2000),
          QStringLiteral("关闭日志服务器窗口后对象被析构（定时器/网络客户端随子对象释放，不再残留后台轮询）"));
  }
  {
    // 在途登录请求尚未返回时关闭窗口：析构中的 abortAll/deleteLater 不应挂起或回调已销毁界面。
    QPointer<ant_ui::ui::LogServerDialog> closing =
        new ant_ui::ui::LogServerDialog(nullptr, false);
    closing->setAttribute(Qt::WA_DeleteOnClose, true);
    closing->show();
    QCoreApplication::processEvents();
    auto* closingUrl = closing->findChild<QLineEdit*>(QStringLiteral("logServiceBaseUrlEdit"));
    auto* closingUser = closing->findChild<QLineEdit*>(QStringLiteral("logServiceUsernameEdit"));
    auto* closingPass = closing->findChild<QLineEdit*>(QStringLiteral("logServicePasswordEdit"));
    auto* closingLogin = closing->findChild<QPushButton*>(QStringLiteral("logServiceLoginButton"));
    if (closingUrl && closingUser && closingPass && closingLogin)
    {
      closingUrl->setText(baseText);
      closingUser->setText(QStringLiteral("reader"));
      closingPass->setText(QStringLiteral("reader-password"));
      closingLogin->click();  // 不等待响应，立即关闭
    }
    closing->close();
    check(waitFor([&]() { return closing.isNull(); }, 2000),
          QStringLiteral("登录请求在途时关闭窗口也立即析构，不卡住、无已销毁界面回调"));
    QElapsedTimer drain;
    drain.start();
    while (drain.elapsed() < 200)
    {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
      QThread::msleep(3);
    }
  }

  const QString shotPath = QDir(QCoreApplication::applicationDirPath())
                               .filePath(QStringLiteral("log_server_ui_smoke.png"));
  if (auto* downloadScroll =
          dialog.findChild<QScrollArea*>(QStringLiteral("logDownloadScrollArea")))
  {
    downloadScroll->verticalScrollBar()->setValue(downloadScroll->verticalScrollBar()->maximum());
    QCoreApplication::processEvents();
  }
  dialog.grab().save(shotPath);
  std::printf("log_service_ui_smoke: %d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
