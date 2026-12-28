#!/usr/bin/env python3
"""Offline check that CMakeLists' AUTO discovery picks up sibling perception workspace."""
import os
import pathlib
import shutil
import subprocess
import sys

root = pathlib.Path("/tmp/wbgw_cmake_prefix_sim")
if root.exists():
    shutil.rmtree(root)
src = root / "work/external_ws/src/windows_bus_gateway"
src.mkdir(parents=True)
full = pathlib.Path(__file__).with_name("vehicle-gateway") / "CMakeLists.txt"
text = full.read_text(encoding="utf-8")
marker = "# ------------------------------------------------------------ ROS 依赖 --"
head = text.split(marker, 1)[0]
(src / "CMakeLists.txt").write_text(head + "\nreturn()\n", encoding="utf-8")

include_dir = root / "work/perception_console_noetic/devel/include"
headers = [
    "autoware_msgs/VehicleStatus.h",
    "forklift_perception_business/DeletePerceptionProfile.h",
    "forklift_perception_business/ListPerceptionProfiles.h",
    "forklift_perception_business/ForkliftPerceptionFilterConfigSnapshot.h",
    "forklift_3d_protection/SafetyFeedback.h",
    "forklift_3d_protection/SafetyStatus.h",
    "op_trajectory_evaluator_v2/TrajectoryAvoidanceStatus.h",
]
for h in headers:
    p = include_dir / h
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text("// stub\n")

for pkg in ("autoware_msgs", "forklift_perception_business", "forklift_3d_protection",
            "op_trajectory_evaluator_v2"):
    cmake = root / ("work/perception_console_noetic/devel/share/%s/cmake" % pkg)
    cmake.mkdir(parents=True, exist_ok=True)
    (cmake / ("%sConfig.cmake" % pkg)).write_text(
        'set(%s_FOUND TRUE)\nset(%s_INCLUDE_DIRS "%s")\n'
        % (pkg, pkg, include_dir.as_posix()),
        encoding="utf-8")

build = root / "build"
build.mkdir()
env = dict(os.environ)
env["HOME"] = str(root / "nohome")
proc = subprocess.run(["cmake", "-S", str(src), "-B", str(build)],
                      capture_output=True, text=True, env=env)
print("exit", proc.returncode)
print(proc.stdout[-4000:])
print(proc.stderr[-2000:], file=sys.stderr)
if proc.returncode == 0 and "感知桥接: 已启用" not in proc.stdout:
    raise SystemExit("AUTO did not enable perception bridge")
