/**
 * @file file_service_client.h
 * @brief 异步文件服务请求/响应引擎（协议 op:"fs"）。
 *
 * 每个请求由 request_id 关联；不在 GUI 线程使用 QEventLoop。超时、断线、
 * 取消都会触发回调，调用方无需自己维护请求表。
 */
#ifndef ANT_UI_PROTOCOL_FILE_SERVICE_CLIENT_H
#define ANT_UI_PROTOCOL_FILE_SERVICE_CLIENT_H

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>

#include <cstdint>
#include <functional>

class QTimer;

namespace ant_ui
{
namespace protocol
{

class VehicleClient;
enum class Channel : std::uint8_t;

class FileServiceClient : public QObject
{
public:
  using Callback = std::function<void(bool ok, const QJsonObject& response,
                                      const QByteArray& binary, const QString& error)>;

  explicit FileServiceClient(VehicleClient* client, QObject* parent = nullptr);
  ~FileServiceClient() override;

  /**
   * @brief 投递一条已由 FrameDispatcher 解码的 fs 响应。
   *
   * 生产路径使用本方法：GUI 线程不再做 QJson 解析/base64 解码。
   */
  void onDecodedResponse(const QJsonObject& content, const QByteArray& binary);

  /**
   * @brief 发一条 fs 请求；回调保证在对象线程触发一次。
   * @return 请求 token，可用于 cancel；发送失败返回 0。
   */
  quint64 request(const QJsonObject& content, Channel channel, int timeoutMs,
                  Callback callback);

  void cancel(quint64 token);
  void cancelAll();

  int pendingCount() const { return pending_.size(); }

private:
  struct Pending
  {
    quint64 token{0};
    int requestId{0};
    QTimer* timer{nullptr};
    Callback callback;
  };

  void onFrame(const QByteArray& body, quint16 reserved, int frameBytes);
  void onDisconnected();
  void finish(quint64 token, bool ok, const QJsonObject& response, const QByteArray& binary,
              const QString& error);
  void failAll(const QString& error);

  VehicleClient* client_{nullptr};
  QHash<int, quint64> byRequest_;
  QHash<quint64, Pending*> pending_;
  quint64 nextToken_{1};
  bool disconnected_{false};
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_FILE_SERVICE_CLIENT_H
