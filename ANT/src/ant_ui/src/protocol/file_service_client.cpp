#include "ant_ui/protocol/file_service_client.h"

#include <QJsonDocument>
#include <QTimer>

#include "ant_ui/protocol/error_code.h"
#include "ant_ui/protocol/frame_codec.h"
#include "ant_ui/protocol/protocol_config.h"
#include "ant_ui/protocol/request_id.h"
#include "ant_ui/protocol/vehicle_client.h"

namespace ant_ui
{
namespace protocol
{
namespace
{

QJsonObject makeEnvelope(const QJsonObject& content)
{
  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/fs"));
  envelope.insert(QStringLiteral("op"), QStringLiteral("fs"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/FsRequest"));
  envelope.insert(QStringLiteral("content"), content);
  return envelope;
}

QString errorText(const QJsonObject& response)
{
  const QString code = response.value(QStringLiteral("error")).toString();
  const QString message = response.value(QStringLiteral("message")).toString();
  const int numeric = response.value(QStringLiteral("code")).toInt(0);
  const QString prefix = numeric > 0
                             ? QStringLiteral("[%1] ").arg(errorCodeText(
                                   static_cast<std::uint16_t>(numeric)))
                             : QString();
  return message.isEmpty() ? prefix + code
                           : QStringLiteral("%1%2：%3").arg(prefix, code, message);
}

}  // namespace

FileServiceClient::FileServiceClient(VehicleClient* client, QObject* parent)
  : QObject(parent), client_(client)
{
  if (client_ != nullptr)
  {
    connect(client_, &VehicleClient::frameReceived, this, &FileServiceClient::onFrame);
    connect(client_, &VehicleClient::disconnectedFromPeer, this,
            &FileServiceClient::onDisconnected);
    connect(client_, &VehicleClient::connectedToPeer, this,
            [this](const QString&, quint16) { disconnected_ = false; });
  }
}

FileServiceClient::~FileServiceClient()
{
  // 析构时只清理，不触发回调：调用方可能在析构半途。
  const auto pendings = pending_.values();
  pending_.clear();
  byRequest_.clear();
  for (Pending* pending : pendings)
  {
    if (pending->timer != nullptr)
    {
      pending->timer->stop();
      delete pending->timer;
    }
    delete pending;
  }
}

quint64 FileServiceClient::request(const QJsonObject& content, Channel channel,
                                   int timeoutMs, Callback callback)
{
  if (client_ == nullptr || disconnected_)
  {
    callback(false, {}, {},
             errorCodeMessage(ErrorCode::Connection) + QStringLiteral(" 未连接车体"));
    return 0;
  }

  const quint64 token = nextToken_++;
  const int requestId = static_cast<int>(nextRequestId());
  const int effectiveTimeout =
      timeoutMs > 0 ? timeoutMs : ProtocolConfig::instance().requestTimeoutMs();

  QJsonObject withId = content;
  withId.insert(QStringLiteral("request_id"), requestId);

  auto* pending = new Pending;
  pending->token = token;
  pending->requestId = requestId;
  pending->callback = std::move(callback);
  pending->timer = new QTimer(this);
  pending->timer->setSingleShot(true);
  connect(pending->timer, &QTimer::timeout, this, [this, token, effectiveTimeout]() {
    const auto it = pending_.find(token);
    if (it == pending_.end()) return;
    finish(token, false, {}, {},
           QStringLiteral("[%1] 等待车体响应超时（%2 ms）")
               .arg(errorCodeText(ErrorCode::Timeout))
               .arg(effectiveTimeout));
  });

  pending_.insert(token, pending);
  byRequest_.insert(requestId, token);
  pending->timer->start(effectiveTimeout);

  const QByteArray body =
      QJsonDocument(makeEnvelope(withId)).toJson(QJsonDocument::Compact);
  QString sendError;
  if (!client_->sendFrameOnChannel(body, channel, &sendError))
  {
    finish(token, false, {}, {},
           errorCodeMessage(ErrorCode::Connection) + QStringLiteral(" 发送失败：") + sendError);
    return 0;
  }
  return token;
}

void FileServiceClient::onDecodedResponse(const QJsonObject& content, const QByteArray& binary)
{
  const int requestId = content.value(QStringLiteral("request_id")).toInt(-1);
  const auto requestIt = byRequest_.constFind(requestId);
  if (requestIt == byRequest_.constEnd()) return;

  const quint64 token = requestIt.value();
  const auto it = pending_.find(token);
  if (it == pending_.end()) return;

  const bool ok = content.value(QStringLiteral("ok")).toBool(false);
  finish(token, ok, content, binary, ok ? QString() : errorText(content));
}

void FileServiceClient::onFrame(const QByteArray& body, quint16, int)
{
  const QJsonDocument document = QJsonDocument::fromJson(body);
  if (!document.isObject()) return;
  const QJsonObject object = document.object();
  if (object.value(QStringLiteral("op")).toString() != QStringLiteral("fs")) return;

  const QJsonObject content = object.value(QStringLiteral("content")).toObject();
  const QByteArray binary =
      QByteArray::fromBase64(content.value(QStringLiteral("data")).toString().toLatin1());
  onDecodedResponse(content, binary);
}

void FileServiceClient::onDisconnected()
{
  disconnected_ = true;
  failAll(errorCodeMessage(ErrorCode::Connection) + QStringLiteral(" 连接已断开"));
}

void FileServiceClient::finish(quint64 token, bool ok, const QJsonObject& response,
                               const QByteArray& binary, const QString& error)
{
  const auto it = pending_.find(token);
  if (it == pending_.end()) return;

  Pending* pending = it.value();
  pending_.erase(it);
  byRequest_.remove(pending->requestId);

  if (pending->timer != nullptr)
  {
    pending->timer->stop();
    pending->timer->deleteLater();
    pending->timer = nullptr;
  }

  Callback callback = std::move(pending->callback);
  delete pending;
  if (callback)
  {
    callback(ok, response, binary, error);
  }
}

void FileServiceClient::cancel(quint64 token)
{
  const auto it = pending_.find(token);
  if (it == pending_.end()) return;
  finish(token, false, {}, {},
         errorCodeMessage(ErrorCode::FileInterrupted) + QStringLiteral(" 已取消"));
}

void FileServiceClient::cancelAll()
{
  const auto tokens = pending_.keys();
  for (quint64 token : tokens)
  {
    cancel(token);
  }
}

void FileServiceClient::failAll(const QString& error)
{
  const auto tokens = pending_.keys();
  for (quint64 token : tokens)
  {
    finish(token, false, {}, {}, error);
  }
}

}  // namespace protocol
}  // namespace ant_ui
