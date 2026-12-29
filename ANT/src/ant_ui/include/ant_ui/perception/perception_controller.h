/**
 * @file perception_controller.h
 * @brief 感知页的会话与状态机：连接协商、只读基线、草稿、提交确认和训练。
 *
 * 控制器不依赖 QWidget，也不直接使用 Socket；发送通过 sendFramesRequested
 * 交给 MainWindow 的现有网关通道。页面、建模和会话测试共用这一对象。
 */
#ifndef ANT_UI_PERCEPTION_PERCEPTION_CONTROLLER_H
#define ANT_UI_PERCEPTION_PERCEPTION_CONTROLLER_H

#include "ant_ui/perception/perception_protocol.h"
#include "ant_ui/perception/perception_types.h"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

namespace ant_ui
{
namespace perception
{

class PerceptionController final : public QObject
{
  Q_OBJECT

public:
  explicit PerceptionController(QObject* parent = nullptr);
  ~PerceptionController() override;

  // ---- 网关/会话生命周期（MainWindow 调用） ----
  void setGatewayConnected(bool connected);
  void setGatewayPong(const QJsonObject& pongContent);
  void handleGatewayFrame(const QJsonObject& envelope);
  void handleCloudFrame(const QByteArray& body, int channel);

  // ---- 只读/状态访问 ----
  LinkState linkState() const { return linkState_; }
  QString linkDetail() const { return linkDetail_; }
  const HelloInfo& hello() const { return hello_; }
  bool isReady() const { return linkState_ == LinkState::Ready; }
  const SuiteCatalog& catalog() const { return catalog_; }
  const PerceptionConfig& effectiveConfig() const { return effectiveConfig_; }
  bool hasCompleteEffectiveConfig() const { return effectiveComplete_; }
  QString effectiveReason() const { return effectiveReason_; }
  const VehicleGate& vehicleGate() const { return gate_; }
  const QVector<IndicatorState>& indicators() const { return indicators_; }
  ConsoleMode mode() const { return mode_; }
  bool isDraftDirty() const { return draftDirty_; }
  bool isDraftStale() const { return draftStale_; }
  bool isWaitingForApply() const { return waitingApply_; }
  bool isWaitingForSave() const { return waitingSave_; }
  bool isWaitingForDelete() const { return waitingDelete_; }
  bool isApplyResultUnknown() const { return applyResultUnknown_; }
  bool canEditRuntime() const;
  bool adminSessionRequired() const { return hello_.adminSession; }
  bool isAdminUnlocked() const;
  /**
   * @brief 设置「解锁编辑」的本地校验密码。
   *
   * MainWindow 从 ant_ui.json 的 deployment.perception_admin_password 读取后
   * 传入；空/纯空白回退默认 "1"。密码只在本地比对，不写回配置、不记日志、
   * 不要求车端配置 perception_admin_password。
   */
  void setAdminPassword(const QString& password);
  bool requestAdminUnlock(const QString& password);
  void lockAdmin();
  bool canApplyDraft() const;
  bool isTraining() const { return mode_ == ConsoleMode::Training; }
  const PerceptionConfig& draftConfig() const { return draft_; }
  const PerceptionConfig& baselineConfig() const { return baseline_; }
  const SuiteInfo& activeSuite() const { return activeSuite_; }
  QString lastError() const { return lastError_; }
  QString applyTargetRevision() const { return applyTargetRevision_; }
  QString displayGeneration() const { return displayGeneration_; }
  QString displaySessionId() const { return displaySessionId_; }
  void setTopicCloudsAvailable(bool available);
  bool topicCloudsAvailable() const { return topicCloudsAvailable_; }
  bool intrusionDisplayEnabled() const { return showIntrusions_; }
  bool calibrationDisplayEnabled() const { return showCalibration_; }

  // ---- 用户操作 ----
  void refresh();
  bool requestEditOfSuite(const SuiteInfo& suite);
  bool beginEditWithConfig(const PerceptionConfig& config);
  bool setDraftConfig(const PerceptionConfig& draft);
  void discardDraft();
  bool applyDraft();
  bool saveDraftAsNew(const QString& suiteId, const QString& displayName,
                      const QString& description, bool isTemplate);
  bool saveDraft();
  bool deleteSuite(const SuiteInfo& suite);
  bool startTraining(const PerceptionConfig& config);
  bool startTrainingExample();
  /** @brief 本地仓库成功落盘后，刷新训练基线并清除未保存标记；不触发网络请求。 */
  bool markTrainingSaved(const PerceptionConfig& saved);
  void leaveTraining();
  void leaveEdit();
  void setIntrusionDisplayEnabled(bool enabled);
  void setCalibrationDisplayEnabled(bool enabled);
  void syncDisplay();
  void expirePending();

signals:
  void stateChanged();
  /** @brief 交给现有 VehicleClient 的 channel 1；每项都是完整 frame body。 */
  void sendFramesRequested(const QVector<QByteArray>& frames, int channel);
  void notice(const QString& level, const QString& text);
  void runtimeSuiteCreated(const ant_ui::perception::SuiteInfo& suite);
  void cloudReceived(const ant_ui::perception::CloudPacket& packet);
  void cloudsCleared();

private slots:
  void timeoutSweep();

private:
  enum class PendingKind
  {
    Hello,
    Read,
    GetSuite,
    Apply,
    Save,
    Delete,
    Admin,
    Display,
  };
  struct Pending
  {
    QString method;
    PendingKind kind{PendingKind::Read};
    bool write{false};
    bool timedOut{false};
    QElapsedTimer elapsed;
    QString context;
  };

  bool sendRequest(const QString& method, const QJsonObject& params, PendingKind kind,
                   bool write, const QString& context = QString());
  void handleContent(const QJsonObject& content);
  void handleResponse(const QJsonObject& content);
  void handleEvent(const QJsonObject& content);
  void handleHelloResult(const QString& id, const QJsonObject& result);
  void handleListSuites(const QJsonObject& result);
  void handleEffectiveResult(const QJsonObject& result);
  void handleStateResult(const QJsonObject& result);
  void handleGateEvent(const QJsonObject& content);
  void handleEffectiveEvent(const QJsonObject& content);
  void handleApplyConfirmation(const QJsonObject& content);
  void handleIndicators(const QJsonObject& content);
  void handleApplyResult(const QString& id, const QJsonObject& result);
  void handleSaveResult(const Pending& pending, const QJsonObject& result);
  void handleDeleteResult(const Pending& pending, const QJsonObject& result);
  void handleAdminResult(const Pending& pending, const QJsonObject& result);
  void handleDisplayResult(const QJsonObject& result);
  void handleErrorResponse(const Pending& pending, const QJsonObject& error);
  void failNotice(const QString& text, const QString& level = QStringLiteral("error"));
  void setLink(LinkState state, const QString& detail);
  void setMode(ConsoleMode mode);
  void clearAdminSession();
  void markDraftStale(const QString& reason);
  void refreshDraftDirty();
  bool draftChanged() const;
  QJsonObject gateToJson() const;
  bool parseGate(const QJsonObject& object, VehicleGate* gate) const;
  bool parseIndicators(const QJsonValue& value, QVector<IndicatorState>* indicators) const;
  bool gateCanWrite() const;
  void resetSessionData(bool keepDraft);
  void sendDisplayOpenOrUpdate();
  void setCloudDisplayEnabled(CloudKind kind, bool enabled);
  void closeDisplay();

  LinkState linkState_{LinkState::Disconnected};
  QString linkDetail_;
  bool gatewayConnected_{false};
  HelloInfo hello_;
  SuiteCatalog catalog_;
  bool effectiveComplete_{false};
  QString effectiveReason_;
  PerceptionConfig effectiveConfig_;
  VehicleGate gate_;
  QVector<IndicatorState> indicators_;
  ConsoleMode mode_{ConsoleMode::FollowRuntime};
  PerceptionConfig draft_;
  PerceptionConfig baseline_;
  SuiteInfo activeSuite_;
  bool hasDraft_{false};
  bool draftDirty_{false};
  bool draftStale_{false};
  bool waitingApply_{false};
  bool waitingSave_{false};
  bool waitingDelete_{false};
  bool applyResultUnknown_{false};
  QString applyTargetRevision_;
  QString earlyConfirmedRevision_;
  // 原 Business 服务退出时网关可能还短暂宣告着 perception-console。读取收到
  // service-unavailable 后先暂停由 pong 触发的自动握手，避免每个心跳都重来
  // 一遍 hello/list_suites；服务位撤回后立即恢复，或到期后由下一次 pong 重试。
  bool serviceUnavailable_{false};
  qint64 serviceRetryAfterMs_{0};
  // 感知控制的发送通道：新网关固定用 2；旧网关以 wrong-channel 明确拒绝
  // 通道 2 的 hello 时，本会话退回 1（重连/能力重新宣告后重新尝试 2）。
  int controlChannel_{kPerceptionControlChannel};
  /** @brief 解锁密码（默认 "1"）；来自项目配置文件，仅用于本地比对。 */
  QString adminPassword_{QStringLiteral("1")};
  QString adminToken_;
  qint64 adminExpiresAtMs_{0};
  QString pendingReadState_;
  QString lastError_;
  QHash<QString, Pending> pending_;
  QTimer timeoutTimer_;
  ChunkAssembler assembler_;

  // 显示点云只接受当前会话与当前代次，其他帧全部丢弃。
  QString displaySessionId_;
  QString displayGeneration_;
  bool topicCloudsAvailable_{false};
  bool showIntrusions_{false};
  bool showCalibration_{false};
  bool displayOpen_{false};
  int displaySeq_{0};
};

}  // namespace perception
}  // namespace ant_ui

Q_DECLARE_METATYPE(ant_ui::perception::CloudPacket)

#endif  // ANT_UI_PERCEPTION_PERCEPTION_CONTROLLER_H
