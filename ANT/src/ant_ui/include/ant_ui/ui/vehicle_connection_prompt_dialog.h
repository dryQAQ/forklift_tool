/**
 * @file vehicle_connection_prompt_dialog.h
 * @brief 「未连接车体」提示窗：填 IP/端口连接车体，或确认本次离线使用。
 *
 * 只负责收集用户选择并发信号，不自己建立连接、也不决定关闭时机：
 *   - 「连接车体」→ connectRequested(host, port)，弹窗保持打开，由调用方在
 *     连接成功时销毁弹窗、失败时用 setStatusText() 说明原因；
 *   - 「我已知晓，开启离线连接」→ offlineModeRequested() 后 accept()；
 *   - 「关闭弹窗」/Esc/标题栏关闭 → reject()，本轮提示跳过。
 *
 * 按间隔重复弹出由 VehicleConnectionPrompt 调度，本类不带任何定时器。
 */
#ifndef ANT_UI_UI_VEHICLE_CONNECTION_PROMPT_DIALOG_H
#define ANT_UI_UI_VEHICLE_CONNECTION_PROMPT_DIALOG_H

#include <QString>

#include "ant_ui/ui/ant_dialog.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

namespace ant_ui
{
namespace ui
{

class VehicleConnectionPromptDialog final : public AntDialog
{
  Q_OBJECT

public:
  /** @brief 构造标题/正文/表单/三个按钮；初始 host 为空（「连接车体」禁用）。 */
  explicit VehicleConnectionPromptDialog(QWidget* parent = nullptr);
  ~VehicleConnectionPromptDialog() override;

  /** @brief 预填目标地址；host 传空 = 清空输入（「连接车体」随之禁用）。 */
  void setEndpoint(const QString& host, int port);
  /** @brief 当前 IP/主机（已去掉首尾空白）。 */
  QString host() const;
  /** @brief 当前端口（1024~65535，默认 9100）。 */
  int port() const;
  /** @brief 状态行文字；空字符串 = 隐藏状态行（连接中/失败原因都用它显示）。 */
  void setStatusText(const QString& text);
  /** @brief true = 正在连接：禁用「连接车体」并把状态行显示为「正在连接车体…」。 */
  void setBusy(bool busy);

signals:
  /** @brief 用户在 host 行按回车或点「连接车体」；弹窗不自行关闭。 */
  void connectRequested(const QString& host, int port);
  /** @brief 用户选择「我已知晓，开启离线连接」；弹窗随后 accept()。 */
  void offlineModeRequested();

private:
  void buildUi();
  void updateConnectEnabled();
  void refreshStatusText();
  void requestConnect();

  QLabel* messageLabel_{nullptr};
  QLineEdit* hostEdit_{nullptr};
  QSpinBox* portSpin_{nullptr};
  QLabel* statusLabel_{nullptr};
  QPushButton* connectButton_{nullptr};
  QPushButton* offlineButton_{nullptr};
  QPushButton* closeButton_{nullptr};

  /** 调用方给的状态行原文；busy 期间显示「正在连接车体…」，结束后恢复。 */
  QString statusText_;
  bool busy_{false};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_VEHICLE_CONNECTION_PROMPT_DIALOG_H
