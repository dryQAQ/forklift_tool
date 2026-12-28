#!/usr/bin/env python3
"""Apply the perception workspace prefix fix to the vehicle gateway CMakeLists."""
import base64
import hashlib
import os
import sys
import time

from vehicle_fs import Gateway

REMOTE = "external_ws/src/windows_bus_gateway/CMakeLists.txt"
LOCAL = os.path.join(os.path.dirname(__file__), "vehicle-gateway", "CMakeLists.txt")

with open(LOCAL, "rb") as fp:
    data = fp.read()
sha = hashlib.sha256(data).hexdigest()

g = Gateway()
try:
    st = g.request({"action": "stat", "path": REMOTE})
    if not st.get("ok"):
        raise SystemExit("stat failed: %s" % st)
    current = st.get("sha256", "")
    print("remote before:", st.get("size"), current[:16] if current else "<no sha>", "local", len(data), sha[:16])
    if current == sha:
        print("remote already up to date")
        raise SystemExit(0)
    env = {"action": "write", "path": REMOTE, "offset": 0, "total": len(data),
           "data": base64.b64encode(data).decode("ascii"), "sha256": sha,
           "expect_sha256": current}
    r = g.request(env, timeout=20)
    print("write response:", {k: v for k, v in r.items() if k not in ("data",)})
    if not r.get("ok"):
        raise SystemExit("write failed")
    st2 = g.request({"action": "stat", "path": REMOTE})
    print("remote after:", st2.get("size"), st2.get("sha256", "")[:16])
    if st2.get("sha256") != sha:
        raise SystemExit("hash mismatch after write")
finally:
    g.close()
