// 行车日志 HTTP 客户端冒烟（真实 QNetworkAccessManager + 本机假 HTTP 服务）。
#include "ant_ui/protocol/log_service_api.h"
#include "ant_ui/protocol/log_service_client.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QTimer>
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

bool waitFor(const std::function<bool()>& condition, int timeoutMs = 5000)
{
  QElapsedTimer timer;
  timer.start();
  while (!condition() && timer.elapsed() < timeoutMs)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
    QThread::msleep(3);
  }
  QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
  return condition();
}

struct Request
{
  QByteArray method;
  QByteArray rawTarget;
  QByteArray rawPath;
  QString decodedPath;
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
};

QByteArray reasonPhrase(int status)
{
  switch (status)
  {
    case 200:
      return "OK";
    case 400:
      return "Bad Request";
    case 401:
      return "Unauthorized";
    case 403:
      return "Forbidden";
    case 409:
      return "Conflict";
    case 429:
      return "Too Many Requests";
    default:
      return "Error";
  }
}

QByteArray renderResponse(const Response& response)
{
  QByteArray raw = "HTTP/1.1 " + QByteArray::number(response.status) + " " +
                   reasonPhrase(response.status) + "\r\n";
  raw += "Content-Type: " + response.contentType + "\r\n";
  raw += "Content-Length: " + QByteArray::number(response.body.size()) + "\r\n";
  raw += "Connection: close\r\n";
  for (const auto& header : response.headers)
  {
    raw += header.first + ": " + header.second + "\r\n";
  }
  raw += "\r\n";
  raw += response.body;
  return raw;
}

class FakeLogServer : public QObject
{
public:
  FakeLogServer()
  {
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
          const QByteArray headerBlock = it.value().left(headerEnd);
          const QList<QByteArray> lines = headerBlock.split('\n');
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
          const int queryIndex = request.rawTarget.indexOf('?');
          request.rawPath = queryIndex < 0 ? request.rawTarget : request.rawTarget.left(queryIndex);
          request.decodedPath = request.url.path(QUrl::FullyDecoded);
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
          int contentLength = 0;
          bool ok = false;
          contentLength = request.headers.value("content-length").toInt(&ok);
          if (!ok)
          {
            contentLength = 0;
          }
          const int bodyStart = headerEnd + 4;
          if (it.value().size() < bodyStart + contentLength)
          {
            return;
          }
          request.body = it.value().mid(bodyStart, contentLength);
          if (!request.body.isEmpty())
          {
            request.json = QJsonDocument::fromJson(request.body).object();
          }
          buffers_.remove(socket);
          requests_.append(request);
          Response response;
          if (handler_)
          {
            response = handler_(request);
          }
          else
          {
            response.status = 500;
            response.body = "{\"error\":\"no handler\"}";
          }
          socket->write(renderResponse(response));
          socket->flush();
          socket->disconnectFromHost();
        });
        QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
      }
    });
  }

  bool start()
  {
    return server_.listen(QHostAddress::LocalHost, 0);
  }
  quint16 port() const { return server_.serverPort(); }

  std::function<Response(const Request&)> handler_;
  QVector<Request> requests_;

private:
  QTcpServer server_;
  QHash<QTcpSocket*, QByteArray> buffers_;
};

QByteArray jsonResponse(const QJsonObject& object)
{
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool hasSessionCookie(const Request& request)
{
  return request.headers.value("cookie").contains("session=abc123");
}

Response unauthorized()
{
  Response response;
  response.status = 401;
  response.body = "{\"error\":\"no session\"}";
  return response;
}

int run(QCoreApplication& app, FakeLogServer& server)
{
  Q_UNUSED(app);
  const QString prefix = QStringLiteral("/logs-proxy");
  const QUrl base(QStringLiteral("http://127.0.0.1:%1%2").arg(server.port()).arg(prefix));
  LogServiceClient client;
  client.setBaseUrl(base);
  check(client.baseUrl() == base, QStringLiteral("客户端保存带路径前缀的 Base URL"));

  bool sawLogin = false;
  bool gotLogin = false;
  LogServiceClient::Response loginResponse;
  client.login(QStringLiteral("reader"), QStringLiteral("secret-密码"),
               [&](const LogServiceClient::Response& response) {
                 gotLogin = true;
                 loginResponse = response;
               });
  check(waitFor([&]() { return gotLogin; }), QStringLiteral("login 回调到达"));
  if (!gotLogin)
  {
    return 1;
  }
  for (const Request& request : server.requests_)
  {
    if (request.decodedPath == prefix + QStringLiteral("/api/login"))
    {
      sawLogin = true;
      check(request.method == "POST", QStringLiteral("login 是 POST"));
      check(request.headers.value("content-type").startsWith("application/json"),
            QStringLiteral("login Content-Type=application/json"));
      check(request.json.value("username").toString() == QStringLiteral("reader") &&
                request.json.value("password").toString() == QStringLiteral("secret-密码"),
            QStringLiteral("login JSON 只传 username/password"));
      check(request.json.size() == 2, QStringLiteral("login 没有多余鉴权字段"));
    }
  }
  check(sawLogin, QStringLiteral("login 带入口路径前缀"));
  check(loginResponse.ok && loginResponse.httpStatus == 200,
        QStringLiteral("login 响应 ok"));

  bool gotDevices = false;
  LogServiceClient::Response devicesResponse;
  client.fetchDevices([&](const LogServiceClient::Response& response) {
    gotDevices = true;
    devicesResponse = response;
  });
  check(waitFor([&]() { return gotDevices; }), QStringLiteral("devices 回调到达"));
  check(devicesResponse.ok, QStringLiteral("devices 带登录 Cookie 后 HTTP 200"));
  if (!server.requests_.isEmpty())
  {
    const Request& last = server.requests_.last();
    check(last.method == "GET", QStringLiteral("devices 是 GET"));
    check(last.decodedPath == prefix + QStringLiteral("/api/devices"),
          QStringLiteral("devices 路径前缀保留"));
    check(hasSessionCookie(last), QStringLiteral("devices 自动携带 Set-Cookie 会话"));
    check(last.headers.value("accept").contains("application/json"),
          QStringLiteral("devices Accept JSON"));
  }

  const QString trickyDevice = QStringLiteral("vehicle-03/测试 A");
  bool gotCatalog = false;
  LogServiceClient::Response catalogResponse;
  client.fetchCatalog(trickyDevice, [&](const LogServiceClient::Response& response) {
    gotCatalog = true;
    catalogResponse = response;
  });
  check(waitFor([&]() { return gotCatalog; }), QStringLiteral("catalog 回调到达"));
  check(catalogResponse.ok, QStringLiteral("catalog HTTP 200"));
  if (!server.requests_.isEmpty())
  {
    const Request& last = server.requests_.last();
    check(last.decodedPath == prefix + QStringLiteral("/api/catalog"),
          QStringLiteral("catalog 路径"));
    QUrlQuery query(last.url);
    check(query.queryItemValue(QStringLiteral("device"), QUrl::FullyDecoded) == trickyDevice,
          QStringLiteral("device 查询参数 URL 编码后可还原原值"));
    check(last.rawTarget.contains("vehicle-03%2F") && last.rawTarget.contains("%E6%B5%8B%E8%AF%95"),
          QStringLiteral("device 的斜杠/非 ASCII 字符被百分号编码"));
  }

  QVector<LogSelectedFile> files;
  files.append(LogSelectedFile{1795151400LL, QStringLiteral("system")});
  QJsonObject preparePayload;
  QString error;
  const QString requestId = generateLogRequestId();
  check(buildLogPreparePayload(QStringLiteral("vehicle-03"), files, LogPrepareOptions(),
                               requestId, &preparePayload, &error),
        QStringLiteral("构造 prepare payload"));
  bool gotPrepare = false;
  LogServiceClient::Response prepareResponse;
  client.prepareDownload(preparePayload, [&](const LogServiceClient::Response& response) {
    gotPrepare = true;
    prepareResponse = response;
  });
  check(waitFor([&]() { return gotPrepare; }), QStringLiteral("prepare 回调到达"));
  check(prepareResponse.ok, QStringLiteral("prepare HTTP 200"));
  if (server.requests_.size() > 0)
  {
    const Request& last = server.requests_.last();
    check(last.decodedPath == prefix + QStringLiteral("/api/download/prepare"),
          QStringLiteral("prepare 路径"));
    check(last.method == "POST" &&
              last.headers.value("content-type").startsWith("application/json"),
          QStringLiteral("prepare POST JSON"));
    check(last.json.value("request_id").toString() == requestId &&
              last.json.value("device_id").toString() == QStringLiteral("vehicle-03"),
          QStringLiteral("prepare 请求体通过 HTTP 原样送达"));
  }

  bool gotStatus = false;
  LogServiceClient::Response statusResponse;
  const QString trickyId = QStringLiteral("task/1 2");
  client.fetchDownloadStatus(trickyId, [&](const LogServiceClient::Response& response) {
    gotStatus = true;
    statusResponse = response;
  });
  check(waitFor([&]() { return gotStatus; }), QStringLiteral("status 回调到达"));
  check(statusResponse.ok, QStringLiteral("status HTTP 200"));
  if (!server.requests_.isEmpty())
  {
    const Request& last = server.requests_.last();
    check(last.decodedPath == prefix + QStringLiteral("/api/download/status/task/1 2"),
          QStringLiteral("status 的 id 路径段被正确编码"));
    check(last.rawPath.contains("task%2F1%202"), QStringLiteral("status id 中 / 与空格百分号编码"));
  }

  bool gotCancel = false;
  LogServiceClient::Response cancelResponse;
  client.cancelDownload(QStringLiteral("task-1"), [&](const LogServiceClient::Response& response) {
    gotCancel = true;
    cancelResponse = response;
  });
  check(waitFor([&]() { return gotCancel; }), QStringLiteral("cancel 回调到达"));
  check(cancelResponse.ok, QStringLiteral("cancel HTTP 200"));
  if (!server.requests_.isEmpty())
  {
    const Request& last = server.requests_.last();
    check(last.method == "POST" && last.body.trimmed() == "{}", QStringLiteral("cancel 请求体为 {}"));
  }

  // ---- 文件 GET：路径由返回的 url 解析（保留 Base URL 路径前缀），不改变 url；携带会话 ----
  bool fileFinished = false;
  QByteArray fileBody;
  int fileStatus = 0;
  QByteArray sentRange;
  QByteArray sentIfRange;
  QNetworkReply* fileReply = client.requestDownloadFile(
      QStringLiteral("/api/download/file/task%2F1%202"),
      QByteArray("bytes 10-"), QByteArray("\"etag-value\""));
  check(fileReply != nullptr, QStringLiteral("文件 GET 创建 reply"));
  QObject::connect(fileReply, &QNetworkReply::finished, [&]() {
    fileFinished = true;
    fileStatus = fileReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    fileBody = fileReply->readAll();
    fileReply->deleteLater();
  });
  check(waitFor([&]() { return fileFinished; }), QStringLiteral("文件 GET 完成"));
  check(fileStatus == 200 && fileBody == QByteArray("BINARY-FILE-BODY"),
        QStringLiteral("文件流原样可读"));
  for (const Request& request : server.requests_)
  {
    if (request.decodedPath.contains(QStringLiteral("/api/download/file/")))
    {
      check(request.rawPath == prefix.toLatin1() + "/api/download/file/task%2F1%202",
            QStringLiteral("返回的相对 url 保留代理路径前缀并保持编码"));
      check(hasSessionCookie(request), QStringLiteral("文件 GET 使用创建任务的同一会话 Cookie"));
      check(request.headers.value("range") == "bytes 10-",
            QStringLiteral("Range 头按调用方参数发送"));
      check(request.headers.value("if-range") == "\"etag-value\"",
            QStringLiteral("If-Range 原样保留引号"));
      sentRange = request.headers.value("range");
      sentIfRange = request.headers.value("if-range");
    }
  }
  check(sentRange == "bytes 10-" && sentIfRange == "\"etag-value\"",
        QStringLiteral("文件 GET 的 Range / If-Range 确实发到服务端"));

  // 首次文件 GET（没有 Range）的请求头不应有 Range。
  bool fileFinished2 = false;
  QNetworkReply* firstFile = client.requestDownloadFile(
      QStringLiteral("/api/download/file/first"));
  QObject::connect(firstFile, &QNetworkReply::finished, [&]() {
    fileFinished2 = true;
    firstFile->deleteLater();
  });
  check(waitFor([&]() { return fileFinished2; }), QStringLiteral("首次文件 GET 完成"));
  for (const Request& request : server.requests_)
  {
    if (request.decodedPath.endsWith(QStringLiteral("/api/download/file/first")))
    {
      check(!request.headers.contains("range") && !request.headers.contains("if-range"),
            QStringLiteral("首次文件 GET 不带 Range / If-Range"));
    }
  }

  // ---- 留存接口：device 同样 URL 编码，POST JSON 自动带会话 ----
  bool gotRetention = false;
  LogServiceClient::Response retentionResponse;
  client.fetchRetention(trickyDevice, [&](const LogServiceClient::Response& response) {
    gotRetention = true;
    retentionResponse = response;
  });
  check(waitFor([&]() { return gotRetention; }), QStringLiteral("retention GET 回调到达"));
  check(retentionResponse.ok, QStringLiteral("retention GET HTTP 200"));
  if (!server.requests_.isEmpty())
  {
    const Request& last = server.requests_.last();
    check(last.decodedPath == prefix + QStringLiteral("/api/admin/retention"),
          QStringLiteral("retention 路径"));
    QUrlQuery query(last.url);
    check(query.queryItemValue(QStringLiteral("device"), QUrl::FullyDecoded) == trickyDevice,
          QStringLiteral("retention device 查询参数编码一致"));
    check(hasSessionCookie(last), QStringLiteral("retention GET 自动带 Cookie"));
  }
  QJsonObject retentionBody;
  retentionBody.insert(QStringLiteral("device_id"), QStringLiteral("vehicle-03"));
  retentionBody.insert(QStringLiteral("revision"), QStringLiteral(""));
  retentionBody.insert(QStringLiteral("days"), 7.0);
  retentionBody.insert(QStringLiteral("max_bytes"), 21474836480.0);
  bool gotUpdate = false;
  LogServiceClient::Response updateResponse;
  client.updateRetention(retentionBody, [&](const LogServiceClient::Response& response) {
    gotUpdate = true;
    updateResponse = response;
  });
  check(waitFor([&]() { return gotUpdate; }), QStringLiteral("retention POST 回调到达"));
  check(updateResponse.ok, QStringLiteral("retention POST HTTP 200"));
  if (!server.requests_.isEmpty())
  {
    const Request& last = server.requests_.last();
    check(last.method == "POST" &&
              last.headers.value("content-type").startsWith("application/json"),
          QStringLiteral("retention POST JSON 头"));
    check(last.json.value("max_bytes").toDouble() == 21474836480.0 &&
              last.json.value("days").toDouble() == 7.0 &&
              last.json.contains("revision") && last.json.contains("device_id"),
          QStringLiteral("retention POST 必带四项原样送达"));
  }

  // ---- 清会话：旧 Cookie 不再发送；401 映射成中文提示并标状态码 ----
  const quint64 oldGeneration = client.sessionGeneration();
  client.clearSession();
  check(client.sessionGeneration() == oldGeneration + 1 &&
            !client.isAuthenticated(),
        QStringLiteral("clearSession 递增代次并清登录态"));
  bool gotAfterLogout = false;
  LogServiceClient::Response afterLogout;
  client.fetchDevices([&](const LogServiceClient::Response& response) {
    gotAfterLogout = true;
    afterLogout = response;
  });
  check(waitFor([&]() { return gotAfterLogout; }), QStringLiteral("登出后 devices 回调到达"));
  check(!afterLogout.ok && afterLogout.httpStatus == 401 &&
            afterLogout.error.contains(QStringLiteral("HTTP 401")),
        QStringLiteral("登出后 Cookie 被清，401 被正确映射"));
  for (int i = server.requests_.size() - 1; i >= 0; --i)
  {
    if (server.requests_.at(i).decodedPath == prefix + QStringLiteral("/api/devices"))
    {
      check(!hasSessionCookie(server.requests_.at(i)),
            QStringLiteral("登出后的请求不再带旧 Cookie"));
      break;
    }
  }

  // 换入口（含端口变化）必须清会话。
  client.clearSession();
  const quint64 generationBefore = client.sessionGeneration();
  client.setBaseUrl(QUrl(QStringLiteral("http://127.0.0.1:%1/other").arg(server.port())));
  check(client.sessionGeneration() == generationBefore + 1 &&
            client.baseUrl().path() == QStringLiteral("/other"),
        QStringLiteral("切换入口 Base URL 自动清会话"));

  // 服务器返回 429 时给出可读提示。
  server.handler_ = [](const Request&) {
    Response response;
    response.status = 429;
    response.body = "{\"error\":\"login rate limited\"}";
    return response;
  };
  bool got429 = false;
  LogServiceClient::Response response429;
  client.setBaseUrl(base);
  client.login(QStringLiteral("reader"), QStringLiteral("bad"), [&](const LogServiceClient::Response& response) {
    got429 = true;
    response429 = response;
  });
  check(waitFor([&]() { return got429; }), QStringLiteral("429 回调到达"));
  check(!response429.ok && response429.httpStatus == 429 &&
            response429.error.contains(QStringLiteral("429")) &&
            response429.error.contains(QStringLiteral("login rate limited")),
        QStringLiteral("429 错误包含状态码与服务端 error 文本"));

  return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);

  FakeLogServer server;
  check(server.start(), QStringLiteral("假服务监听成功"));
  using namespace ant_ui::protocol;
  const QUrl base(QStringLiteral("http://127.0.0.1:%1/logs-proxy").arg(server.port()));
  server.handler_ = [](const Request& request) {
    Response response;
    const QString path = request.decodedPath;
    if (path.endsWith(QStringLiteral("/api/login")))
    {
      response.body = jsonResponse(QJsonObject{{QStringLiteral("name"), QStringLiteral("reader")},
                                               {QStringLiteral("admin"), false}});
      response.headers.append(qMakePair(QByteArray("Set-Cookie"),
                                        QByteArray("session=abc123; Path=/; HttpOnly")));
      return response;
    }
    if (!hasSessionCookie(request))
    {
      return unauthorized();
    }
    if (path.endsWith(QStringLiteral("/api/devices")))
    {
      response.body = "[{\"id\":\"vehicle-03\"}]";
      return response;
    }
    if (path.endsWith(QStringLiteral("/api/catalog")))
    {
      response.body = "{\"device_id\":\"vehicle-03\",\"online\":true,\"packages\":[]}";
      return response;
    }
    if (path.endsWith(QStringLiteral("/api/download/prepare")))
    {
      response.body = jsonResponse(QJsonObject{
          {QStringLiteral("id"), QStringLiteral("task-1")},
          {QStringLiteral("url"), QStringLiteral("/api/download/file/task-1")},
          {QStringLiteral("deferred"), true}});
      return response;
    }
    if (path.contains(QStringLiteral("/api/download/status/")))
    {
      response.body = "{\"state\":\"preparing\",\"ready\":false,\"error\":null}";
      return response;
    }
    if (path.contains(QStringLiteral("/api/download/cancel/")))
    {
      response.body = "{\"ok\":true}";
      return response;
    }
    if (path.contains(QStringLiteral("/api/download/file/")))
    {
      response.contentType = "application/gzip";
      response.body = "BINARY-FILE-BODY";
      response.headers.append(qMakePair(QByteArray("Accept-Ranges"), QByteArray("bytes")));
      response.headers.append(qMakePair(QByteArray("ETag"), QByteArray("\"etag-value\"")));
      return response;
    }
    if (path.endsWith(QStringLiteral("/api/admin/retention")))
    {
      if (request.method == "POST")
      {
        response.body = "{\"pending\":null}";
      }
      else
      {
        response.body = "{\"available\":true,\"state\":{\"configured\":{\"days\":3,"
                        "\"max_bytes\":53687091200,\"revision\":\"\"},\"applied\":{"
                        "\"days\":3,\"max_bytes\":53687091200,\"revision\":\"\"},"
                        "\"applied_at\":1000},\"pending\":null}";
      }
      return response;
    }
    response.status = 404;
    response.body = "{\"error\":\"not found\"}";
    return response;
  };

  const int result = run(app, server);
  std::printf("log_service_http_smoke: %d checks, %d failures\n", checks, failures);
  return result;
}
