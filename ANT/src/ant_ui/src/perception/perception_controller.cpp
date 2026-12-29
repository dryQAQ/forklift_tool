#include "ant_ui/perception/perception_controller.h"

#include <QJsonArray>
#include <QJsonValue>

#include <cmath>

namespace ant_ui
{
namespace perception
{
namespace
{

constexpr qint64 kServiceUnavailableRetryMs = 8000;

int integerValue(const QJsonValue& value, int fallback = -1)
{
  if (!value.isDouble())
  {
    return fallback;
  }
  const double number = value.toDouble();
  if (!std::isfinite(number) || std::floor(number) != number || number < 0.0 ||
      number > 2147483647.0)
  {
    return fallback;
  }
  return static_cast<int>(number);
}

IndicatorLevel indicatorLevelFromKey(const QString& key)
{
  if (key == QStringLiteral("normal"))
  {
    return IndicatorLevel::Normal;
  }
  if (key == QStringLiteral("warning"))
  {
    return IndicatorLevel::Warning;
  }
  if (key == QStringLiteral("stop"))
  {
    return IndicatorLevel::Stop;
  }
  if (key == QStringLiteral("disabled"))
  {
    return IndicatorLevel::Disabled;
  }
  return IndicatorLevel::Unknown;
}

}  // namespace

PerceptionController::PerceptionController(QObject* parent)
  : QObject(parent), displaySessionId_(newRequestId())
{
  qRegisterMetaType<CloudPacket>("ant_ui::perception::CloudPacket");
  timeoutTimer_.setInterval(500);
  timeoutTimer_.setSingleShot(false);
  connect(&timeoutTimer_, &QTimer::timeout, this, &PerceptionController::timeoutSweep);
  timeoutTimer_.start();
}

PerceptionController::~PerceptionController() = default;

void PerceptionController::setLink(LinkState state, const QString& detail)
{
  const bool changed = linkState_ != state || linkDetail_ != detail;
  linkState_ = state;
  linkDetail_ = detail;
  if (changed)
  {
    emit stateChanged();
  }
}

void PerceptionController::failNotice(const QString& text, const QString& level)
{
  lastError_ = text;
  emit notice(level, text);
  emit stateChanged();
}

void PerceptionController::setMode(ConsoleMode mode)
{
  if (mode_ != mode)
  {
    mode_ = mode;
  }
  emit stateChanged();
}

void PerceptionController::resetSessionData(bool keepDraft)
{
  pending_.clear();
  assembler_.clear();
  hello_ = HelloInfo();
  catalog_ = SuiteCatalog();
  effectiveComplete_ = false;
  effectiveReason_.clear();
  effectiveConfig_ = PerceptionConfig();
  gate_ = VehicleGate();
  indicators_.clear();
  waitingApply_ = false;
  waitingSave_ = false;
  waitingDelete_ = false;
  applyTargetRevision_.clear();
  earlyConfirmedRevision_.clear();
  clearAdminSession();
  displayOpen_ = false;
  displayGeneration_.clear();
  if (!keepDraft)
  {
    draft_ = PerceptionConfig();
    baseline_ = PerceptionConfig();
    activeSuite_ = SuiteInfo();
    hasDraft_ = false;
    draftDirty_ = false;
    draftStale_ = false;
  }
  emit cloudsCleared();
}

void PerceptionController::setGatewayConnected(bool connected)
{
  if (gatewayConnected_ == connected)
  {
    return;
  }
  gatewayConnected_ = connected;
  if (!connected)
  {
    // 下一条连接重新从新网关的通道 2 开始尝试；旧网关的兼容回退只属于
    // 当前会话，不能跨重连保留。
    controlChannel_ = kPerceptionControlChannel;
    serviceUnavailable_ = false;
    serviceRetryAfterMs_ = 0;
    const bool wasWaiting = waitingApply_;
    if (mode_ == ConsoleMode::Edit && hasDraft_ && !waitingApply_)
    {
      draftStale_ = true;
    }
    resetSessionData(mode_ != ConsoleMode::Training && hasDraft_);
    waitingApply_ = false;
    applyResultUnknown_ = applyResultUnknown_ || wasWaiting;
    if (!topicCloudsAvailable_)
    {
      showIntrusions_ = false;
      showCalibration_ = false;
    }
    setLink(LinkState::Disconnected, QStringLiteral("未连接车体网关"));
  }
  else
  {
    setLink(LinkState::Unsupported, QStringLiteral("等待网关在 pong 中声明感知能力"));
  }
  emit stateChanged();
}

void PerceptionController::setGatewayPong(const QJsonObject& pongContent)
{
  if (!gatewayConnected_)
  {
    return;
  }
  if (mode_ == ConsoleMode::Training)
  {
    return;
  }
  if (!pongAdvertisesPerception(pongContent))
  {
    controlChannel_ = kPerceptionControlChannel;
    serviceUnavailable_ = false;
    serviceRetryAfterMs_ = 0;
    if (linkState_ == LinkState::Ready)
    {
      resetSessionData(true);
      if (mode_ == ConsoleMode::Edit && hasDraft_)
      {
        draftStale_ = true;
      }
    }
    // 能力位始终缺失时也刷新提示：连接初始的“等待网关声明能力”应换成可操作
    // 的原因说明，而不是永远停在等待文案。
    setLink(LinkState::Unsupported,
            QStringLiteral("车体感知服务未运行，或车端网关未启用感知桥接；暂不能查看或编辑"));
    return;
  }
  if (serviceUnavailable_)
  {
    if (monotonicNowMs() < serviceRetryAfterMs_)
    {
      return;
    }
    serviceUnavailable_ = false;
  }
  if (linkState_ == LinkState::Ready)
  {
    return;
  }
  if (linkState_ == LinkState::Handshaking)
  {
    return;
  }
  setLink(LinkState::Handshaking, QStringLiteral("网关已声明感知能力，正在协商协议"));
  sendRequest(QStringLiteral("hello"), helloParams(), PendingKind::Hello, false);
}

bool PerceptionController::sendRequest(const QString& method, const QJsonObject& params,
                                       PendingKind kind, bool write, const QString& context)
{
  if (!gatewayConnected_)
  {
    failNotice(QStringLiteral("车体网关未连接，不能发送感知请求"), QStringLiteral("warn"));
    return false;
  }
  if (mode_ == ConsoleMode::Training && kind != PendingKind::Hello)
  {
    failNotice(QStringLiteral("训练模式只保存本地套件，不能发送运行请求"), QStringLiteral("warn"));
    return false;
  }
  if (kind != PendingKind::Hello && linkState_ != LinkState::Ready)
  {
    failNotice(QStringLiteral("感知服务尚未就绪，不能发送请求"), QStringLiteral("warn"));
    return false;
  }
  if (write && !hello_.runtimeWrites)
  {
    failNotice(QStringLiteral("车端未声明运行写入能力，已拒绝提交"), QStringLiteral("error"));
    return false;
  }
  const QString id = newRequestId();
  QJsonObject requestParams = params;
  if ((kind == PendingKind::Apply || kind == PendingKind::Save ||
       kind == PendingKind::Delete) &&
      !adminToken_.isEmpty())
  {
    requestParams.insert(QStringLiteral("admin_token"), adminToken_);
  }
  const QJsonObject content = makeRequestContent(id, method, requestParams);
  QVector<QByteArray> frames;
  QString error;
  if (!encodeContentFrames(content, &frames, &error))
  {
    failNotice(error, QStringLiteral("error"));
    return false;
  }
  Pending pending;
  pending.method = method;
  pending.kind = kind;
  pending.write = write;
  pending.elapsed.start();
  pending.context = context;
  pending_.insert(id, pending);
  // 感知控制 JSON（hello/读写/事件）默认走通道 2，避开通道 1 上高频话题流
  // 对控制答复的挤占；只有旧网关明确拒绝通道 2 时，本会话才回退到通道 1。
  // 点云显示会话始终必须在通道 3 自己发起，桥接才能把响应/二进制点云沿
  // 这条已关联的连接发回。
  emit sendFramesRequested(frames, kind == PendingKind::Display
                                       ? kPerceptionDisplayChannel
                                       : controlChannel_);
  return true;
}

void PerceptionController::refresh()
{
  if (!gatewayConnected_)
  {
    return;
  }
  if (linkState_ != LinkState::Ready)
  {
    if (gatewayConnected_ && serviceUnavailable_)
    {
      serviceUnavailable_ = false;
      serviceRetryAfterMs_ = 0;
      setLink(LinkState::Handshaking, QStringLiteral("正在重新连接车体感知服务"));
      sendRequest(QStringLiteral("hello"), helloParams(), PendingKind::Hello, false);
      return;
    }
    failNotice(QStringLiteral("感知服务尚未就绪，请查看链路提示"), QStringLiteral("warn"));
    return;
  }
  sendRequest(QStringLiteral("list_suites"), QJsonObject(), PendingKind::Read, false);
  sendRequest(QStringLiteral("get_effective"), QJsonObject(), PendingKind::Read, false);
  sendRequest(QStringLiteral("get_state"), QJsonObject(), PendingKind::Read, false);
}

void PerceptionController::handleGatewayFrame(const QJsonObject& envelope)
{
  if (mode_ == ConsoleMode::Training)
  {
    return;
  }
  QJsonObject content;
  QString error;
  if (!extractPerceptionContent(envelope, &content, &error))
  {
    failNotice(error, QStringLiteral("error"));
    return;
  }
  const int protocol = integerValue(content.value(QStringLiteral("protocol")));
  if (protocol != kPerceptionProtocol)
  {
    failNotice(QStringLiteral("收到不兼容的感知协议帧（协议 %1），已丢弃").arg(protocol),
               QStringLiteral("error"));
    return;
  }
  if (isChunkContent(content))
  {
    QJsonObject complete;
    const ChunkAssembler::Result result = assembler_.accept(content, &complete, &error);
    if (result == ChunkAssembler::Result::Error)
    {
      failNotice(QStringLiteral("感知分片重组失败：%1").arg(error), QStringLiteral("error"));
      return;
    }
    if (result != ChunkAssembler::Result::Complete)
    {
      return;
    }
    content = complete;
  }
  handleContent(content);
}

void PerceptionController::handleContent(const QJsonObject& content)
{
  const QString kind = content.value(QStringLiteral("kind")).toString();
  if (kind == QStringLiteral("response"))
  {
    handleResponse(content);
  }
  else if (kind == QStringLiteral("event"))
  {
    handleEvent(content);
  }
  else if (kind == QStringLiteral("notice"))
  {
    const QString level = content.value(QStringLiteral("level")).toString(QStringLiteral("info"));
    emit notice(level, content.value(QStringLiteral("message")).toString());
    emit stateChanged();
  }
  else
  {
    failNotice(QStringLiteral("收到未知感知控制消息类型：%1").arg(kind), QStringLiteral("error"));
  }
}

void PerceptionController::handleResponse(const QJsonObject& content)
{
  const QString id = content.value(QStringLiteral("id")).toString();
  const QJsonValue okValue = content.value(QStringLiteral("ok"));
  if (id.isEmpty() || !okValue.isBool())
  {
    failNotice(QStringLiteral("感知响应缺少请求标识或结果状态"), QStringLiteral("error"));
    return;
  }
  const auto iterator = pending_.find(id);
  if (iterator == pending_.end())
  {
    // 超时或断线之后的迟到响应不能改变当前状态，也不能自动触发重试。
    return;
  }
  const Pending pending = *iterator;
  pending_.remove(id);

  if (!okValue.toBool())
  {
    const QJsonObject error = content.value(QStringLiteral("error")).toObject();
    handleErrorResponse(pending, error);
    return;
  }
  const QJsonValue resultValue = content.value(QStringLiteral("result"));
  QJsonObject result;
  if (resultValue.isObject())
  {
    result = resultValue.toObject();
  }
  switch (pending.kind)
  {
    case PendingKind::Hello:
      handleHelloResult(id, result);
      break;
    case PendingKind::Read:
    case PendingKind::GetSuite:
      if (pending.method == QStringLiteral("list_suites"))
      {
        handleListSuites(result);
      }
      else if (pending.method == QStringLiteral("get_effective"))
      {
        handleEffectiveResult(result);
      }
      else if (pending.method == QStringLiteral("get_state"))
      {
        handleStateResult(result);
      }
      else if (pending.method == QStringLiteral("get_suite"))
      {
        PerceptionConfig config;
        QString error;
        if (!configFromJson(result.value(QStringLiteral("config")), &config, &error))
        {
          failNotice(QStringLiteral("读取套件快照失败：%1").arg(error), QStringLiteral("error"));
          break;
        }
        beginEditWithConfig(config);
      }
      else
      {
        emit stateChanged();
      }
      break;
    case PendingKind::Apply:
      handleApplyResult(id, result);
      break;
    case PendingKind::Save:
      handleSaveResult(pending, result);
      break;
    case PendingKind::Delete:
      handleDeleteResult(pending, result);
      break;
    case PendingKind::Admin:
      handleAdminResult(pending, result);
      break;
    case PendingKind::Display:
      handleDisplayResult(result);
      break;
  }
}

void PerceptionController::handleHelloResult(const QString&, const QJsonObject& result)
{
  HelloInfo info;
  QString error;
  if (!parseHelloResult(result, &info, &error))
  {
    setLink(LinkState::Unsupported, error);
    failNotice(error, QStringLiteral("error"));
    return;
  }
  hello_ = info;
  setLink(LinkState::Ready,
          info.runtimeWrites ? QStringLiteral("协议已协商，可以读取；运行写入受空闲与基线门控")
                             : QStringLiteral("协议已协商，但车端只允许查看"));
  refresh();
  if (hasDraft_ && mode_ == ConsoleMode::Edit)
  {
    draftStale_ = true;
  }
  emit stateChanged();
}

void PerceptionController::handleListSuites(const QJsonObject& result)
{
  SuiteCatalog catalog;
  const QJsonValue suitesValue = result.value(QStringLiteral("suites"));
  if (!suitesValue.isArray())
  {
    failNotice(QStringLiteral("套件列表响应缺少 suites 数组"), QStringLiteral("error"));
    return;
  }
  for (const QJsonValue& value : suitesValue.toArray())
  {
    SuiteInfo info;
    QString error;
    if (!suiteInfoFromJson(value, &info, &error))
    {
      failNotice(QStringLiteral("套件列表条目无效：%1").arg(error), QStringLiteral("error"));
      return;
    }
    catalog.suites.append(info);
  }
  const QJsonValue templatesValue = result.value(QStringLiteral("templates"));
  if (!templatesValue.isUndefined())
  {
    if (!templatesValue.isArray())
    {
      failNotice(QStringLiteral("套件列表的 templates 必须是数组"), QStringLiteral("error"));
      return;
    }
    for (const QJsonValue& value : templatesValue.toArray())
    {
      SuiteInfo info;
      QString error;
      if (!suiteInfoFromJson(value, &info, &error))
      {
        failNotice(QStringLiteral("模板列表条目无效：%1").arg(error), QStringLiteral("error"));
        return;
      }
      if (!info.isTemplate)
      {
        info.isTemplate = true;
      }
      catalog.templates.append(info);
    }
  }
  for (const SuiteInfo& info : catalog.suites)
  {
    if (info.isTemplate)
    {
      catalog.templates.append(info);
    }
  }
  catalog_ = catalog;
  emit stateChanged();
}

void PerceptionController::handleEffectiveResult(const QJsonObject& result)
{
  const QJsonValue completeValue = result.value(QStringLiteral("complete"));
  if (!completeValue.isBool())
  {
    failNotice(QStringLiteral("有效配置响应缺少 complete 标志"), QStringLiteral("error"));
    return;
  }
  if (!completeValue.toBool())
  {
    effectiveComplete_ = false;
    effectiveConfig_ = PerceptionConfig();
    effectiveReason_ = result.value(QStringLiteral("reason")).toString(
        QStringLiteral("三个运行节点尚未回显同一配置 revision"));
    if (mode_ == ConsoleMode::Edit && hasDraft_)
    {
      draftStale_ = true;
    }
    emit stateChanged();
    return;
  }
  PerceptionConfig config;
  QString error;
  if (!configFromJson(result.value(QStringLiteral("config")), &config, &error))
  {
    effectiveComplete_ = false;
    effectiveConfig_ = PerceptionConfig();
    effectiveReason_ = QStringLiteral("有效配置无法读取：%1").arg(error);
    failNotice(effectiveReason_, QStringLiteral("error"));
    return;
  }
  const QString revision = result.value(QStringLiteral("config_revision")).toString();
  if (!revision.isEmpty())
  {
    if (!config.configRevision.isEmpty() && config.configRevision != revision)
    {
      effectiveComplete_ = false;
      effectiveReason_ = QStringLiteral("有效配置内容与 revision 不一致");
      failNotice(effectiveReason_, QStringLiteral("error"));
      return;
    }
    config.configRevision = revision;
  }
  effectiveConfig_ = config;
  // 提交已经发出时，服务端可能还会补发提交前的有效配置事件。它与当前
  // 基线 revision 相同，不能据此把“等待新配置确认”误判成已完成，也不能
  // 因它先到就提前解除草稿锁定。
  if (mode_ == ConsoleMode::Edit && waitingApply_ &&
      config.configRevision == baseline_.configRevision)
  {
    emit stateChanged();
    return;
  }
  effectiveComplete_ = true;
  effectiveReason_.clear();
  const bool revisionChanged = !baseline_.configRevision.isEmpty() &&
                               baseline_.configRevision != config.configRevision;
  if (mode_ == ConsoleMode::Edit && hasDraft_ && revisionChanged && !waitingApply_)
  {
    draftStale_ = true;
  }
  if (mode_ == ConsoleMode::FollowRuntime && (showIntrusions_ || showCalibration_))
  {
    syncDisplay();
  }
  emit stateChanged();
}

bool PerceptionController::parseGate(const QJsonObject& object, VehicleGate* gate) const
{
  if (gate == nullptr)
  {
    return false;
  }
  const QJsonValue received = object.value(QStringLiteral("received"));
  if (!received.isBool())
  {
    return false;
  }
  VehicleGate parsed;
  parsed.received = received.toBool();
  parsed.idle = object.value(QStringLiteral("idle")).toBool(false);
  parsed.text = object.value(QStringLiteral("text")).toString();
  const int valid = integerValue(object.value(QStringLiteral("valid_for_ms")), 2000);
  parsed.validForMs = valid >= 200 && valid <= 60000 ? valid : 2000;
  if (parsed.received)
  {
    parsed.receivedMonotonicMs = monotonicNowMs();
  }
  *gate = parsed;
  return true;
}

bool PerceptionController::parseIndicators(const QJsonValue& value,
                                           QVector<IndicatorState>* indicators) const
{
  if (indicators == nullptr || !value.isArray())
  {
    return false;
  }
  QVector<IndicatorState> parsed;
  const QJsonArray array = value.toArray();
  parsed.reserve(array.size());
  for (const QJsonValue& item : array)
  {
    if (!item.isObject())
    {
      return false;
    }
    const QJsonObject object = item.toObject();
    IndicatorState state;
    state.id = object.value(QStringLiteral("id")).toString();
    state.label = object.value(QStringLiteral("label")).toString();
    state.level = indicatorLevelFromKey(object.value(QStringLiteral("level")).toString());
    state.tooltip = object.value(QStringLiteral("tooltip")).toString();
    if (state.id.isEmpty())
    {
      return false;
    }
    parsed.append(state);
  }
  *indicators = parsed;
  return true;
}

void PerceptionController::handleStateResult(const QJsonObject& result)
{
  VehicleGate gate;
  QString error;
  const QJsonValue gateValue = result.value(QStringLiteral("gate"));
  if (gateValue.isObject() && parseGate(gateValue.toObject(), &gate))
  {
  gate_ = gate;
  if (mode_ == ConsoleMode::Edit && hasDraft_ && !gateCanWrite())
    {
      markDraftStale(QStringLiteral("车辆已不处于新鲜的空闲状态"));
    }
  }
  QVector<IndicatorState> indicators;
  if (parseIndicators(result.value(QStringLiteral("indicators")), &indicators))
  {
    indicators_ = indicators;
  }
  emit stateChanged();
}

void PerceptionController::handleEvent(const QJsonObject& content)
{
  const QString type = content.value(QStringLiteral("type")).toString();
  if (type == QStringLiteral("vehicle_gate"))
  {
    handleGateEvent(content);
  }
  else if (type == QStringLiteral("effective_config"))
  {
    handleEffectiveEvent(content);
  }
  else if (type == QStringLiteral("apply_confirmation"))
  {
    handleApplyConfirmation(content);
  }
  else if (type == QStringLiteral("indicators"))
  {
    handleIndicators(content);
  }
  else if (type == QStringLiteral("notice"))
  {
    const QString level = content.value(QStringLiteral("level")).toString(QStringLiteral("info"));
    emit notice(level, content.value(QStringLiteral("message")).toString());
    emit stateChanged();
  }
  else if (type == QStringLiteral("catalog_changed"))
  {
    if (gatewayConnected_ && linkState_ == LinkState::Ready)
    {
      sendRequest(QStringLiteral("list_suites"), QJsonObject(), PendingKind::Read, false);
    }
  }
  // 新版本可以追加未识别事件；不能因未知事件中断当前会话。
}

void PerceptionController::handleGateEvent(const QJsonObject& content)
{
  VehicleGate gate;
  if (!content.value(QStringLiteral("gate")).isObject() ||
      !parseGate(content.value(QStringLiteral("gate")).toObject(), &gate))
  {
    failNotice(QStringLiteral("车辆门控事件格式无效"), QStringLiteral("error"));
    return;
  }
  gate_ = gate;
  const bool stillWritable = gateCanWrite();
  if (!stillWritable)
  {
    // 管理员编辑令牌不能跨越非空闲/断线；即使当前不在编辑模式也立即失效。
    clearAdminSession();
  }
  if (mode_ == ConsoleMode::Edit && hasDraft_ && !stillWritable)
  {
    markDraftStale(QStringLiteral("车辆退出空闲或状态已过期，草稿已锁定，需要重新读取基线"));
  }
  emit stateChanged();
}

void PerceptionController::handleEffectiveEvent(const QJsonObject& content)
{
  handleEffectiveResult(content);
}

void PerceptionController::handleApplyConfirmation(const QJsonObject& content)
{
  const bool confirmed = content.value(QStringLiteral("confirmed")).toBool(false);
  const QString target = content.value(QStringLiteral("target_revision")).toString();
  if (!waitingApply_ || target.isEmpty())
  {
    return;
  }
  if (applyTargetRevision_.isEmpty())
  {
    // 三进程快照可能先于 apply_config 的接受应答到达。先暂存已确认的目标，
    // 等服务答复带回目标 revision 后再核对，不能把确认事件直接丢掉。
    earlyConfirmedRevision_ = target;
    return;
  }
  if (target != applyTargetRevision_)
  {
    return;
  }
  if (!confirmed)
  {
    emit notice(QStringLiteral("warn"), QStringLiteral("运行节点尚未全部确认新配置，继续等待"));
    emit stateChanged();
    return;
  }
  waitingApply_ = false;
  applyResultUnknown_ = false;
  earlyConfirmedRevision_.clear();
  if (mode_ != ConsoleMode::Edit || !hasDraft_ || draftStale_)
  {
    emit notice(QStringLiteral("warn"),
                QStringLiteral("配置已由三个运行节点确认，但当前草稿基线已失效；请重新读取"));
    emit stateChanged();
    return;
  }
  draft_.configRevision = target;
  baseline_ = draft_;
  baseline_.configRevision = target;
  draftDirty_ = false;
  applyTargetRevision_.clear();
  if (effectiveConfig_.configRevision == target)
  {
    effectiveComplete_ = true;
    effectiveReason_.clear();
  }
  emit notice(QStringLiteral("info"), QStringLiteral("三个运行节点已共同确认应用新配置"));
  clearAdminSession();
  emit stateChanged();
}

void PerceptionController::handleIndicators(const QJsonObject& content)
{
  QVector<IndicatorState> parsed;
  if (!parseIndicators(content.value(QStringLiteral("items")), &parsed))
  {
    failNotice(QStringLiteral("状态指示事件格式无效"), QStringLiteral("error"));
    return;
  }
  indicators_ = parsed;
  emit stateChanged();
}

void PerceptionController::handleApplyResult(const QString&, const QJsonObject& result)
{
  const QJsonValue accepted = result.value(QStringLiteral("accepted"));
  if (!accepted.isBool())
  {
    waitingApply_ = false;
    failNotice(QStringLiteral("应用响应缺少 accepted"), QStringLiteral("error"));
    return;
  }
  if (!accepted.toBool())
  {
    waitingApply_ = false;
    applyTargetRevision_.clear();
    const QString message = result.value(QStringLiteral("message")).toString(
        QStringLiteral("运行服务拒绝应用配置"));
    failNotice(message, QStringLiteral("error"));
    return;
  }
  const QString target = result.value(QStringLiteral("target_revision")).toString();
  if (target.isEmpty())
  {
    waitingApply_ = false;
    failNotice(QStringLiteral("应用响应缺少目标 revision，不能确认成功"), QStringLiteral("error"));
    return;
  }
  applyTargetRevision_ = target;
  waitingApply_ = true;
  applyResultUnknown_ = false;
  effectiveComplete_ = false;
  effectiveReason_ = QStringLiteral("正在等待三个运行节点共同回显配置 revision %1").arg(target);
  emit notice(QStringLiteral("info"), QStringLiteral("已提交，等待三个运行节点共同确认"));
  emit stateChanged();
  if (earlyConfirmedRevision_ == target)
  {
    QJsonObject confirmation;
    confirmation.insert(QStringLiteral("confirmed"), true);
    confirmation.insert(QStringLiteral("target_revision"), target);
    handleApplyConfirmation(confirmation);
  }
}

void PerceptionController::handleSaveResult(const Pending& pending, const QJsonObject& result)
{
  const QJsonValue accepted = result.value(QStringLiteral("accepted"));
  if (!accepted.isBool() || !accepted.toBool())
  {
    waitingSave_ = false;
    const QString message = result.value(QStringLiteral("message")).toString(
        QStringLiteral("保存套件失败"));
    failNotice(message, QStringLiteral("error"));
    return;
  }
  SuiteInfo saved;
  QString error;
  if (!suiteInfoFromJson(result.value(QStringLiteral("suite")), &saved, &error))
  {
    waitingSave_ = false;
    failNotice(QStringLiteral("保存成功但响应缺少套件版本：%1").arg(error), QStringLiteral("error"));
    return;
  }
  waitingSave_ = false;
  const bool created = !pending.context.isEmpty();
  if (created && (saved.id != pending.context || saved.version == 0))
  {
    failNotice(QStringLiteral("车端保存响应的套件编号或版本与请求不符"), QStringLiteral("error"));
    return;
  }
  const bool chooseNew = created || saved.id != baseline_.suite.id || saved.isTemplate;
  if (chooseNew || mode_ != ConsoleMode::Edit || !hasDraft_)
  {
    // 保存为新套件不应替换当前正在编辑的旧基线；只记录并刷新列表。
    emit notice(QStringLiteral("info"), QStringLiteral("套件「%1」已保存为版本 %2")
                                            .arg(saved.name)
                                            .arg(saved.version));
    sendRequest(QStringLiteral("list_suites"), QJsonObject(), PendingKind::Read, false);
    emit stateChanged();
    if (created) emit runtimeSuiteCreated(saved);
    return;
  }
  draft_.suite = saved;
  baseline_.suite = saved;
  activeSuite_ = saved;
  draftDirty_ = draftChanged();
  emit notice(QStringLiteral("info"), QStringLiteral("套件「%1」已保存为版本 %2")
                                          .arg(saved.name)
                                          .arg(saved.version));
  sendRequest(QStringLiteral("list_suites"), QJsonObject(), PendingKind::Read, false);
  emit stateChanged();
}

void PerceptionController::handleDeleteResult(const Pending& pending, const QJsonObject& result)
{
  waitingDelete_ = false;
  if (!result.value(QStringLiteral("accepted")).toBool(false))
  {
    failNotice(result.value(QStringLiteral("message")).toString(QStringLiteral("删除套件失败")),
               QStringLiteral("error"));
    return;
  }
  const int mappingsRemoved = integerValue(result.value(QStringLiteral("route_mappings_removed")), 0);
  emit notice(QStringLiteral("info"),
              QStringLiteral("套件已删除，同时清除 %1 个路线映射").arg(mappingsRemoved));
  if (mode_ == ConsoleMode::Edit && activeSuite_.id == pending.context)
  {
    // 删除当前正在编辑的套件后不能继续拿旧基线保存/应用；回到跟随运行，
    // 让服务端有效配置重新决定页面内容。
    leaveEdit();
  }
  clearAdminSession();
  sendRequest(QStringLiteral("list_suites"), QJsonObject(), PendingKind::Read, false);
  emit stateChanged();
}

void PerceptionController::handleDisplayResult(const QJsonObject&)
{
  emit stateChanged();
}

void PerceptionController::handleAdminResult(const Pending& pending,
                                             const QJsonObject& result)
{
  if (pending.context == QStringLiteral("lock"))
  {
    emit stateChanged();
    return;
  }
  const QString token = result.value(QStringLiteral("editing_token")).toString();
  const int validForMs = result.value(QStringLiteral("valid_for_ms")).toInt(0);
  if (token.isEmpty() || validForMs < 1000 || validForMs > 3600000)
  {
    clearAdminSession();
    failNotice(QStringLiteral("管理员解锁响应无效"), QStringLiteral("error"));
    return;
  }
  adminToken_ = token;
  adminExpiresAtMs_ = monotonicNowMs() + validForMs;
  emit notice(QStringLiteral("info"), QStringLiteral("编辑已解锁；离开空闲或配置变化后会自动锁定"));
  emit stateChanged();
}

void PerceptionController::handleErrorResponse(const Pending& pending, const QJsonObject& error)
{
  const QString code = error.value(QStringLiteral("code")).toString();
  const QString message = error.value(QStringLiteral("message")).toString(
      QStringLiteral("车端感知服务拒绝了请求"));
  QString text = message;
  if (!code.isEmpty())
  {
    text += QStringLiteral("（%1）").arg(code);
  }
  // 旧版 PerceptionBridge 只接受通道 1 的 hello，会对通道 2 的 hello 明确回
  // wrong-channel。这不是链路故障：改从通道 1 重新 hello，本会话后续控制帧
  // 沿用通道 1，避免“新 ant_ui + 未升级网关”直接断掉。新网关仍优先走通道 2。
  if (pending.kind == PendingKind::Hello && code == QStringLiteral("wrong-channel") &&
      controlChannel_ != 1)
  {
    controlChannel_ = 1;
    setLink(LinkState::Handshaking, QStringLiteral("对端网关只支持通道 1，正在兼容协商感知会话"));
    sendRequest(QStringLiteral("hello"), helloParams(), PendingKind::Hello, false);
    return;
  }
  // 网关可能在服务退出后才发现原 Business 服务不可用（或旧网关无条件宣告了
  // perception-console）。这属于“感知服务不可用”，不是一次普通读取失败：
  // 清掉本次会话的陈旧数据并把链路降为 Unsupported，避免页面继续标成已连接，
  // 也避免把裸的服务名/错误码当作唯一提示。
  if (code == QStringLiteral("service-unavailable") &&
      (pending.kind == PendingKind::Read || pending.kind == PendingKind::GetSuite))
  {
    const QString friendly =
        QStringLiteral("车体感知服务当前不可用，请确认车体已启动感知程序（%1）").arg(message);
    serviceUnavailable_ = true;
    serviceRetryAfterMs_ = monotonicNowMs() + kServiceUnavailableRetryMs;
    resetSessionData(true);
    setLink(LinkState::Unsupported, friendly);
    failNotice(friendly, QStringLiteral("warn"));
    return;
  }
  switch (pending.kind)
  {
    case PendingKind::Hello:
      setLink(LinkState::Unsupported, message);
      failNotice(text, QStringLiteral("error"));
      break;
    case PendingKind::Apply:
      waitingApply_ = false;
      applyResultUnknown_ = false;
      applyTargetRevision_.clear();
      earlyConfirmedRevision_.clear();
      failNotice(text, QStringLiteral("error"));
      break;
    case PendingKind::Save:
      waitingSave_ = false;
      failNotice(text, QStringLiteral("error"));
      break;
    case PendingKind::Delete:
      waitingDelete_ = false;
      failNotice(text, QStringLiteral("error"));
      break;
    case PendingKind::Admin:
      if (pending.context == QStringLiteral("unlock"))
      {
        clearAdminSession();
        failNotice(QStringLiteral("管理员解锁失败：%1").arg(message), QStringLiteral("error"));
      }
      else
      {
        emit stateChanged();
      }
      break;
    case PendingKind::Display:
      if (!pending.context.isEmpty() && pending.context == displayGeneration_)
      {
        displayOpen_ = false;
        displayGeneration_.clear();
        emit cloudsCleared();
      }
      emit notice(QStringLiteral("warn"), QStringLiteral("显示预览未开启：%1").arg(message));
      emit stateChanged();
      break;
    case PendingKind::Read:
    case PendingKind::GetSuite:
      failNotice(text, QStringLiteral("error"));
      break;
  }
}

bool PerceptionController::gateCanWrite() const
{
  const bool authorized = !hello_.adminSession || isAdminUnlocked();
  return gatewayConnected_ && linkState_ == LinkState::Ready && hello_.runtimeWrites &&
         authorized && vehicleGateFresh(gate_) && gate_.idle;
}

bool PerceptionController::isAdminUnlocked() const
{
  return !adminToken_.isEmpty() && adminExpiresAtMs_ > monotonicNowMs();
}

void PerceptionController::clearAdminSession()
{
  adminToken_.clear();
  adminExpiresAtMs_ = 0;
}

void PerceptionController::setAdminPassword(const QString& password)
{
  const QString trimmed = password.trimmed();
  adminPassword_ = trimmed.isEmpty() ? QStringLiteral("1") : trimmed;
}

bool PerceptionController::requestAdminUnlock(const QString& password)
{
  if (!gatewayConnected_ || linkState_ != LinkState::Ready || !hello_.runtimeWrites)
  {
    failNotice(QStringLiteral("感知服务未就绪或未开放写入，不能解锁编辑"), QStringLiteral("warn"));
    return false;
  }
  if (!hello_.adminSession)
  {
    failNotice(QStringLiteral("车端后端未启用管理员会话"), QStringLiteral("warn"));
    return false;
  }
  if (!vehicleGateFresh(gate_) || !gate_.idle)
  {
    failNotice(QStringLiteral("请等待车辆处于新鲜的空闲状态后再解锁编辑"), QStringLiteral("warn"));
    return false;
  }
  if (password.isEmpty())
  {
    failNotice(QStringLiteral("管理员密码不能为空"), QStringLiteral("warn"));
    return false;
  }
  // 管理员密码由本项目 ant_ui.json 的 deployment.perception_admin_password 提供
  // （默认 "1"）。车端不再读取/处理 perception_admin_password ROS 参数，也不再
  // 校验密码；本机比对通过后才调用 admin.unlock 领取网关的短时编辑令牌。
  if (password != adminPassword_)
  {
    failNotice(QStringLiteral("管理员密码不正确"), QStringLiteral("warn"));
    return false;
  }
  QJsonObject params;
  params.insert(QStringLiteral("password"), password);
  return sendRequest(QStringLiteral("admin.unlock"), params, PendingKind::Admin, false,
                     QStringLiteral("unlock"));
}

void PerceptionController::lockAdmin()
{
  if (adminToken_.isEmpty())
  {
    return;
  }
  QJsonObject params;
  params.insert(QStringLiteral("admin_token"), adminToken_);
  clearAdminSession();
  if (gatewayConnected_ && linkState_ == LinkState::Ready)
  {
    sendRequest(QStringLiteral("admin.lock"), params, PendingKind::Admin, false,
                QStringLiteral("lock"));
  }
  emit notice(QStringLiteral("info"), QStringLiteral("已锁定编辑"));
  emit stateChanged();
}

bool PerceptionController::canEditRuntime() const
{
  return gateCanWrite();
}

bool PerceptionController::canApplyDraft() const
{
  return mode_ == ConsoleMode::Edit && hasDraft_ && draftDirty_ && !draftStale_ &&
         !waitingApply_ && !waitingSave_ && gateCanWrite() &&
         draft_.configRevision == baseline_.configRevision && validateConfig(draft_).isEmpty();
}

bool PerceptionController::draftChanged() const
{
  return hasDraft_ && configToJson(draft_) != configToJson(baseline_);
}

void PerceptionController::refreshDraftDirty()
{
  draftDirty_ = draftChanged();
}

bool PerceptionController::requestEditOfSuite(const SuiteInfo& suite)
{
  if (!gatewayConnected_ || linkState_ != LinkState::Ready)
  {
    failNotice(QStringLiteral("感知服务未就绪，无法读取套件"), QStringLiteral("warn"));
    return false;
  }
  if (!hello_.runtimeWrites)
  {
    failNotice(QStringLiteral("车端只开放了查看能力，无法进入编辑"), QStringLiteral("warn"));
    return false;
  }
  if (!vehicleGateFresh(gate_))
  {
    failNotice(QStringLiteral("尚未收到新鲜的空闲车辆状态，不能进入编辑"), QStringLiteral("warn"));
    return false;
  }
  if (waitingApply_)
  {
    failNotice(QStringLiteral("正在等待应用确认，暂不能打开其他套件"), QStringLiteral("warn"));
    return false;
  }
  QJsonObject params;
  params.insert(QStringLiteral("suite_id"), suite.id);
  params.insert(QStringLiteral("version"), static_cast<double>(suite.version));
  params.insert(QStringLiteral("is_template"), suite.isTemplate);
  return sendRequest(QStringLiteral("get_suite"), params, PendingKind::GetSuite, false);
}

bool PerceptionController::beginEditWithConfig(const PerceptionConfig& config)
{
  if (!gateCanWrite())
  {
    failNotice(QStringLiteral("车辆不满足新鲜空闲门控，不能进入运行编辑"), QStringLiteral("warn"));
    return false;
  }
  const QString error = validateConfig(config);
  if (!error.isEmpty())
  {
    failNotice(QStringLiteral("套件快照无效：%1").arg(error), QStringLiteral("error"));
    return false;
  }
  if (config.configRevision.isEmpty())
  {
    failNotice(QStringLiteral("套件快照缺少 config revision，不能建立可提交基线"), QStringLiteral("error"));
    return false;
  }
  baseline_ = config;
  draft_ = config;
  activeSuite_ = config.suite;
  hasDraft_ = true;
  draftStale_ = false;
  draftDirty_ = false;
  waitingApply_ = false;
  applyResultUnknown_ = false;
  applyTargetRevision_.clear();
  setMode(ConsoleMode::Edit);
  emit notice(QStringLiteral("info"), QStringLiteral("已读取套件基线，可以编辑草稿"));
  syncDisplay();
  emit stateChanged();
  return true;
}

bool PerceptionController::setDraftConfig(const PerceptionConfig& draft)
{
  if (mode_ != ConsoleMode::Edit && mode_ != ConsoleMode::Training)
  {
    failNotice(QStringLiteral("当前为跟随运行模式，草稿不可编辑"), QStringLiteral("warn"));
    return false;
  }
  if (mode_ == ConsoleMode::Edit && waitingApply_)
  {
    failNotice(QStringLiteral("正在等待应用确认，暂不能改动这份草稿"), QStringLiteral("warn"));
    return false;
  }
  if (draft.schemaVersion != kPerceptionModelSchema || draft.suite.id.isEmpty())
  {
    failNotice(QStringLiteral("草稿缺少有效 schema 或套件 id"), QStringLiteral("error"));
    return false;
  }
  if (mode_ == ConsoleMode::Edit)
  {
    if (!hasDraft_ || draft.suite.id != baseline_.suite.id ||
        draft.configRevision != baseline_.configRevision)
    {
      failNotice(QStringLiteral("草稿不能修改套件身份或基线 revision"), QStringLiteral("error"));
      return false;
    }
    if (draftStale_)
    {
      failNotice(QStringLiteral("草稿基线已失效，请重新读取后再编辑"), QStringLiteral("warn"));
      return false;
    }
  }
  draft_ = draft;
  hasDraft_ = true;
  refreshDraftDirty();
  emit stateChanged();
  return true;
}

void PerceptionController::discardDraft()
{
  if (!hasDraft_ || mode_ == ConsoleMode::FollowRuntime)
  {
    return;
  }
  draft_ = baseline_;
  refreshDraftDirty();
  if (mode_ == ConsoleMode::Training)
  {
    draftStale_ = false;
  }
  emit notice(QStringLiteral("info"), QStringLiteral("已放弃草稿修改"));
  emit stateChanged();
}

bool PerceptionController::applyDraft()
{
  if (mode_ != ConsoleMode::Edit || !hasDraft_)
  {
    failNotice(QStringLiteral("只有运行编辑草稿可以应用"), QStringLiteral("warn"));
    return false;
  }
  if (draftStale_)
  {
    failNotice(QStringLiteral("草稿基线已失效，不能提交；请重新读取套件"), QStringLiteral("warn"));
    return false;
  }
  if (waitingApply_)
  {
    failNotice(QStringLiteral("已有一次应用正在等待确认，没有自动重试"), QStringLiteral("warn"));
    return false;
  }
  if (!gateCanWrite())
  {
    failNotice(QStringLiteral("车辆不处于新鲜空闲状态，不能提交运行配置"), QStringLiteral("warn"));
    return false;
  }
  const QString error = validateConfig(draft_);
  if (!error.isEmpty())
  {
    failNotice(QStringLiteral("提交前校验失败：%1").arg(error), QStringLiteral("error"));
    return false;
  }
  const QStringList warnings = configWarnings(draft_);
  Q_UNUSED(warnings)
  QJsonObject params;
  params.insert(QStringLiteral("base_revision"), baseline_.configRevision);
  params.insert(QStringLiteral("config"), configToJson(draft_));
  const bool sent = sendRequest(QStringLiteral("apply_config"), params, PendingKind::Apply, true);
  if (sent)
  {
    earlyConfirmedRevision_.clear();
    waitingApply_ = true;
    applyResultUnknown_ = false;
    applyTargetRevision_.clear();
    effectiveComplete_ = false;
    effectiveReason_ = QStringLiteral("配置已提交，正在等待原服务答复与三节点确认");
    emit notice(QStringLiteral("info"), QStringLiteral("正在提交运行配置…"));
    emit stateChanged();
  }
  return sent;
}

bool PerceptionController::saveDraftAsNew(const QString& suiteId, const QString& displayName,
                                          const QString& description, bool isTemplate)
{
  if (mode_ != ConsoleMode::Edit || !hasDraft_ || draftStale_ || waitingSave_ ||
      waitingApply_ || !gateCanWrite())
  {
    failNotice(QStringLiteral("当前不能保存新套件：需要未过期的运行编辑和空闲车辆"), QStringLiteral("warn"));
    return false;
  }
  PerceptionConfig saved = draft_;
  saved.suite.id = suiteId;
  saved.suite.name = displayName;
  saved.suite.description = description;
  saved.suite.version = 1;
  saved.suite.isTemplate = isTemplate;
  saved.suite.revision.clear();
  const QString error = validateConfig(saved);
  if (!error.isEmpty())
  {
    failNotice(QStringLiteral("保存前校验失败：%1").arg(error), QStringLiteral("error"));
    return false;
  }
  QJsonObject params;
  params.insert(QStringLiteral("create"), true);
  params.insert(QStringLiteral("suite"), suiteInfoToJson(saved.suite));
  params.insert(QStringLiteral("config"), configToJson(saved));
  const bool sent = sendRequest(QStringLiteral("save_suite"), params, PendingKind::Save, true, suiteId);
  if (sent)
  {
    waitingSave_ = true;
    emit notice(QStringLiteral("info"), QStringLiteral("正在保存新套件…"));
    emit stateChanged();
  }
  return sent;
}

bool PerceptionController::saveDraft()
{
  if (mode_ != ConsoleMode::Edit || !hasDraft_ || draftStale_ || waitingSave_ ||
      waitingApply_ || !gateCanWrite())
  {
    failNotice(QStringLiteral("当前不能保存套件：需要未过期的运行编辑和空闲车辆"), QStringLiteral("warn"));
    return false;
  }
  if (baseline_.suite.isTemplate || baseline_.suite.suiteKind != QStringLiteral("base"))
  {
    failNotice(QStringLiteral("模板和特殊工况只能另存，不直接覆盖"), QStringLiteral("warn"));
    return false;
  }
  const QString error = validateConfig(draft_);
  if (!error.isEmpty())
  {
    failNotice(QStringLiteral("保存前校验失败：%1").arg(error), QStringLiteral("error"));
    return false;
  }
  QJsonObject params;
  params.insert(QStringLiteral("create"), false);
  params.insert(QStringLiteral("suite"), suiteInfoToJson(draft_.suite));
  params.insert(QStringLiteral("config"), configToJson(draft_));
  const bool sent = sendRequest(QStringLiteral("save_suite"), params, PendingKind::Save, true);
  if (sent)
  {
    waitingSave_ = true;
    emit notice(QStringLiteral("info"), QStringLiteral("正在保存套件…"));
    emit stateChanged();
  }
  return sent;
}

bool PerceptionController::deleteSuite(const SuiteInfo& suite)
{
  if (!gateCanWrite() || waitingDelete_ || waitingSave_ || waitingApply_ || suite.isTemplate)
  {
    failNotice(QStringLiteral("当前不能删除该套件"), QStringLiteral("warn"));
    return false;
  }
  QJsonObject params;
  params.insert(QStringLiteral("suite_id"), suite.id);
  params.insert(QStringLiteral("version"), static_cast<double>(suite.version));
  const bool sent = sendRequest(QStringLiteral("delete_suite"), params, PendingKind::Delete, true,
                                suite.id);
  if (sent)
  {
    waitingDelete_ = true;
    emit stateChanged();
  }
  return sent;
}

bool PerceptionController::startTraining(const PerceptionConfig& config)
{
  if (waitingApply_)
  {
    failNotice(QStringLiteral("仍有应用等待确认；结果明确前不能进入训练模式"), QStringLiteral("warn"));
    return false;
  }
  const QString error = validateConfig(config);
  if (!error.isEmpty())
  {
    failNotice(QStringLiteral("训练草稿无效：%1").arg(error), QStringLiteral("error"));
    return false;
  }
  clearAdminSession();
  closeDisplay();
  pending_.clear();
  assembler_.clear();
  baseline_ = config;
  draft_ = config;
  activeSuite_ = config.suite;
  hasDraft_ = true;
  draftDirty_ = false;
  draftStale_ = false;
  waitingApply_ = false;
  applyResultUnknown_ = false;
  applyTargetRevision_.clear();
  showIntrusions_ = false;
  showCalibration_ = false;
  setMode(ConsoleMode::Training);
  emit notice(QStringLiteral("info"), QStringLiteral("已进入离线训练；不会应用运行配置"));
  emit stateChanged();
  return true;
}

bool PerceptionController::startTrainingExample()
{
  return startTraining(makeTrainingExample());
}

bool PerceptionController::markTrainingSaved(const PerceptionConfig& saved)
{
  if (mode_ != ConsoleMode::Training)
  {
    return false;
  }
  baseline_ = saved;
  draft_ = saved;
  activeSuite_ = saved.suite;
  draftDirty_ = false;
  draftStale_ = false;
  emit stateChanged();
  return true;
}

void PerceptionController::leaveTraining()
{
  if (mode_ != ConsoleMode::Training)
  {
    return;
  }
  clearAdminSession();
  setMode(ConsoleMode::FollowRuntime);
  baseline_ = PerceptionConfig();
  draft_ = PerceptionConfig();
  activeSuite_ = SuiteInfo();
  hasDraft_ = false;
  draftDirty_ = false;
  draftStale_ = false;
  if (linkState_ == LinkState::Ready)
  {
    refresh();
    syncDisplay();
  }
  emit notice(QStringLiteral("info"), QStringLiteral("已退出离线训练，回到跟随运行"));
  emit stateChanged();
}

void PerceptionController::leaveEdit()
{
  if (mode_ != ConsoleMode::Edit)
  {
    return;
  }
  clearAdminSession();
  closeDisplay();
  setMode(ConsoleMode::FollowRuntime);
  baseline_ = PerceptionConfig();
  draft_ = PerceptionConfig();
  activeSuite_ = SuiteInfo();
  hasDraft_ = false;
  draftDirty_ = false;
  draftStale_ = false;
  waitingApply_ = false;
  applyTargetRevision_.clear();
  syncDisplay();
  emit stateChanged();
}

void PerceptionController::markDraftStale(const QString& reason)
{
  if (mode_ != ConsoleMode::Edit || !hasDraft_)
  {
    return;
  }
  const bool changed = !draftStale_;
  draftStale_ = true;
  clearAdminSession();
  if (changed)
  {
    emit notice(QStringLiteral("warn"), reason);
    closeDisplay();
    emit stateChanged();
  }
}

QJsonObject PerceptionController::gateToJson() const
{
  QJsonObject object;
  object.insert(QStringLiteral("received"), gate_.received);
  object.insert(QStringLiteral("idle"), gate_.idle);
  object.insert(QStringLiteral("text"), gate_.text);
  object.insert(QStringLiteral("valid_for_ms"), gate_.validForMs);
  return object;
}

void PerceptionController::setTopicCloudsAvailable(bool available)
{
  if (topicCloudsAvailable_ == available) return;
  topicCloudsAvailable_ = available;
  if (!available)
  {
    showIntrusions_ = false;
    showCalibration_ = false;
  }
  syncDisplay();
  emit stateChanged();
}

void PerceptionController::setIntrusionDisplayEnabled(bool enabled)
{
  setCloudDisplayEnabled(CloudKind::Intrusion, enabled);
}

void PerceptionController::setCalibrationDisplayEnabled(bool enabled)
{
  setCloudDisplayEnabled(CloudKind::Calibration, enabled);
}

void PerceptionController::setCloudDisplayEnabled(CloudKind kind, bool enabled)
{
  const bool previewAvailable = hello_.cloudPreview && linkState_ == LinkState::Ready;
  if (enabled && (isTraining() || (!topicCloudsAvailable_ && !previewAvailable)))
  {
    failNotice(isTraining() ? QStringLiteral("离线训练已停止实时点云显示")
                            : QStringLiteral("车端未开放点云预览能力"), QStringLiteral("warn"));
    return;
  }
  bool& selected = kind == CloudKind::Intrusion ? showIntrusions_ : showCalibration_;
  if (selected == enabled) return;
  if (enabled)
  {
    showIntrusions_ = kind == CloudKind::Intrusion;
    showCalibration_ = kind == CloudKind::Calibration;
  }
  else
  {
    selected = false;
  }
  syncDisplay();
  emit stateChanged();
}

void PerceptionController::syncDisplay()
{
  // 通道 3 已提供原始话题时，页面直接按当前场景筛选，避免叠加旧预览会话。
  if (topicCloudsAvailable_ || mode_ == ConsoleMode::Training || !gatewayConnected_ ||
      linkState_ != LinkState::Ready || !hello_.cloudPreview || (!showIntrusions_ && !showCalibration_))
  {
    closeDisplay();
    return;
  }
  if (mode_ == ConsoleMode::FollowRuntime && !effectiveComplete_)
  {
    closeDisplay();
    return;
  }
  if (mode_ == ConsoleMode::Edit &&
      (!hasDraft_ || draftStale_ || !validateConfig(draft_).isEmpty()))
  {
    closeDisplay();
    return;
  }

  const QString generation = newRequestId();
  QJsonObject params;
  params.insert(QStringLiteral("session_id"), displaySessionId_);
  params.insert(QStringLiteral("display_generation"), generation);
  params.insert(QStringLiteral("channel_token"), hello_.channelToken);
  params.insert(QStringLiteral("mode"),
                mode_ == ConsoleMode::FollowRuntime ? QStringLiteral("follow")
                                                   : QStringLiteral("edit"));
  params.insert(QStringLiteral("show_intrusions"), showIntrusions_);
  params.insert(QStringLiteral("show_calibration"), showCalibration_);
  if (mode_ == ConsoleMode::FollowRuntime)
  {
    params.insert(QStringLiteral("config_revision"), effectiveConfig_.configRevision);
  }
  else
  {
    params.insert(QStringLiteral("config_revision"), baseline_.configRevision);
    params.insert(QStringLiteral("preview"), configToJson(draft_));
  }

  const bool alreadyOpen = displayOpen_;
  displayGeneration_ = generation;
  displayOpen_ = true;
  emit cloudsCleared();
  const bool sent = sendRequest(alreadyOpen ? QStringLiteral("display.update")
                                           : QStringLiteral("display.open"),
                                params, PendingKind::Display, false, generation);
  if (!sent)
  {
    displayOpen_ = false;
    displayGeneration_.clear();
  }
  emit stateChanged();
}

void PerceptionController::closeDisplay()
{
  if (!displayOpen_ && displayGeneration_.isEmpty())
  {
    return;
  }
  if (gatewayConnected_ && linkState_ == LinkState::Ready && mode_ != ConsoleMode::Training)
  {
    QJsonObject params;
    params.insert(QStringLiteral("session_id"), displaySessionId_);
    params.insert(QStringLiteral("channel_token"), hello_.channelToken);
    sendRequest(QStringLiteral("display.close"), params, PendingKind::Display, false);
  }
  displayOpen_ = false;
  displayGeneration_.clear();
  emit cloudsCleared();
  emit stateChanged();
}

void PerceptionController::handleCloudFrame(const QByteArray& body, int channel)
{
  if (mode_ == ConsoleMode::Training ||
      (mode_ == ConsoleMode::FollowRuntime && !(showIntrusions_ || showCalibration_)))
  {
    return;
  }
  if (channel != 3)
  {
    return;
  }
  CloudPacket packet;
  QString error;
  if (!decodeCloudPacket(body, &packet, &error))
  {
    emit notice(QStringLiteral("warn"), QStringLiteral("点云显示帧被丢弃：%1").arg(error));
    return;
  }
  if (!displayOpen_ || packet.sessionId != displaySessionId_ ||
      packet.displayGeneration != displayGeneration_)
  {
    return;
  }
  if (packet.kind == CloudKind::Intrusion && !showIntrusions_)
  {
    return;
  }
  if (packet.kind == CloudKind::Calibration && !showCalibration_)
  {
    return;
  }
  emit cloudReceived(packet);
}

void PerceptionController::expirePending()
{
  timeoutSweep();
}

void PerceptionController::timeoutSweep()
{
  if (pending_.isEmpty())
  {
    return;
  }
  QStringList expired;
  for (auto it = pending_.constBegin(); it != pending_.constEnd(); ++it)
  {
    const Pending& pending = it.value();
    int limitMs = 8000;
    switch (pending.kind)
    {
      case PendingKind::Hello:
        limitMs = 5000;
        break;
      case PendingKind::Apply:
      case PendingKind::Save:
        limitMs = 20000;
        break;
      case PendingKind::Delete:
        limitMs = 15000;
        break;
      case PendingKind::Admin:
        limitMs = 8000;
        break;
      case PendingKind::Display:
        limitMs = 5000;
        break;
      case PendingKind::Read:
      case PendingKind::GetSuite:
        limitMs = 8000;
        break;
    }
    if (pending.elapsed.elapsed() > limitMs)
    {
      expired.append(it.key());
    }
  }
  if (expired.isEmpty())
  {
    return;
  }
  for (const QString& id : expired)
  {
    const Pending pending = pending_.take(id);
    switch (pending.kind)
    {
      case PendingKind::Hello:
        setLink(LinkState::Stale, QStringLiteral("感知会话握手超时，等待网关重新声明能力"));
        failNotice(QStringLiteral("感知握手超时；不会自动重试"), QStringLiteral("warn"));
        break;
      case PendingKind::Apply:
        waitingApply_ = false;
        applyResultUnknown_ = true;
        earlyConfirmedRevision_.clear();
        failNotice(QStringLiteral("提交结果未知：服务答复超时。请刷新有效配置核对，未自动重试"),
                   QStringLiteral("warn"));
        markDraftStale(QStringLiteral("提交答复超时，草稿基线不再可提交；请重新读取套件"));
        break;
      case PendingKind::Save:
        waitingSave_ = false;
        failNotice(QStringLiteral("保存结果未知：正在保存的版本可能已写入，请刷新列表核对"),
                   QStringLiteral("warn"));
        break;
      case PendingKind::Delete:
        waitingDelete_ = false;
        failNotice(QStringLiteral("删除结果未知，请刷新套件列表核对"), QStringLiteral("warn"));
        break;
      case PendingKind::Admin:
        if (pending.context == QStringLiteral("unlock"))
        {
          clearAdminSession();
          failNotice(QStringLiteral("管理员解锁请求超时，请重试"), QStringLiteral("warn"));
        }
        break;
      case PendingKind::Display:
        if (pending.context == displayGeneration_)
        {
          displayOpen_ = false;
          displayGeneration_.clear();
          emit cloudsCleared();
        }
        emit notice(QStringLiteral("warn"), QStringLiteral("显示预览请求超时，已停止等待点云"));
        emit stateChanged();
        break;
      case PendingKind::Read:
      case PendingKind::GetSuite:
        failNotice(QStringLiteral("感知请求「%1」超时").arg(pending.method), QStringLiteral("warn"));
        break;
    }
  }
}

}  // namespace perception
}  // namespace ant_ui
