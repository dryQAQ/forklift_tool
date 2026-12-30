#include "ant_ui/protocol/frame_dispatcher.h"

#include "ant_ui/protocol/frame_codec.h"

#include "ant_ui/perception/perception_protocol.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QMetaMethod>
#include <QJsonParseError>
#include <QJsonValue>
#include <QMetaObject>
#include <QPointer>

#include <algorithm>
#include <utility>

#include "ant_ui/debug/debug_frame_store.h"
#include "ant_ui/protocol/protocol_config.h"
#include "ant_ui/protocol/topic_router.h"
#include "ant_ui/ui/debug_mailbox.h"
#include "ant_ui/ui/ui_mailbox.h"

namespace ant_ui
{
namespace protocol
{
namespace
{

constexpr int kMaxFramesPerDrain = 64;
constexpr qint64 kMaxDrainMs = 8;
constexpr int kDebugPreviewBytes = 64 * 1024;
constexpr int kDebugFsPreviewBytes = 1024;

bool isLatestTopic(const QString& topic)
{
  return topic == QStringLiteral("/current_pose") ||
         topic == QStringLiteral("/signal_controller/active_code");
}

}  // namespace

FrameDispatcher::FrameDispatcher(QObject* parent) : QObject(parent) {}

FrameDispatcher::~FrameDispatcher()
{
  if (queue_)
  {
    queue_->clearWakeCallback();
  }
}

void FrameDispatcher::setQueue(std::shared_ptr<FrameQueue> queue)
{
  queue_ = std::move(queue);
}

void FrameDispatcher::setMailboxes(std::shared_ptr<ui::UiMailbox> uiMailbox,
                                   std::shared_ptr<ui::DebugMailbox> debugMailbox)
{
  uiMailbox_ = std::move(uiMailbox);
  debugMailbox_ = std::move(debugMailbox);
}

void FrameDispatcher::setRouter(TopicRouter* router)
{
  router_ = router;
}

void FrameDispatcher::setModuleEnabled(Module module, bool enabled)
{
  const unsigned mask = 1u << static_cast<unsigned>(module);
  if (enabled)
  {
    enabledModules_.fetch_or(mask);
  }
  else
  {
    enabledModules_.fetch_and(~mask);
  }
}

void FrameDispatcher::setDebugCaptureEnabled(bool enabled)
{
  debugCaptureEnabled_.store(enabled);
}

void FrameDispatcher::setCloudIngestEnabled(bool enabled)
{
  cloudIngestEnabled_.store(enabled);
}

void FrameDispatcher::setPerceptionEnabled(bool enabled)
{
  perceptionEnabled_.store(enabled);
}

bool FrameDispatcher::moduleEnabled(Module module) const
{
  const unsigned mask = 1u << static_cast<unsigned>(module);
  return (enabledModules_.load() & mask) != 0;
}

void FrameDispatcher::start()
{
  stopping_.store(false);
  if (!queue_)
  {
    return;
  }
  queue_->setWakeCallback([guard = QPointer<FrameDispatcher>(this)]() {
    FrameDispatcher* dispatcher = guard.data();
    if (dispatcher == nullptr || dispatcher->stopping_.load())
    {
      return;
    }
    if (!dispatcher->wakeQueued_.exchange(true))
    {
      QMetaObject::invokeMethod(dispatcher, [dispatcher]() { dispatcher->drain(); },
                                Qt::QueuedConnection);
    }
  });
  if (!queue_->empty())
  {
    QMetaObject::invokeMethod(this, [this]() { drain(); }, Qt::QueuedConnection);
  }
}

void FrameDispatcher::stop()
{
  stopping_.store(true);
  if (queue_)
  {
    queue_->clearWakeCallback();
  }
}

FrameDispatcher::Stats FrameDispatcher::stats() const
{
  Stats result;
  result.framesParsed = framesParsed_.load();
  result.parseErrors = parseErrors_.load();
  result.fsDecoded = fsDecoded_.load();
  result.queueDropped = queue_ ? queue_->droppedFrames() : 0;
  result.framesGated = framesGated_.load();
  result.maxParseMs = maxParseMs_.load();
  return result;
}

void FrameDispatcher::drain()
{
  wakeQueued_.store(false);
  if (stopping_.load() || !queue_)
  {
    return;
  }

  QElapsedTimer budget;
  budget.start();
  InboundFrame frame;
  int processed = 0;
  while (processed < kMaxFramesPerDrain && budget.elapsed() < kMaxDrainMs &&
         queue_->pop(&frame))
  {
    process(frame);
    ++processed;
  }

  if (!queue_->empty() && !wakeQueued_.exchange(true))
  {
    QMetaObject::invokeMethod(this, [this]() { drain(); }, Qt::QueuedConnection);
  }
}

debug::IncomingFrame FrameDispatcher::makeDebugFrame(
    const InboundFrame& frame, const RouteResult* route) const
{
  debug::IncomingFrame result;
  result.body = frame.body;
  result.rawPreview = frame.rawPreview;
  result.rawBytes = frame.frameBytes > 0 ? frame.frameBytes : frame.body.size();
  result.rawTruncated = frame.rawTruncated;
  result.reserved = frame.reserved;
  result.frameBytes = frame.frameBytes > 0 ? frame.frameBytes : frame.body.size();
  result.fromClient = frame.fromClient;
  result.connectionId = frame.connectionId;
  result.peer = frame.peer;
  if (route != nullptr)
  {
    result.routeValid = route->valid;
    result.routed = route->routed;
    result.routeModule = TopicRouter::moduleName(route->module);
    result.routeNote = route->note;
    result.routeError = route->error;
  }
  return result;
}

void FrameDispatcher::pushDebug(const debug::IncomingFrame& frame, const QJsonObject& object,
                                 bool jsonValid, const QString& parseError,
                                 qint64 receivedAtMs)
{
  if (!debugCaptureEnabled_.load() || !debugMailbox_)
  {
    return;
  }
  debugMailbox_->push(debug::DebugFrameStore::decodeParsed(
      frame, object, jsonValid, parseError, receivedAtMs, kDebugPreviewBytes,
      kDebugFsPreviewBytes));
}

void FrameDispatcher::emitIssue(const QString& text)
{
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (lastIssueMs_ == 0 || now - lastIssueMs_ >= 1000)
  {
    lastIssueMs_ = now;
    emit protocolIssue(text);
  }
}

bool FrameDispatcher::handleFileResponse(const InboundFrame&, const QJsonObject&,
                                         const QJsonObject& content)
{
  QByteArray binary;
  const QJsonValue dataValue = content.value(QStringLiteral("data"));
  if (dataValue.isString())
  {
    const QString text = dataValue.toString();
    if (!text.isEmpty())
    {
      const qint64 maxEncoded = static_cast<qint64>(
          ProtocolConfig::instance().fileBodyBytes()) * 2;
      if (text.size() > maxEncoded)
      {
        emitIssue(QStringLiteral("fs 响应块过大（%1 字符），已忽略").arg(text.size()));
        return false;
      }
      binary = QByteArray::fromBase64(text.toLatin1());
    }
  }

  QJsonObject stripped = content;
  stripped.remove(QStringLiteral("data"));
  fsDecoded_.fetch_add(1);
  emit fsResponseDecoded(stripped, binary);
  return true;
}

bool FrameDispatcher::handleCloud(const InboundFrame&, const QJsonObject& envelope,
                                  const QJsonObject& content, const QString& topic)
{
  const QString msgType = envelope.value(QStringLiteral("msg_type")).toString();

  const QString filepath = content.value(QStringLiteral("filepath")).toString().trimmed();
  if (!filepath.isEmpty())
  {
    emit remoteFileRequest(topic, msgType, filepath);
    return true;
  }

  const QJsonValue dataValue = content.value(QStringLiteral("data"));
  if (dataValue.isString())
  {
    const QString text = dataValue.toString();
    if (text.isEmpty())
    {
      return false;
    }
    const qint64 inlineLimit =
        static_cast<qint64>(ProtocolConfig::instance().cloudInlineBytes());
    if (static_cast<qint64>(text.size()) > inlineLimit * 2)
    {
      emitIssue(QStringLiteral("内联点云超过 %1 字节上限").arg(inlineLimit));
      return false;
    }
    const QByteArray raw = QByteArray::fromBase64(text.toLatin1());
    if (static_cast<qint64>(raw.size()) > inlineLimit)
    {
      emitIssue(QStringLiteral("内联点云超过 %1 字节上限").arg(inlineLimit));
      return false;
    }
    if (!raw.isEmpty())
    {
      emit inlineCloudBytes(raw, content.value(QStringLiteral("format")).toString());
      return true;
    }
    return false;
  }

  const QJsonArray points = content.value(QStringLiteral("points")).toArray();
  if (!points.isEmpty())
  {
    emit inlineCloudPoints(points);
    return true;
  }

  return false;
}

void FrameDispatcher::process(const InboundFrame& frame)
{
  const qint64 receivedAtMs = QDateTime::currentMSecsSinceEpoch();
  if (frame.body.startsWith("ANTROS1\n"))
  {
    constexpr int topicStart = 8;
    const int topicEnd = frame.body.indexOf('\0', topicStart);
    if (!frame.fromClient || frame.channel != static_cast<int>(Channel::Cloud) ||
        topicEnd <= topicStart || topicEnd - topicStart > 255 ||
        frame.body.at(topicStart) != '/' || topicEnd == frame.body.size() - 1)
    {
      parseErrors_.fetch_add(1);
      emitIssue(QStringLiteral("实时点云帧格式或通道错误"));
      return;
    }
    const QString topic = QString::fromUtf8(frame.body.constData() + topicStart,
                                           topicEnd - topicStart);
    const int messageOffset = topicEnd + 1;
    const int messageBytes = frame.body.size() - messageOffset;
    if (isSignalConnected(QMetaMethod::fromSignal(&FrameDispatcher::pointCloudTopicFrame)))
    {
      emit pointCloudTopicFrame(topic, frame.body.mid(messageOffset), receivedAtMs);
    }
    if (debugCaptureEnabled_.load())
    {
      debug::IncomingFrame debugFrame = makeDebugFrame(frame, nullptr);
      const QJsonObject envelope{
          {QStringLiteral("topic"), topic},
          {QStringLiteral("op"), QStringLiteral("publish")},
          {QStringLiteral("msg_type"), QStringLiteral("sensor_msgs/PointCloud2")},
          {QStringLiteral("content"),
           QJsonObject{{QStringLiteral("mode"), QStringLiteral("cloud")},
                       {QStringLiteral("bytes"), messageBytes}}}};
      debugFrame.body.clear();
      debugFrame.rawPreview.clear();
      pushDebug(debugFrame, envelope, true, QString(), receivedAtMs);
    }
    framesParsed_.fetch_add(1);
    return;
  }
  // 网关预览和反向连接的显示点云都使用通道 3 的二进制帧。
  if (ant_ui::perception::looksLikeCloudFrame(frame.body))
  {
    if (frame.channel != static_cast<int>(Channel::Cloud))
    {
      parseErrors_.fetch_add(1);
      emitIssue(QStringLiteral("感知预览点云帧必须使用通道 3"));
    }
    else if (perceptionEnabled_.load())
    {
      emit perceptionCloudFrame(frame.body, frame.channel, receivedAtMs);
    }
    return;
  }
  QElapsedTimer parseTimer;
  parseTimer.start();

  QJsonParseError parseError{};
  const QJsonDocument document = QJsonDocument::fromJson(frame.body, &parseError);
  QString errorText;
  bool valid = false;
  if (parseError.error != QJsonParseError::NoError)
  {
    errorText = QStringLiteral("JSON 解析失败：%1（偏移 %2）")
                    .arg(parseError.errorString())
                    .arg(parseError.offset);
  }
  else if (!document.isObject())
  {
    errorText = QStringLiteral("body 顶层必须是 JSON object");
  }
  else
  {
    valid = true;
  }

  const qint64 parseMs = parseTimer.elapsed();
  qint64 previousMax = maxParseMs_.load();
  while (parseMs > previousMax &&
         !maxParseMs_.compare_exchange_weak(previousMax, parseMs))
  {
  }

  if (!valid)
  {
    parseErrors_.fetch_add(1);
    if (debugCaptureEnabled_.load())
    {
      const debug::IncomingFrame debugFrame = makeDebugFrame(frame, nullptr);
      pushDebug(debugFrame, QJsonObject(), false, errorText, receivedAtMs);
    }
    emitIssue(errorText);
    return;
  }

  framesParsed_.fetch_add(1);
  const QJsonObject envelope = document.object();
  const QString op = envelope.value(QStringLiteral("op")).toString().trimmed();
  const QString topic = envelope.value(QStringLiteral("topic")).toString().trimmed();
  const QString msgType = envelope.value(QStringLiteral("msg_type")).toString().trimmed();
  const QJsonValue contentValue = envelope.value(QStringLiteral("content"));
  const QJsonObject content = contentValue.isObject() ? contentValue.toObject() : QJsonObject();

  if (frame.fromClient && op == QStringLiteral("fs"))
  {
    if (debugCaptureEnabled_.load())
    {
      const debug::IncomingFrame debugFrame = makeDebugFrame(frame, nullptr);
      pushDebug(debugFrame, envelope, true, QString(), receivedAtMs);
    }
    handleFileResponse(frame, envelope, content);
    return;
  }

  // 感知控制台走专用入口：op=subscribe（旧版为 op=perception），topic 是
  // /ant_ui/perception/rpc 或 /ant_ui/perception/event。必须先按 topic 认出来，
  // 不能把这种 subscribe 当成 /ant_ui/link 的普通话题订阅控制帧。
  const bool perceptionEnvelope =
      op == QStringLiteral("perception") ||
      (op == QStringLiteral("subscribe") &&
       (topic == QStringLiteral("/ant_ui/perception/rpc") ||
        topic == QStringLiteral("/ant_ui/perception/event")));
  if (perceptionEnvelope)
  {
    if (perceptionEnabled_.load())
    {
      emit perceptionFrame(envelope, receivedAtMs);
    }
    return;
  }

  if (op == QStringLiteral("ping") || op == QStringLiteral("pong") ||
      op == QStringLiteral("status") || op == QStringLiteral("subscribe"))
  {
    if (debugCaptureEnabled_.load())
    {
      const debug::IncomingFrame debugFrame = makeDebugFrame(frame, nullptr);
      pushDebug(debugFrame, envelope, true, QString(), receivedAtMs);
    }
    emit controlFrame(envelope, receivedAtMs);
    return;
  }

  // 业务帧只路由一次；调试与 UI 复用同一个 RouteResult。
  const RouteResult route =
      router_ != nullptr ? router_->routeObject(envelope) : RouteResult();
  if (debugCaptureEnabled_.load())
  {
    const debug::IncomingFrame debugFrame = makeDebugFrame(frame, &route);
    pushDebug(debugFrame, envelope, true, QString(), receivedAtMs);
  }

  if (!route.valid)
  {
    parseErrors_.fetch_add(1);
    emitIssue(route.error.isEmpty() ? QStringLiteral("帧路由失败") : route.error);
    return;
  }

  // 主窗口状态栏的活动错误码不属于任何页面，deployment 禁用时仍要处理。
  const bool statusTopic = topic == QStringLiteral("/signal_controller/active_code");
  const bool moduleOn = moduleEnabled(route.module);
  if (!moduleOn && !statusTopic)
  {
    // 页面被 display.pages 禁用：不构造 UiFrame、不解码点云、不读车体文件。
    framesGated_.fetch_add(1);
    return;
  }

  // 点云路径/内联走专门通道，不进入普通业务 UI 队列。
  const bool cloudTopic = topic == QStringLiteral("/ant_ui/pointcloud");
  const QString mode = content.value(QStringLiteral("mode")).toString().trimmed().toLower();
  const bool cloudPayload = cloudTopic ||
                            msgType.contains(QStringLiteral("PointCloud"), Qt::CaseInsensitive) ||
                            mode == QStringLiteral("cloud");
  if (cloudPayload)
  {
    if (!cloudIngestEnabled_.load())
    {
      framesGated_.fetch_add(1);
      return;
    }
    if (handleCloud(frame, envelope, content, topic))
    {
      return;
    }
  }

  if (moduleOn && (op == QStringLiteral("publish") || op == QStringLiteral("add")) &&
      mode == QStringLiteral("file"))
  {
    const QString filepath = content.value(QStringLiteral("filepath")).toString().trimmed();
    if (!filepath.isEmpty())
    {
      emit remoteFileRequest(topic, msgType, filepath);
      return;
    }
  }

  UiFrame uiFrame;
  uiFrame.topic = topic;
  uiFrame.op = op;
  uiFrame.msgType = msgType;
  uiFrame.content = contentValue;
  uiFrame.module = route.module;
  uiFrame.routed = route.routed;
  uiFrame.routeNote = route.note;
  uiFrame.routeError = route.error;
  uiFrame.reserved = frame.reserved;
  uiFrame.frameBytes = frame.frameBytes > 0 ? frame.frameBytes : frame.body.size();
  uiFrame.receivedAtMs = receivedAtMs;
  uiFrame.connectionId = frame.connectionId;
  uiFrame.fromClient = frame.fromClient;
  uiFrame.peer = frame.peer;

  if (uiMailbox_)
  {
    uiMailbox_->post(uiFrame, isLatestTopic(topic)
                                  ? ant_ui::ui::UiMailbox::Policy::Latest
                                  : ant_ui::ui::UiMailbox::Policy::Queue);
  }
}

}  // namespace protocol
}  // namespace ant_ui
