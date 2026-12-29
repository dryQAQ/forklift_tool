#include "windows_bus_gateway/keyboard_control_message.h"

#include <cstring>

namespace busgw {
namespace {

void appendU32(std::vector<std::uint8_t>* out, std::uint32_t value) {
  out->push_back(static_cast<std::uint8_t>(value & 0xFFu));
  out->push_back(static_cast<std::uint8_t>((value >> 8) & 0xFFu));
  out->push_back(static_cast<std::uint8_t>((value >> 16) & 0xFFu));
  out->push_back(static_cast<std::uint8_t>((value >> 24) & 0xFFu));
}

void appendDouble(std::vector<std::uint8_t>* out, double value) {
  std::uint64_t bits = 0;
  static_assert(sizeof(bits) == sizeof(value), "double must be 64-bit");
  std::memcpy(&bits, &value, sizeof(bits));
  for (int shift = 0; shift < 64; shift += 8) {
    out->push_back(static_cast<std::uint8_t>((bits >> shift) & 0xFFu));
  }
}

}  // namespace

const char* keyboardControlMessageDefinition() {
  static const char kDefinition[] = R"WBGW_MSG(# Keyboard vehicle control command.
std_msgs/Header header

# Drive and steering command.
# linear.x: vehicle speed in km/h; angular.z: steering angle in rad.
# Other Twist components are unused.
geometry_msgs/Twist twist

# Keyboard control mode.
uint8 MODE_DISABLE=0
uint8 MODE_ENABLE=1
uint8 mode

# Fork lift direction: LOWER=0, RAISE=1, HOLD=2.
uint8 LOWER=0
uint8 RAISE=1
uint8 HOLD=2
uint8 lift

# Mast tilt command: TILT_FORWARD=0, TILT_BACKWARD=1,
# TILT_ZERO=2 returns the mast to its zero/reference angle, TILT_STOP=3 stops
# motion and holds the current angle. Publish direction commands while the key
# is held, then publish TILT_STOP when released.
uint8 TILT_FORWARD=0
uint8 TILT_BACKWARD=1
uint8 TILT_ZERO=2
uint8 TILT_STOP=3
uint8 tilt

# Requested pump speed, valid range 0..100 percent.
uint8 lift_speed_percent
uint8 tilt_speed_percent
# The VCU shares one pump speed across both axes. If lift and tilt run
# simultaneously, the larger of the two requested speeds is used.

================================================================================
MSG: std_msgs/Header
# Standard metadata for higher-level stamped data types.
# This is generally used to communicate timestamped data 
# in a particular coordinate frame.
# 
# sequence ID: consecutively increasing ID 
uint32 seq
#Two-integer timestamp that is expressed as:
# * stamp.sec: seconds (stamp_secs) since epoch (in Python the variable is called 'secs')
# * stamp.nsec: nanoseconds since stamp_secs (in Python the variable is called 'nsecs')
# time-handling sugar is provided by the client library
time stamp
#Frame this data is associated with
string frame_id

================================================================================
MSG: geometry_msgs/Twist
# This expresses velocity in free space broken into its linear and angular parts.
Vector3 linear
Vector3 angular

================================================================================
MSG: geometry_msgs/Vector3
# This represents a vector in free space. 
# It is only meant to represent a direction. Therefore, it does not
# make sense to apply a translation to it (e.g., when applying a 
# generic rigid transformation to a Vector3, tf2 will only apply the
# rotation). If you want your data to be translatable too, use the
# geometry_msgs/Point message instead.

float64 x
float64 y
float64 z)WBGW_MSG";
  return kDefinition;
}

std::vector<std::uint8_t> serializeKeyboardControl(const KeyboardControlCommand& command,
                                                   std::uint32_t seq,
                                                   std::uint32_t stampSec,
                                                   std::uint32_t stampNsec) {
  std::vector<std::uint8_t> out;
  out.reserve(16 + command.frameId.size() + 48 + 5);

  appendU32(&out, seq);
  appendU32(&out, stampSec);
  appendU32(&out, stampNsec);
  appendU32(&out, static_cast<std::uint32_t>(command.frameId.size()));
  out.insert(out.end(), command.frameId.begin(), command.frameId.end());

  appendDouble(&out, command.linearX);
  appendDouble(&out, command.linearY);
  appendDouble(&out, command.linearZ);
  appendDouble(&out, command.angularX);
  appendDouble(&out, command.angularY);
  appendDouble(&out, command.angularZ);

  out.push_back(command.mode);
  out.push_back(command.lift);
  out.push_back(command.tilt);
  out.push_back(command.liftSpeedPercent);
  out.push_back(command.tiltSpeedPercent);
  return out;
}

}  // namespace busgw
