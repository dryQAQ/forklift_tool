#include "ant_ui/protocol/vehicle_client.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QThread>
#include <QTimer>

#include "ant_ui/protocol/error_code.h"
#include "ant_ui/protocol/frame_queue.h"
#include "ant_ui/protocol/perception_cloud_topics.h"
#include "ant_ui/protocol/protocol_config.h"

#include <cstring>
#include <utility>
#include <vector>

namespace ant_ui
{
namespace protocol
{
namespace
{

int channelIndex(Channel channel)
{
  switch (channel)
  {
    case Channel::File: return 1;
    case Channel::Cloud: return 2;
    case Channel::Realtime:
    case Channel::None:
    default: return 0;
  }
}

Channel channelFromIndex(int index)
{
  switch (index)
  {
    case 1: return Channel::File;
    case 2: return Channel::Cloud;
    default: return Channel::Realtime;
  }
}

QByteArray makeSubscribeBody(const QStringList& entries, const QHash<QString, int>& rates,
                             bool cloudWindow = false)
{
  QJsonArray topics;
  for (const auto& entry : entries)
  {
    topics.append(entry);
  }

  QJsonObject content;
  content.insert(QStringLiteral("topics"), topics);
  if (cloudWindow) content.insert(QStringLiteral("cloud_window"), 4);
  if (!rates.isEmpty())
  {
    QJsonObject rateObject;
    for (auto it = rates.constBegin(); it != rates.constEnd(); ++it)
    {
      rateObject.insert(it.key(), it.value());
    }
    content.insert(QStringLiteral("rate_hz"), rateObject);
  }

  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/link"));
  envelope.insert(QStringLiteral("op"), QStringLiteral("subscribe"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/Subscribe"));
  envelope.insert(QStringLiteral("content"), content);
  return QJsonDocument(envelope).toJson(QJsonDocument::Compact);
}

}  // namespace

VehicleClient::VehicleClient(QObject* parent) : QObject(parent)
{
  for (int i = 0; i < 3; ++i)
  {
    auto link = std::make_unique<Link>(channelFromIndex(i));
    link->client = std::make_unique<hp::TcpClient>();
    link->decoder = std::make_unique<FrameDecoder>();
    link->client->setNoDelay(true);
    link->client->setKeepAlive(30000, 5000);
    if (link->channel != Channel::Realtime)
    {
      link->reconnectDelayMs = 500;
    }

    link->reconnectTimer = new QTimer(this);
    link->reconnectTimer->setSingleShot(true);
    Link* raw = link.get();
    connect(link->reconnectTimer, &QTimer::timeout, this, [this, raw]() {
      // 已经连上就别再 start：重连定时器可能是在上一次主动断开时排队的，
      // 晚到一步也没关系，不能把新连接的解码器在通信线程使用中重置掉。
      if (!wanted_ || raw->connected.load())
      {
        return;
      }
      startLink(*raw);
    });

    installHooks(*link);
    links_[i] = std::move(link);
  }
}

VehicleClient::~VehicleClient()
{
  disconnectFromPeer();
}

void VehicleClient::setProtocolV2(bool enabled)
{
  // 必须在连接前调用。连接中切换会让 channel 1 的帧格式与 2/3 不一致，
  // 这里只记录，不自动重启；调用方应在 connectTo/startAutoReconnect 前设置。
  protocolV2_.store(enabled);
  if (enabled)
  {
    // 强制/默认 v2 也允许连续失败后回退 v1。
    v2ProbeTried_.store(true);
  }
}

void VehicleClient::setV2FallbackPolicy(bool enabled, int failures)
{
  v2FallbackEnabled_.store(enabled);
  v2FallbackFailures_.store(failures > 0 ? failures : 3);
}

void VehicleClient::enableV2FromProbe()
{
  if (protocolV2_.load() || v2ProbeTried_.load() || !connected_.load())
  {
    return;
  }
  v2ProbeTried_.store(true);
  const QString host = host_;
  const quint16 port = port_;
  protocolV2_.store(true);
  // 升级本身不是失败：清零计数，并标记这次 v1 关闭是"我们主动重建"。
  v2Failures_.store(0);
  v2PeerIsV1_.store(false);
  // 停 v1 后立即按 v2 重建；onClosed 的旧回调会走 v2 重连逻辑。
  disconnectFromPeer();
  startAutoReconnect(host, port);
}

void VehicleClient::installHooks(Link& link)
{
  hp::TcpClient::Hooks hooks;
  hooks.onConnect = [this, &link]() { onConnected(link); };
  hooks.onReceive = [this, &link](const unsigned char* data, int length) {
    return onReceive(link, data, length);
  };
  hooks.onClose = [this, &link](int errorCode) { onClosed(link, errorCode); };
  link.client->setHooks(std::move(hooks));
}

bool VehicleClient::startLink(Link& link)
{
  std::unique_lock<std::mutex> fileLock(link.sendMutex, std::defer_lock);
  if (link.channel == Channel::File)
  {
    fileLock.lock();
  }
  if (link.channel != Channel::Realtime && !protocolV2_.load())
  {
    return true;
  }
  if (link.connected.load())
  {
    return true;  // 迟到的重连定时器：链路已经好了，别再碰解码器
  }

  link.decoder->setVersion(protocolV2_.load() ? ProtocolVersion::V2 : ProtocolVersion::V1);
  link.decoder->reset();
  link.sawValidFrame.store(false);
  link.attemptConnected.store(false);

  if (!link.client->start(host_.toStdString(), static_cast<unsigned short>(port_), true))
  {
    scheduleReconnect(link);
    return false;
  }
  return true;
}

bool VehicleClient::connectTo(const QString& host, quint16 port, QString* error)
{
  if (connected_.load())
  {
    return true;
  }

  host_ = host;
  port_ = port;
  // 新会话：清掉上一个目标留下的 v2 失败计数/证据。
  sessionGeneration_.fetch_add(1);
  v2Failures_.store(0);
  v2PeerIsV1_.store(false);

  const bool primaryOk = startLink(*links_[0]);
  if (protocolV2_.load())
  {
    startLink(*links_[1]);
    startLink(*links_[2]);
  }

  if (!primaryOk && error != nullptr)
  {
    *error = QStringLiteral("[%1] 无法连接 %2:%3")
                 .arg(errorCodeText(ErrorCode::Connection), host_)
                 .arg(port);
  }
  return primaryOk;
}

void VehicleClient::disconnectFromPeer()
{
  wanted_ = false;
  sessionGeneration_.fetch_add(1);
  vehicleLogGeneration_.fetch_add(1);
  v2PeerIsV1_.store(false);
  closingByUs_.store(true);
  for (auto& link : links_)
  {
    if (link && link->reconnectTimer != nullptr)
    {
      if (QThread::currentThread() == thread())
      {
        link->reconnectTimer->stop();
      }
      else
      {
        QTimer* timer = link->reconnectTimer;
        QMetaObject::invokeMethod(
            this, [timer]() { timer->stop(); }, Qt::QueuedConnection);
      }
    }
    if (link)
    {
      link->connected.store(false);
      link->client->stop();
    }
  }
  closingByUs_.store(false);
  connected_.store(false);
}

void VehicleClient::startAutoReconnect(const QString& host, quint16 port)
{
  const bool endpointChanged = host_ != host || port_ != port;
  wanted_ = true;
  host_ = host;
  port_ = port;
  if (endpointChanged)
  {
    // 换目标：旧目标的失败记录不能带过来。
    sessionGeneration_.fetch_add(1);
    v2Failures_.store(0);
    v2PeerIsV1_.store(false);
  }
  for (auto& link : links_)
  {
    if (link)
    {
      link->reconnectDelayMs.store(link->channel == Channel::Realtime ? 200 : 500);
      if (link->reconnectTimer != nullptr && QThread::currentThread() == thread())
      {
        link->reconnectTimer->stop();
      }
    }
  }

  if (!connected_.load())
  {
    startLink(*links_[0]);
  }
  if (protocolV2_.load())
  {
    if (!links_[1]->connected.load()) startLink(*links_[1]);
    if (!links_[2]->connected.load()) startLink(*links_[2]);
  }
}

void VehicleClient::scheduleReconnect(Link& link)
{
  if (QThread::currentThread() != thread())
  {
    Link* raw = &link;
    QMetaObject::invokeMethod(this, [this, raw]() { scheduleReconnect(*raw); },
                              Qt::QueuedConnection);
    return;
  }

  if (!wanted_ || link.reconnectTimer == nullptr || link.reconnectTimer->isActive())
  {
    return;
  }
  if (link.connected.load())
  {
    return;
  }
  if (link.channel != Channel::Realtime && !protocolV2_.load())
  {
    return;
  }
  link.reconnectTimer->start(link.reconnectDelayMs.load());
  link.reconnectDelayMs.store(qMin(link.reconnectDelayMs.load() * 2, 5000));
}

bool VehicleClient::connected() const
{
  return connected_.load();
}

void VehicleClient::setInboundQueue(std::shared_ptr<FrameQueue> queue)
{
  // 先置空 raw 指针，保证 HP-Socket 回调不会再取到即将释放的对象；
  // shared_ptr 本体由调用方在客户端停止后释放。
  inboundQueueRaw_.store(nullptr);
  inboundQueue_ = std::move(queue);
  inboundQueueRaw_.store(inboundQueue_.get());
}

bool VehicleClient::channelConnected(Channel channel) const
{
  const Link* link = linkFor(channel);
  if (link == nullptr)
  {
    return false;
  }
  if (channel != Channel::Realtime && !protocolV2_.load())
  {
    return connected_.load();
  }
  return link->connected.load();
}

quint64 VehicleClient::vehicleLogConnection() const
{
  const quint64 generation = vehicleLogGeneration_.load();
  return protocolV2_.load() && connected_.load() && channelConnected(Channel::File) &&
                 generation == vehicleLogGeneration_.load()
             ? generation
             : 0;
}

bool VehicleClient::sendVehicleLogFrame(quint64 connection, const QByteArray& body)
{
  Link* link = linkFor(Channel::File);
  const auto limit = ProtocolConfig::instance().fileBodyBytes();
  if (connection == 0 || static_cast<std::size_t>(body.size()) > limit)
  {
    return false;
  }
  const std::string frame = encodeFrameV2(
      std::string(body.constData(), static_cast<std::size_t>(body.size())), Channel::File);
  std::lock_guard<std::mutex> lock(link->sendMutex);
  if (vehicleLogConnection() != connection ||
      !link->client->send(frame.data(), static_cast<int>(frame.size())))
  {
    return false;
  }
  txFrames_.fetch_add(1);
  return true;
}

VehicleClient::Link* VehicleClient::linkFor(Channel channel)
{
  return links_[static_cast<std::size_t>(channelIndex(channel))].get();
}

const VehicleClient::Link* VehicleClient::linkFor(Channel channel) const
{
  return links_[static_cast<std::size_t>(channelIndex(channel))].get();
}

bool VehicleClient::sendFrame(const QByteArray& body, quint16 reserved, QString* error)
{
  return sendFrameOnChannel(body, Channel::Realtime, error, reserved);
}

bool VehicleClient::sendFrameOnChannel(const QByteArray& body, Channel channel, QString* error,
                                       quint16 reserved)
{
  // 快照一次：发送过程中可能发生 v2→v1 回退，同一帧不能混用两种帧头。
  const bool v2 = protocolV2_.load();
  if (!v2)
  {
    channel = Channel::Realtime;
  }
  const std::size_t channelLimit =
      ProtocolConfig::instance().maxBodyBytes(static_cast<int>(channel));
  if (v2 && body.size() > static_cast<int>(channelLimit))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("[%1] 单帧超过通道上限（%2 字节 > %3）")
                   .arg(errorCodeText(ErrorCode::FrameParse))
                   .arg(body.size())
                   .arg(channelLimit);
    }
    return false;
  }
  Link* link = linkFor(channel);
  if (link == nullptr || !link->connected.load())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("[%1] %2")
                   .arg(errorCodeText(ErrorCode::Connection),
                        v2 ? QStringLiteral("通道未连接（%1）").arg(static_cast<int>(channel))
                           : QStringLiteral("尚未连接远端"));
    }
    return false;
  }

  const std::string frame =
      v2 ? encodeFrameV2(std::string(body.constData(), static_cast<std::size_t>(body.size())),
                         channel)
         : encodeFrame(std::string(body.constData(), static_cast<std::size_t>(body.size())),
                       reserved);
  if (frame.empty())
  {
    if (error != nullptr) *error = QStringLiteral("[%1] 帧编码失败")
                                       .arg(errorCodeText(ErrorCode::FrameParse));
    return false;
  }

  std::lock_guard<std::mutex> lock(link->sendMutex);
  if (!link->client->send(frame.data(), static_cast<int>(frame.size())))
  {
    if (error != nullptr) *error = QStringLiteral("[%1] 发送失败")
                                       .arg(errorCodeText(ErrorCode::Connection));
    return false;
  }
  txFrames_.fetch_add(1);
  return true;
}

void VehicleClient::sendChannelSubscribe(Channel channel, const QStringList& entries,
                                         const QHash<QString, int>& rates)
{
  const QByteArray body = makeSubscribeBody(entries, rates);
  QString error;
  if (!sendFrameOnChannel(body, channel, &error))
  {
    QMetaObject::invokeMethod(
        this,
        [this, channel, error]() {
          emit statusChanged(QStringLiteral("通道 %1 订阅失败：%2")
                                 .arg(static_cast<int>(channel))
                                 .arg(error));
        },
        Qt::QueuedConnection);
  }
}

bool VehicleClient::subscribeTopics(const QStringList& entries,
                                    const QHash<QString, int>& rates, QString* error)
{
  if (entries.isEmpty())
  {
    if (error != nullptr)
    {
      *error = errorCodeMessage(ErrorCode::MissingParam) + QStringLiteral(" 订阅列表为空");
    }
    return false;
  }
  if (protocolV2_.load())
  {
    // 普通话题用通道 1，实时点云由 subscribeCloudTopics 下发。
    const QByteArray body = makeSubscribeBody(entries, rates);
    return sendFrameOnChannel(body, Channel::Realtime, error);
  }

  const QByteArray body = makeSubscribeBody(entries, rates);
  return sendFrame(body, 0, error);
}

bool VehicleClient::subscribeCloudTopics(const QStringList& topics, QString* error, bool cloudWindow)
{
  cloudWindow_.store(cloudWindow);
  return sendFrameOnChannel(makeSubscribeBody(topics, {}, cloudWindow), Channel::Cloud, error);
}

void VehicleClient::onConnected(Link& link)
{
  if (link.channel != Channel::Cloud)
  {
    vehicleLogGeneration_.fetch_add(1);
  }
  if (link.channel == Channel::Cloud) cloudWindow_.store(false);
  link.connected.store(true);
  link.attemptConnected.store(true);
  link.reconnectDelayMs.store(link.channel == Channel::Realtime ? 200 : 500);

  // 连接已建立：停掉可能还在排队的重连定时器，避免它稍后对活链路再 start 一次
  // （startLink 会 reset 解码器，与通信线程的 feed() 竞争）。
  Link* raw = &link;
  QMetaObject::invokeMethod(
      this,
      [raw]() {
        if (raw->reconnectTimer != nullptr)
        {
          raw->reconnectTimer->stop();
        }
      },
      Qt::QueuedConnection);

  if (link.channel == Channel::Realtime)
  {
    connected_.store(true);
    // 注意：这里故意不清零 v2Failures_。TCP 连上不等于协议可用——旧网关
    // accept 后立刻推 v1 帧，v2 解码会报错并主动断开；若在每次"连上"时清零，
    // 失败计数永远到不了阈值，回退 v1 就成了死代码（现场表现为无限重连）。
    // 计数只在真正解出合法帧（onReceive）后清零。
    fallbackInProgress_.store(false);
  }

  const int channel = static_cast<int>(link.channel);
  QMetaObject::invokeMethod(
      this,
      [this, channel, channelValue = link.channel]() {
        if (channelValue != Channel::Realtime)
        {
          sendChannelSubscribe(channelValue, QStringList(), QHash<QString, int>());
        }
        emit channelConnectedChanged(channel, true);
        if (channelValue == Channel::Realtime)
        {
          emit connectedToPeer(host_, port_);
          emit statusChanged(QStringLiteral("已连接 %1:%2%3")
                                 .arg(host_)
                                 .arg(port_)
                                 .arg(protocolV2_.load() ? QStringLiteral("（v2 三通道）")
                                                         : QString()));
        }
      },
      Qt::QueuedConnection);
}

hp::HandleResult VehicleClient::onReceive(Link& link, const unsigned char* data, int length)
{
  if (data == nullptr || length <= 0)
  {
    return hp::HandleResult::Ok;
  }

  std::vector<Frame> frames;
  std::vector<QByteArray> logFrames;
  std::string errorCode;
  const auto collectFrame = [&frames, &logFrames, &link](const Frame& frame) {
    if (link.channel == Channel::File && frame.channel == Channel::File &&
        frame.body.compare(0, 4, "VLG1") == 0)
    {
      logFrames.emplace_back(frame.body.data(), static_cast<int>(frame.body.size()));
    }
    else
    {
      frames.push_back(frame);
    }
  };
  int receivedClouds = 0;
  const auto onCloud = [this, &link, &frames, &receivedClouds](const char* body, std::size_t length) {
    if (link.channel != Channel::Cloud) return;
    ++receivedClouds;
    if (!perceptionCloudDisplay_.load())
    {
      const char* topic = body + 8;
      const auto* end = static_cast<const char*>(std::memchr(topic, 0, qMin<std::size_t>(256, length - 8)));
      if (end && isPerceptionCloudTopic(QString::fromUtf8(topic, static_cast<int>(end - topic))))
        return;
    }
    frames.emplace_back();
    auto& frame = frames.back();
    frame.version = ProtocolVersion::V2;
    frame.channel = Channel::Cloud;
    frame.frameBytes = static_cast<int>(kHeaderSizeV2 + length);
    frame.body.assign(body, length);
  };
  const bool fatal = !link.decoder->feed(reinterpret_cast<const char*>(data),
                                         static_cast<std::size_t>(length), collectFrame, &errorCode,
                                         onCloud);

  if (fatal)
  {
    if (protocolV2_.load() && errorCode == "INVALID_CHANNEL" && !link.sawValidFrame.load())
    {
      // v2 连接还没解出过任何合法帧，就出现 byte6=0 的帧：对端是 v1 网关，
      // 不可能按 v2 工作。若已经是 v2 流的半途损坏，只记失败计数，不据此回退。
      v2PeerIsV1_.store(true);
    }
    const QString error = QStringLiteral("[%1] %2")
                              .arg(errorCodeText(ErrorCode::FrameParse),
                                   QString::fromStdString(errorCode));
    QMetaObject::invokeMethod(this, [this, error]() { emit protocolError(error); },
                              Qt::QueuedConnection);
    return hp::HandleResult::Error;
  }

  if (!frames.empty() || !logFrames.empty() || receivedClouds > 0)
  {
    link.sawValidFrame.store(true);
    if (protocolV2_.load())
    {
      // 只有真正解出合法帧才说明 v2 链路可用，失败计数在这里清零。
      v2Failures_.store(0);
      v2PeerIsV1_.store(false);
    }
  }

  const int channel = static_cast<int>(link.channel);
  const quint64 logConnection = logFrames.empty() ? 0 : vehicleLogConnection();
  rxFrames_.fetch_add(logFrames.size());
  if (logConnection != 0)
  {
    for (const auto& frame : logFrames)
    {
      emit vehicleLogFrame(logConnection, frame);
    }
  }
  FrameQueue* inboundQueue = inboundQueueRaw_.load();
  rxFrames_.fetch_add(receivedClouds);
  for (const Frame& frame : frames)
  {
    if (frame.channel != Channel::Cloud || frame.body.compare(0, 8, "ANTROS1\n") != 0)
      rxFrames_.fetch_add(1);
    if (inboundQueue != nullptr)
    {
      InboundFrame inbound;
      inbound.body = QByteArray(frame.body.data(), static_cast<int>(frame.body.size()));
      constexpr int kRawPreviewBytes = 64 * 1024;
      const int previewBytes = static_cast<int>(
          frame.raw.size() > static_cast<std::size_t>(kRawPreviewBytes)
              ? static_cast<std::size_t>(kRawPreviewBytes)
              : frame.raw.size());
      inbound.rawPreview = QByteArray(frame.raw.data(), previewBytes);
      inbound.rawTruncated = frame.raw.size() > static_cast<std::size_t>(previewBytes);
      inbound.reserved = frame.reserved;
      inbound.frameBytes = frame.frameBytes;
      inbound.channel = channel;
      inbound.connectionId = -1;
      inbound.fromClient = true;
      inbound.peer = QStringLiteral("%1:%2").arg(host_).arg(static_cast<int>(port_));
      inboundQueue->push(std::move(inbound));
      continue;
    }

    const QByteArray body(frame.body.data(), static_cast<int>(frame.body.size()));
    const quint16 reserved = frame.reserved;
    const int frameBytes = frame.frameBytes;
    QMetaObject::invokeMethod(
        this,
        [this, body, reserved, frameBytes, channel]() {
          emit frameReceived(body, reserved, frameBytes);
          emit frameReceivedOnChannel(body, channel, reserved, frameBytes);
        },
        Qt::QueuedConnection);
  }
  // 按完整帧确认，只在网关协商了窗口时启用，避免 TCP 积压历史点云。
  if (receivedClouds && cloudWindow_.load() && protocolV2_.load())
  {
    const QByteArray ack = QByteArrayLiteral("{\"op\":\"cloud_ack\",\"content\":{\"frames\":") +
        QByteArray::number(receivedClouds) + QByteArrayLiteral("}}");
    if (!sendFrameOnChannel(ack, Channel::Cloud, nullptr)) return hp::HandleResult::Error;
  }
  return hp::HandleResult::Ok;
}

void VehicleClient::onClosed(Link& link, int errorCode)
{
  link.connected.store(false);
  if (link.channel != Channel::Cloud)
  {
    vehicleLogGeneration_.fetch_add(1);
  }
  lastCloseErrorCode_.store(errorCode);

  const bool primary = link.channel == Channel::Realtime;
  if (primary)
  {
    connected_.store(false);
  }

  const bool duringFallback = fallbackInProgress_.load();
  const bool byUs = closingByUs_.load();
  const bool v1Peer = v2PeerIsV1_.exchange(false);

  if (!duringFallback && !byUs && protocolV2_.load() && v2ProbeTried_.load())
  {
    // 1) 决定性证据：这条 v2 连接还没解出过合法帧就收到 v1 帧——对端根本不是
    //    v2 网关。文件/点云通道先关闭也算，宁可整体回退，也别让三条各断各的。
    if (v1Peer && v2FallbackEnabled_.load())
    {
      requestV1Fallback(
          QStringLiteral("车体网关不支持 v2 多通道（收到 v1 帧），已自动回退到 v1 单连接"));
    }
    else if (primary && v2FallbackEnabled_.load() && link.attemptConnected.load() &&
             v2Failures_.fetch_add(1) + 1 >= v2FallbackFailures_.load())
    {
      // 2) 保守兜底：真的连上过、又连续断链达到阈值。
      //    连不上（网关离线/拒绝）不算 v2 失败，否则断网 0.6 s 就会被永久降级。
      requestV1Fallback(QStringLiteral("v2 三连接连续 %1 次断链，已自动回退到 v1 单连接")
                             .arg(v2FallbackFailures_.load()));
    }
  }

  if (duringFallback)
  {
    // 回退过程中主动关掉的旧连接：不再上抛"断开"，主连接由回退流程重建；
    // 但仍要保留重连退避，避免这次 start 失败后再也没人重试。
    scheduleReconnect(link);
    return;
  }

  const int channel = static_cast<int>(link.channel);
  QMetaObject::invokeMethod(
      this,
      [this, channel, primary]() {
        emit channelConnectedChanged(channel, false);
        if (primary)
        {
          emit disconnectedFromPeer();
          emit statusChanged(QStringLiteral("连接已断开"));
        }
      },
      Qt::QueuedConnection);

  scheduleReconnect(link);
}

void VehicleClient::requestV1Fallback(const QString& reason)
{
  // onClosed/onReceive 在 HP-Socket 工作线程执行，切换协议必须回对象线程。
  // 带上会话代次：排队期间用户断开/换址的话，这个请求就作废。
  const quint64 generation = sessionGeneration_.load();
  QMetaObject::invokeMethod(
      this, [this, reason, generation]() { performV1Fallback(reason, generation); },
      Qt::QueuedConnection);
}

void VehicleClient::performV1Fallback(const QString& reason, quint64 generation)
{
  if (generation != sessionGeneration_.load())
  {
    return;  // 排队期间会话已换（断开/换址），别再动新链路
  }
  if (!protocolV2_.load())
  {
    return;  // 已经回退过（另一条通道先触发的）
  }
  protocolV2_.store(false);
  v2Failures_.store(0);
  v2PeerIsV1_.store(false);
  fallbackInProgress_.store(true);
  closingByUs_.store(true);

  // 主连接此刻是否还标着"已连接"：决定要不要替它补一次断开通知。
  // 若它已经走过 onClosed（connected_ 已是 false），那边排队的事件会负责通知。
  const bool primaryWasConnected = connected_.exchange(false);

  // 三条 v2 连接的帧头/解码器都是 v2，必须全部重建；主连接由退避定时器按 v1 重连。
  for (auto& link : links_)
  {
    if (!link)
    {
      continue;
    }
    if (link->reconnectTimer != nullptr)
    {
      link->reconnectTimer->stop();
    }
    link->reconnectDelayMs.store(link->channel == Channel::Realtime ? 200 : 500);
    link->connected.store(false);
    link->client->stop();
  }

  // HP-Socket 的 Stop() 会等通信线程结束，上面的关闭回调已经跑完，可以立刻解除抑制；
  // 否则回退后万一 v1 一直连不上，这个标志会把后续所有断开事件都吞掉。
  closingByUs_.store(false);
  fallbackInProgress_.store(false);

  if (wanted_ && links_[0])
  {
    scheduleReconnect(*links_[0]);
  }

  if (primaryWasConnected)
  {
    // 文件/点云通道先出错触发回退时，主连接的关闭回调还没到：补一次断开，
    // 让界面、文件服务、链路健康度都能清干净。
    emit channelConnectedChanged(static_cast<int>(Channel::Realtime), false);
    emit disconnectedFromPeer();
  }

  emit protocolDowngraded(reason);
  emit statusChanged(reason);
}

}  // namespace protocol
}  // namespace ant_ui
