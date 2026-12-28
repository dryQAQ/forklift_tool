/**
 * @file teleop_solver.h
 * @brief WASD/1-4/0 -> KeyboardControl 目标（线速度、转向角、货叉/门架命令）。
 */
#ifndef ANT_UI_TELEOP_TELEOP_SOLVER_H
#define ANT_UI_TELEOP_TELEOP_SOLVER_H

#include "ant_ui/teleop/teleop_types.h"

namespace ant_ui
{
namespace teleop
{

class TeleopSolver
{
public:
  /**
   * @brief 按键状态映射为车体坐标系目标速度。
   *
   * - `vx = (W?1:0) - (S?1:0)`，乘 `maxVx`；
   * - `steeringAngleRad = (A?1:0) - (D?1:0)`，乘 90° 后换算 rad；
   * - 1/2 -> lift RAISE/LOWER/HOLD；3/4 -> tilt BACKWARD/FORWARD/STOP；
   * - 0 -> tilt ZERO，优先级高于 3/4；
   * - 反向键同时按下自然相消；不做横移/归一化。
   */
  static TeleopCommand solve(const KeyState& keys, const TeleopLimits& limits);
};

}  // namespace teleop
}  // namespace ant_ui

#endif  // ANT_UI_TELEOP_TELEOP_SOLVER_H
