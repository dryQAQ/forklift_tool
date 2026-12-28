#include "ant_ui/perception/perception_protocol.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QUuid>

#include <cmath>
#include <cstring>

namespace ant_ui
{
namespace perception
{

const char kPerceptionCapability[] = "perception-console";
const char kPerceptionRpcTopic[] = "/ant_ui/perception/rpc";
const char kPerceptionEventTopic[] = "/ant_ui/perception/event";

namespace
{

const char kCloudMagic[8] = {'A', 'N', 'T', 'P', 'C', '1', '\r', '\n'};
constexpr int kMaxCloudBodyBytes = 4 * 1024 * 1024;

bool protocolError(QString* error, const QString& message)
{
  if (error != nullptr)
  {
    *error = message;
  }
  return false;
}

QJsonDocument compactDocument(const QJsonObject& object)
{
  return QJsonDocument(object);
}

bool nonNegativeInteger(const QJsonValue& value, int* out)
{
  if (!value.isDouble())
  {
    return false;
  }
  const double number = value.toDouble();
  if (!std::isfinite(number) || number < 0.0 || std::floor(number) != number ||
      number > 2147483647.0)
  {
    return false;
  }
  *out = static_cast<int>(number);
  return true;
}

bool readMetaString(const QJsonObject& meta, const QString& key, QString* out)
{
  const QJsonValue value = meta.value(key);
  if (!value.isString())
  {
    return false;
  }
  *out = value.toString();
  return true;
}

}  // namespace

QString newRequestId()
{
  return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool pongAdvertisesPerception(const QJsonObject& pongContent)
{
  const QJsonArray capabilities = pongContent.value(QStringLiteral("capabilities")).toArray();
  for (const QJsonValue& value : capabilities)
  {
    if (value.toString() == QString::fromLatin1(kPerceptionCapability))
    {
      return true;
    }
  }
  return false;
}

QJsonObject helloParams()
{
  QJsonArray features;
  features.append(QStringLiteral("runtime-read"));
  features.append(QStringLiteral("runtime-write"));
  features.append(QStringLiteral("cloud-preview"));
  features.append(QStringLiteral("local-training"));
  QJsonObject params;
  params.insert(QStringLiteral("protocol"), kPerceptionProtocol);
  params.insert(QStringLiteral("model_schema"), kPerceptionModelSchema);
  params.insert(QStringLiteral("client"), QStringLiteral("ant_ui"));
  params.insert(QStringLiteral("features"), features);
  return params;
}

bool parseHelloResult(const QJsonObject& result, HelloInfo* info, QString* error)
{
  if (info == nullptr)
  {
    return protocolError(error, QStringLiteral("内部错误：hello 输出为空"));
  }
  HelloInfo parsed;
  const QJsonValue protocolValue = result.value(QStringLiteral("protocol"));
  if (!protocolValue.isDouble() ||
      static_cast<int>(protocolValue.toDouble()) != kPerceptionProtocol)
  {
    return protocolError(error, QStringLiteral("感知协议版本不匹配，需要更新客户端或车端网关"));
  }
  parsed.protocol = kPerceptionProtocol;
  const QJsonValue schemaValue = result.value(QStringLiteral("model_schema"));
  if (!schemaValue.isDouble() ||
      static_cast<int>(schemaValue.toDouble()) != kPerceptionModelSchema)
  {
    return protocolError(error, QStringLiteral("车端配置 schema 与本客户端不兼容，已禁止编辑"));
  }
  parsed.modelSchema = kPerceptionModelSchema;
  parsed.gatewayVersion = result.value(QStringLiteral("gateway_version")).toString();
  parsed.channelToken = result.value(QStringLiteral("channel_token")).toString();
  const QJsonValue featuresValue = result.value(QStringLiteral("features"));
  if (!featuresValue.isArray())
  {
    return protocolError(error, QStringLiteral("hello 响应缺少 features 数组"));
  }
  const QJsonArray features = featuresValue.toArray();
  for (const QJsonValue& value : features)
  {
    if (value.isString())
    {
      parsed.features.append(value.toString());
    }
  }
  parsed.runtimeWrites = parsed.features.contains(QStringLiteral("runtime-write"));
  parsed.cloudPreview = parsed.features.contains(QStringLiteral("cloud-preview"));
  parsed.adminSession = parsed.features.contains(QStringLiteral("admin-session"));
  if (parsed.cloudPreview && parsed.channelToken.isEmpty())
  {
    return protocolError(error,
                         QStringLiteral("hello 声明了点云预览但缺少 channel_token，无法安全绑定通道 3"));
  }
  const QJsonValue displayValue = result.value(QStringLiteral("display"));
  if (!displayValue.isUndefined() && !displayValue.isNull())
  {
    QString displayError;
    if (!displaySettingsFromJson(displayValue, &parsed.display, &displayError))
    {
      return protocolError(error, QStringLiteral("显示参数无效：%1").arg(displayError));
    }
  }
  *info = parsed;
  return true;
}

QJsonObject makeRequestContent(const QString& id, const QString& method,
                               const QJsonObject& params)
{
  QJsonObject content;
  content.insert(QStringLiteral("kind"), QStringLiteral("request"));
  content.insert(QStringLiteral("protocol"), kPerceptionProtocol);
  content.insert(QStringLiteral("id"), id);
  content.insert(QStringLiteral("method"), method);
  content.insert(QStringLiteral("params"), params);
  return content;
}

QJsonObject makeResponseContent(const QString& id, const QJsonValue& result)
{
  QJsonObject content;
  content.insert(QStringLiteral("kind"), QStringLiteral("response"));
  content.insert(QStringLiteral("protocol"), kPerceptionProtocol);
  content.insert(QStringLiteral("id"), id);
  content.insert(QStringLiteral("ok"), true);
  content.insert(QStringLiteral("result"), result);
  return content;
}

QJsonObject makeErrorContent(const QString& id, const QString& code, const QString& message,
                             bool retryable)
{
  QJsonObject error;
  error.insert(QStringLiteral("code"), code);
  error.insert(QStringLiteral("message"), message);
  error.insert(QStringLiteral("retryable"), retryable);
  QJsonObject content;
  content.insert(QStringLiteral("kind"), QStringLiteral("response"));
  content.insert(QStringLiteral("protocol"), kPerceptionProtocol);
  content.insert(QStringLiteral("id"), id);
  content.insert(QStringLiteral("ok"), false);
  content.insert(QStringLiteral("error"), error);
  return content;
}

QJsonObject wrapPerceptionEnvelope(const QJsonObject& content)
{
  const bool event = content.value(QStringLiteral("kind")).toString() == QStringLiteral("event");
  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"),
                  QString::fromLatin1(event ? kPerceptionEventTopic : kPerceptionRpcTopic));
  // 感知控制帧走通用订阅 op=subscribe，靠专用 topic 与普通话题订阅区分。
  envelope.insert(QStringLiteral("op"), QStringLiteral("subscribe"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/Perception"));
  envelope.insert(QStringLiteral("content"), content);
  return envelope;
}

bool extractPerceptionContent(const QJsonObject& envelope, QJsonObject* content, QString* error)
{
  const QString op = envelope.value(QStringLiteral("op")).toString();
  // 兼容旧版：以前感知控制帧用 op=perception，新帧改为 subscribe。
  if (op != QStringLiteral("subscribe") && op != QStringLiteral("perception"))
  {
    return protocolError(error, QStringLiteral("不是感知控制帧"));
  }
  const QString topic = envelope.value(QStringLiteral("topic")).toString();
  if (topic != QString::fromLatin1(kPerceptionRpcTopic) &&
      topic != QString::fromLatin1(kPerceptionEventTopic))
  {
    return protocolError(error, QStringLiteral("未知感知入口：%1").arg(topic));
  }
  const QJsonValue value = envelope.value(QStringLiteral("content"));
  if (!value.isObject())
  {
    return protocolError(error, QStringLiteral("感知帧缺少 object content"));
  }
  if (content != nullptr)
  {
    *content = value.toObject();
  }
  return true;
}

bool isChunkContent(const QJsonObject& content)
{
  return content.value(QStringLiteral("kind")).toString() == QStringLiteral("chunk");
}

bool encodeContentFrames(const QJsonObject& content, QVector<QByteArray>* frames,
                         QString* error, int maxFrameBytes)
{
  if (frames == nullptr)
  {
    return protocolError(error, QStringLiteral("内部错误：帧输出为空"));
  }
  frames->clear();
  if (maxFrameBytes < 2048 || maxFrameBytes > kMaxRpcBodyBytes)
  {
    return protocolError(error, QStringLiteral("实时控制帧上限必须在 2048–%1 字节之间")
                                    .arg(kMaxRpcBodyBytes));
  }
  const QByteArray direct =
      compactDocument(wrapPerceptionEnvelope(content)).toJson(QJsonDocument::Compact);
  if (direct.size() <= maxFrameBytes)
  {
    frames->append(direct);
    return true;
  }

  const QByteArray raw =
      compactDocument(content).toJson(QJsonDocument::Compact);
  if (raw.size() > kMaxAssemblyBytes)
  {
    return protocolError(error, QStringLiteral("感知消息超过 %1 字节总上限")
                                    .arg(kMaxAssemblyBytes));
  }
  const QString digest =
      QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex());
  QString transferId = content.value(QStringLiteral("id")).toString();
  if (transferId.isEmpty())
  {
    transferId = QStringLiteral("transfer-") + newRequestId();
  }
  const QString innerKind = content.value(QStringLiteral("kind")).toString();

  // Base64 把每 3 字节变成 4 字符，并给 envelope 留出固定余量。先取保守
  // 的块大小，再按实际序列化后的帧大小收缩，保证调用方给的上限是硬上限。
  int rawChunkBytes = qMax(256, (maxFrameBytes - 1536) * 3 / 4);
  QVector<QByteArray> chunkFrames;
  for (int attempt = 0; attempt < 20; ++attempt)
  {
    const int count = (raw.size() + rawChunkBytes - 1) / rawChunkBytes;
    if (count <= 0 || count > kMaxAssemblyParts)
    {
      return protocolError(error, QStringLiteral("感知消息分片数量超过 %1")
                                      .arg(kMaxAssemblyParts));
    }
    chunkFrames.clear();
    chunkFrames.reserve(count);
    bool tooLarge = false;
    for (int index = 0; index < count; ++index)
    {
      const QByteArray part = raw.mid(index * rawChunkBytes, rawChunkBytes);
      QJsonObject chunk;
      chunk.insert(QStringLiteral("kind"), QStringLiteral("chunk"));
      chunk.insert(QStringLiteral("protocol"), kPerceptionProtocol);
      chunk.insert(QStringLiteral("id"), transferId);
      chunk.insert(QStringLiteral("index"), index);
      chunk.insert(QStringLiteral("count"), count);
      chunk.insert(QStringLiteral("total_bytes"), raw.size());
      chunk.insert(QStringLiteral("sha256"), digest);
      chunk.insert(QStringLiteral("inner_kind"), innerKind);
      chunk.insert(QStringLiteral("data"), QString::fromLatin1(part.toBase64()));
      const QByteArray frame =
          compactDocument(wrapPerceptionEnvelope(chunk)).toJson(QJsonDocument::Compact);
      if (frame.size() > maxFrameBytes)
      {
        tooLarge = true;
        break;
      }
      chunkFrames.append(frame);
    }
    if (!tooLarge)
    {
      *frames = chunkFrames;
      return true;
    }
    rawChunkBytes = rawChunkBytes * 4 / 5;
    if (rawChunkBytes < 256)
    {
      break;
    }
  }
  return protocolError(error, QStringLiteral("无法在实时帧上限内安全分片该消息"));
}

ChunkAssembler::Result ChunkAssembler::accept(const QJsonObject& content, QJsonObject* complete,
                                              QString* error)
{
  if (complete == nullptr)
  {
    protocolError(error, QStringLiteral("内部错误：重组输出为空"));
    return Result::Error;
  }
  if (!isChunkContent(content))
  {
    *complete = content;
    if (error != nullptr)
    {
      error->clear();
    }
    return Result::Complete;
  }

  const QString id = content.value(QStringLiteral("id")).toString();
  int index = -1;
  int count = 0;
  int totalBytes = 0;
  const QJsonValue indexValue = content.value(QStringLiteral("index"));
  const QJsonValue countValue = content.value(QStringLiteral("count"));
  const QJsonValue totalValue = content.value(QStringLiteral("total_bytes"));
  if (id.isEmpty() || !nonNegativeInteger(indexValue, &index) ||
      !nonNegativeInteger(countValue, &count) || !nonNegativeInteger(totalValue, &totalBytes) ||
      count <= 0 || count > kMaxAssemblyParts || index >= count || totalBytes <= 0 ||
      totalBytes > kMaxAssemblyBytes)
  {
    protocolError(error, QStringLiteral("分片元数据无效"));
    return Result::Error;
  }
  const QString sha = content.value(QStringLiteral("sha256")).toString();
  const QString innerKind = content.value(QStringLiteral("inner_kind")).toString();
  const QJsonValue dataValue = content.value(QStringLiteral("data"));
  if (sha.size() != 64 || !dataValue.isString())
  {
    protocolError(error, QStringLiteral("分片缺少摘要或数据"));
    return Result::Error;
  }
  const QByteArray encoded = dataValue.toString().toLatin1();
  const QByteArray chunk = QByteArray::fromBase64(encoded);
  if (chunk.size() > kMaxAssemblyBytes || chunk.toBase64() != encoded)
  {
    protocolError(error, QStringLiteral("分片 base64 数据无效"));
    return Result::Error;
  }

  if (!parts_.contains(id))
  {
    if (parts_.size() >= 16)
    {
      protocolError(error, QStringLiteral("同时进行的感知分片传输过多"));
      return Result::Error;
    }
    Part fresh;
    fresh.sha256 = sha;
    fresh.totalBytes = static_cast<quint64>(totalBytes);
    fresh.count = count;
    fresh.innerKind = innerKind;
    fresh.chunks.resize(count);
    fresh.received.fill(false, count);
    parts_.insert(id, fresh);
  }
  Part& part = parts_[id];
  if (part.sha256 != sha || part.totalBytes != static_cast<quint64>(totalBytes) ||
      part.count != count || part.innerKind != innerKind)
  {
    parts_.remove(id);
    protocolError(error, QStringLiteral("同一分片传输的元数据前后不一致"));
    return Result::Error;
  }
  if (part.received.at(index))
  {
    parts_.remove(id);
    protocolError(error, QStringLiteral("分片 %1 重复到达").arg(index));
    return Result::Error;
  }
  part.chunks[index] = chunk;
  part.received[index] = true;
  ++part.receivedCount;
  if (part.receivedCount < part.count)
  {
    if (error != nullptr)
    {
      error->clear();
    }
    return Result::NeedMore;
  }

  QByteArray raw;
  raw.reserve(totalBytes);
  for (const QByteArray& piece : part.chunks)
  {
    raw.append(piece);
  }
  const QString actualSha =
      QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex());
  if (raw.size() != totalBytes || actualSha != part.sha256)
  {
    parts_.remove(id);
    protocolError(error, QStringLiteral("感知分片重组后的长度或摘要不匹配"));
    return Result::Error;
  }
  QJsonParseError parseError{};
  const QJsonDocument document = QJsonDocument::fromJson(raw, &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    parts_.remove(id);
    protocolError(error, QStringLiteral("重组后的感知消息不是有效 JSON object"));
    return Result::Error;
  }
  QJsonObject assembled = document.object();
  assembled.insert(QStringLiteral("kind"), part.innerKind);
  assembled.insert(QStringLiteral("protocol"), kPerceptionProtocol);
  assembled.insert(QStringLiteral("id"), id);
  parts_.remove(id);
  *complete = assembled;
  if (error != nullptr)
  {
    error->clear();
  }
  return Result::Complete;
}

void ChunkAssembler::clear()
{
  parts_.clear();
}

bool looksLikeCloudFrame(const QByteArray& body)
{
  return body.size() >= 8 && std::memcmp(body.constData(), kCloudMagic, 8) == 0;
}

bool encodeCloudPacket(const CloudPacket& packet, QByteArray* body, QString* error)
{
  if (body == nullptr)
  {
    return protocolError(error, QStringLiteral("内部错误：点云输出为空"));
  }
  if (packet.protocol != kCloudProtocolVersion)
  {
    return protocolError(error, QStringLiteral("点云帧协议版本无效"));
  }
  if (packet.sessionId.isEmpty() || packet.displayGeneration.isEmpty())
  {
    return protocolError(error, QStringLiteral("点云帧缺少显示会话或代次"));
  }
  const int kind = static_cast<int>(packet.kind);
  if (kind != static_cast<int>(CloudKind::Intrusion) &&
      kind != static_cast<int>(CloudKind::Calibration))
  {
    return protocolError(error, QStringLiteral("未知点云显示类型"));
  }
  if (packet.points.size() > kMaxCloudPoints || packet.validForMs <= 0 ||
      packet.validForMs > 600000)
  {
    return protocolError(error, QStringLiteral("点云帧点数或有效期超出允许范围"));
  }
  for (const Point3f& point : packet.points)
  {
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
    {
      return protocolError(error, QStringLiteral("点云包含非有限坐标，已拒绝"));
    }
  }

  QJsonObject meta;
  meta.insert(QStringLiteral("session_id"), packet.sessionId);
  meta.insert(QStringLiteral("display_generation"), packet.displayGeneration);
  meta.insert(QStringLiteral("config_revision"), packet.configRevision);
  meta.insert(QStringLiteral("valid_for_ms"), packet.validForMs);
  const QByteArray metaBytes =
      compactDocument(meta).toJson(QJsonDocument::Compact);
  if (metaBytes.size() > 65536)
  {
    return protocolError(error, QStringLiteral("点云显示元数据过长"));
  }
  const int total = kCloudHeaderBytes + metaBytes.size() +
                    packet.points.size() * static_cast<int>(3 * sizeof(float));
  if (total > kMaxCloudBodyBytes)
  {
    return protocolError(error, QStringLiteral("点云帧超过通道 3 的单帧上限"));
  }

  QByteArray encoded;
  encoded.resize(total);
  QDataStream stream(&encoded, QIODevice::WriteOnly);
  stream.setByteOrder(QDataStream::LittleEndian);
  stream.writeRawData(kCloudMagic, 8);
  stream << static_cast<quint16>(packet.protocol) << static_cast<quint16>(kind)
         << static_cast<quint32>(packet.points.size()) << packet.seq
         << static_cast<quint32>(metaBytes.size()) << static_cast<quint32>(0);
  stream.writeRawData(metaBytes.constData(), metaBytes.size());
  for (const Point3f& point : packet.points)
  {
    const float values[3] = {point.x, point.y, point.z};
    for (float value : values)
    {
      quint32 bits = 0;
      std::memcpy(&bits, &value, sizeof(bits));
      stream << bits;
    }
  }
  *body = encoded;
  return true;
}

bool decodeCloudPacket(const QByteArray& body, CloudPacket* packet, QString* error)
{
  if (packet == nullptr)
  {
    return protocolError(error, QStringLiteral("内部错误：点云帧输出为空"));
  }
  if (!looksLikeCloudFrame(body) || body.size() < kCloudHeaderBytes)
  {
    return protocolError(error, QStringLiteral("点云帧魔数或头部无效"));
  }
  QDataStream stream(body);
  stream.setByteOrder(QDataStream::LittleEndian);
  char magic[8];
  if (stream.readRawData(magic, 8) != 8 || std::memcmp(magic, kCloudMagic, 8) != 0)
  {
    return protocolError(error, QStringLiteral("点云帧魔数无效"));
  }
  quint16 protocol = 0;
  quint16 kind = 0;
  quint32 count = 0;
  quint64 seq = 0;
  quint32 metaLength = 0;
  quint32 reserved = 0;
  stream >> protocol >> kind >> count >> seq >> metaLength >> reserved;
  if (stream.status() != QDataStream::Ok || protocol != kCloudProtocolVersion || reserved != 0 ||
      (kind != static_cast<quint16>(CloudKind::Intrusion) &&
       kind != static_cast<quint16>(CloudKind::Calibration)) ||
      count > static_cast<quint32>(kMaxCloudPoints) || metaLength > 65536)
  {
    return protocolError(error, QStringLiteral("点云帧头字段无效"));
  }
  const qint64 expected = static_cast<qint64>(kCloudHeaderBytes) + metaLength +
                          static_cast<qint64>(count) * 12;
  if (expected != body.size())
  {
    return protocolError(error, QStringLiteral("点云帧长度与点数不匹配"));
  }
  QByteArray metaBytes(static_cast<int>(metaLength), Qt::Uninitialized);
  if (stream.readRawData(metaBytes.data(), metaBytes.size()) != metaBytes.size())
  {
    return protocolError(error, QStringLiteral("点云显示元数据被截断"));
  }
  QJsonParseError parseError{};
  const QJsonDocument metaDocument = QJsonDocument::fromJson(metaBytes, &parseError);
  if (parseError.error != QJsonParseError::NoError || !metaDocument.isObject())
  {
    return protocolError(error, QStringLiteral("点云显示元数据不是有效 JSON"));
  }
  const QJsonObject meta = metaDocument.object();
  CloudPacket parsed;
  parsed.protocol = protocol;
  parsed.kind = static_cast<CloudKind>(kind);
  parsed.seq = seq;
  if (!readMetaString(meta, QStringLiteral("session_id"), &parsed.sessionId) ||
      !readMetaString(meta, QStringLiteral("display_generation"), &parsed.displayGeneration) ||
      !readMetaString(meta, QStringLiteral("config_revision"), &parsed.configRevision))
  {
    return protocolError(error, QStringLiteral("点云显示元数据缺少会话或代次"));
  }
  int validForMs = 0;
  if (!nonNegativeInteger(meta.value(QStringLiteral("valid_for_ms")), &validForMs) ||
      validForMs <= 0 || validForMs > 600000)
  {
    return protocolError(error, QStringLiteral("点云显示有效期无效"));
  }
  parsed.validForMs = validForMs;
  parsed.points.reserve(static_cast<int>(count));
  for (quint32 i = 0; i < count; ++i)
  {
    Point3f point;
    quint32 bits[3] = {0, 0, 0};
    for (int axis = 0; axis < 3; ++axis)
    {
      stream >> bits[axis];
    }
    if (stream.status() != QDataStream::Ok)
    {
      return protocolError(error, QStringLiteral("点云坐标数据被截断"));
    }
    std::memcpy(&point.x, &bits[0], sizeof(float));
    std::memcpy(&point.y, &bits[1], sizeof(float));
    std::memcpy(&point.z, &bits[2], sizeof(float));
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
    {
      return protocolError(error, QStringLiteral("点云帧包含非有限坐标"));
    }
    parsed.points.append(point);
  }
  *packet = parsed;
  return true;
}

}  // namespace perception
}  // namespace ant_ui
