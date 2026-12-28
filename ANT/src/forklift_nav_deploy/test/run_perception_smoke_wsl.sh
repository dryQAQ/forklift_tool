#!/usr/bin/env bash
# Rebuild and run the perception bridge ROS integration smoke in WSL/Ubuntu.
#
# Prerequisites (Ubuntu 20.04, installed as root in the WSL instance):
#   ros-noetic-ros-base ros-noetic-message-generation ros-noetic-message-runtime
#   ros-noetic-rostest ros-noetic-jsk-recognition-msgs qtbase5-dev
# The source project's catkin devel/include and devel/lib/python3/dist-packages
# must already contain generated messages for forklift_perception_business,
# autoware_msgs, forklift_3d_protection and op_trajectory_evaluator_v2.
set -eo pipefail
source /opt/ros/noetic/setup.bash
set -u

ROOT="${ANT_REPO_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)}"
GW="$ROOT/src/forklift_nav_deploy"
CONSOLE="$ROOT/src/perception_console_noetic/perception_console_noetic"
WORK="${PERCEPTION_SMOKE_WORK:-$HOME/ant_perception_smoke}"
rm -rf "$WORK"
mkdir -p "$WORK/include/forklift_nav_deploy/bus" "$WORK/src" "$WORK/test" \
  "$WORK/generated" "$WORK/generated_py"

cp "$GW/include/forklift_nav_deploy/bus/perception_bridge.h" \
   "$GW/include/forklift_nav_deploy/bus/ros_perception_backend.h" \
   "$WORK/include/forklift_nav_deploy/bus/"
cp "$GW/src/bus/perception_bridge.cpp" "$GW/src/bus/ros_perception_backend.cpp" "$WORK/src/"
cp "$GW/test/perception_backend_ros_smoke.cpp" "$GW/test/perception_fake_business.py" "$WORK/test/"
cp -r "$CONSOLE/devel/include/." "$WORK/generated/"
cp -r "$CONSOLE/devel/lib/python3/dist-packages/." "$WORK/generated_py/"

cd "$WORK"
g++ -std=c++17 -fPIC -Wall -Wextra \
  test/perception_backend_ros_smoke.cpp src/perception_bridge.cpp src/ros_perception_backend.cpp \
  -Iinclude -Igenerated -I/opt/ros/noetic/include \
  $(pkg-config --cflags Qt5Core) \
  $(pkg-config --libs Qt5Core roscpp) -o backend_smoke

cleanup() {
  [ -n "${FAKE_PID:-}" ] && kill "$FAKE_PID" 2>/dev/null || true
  [ -n "${ROSCORE_PID:-}" ] && kill "$ROSCORE_PID" 2>/dev/null || true
}
trap cleanup EXIT

roscore >roscore.log 2>&1 &
ROSCORE_PID=$!
for _ in $(seq 1 40); do
  rosnode list >/dev/null 2>&1 && break
  sleep 0.25
done

./backend_smoke

PYTHONPATH="$WORK/generated_py:/opt/ros/noetic/lib/python3/dist-packages" \
  python3 -u test/perception_fake_business.py >fake_business.log 2>&1 &
FAKE_PID=$!
for _ in $(seq 1 60); do
  grep -q PERCEPTION_FAKE_READY fake_business.log 2>/dev/null && break
  sleep 0.25
done
if ! kill -0 "$FAKE_PID" 2>/dev/null; then
  cat fake_business.log
  exit 1
fi
sleep 1
ANT_ROS_FAKE_SERVICES=1 ./backend_smoke
