#include "ant_ui/teleop/teleop_solver.h"

namespace ant_ui
{
namespace teleop
{

TeleopCommand TeleopSolver::solve(const KeyState& keys, const TeleopLimits& limits)
{
  TeleopCommand command;
  const int forward = (keys.forward ? 1 : 0) - (keys.backward ? 1 : 0);
  const int turn = (keys.left ? 1 : 0) - (keys.right ? 1 : 0);
  command.vx = static_cast<double>(forward) * limits.maxVx;
  command.steeringAngleRad =
      static_cast<double>(turn) * kSteeringAngleDegrees * kDegreesToRadians;

  if (keys.liftUp == keys.liftDown)
  {
    command.lift = kLiftHold;
  }
  else
  {
    command.lift = keys.liftUp ? kLiftRaise : kLiftLower;
  }

  if (keys.tiltZero)
  {
    command.tilt = kTiltZero;
  }
  else if (keys.tiltBack == keys.tiltForward)
  {
    command.tilt = kTiltStop;
  }
  else
  {
    command.tilt = keys.tiltBack ? kTiltBackward : kTiltForward;
  }

  command.liftSpeedPercent = limits.liftSpeedPercent;
  command.tiltSpeedPercent = limits.tiltSpeedPercent;
  return command;
}

}  // namespace teleop
}  // namespace ant_ui
