/**
 * @file log_retention_dialog.h
 * @brief 「行车日志 → 留存配置…」窗口：GET 当前策略 → 校验 → POST → 轮询确认。
 *
 * 关键约束（依据：D:/ui/日志留存配置接口.pdf）：
 *  - 登录响应 admin 必须为 true；普通读取账号不允许进入提交流程。
 *  - 提交前：available=true、state 存在、pending=null、configured==applied；
 *    中央入口还要求最近一次状态上报距今不足 30 秒。
 *  - POST 始终带 device_id、revision（取当前 state.configured.revision）、
 *    days、max_bytes。可选字段仅在用户真正修改时提交，模块表整体替换。
 *  - POST 成功只表示已接收/已排队；必须继续用 GET 轮询到 pending 清空且
 *    configured.revision 与 applied.revision 都等于本次 POST 响应给出的目标版本。
 *    修改 CPU 上限时还核对 state.cpu.actual。
 */
#ifndef ANT_UI_UI_LOG_RETENTION_DIALOG_H
#define ANT_UI_UI_LOG_RETENTION_DIALOG_H

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include "ant_ui/protocol/log_service_api.h"
#include "ant_ui/protocol/log_service_client.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTimer;

namespace ant_ui
{
namespace ui
{

class LogServiceConnectionWidget;

class LogRetentionDialog final : public QWidget
{
public:
  explicit LogRetentionDialog(QWidget* parent = nullptr);
  ~LogRetentionDialog() override;

  bool isPollingConfirmation() const { return polling_; }
  /** @brief 已连接车体时，把车体 IP 自动填入连接区（不覆盖手工填写的地址）。 */
  void applyConnectedVehicleHost(const QString& host);

private:
  void buildUi();
  void wireSignals();
  void refreshPresentation();
  void updateStateSummary();
  void populateEditor(const protocol::LogRetentionSnapshot& snapshot);
  void clearEditorForNoSnapshot();
  void updateModuleRowEnabled(int row);
  void updateMaxBytesHint();
  QStringList topicListFromEdit(const QPlainTextEdit* edit) const;
  protocol::LogRetentionRecordingSettings recordingSettingsFromUi() const;

  bool busy() const;

  // ---- 入口 / 登录 ----
  void onLoginRequested(protocol::LogServiceEntry entry, const QUrl& baseUrl,
                        const QString& username, const QString& password);
  void onLoginFinished(quint64 requestEpoch,
                       const protocol::LogServiceClient::Response& response);
  void onLogoutRequested();
  void invalidateSession(const QString& reason);

  // ---- 车辆 / 当前策略 ----
  void fetchDevices();
  void onDevicesFinished(quint64 requestEpoch, quint64 request,
                         const protocol::LogServiceClient::Response& response);
  void populateDevices(const QVector<protocol::LogDevice>& devices);
  void requestSnapshot(bool background);
  void onSnapshotFinished(quint64 requestEpoch, quint64 request, const QString& deviceId,
                          bool background,
                          const protocol::LogServiceClient::Response& response);
  void loadSnapshotIntoEditor(const protocol::LogRetentionSnapshot& snapshot);

  // ---- 提交 / 确认 ----
  void submitModification();
  void onUpdateFinished(const protocol::LogServiceClient::Response& response,
                        bool cpuWasChanged, qint64 cpuTarget);
  void pollRetention();
  void onPollFinished(const protocol::LogServiceClient::Response& response);
  void endPolling();
  void setFormMessage(const QString& text, bool error = false);

  LogServiceConnectionWidget* connection_{nullptr};

  QLabel* stateSummaryLabel_{nullptr};
  QLabel* readinessLabel_{nullptr};

  QGroupBox* editorGroup_{nullptr};
  QDoubleSpinBox* daysSpin_{nullptr};
  QDoubleSpinBox* maxBytesSpin_{nullptr};
  QLabel* maxBytesHintLabel_{nullptr};

  QTableWidget* moduleTable_{nullptr};
  QVector<QDoubleSpinBox*> moduleDaysSpins_;
  QVector<QDoubleSpinBox*> moduleBytesSpins_;

  QGroupBox* recordingGroup_{nullptr};
  QPlainTextEdit* disabledTopicsEdit_{nullptr};
  QCheckBox* idleEnabledCheck_{nullptr};
  QDoubleSpinBox* idleGraceSpin_{nullptr};
  QDoubleSpinBox* idleSpeedSpin_{nullptr};
  QPlainTextEdit* idleTopicsEdit_{nullptr};
  QLabel* recordingHintLabel_{nullptr};

  QGroupBox* cpuGroup_{nullptr};
  QLabel* cpuStatusLabel_{nullptr};
  QCheckBox* cpuChangeCheck_{nullptr};
  QSpinBox* cpuPercentSpin_{nullptr};
  QLabel* cpuHintLabel_{nullptr};

  QDoubleSpinBox* protectionSpin_{nullptr};
  QLabel* protectionHintLabel_{nullptr};
  QLabel* formMessageLabel_{nullptr};

  QComboBox* deviceCombo_{nullptr};
  QPushButton* refreshDevicesButton_{nullptr};
  QPushButton* refreshSnapshotButton_{nullptr};
  QPushButton* submitButton_{nullptr};

  protocol::LogServiceClient* client_{nullptr};
  QTimer* pollTimer_{nullptr};
  QTimer* clockTimer_{nullptr};
  QTimer* backgroundTimer_{nullptr};

  bool loggedIn_{false};
  bool loggingIn_{false};
  quint64 epoch_{0};

  QVector<protocol::LogDevice> devices_;
  bool devicesLoading_{false};
  quint64 devicesRequest_{0};

  protocol::LogRetentionSnapshot snapshot_;
  bool hasSnapshot_{false};
  QString snapshotDeviceId_;
  bool loadingSnapshot_{false};
  bool backgroundLoading_{false};
  quint64 snapshotRequest_{0};

  bool submitting_{false};
  bool polling_{false};
  bool pollInFlight_{false};
  quint64 pollToken_{0};
  quint64 pollSequence_{0};
  QString targetRevision_;
  QString pollDeviceId_;
  bool pollCpuWasChanged_{false};
  qint64 pollCpuTarget_{0};

  // 载入编辑器时记录的可选能力/基线；提交按“只发真正修改的可选字段”比较。
  bool protectionAvailable_{false};
  qint64 protectionBaseline_{0};
  bool recordingUiAvailable_{false};
  protocol::LogRetentionRecordingSettings recordingBaseline_;
  protocol::LogRetentionCpuSettings cpuBaseline_;
  bool populatingEditor_{false};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_LOG_RETENTION_DIALOG_H
