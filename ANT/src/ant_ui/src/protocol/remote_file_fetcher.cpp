#include "ant_ui/protocol/remote_file_fetcher.h"

#include "ant_ui/protocol/error_code.h"
#include "ant_ui/protocol/frame_codec.h"
#include "ant_ui/protocol/protocol_config.h"
#include "ant_ui/protocol/request_id.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

#include "ant_ui/protocol/vehicle_client.h"

namespace ant_ui
{
namespace protocol
{
namespace
{

Channel channelForPath(const QString& path)
{
  const QString suffix = QFileInfo(path).suffix().toLower();
  if (suffix == QStringLiteral("pcd") || suffix == QStringLiteral("ply"))
  {
    return Channel::Cloud;
  }
  return Channel::File;
}

QJsonObject makeEnvelope(const QJsonObject& content)
{
  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/fs"));
  envelope.insert(QStringLiteral("op"), QStringLiteral("fs"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/FsRequest"));
  envelope.insert(QStringLiteral("content"), content);
  return envelope;
}

}  // namespace

RemoteFileFetcher::RemoteFileFetcher(VehicleClient* client, QObject* parent)
  : QObject(parent), client_(client)
{
  if (client_ != nullptr)
  {
    connect(client_, &VehicleClient::frameReceived, this, &RemoteFileFetcher::onFrame);
    connect(client_, &VehicleClient::disconnectedFromPeer, this,
            &RemoteFileFetcher::onDisconnected);
  }
}

RemoteFileFetcher::~RemoteFileFetcher()
{
  // 析构时只清理，不触发回调：调用方（窗口）可能已经在析构半途。
  for (auto it = pending_.begin(); it != pending_.end(); ++it)
  {
    if (it.value()->timer != nullptr)
    {
      it.value()->timer->stop();
    }
    delete it.value();
  }
  pending_.clear();
  byRequest_.clear();
}

quint64 RemoteFileFetcher::fetch(const QString& path, qint64 maxBytes, Callback callback)
{
  const QString key = path.trimmed();
  const quint64 token = nextToken_++;

  if (client_ == nullptr)
  {
    callback(false, {}, errorCodeMessage(ErrorCode::Connection) + QStringLiteral(" 未连接车体"));
    return token;
  }
  if (key.isEmpty())
  {
    callback(false, {}, errorCodeMessage(ErrorCode::FilePath) + QStringLiteral(" 文件路径为空"));
    return token;
  }

  QByteArray cached;
  if (cache_.lookup(key, QDateTime::currentMSecsSinceEpoch(), &cached))
  {
    callback(true, cached, {});
    return token;
  }

  // 单飞：同一路径已在下载中，挂到同一个回调列表。
  for (auto it = pending_.begin(); it != pending_.end(); ++it)
  {
    if (it.value()->path == key)
    {
      it.value()->callbacks.append(callback);
      return it.key();
    }
  }

  auto* pending = new Pending;
  pending->path = key;
  pending->maxBytes = maxBytes;
  pending->startedAtMs = QDateTime::currentMSecsSinceEpoch();
  pending->requestId = static_cast<int>(nextRequestId());
  pending->callbacks.append(callback);

  pending->timer = new QTimer(this);
  pending->timer->setSingleShot(true);
  connect(pending->timer, &QTimer::timeout, this, [this, token]() {
    fail(token, errorCodeMessage(ErrorCode::Timeout) + QStringLiteral(" 等待车体响应超时"));
  });
  pending->timer->setInterval(protocol::ProtocolConfig::instance().requestTimeoutMs());

  pending_.insert(token, pending);
  byRequest_.insert(pending->requestId, token);
  requestChunk(token);
  return token;
}

void RemoteFileFetcher::requestChunk(quint64 token)
{
  const auto it = pending_.find(token);
  if (it == pending_.end())
  {
    return;
  }
  Pending* pending = it.value();
  pending->timer->start(protocol::ProtocolConfig::instance().requestTimeoutMs());

  // 窗口：同一 request_id + offset 区分响应；TCP 顺序无关，按 offset 重组。
  const int chunkBytes = protocol::ProtocolConfig::instance().fileChunkBytes();
  const int window = protocol::ProtocolConfig::instance().fileWindow();
  while (pending->inFlight < window &&
         (pending->total < 0 || pending->requestedUntil < pending->total))
  {
    const qint64 offset = pending->requestedUntil;
    pending->requestedUntil += chunkBytes;
    ++pending->inFlight;

    QJsonObject content;
    content.insert(QStringLiteral("request_id"), pending->requestId);
    content.insert(QStringLiteral("action"), QStringLiteral("read"));
    content.insert(QStringLiteral("path"), pending->path);
    content.insert(QStringLiteral("offset"), static_cast<double>(offset));
    content.insert(QStringLiteral("length"), chunkBytes);

    const QByteArray body = QJsonDocument(makeEnvelope(content)).toJson(QJsonDocument::Compact);
    QString error;
    if (!client_->sendFrameOnChannel(body, channelForPath(pending->path), &error))
    {
      fail(token, errorCodeMessage(ErrorCode::Connection) + QStringLiteral(" 发送失败：") + error);
      return;
    }
  }
}

void RemoteFileFetcher::onFrame(const QByteArray& body, quint16 reserved, int frameBytes)
{
  Q_UNUSED(reserved);
  Q_UNUSED(frameBytes);

  QJsonParseError parseError{};
  const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    return;
  }
  const QJsonObject object = document.object();
  if (object.value(QStringLiteral("op")).toString() != QStringLiteral("fs"))
  {
    return;
  }
  const QJsonObject content = object.value(QStringLiteral("content")).toObject();
  const QByteArray binary =
      QByteArray::fromBase64(content.value(QStringLiteral("data")).toString().toLatin1());
  onDecodedResponse(content, binary);
}

void RemoteFileFetcher::deliverDecodedResponse(const QJsonObject& content,
                                               const QByteArray& binary)
{
  onDecodedResponse(content, binary);
}

void RemoteFileFetcher::onDecodedResponse(const QJsonObject& content,
                                          const QByteArray& binary)
{
  const int requestId = content.value(QStringLiteral("request_id")).toInt(-1);
  const auto requestIt = byRequest_.constFind(requestId);
  if (requestIt == byRequest_.constEnd())
  {
    return;  // 不是本组件的请求（可能属于 RemoteVehicleFs）
  }
  const quint64 token = requestIt.value();
  const auto it = pending_.find(token);
  if (it == pending_.end())
  {
    return;
  }
  Pending* pending = it.value();
  pending->timer->stop();

  if (!content.value(QStringLiteral("ok")).toBool(false))
  {
    const QString code = content.value(QStringLiteral("error")).toString();
    const QString message = content.value(QStringLiteral("message")).toString();
    const int numeric = content.value(QStringLiteral("code")).toInt(0);
    const QString prefix = numeric > 0
                               ? QStringLiteral("[%1] ").arg(errorCodeText(
                                     static_cast<std::uint16_t>(numeric)))
                               : QString();
    fail(token, message.isEmpty() ? prefix + code
                                  : QStringLiteral("%1%2：%3").arg(prefix, code, message));
    return;
  }

  const QByteArray chunk = binary;
  const qint64 total = static_cast<qint64>(content.value(QStringLiteral("total")).toDouble(-1));
  const qint64 offset =
      static_cast<qint64>(content.value(QStringLiteral("offset")).toDouble(0));

  if (pending->inFlight > 0) --pending->inFlight;

  if (pending->maxBytes > 0 && total > pending->maxBytes)
  {
    fail(token, errorCodeMessage(ErrorCode::FileInterrupted) +
                    QStringLiteral(" 文件过大（%1 字节，超过上限 %2 字节）")
                        .arg(total)
                        .arg(pending->maxBytes));
    return;
  }

  if (total >= 0) pending->total = total;
  if (!chunk.isEmpty()) pending->chunks.insert(offset, chunk);

  while (pending->chunks.contains(pending->nextOffset))
  {
    const QByteArray piece = pending->chunks.take(pending->nextOffset);
    pending->data.append(piece);
    pending->nextOffset += piece.size();
  }

  if (pending->total >= 0 && pending->nextOffset >= pending->total)
  {
    finish(token);
    return;
  }
  if (chunk.isEmpty() && (pending->total < 0 || pending->nextOffset < pending->total))
  {
    fail(token, errorCodeMessage(ErrorCode::FileInterrupted) +
                    QStringLiteral(" 文件在读取过程中变化"));
    return;
  }
  if (QDateTime::currentMSecsSinceEpoch() - pending->startedAtMs >
      protocol::ProtocolConfig::instance().totalTimeoutMs())
  {
    fail(token, errorCodeMessage(ErrorCode::Timeout) + QStringLiteral(" 读取超时"));
    return;
  }
  requestChunk(token);
}

void RemoteFileFetcher::finish(quint64 token)
{
  const auto it = pending_.find(token);
  if (it == pending_.end())
  {
    return;
  }
  Pending* pending = it.value();
  pending->timer->stop();

  cache_.insert(pending->path, pending->data, QDateTime::currentMSecsSinceEpoch());
  const QByteArray data = pending->data;
  const QList<Callback> callbacks = pending->callbacks;
  destroyPending(token);
  for (const auto& callback : callbacks)
  {
    callback(true, data, {});
  }
}

void RemoteFileFetcher::fail(quint64 token, const QString& error)
{
  const auto it = pending_.find(token);
  if (it == pending_.end())
  {
    return;
  }
  const QList<Callback> callbacks = it.value()->callbacks;
  destroyPending(token);
  for (const auto& callback : callbacks)
  {
    callback(false, {}, error);
  }
}

void RemoteFileFetcher::destroyPending(quint64 token)
{
  const auto it = pending_.find(token);
  if (it == pending_.end())
  {
    return;
  }
  Pending* pending = it.value();
  if (pending->timer != nullptr)
  {
    pending->timer->stop();
    pending->timer->deleteLater();
  }
  byRequest_.remove(pending->requestId);
  pending_.erase(it);
  delete pending;
}

void RemoteFileFetcher::cancelAll()
{
  QList<quint64> tokens;
  tokens.reserve(pending_.size());
  for (auto it = pending_.begin(); it != pending_.end(); ++it)
  {
    tokens.append(it.key());
  }
  for (const quint64 token : tokens)
  {
    fail(token, errorCodeMessage(ErrorCode::FileInterrupted) + QStringLiteral(" 已取消"));
  }
}

void RemoteFileFetcher::onDisconnected()
{
  QList<quint64> tokens;
  tokens.reserve(pending_.size());
  for (auto it = pending_.begin(); it != pending_.end(); ++it)
  {
    tokens.append(it.key());
  }
  for (const quint64 token : tokens)
  {
    fail(token, errorCodeMessage(ErrorCode::FileInterrupted) + QStringLiteral(" 连接已断开"));
  }
}

}  // namespace protocol
}  // namespace ant_ui
