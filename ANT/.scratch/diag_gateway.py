#!/usr/bin/env python3
"""Read-only diagnostics for the vehicle gateway build (run under WSL)."""
import sys
import time

from vehicle_fs import Gateway

g = Gateway()
try:
    for pkg in ("autoware_msgs", "forklift_perception_business", "forklift_3d_protection",
                "op_trajectory_evaluator_v2"):
        base = "perception_console_noetic/devel/share/%s" % pkg
        print("===", base)
        try:
            for e in g.list(base)[:30]:
                print(" ", "D" if e.get("dir") else "F", e.get("name"), e.get("size"))
            for e in g.list(base + "/cmake")[:30]:
                print("  cmake:", "D" if e.get("dir") else "F", e.get("name"), e.get("size"))
        except Exception as exc:
            print("  error:", exc)
    for path in ("external_ws/src/windows_bus_gateway/build/CMakeFiles/CMakeOutput.log",):
        try:
            print("exists?", path, g.request({"action": "stat", "path": path}))
        except Exception as exc:
            print(exc)
finally:
    g.close()
