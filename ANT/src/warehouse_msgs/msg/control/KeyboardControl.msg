# Keyboard vehicle control command.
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
