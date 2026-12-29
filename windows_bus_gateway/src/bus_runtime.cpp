#include "windows_bus_gateway/bus_runtime.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QMetaObject>

#include <ros/console.h>
#include <ros/master.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "windows_bus_gateway/bus_paths.h"
#include "windows_bus_gateway/encoder.h"
#include "windows_bus_gateway/error_code.h"
#include "windows_bus_gateway/gateway_server.h"
#include "windows_bus_gateway/perception_bridge.h"
#include "windows_bus_gateway/protocol_rules.h"

namespace busgw {
namespace {

std::int64_t steadyNowNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

/** @brief 监听端点的可读文本；配置了自身 IP 时一并告知（仅展示，不影响监听）。 */
QString endpointText(const BusConfig& config) {
  QString text = QStringLiteral("%1:%2")
                     .arg(QString::fromStdString(config.bind))
                     .arg(config.port);
  if (!config.selfIp.empty()) {
    text += QStringLiteral("（自身 IP %1）").arg(QString::fromStdString(config.selfIp));
  }
  return text;
}

/**
 * @brief 展开配置里的 `~` / `~/...` 为运行用户 `$HOME`。
 *
 * 只处理这两种写法（`~user/...` 现场不用，原样返回）。`HOME` 取不到时返回
 * 空串，调用方按“未配置”处理，避免把字面量 `~/` 当成合法路径。
 */
QString expandHome(const std::string& raw) {
  const QString path = QString::fromStdString(raw).trimmed();
  if (path.isEmpty()) return path;
  if (path != QStringLiteral("~") && !path.startsWith(QStringLiteral("~/"))) return path;
  const char* home = std::getenv("HOME");
  if (home == nullptr || home[0] == '\0') return QString();
  if (path == QStringLiteral("~")) return QString::fromLocal8Bit(home);
  return QString::fromLocal8Bit(home) + path.mid(1);
}

/**
 * @brief 从完整话题表筛出真正建槽/订阅的静态话题。
 *
 * 过滤条件：topics.enabled=true 且通过 topic_allowlist（白名单关闭时恒通过）。
 * 被白名单挡掉的话题连 ROS 订阅都不建立，避免“订阅了再丢弃”的无谓解码。
 */
std::vector<TopicSpec> activeTopics(const BusConfig& config,
                                    const std::vector<TopicSpec>& topics,
                                    std::size_t* skipped) {
  std::vector<TopicSpec> active;
  active.reserve(topics.size());
  for (const auto& spec : topics) {
    if (!spec.enabled) continue;
    if (!config.topicAllowlist.allows(spec.name)) {
      if (skipped != nullptr) ++*skipped;
      continue;
    }
    active.push_back(spec);
  }
  return active;
}

}  // namespace

BusRuntime::BusRuntime(QObject* parent)
    : QObject(parent), server_(std::make_unique<GatewayServer>()) {
  tick_.setTimerType(Qt::PreciseTimer);
  tick_.setInterval(10);
  connect(&tick_, &QTimer::timeout, this, &BusRuntime::onTick);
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
    perceptionBridge_->setSender([this](quint64 connId, int, const QByteArray& body) {
      if (!server_) return;
      server_->sendFrame(static_cast<ConnId>(connId),
                         std::string_view(body.constData(), static_cast<std::size_t>(body.size())));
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
    // 三级回退：新用户配置 > 旧用户配置（迁移兼容） > 包内默认。
    bool usedLegacy = false;
    const QString effective = busEffectiveConfigPath(&usedLegacy);
    if (!effective.isEmpty()) {
      if (usedLegacy) {
        ROS_WARN_STREAM("bus: 正在使用旧位置配置 " << effective.toStdString()
                        << "；建议移动到 " << busUserConfigPath().toStdString());
      } else {
        ROS_INFO_STREAM("bus: using config " << effective.toStdString());
      }
      return startWithConfigFile(effective, error);
    }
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
  cloudFlows_.clear();
  connectionMeta_.clear();
  connGeneration_.clear();
  nextGeneration_ = 0;
  connRules_.clear();
  budgets_.clear();
  lastWantedMs_.clear();
  lastDiscoveryMs_ = 0;

  std::size_t skippedStatic = 0;
  const std::vector<TopicSpec> active =
      activeTopics(table_.config(), table_.topics(), &skippedStatic);
  // 白名单可能把静态话题全部挡掉；只要 discovery 仍开就允许启动，
  // 由动态发现补进名单内的话题。两者都没有时启动没有意义，直接报错。
  if (active.empty() && !table_.config().discovery.enabled) {
    lastError_ = QStringLiteral(
        "没有可用的话题：topics 全部禁用或被 topic_allowlist 过滤，且 discovery 已关闭");
    if (error) *error = lastError_;
    ROS_ERROR_STREAM("bus: " << lastError_.toStdString());
    return false;
  }
  for (const auto& spec : active) {
    auto slot = std::make_unique<TopicSlot>();
    slot->configure(spec);
    slotIndex_[spec.tid] = slots_.size();
    slots_.push_back(std::move(slot));
  }
  // 自动发现的状态与静态槽表一起就绪：静态 tid 保留，动态从空开始。
  registry_.reset(active, table_.config().discovery, table_.config().topicAllowlist);
  {
    std::vector<std::string> downlink;
    downlink.reserve(table_.config().publishSpecs.size());
    for (const auto& spec : table_.config().publishSpecs) downlink.push_back(spec.name);
    registry_.setDownlinkTopics(downlink);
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
  if (!bridge_.start(active,
                     [this](std::uint16_t tid, std::string json) {
                       if (TopicSlot* slot = slotFor(tid)) {
                         slot->update(std::move(json));
                       }
                     },
                     &bridgeError)) {
    ROS_WARN_STREAM("bus: 部分话题订阅失败: " << bridgeError.toStdString());
  }

  // 文件服务：沙箱根 + 车体配置白名单都来自 bus.yaml（`~/` 在这里展开）。
  applyFileServiceConfig();

  // 下行发布：为配置里 publish 段声明的话题创建 publisher。
  // 支持 std_msgs/String、geometry_msgs/TwistStamped 与
  // warehouse_msgs/KeyboardControl；未声明的话题即使客户端发 publish 也会被拒绝。
  for (const auto& spec : table_.config().publishSpecs) {
    bridge_.declarePublish(spec);
  }
  if (table_.config().findPublish("/twist_deploy") == nullptr) {
    ROS_WARN("bus: publish 段未声明 /twist_deploy；ant_ui 键位控制会被 "
             "publish-rejected 拒绝（检查实际使用的 bus.yaml）");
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
  if (perceptionBridge_ && perceptionBackend_ && perceptionBackend_->ready()) {
    perceptionBridge_->setEnabled(true);
  }
  lastError_.clear();
  const BusConfig& config = table_.config();
  if (config.topicAllowlist.enabled) {
    ROS_INFO_STREAM("bus: topic_allowlist 已启用，允许 "
                    << config.topicAllowlist.topics.size() << " 个话题");
  }
  if (skippedStatic > 0) {
    ROS_WARN_STREAM("bus: topic_allowlist 跳过了 " << skippedStatic
                                                   << " 个未列入名单的静态话题");
  }
  emit statusChanged(QStringLiteral("数据接口已启动：%1，%2 个话题")
                         .arg(endpointText(config))
                         .arg(slots_.size()));
  std::string selfIpField;
  if (!config.selfIp.empty()) selfIpField = " self_ip=" + config.selfIp;
  ROS_INFO_STREAM("bus: listening on " << config.bind << ":" << config.port
                                       << selfIpField << " topics=" << slots_.size());
  return true;
}

void BusRuntime::applyFileServiceConfig() {
  vehicleLogService_.setRoot(QString::fromStdString(table_.config().logRoot));
  const BusConfig& config = table_.config();
  const QString root = expandHome(config.fsRoot);
  fileService_.setRoot(root);
  signalOutputs_.clear();
  signalConstraints_.clear();

  if (root.isEmpty()) {
    fileService_.setAllowedFiles({});
    ROS_WARN("bus: 未配置 fs_root，文件请求将被拒绝");
    return;
  }
  ROS_INFO_STREAM("bus: 文件服务沙箱 " << root.toStdString());
  if (!QFileInfo(root).isDir()) {
    // 沙箱目录不存在：文件服务整体不可用（ready() 为 false），车体配置也不上报，
    // 避免客户端拿着一个读不到的文件路径去打开对话框。
    fileService_.setAllowedFiles({});
    ROS_WARN_STREAM("bus: fs_root 不存在，文件服务与 signal_config 均不生效："
                    << root.toStdString());
    return;
  }

  // 车体配置（声光输出 / 业务状态约束）：两条必须成对、不相同、且展开后是绝对路径。
  const QString outputs = expandHome(config.signalOutputs);
  const QString constraints = expandHome(config.signalConstraints);
  if (outputs.isEmpty() && constraints.isEmpty()) {
    fileService_.setAllowedFiles({});
    return;  // 未配置：pong 不带 signal_config，客户端回退本机布局
  }
  fileService_.setAllowedFiles({});
  if (outputs.isEmpty() || constraints.isEmpty()) {
    ROS_WARN("bus: signal_config 的 outputs / constraints 必须同时配置，整组忽略");
    return;
  }
  if (!QDir::isAbsolutePath(outputs) || !QDir::isAbsolutePath(constraints)) {
    ROS_WARN_STREAM("bus: signal_config 必须是绝对路径或以 ~/ 开头，整组忽略："
                    << outputs.toStdString() << " / " << constraints.toStdString());
    return;
  }
  if (QDir::cleanPath(outputs) == QDir::cleanPath(constraints)) {
    ROS_WARN("bus: signal_config 的 outputs 与 constraints 不能是同一个文件，整组忽略");
    return;
  }

  signalOutputs_ = outputs;
  signalConstraints_ = constraints;
  fileService_.setAllowedFiles({outputs, constraints});
  ROS_INFO_STREAM("bus: 车体配置 声光=" << outputs.toStdString()
                                        << " 约束=" << constraints.toStdString());
  // 路径合法就照常上报（客户端可以新建这两份文件），文件缺失只提示，
  // 避免把“路径写错了”和“还没人建过”混成同一个失败。
  for (const QString& file : {outputs, constraints}) {
    if (!QFileInfo::exists(file)) {
      ROS_WARN_STREAM("bus: 车体配置文件当前不存在，客户端可新建：" << file.toStdString());
    }
  }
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

bool BusRuntime::applyInPlace(const TopicTable& candidate, QString* error) {
  // 保留 TCP 连接，只重建槽表与 ROS 订阅：无数据断流窗口，客户端无需重连。
  std::size_t skippedStatic = 0;
  const std::vector<TopicSpec> active =
      activeTopics(candidate.config(), candidate.topics(), &skippedStatic);

  std::vector<std::unique_ptr<TopicSlot>> newSlots;
  std::map<std::uint16_t, std::size_t> newIndex;
  for (const auto& spec : active) {
    auto slot = std::make_unique<TopicSlot>();
    slot->configure(spec);
    newIndex[spec.tid] = newSlots.size();
    newSlots.push_back(std::move(slot));
  }
  if (newSlots.empty() && !candidate.config().discovery.enabled) {
    if (error) {
      *error = QStringLiteral(
          "没有可用的话题：topics 全部禁用或被 topic_allowlist 过滤，且 discovery 已关闭");
    }
    return false;
  }

  bridge_.stop();
  QString bridgeError;
  const bool bridged = bridge_.start(
      active,
      [this](std::uint16_t tid, std::string json) {
        if (TopicSlot* slot = slotFor(tid)) slot->update(std::move(json));
      },
      &bridgeError);

  slots_ = std::move(newSlots);
  slotIndex_ = std::move(newIndex);
  // 内存配置必须同步更新，否则界面回显与 tid 查找都会读到旧值。
  table_ = candidate;
  // 下行发布：bridge_.stop() 会清空 publishers_，热更新必须按新配置重新声明，
  // 否则 /twist_deploy（KeyboardControl）等点什么就回 publish-rejected：
  // “话题未声明为 warehouse_msgs/KeyboardControl”——静默失效，最难查。
  for (const auto& spec : candidate.config().publishSpecs) {
    bridge_.declarePublish(spec);
  }
  // 单帧上限也可能一起改过：已存在的 v1/v2 连接同步新上限，不必重连。
  if (server_) server_->updateLimits(candidate.config());
  // fs_root / signal_config 可能一起改过：热更新同样要刷新沙箱与白名单。
  applyFileServiceConfig();
  // 热更新后动态话题全部作废，按新策略重新发现；静态槽已在上面的 newSlots 里。
  registry_.reset(active, candidate.config().discovery, candidate.config().topicAllowlist);
  {
    std::vector<std::string> downlink;
    downlink.reserve(candidate.config().publishSpecs.size());
    for (const auto& spec : candidate.config().publishSpecs) downlink.push_back(spec.name);
    registry_.setDownlinkTopics(downlink);
  }
  lastDiscoveryMs_ = 0;
  lastWantedMs_.clear();
  budgets_.clear();

  if (candidate.config().topicAllowlist.enabled) {
    ROS_INFO_STREAM("bus: topic_allowlist 已启用，允许 "
                    << candidate.config().topicAllowlist.topics.size() << " 个话题");
  }
  if (skippedStatic > 0) {
    ROS_WARN_STREAM("bus: topic_allowlist 跳过了 " << skippedStatic
                                                   << " 个未列入名单的静态话题");
  }

  // 已停用的话题要从各连接的订阅集合移除，否则会继续被计入扇出统计。
  for (auto& entry : subscriptions_) {
    for (auto it = entry.second.begin(); it != entry.second.end();) {
      it = slotIndex_.count(*it) == 0 ? entry.second.erase(it) : std::next(it);
    }
  }
  // 订阅规则仍然是名字/模式，按新槽表重新解析一遍。
  {
    std::vector<BusConnId> conns;
    conns.reserve(connRules_.size());
    for (const auto& entry : connRules_) conns.push_back(entry.first);
    for (const BusConnId connId : conns) {
      recomputeSubscriptions(connId);
    }
  }

  if (!bridged) {
    ROS_WARN_STREAM("bus: 部分话题订阅失败: " << bridgeError.toStdString());
  }
  emit statusChanged(QStringLiteral("数据接口配置已热更新：%1，%2 个话题")
                         .arg(endpointText(table_.config()))
                         .arg(slots_.size()));
  return true;
}

void BusRuntime::stop() {
  if (!active_) return;
  tick_.stop();
  if (perceptionBridge_) perceptionBridge_->setEnabled(false);
  bridge_.stop();
  vehicleLogService_.stop();
  server_->stop();
  subscriptions_.clear();
  cloudFlows_.clear();
  connectionMeta_.clear();
  connGeneration_.clear();
  nextGeneration_ = 0;
  connRules_.clear();
  budgets_.clear();
  lastWantedMs_.clear();
  registry_.clearDynamic();
  slots_.clear();
  slotIndex_.clear();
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
  refreshDiscoveredTopics();
  publishDue(steadyNowNs());
}

void BusRuntime::refreshDiscoveredTopics() {
  const DiscoveryConfig& discovery = table_.config().discovery;
  if (!discovery.enabled) return;

  const std::int64_t nowMs = QDateTime::currentMSecsSinceEpoch();
  if (lastDiscoveryMs_ != 0 && nowMs - lastDiscoveryMs_ < discovery.intervalMs) return;
  lastDiscoveryMs_ = nowMs;

  ros::master::V_TopicInfo infos;
  if (!ros::master::getTopics(infos)) {
    ROS_WARN_STREAM_THROTTLE(30.0, "bus: 读取 ROS master 话题目录失败，保留现有话题");
    return;
  }

  std::vector<CatalogEntry> published;
  published.reserve(infos.size());
  for (const auto& info : infos) {
    published.push_back(CatalogEntry{info.name, info.datatype});
  }

  const std::vector<CatalogEntry> added = registry_.update(published);

  for (const auto& entry : added) {
    const std::uint16_t tid = registry_.tidOf(entry.name);
    if (tid == 0 || slotFor(tid) != nullptr) continue;

    TopicSpec spec;
    spec.tid = tid;
    spec.name = entry.name;
    spec.type = entry.type;
    spec.rateHz = discovery.defaultRateHz;
    spec.dynamic = true;

    auto slot = std::make_unique<TopicSlot>();
    slot->configure(spec);
    slotIndex_[tid] = slots_.size();
    slots_.push_back(std::move(slot));

    const bool wanted = !discovery.lazy || anyConnectionWants(entry.name);
    if (wanted && !bridge_.hasSubscription(entry.name)) {
      QString error;
      if (!bridge_.addSubscription(spec, &error)) {
        ROS_WARN_STREAM("bus: 动态订阅 " << entry.name << " 失败: " << error.toStdString());
      }
    }
    ROS_INFO_STREAM("bus: 发现话题 " << entry.name << " (" << entry.type << ") tid=" << tid);
  }

  const std::vector<std::string> removed = registry_.takeRemoved();
  for (const auto& name : removed) {
    dropTopic(name);
  }

  // 目录变化后，所有连接的命中集合都要重算（新话题可能命中模式）。
  if (!added.empty() || !removed.empty()) {
    std::vector<BusConnId> conns;
    conns.reserve(subscriptions_.size());
    for (const auto& entry : subscriptions_) conns.push_back(entry.first);
    for (const BusConnId connId : conns) {
      recomputeSubscriptions(connId);
    }
  }

  // lazy 模式：长时间没人要的话题退订，降低车体负载。
  if (discovery.lazy) {
    for (auto& slot : slots_) {
      const TopicSpec& spec = slot->spec();
      if (!spec.dynamic) continue;
      if (anyConnectionWants(spec.name)) continue;
      if (!bridge_.hasSubscription(spec.name)) continue;
      const auto it = lastWantedMs_.find(spec.name);
      const std::int64_t lastMs = it != lastWantedMs_.end() ? it->second : 0;
      if (lastMs != 0 && nowMs - lastMs < discovery.idleUnsubscribeMs) continue;
      bridge_.removeSubscription(spec.name);
      ROS_INFO_STREAM("bus: 无人订阅，退订 " << spec.name);
    }
  }
}

bool BusRuntime::ensureTopic(const std::string& name, const std::string& type,
                             std::uint16_t* tid, std::string* error) {
  if (tid == nullptr) return false;
  if (!registry_.allowed(name, type, error)) return false;

  std::uint16_t allocated = 0;
  if (!registry_.assign(name, type, &allocated, error)) return false;
  registry_.pin(name);  // 客户端点名的：暂时没有发布者也不要被目录刷新清掉
  *tid = allocated;

  if (slotFor(allocated) == nullptr) {
    TopicSpec spec;
    spec.tid = allocated;
    spec.name = name;
    spec.type = type.empty() ? std::string("auto") : type;
    spec.rateHz = table_.config().discovery.defaultRateHz;
    spec.dynamic = true;

    auto slot = std::make_unique<TopicSlot>();
    slot->configure(spec);
    slotIndex_[allocated] = slots_.size();
    slots_.push_back(std::move(slot));
  }

  if (!bridge_.hasSubscription(name)) {
    const TopicSpec* spec = nullptr;
    if (const TopicSlot* slot = slotFor(allocated)) spec = &slot->spec();
    if (spec != nullptr) {
      QString bridgeError;
      if (!bridge_.addSubscription(*spec, &bridgeError)) {
        if (error) *error = bridgeError.toStdString();
        return false;
      }
    }
  }
  return true;
}

bool BusRuntime::topicWanted(BusConnId connId, const std::string& name) const {
  const auto it = connRules_.find(connId);
  if (it == connRules_.end() || it->second.empty()) return true;  // 没发过规则 = 全收
  return TopicRegistry::matchesAny(name, it->second);
}

bool BusRuntime::anyConnectionWants(const std::string& name) const {
  for (const auto& entry : subscriptions_) {
    // 只有普通话题连接能请求自动发现的动态话题。
    if (!connectionCarriesTopics(entry.first)) continue;
    if (topicWanted(entry.first, name)) return true;
  }
  return false;
}

bool BusRuntime::topicAllowed(const std::string& name) const {
  return table_.config().topicAllowlist.allows(name);
}

void BusRuntime::recomputeSubscriptions(BusConnId connId) {
  const auto meta = connectionMeta_.find(connId);
  const bool cloudConnection = meta != connectionMeta_.end() &&
                               meta->second.version == ProtocolVersion::V2 &&
                               meta->second.channel == Channel::Cloud;
  const auto rules = connRules_.find(connId);
  // 点云通道只有收到非空订阅规则才开始推送。
  if (!connectionCarriesTopics(connId) &&
      (!cloudConnection || rules == connRules_.end() || rules->second.empty())) {
    subscriptions_[connId].clear();
    if (cloudConnection) syncCloudSources();
    return;
  }

  std::set<std::uint16_t> wanted;
  const std::int64_t nowMs = QDateTime::currentMSecsSinceEpoch();
  const bool lazy = table_.config().discovery.lazy;

  for (auto& slot : slots_) {
    const TopicSpec& spec = slot->spec();
    if (!topicAllowed(spec.name)) continue;
    if (spec.cloudChannel != cloudConnection || !topicWanted(connId, spec.name)) continue;
    wanted.insert(spec.tid);
    lastWantedMs_[spec.name] = nowMs;
    if (lazy && spec.dynamic && !bridge_.hasSubscription(spec.name)) {
      QString error;
      bridge_.addSubscription(spec, &error);
    }
  }
  if (cloudConnection) cloudFlows_[connId].latest.clear();
  subscriptions_[connId] = wanted;
  if (cloudConnection) syncCloudSources();
}

void BusRuntime::syncCloudSources() {
  for (auto& slot : slots_) {
    const auto& spec = slot->spec();
    if (!spec.cloudChannel) continue;
    const bool requested = std::any_of(subscriptions_.begin(), subscriptions_.end(),
        [&spec](const auto& entry) { return entry.second.count(spec.tid) != 0; });
    if (requested == bridge_.hasSubscription(spec.name)) continue;
    if (requested) {
      QString error;
      if (!bridge_.addSubscription(spec, &error))
        ROS_WARN_STREAM("bus: 订阅点云失败 " << spec.name << " " << error.toStdString());
    } else {
      bridge_.removeSubscription(spec.name);
      slot->configure(spec);
    }
  }
}

void BusRuntime::dropTopic(const std::string& name) {
  bridge_.removeSubscription(name);
  lastWantedMs_.erase(name);

  // registry_.update() 已经把话题从目录里摘掉并释放了 tid，所以这里按名字找槽。
  for (std::size_t index = 0; index < slots_.size(); ++index) {
    const TopicSpec& spec = slots_[index]->spec();
    if (spec.name != name) continue;
    const std::uint16_t tid = spec.tid;
    slots_.erase(slots_.begin() + static_cast<std::ptrdiff_t>(index));
    slotIndex_.erase(tid);
    for (auto& entry : slotIndex_) {
      if (entry.second > index) --entry.second;
    }
    for (auto& entry : subscriptions_) {
      entry.second.erase(tid);
    }
    break;
  }
  registry_.release(name);
}

bool BusRuntime::budgetAllows(BusConnId connId, const TopicSpec& spec, std::size_t bytes) {
  if (!spec.dynamic) return true;  // 静态话题始终优先
  const DiscoveryConfig& discovery = table_.config().discovery;
  if (discovery.budgetFps <= 0 && discovery.budgetBytesPerSec == 0) return true;

  ConnBudget& budget = budgets_[connId];
  const std::int64_t nowMs = QDateTime::currentMSecsSinceEpoch();
  if (budget.windowMs == 0 || nowMs - budget.windowMs >= 1000) {
    budget.windowMs = nowMs;
    budget.frames = 0;
    budget.bytes = 0;
  }
  if (budget.frames + 1 > discovery.budgetFps) return false;
  if (budget.bytes + bytes > discovery.budgetBytesPerSec) return false;
  ++budget.frames;
  budget.bytes += bytes;
  return true;
}

void BusRuntime::flushClouds(BusConnId connId, CloudFlow& flow, std::int64_t nowNs) {
  // HP-Socket 的 pendingBytes 不包含内核与无线链路上的在途字节。
  // 新版客户端收到完整帧后确认。超过字节窗口的大帧允许单独发送，避免饿死融合点云。
  constexpr std::size_t maxInFlightBytes = 512 * 1024;
  while (!flow.latest.empty()) {
    auto it = flow.latest.upper_bound(flow.cursor);
    if (it == flow.latest.end()) it = flow.latest.begin();
    const auto& pending = it->second;
    if (nowNs - pending.queuedNs > 250000000LL) {
      flow.latest.erase(it);
      ++droppedFrames_;
      continue;
    }
    const std::size_t bytes = pending.body->size();
    if (flow.window > 0 && !flow.outstanding.empty() &&
        (flow.outstanding.size() >= static_cast<std::size_t>(flow.window) ||
         flow.outstandingBytes + bytes > maxInFlightBytes)) return;
    const auto waiting = server_->pendingBytes(connId);
    if (waiting > table_.config().backpressureBytes ||
        (waiting > 0 && waiting + bytes > maxInFlightBytes)) return;
    if (server_->sendFrame(connId, *pending.body)) {
      ++publishedFrames_;
      if (flow.window > 0) {
        flow.outstanding.push_back(bytes);
        flow.outstandingBytes += bytes;
      }
    } else {
      ++droppedFrames_;
    }
    flow.cursor = it->first;
    flow.latest.erase(it);
  }
}

void BusRuntime::publishDue(std::int64_t nowNs) {
  if (subscriptions_.empty()) return;

  for (auto& slot : slots_) {
    const TopicSpec& spec = slot->spec();
    // 防御性检查：正常流程下被白名单挡住的话题不会建槽，这里再兜一层。
    if (!topicAllowed(spec.name)) continue;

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

    if (spec.cloudChannel) {
      if (payload.size() > table_.config().cloudBodyBytes) {
        ++oversizedDropped_;
        continue;
      }
      const auto frame = std::make_shared<const std::string>(std::move(payload));
      for (const auto& entry : subscriptions_) {
        if (!entry.second.count(spec.tid)) continue;
        auto& latest = cloudFlows_[entry.first].latest;
        if (latest.count(spec.tid)) ++droppedFrames_;
        latest[spec.tid] = {frame, nowNs};
      }
      continue;
    }
    const std::string body = wrapEnvelopeBody(spec.name, spec.type, payload);
    for (auto& entry : subscriptions_) {
      if (entry.second.count(spec.tid) == 0) continue;

      // 每个通道按自己的 body 上限检查，超限只丢这一帧。
      const auto metaIt = connectionMeta_.find(entry.first);
      const bool v2 = metaIt != connectionMeta_.end() &&
                      metaIt->second.version == ProtocolVersion::V2;
      const auto& config = table_.config();
      const std::size_t cap = v2 ? config.realtimeBodyBytes : config.maxFrameBytes;
      if (body.size() > cap) {
        ++oversizedDropped_;
        continue;
      }

      if (server_->pendingBytes(entry.first) > table_.config().backpressureBytes) {
        ++droppedFrames_;
        continue;  // 慢客户端丢帧，latest 语义天然可丢
      }
      if (!budgetAllows(entry.first, spec, body.size())) {
        ++droppedFrames_;
        continue;  // 每连接预算超了：动态话题让路，静态话题不受影响
      }
      if (server_->sendFrame(entry.first, body)) {
        ++publishedFrames_;
      } else {
        ++droppedFrames_;
      }
    }
  }
  for (auto& entry : cloudFlows_) flushClouds(entry.first, entry.second, nowNs);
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

  // body 结构：topic / op / msg_type / content。
  // 数据帧不再在外层组装 mode：数据/文件由车体话题 content 里的
  // mode 字段表达（缺省按 data 处理），见 docs/网关输入输出说明.md。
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
  // 极端情况下首帧事件可能先于 accept 事件到达；此时连接已绑定，不能再清空。
  if (connectionMeta_.find(connId) != connectionMeta_.end()) return;

  // 首帧才会知道 v1/v2 与 channel：先保持空订阅，避免 v2 的 file/cloud
  // 连接也被推一遍话题（三条连接各推一遍是最常见的“带宽翻三倍”来源）。
  connRules_[connId].clear();
  budgets_[connId] = ConnBudget{};
  subscriptions_[connId].clear();

  const std::uint64_t generation = ++nextGeneration_;
  connGeneration_[connId] = generation;

  const int timeoutMs = table_.config().firstFrameTimeoutMs;
  if (timeoutMs <= 0) return;
  // v1 兼容兜底：旧客户端可能只收不发；超时仍没有首帧就按 v1 全推。
  QTimer::singleShot(timeoutMs, this, [this, connId, generation]() {
    const auto it = connGeneration_.find(connId);
    if (it == connGeneration_.end() || it->second != generation) return;
    if (connectionMeta_.find(connId) != connectionMeta_.end()) return;
    bindConnection(connId, FrameMeta{ProtocolVersion::V1, Channel::None});
    ROS_INFO_STREAM("bus: 连接 " << connId << " 首帧超时，按 v1 兼容全推");
  });
}

void BusRuntime::bindConnection(BusConnId connId, const FrameMeta& meta) {
  connectionMeta_[connId] = meta;
  // 先收到首帧、后收到 accept 事件时，规则表可能还没建；补一个空规则（=全收），
  // 保证后续热更新/目录刷新会重算这条连接。
  if (connRules_.find(connId) == connRules_.end()) connRules_[connId].clear();
  if (channelCarriesTopicData(meta.version, meta.channel, true)) {
    // v1 或 v2 channel 1：规则为空 = 全收，随后客户端可再发 subscribe 收窄。
    recomputeSubscriptions(connId);
  } else {
    subscriptions_[connId].clear();
  }
}

bool BusRuntime::connectionCarriesTopics(BusConnId connId) const {
  const auto it = connectionMeta_.find(connId);
  if (it == connectionMeta_.end()) return false;
  return channelCarriesTopicData(it->second.version, it->second.channel, true);
}

void BusRuntime::handleClosed(BusConnId connId) {
  vehicleLogService_.disconnected(static_cast<quint64>(connId));
  if (perceptionBridge_) perceptionBridge_->connectionClosed(connId);
  subscriptions_.erase(connId);
  if (cloudFlows_.erase(connId)) syncCloudSources();
  connectionMeta_.erase(connId);
  connGeneration_.erase(connId);
  connRules_.erase(connId);
  budgets_.erase(connId);
  if (table_.config().discovery.lazy) {
    // 把"最后有人要"的时间推到现在，idle 到期后再退订。
    const std::int64_t nowMs = QDateTime::currentMSecsSinceEpoch();
    for (auto& slot : slots_) {
      const TopicSpec& spec = slot->spec();
      if (spec.dynamic && !anyConnectionWants(spec.name)) {
        lastWantedMs_[spec.name] = nowMs;
      }
    }
  }
}

void BusRuntime::handleFrame(BusConnId connId, const FrameMeta& meta, std::string body) {
  // 首帧绑定版本/通道；之后一条连接只允许同版本/同通道。
  const auto metaIt = connectionMeta_.find(connId);
  if (metaIt == connectionMeta_.end()) {
    bindConnection(connId, meta);
  } else if (metaIt->second.version != meta.version ||
             (meta.version == ProtocolVersion::V2 &&
              metaIt->second.channel != meta.channel)) {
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
                               static_cast<int>(table_.config().fileBodyBytes), [this, connId](const QByteArray& reply) {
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

  // 感知控制帧用 op=subscribe（旧版 op=perception），topic 必须是感知专用入口。
  const QString frameTopic = object.value(QStringLiteral("topic")).toString();
  const bool perceptionControl =
      op == "perception" ||
      (op == "subscribe" && (frameTopic == QStringLiteral("/ant_ui/perception/rpc") ||
                             frameTopic == QStringLiteral("/ant_ui/perception/event")));
  if (perceptionControl) {
    if (!perceptionBridge_ || !perceptionBridge_->enabled()) {
      sendStatus(connId, "unknown-op", "perception bridge is not ready");
      return;
    }
    // 协议 v1 的单连接没有通道字节（meta.channel == None）。ANT 在网关重启后
    // 可能已经回退到 v1 单连接，此时若仍把通道 0 交给桥接，hello 会收到
    // wrong-channel，页头就永远停在“感知服务不可用”。v1 单连接按旧的
    // legacy 控制通道 1 处理；v2 的通道校验保持不变（1/2 控制、3 显示）。
    const int controlChannel = meta.version == ProtocolVersion::V1
                                   ? static_cast<int>(Channel::Realtime)
                                   : static_cast<int>(meta.channel);
    perceptionBridge_->handleFrame(static_cast<quint64>(connId),
                                   controlChannel, object);
    return;
  }

  // v2 业务帧（publish/add）必须带 content.mode，且与帧头 channel 一致：
  // data→1、file→2、cloud→3。缺 mode/非法/不匹配分别回 1003/1004/1004。
  if (meta.version == ProtocolVersion::V2 && (op == "publish" || op == "add")) {
    const std::string modeError = validateV2BusinessMode(meta.channel, content);
    if (!modeError.empty()) {
      const std::string message =
          modeError == "missing-mode"
              ? "v2 业务帧缺少 content.mode"
              : (modeError == "invalid-mode" ? "content.mode 只能是 data/file/cloud"
                                             : "content.mode 与帧头 channel 不一致");
      sendStatus(connId, modeError, message);
      return;
    }
  }

  if (op == "cloud_ack" && meta.version == ProtocolVersion::V2 && meta.channel == Channel::Cloud) {
    auto it = cloudFlows_.find(connId);
    if (it == cloudFlows_.end() || it->second.window == 0) return;
    auto& flow = it->second;
    int count = content.value(QStringLiteral("frames")).toInt();
    if (count <= 0 || count > static_cast<int>(flow.outstanding.size())) return;
    while (count-- > 0) {
      flow.outstandingBytes -= flow.outstanding.front();
      flow.outstanding.pop_front();
    }
    flushClouds(connId, flow, steadyNowNs());
    return;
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

void BusRuntime::handleFileRequest(BusConnId connId, const QJsonObject& object) {
  const QJsonObject content = object.value(QStringLiteral("content")).toObject();
  const QJsonObject response = fileService_.handle(content);

  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/fs"));
  envelope.insert(QStringLiteral("op"), QStringLiteral("fs"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/FsResponse"));
  envelope.insert(QStringLiteral("content"), response);

  if (server_) {
    server_->sendFrame(connId, toCompactJson(envelope));
  }
}

void BusRuntime::sendStatus(BusConnId connId, const std::string& code,
                            const std::string& message) {
  ErrorCode errorCode = ErrorCode::Success;
  if (code == "bad-json") {
    errorCode = ErrorCode::FrameParse;
  } else if (code == "missing-mode" || code == "bad-topic") {
    errorCode = ErrorCode::MissingParam;
  } else if (code == "unknown-op" || code == "channel-mismatch" ||
             code == "invalid-mode" || code == "mode-channel-mismatch") {
    errorCode = ErrorCode::InvalidMode;
  } else if (code == "unknown-topic" || code == "publish-rejected") {
    errorCode = ErrorCode::RealtimeCommand;
  }

  QJsonObject content;
  content.insert(QStringLiteral("state"), QString::fromStdString(code));
  content.insert(QStringLiteral("code"), errorCodeValue(errorCode));
  if (!message.empty()) content.insert(QStringLiteral("error"), QString::fromStdString(message));
  // 便于客户端区分"成功"与"失败"：state 是稳定的机器可读值，code 是统一错误码。
  content.insert(QStringLiteral("ok"), errorCode == ErrorCode::Success);

  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/link"));
  envelope.insert(QStringLiteral("op"), QStringLiteral("status"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/Status"));
  envelope.insert(QStringLiteral("content"), content);

  if (server_) {
    server_->sendFrame(connId, toCompactJson(envelope));
  }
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

  QJsonArray topics;
  for (const auto& slot : slots_) {
    const TopicSpec& spec = slot->spec();
    if (!topicAllowed(spec.name)) continue;
    QJsonObject item;
    item.insert(QStringLiteral("topic"), QString::fromStdString(spec.name));
    item.insert(QStringLiteral("tid"), spec.tid);
    item.insert(QStringLiteral("rate_hz"), spec.rateHz);
    if (spec.cloudChannel) {
      item.insert(QStringLiteral("channel"), 3);
      item.insert(QStringLiteral("last_bytes"), static_cast<double>(slot->lastBytes()));
    }
    item.insert(QStringLiteral("dynamic"), spec.dynamic);
    topics.append(item);
  }
  content.insert(QStringLiteral("topics"), topics);

  // 能力位：客户端据此决定要不要发 subscribe（旧网关没有这一项）。
  // v2 是默认标准：v1 连接也声明 v2-multichannel，auto 客户端才能探测后升级。
  QJsonArray capabilities;
  content.insert(QStringLiteral("vehicle_log_state"),
                 vehicleLogService_.ready() ? QStringLiteral("ready") : QStringLiteral("unconfigured"));
  if (vehicleLogService_.ready()) capabilities.append(QStringLiteral("vehicle-log-download"));
  capabilities.append(QStringLiteral("v2-multichannel"));
  capabilities.append(QStringLiteral("cloud-topics"));
  capabilities.append(QStringLiteral("cloud-window"));
  if (perceptionBridge_ && perceptionBridge_->enabled()) {
    capabilities.append(QStringLiteral("perception-console"));
  }
  if (table_.config().discovery.enabled) {
    capabilities.append(QStringLiteral("dynamic-topics"));
    capabilities.append(QStringLiteral("topic-patterns"));
  }
  // 文件服务：车体话题给的是文件路径时，客户端要据此决定能否远程读取。
  if (fileService_.ready()) {
    capabilities.append(QStringLiteral("file-service"));
    content.insert(QStringLiteral("fs_root"), fileService_.root());
  }
  // 车体配置（声光/业务约束）：告诉客户端两份 YAML 在车体上的绝对路径。
  // 客户端据此经文件服务读写车体文件，而不是回退到笔记本本机同名路径。
  if (fileService_.ready() && !signalOutputs_.isEmpty() && !signalConstraints_.isEmpty()) {
    QJsonObject signalConfig;
    signalConfig.insert(QStringLiteral("outputs"), signalOutputs_);
    signalConfig.insert(QStringLiteral("constraints"), signalConstraints_);
    content.insert(QStringLiteral("signal_config"), signalConfig);
    capabilities.append(QStringLiteral("signal-config"));
  }
  content.insert(QStringLiteral("capabilities"), capabilities);

  // 自身 IP：多网卡现场由 bus.yaml 指定，仅用于告知/诊断；未配置时保持旧报文。
  if (!table_.config().selfIp.empty()) {
    content.insert(QStringLiteral("self_ip"),
                   QString::fromStdString(table_.config().selfIp));
  }

  QJsonObject discovery;
  discovery.insert(QStringLiteral("enabled"), table_.config().discovery.enabled);
  discovery.insert(QStringLiteral("active"), static_cast<int>(registry_.dynamicCount()));
  discovery.insert(QStringLiteral("max_topics"), table_.config().discovery.maxTopics);
  discovery.insert(QStringLiteral("oversized_dropped"),
                   static_cast<double>(oversizedDropped_));
  content.insert(QStringLiteral("discovery"), discovery);

  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/link"));
  envelope.insert(QStringLiteral("op"), QStringLiteral("pong"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/Pong"));
  envelope.insert(QStringLiteral("content"), content);

  if (server_) {
    server_->sendFrame(connId, toCompactJson(envelope));
  }
}

void BusRuntime::applySubscription(BusConnId connId, const QJsonObject& content) {
  const QJsonArray topics = content.value(QStringLiteral("topics")).toArray();

  const FrameMeta& meta = connectionMeta_.at(connId);
  const bool cloudConnection =
      meta.version == ProtocolVersion::V2 && meta.channel == Channel::Cloud;
  if (cloudConnection) {
    auto& flow = cloudFlows_[connId];
    flow.latest.clear();
    const int window = qBound(0, content.value(QStringLiteral("cloud_window")).toInt(), 4);
    if (window != flow.window) {
      flow.window = window;
      flow.outstanding.clear();
      flow.outstandingBytes = 0;
    }
  }
  if (!connectionCarriesTopics(connId) && !cloudConnection) {
    if (topics.isEmpty()) {
      subscriptions_[connId].clear();
      sendStatus(connId, "subscribed", "0");
    } else {
      sendStatus(connId, "channel-mismatch", "文件通道不接受话题订阅");
    }
    return;
  }

  if (topics.isEmpty()) {
    // 空列表 = 恢复全推（与"从未发过 subscribe"等价，便于客户端复位）。
    connRules_[connId].clear();
    recomputeSubscriptions(connId);
    sendStatus(connId, cloudConnection ? "subscribed" : "subscribe-all",
               cloudConnection ? "0" : "");
    return;
  }

  std::vector<std::string> rules;
  std::vector<std::string> bad;
  std::vector<std::string> rejected;
  for (const auto& value : topics) {
    const std::string entry = value.toString().toStdString();
    std::string reason;
    if (!TopicRegistry::validatePattern(entry, &reason)) {
      bad.push_back(entry.empty() ? std::string("<empty>") : entry);
      continue;
    }
    rules.push_back(entry);
    if (TopicRegistry::isPattern(entry)) continue;
    if (registry_.isStatic(entry)) continue;
    if (cloudConnection) {
      rejected.push_back(entry);
      continue;
    }

    // 普通动态话题精确名可在发布者上线之前注册。
    std::uint16_t tid = 0;
    std::string error;
    if (!ensureTopic(entry, "auto", &tid, &error)) {
      rejected.push_back(entry + ":" + error);
    }
  }

  connRules_[connId] = rules;
  recomputeSubscriptions(connId);
  ROS_INFO_STREAM("bus: 连接 " << connId << " 订阅规则 " << rules.size()
                               << " 条，命中 " << subscriptions_[connId].size() << " 个话题");

  if (!bad.empty()) {
    std::string joined;
    for (const auto& name : bad) {
      if (!joined.empty()) joined += ",";
      joined += name;
    }
    sendStatus(connId, "bad-topic", joined);
  }
  if (!rejected.empty()) {
    std::string joined;
    for (const auto& name : rejected) {
      if (!joined.empty()) joined += ",";
      joined += name;
    }
    sendStatus(connId, "unknown-topic", joined);
  }
  sendStatus(connId, "subscribed", std::to_string(subscriptions_[connId].size()));
}

void BusRuntime::publishFromClient(BusConnId connId, const QJsonObject& object) {
  // v2 下行动作只允许走实时通道；文件/点云连接发 publish 明确拒绝。
  const auto metaIt = connectionMeta_.find(connId);
  if (metaIt != connectionMeta_.end() &&
      metaIt->second.version == ProtocolVersion::V2 &&
      metaIt->second.channel != Channel::Realtime) {
    sendStatus(connId, "channel-mismatch", "publish 只能走 channel 1（Realtime）");
    return;
  }

  // 只接受 bus.yaml 的 publish 段显式声明的话题；类型由声明决定。
  const std::string topic = object.value(QStringLiteral("topic")).toString().toStdString();
  const PublishSpec* spec = table_.config().findPublish(topic);
  if (spec == nullptr) {
    sendStatus(connId, "publish-rejected",
               topic + " 未在 bus.yaml 的 publish 段声明");
    return;
  }

  const std::string requestedType =
      object.value(QStringLiteral("msg_type")).toString().toStdString();
  if (!requestedType.empty() && requestedType != spec->type) {
    sendStatus(connId, "publish-rejected",
               topic + " 类型不匹配：请求 " + requestedType + "，网关声明 " + spec->type);
    return;
  }

  const QJsonValue content = object.value(QStringLiteral("content"));
  if (spec->type == "warehouse_msgs/KeyboardControl") {
    if (!content.isObject()) {
      sendStatus(connId, "publish-rejected", topic + " 的 content 必须是对象");
      return;
    }
    QString reason;
    if (!bridge_.publishKeyboard(topic, content.toObject(), &reason)) {
      sendStatus(connId, "publish-rejected",
                 topic + " 发布失败：" + reason.toStdString());
      return;
    }
    ROS_INFO_STREAM_THROTTLE(1.0, "bus: 已下行发布 KeyboardControl 到 " << topic);
    return;
  }

  if (spec->type == "geometry_msgs/TwistStamped") {
    if (!content.isObject()) {
      sendStatus(connId, "publish-rejected", topic + " 的 content 必须是 TwistStamped 对象");
      return;
    }
    QString reason;
    if (!bridge_.publishTwistStamped(topic, content.toObject(), &reason)) {
      sendStatus(connId, "publish-rejected",
                 topic + " 发布失败：" + reason.toStdString());
      return;
    }
    // 20 Hz 点动不逐帧回 published：否则客户端通信日志每秒 20 条。
    // 失败仍回 publish-rejected，客户端据此退出控制。
    ROS_INFO_STREAM_THROTTLE(1.0, "bus: 已下行发布 TwistStamped 到 " << topic);
    return;
  }

  if (spec->type != "std_msgs/String") {
    sendStatus(connId, "publish-rejected", topic + " 的下行类型不支持");
    return;
  }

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
    sendStatus(connId, "publish-rejected", topic + " 发布失败（类型或发布器不可用）");
    return;
  }
  // 成功时把话题名放在 status 帧的 topic 字段，error 只用于失败原因。
  ROS_INFO_STREAM("bus: 已下行发布到 " << topic);
  sendStatus(connId, "published", std::string());
}

}  // namespace busgw
