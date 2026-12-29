#include "forklift_nav_deploy/bus/bus_runtime.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>

#include <ros/console.h>

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <utility>

#include "forklift_nav_deploy/bus/bus_paths.h"
#include "forklift_nav_deploy/bus/error_code.h"
#include "forklift_nav_deploy/bus/encoder.h"
#include "forklift_nav_deploy/bus/gateway_server.h"
#include "forklift_nav_deploy/bus/perception_bridge.h"

namespace forklift_nav {
namespace bus {
namespace {

std::int64_t steadyNowNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

}  // namespace

class BusFileTask : public QRunnable {
 public:
  BusFileTask(BusRuntime* owner, BusConnId connId, QJsonObject object)
      : owner_(owner), connId_(connId), object_(std::move(object)) {
    setAutoDelete(true);
  }

  void run() override {
    const QJsonObject content = object_.value(QStringLiteral("content")).toObject();
    const QString action = content.value(QStringLiteral("action")).toString();
    const bool writeOperation =
        action == QStringLiteral("write") || action == QStringLiteral("remove") ||
        action == QStringLiteral("rename") || action == QStringLiteral("mkdir");

    QJsonObject response;
    if (writeOperation) {
      std::lock_guard<std::mutex> lock(owner_->fileWriteMutex_);
      response = owner_->fileService_.handle(content);
    } else {
      response = owner_->fileService_.handle(content);
    }

    QPointer<BusRuntime> guard(owner_);
    QMetaObject::invokeMethod(
        owner_,
        [guard, connId = connId_, response]() {
          if (guard) guard->sendFileResponse(connId, response);
        },
        Qt::QueuedConnection);
  }

 private:
  BusRuntime* owner_{nullptr};
  BusConnId connId_{0};
  QJsonObject object_;
};

BusRuntime::BusRuntime(QObject* parent)
    : QObject(parent), server_(std::make_unique<GatewayServer>()) {
  tick_.setInterval(10);
  connect(&tick_, &QTimer::timeout, this, &BusRuntime::onTick);
  // 读可并行；写由 fileWriteMutex_ 串行。两个 worker 足够覆盖三连接。
  filePool_.setMaxThreadCount(2);
  filePool_.setExpiryTimeout(30000);
}

BusRuntime::~BusRuntime() { stop(); }

BusRuntime& BusRuntime::instance() {
  static BusRuntime runtime;
  return runtime;
}

bool BusRuntime::installPerceptionBackend(std::unique_ptr<PerceptionBackend> backend) {
  if (!backend) {
    if (perceptionBridge_) perceptionBridge_->setEnabled(false);
    perceptionBridge_.reset();
    perceptionBackend_.reset();
    return true;
  }
  if (!perceptionBridge_) {
    perceptionBridge_ = std::make_unique<PerceptionBridge>();
    perceptionBridge_->setSender([this](quint64 connId, int channel, const QByteArray& body) {
      if (!server_) return;
      // 控制请求/事件走通道 2 的会话连接，显示请求从通道 3 到达，响应/点云
      // 沿同一 connId 返回。不能靠别的连接猜客户端身份。
      FrameMeta meta;
      meta.version = ProtocolVersion::V2;
      // 感知控制（含事件）已走通道 2；只有显示响应/点云走通道 3。
      // 不能把非 3 的通道一律标成 Realtime：sendFrame 会同时改写连接绑定的
      // channel，在通道 2 连接上写出通道 1 的帧头。
      if (channel == 3)
        meta.channel = Channel::Cloud;
      else if (channel == 2)
        meta.channel = Channel::File;
      else
        meta.channel = Channel::Realtime;
      server_->sendFrame(static_cast<ConnId>(connId), meta,
                         std::string(body.constData(), static_cast<std::size_t>(body.size())));
    });
  }
  perceptionBackend_ = std::move(backend);
  perceptionBridge_->setBackend(perceptionBackend_.get());
  perceptionBackend_->attach(perceptionBridge_.get());
  perceptionBridge_->setEnabled(true);
  return true;
}

void BusRuntime::setPerceptionBridgeEnabled(bool enabled) {
  if (!perceptionBridge_) return;
  perceptionBridge_->setEnabled(enabled && perceptionBackend_ != nullptr &&
                                perceptionBackend_->ready());
}

bool BusRuntime::perceptionBridgeEnabled() const {
  return perceptionBridge_ != nullptr && perceptionBridge_->enabled();
}

bool BusRuntime::startFromParams(ros::NodeHandle* privateNode, QString* error) {
  if (active_) return true;

  bool enabled = true;
  std::string configPath;
  if (privateNode != nullptr) {
    privateNode->param("bus_enabled", enabled, true);
    privateNode->param("bus_config", configPath, std::string());
  }
  if (!enabled) {
    lastError_ = QStringLiteral("总线已在参数中禁用（~bus_enabled=false）");
    if (error) *error = lastError_;
    return false;
  }

  if (configPath.empty()) {
    // 用户覆盖文件优先：设置页保存到这里，删除即恢复包内默认。
    const QString override = userOverridePath();
    if (!override.isEmpty() && QFileInfo::exists(override)) {
      ROS_INFO_STREAM("bus: using user override " << override.toStdString());
      return startWithConfigFile(override, error);
    }
    const QString packaged = packageConfigPath();
    if (!packaged.isEmpty()) configPath = packaged.toStdString();
  }
  if (configPath.empty()) {
    lastError_ = QStringLiteral("找不到 bus.yaml，可通过 ~bus_config 指定");
    if (error) *error = lastError_;
    return false;
  }
  return startWithConfigFile(QString::fromStdString(configPath), error);
}

bool BusRuntime::startWithConfigFile(const QString& path, QString* error) {
  if (active_) return true;

  QString configError;
  if (!table_.loadFromFile(path.toStdString(), &configError)) {
    lastError_ = configError;
    if (error) *error = configError;
    ROS_ERROR_STREAM("bus: 配置无效: " << configError.toStdString());
    return false;
  }
  if (!table_.config().enabled) {
    lastError_ = QStringLiteral("总线配置已禁用");
    if (error) *error = lastError_;
    return false;
  }

  slots_.clear();
  slotIndex_.clear();
  subscriptions_.clear();
  for (const auto& spec : table_.topics()) {
    if (!spec.enabled) continue;
    auto slot = std::make_unique<TopicSlot>();
    slot->configure(spec);
    slotIndex_[spec.tid] = slots_.size();
    slots_.push_back(std::move(slot));
  }

  GatewayServer::Handlers handlers;
  handlers.onFrame = [this](ConnId connId, const FrameMeta& meta, std::string body) {
    // HP-Socket 工作线程 -> 主线程
    const BusConnId id = static_cast<BusConnId>(connId);
    QMetaObject::invokeMethod(
        this, [this, id, meta, body]() { handleFrame(id, meta, body); },
        Qt::QueuedConnection);
  };
  handlers.onProtocolError = [this](ConnId connId, const std::string& code) {
    const BusConnId id = static_cast<BusConnId>(connId);
    QMetaObject::invokeMethod(
        this,
        [this, id, code]() {
          ROS_WARN_STREAM("bus: connection " << id << " 分帧失败，断开: " << code);
        },
        Qt::QueuedConnection);
  };
  handlers.onAccepted = [this](ConnId connId) {
    const BusConnId id = static_cast<BusConnId>(connId);
    QMetaObject::invokeMethod(this, [this, id]() { handleAccepted(id); },
                              Qt::QueuedConnection);
  };
  handlers.onClosed = [this](ConnId connId) {
    const BusConnId id = static_cast<BusConnId>(connId);
    QMetaObject::invokeMethod(this, [this, id]() { handleClosed(id); },
                              Qt::QueuedConnection);
  };

  std::string serverError;
  if (!server_->start(table_.config(), std::move(handlers), &serverError)) {
    lastError_ = QString::fromStdString(serverError);
    if (error) *error = lastError_;
    ROS_ERROR_STREAM("bus: " << serverError);
    return false;
  }

  QString bridgeError;
  if (!bridge_.start(table_.topics(),
                     [this](std::uint16_t tid, std::string json) {
                       if (TopicSlot* slot = slotFor(tid)) {
                         slot->update(std::move(json));
                       }
                     },
                     &bridgeError)) {
    ROS_WARN_STREAM("bus: 部分话题订阅失败: " << bridgeError.toStdString());
  }

  // 文件服务：沙箱根来自 bus.yaml 的 fs_root；signal_config / perception_config
  // 声明的文件允许在 fs_root 之外按绝对路径读写（仅 read/stat/write）。
  applyFileServiceConfig();

  // 下行发布：为配置里 publish 段声明的 String 话题创建 publisher。
  // 未声明的话题即使客户端发 publish 也会被拒绝（见 publishFromClient）。
  for (const auto& topic : table_.config().publishTopics) {
    bridge_.declareStringPublisher(topic);
  }

  if (table_.config().bind != "127.0.0.1" && table_.config().bind != "localhost") {
    ROS_WARN("bus: 监听 %s 且未启用鉴权（本期设计如此），请确保仅在可信车载网络暴露",
             table_.config().bind.c_str());
  }

  tick_.setInterval(table_.config().drainIntervalMs);
  tick_.start();
  configPath_ = path;
  startedAtMs_ = QDateTime::currentMSecsSinceEpoch();
  active_ = true;
  if (perceptionBridge_) {
    perceptionBridge_->setEnabled(perceptionBackend_ && perceptionBackend_->ready());
  }
  lastError_.clear();
  emit statusChanged(QStringLiteral("数据接口已启动：%1:%2，%3 个话题")
                         .arg(QString::fromStdString(table_.config().bind))
                         .arg(table_.config().port)
                         .arg(slots_.size()));
  ROS_INFO_STREAM("bus: listening on " << table_.config().bind << ":"
                                       << table_.config().port << " topics="
                                       << slots_.size());
  return true;
}

QString BusRuntime::userOverridePath() { return busUserConfigPath(); }

QString BusRuntime::packageConfigPath() { return busPackageConfigPath(); }

bool BusRuntime::reloadFromText(const std::string& yamlText, QString* error,
                                bool* connectionsPreserved) {
  if (connectionsPreserved != nullptr) *connectionsPreserved = false;

  // 只写用户覆盖文件：不修改包内配置，也不影响其注释与版本管理。
  const QString path = userOverridePath();
  if (path.isEmpty()) {
    if (error) *error = QStringLiteral("无法确定用户配置目录");
    return false;
  }

  // 先校验，避免把坏配置落盘导致下次启动失败。
  TopicTable candidate;
  QString configError;
  if (!candidate.loadFromText(yamlText, &configError)) {
    if (error) *error = configError;
    return false;
  }

  const QFileInfo info(path);
  if (!info.dir().exists() && !QDir().mkpath(info.dir().absolutePath())) {
    if (error) *error = QStringLiteral("无法创建目录 %1").arg(info.dir().absolutePath());
    return false;
  }

  const QString tempPath = path + QStringLiteral(".tmp");
  {
    std::ofstream out(tempPath.toStdString(), std::ios::trunc);
    if (!out) {
      if (error) *error = QStringLiteral("无法写入 %1").arg(tempPath);
      return false;
    }
    out << yamlText;
  }

  // 只有监听端点变化才必须重绑端口；频率与启用状态可以原地生效。
  const bool wasRunning = active_;
  const bool endpointSame = wasRunning &&
                            candidate.config().bind == table_.config().bind &&
                            candidate.config().port == table_.config().port;

  if (endpointSame) {
    if (!applyInPlace(candidate, error)) {
      QFile::remove(tempPath);
      return false;
    }
    if (connectionsPreserved != nullptr) *connectionsPreserved = true;
  } else {
    stop();
    if (!startWithConfigFile(tempPath, error)) {
      // 回滚：保证界面不会“保存后反而不可用”。
      const QString previous = QFileInfo::exists(path) ? path : packageConfigPath();
      if (!previous.isEmpty()) startWithConfigFile(previous, nullptr);
      QFile::remove(tempPath);
      return false;
    }
    emit endpointChanged(QString::fromStdString(table_.config().bind), table_.config().port);
  }

  if (QFileInfo::exists(path)) QFile::remove(path + QStringLiteral(".bak"));
  QFile::rename(path, path + QStringLiteral(".bak"));
  QFile::rename(tempPath, path);
  configPath_ = path;
  ROS_INFO_STREAM("bus: settings saved to " << path.toStdString()
                                            << (endpointSame ? " (hot apply)" : " (restarted)"));
  return true;
}

void BusRuntime::applyFileServiceConfig() {
  vehicleLogService_.setRoot(QString::fromStdString(table_.config().logRoot));
  std::string fsRoot = table_.config().fsRoot;
  if (!fsRoot.empty() && fsRoot.rfind("~/", 0) == 0) {
    const char* home = std::getenv("HOME");
    if (home != nullptr) fsRoot = std::string(home) + fsRoot.substr(1);
  }
  fileService_.setRoot(QString::fromStdString(fsRoot));

  signalOutputs_ = QString::fromStdString(table_.config().signalOutputsFile).trimmed();
  signalConstraints_ = QString::fromStdString(table_.config().signalConstraintsFile).trimmed();
  perceptionConfig_ = QString::fromStdString(table_.config().perceptionConfigFile).trimmed();
  if (signalOutputs_.isEmpty() || signalConstraints_.isEmpty()) {
    signalOutputs_.clear();
    signalConstraints_.clear();
  }

  // 白名单：signal_config 两份 + perception_config 一份；都可在 fs_root 之外
  // 按绝对路径 read/stat（write 沿用同一套放行规则）。
  const QStringList allowed = allowedBusFiles(table_.config());
  fileService_.setAllowedFiles(allowed);

  if (!fsRoot.empty()) {
    ROS_INFO_STREAM("bus: 文件服务沙箱 " << fsRoot);
  } else {
    ROS_WARN("bus: 未配置 fs_root，文件请求将被拒绝");
  }
  if (!fileService_.ready()) {
    if (!allowed.isEmpty()) {
      ROS_WARN("bus: fs_root 无效，signal_config/perception_config 不生效（不会在 pong 中上报）");
    }
    signalOutputs_.clear();
    signalConstraints_.clear();
    perceptionConfig_.clear();
    return;
  }
  if (!signalOutputs_.isEmpty()) {
    ROS_INFO_STREAM("bus: 车体配置 outputs=" << signalOutputs_.toStdString()
                                            << " constraints=" << signalConstraints_.toStdString());
    if (!QFileInfo::exists(signalOutputs_)) {
      ROS_WARN_STREAM("bus: 声光配置文件不存在，仍会上报路径: " << signalOutputs_.toStdString());
    }
    if (!QFileInfo::exists(signalConstraints_)) {
      ROS_WARN_STREAM("bus: 业务约束文件不存在，仍会上报路径: " << signalConstraints_.toStdString());
    }
  }
  if (!perceptionConfig_.isEmpty()) {
    ROS_INFO_STREAM("bus: 感知配置模板 perception_config=" << perceptionConfig_.toStdString());
    if (!QFileInfo::exists(perceptionConfig_)) {
      ROS_WARN_STREAM("bus: 感知配置模板不存在，仍会上报路径: " << perceptionConfig_.toStdString());
    }
  }
}

bool BusRuntime::applyInPlace(const TopicTable& candidate, QString* error) {
  // 保留 TCP 连接，只重建槽表与 ROS 订阅：无数据断流窗口，客户端无需重连。
  const std::vector<TopicSpec>& specs = candidate.topics();
  std::vector<std::unique_ptr<TopicSlot>> newSlots;
  std::map<std::uint16_t, std::size_t> newIndex;
  for (const auto& spec : specs) {
    if (!spec.enabled) continue;
    auto slot = std::make_unique<TopicSlot>();
    slot->configure(spec);
    newIndex[spec.tid] = newSlots.size();
    newSlots.push_back(std::move(slot));
  }
  if (newSlots.empty()) {
    if (error) *error = QStringLiteral("至少需要启用一个话题");
    return false;
  }

  bridge_.stop();
  QString bridgeError;
  const bool bridged = bridge_.start(
      specs,
      [this](std::uint16_t tid, std::string json) {
        if (TopicSlot* slot = slotFor(tid)) slot->update(std::move(json));
      },
      &bridgeError);

  slots_ = std::move(newSlots);
  slotIndex_ = std::move(newIndex);
  // 内存配置必须同步更新，否则界面回显与 tid 查找都会读到旧值。
  table_ = candidate;
  // 沙箱根/车体配置白名单也要跟着热更新，否则 pong 会一直上报旧路径。
  applyFileServiceConfig();

  // 已停用的话题要从各连接的订阅集合移除，否则会继续被计入扇出统计。
  for (auto& entry : subscriptions_) {
    for (auto it = entry.second.begin(); it != entry.second.end();) {
      it = slotIndex_.count(*it) == 0 ? entry.second.erase(it) : std::next(it);
    }
  }

  if (!bridged) {
    ROS_WARN_STREAM("bus: 部分话题订阅失败: " << bridgeError.toStdString());
  }
  emit statusChanged(QStringLiteral("数据接口配置已热更新，%1 个话题")
                         .arg(slots_.size()));
  return true;
}

void BusRuntime::stop() {
  if (!active_) return;
  tick_.stop();
  bridge_.stop();
  filePool_.waitForDone();
  vehicleLogService_.stop();
  server_->stop();
  subscriptions_.clear();
  slots_.clear();
  slotIndex_.clear();
  if (perceptionBridge_) perceptionBridge_->setEnabled(false);
  active_ = false;
  emit statusChanged(QStringLiteral("数据接口已停止"));
}

TopicSlot* BusRuntime::slotFor(std::uint16_t tid) {
  const auto it = slotIndex_.find(tid);
  if (it == slotIndex_.end()) return nullptr;
  return slots_[it->second].get();
}

bool BusRuntime::topicStatus(std::uint16_t tid, TopicStatus* status) const {
  if (status == nullptr) return false;
  const auto it = slotIndex_.find(tid);
  if (it == slotIndex_.end()) return false;
  const TopicSlot& slot = *slots_[it->second];
  status->hasValue = slot.hasValue();
  status->seq = slot.lastSeq();
  status->published = slot.publishedCount();
  status->lastUpdateMs = slot.lastUpdateMs();
  status->bytes = slot.lastBytes();
  status->subscribers = 0;
  for (const auto& entry : subscriptions_) {
    if (entry.second.count(tid) != 0) ++status->subscribers;
  }
  return true;
}

bool BusRuntime::latestPayload(std::uint16_t tid, std::string* out) const {
  const auto it = slotIndex_.find(tid);
  if (it == slotIndex_.end()) return false;
  return slots_[it->second]->latestPayload(out);
}

void BusRuntime::onTick() {
  bridge_.drain();
  publishDue(steadyNowNs());
}

void BusRuntime::publishDue(std::int64_t nowNs) {
  if (subscriptions_.empty()) return;

  for (auto& slot : slots_) {
    const TopicSpec& spec = slot->spec();

    // 没有订阅者就不要推进 seq：否则 seq 会被无人接收的话题持续消耗，
    // 既浪费编码开销，也让“seq 在涨 = 有人在收”这个判断失效。
    bool hasSubscriber = false;
    for (const auto& entry : subscriptions_) {
      if (entry.second.count(spec.tid) != 0) {
        hasSubscriber = true;
        break;
      }
    }
    if (!hasSubscriber) continue;

    const std::int64_t periodNs = spec.rateHz > 0 ? 1000000000LL / spec.rateHz : 0;
    std::string payload;
    // seq/flags 只服务于旧的帧头语义，信封里不带，这里不再需要。
    if (!slot->poll(nowNs, periodNs, &payload, nullptr, nullptr)) continue;

    const std::string body = spec.cloudChannel
                                 ? std::move(payload)
                                 : wrapEnvelopeBody(spec.name, spec.type, payload);
    for (auto& entry : subscriptions_) {
      if (entry.second.count(spec.tid) == 0) continue;
      const FrameMeta& meta = connectionMeta_.at(entry.first);
      const bool cloudConnection =
          meta.version == ProtocolVersion::V2 && meta.channel == Channel::Cloud;
      if (cloudConnection != spec.cloudChannel) continue;
      if (spec.cloudChannel && body.size() > table_.config().maxFrameBytes) {
        ++droppedFrames_;
        continue;
      }
      if (server_->pendingBytes(entry.first) > table_.config().backpressureBytes) {
        ++droppedFrames_;
        continue;  // 慢客户端丢帧，latest 语义天然可丢
      }
      if (sendTo(entry.first, body)) {
        ++publishedFrames_;
      } else {
        ++droppedFrames_;
      }
    }
  }
}

std::string BusRuntime::wrapEnvelopeBody(const std::string& topic,
                                         const std::string& configuredType,
                                         const std::string& payloadJson) const {
  // bus.yaml 里写 type: auto 时，真实类型由 RosBridge 运行时解析并写进
  // payload 的 _type 字段；信封的 msg_type 必须用真实类型，否则下游按
  // pkg/Type 校验会判为非法。
  std::string msgType = configuredType;
  if (msgType.empty() || msgType == "auto") {
    msgType = extractTypeFromPayload(payloadJson);
    if (msgType.empty()) msgType = "unknown/Unknown";
  }

  // body 结构：topic / op / mode / msg_type / content
  std::string body;
  body.reserve(topic.size() + msgType.size() + payloadJson.size() + 96);
  body += "{\"topic\":\"";
  body += topic;
  body += "\",\"op\":\"publish\",\"msg_type\":\"";
  body += msgType;
  body += "\",\"content\":";
  body += payloadJson.empty() ? "{}" : payloadJson;
  body += "}";
  return body;
}

std::string BusRuntime::extractTypeFromPayload(const std::string& payloadJson) {
  // 只在 payload 顶层找 "_type":"..."，避免为了取一个字段做完整 JSON 解析。
  static const std::string key = "\"_type\":\"";
  const auto pos = payloadJson.find(key);
  if (pos == std::string::npos) return {};
  const auto start = pos + key.size();
  const auto end = payloadJson.find('"', start);
  if (end == std::string::npos) return {};
  return payloadJson.substr(start, end - start);
}

void BusRuntime::handleAccepted(BusConnId connId) {
  // 首帧才会知道 v1/v2 与 channel；先保持空订阅，避免 v2 三连接重复收话题。
  subscriptions_[connId].clear();
  // v1 兼容兜底：旧客户端可能只收不发；200ms 内没有首帧就按 v1 全推。
  QTimer::singleShot(200, this, [this, connId]() {
    if (connectionMeta_.find(connId) != connectionMeta_.end()) return;
    if (subscriptions_.find(connId) == subscriptions_.end()) return;
    connectionMeta_[connId] = FrameMeta{ProtocolVersion::V1, Channel::None};
    for (const auto& slot : slots_) {
      if (!slot->spec().cloudChannel) subscriptions_[connId].insert(slot->spec().tid);
    }
  });
}

void BusRuntime::handleClosed(BusConnId connId) {
  vehicleLogService_.disconnected(static_cast<quint64>(connId));
  if (perceptionBridge_) perceptionBridge_->connectionClosed(static_cast<quint64>(connId));
  subscriptions_.erase(connId);
  connectionMeta_.erase(connId);
}

void BusRuntime::handleFrame(BusConnId connId, const FrameMeta& meta, std::string body) {
  const auto metaIt = connectionMeta_.find(connId);
  if (metaIt == connectionMeta_.end()) {
    connectionMeta_[connId] = meta;
    // v1 兼容：首帧后全推；v2：只有 channel 1 推话题，2/3 保持空。
    if (meta.version == ProtocolVersion::V1 || meta.channel == Channel::Realtime) {
      for (const auto& slot : slots_) {
        if (!slot->spec().cloudChannel) subscriptions_[connId].insert(slot->spec().tid);
      }
    } else {
      subscriptions_[connId].clear();
    }
  } else if (metaIt->second.version != meta.version ||
             (meta.version == ProtocolVersion::V2 && metaIt->second.channel != meta.channel)) {
    sendStatus(connId, "channel-mismatch", "同一连接的版本/通道不一致");
    return;
  }

  // 上行控制帧。协议 v1.1 定义三类：ping / subscribe / publish。
  // 不认识的 op 只记日志并回一条 status，绝不静默丢弃——
  // 否则现场排查时"发了没反应"是最难定位的故障。
  if (body.compare(0, 4, "VLG1") == 0) {
    if (meta.version != ProtocolVersion::V2 || meta.channel != Channel::File) {
      sendStatus(connId, "channel-mismatch", "vehicle logs require the v2 file channel");
      return;
    }
    vehicleLogService_.request(static_cast<quint64>(connId), QByteArray::fromStdString(body),
                               static_cast<int>(kMaxFileBodyBytes), [this, connId](const QByteArray& reply) {
      if (server_->pendingBytes(connId) >= 8 * 1024 * 1024) return false;
      return server_->sendFrame(connId, std::string_view(reply.constData(), reply.size()));
    });
    return;
  }

  QJsonParseError parseError{};
  const QJsonDocument document =
      QJsonDocument::fromJson(QByteArray::fromStdString(body), &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
    sendStatus(connId, "bad-json", parseError.errorString().toStdString());
    return;
  }

  const QJsonObject object = document.object();
  const std::string op = object.value(QStringLiteral("op")).toString().toStdString();
  const QJsonObject content = object.value(QStringLiteral("content")).toObject();

  // 感知控制帧用 op=subscribe（旧版 op=perception），topic 必须是感知专用入口；
  // 其他 subscribe（/ant_ui/link 的话题订阅规则）仍走下面的通用话题订阅分支。
  const QString frameTopic = object.value(QStringLiteral("topic")).toString();
  const bool perceptionControl =
      op == "perception" ||
      (op == "subscribe" && (frameTopic == QStringLiteral("/ant_ui/perception/rpc") ||
                             frameTopic == QStringLiteral("/ant_ui/perception/event")));
  if (perceptionControl && perceptionBridge_) {
    perceptionBridge_->handleFrame(static_cast<quint64>(connId),
                                   static_cast<int>(meta.channel), object);
    return;
  }

  if (meta.version == ProtocolVersion::V2 && (op == "publish" || op == "add")) {
    const QString mode = content.value(QStringLiteral("mode")).toString().trimmed();
    if (mode.isEmpty()) {
      sendStatus(connId, "missing-mode", "v2 业务帧缺少 content.mode");
      return;
    }
    int expected = 0;
    if (mode == QStringLiteral("data")) expected = 1;
    else if (mode == QStringLiteral("file")) expected = 2;
    else if (mode == QStringLiteral("cloud")) expected = 3;
    else {
      sendStatus(connId, "invalid-mode", mode.toStdString());
      return;
    }
    if (expected != static_cast<int>(meta.channel)) {
      sendStatus(connId, "mode-channel-mismatch",
                 "content.mode 与帧头 channel 不一致");
      return;
    }
  }

  if (op == "ping") {
    replyPong(connId, content);
    return;
  }
  if (op == "subscribe") {
    applySubscription(connId, content);
    return;
  }
  if (op == "fs") {
    handleFileRequest(connId, object);
    return;
  }
  if (op == "publish") {
    ROS_DEBUG_STREAM("bus: 收到下行发布请求 " << body.size() << " 字节");
    publishFromClient(connId, object);
    return;
  }

  sendStatus(connId, "unknown-op", op);
}

bool BusRuntime::sendTo(BusConnId connId, const std::string& body) {
  if (!server_) return false;
  const auto it = connectionMeta_.find(connId);
  if (it == connectionMeta_.end()) return server_->sendFrame(connId, body);
  return server_->sendFrame(connId, it->second, body);
}

void BusRuntime::handleFileRequest(BusConnId connId, const QJsonObject& object) {
  // 只入队；文件 IO/哈希在 worker 池里执行，主线程不再阻塞。
  filePool_.start(new BusFileTask(this, connId, object));
}

void BusRuntime::sendFileResponse(BusConnId connId, const QJsonObject& response) {
  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/fs"));
  envelope.insert(QStringLiteral("op"), QStringLiteral("fs"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/FsResponse"));
  envelope.insert(QStringLiteral("content"), response);
  sendTo(connId, toCompactJson(envelope));
}

void BusRuntime::sendStatus(BusConnId connId, const std::string& code,
                            const std::string& message) {
  ErrorCode errorCode = ErrorCode::Success;
  if (code == "bad-json") errorCode = ErrorCode::FrameParse;
  else if (code == "missing-mode") errorCode = ErrorCode::MissingParam;
  else if (code == "channel-mismatch" || code == "unknown-op" ||
           code == "invalid-mode" || code == "mode-channel-mismatch") {
    errorCode = ErrorCode::InvalidMode;
  }
  else if (code == "unknown-topic" || code == "publish-rejected") errorCode = ErrorCode::RealtimeCommand;

  QJsonObject content;
  content.insert(QStringLiteral("state"), QString::fromStdString(code));
  content.insert(QStringLiteral("code"), errorCodeValue(errorCode));
  if (!message.empty()) content.insert(QStringLiteral("error"), QString::fromStdString(message));
  // 便于客户端区分"成功"与"失败"：state 是稳定的机器可读值。
  content.insert(QStringLiteral("ok"), errorCode == ErrorCode::Success);

  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/link"));
  envelope.insert(QStringLiteral("op"), QStringLiteral("status"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/Status"));
  envelope.insert(QStringLiteral("content"), content);

  sendTo(connId, toCompactJson(envelope));
}

void BusRuntime::replyPong(BusConnId connId, const QJsonObject& pingContent) {
  QJsonObject content;
  content.insert(QStringLiteral("seq"),
                 static_cast<double>(pingContent.value(QStringLiteral("seq")).toInt()));
  // 原样回显客户端时间戳：RTT 由客户端自己算，服务端不猜时钟偏差。
  content.insert(QStringLiteral("ts_ms"),
                 static_cast<double>(pingContent.value(QStringLiteral("ts_ms")).toDouble()));
  content.insert(QStringLiteral("code"), errorCodeValue(ErrorCode::Success));
  content.insert(QStringLiteral("rx_frames"), static_cast<double>(publishedFrames_));
  content.insert(QStringLiteral("dropped"), static_cast<double>(droppedFrames_));
  content.insert(QStringLiteral("uptime_ms"),
                 static_cast<double>(QDateTime::currentMSecsSinceEpoch() - startedAtMs_));
  content.insert(QStringLiteral("clients"), server_ ? static_cast<int>(server_->connectionCount()) : 0);

  QJsonArray caps;
  content.insert(QStringLiteral("vehicle_log_state"),
                 vehicleLogService_.ready() ? QStringLiteral("ready") : QStringLiteral("unconfigured"));
  if (vehicleLogService_.ready()) caps.append(QStringLiteral("vehicle-log-download"));
  if (fileService_.ready()) caps.append(QStringLiteral("file-service"));
  const auto metaIt = connectionMeta_.find(connId);
  if (metaIt != connectionMeta_.end() &&
      metaIt->second.version == ProtocolVersion::V2) {
    caps.append(QStringLiteral("v2-multichannel"));
    caps.append(QStringLiteral("cloud-topics"));
    if (perceptionBridgeEnabled()) caps.append(QStringLiteral("perception-console"));
  }
  // 车体配置：只有文件服务可用时才上报（客户端据此把「车体配置」切到车体侧）。
  if (fileService_.ready() && !signalOutputs_.isEmpty() && !signalConstraints_.isEmpty()) {
    caps.append(QStringLiteral("signal-config"));
    QJsonObject signalConfig;
    signalConfig.insert(QStringLiteral("outputs"), signalOutputs_);
    signalConfig.insert(QStringLiteral("constraints"), signalConstraints_);
    content.insert(QStringLiteral("signal_config"), signalConfig);
  }
  // 感知配置模板：部署工具页「感知配置」下拉的 runtime.yaml；同样只在文件服务
  // 可用时上报，客户端据此把下拉切到车体文件。
  if (fileService_.ready() && !perceptionConfig_.isEmpty()) {
    caps.append(QStringLiteral("perception-config"));
    QJsonObject perceptionConfig;
    perceptionConfig.insert(QStringLiteral("path"), perceptionConfig_);
    content.insert(QStringLiteral("perception_config"), perceptionConfig);
  }
  if (!caps.isEmpty()) content.insert(QStringLiteral("capabilities"), caps);

  QJsonArray topics;
  for (const auto& slot : slots_) {
    const TopicSpec& spec = slot->spec();
    QJsonObject item;
    item.insert(QStringLiteral("topic"), QString::fromStdString(spec.name));
    item.insert(QStringLiteral("tid"), spec.tid);
    item.insert(QStringLiteral("rate_hz"), spec.rateHz);
    if (spec.cloudChannel) item.insert(QStringLiteral("channel"), 3);
    topics.append(item);
  }
  content.insert(QStringLiteral("topics"), topics);

  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/link"));
  envelope.insert(QStringLiteral("op"), QStringLiteral("pong"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/Pong"));
  envelope.insert(QStringLiteral("content"), content);

  sendTo(connId, toCompactJson(envelope));
}

void BusRuntime::applySubscription(BusConnId connId, const QJsonObject& content) {
  const QJsonArray topics = content.value(QStringLiteral("topics")).toArray();
  const FrameMeta& meta = connectionMeta_.at(connId);
  const bool cloudConnection =
      meta.version == ProtocolVersion::V2 && meta.channel == Channel::Cloud;
  if (meta.version == ProtocolVersion::V2 && meta.channel == Channel::File) {
    subscriptions_[connId].clear();
    if (!topics.isEmpty()) sendStatus(connId, "channel-mismatch", "文件通道不接受话题订阅");
    return;
  }
  if (topics.isEmpty()) {
    auto& wanted = subscriptions_[connId];
    wanted.clear();
    if (!cloudConnection) {
      for (const auto& slot : slots_) {
        if (!slot->spec().cloudChannel) wanted.insert(slot->spec().tid);
      }
    }
    sendStatus(connId, cloudConnection ? "subscribed" : "subscribe-all",
               cloudConnection ? "0" : "");
    return;
  }

  std::set<std::uint16_t> wanted;
  std::vector<std::string> unknown;
  for (const auto& value : topics) {
    const std::string name = value.toString().toStdString();
    bool found = false;
    for (const auto& slot : slots_) {
      if (slot->spec().name == name) {
        if (slot->spec().cloudChannel == cloudConnection) wanted.insert(slot->spec().tid);
        found = true;
        break;
      }
    }
    if (!found) unknown.push_back(name);
  }

  subscriptions_[connId] = wanted;
  ROS_INFO_STREAM("bus: 连接 " << connId << " 订阅 " << wanted.size() << " 个话题");
  if (!unknown.empty()) {
    std::string joined;
    for (const auto& name : unknown) {
      if (!joined.empty()) joined += ",";
      joined += name;
    }
    sendStatus(connId, "unknown-topic", joined);
  }
  if (cloudConnection) sendStatus(connId, "subscribed", std::to_string(wanted.size()));
}

void BusRuntime::publishFromClient(BusConnId connId, const QJsonObject& object) {
  // 下行发布需要把 JSON 反序列化成 ROS 消息。通用反射的反向序列化没有现成实现，
  // 因此本期只支持在 bus.yaml 的 publish 段显式声明的 std_msgs/String 话题；
  // 其它情况明确回错误，不做"看起来成功"的假动作。
  const std::string topic = object.value(QStringLiteral("topic")).toString().toStdString();
  const QJsonValue content = object.value(QStringLiteral("content"));

  std::string text;
  if (content.isString()) {
    text = content.toString().toStdString();
  } else if (content.isObject()) {
    const QJsonObject contentObject = content.toObject();
    if (contentObject.contains(QStringLiteral("data"))) {
      text = contentObject.value(QStringLiteral("data")).toString().toStdString();
    } else {
      text = QJsonDocument(contentObject).toJson(QJsonDocument::Compact).toStdString();
    }
  } else {
    text = QJsonDocument(QJsonArray()).toJson(QJsonDocument::Compact).toStdString();
  }

  if (!bridge_.publishString(topic, text)) {
    sendStatus(connId, "publish-rejected",
               topic + " 未在 bus.yaml 的 publish 段声明或类型不支持");
    return;
  }
  // 成功时把话题名放在 status 帧的 topic 字段，error 只用于失败原因。
  ROS_INFO_STREAM("bus: 已下行发布到 " << topic);
  sendStatus(connId, "published", std::string());
}

}  // namespace bus
}  // namespace forklift_nav
