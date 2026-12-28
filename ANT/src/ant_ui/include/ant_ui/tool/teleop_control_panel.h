/**
 * @file teleop_control_panel.h
 * @brief 部署工具右侧「控制」页（速度）
 *
 * 只在控制车辆状态下出现在「属性 / 站点 / 路线」页签旁：进入控制时由 JsonEditorPage
 * 添加并自动选中，退出控制后移除。页面提供移动速度、km/h 与 m/s 单位切换、起升/倾斜
 * 泵速、可填具体角度值的「门架角度」输入（当前默认隐藏，保留控件与读取逻辑），
 * 以及当前行进方向/转向/属具状态显示；
 * 编辑态「保存设置」把当前值交给宿主，由宿主内部重启一次控制后恢复发送，界面不退出控制。
 * 移动速度上限与默认泵速来自 ant_ui.json 的 teleop 段。
 *
 * 门架角度只在回零/固定角度状态切换时读取（0/5 键按下与松开），平时编辑不生效；
 * 当前 KeyboardControl 没有角度字段，该值只缓存在界面层，不随点动帧发送。
 * 速度/泵速输入框默认锁定：点击「编辑」后控制器暂停发送（先补一帧 mode=0，
 * 等同失去控制）并解锁；点「保存设置」内部重启一次控制（mode=0 → mode=1）后
 * 重新锁定，界面保持「控制中」。
 * 其余按钮保持 Qt::NoFocus，不抢画布键盘。
 */
#ifndef ANT_UI_TOOL_TELEOP_CONTROL_PANEL_H
#define ANT_UI_TOOL_TELEOP_CONTROL_PANEL_H

#include <QString>
#include <QWidget>

#include "ant_ui/teleop/teleop_types.h"

class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;

namespace ant_ui
{
namespace tool
{

class TeleopControlPanel final : public QWidget
{
  Q_OBJECT

public:
  /** @brief 线速度单位：界面可切换，内部始终用 m/s。 */
  enum class LinearUnit
  {
    KilometersPerHour,
    MetersPerSecond,
  };

  explicit TeleopControlPanel(QWidget* parent = nullptr);

  /** @brief 配置允许的最大线速度（m/s），由 ant_ui.json 的 teleop 段决定。 */
  double maxLinearMps() const { return maxLinearMps_; }
  /**
   * @brief 运行期内部硬上限（m/s），来自 teleop.hard_max_linear_speed_kmh。
   *
   * 默认 6.5 km/h，配置只能在 0.1–6.5 内调低；控制页可选速度不会超过该值。
   */
  double hardMaxLinearMps() const { return hardMaxMps_; }
  /** @brief 当前选择的移动速度（m/s；W/S 固定按该值发送）。 */
  double linearSpeedMps() const { return linearMps_; }
  /** @brief A/D 转向角的绝对值（度），固定 90°；界面不再显示该行。 */
  double steeringAngleDegrees() const;
  /** @brief 当前起升泵速百分比（0–100）。 */
  int liftSpeedPercent() const { return liftSpeedPercent_; }
  /** @brief 当前倾斜泵速百分比（0–100）。 */
  int tiltSpeedPercent() const { return tiltSpeedPercent_; }
  /** @brief 当前线速度显示单位。 */
  LinearUnit linearUnit() const { return unit_; }

  /** @brief 门架角度输入框当前值（度）；当前行默认隐藏，但控件仍保留。 */
  double tiltAngleDegrees() const;
  /** @brief 最近一次在回零/固定角度状态切换时读取到的门架角度（度）。 */
  double lastReadTiltAngleDegrees() const { return lastReadTiltAngleDegrees_; }

  /** @brief 显示/隐藏「门架角度」整行（label + 输入框）；默认隐藏，不删除控件。 */
  void setTiltAngleRowVisible(bool visible);

  /** @brief 控制态变化：更新状态行，退出时把运行数据归零。 */
  void setControlActive(bool active);

  /** @brief 重新应用界面配色（display.style=1 时跟随右侧页背景色，保存设置后立即生效）。 */
  void refreshTheme();

  /**
   * @brief 进入/退出「设置编辑」态。
   *
   * 编辑态下输入框与单位按钮解锁、「编辑」禁用、「保存设置」可用，状态行显示
   * 「编辑中（已暂停发送）」；控制态本身不变（由宿主持有，编辑期间已暂停发送）。
   * 只在控制态下允许进入；退出控制时由 setControlActive(false) 强制复位。
   */
  void setSettingsEditing(bool editing);
  /** @brief 当前是否处于设置编辑态。 */
  bool settingsEditing() const { return settingsEditing_; }

  /**
   * @brief 宿主回写「保存设置」结果。
   *
   * 只影响本页的状态行，不改变控制态；由 MainWindow 在内部重启成功后调用，
   * 失败时页面通常已随退出控制隐藏，宿主应同时写状态栏。
   */
  void setSaveResult(bool ok, const QString& message = QString());

public slots:
  /** @brief 更新当前发送命令遥测（线速度 m/s、转向角 rad、lift/tilt 枚举）。 */
  void setTelemetry(double linearMps, double steeringAngleRad, int lift, int tilt);

signals:
  /**
   * @brief 用户点击「编辑」；由宿主暂停点动发送后调用 setSettingsEditing(true)。
   *
   * 面板只发意图，不在点击时直接解锁，避免宿主尚未暂停发送时就能改设置。
   */
  void settingsEditRequested();
  /** @brief 用户点击「保存设置」；由 MainWindow 应用设置并内部重启一次控制。 */
  void saveSettingsRequested();
  /** @brief 用户改了移动速度，参数已换算成 m/s。 */
  void linearSpeedChanged(double linearMps);
  /** @brief 起升泵速百分比变化（0–100）。 */
  void liftSpeedPercentChanged(int percent);
  /** @brief 倾斜泵速百分比变化（0–100）。 */
  void tiltSpeedPercentChanged(int percent);
  /**
   * @brief 数值框按 Enter 完成编辑，请求把键盘焦点交还画布。
   *
   * 由 JsonEditorPage 连接：恢复画布焦点后 WASD 等驾驶键重新由 TeleopController 捕获。
   */
  void keyboardFocusRequested();
  /**
   * @brief 在回零/固定角度状态切换时读取了「门架角度」输入框。
   *
   * 当前协议没有角度字段，本信号只供宿主/后续功能取用；0/5 键原有的 tilt 命令不变。
   */
  void tiltAngleRead(double degrees);

private:
  void buildUi();
  /** @brief 按 display.style 追加风格 1 的右侧页背景配色；风格 0 保持原样式表。 */
  void applyThemeStyle();
  /** @brief 按控制/编辑态统一刷新输入框、单位按钮、编辑/保存按钮与状态行。 */
  void refreshControlUi();
  void setLinearUnit(LinearUnit unit);
  /** @brief 按当前单位刷新输入框范围/后缀/值与上限提示，不触发速度信号。 */
  void refreshUnitUi();
  void refreshMaxHint();
  void refreshTelemetryUi();
  void refreshMotionLabel();
  /** @brief 写保存状态行（颜色由调用方按成功/警示/失败选择）。 */
  void setSaveStatus(const QString& text, const QString& color);
  /** @brief 任一速度/泵速设置被修改后提示尚未保存下发。 */
  void markSettingsDirty();
  void onLinearEdited(double displayValue);
  void onLiftSpeedEdited(int percent);
  void onTiltSpeedEdited(int percent);
  double linearDisplayValue(double mps) const;
  QString directionText(double mps) const;
  QString steeringText(double steeringAngleRad) const;
  QString liftStateText(int lift) const;
  QString tiltStateText(int tilt) const;
  /** @brief 读取门架角度输入值并缓存/发信号；只在允许的状态切换时调用。 */
  void readTiltAngle();

  QDoubleSpinBox* linearSpin_{nullptr};
  QSpinBox* liftSpeedSpin_{nullptr};
  QSpinBox* tiltSpeedSpin_{nullptr};
  QPushButton* kmhButton_{nullptr};
  QPushButton* mpsButton_{nullptr};
  /** 「编辑」：解锁设置；位于「保存设置」左侧。 */
  QPushButton* editSettingsButton_{nullptr};
  QPushButton* saveSettingsButton_{nullptr};
  /** 门架角度输入框（默认隐藏）；具体角度值只在回零/固定角度状态切换时读取。 */
  QDoubleSpinBox* tiltAngleSpin_{nullptr};
  /** 门架角度的表单 label（默认隐藏，保留以便以后恢复显示）。 */
  QWidget* tiltAngleLabel_{nullptr};
  QLabel* maxHintLabel_{nullptr};
  QLabel* saveStatusLabel_{nullptr};
  QLabel* directionLabel_{nullptr};
  QLabel* steeringLabel_{nullptr};
  QLabel* currentLiftLabel_{nullptr};
  QLabel* currentTiltLabel_{nullptr};
  QLabel* motionLabel_{nullptr};
  QLabel* stateLabel_{nullptr};
  /** @brief 原始深色样式表；风格 1 的覆盖规则追加在其后，风格 0 原样恢复。 */
  QString baseStyleSheet_;

  double maxLinearMps_{0.5};
  /** 运行期内部硬上限（m/s）：默认 6.5 km/h，配置可调低。 */
  double hardMaxMps_{teleop::kHardMaxVx};
  double linearMps_{0.5};
  int liftSpeedPercent_{50};
  int tiltSpeedPercent_{50};
  double telemetryLinearMps_{0.0};
  double telemetrySteeringAngleRad_{0.0};
  int telemetryLift_{2};
  int telemetryTilt_{3};
  bool controlActive_{false};
  /** 设置编辑态：控制态保持，但控制器已暂停发送，输入框解锁。 */
  bool settingsEditing_{false};
  /** 最近一次回零/固定角度切换时从隐藏输入框读到的角度值（度）。 */
  double lastReadTiltAngleDegrees_{0.0};
  LinearUnit unit_{LinearUnit::KilometersPerHour};
};

}  // namespace tool
}  // namespace ant_ui

#endif  // ANT_UI_TOOL_TELEOP_CONTROL_PANEL_H
