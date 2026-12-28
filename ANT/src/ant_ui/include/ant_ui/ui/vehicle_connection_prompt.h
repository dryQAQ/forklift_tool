/**
 * @file vehicle_connection_prompt.h
 * @brief 「未连接车体」提示窗的调度器：首次延迟 → 按间隔重复 → 离线后静默。
 *
 * 一个窗口只用一个实例（MainWindow 持有）：
 *   - start() 后先等 firstPromptDelayMs（默认 800 ms）再弹，给启动时的自动连接
 *     留出成功时间：连上了就不会看到弹窗；
 *   - 之后按 intervalMs（默认 2 分钟）重复；点「关闭弹窗」只跳过这一轮，下一轮
 *     还会提示，直到连上或用户明确选择离线；
 *   - 离线后彻底静默，只有下一次连接成功、再断开时才恢复循环；用户主动调用
 *     showNow()（未连接时点了导入/保存车体）仍会显示一次，但不恢复循环；
 *   - 宿主窗口隐藏/最小化、或已有别的模态窗时本轮跳过，不叠窗口；
 *   - 弹窗懒创建、用 show() 而不是 exec()，不阻塞调用方的事件循环。
 */
#ifndef ANT_UI_UI_VEHICLE_CONNECTION_PROMPT_H
#define ANT_UI_UI_VEHICLE_CONNECTION_PROMPT_H

#include <QObject>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <functional>

#include "ant_ui/ui/vehicle_connection_prompt_dialog.h"

class QTimer;

namespace ant_ui
{
namespace ui
{

class VehicleConnectionPrompt final : public QObject
{
  Q_OBJECT

public:
  /** @brief 弹窗预填地址的来源：返回 (host, port)；未设置时用 192.168.1.100:9100。 */
  using EndpointProvider = std::function<QPair<QString, int>()>;
  /** @brief 本轮是否允许弹窗（false = 跳过这一轮）；未设置 = 总是允许。 */
  using PromptChecker = std::function<bool()>;

  /**
   * @brief 绑定宿主窗口。
   * @param hostWindow 弹窗的父窗口；它隐藏/最小化时本轮不提示（不接管所有权）。
   * @param parent     控制器自身的 QObject 父对象（可为空）。
   */
  explicit VehicleConnectionPrompt(QWidget* hostWindow, QObject* parent = nullptr);
  ~VehicleConnectionPrompt() override;

  /**
   * @brief 设置重复提示周期（毫秒）。
   *
   * 默认 120000（2 分钟）；下限 50 ms（只防误传 0/负值把界面刷屏——产品希望的
   * 1 s 下限会挡住 150 ms 级的 GUI 测试，故按 50 ms 落地）。生产由 MainWindow
   * 按配置传 >= 60000，不会走到下限。
   */
  void setIntervalMs(int ms);
  /** @brief 当前重复提示周期（毫秒）。 */
  int intervalMs() const;

  /** @brief 设置首次提示延迟（默认 800 ms，给启动自动连接留时间；下限 0）。 */
  void setFirstPromptDelayMs(int ms);

  /** @brief 设置弹窗预填地址来源；不设置 = 192.168.1.100:9100。 */
  void setEndpointProvider(EndpointProvider provider);

  /** @brief 设置「本轮是否允许提示」检查器；不设置 = 总是允许。 */
  void setShouldPrompt(PromptChecker checker);

  /** @brief 开始提示循环：首次延迟后弹一次，之后按周期重复。 */
  void start();

  /** @brief 停止循环并收起弹窗（不清离线标记、不发任何信号）。 */
  void stop();

  /**
   * @brief 同步链路状态。
   *
   * true：清离线标记、停表、销毁弹窗；false：未离线时立即提示并继续循环，
   * 已离线时保持静默（等下一次连接成功后再断开才恢复）。
   */
  void setConnected(bool connected);

  /**
   * @brief 用户主动触发（导入/保存选了车体但未连接）：无视离线标记弹一次。
   */
  void showNow();

  /**
   * @brief 抑制自动断开提示，直到下一次连接成功。
   *
   * 用于 Esc 紧急断开：用户主动断网，不应马上弹「未连接车体」要求重连。
   * 抑制期间停表并收起当前弹窗；setConnected(false) / start() 都不再提示；
   * setConnected(true)（重新连上）清除抑制，之后再断开恢复原提示循环。
   * 用户主动的 showNow()（导入/保存选车体）仍允许显示一次。
   */
  void suppressUntilReconnect();

  /** @brief 当前是否处于「抑制至下次重连」状态。 */
  bool promptsSuppressed() const { return suppressUntilReconnect_; }

  /** @brief 用户是否已选「离线连接」（连接成功后由 setConnected(true) 清除）。 */
  bool offlineMode() const;
  /** @brief 提示弹窗当前是否可见。 */
  bool isPromptVisible() const;

signals:
  /** @brief 用户在弹窗里请求连接车体（host 已去空白）。 */
  void connectRequested(const QString& host, int port);

private:
  bool canPrompt() const;
  void showPrompt();
  void armTimer(int ms);
  void stopTimer();
  void onTimerTimeout();
  void onDialogConnectRequested(const QString& host, int port);
  void onDialogOfflineRequested();
  void onDialogFinished();
  void destroyDialog();
  QPair<QString, int> endpoint() const;

  QPointer<QWidget> hostWindow_;
  QPointer<VehicleConnectionPromptDialog> dialog_;
  QTimer* timer_{nullptr};

  EndpointProvider endpointProvider_;
  PromptChecker shouldPrompt_;

  int intervalMs_{120000};
  int firstPromptDelayMs_{800};

  bool offlineMode_{false};
  /** 定时循环是否在跑：stop()/setConnected(true)/离线后为 false。 */
  bool started_{false};
  /**
   * 是否已被 stop() 明确叫停（关窗流程）。
   *
   * MainWindow 先 stop() 再拆链路，拆链路时的断线回调还会调 setConnected(false)；
   * 有这个标记就不会在退出过程中再弹一次提示。start() 会清掉它。
   */
  bool stopped_{false};
  /** Esc 紧急断开后抑制自动断开提示，直到下一次连接成功。 */
  bool suppressUntilReconnect_{false};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_VEHICLE_CONNECTION_PROMPT_H
