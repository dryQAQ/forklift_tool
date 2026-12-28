/**
 * @file tool1_debug_page.h
 * @brief 工具1 协议调试台：ROS 发送部分 / 本软件及网关整合部分分开显示
 *
 * 页面只接收 MainWindow 旁路送来的帧并展示：
 *   - 左侧：op=publish 的 ROS 数据（按话题汇总、解析载荷、原始 body / 整帧 HEX）；
 *   - 右侧：链路/网关整合状态、其他整合消息与协议错误、封套与原始帧。
 *
 * 不做订阅、不发送、不读文件；所有解析规则在 debug::DebugFrameStore 内，便于单测。
 * 页面默认处于暂停状态：打开时不刷新缓冲历史，点「继续」后才开始刷新视图。
 */
#ifndef ANT_UI_UI_TOOL1_DEBUG_PAGE_H
#define ANT_UI_UI_TOOL1_DEBUG_PAGE_H

#include <QByteArray>
#include <QString>
#include <QVector>
#include <QWidget>

#include "ant_ui/debug/debug_frame_store.h"

class QCheckBox;
class QComboBox;
class QJsonObject;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QShowEvent;
class QTableWidget;
class QTabWidget;
class QTimer;

namespace ant_ui
{
namespace ui
{

class Tool1DebugPage final : public QWidget
{
  Q_OBJECT

public:
  explicit Tool1DebugPage(QWidget* parent = nullptr);
  ~Tool1DebugPage() override = default;

  /** @brief MainWindow 旁路送入一帧（服务端/客户端模式共用）。 */
  void recordIncomingFrame(const debug::IncomingFrame& frame);
  /** @brief 接收 IO 线程已解码的批量帧；GUI 只做 append/trim。 */
  void recordDecodedFrames(const QVector<debug::DebugFrame>& frames);

  void setServerState(const QString& endpoint, bool listening, int clients);
  void setClientState(const QString& endpoint, bool configured, bool connected,
                      const QString& stateText, qint64 rttMs, quint64 dropped);

  /** @brief 网关 pong 的 content：能力、发现、统计与 ROS 话题清单。 */
  void setGatewayPong(const QJsonObject& content);
  /** @brief 断线时清空网关侧信息（保留帧历史）。 */
  void resetGateway();

  void setSubscriptionInfo(const QString& path, bool listMode, int ruleCount, bool sent);

  /** @brief 立即重建视图（定时器与测试共用）。 */
  void refreshViews();

signals:
  void listenSettingsRequested();
  void connectVehicleRequested();

protected:
  void showEvent(QShowEvent* event) override;

private slots:
  void applyFilter();
  void handlePauseToggled(bool paused);
  void handleClear();
  void handleTopicSelectionChanged();
  void handleGatewayTopicActivated(int row, int column);
  void handleEventSelectionChanged();

private:
  struct GatewayTopic
  {
    QString topic;
    int tid{0};
    int rateHz{0};
    bool dynamic{false};
  };

  void buildUi();
  QWidget* buildTopBar();
  QWidget* buildFilterBar();
  QWidget* buildRosPanel();
  QWidget* buildIntegrationPanel();
  QTabWidget* buildRosDetailTabs();
  QTabWidget* buildIntegrationDetailTabs();

  void rebuildFilterChoices();
  void rebuildTopicTable();
  void rebuildGatewayTopicTable();
  void rebuildEventTable();
  void updateRosDetail();
  void updateIntegrationDetail();
  void updateStatusLabels();
  void updateCounters();
  void scheduleRefresh();

  debug::FrameFilter currentFilter() const;
  int selectedTopicFrameIndex() const;
  QString frameSourceText(const debug::DebugFrame& frame) const;
  QString formatFrameDump(const debug::DebugFrame& frame) const;

  debug::DebugFrameStore store_;

  QTimer* refreshTimer_{nullptr};
  // 协议调试台默认暂停：打开页面不刷新缓冲帧，点「继续」后才开始刷新。
  bool paused_{true};
  bool updatingUi_{false};
  qint64 unseenFrames_{0};

  qint64 lastFrameMs_{0};
  int lastFrameBytes_{0};
  QString lastFramePeer_;

  QString selectedTopic_;
  int selectedEventIndex_{-1};

  QString filterTopicSignature_;
  QString filterOperationSignature_;

  // 网关 pong 信息
  QString gatewayCapabilities_;
  QString gatewayDiscovery_;
  QString gatewayStats_;
  QString gatewayFsRoot_;
  qint64 lastPongMs_{-1};
  QVector<GatewayTopic> gatewayTopics_;

  // topics.json 订阅
  QString subscriptionPath_;
  bool subscriptionListMode_{false};
  int subscriptionRuleCount_{0};
  bool subscriptionSent_{false};

  // 服务端/客户端状态
  QString serverEndpoint_;
  bool serverListening_{false};
  int serverClients_{0};
  QString clientEndpoint_;
  bool clientConfigured_{false};
  bool clientConnected_{false};
  QString clientStateText_;
  qint64 clientRttMs_{-1};
  quint64 clientDropped_{0};

  QLabel* serverLabel_{nullptr};
  QLabel* clientLabel_{nullptr};
  QLabel* capabilitiesLabel_{nullptr};
  QLabel* discoveryLabel_{nullptr};
  QLabel* gatewayStatsLabel_{nullptr};
  QLabel* lastPongLabel_{nullptr};
  QLabel* subscriptionLabel_{nullptr};
  QLabel* lastFrameLabel_{nullptr};
  QLabel* bufferLabel_{nullptr};
  QLabel* countersLabel_{nullptr};
  QLabel* pausedLabel_{nullptr};

  QComboBox* topicCombo_{nullptr};
  QComboBox* operationCombo_{nullptr};
  QComboBox* modeCombo_{nullptr};
  QLineEdit* keywordEdit_{nullptr};
  QCheckBox* problemsCheck_{nullptr};
  QCheckBox* autoScrollCheck_{nullptr};
  QPushButton* pauseButton_{nullptr};
  QPushButton* clearButton_{nullptr};

  QTableWidget* topicTable_{nullptr};
  QTableWidget* gatewayTopicTable_{nullptr};
  QTableWidget* eventTable_{nullptr};

  QTabWidget* rosDetailTabs_{nullptr};
  QPlainTextEdit* contentView_{nullptr};
  QPlainTextEdit* bodyView_{nullptr};
  QPlainTextEdit* rawView_{nullptr};

  QTabWidget* integrationDetailTabs_{nullptr};
  QPlainTextEdit* integrationDetailView_{nullptr};
  QPlainTextEdit* integrationRawView_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_TOOL1_DEBUG_PAGE_H
