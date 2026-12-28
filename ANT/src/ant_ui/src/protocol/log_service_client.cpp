#include "ant_ui/protocol/log_service_client.h"

#include "ant_ui/protocol/log_service_api.h"

#include <QJsonObject>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QVariant>

namespace ant_ui
{
namespace protocol
{
namespace
{

QString httpFailureText(int status, const QJsonDocument& document)
{
  const QString serverError = extractLogServiceError(document);
  QString prefix;
  switch (status)
  {
    case 400:
      prefix = QStringLiteral("请求参数被拒绝（HTTP 400）");
      break;
    case 401:
      prefix = QStringLiteral("登录会话无效或已过期（HTTP 401），请重新登录");
      break;
    case 403:
      prefix = QStringLiteral("没有权限（HTTP 403）");
      break;
    case 404:
      prefix = QStringLiteral("接口、任务或文件不存在（HTTP 404）");
      break;
    case 409:
      prefix = QStringLiteral("版本冲突或状态未就绪（HTTP 409）");
      break;
    case 415:
      prefix = QStringLiteral("请求格式不被接受（HTTP 415，需 UTF-8 JSON）");
      break;
    case 416:
      prefix = QStringLiteral("续传范围不被接受（HTTP 416）");
      break;
    case 429:
      prefix = QStringLiteral("请求过多、登录尝试过多或并发已满（HTTP 429），请稍后重试");
      break;
    default:
      prefix = status >= 500
                   ? QStringLiteral("日志服务内部错误（HTTP %1）").arg(status)
                   : QStringLiteral("日志服务返回错误（HTTP %1）").arg(status);
      break;
  }
  if (!serverError.trimmed().isEmpty())
  {
    prefix += QStringLiteral("：") + serverError.trimmed();
  }
  return prefix;
}

}  // namespace

LogServiceClient::LogServiceClient(QObject* parent) : QObject(parent)
{
  manager_ = new QNetworkAccessManager(this);
  manager_->setCookieJar(new QNetworkCookieJar(manager_));
  manager_->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
}

LogServiceClient::~LogServiceClient()
{
  abortAll();
}

void LogServiceClient::abortAll()
{
  if (manager_ == nullptr)
  {
    return;
  }
  const QList<QNetworkReply*> replies = manager_->findChildren<QNetworkReply*>();
  for (QNetworkReply* reply : replies)
  {
    if (reply == nullptr)
    {
      continue;
    }
    QObject::disconnect(reply, nullptr, nullptr, nullptr);
    if (reply->isRunning())
    {
      reply->abort();
    }
    reply->deleteLater();
  }
}

void LogServiceClient::setBaseUrl(const QUrl& baseUrl)
{
  if (baseUrl_ == baseUrl)
  {
    return;
  }
  baseUrl_ = baseUrl;
  clearSession();
}

void LogServiceClient::clearSession()
{
  authenticated_ = false;
  ++sessionGeneration_;
  QNetworkCookieJar* oldJar = manager_->cookieJar();
  manager_->setCookieJar(new QNetworkCookieJar(manager_));
  if (oldJar != nullptr && oldJar->parent() == manager_)
  {
    delete oldJar;
  }
}

void LogServiceClient::markAuthenticated(bool authenticated)
{
  authenticated_ = authenticated;
}

QUrl LogServiceClient::endpointUrl(const QByteArray& encodedPath,
                                   const QByteArray& encodedQuery) const
{
  QByteArray base = baseUrl_.toEncoded(QUrl::RemoveQuery | QUrl::RemoveFragment);
  while (base.endsWith('/'))
  {
    base.chop(1);
  }
  QByteArray path = encodedPath;
  if (!path.startsWith('/'))
  {
    path.prepend('/');
  }
  QByteArray encoded = base + path;
  if (!encodedQuery.isEmpty())
  {
    encoded += '?';
    encoded += encodedQuery;
  }
  return QUrl::fromEncoded(encoded, QUrl::StrictMode);
}

QNetworkRequest LogServiceClient::makeJsonRequest(const QUrl& url) const
{
  QNetworkRequest request(url);
  request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
  request.setRawHeader("Accept", "application/json");
  request.setRawHeader("User-Agent", "ANT-UI-LogService/1.0");
  return request;
}

QNetworkReply* LogServiceClient::sendJson(const QByteArray& method, const QByteArray& encodedPath,
                                          const QByteArray& encodedQuery, const QByteArray& body,
                                          int timeoutMs, JsonCallback callback)
{
  const QUrl url = endpointUrl(encodedPath, encodedQuery);
  const QNetworkRequest request = makeJsonRequest(url);
  QNetworkReply* reply = nullptr;
  if (method == "GET")
  {
    reply = manager_->get(request);
  }
  else
  {
    reply = manager_->post(request, body);
  }
  if (reply == nullptr)
  {
    Response response;
    response.error = QStringLiteral("无法创建 HTTP 请求");
    if (callback)
    {
      callback(response);
    }
    return nullptr;
  }
  if (timeoutMs > 0)
  {
    QTimer::singleShot(timeoutMs, reply, [reply]() {
      if (reply->isRunning())
      {
        reply->setProperty("antTimedOut", true);
        reply->abort();
      }
    });
  }
  QObject::connect(reply, &QNetworkReply::finished, this,
                   [reply, callback = std::move(callback)]() mutable {
                     const bool timedOut = reply->property("antTimedOut").toBool();
                     const QVariant statusValue =
                         reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
                     const int status = statusValue.isValid() ? statusValue.toInt() : 0;
                     const QByteArray body = reply->readAll();
                     QJsonParseError parseError;
                     parseError.error = QJsonParseError::NoError;
                     const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
                     Response response;
                     response.httpStatus = status;
                     response.body = body;
                     response.document = document;
                     response.timedOut = timedOut;

                     if (status >= 200 && status < 300)
                     {
                       if (timedOut)
                       {
                         response.networkError = true;
                         response.error = QStringLiteral("请求超时，请检查网络后重试");
                       }
                       else if (parseError.error != QJsonParseError::NoError ||
                                !(document.isObject() || document.isArray()))
                       {
                         response.error = QStringLiteral("服务器返回了无法解析的 JSON（HTTP %1）")
                                              .arg(status);
                       }
                       else
                       {
                         response.ok = true;
                       }
                     }
                     else if (status >= 300)
                     {
                       response.error = httpFailureText(status, document);
                     }
                     else if (timedOut || reply->error() != QNetworkReply::NoError)
                     {
                       response.networkError = true;
                       response.error = timedOut
                                            ? QStringLiteral("请求超时，请检查日志服务入口、网络或代理后重试")
                                            : QStringLiteral("网络请求失败：%1")
                                                  .arg(reply->errorString());
                     }
                     else
                     {
                       response.networkError = true;
                       response.error = QStringLiteral("日志服务没有返回 HTTP 状态码");
                     }
                     reply->deleteLater();
                     if (callback)
                     {
                       callback(response);
                     }
                   });
  return reply;
}

void LogServiceClient::login(const QString& username, const QString& password,
                             JsonCallback callback)
{
  QJsonObject body;
  body.insert(QStringLiteral("username"), username);
  body.insert(QStringLiteral("password"), password);
  sendJson("POST", QByteArray("/api/login"), QByteArray(),
           QJsonDocument(body).toJson(QJsonDocument::Compact), 15000,
           [this, callback = std::move(callback)](const Response& response) mutable {
             if (response.ok)
             {
               authenticated_ = true;
             }
             if (callback)
             {
               callback(response);
             }
           });
}

void LogServiceClient::fetchDevices(JsonCallback callback)
{
  sendJson("GET", QByteArray("/api/devices"), QByteArray(), QByteArray(), 20000,
           std::move(callback));
}

void LogServiceClient::fetchCatalog(const QString& deviceId, JsonCallback callback)
{
  // 对 device 的整个值做 percent-encoding（含 "/" → %2F），不能把原始 ID 直接
  // 拼进查询串，也不能只依赖 QUrlQuery 对“查询允许字符”的宽松保留。
  const QByteArray query = QByteArray("device=") + QUrl::toPercentEncoding(deviceId);
  sendJson("GET", QByteArray("/api/catalog"), query, QByteArray(), 30000,
           std::move(callback));
}

void LogServiceClient::prepareDownload(const QJsonObject& payload, JsonCallback callback)
{
  sendJson("POST", QByteArray("/api/download/prepare"), QByteArray(),
           QJsonDocument(payload).toJson(QJsonDocument::Compact), 30000,
           std::move(callback));
}

void LogServiceClient::fetchDownloadStatus(const QString& taskId, JsonCallback callback)
{
  const QByteArray path =
      QByteArray("/api/download/status/") + QUrl::toPercentEncoding(taskId);
  sendJson("GET", path, QByteArray(), QByteArray(), 20000, std::move(callback));
}

void LogServiceClient::cancelDownload(const QString& taskId, JsonCallback callback)
{
  const QByteArray path =
      QByteArray("/api/download/cancel/") + QUrl::toPercentEncoding(taskId);
  sendJson("POST", path, QByteArray(), QByteArray("{}"), 15000, std::move(callback));
}

QNetworkReply* LogServiceClient::requestDownloadFile(const QString& returnedUrl,
                                                     const QByteArray& rangeHeader,
                                                     const QByteArray& ifRangeHeader)
{
  QUrl url;
  if (returnedUrl.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive) ||
      returnedUrl.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive))
  {
    url = QUrl(returnedUrl);
  }
  else
  {
    url = resolveLogServiceUrl(baseUrl_, returnedUrl);
  }
  QNetworkRequest request(url);
  request.setRawHeader("Accept", "*/*");
  request.setRawHeader("User-Agent", "ANT-UI-LogService/1.0");
  if (!rangeHeader.isEmpty())
  {
    request.setRawHeader("Range", rangeHeader);
  }
  if (!ifRangeHeader.isEmpty())
  {
    request.setRawHeader("If-Range", ifRangeHeader);
  }
  return manager_->get(request);
}

void LogServiceClient::fetchRetention(const QString& deviceId, JsonCallback callback)
{
  const QByteArray query = QByteArray("device=") + QUrl::toPercentEncoding(deviceId);
  sendJson("GET", QByteArray("/api/admin/retention"), query, QByteArray(), 20000,
           std::move(callback));
}

void LogServiceClient::updateRetention(const QJsonObject& payload, JsonCallback callback)
{
  sendJson("POST", QByteArray("/api/admin/retention"), QByteArray(),
           QJsonDocument(payload).toJson(QJsonDocument::Compact), 20000,
           std::move(callback));
}

}  // namespace protocol
}  // namespace ant_ui
