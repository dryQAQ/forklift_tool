/**
 * @file log_service_client.h
 * @brief 行车日志系统（下载 + 留存配置）的异步 HTTP 客户端。
 *
 * 只包含主动调用 HTTP 接口需要的东西：独立 QNetworkAccessManager + 内存
 * CookieJar。不使用 API Key、签名、回调地址，也不把账号/密码/保存目录发给
 * 日志服务器之外的地方。Cookie 只在内存里；clearSession() 换新 CookieJar
 * 并递增 sessionGeneration()，调用方据此废弃旧会话下创建的任务。
 */
#ifndef ANT_UI_PROTOCOL_LOG_SERVICE_CLIENT_H
#define ANT_UI_PROTOCOL_LOG_SERVICE_CLIENT_H

#include <QByteArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

class QNetworkReply;
class QNetworkRequest;

namespace ant_ui
{
namespace protocol
{

class LogServiceClient : public QObject
{
public:
  struct Response
  {
    bool ok{false};
    int httpStatus{0};
    QJsonDocument document;
    QByteArray body;
    QString error;
    bool networkError{false};
    bool timedOut{false};
  };

  using JsonCallback = std::function<void(const Response&)>;

  explicit LogServiceClient(QObject* parent = nullptr);
  ~LogServiceClient() override;

  void setBaseUrl(const QUrl& baseUrl);
  QUrl baseUrl() const { return baseUrl_; }

  /** @brief 清 Cookie、登出、递增会话代次；旧回调仍可能到达，调用方按代次忽略。 */
  void clearSession();
  /**
   * @brief 立即中止本客户端所有在途 reply 并断开其 finished 回调。
   *
   * 供窗口关闭/析构使用：避免 QNetworkAccessManager 仍挂着大数据流或回调访问
   * 正在销毁的界面对象；之后可在同一实例重新发起请求（reply 会自行 deleteLater）。
   */
  void abortAll();
  bool isAuthenticated() const { return authenticated_; }
  void markAuthenticated(bool authenticated = true);
  quint64 sessionGeneration() const { return sessionGeneration_; }

  /** @brief 登录成功返回 HTTP 200；解析与 admin:true 校验由调用方做。 */
  void login(const QString& username, const QString& password, JsonCallback callback);
  void fetchDevices(JsonCallback callback);
  void fetchCatalog(const QString& deviceId, JsonCallback callback);
  void prepareDownload(const QJsonObject& payload, JsonCallback callback);
  void fetchDownloadStatus(const QString& taskId, JsonCallback callback);
  void cancelDownload(const QString& taskId, JsonCallback callback);

  /**
   * @brief 发起文件 GET，返回原始 reply 交由下载状态机流式读取。
   *
   * 首次请求两个响应头参数都为空；只有拿到过 Accept-Ranges: bytes 与 ETag 时，
   * 调用方才传 rangeHeader/ifRangeHeader。If-Range 原样保留 ETag 的引号。
   * reply 由 QNetworkAccessManager 拥有，结束后调用方 deleteLater()。
   */
  QNetworkReply* requestDownloadFile(const QString& returnedUrl,
                                     const QByteArray& rangeHeader = QByteArray(),
                                     const QByteArray& ifRangeHeader = QByteArray());

  void fetchRetention(const QString& deviceId, JsonCallback callback);
  void updateRetention(const QJsonObject& payload, JsonCallback callback);

private:
  QNetworkReply* sendJson(const QByteArray& method, const QByteArray& encodedPath,
                          const QByteArray& encodedQuery, const QByteArray& body, int timeoutMs,
                          JsonCallback callback);
  QNetworkRequest makeJsonRequest(const QUrl& url) const;
  QUrl endpointUrl(const QByteArray& encodedPath,
                   const QByteArray& encodedQuery = QByteArray()) const;

  QNetworkAccessManager* manager_{nullptr};
  QUrl baseUrl_;
  bool authenticated_{false};
  quint64 sessionGeneration_{0};
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_LOG_SERVICE_CLIENT_H
