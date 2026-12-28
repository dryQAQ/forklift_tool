#include "forklift_nav_deploy/bus/perception_bridge.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QUuid>

#include <cmath>

namespace forklift_nav {
namespace bus {
namespace {

constexpr int kControlProtocol = 1;
constexpr int kModelSchema = 2;
constexpr int kMaxFrameBytes = 60 * 1024;
constexpr int kMaxAssemblyBytes = 4 * 1024 * 1024;
constexpr int kMaxParts = 256;
constexpr int kChunkBytes = 30000;
// 感知控制 JSON（hello/读写/事件）默认走通道 2，避开通道 1 的高频话题流；
// 兼容旧客户端仍接受通道 1 的控制，显示会话（display.* 与点云）固定走通道 3。
constexpr int kPerceptionControlChannel = 2;
// 兼容旧 ant_ui：通道 1 的感知控制仍接受（新客户端优先走通道 2）。
constexpr int kPerceptionLegacyControlChannel = 1;
constexpr int kPerceptionDisplayChannel = 3;

QString rpcTopic() { return QStringLiteral("/ant_ui/perception/rpc"); }
QString eventTopic() { return QStringLiteral("/ant_ui/perception/event"); }

bool integer(const QJsonValue& value, int* out)
{
  if (!value.isDouble()) return false;
  const double number = value.toDouble();
  if (!std::isfinite(number) || number < 0.0 || number > 2147483647.0 ||
      std::floor(number) != number)
    return false;
  *out = static_cast<int>(number);
  return true;
}

QJsonObject wrap(const QJsonObject& content)
{
  const bool event = content.value(QStringLiteral("kind")).toString() == QStringLiteral("event");
  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), event ? eventTopic() : rpcTopic());
  // 感知控制帧走通用订阅 op=subscribe，靠专用 topic 与普通话题订阅区分。
  envelope.insert(QStringLiteral("op"), QStringLiteral("subscribe"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/Perception"));
  envelope.insert(QStringLiteral("content"), content);
  return envelope;
}

QByteArray compact(const QJsonObject& object)
{
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

}  // namespace

PerceptionBridge::PerceptionBridge(PerceptionBackend* backend) : backend_(backend) {}

void PerceptionBridge::setBackend(PerceptionBackend* backend) { backend_ = backend; }
void PerceptionBridge::setSender(Sender sender) { sender_ = std::move(sender); }
void PerceptionBridge::setEnabled(bool enabled)
{
  enabled_ = enabled;
  if (!enabled_)
  {
    if (backend_ != nullptr)
    {
      for (auto it = sessions_.constBegin(); it != sessions_.constEnd(); ++it)
        backend_->connectionClosed(it.key());
      for (auto it = displayTokens_.constBegin(); it != displayTokens_.constEnd(); ++it)
        backend_->connectionClosed(it.key());
    }
    sessions_.clear();
    tokenSessions_.clear();
    displayTokens_.clear();
    pending_.clear();
    parts_.clear();
  }
}

bool PerceptionBridge::enabled() const { return isReady(); }

bool PerceptionBridge::isReady() const
{
  return enabled_ && backend_ != nullptr && backend_->ready();
}

QString PerceptionBridge::pendingKey(quint64 connId, const QString& id)
{
  return QString::number(connId) + QLatin1Char('/') + id;
}

void PerceptionBridge::handleFrame(quint64 connId, int channel, const QJsonObject& envelope)
{
  if (!isReady() || !sender_) return;
  const QString op = envelope.value(QStringLiteral("op")).toString();
  // 新版客户端用 op=subscribe；旧版 op=perception 继续接受。
  if (op != QStringLiteral("subscribe") && op != QStringLiteral("perception")) return;
  const QString topic = envelope.value(QStringLiteral("topic")).toString();
  if (topic != rpcTopic() && topic != eventTopic()) return;
  const QJsonValue contentValue = envelope.value(QStringLiteral("content"));
  if (!contentValue.isObject()) return;
  QJsonObject content = contentValue.toObject();
  int protocol = 0;
  if (!integer(content.value(QStringLiteral("protocol")), &protocol) ||
      protocol != kControlProtocol)
  {
    const QString id = content.value(QStringLiteral("id")).toString();
    if (!id.isEmpty()) sendError(connId, channel, id, QStringLiteral("protocol-mismatch"),
                                 QStringLiteral("感知协议版本不匹配"));
    return;
  }
  if (content.value(QStringLiteral("kind")).toString() == QStringLiteral("chunk"))
  {
    QJsonObject complete;
    QString error;
    if (!handleChunk(connId, content, &complete))
    {
      const QString id = content.value(QStringLiteral("id")).toString();
      if (!id.isEmpty())
        sendError(connId, channel, id, QStringLiteral("chunk-invalid"),
                  QStringLiteral("感知分片校验失败"));
      return;
    }
    if (complete.isEmpty()) return;
    content = complete;
  }
  if (content.value(QStringLiteral("kind")).toString() != QStringLiteral("request")) return;
  handleRequest(connId, channel, content);
}

void PerceptionBridge::handleRequest(quint64 connId, int channel, const QJsonObject& content)
{
  const QString id = content.value(QStringLiteral("id")).toString();
  const QString method = content.value(QStringLiteral("method")).toString();
  const QJsonObject params = content.value(QStringLiteral("params")).toObject();
  if (id.isEmpty() || method.isEmpty()) return;
  const bool controlChannel = channel == kPerceptionControlChannel ||
                              channel == kPerceptionLegacyControlChannel;
  if (method == QStringLiteral("hello"))
  {
    if (!controlChannel)
    {
      sendError(connId, channel, id, QStringLiteral("wrong-channel"),
                QStringLiteral("hello 只能通过通道 1 或 2 发送"));
      return;
    }
    handleHello(connId, channel, id, params);
    return;
  }

  const bool displayMethod = method.startsWith(QStringLiteral("display."));
  if (controlChannel)
  {
    if (displayMethod)
    {
      sendError(connId, channel, id, QStringLiteral("wrong-channel"),
                QStringLiteral("显示会话必须从通道 3 发起"));
      return;
    }
    if (!sessions_.contains(connId) || !sessions_[connId].helloDone)
    {
      sendError(connId, channel, id, QStringLiteral("handshake-required"),
                QStringLiteral("会话尚未完成 hello 握手"));
      return;
    }
  }
  else if (channel == kPerceptionDisplayChannel)
  {
    if (!displayMethod)
    {
      sendError(connId, channel, id, QStringLiteral("wrong-channel"),
                QStringLiteral("通道 3 只接受 display.* 请求"));
      return;
    }
    const QString token = params.value(QStringLiteral("channel_token")).toString();
    const auto tokenIt = tokenSessions_.constFind(token);
    if (token.isEmpty() || tokenIt == tokenSessions_.constEnd() ||
        !sessions_.contains(tokenIt.value()) || !sessions_[tokenIt.value()].helloDone)
    {
      sendError(connId, channel, id, QStringLiteral("display-token-invalid"),
                QStringLiteral("显示通道令牌无效或会话已断开"));
      return;
    }
    const auto bound = displayTokens_.constFind(connId);
    if (bound != displayTokens_.constEnd() && bound.value() != token)
    {
      sendError(connId, channel, id, QStringLiteral("display-session-conflict"),
                QStringLiteral("该通道已绑定其他显示会话令牌"));
      return;
    }
    displayTokens_.insert(connId, token);
  }
  else
  {
    sendError(connId, channel, id, QStringLiteral("wrong-channel"),
              QStringLiteral("感知控制只能通过通道 1 或 2 发送，显示会话只能通过通道 3 发起"));
    return;
  }

  const QString key = pendingKey(connId, id);
  if (pending_.contains(key))
  {
    sendError(connId, channel, id, QStringLiteral("duplicate-request"),
              QStringLiteral("相同 request id 仍在处理中"), true);
    return;
  }
  pending_.insert(key, Pending{channel});
  if (backend_ != nullptr)
  {
    PerceptionRequest request;
    request.connId = connId;
    request.channel = channel;
    request.id = id;
    request.method = method;
    request.params = params;
    backend_->request(request);
  }
  else
  {
    fail(connId, id, QStringLiteral("bridge-not-ready"), QStringLiteral("感知桥接未就绪"));
  }
}

void PerceptionBridge::handleHello(quint64 connId, int channel, const QString& id,
                                   const QJsonObject&)
{
  if (!isReady() || backend_ == nullptr)
  {
    sendError(connId, channel, id, QStringLiteral("bridge-not-ready"),
              QStringLiteral("车端感知桥接尚未就绪"));
    return;
  }
  Session& session = sessions_[connId];
  if (!session.helloDone)
  {
    QJsonObject hello = backend_->helloResult();
    const int protocol = hello.value(QStringLiteral("protocol")).toInt(0);
    const int schema = hello.value(QStringLiteral("model_schema")).toInt(0);
    if (protocol != kControlProtocol || schema != kModelSchema)
    {
      sendError(connId, channel, id, QStringLiteral("backend-contract"),
                QStringLiteral("车端适配器 hello 契约无效"));
      return;
    }
    session.token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    session.helloDone = true;
    session.controlChannel = channel;
    tokenSessions_.insert(session.token, connId);
    hello.insert(QStringLiteral("channel_token"), session.token);
    sendResponse(connId, channel, id, hello);
    return;
  }

  // 同一控制连接上的重复 hello 返回同一个令牌，不能把已绑定的通道 3 连接断掉。
  QJsonObject hello = backend_->helloResult();
  hello.insert(QStringLiteral("channel_token"), session.token);
  sendResponse(connId, channel, id, hello);
}

bool PerceptionBridge::handleChunk(quint64 connId, const QJsonObject& content,
                                   QJsonObject* complete)
{
  *complete = QJsonObject();
  const QString id = content.value(QStringLiteral("id")).toString();
  int index = -1;
  int count = 0;
  int totalBytes = 0;
  if (id.isEmpty() ||
      !integer(content.value(QStringLiteral("index")), &index) ||
      !integer(content.value(QStringLiteral("count")), &count) ||
      !integer(content.value(QStringLiteral("total_bytes")), &totalBytes) ||
      count <= 0 || count > kMaxParts || index < 0 || index >= count ||
      totalBytes <= 0 || totalBytes > kMaxAssemblyBytes)
    return false;

  const QString sha = content.value(QStringLiteral("sha256")).toString();
  const QString kind = content.value(QStringLiteral("inner_kind")).toString();
  const QJsonValue data = content.value(QStringLiteral("data"));
  if (sha.size() != 64 || !data.isString()) return false;
  const QByteArray encoded = data.toString().toLatin1();
  const QByteArray piece = QByteArray::fromBase64(encoded);
  if (piece.toBase64() != encoded || piece.size() > kMaxAssemblyBytes) return false;

  Part& part = parts_[connId];
  if (part.count == 0)
  {
    part.sha256 = sha;
    part.totalBytes = static_cast<quint64>(totalBytes);
    part.count = count;
    part.innerKind = kind;
    part.chunks.resize(count);
    part.received.fill(false, count);
    part.receivedCount = 0;
  }
  if (part.sha256 != sha || part.totalBytes != static_cast<quint64>(totalBytes) ||
      part.count != count || part.innerKind != kind || part.received.at(index))
  {
    parts_.remove(connId);
    return false;
  }
  part.chunks[index] = piece;
  part.received[index] = true;
  ++part.receivedCount;
  if (part.receivedCount < count) return true;  // complete 保持为空，表示还需要分片

  QByteArray raw;
  raw.reserve(totalBytes);
  for (const QByteArray& chunk : part.chunks) raw.append(chunk);
  const QString actual =
      QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex());
  if (raw.size() != totalBytes || actual != part.sha256)
  {
    parts_.remove(connId);
    return false;
  }
  QJsonParseError parseError{};
  const QJsonDocument document = QJsonDocument::fromJson(raw, &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    parts_.remove(connId);
    return false;
  }
  QJsonObject assembled = document.object();
  assembled.insert(QStringLiteral("kind"), part.innerKind);
  assembled.insert(QStringLiteral("protocol"), kControlProtocol);
  assembled.insert(QStringLiteral("id"), id);
  parts_.remove(connId);
  *complete = assembled;
  return true;
}

void PerceptionBridge::sendSimple(quint64 connId, int channel, const QJsonObject& content)
{
  if (!sender_) return;
  sender_(connId, channel, compact(wrap(content)));
}

void PerceptionBridge::sendContent(quint64 connId, int channel, const QJsonObject& content)
{
  if (!sender_) return;
  const QByteArray outer = compact(wrap(content));
  if (outer.size() <= kMaxFrameBytes)
  {
    sender_(connId, channel, outer);
    return;
  }
  const QByteArray raw = compact(content);
  if (raw.size() > kMaxAssemblyBytes) return;
  const QString transferId = content.value(QStringLiteral("id")).toString().isEmpty()
                                 ? QStringLiteral("txn-") + QUuid::createUuid().toString(
                                                                 QUuid::WithoutBraces)
                                 : content.value(QStringLiteral("id")).toString();
  const QString digest =
      QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex());
  const int count = (raw.size() + kChunkBytes - 1) / kChunkBytes;
  if (count > kMaxParts) return;
  for (int index = 0; index < count; ++index)
  {
    QJsonObject chunk;
    chunk.insert(QStringLiteral("kind"), QStringLiteral("chunk"));
    chunk.insert(QStringLiteral("protocol"), kControlProtocol);
    chunk.insert(QStringLiteral("id"), transferId);
    chunk.insert(QStringLiteral("index"), index);
    chunk.insert(QStringLiteral("count"), count);
    chunk.insert(QStringLiteral("total_bytes"), raw.size());
    chunk.insert(QStringLiteral("sha256"), digest);
    chunk.insert(QStringLiteral("inner_kind"),
                 content.value(QStringLiteral("kind")).toString());
    chunk.insert(QStringLiteral("data"),
                 QString::fromLatin1(raw.mid(index * kChunkBytes, kChunkBytes).toBase64()));
    sendSimple(connId, channel, chunk);
  }
}

void PerceptionBridge::sendResponse(quint64 connId, int channel, const QString& id,
                                    const QJsonValue& result)
{
  QJsonObject content;
  content.insert(QStringLiteral("kind"), QStringLiteral("response"));
  content.insert(QStringLiteral("protocol"), kControlProtocol);
  content.insert(QStringLiteral("id"), id);
  content.insert(QStringLiteral("ok"), true);
  content.insert(QStringLiteral("result"), result);
  sendContent(connId, channel, content);
}

void PerceptionBridge::sendError(quint64 connId, int channel, const QString& id,
                                 const QString& code, const QString& message, bool retryable)
{
  QJsonObject error;
  error.insert(QStringLiteral("code"), code);
  error.insert(QStringLiteral("message"), message);
  error.insert(QStringLiteral("retryable"), retryable);
  QJsonObject content;
  content.insert(QStringLiteral("kind"), QStringLiteral("response"));
  content.insert(QStringLiteral("protocol"), kControlProtocol);
  content.insert(QStringLiteral("id"), id);
  content.insert(QStringLiteral("ok"), false);
  content.insert(QStringLiteral("error"), error);
  sendContent(connId, channel, content);
}

void PerceptionBridge::complete(quint64 connId, const QString& id, const QJsonValue& result)
{
  const QString key = pendingKey(connId, id);
  const auto it = pending_.find(key);
  if (it == pending_.end()) return;
  const int channel = it.value().channel;
  pending_.erase(it);
  sendResponse(connId, channel, id, result);
}

void PerceptionBridge::fail(quint64 connId, const QString& id, const QString& code,
                            const QString& message, bool retryable)
{
  const QString key = pendingKey(connId, id);
  const auto it = pending_.find(key);
  if (it == pending_.end()) return;
  const int channel = it.value().channel;
  pending_.erase(it);
  sendError(connId, channel, id, code, message, retryable);
}

void PerceptionBridge::sendEvent(quint64 connId, const QJsonObject& event)
{
  const auto session = sessions_.constFind(connId);
  if (session == sessions_.constEnd() || !session.value().helloDone) return;
  QJsonObject content = event;
  content.insert(QStringLiteral("kind"), QStringLiteral("event"));
  content.insert(QStringLiteral("protocol"), kControlProtocol);
  if (!content.contains(QStringLiteral("type"))) return;
  // 事件沿该会话完成 hello 的控制通道发送（通道 2，或旧客户端的通道 1）。
  sendContent(connId, session.value().controlChannel, content);
}

void PerceptionBridge::broadcastEvent(const QJsonObject& event)
{
  for (auto it = sessions_.constBegin(); it != sessions_.constEnd(); ++it)
  {
    if (it.value().helloDone) sendEvent(it.key(), event);
  }
}

bool PerceptionBridge::sendCloud(quint64 connId, const QByteArray& body)
{
  if (!isReady() || !sender_ || !displayTokens_.contains(connId)) return false;
  sender_(connId, 3, body);
  return true;
}

void PerceptionBridge::connectionClosed(quint64 connId)
{
  for (auto it = pending_.begin(); it != pending_.end();)
  {
    if (it.key().startsWith(QString::number(connId) + QLatin1Char('/')))
      it = pending_.erase(it);
    else
      ++it;
  }
  parts_.remove(connId);
  displayTokens_.remove(connId);
  QVector<quint64> orphanedDisplays;
  const auto session = sessions_.find(connId);
  if (session != sessions_.end())
  {
    const QString token = session.value().token;
    sessions_.erase(session);
    if (!token.isEmpty())
    {
      tokenSessions_.remove(token);
      for (auto it = displayTokens_.begin(); it != displayTokens_.end();)
      {
        if (it.value() == token)
        {
          orphanedDisplays.append(it.key());
          it = displayTokens_.erase(it);
        }
        else
          ++it;
      }
    }
  }
  if (backend_ != nullptr)
  {
    backend_->connectionClosed(connId);
    for (quint64 displayConn : orphanedDisplays)
      backend_->connectionClosed(displayConn);
  }
}

}  // namespace bus
}  // namespace forklift_nav
