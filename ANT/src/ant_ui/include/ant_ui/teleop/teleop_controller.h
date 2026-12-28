/**
 * @file teleop_controller.h
 * @brief WASD/1-4/0-5 点动控制器：20 Hz 固定速度发送、键盘捕获、启停联锁。
 *
 * 控制器不碰界面：由 MainWindow 启停并把车体状态/链路状态喂进来。
 * 只有手动退出或链路/发送不可用才停止；失焦、切页、输入框获得焦点、系统卡顿
 * 只清空按键并补发零速帧，控制态保持不变。右侧「控制」页进入设置编辑时调用
 * suspendForSettingsEdit()：暂停发送并补一帧 mode=0，但控制态保持，保存时由
 * restart() 走 mode=0 → mode=1 恢复。
 */
#ifndef ANT_UI_TELEOP_TELEOP_CONTROLLER_H
#define ANT_UI_TELEOP_TELEOP_CONTROLLER_H

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

#include "ant_ui/teleop/teleop_types.h"

class QEvent;
class QWidget;

namespace ant_ui
{
namespace teleop
{

class TeleopController final : public QObject
{
  Q_OBJECT

public:
  /** @brief 发送注入：返回 false 时 error 为失败原因；由 MainWindow 接到 VehicleClient。 */
  using FrameSink = std::function<bool(const QByteArray& body, QString* error)>;

  explicit TeleopController(QObject* parent = nullptr);
  ~TeleopController() override;

  /** @brief 主窗口：用于判断应用/窗口是否仍在前台。 */
  void setOwnerWindow(QWidget* window);
  void setFrameSink(FrameSink sink);

  bool active() const { return active_; }

  /**
   * @brief 设置运行期内部硬上限（m/s），来源为配置 hard_max_linear_speed_kmh。
   *
   * 只允许把硬上限调低：超过编译期绝对上限 kHardMaxVx、非正数/NaN/Inf 会回退
   * 到 kHardMaxVx。已设置的 maxVx 超过新硬上限时会同步夹回。
   */
  void setHardMaxLinearSpeed(double hardMaxVxMps);
  /** @brief 当前运行期内部硬上限（m/s）。 */
  double hardMaxVxMps() const { return limits_.hardMaxVx; }

  /**
   * @brief 设置控制页选择的最大线速度（m/s）。
   *
   * W/S 固定发送 ±该值（内部 m/s，发送时换算 km/h），不再做线速度斜坡；
   * A/D 发送固定 ±90° 转向角，不经过线速度上限。非法值回退默认，超出
   * 运行期硬上限（默认 6.5 km/h，可由配置调低）会被夹取。
   */
  void setMaxLinearSpeed(double maxVxMps);
  /** @brief 当前生效的线速度（m/s）。 */
  double maxVxMps() const { return limits_.maxVx; }
  /** @brief 设起升泵速百分比（0–100）。 */
  void setLiftSpeedPercent(int percent);
  /** @brief 设倾斜泵速百分比（0–100）。 */
  void setTiltSpeedPercent(int percent);

  /**
   * @brief 暂时清空驾驶键并立即补一帧 mode=1 安全零帧，控制态不变。
   *
   * 用于失焦、窗口切换、控制页隐藏、输入框获得焦点、系统卡顿等暂时无法
   * 接收键盘的场合；下一次 tick 起继续以 20 Hz 发送零帧保活。
   */
  void releaseDriveKeys();

  /**
   * @brief 允许/禁止捕获驾驶键（W/A/S/D/0-5）。
   *
   * 控制页隐藏时由 MainWindow 置 false：不响应驾驶键、清空已按下的键，
   * 但控制态与 20 Hz 零帧保活不变；页面重新显示后置 true 即恢复。
   */
  void setDriveKeysEnabled(bool enabled);

  /**
   * @brief 「控制」页进入设置编辑：暂停发送，保持控制态。
   *
   * 停 20 Hz 定时器、清空按键，并立即补一帧 mode=0 零速（等同失去控制）；
   * 此后编辑期间不再发送任何帧，`active()` 仍为 true，不广播 stopped()。
   * 应用级事件过滤器继续保留，但只用于捕获 Esc 紧急断开，驾驶键全部放行；
   * 保存设置时由 restart() 恢复发送（内部 mode=0 → mode=1，使用新设置）。
   */
  void suspendForSettingsEdit();
  /** @brief 是否正处于「设置编辑」暂停发送态。 */
  bool settingsEditSuspended() const { return settingsEditSuspended_; }

  /**
   * @brief 进入控制态。
   *
   * 前置：已连接（或注入了 FrameSink）。窗口是否在前台、焦点在哪只影响
   * 驾驶键是否可捕获/是否清键补零，不阻止进入控制态。
   * 成功后立即发一帧 mode=1 零速并启动 20 Hz 定时器。
   * 已处于控制态时直接返回 true；若正处于设置编辑暂停态，则等价于 restart()
   * 恢复发送，避免返回成功却仍暂停。
   */
  bool start(QString* error = nullptr);

  /** @brief 退出控制态：清按键、立即补一帧零（mode=0）、停定时器、移除事件过滤。 */
  void stop(const QString& reason);

  /**
   * @brief 保存设置后的内部重启：失去控制（mode=0 零帧）再控制车辆（mode=1 零帧）。
   *
   * 与 stop()+start() 的区别是不发出 started/stopped，宿主不需要回写控制态，
   * 界面上看起来一直处于「控制中」。用于「保存设置」后让车体重新读取速度/泵速；
   * 也可从 suspendForSettingsEdit() 的暂停态恢复发送。
   *
   * 前置：必须已处于控制态；未控制、未连接或没有发送通道时返回 false 并写 error。
   * 重启期间会清空按键表（避免把旧指令带进新会话），20 Hz 定时器与事件过滤器
   * 保持可用；失败时控制器回到非控制态，由宿主按正常停止路径更新界面。
   */
  bool restart(QString* error = nullptr);

  void setLinkConnected(bool connected);

signals:
  void started();
  void stopped(const QString& reason);
  /**
   * @brief 当前发送命令的遥测，供右侧控制页显示。
   *
   * 进入/退出控制时补发 (0, 0, HOLD, STOP)；正常会话内每个 tick 一次。
   * `linearMps` 是内部 m/s（发送时会换算 km/h），`steeringAngleRad` 是
   * A/D 的转向角，`lift`/`tilt` 是 KeyboardControl 枚举值。
   */
  void commandUpdated(double linearMps, double steeringAngleRad, std::uint8_t lift,
                      std::uint8_t tilt);
  /**
   * @brief 控制器自己判定需要停止；由 MainWindow 执行 stop。
   *
   * reason = "link-lost" / "send-failed" 等；控制中按 Esc 时为 "emergency"。
   * 收到 "emergency" 时调用方应立即走「停点动 → 补零速帧 → 断开连接」的
   * 紧急路径，不等待下一次 tick；设置编辑暂停态下也会发出。
   */
  void stopRequested(const QString& reason);
  /** @brief 给状态栏的提示（安全零帧发送失败等）。 */
  void statusMessage(const QString& text);

protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
  void onTick();

private:
  bool sendBody(const QByteArray& body, QString* error);
  /** @brief 发一帧零速帧；失败时返回 false 并写 error（同时保留状态栏提示）。 */
  bool sendZeroNow(std::uint8_t mode, QString* error = nullptr);
  /** @brief 清空按键表（含 0/5 两个回零键的按下状态）。 */
  void clearKeys();
  bool keyCaptureBlocked() const;
  static bool isDriveKey(int key);
  static bool isTextInput(const QWidget* widget);
  /** @brief 安装/移除应用级事件过滤器（幂等，避免重复安装）。 */
  void installApplicationFilter();
  void removeApplicationFilter();
  void setKeyState(int key, bool pressed);
  void requestStop(const QString& reason);

  QWidget* ownerWindow_{nullptr};
  FrameSink frameSink_;

  QTimer timer_;
  QElapsedTimer elapsed_;
  KeyState keys_;
  TeleopLimits limits_;

  bool active_{false};
  bool linkConnected_{true};
  bool driveKeysEnabled_{true};
  /** 「控制」页设置编辑中：控制态保持，但已暂停发送（定时器停、事件过滤只留 Esc）。 */
  bool settingsEditSuspended_{false};
  /** 应用级事件过滤器是否已安装（install/remove 幂等）。 */
  bool appFilterInstalled_{false};
  bool tiltZeroKey0_{false};
  bool tiltZeroKey5_{false};
};

}  // namespace teleop
}  // namespace ant_ui

#endif  // ANT_UI_TELEOP_TELEOP_CONTROLLER_H
