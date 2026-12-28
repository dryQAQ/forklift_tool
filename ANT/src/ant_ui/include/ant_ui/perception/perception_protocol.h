/**
 * @file perception_protocol.h
 * @brief 感知控制专用协议的编解码、分片重组与显示点云二进制帧。
 *
 * 这些帧复用网关 v2 的物理连接与帧头，但在 envelope 中使用独立的
 * op=topic=... 入口，不经过通用 ROS 话题分发。
 */
#ifndef ANT_UI_PERCEPTION_PERCEPTION_PROTOCOL_H
#define ANT_UI_PERCEPTION_PERCEPTION_PROTOCOL_H

#include "ant_ui/perception/perception_types.h"

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace ant_ui
{
namespace perception
{

extern const char kPerceptionCapability[];
extern const char kPerceptionRpcTopic[];
extern const char kPerceptionEventTopic[];

constexpr int kCloudProtocolVersion = 1;
constexpr int kCloudHeaderBytes = 32;
constexpr int kMaxRpcBodyBytes = 60 * 1024;
constexpr int kMaxAssemblyBytes = 4 * 1024 * 1024;
constexpr int kMaxAssemblyParts = 256;
constexpr int kMaxCloudPoints = 2000000;
/** @brief 感知控制 JSON（hello/读写/事件）固定走 v2 通道 2，避开通道 1 的话题流。 */
constexpr int kPerceptionControlChannel = 2;
/** @brief 显示会话（display.* 及点云）固定走 v2 通道 3。 */
constexpr int kPerceptionDisplayChannel = 3;

struct HelloInfo
{
  int protocol{0};
  int modelSchema{0};
  QString gatewayVersion;
  /** @brief 通道 3 显示会话的 bearer 令牌；仅本次 hello 会话有效。 */
  QString channelToken;
  QStringList features;
  DisplaySettings display;
  bool runtimeWrites{false};
  bool cloudPreview{false};
  bool adminSession{false};
  bool valid() const { return protocol == kPerceptionProtocol && modelSchema == kPerceptionModelSchema; }
};

enum class CloudKind
{
  Intrusion = 1,
  Calibration = 2,
};

struct CloudPacket
{
  int protocol{kCloudProtocolVersion};
  CloudKind kind{CloudKind::Intrusion};
  quint64 seq{0};
  QString sessionId;
  QString displayGeneration;
  QString configRevision;
  int validForMs{0};
  QVector<Point3f> points;
};

QString newRequestId();

/** @brief 从 pong.content 读取能力；能力由桥接真正可用时才上报。 */
bool pongAdvertisesPerception(const QJsonObject& pongContent);
QJsonObject helloParams();
bool parseHelloResult(const QJsonObject& result, HelloInfo* info, QString* error);

QJsonObject makeRequestContent(const QString& id, const QString& method,
                               const QJsonObject& params);
QJsonObject makeResponseContent(const QString& id, const QJsonValue& result);
QJsonObject makeErrorContent(const QString& id, const QString& code, const QString& message,
                             bool retryable = false);
QJsonObject wrapPerceptionEnvelope(const QJsonObject& content);
bool extractPerceptionContent(const QJsonObject& envelope, QJsonObject* content, QString* error);

bool isChunkContent(const QJsonObject& content);
/**
 * @brief 将控制内容编码成不超过控制通道保守上限的 JSON body。
 *
 * 小消息直接发出；大消息按原始字节分片并带 SHA-256、总长度、序号。返回
 * 的每项都是一条可直接交给传输层的完整 envelope。失败时不产生部分帧。
 */
bool encodeContentFrames(const QJsonObject& content, QVector<QByteArray>* frames,
                         QString* error, int maxFrameBytes = kMaxRpcBodyBytes);

/** @brief 同一会话内的分片重组器；不同 id 的传输互不覆盖。 */
class ChunkAssembler
{
public:
  enum class Result
  {
    NeedMore,
    Complete,
    Error,
  };

  Result accept(const QJsonObject& content, QJsonObject* complete, QString* error);
  void clear();

private:
  struct Part
  {
    QString sha256;
    quint64 totalBytes{0};
    int count{0};
    QString innerKind;
    QVector<QByteArray> chunks;
    QVector<bool> received;
    int receivedCount{0};
  };
  QHash<QString, Part> parts_;
};

bool looksLikeCloudFrame(const QByteArray& body);
bool encodeCloudPacket(const CloudPacket& packet, QByteArray* body, QString* error);
bool decodeCloudPacket(const QByteArray& body, CloudPacket* packet, QString* error);

}  // namespace perception
}  // namespace ant_ui

#endif  // ANT_UI_PERCEPTION_PERCEPTION_PROTOCOL_H
