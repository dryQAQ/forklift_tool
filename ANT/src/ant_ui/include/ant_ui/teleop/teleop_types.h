/**
 * @file teleop_types.h
 * @brief WASD/1-4/0/5 点动的基本数据结构与默认参数。
 *
 * 运动学固定为差速车：
 *   W/S -> linear.x（前进/后退，内部 m/s，发送时换算 km/h；固定值，不做斜坡）
 *   A/D -> angular.z 转向角（A=+90°、D=-90°，发送时换算 rad）
 *   1/2 -> lift（RAISE / LOWER，松开 HOLD）
 *   3/4 -> tilt（TILT_BACKWARD / TILT_FORWARD，松开 TILT_STOP）
 *   0/5 -> tilt=TILT_ZERO（门架回零），松开 TILT_STOP（固定当前角度）
 * 不支持横移，linear.y/z 恒 0。
 */
#ifndef ANT_UI_TELEOP_TELEOP_TYPES_H
#define ANT_UI_TELEOP_TELEOP_TYPES_H

#include <QString>

#include <cstdint>

namespace ant_ui
{
namespace teleop
{

/** @brief 单位换算与软/硬限幅常量（界面、控制器共用，避免两处数字不一致）。 */
inline constexpr double kKmhPerMps = 3.6;
inline constexpr double kDegreesToRadians = 0.01745329251994329576923690768489;

/** @brief 默认最大线速度：0.5 m/s = 1.8 km/h。 */
inline constexpr double kDefaultMaxVx = 0.5;

/** @brief 客户端线性硬上限（绝对上限）：6.5 km/h；配置项只能在该值以下调低。 */
inline constexpr double kHardMaxKmh = 6.5;

/**
 * @brief 客户端线性硬上限的 m/s 值（由 kHardMaxKmh 换算）。
 *
 * 运行期实际硬上限可用配置 `hard_max_linear_speed_kmh` 调到更低；本常量是
 * 不可突破的绝对上限，非法/超限的配置一律夹到这里。
 */
inline constexpr double kHardMaxVx = kHardMaxKmh / kKmhPerMps;

/** @brief A/D 的转向角（度）；发送到 KeyboardControl.twist.angular.z 时换算 rad。 */
inline constexpr double kSteeringAngleDegrees = 90.0;

/** @brief KeyboardControl 的 mode / lift / tilt 枚举值（与 warehouse_msgs 同值）。 */
inline constexpr std::uint8_t kModeDisable = 0;
inline constexpr std::uint8_t kModeEnable = 1;

inline constexpr std::uint8_t kLiftLower = 0;
inline constexpr std::uint8_t kLiftRaise = 1;
inline constexpr std::uint8_t kLiftHold = 2;

inline constexpr std::uint8_t kTiltForward = 0;
inline constexpr std::uint8_t kTiltBackward = 1;
inline constexpr std::uint8_t kTiltZero = 2;
inline constexpr std::uint8_t kTiltStop = 3;

/** @brief 货叉/门架泵速默认值（0–100%）。 */
inline constexpr std::uint8_t kDefaultLiftSpeedPercent = 50;
inline constexpr std::uint8_t kDefaultTiltSpeedPercent = 50;

/** @brief 一帧点动目标：线速度、转向角、货叉/门架命令与泵速。 */
struct TeleopCommand
{
  double vx{0.0};              // m/s，前进为正（发送时乘 kKmhPerMps 转 km/h）
  double steeringAngleRad{0.0}; // A=+π/2 / D=-π/2 / 松开 0
  std::uint8_t lift{kLiftHold};  // LOWER=0 / RAISE=1 / HOLD=2
  std::uint8_t tilt{kTiltStop};  // FORWARD=0 / BACKWARD=1 / ZERO=2 / STOP=3
  std::uint8_t liftSpeedPercent{kDefaultLiftSpeedPercent};
  std::uint8_t tiltSpeedPercent{kDefaultTiltSpeedPercent};
};

/** @brief 驾驶键与属具键的按下状态。 */
struct KeyState
{
  bool forward{false};
  bool backward{false};
  bool left{false};
  bool right{false};
  bool liftUp{false};       // 键 1
  bool liftDown{false};     // 键 2
  bool tiltBack{false};     // 键 3
  bool tiltForward{false};  // 键 4
  bool tiltZero{false};     // 键 0 / 5

  bool empty() const
  {
    return !forward && !backward && !left && !right && !liftUp && !liftDown &&
           !tiltBack && !tiltForward && !tiltZero;
  }

  void clear()
  {
    forward = backward = left = right = false;
    liftUp = liftDown = tiltBack = tiltForward = tiltZero = false;
  }
};

/** @brief 客户端软限幅与发送参数。 */
struct TeleopLimits
{
  /** 运行期硬上限（m/s）：来自配置 hard_max_linear_speed_kmh，只能调低，≤ kHardMaxVx。 */
  double hardMaxVx{kHardMaxVx};
  double maxVx{kDefaultMaxVx};  // m/s；W/S 固定发送该值（内部再换算 km/h）
  int rateHz{20};

  std::uint8_t liftSpeedPercent{kDefaultLiftSpeedPercent};
  std::uint8_t tiltSpeedPercent{kDefaultTiltSpeedPercent};

  QString topic{QStringLiteral("/twist_deploy")};
  QString msgType{QStringLiteral("warehouse_msgs/KeyboardControl")};
  QString frameId{QStringLiteral("base_link")};
};

}  // namespace teleop
}  // namespace ant_ui

#endif  // ANT_UI_TELEOP_TELEOP_TYPES_H
