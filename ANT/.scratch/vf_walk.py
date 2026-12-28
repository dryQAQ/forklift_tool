#!/usr/bin/env python3
"""Walk a directory on the vehicle through its gateway file service."""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from vehicle_fs import Gateway

ROOT = sys.argv[1] if len(sys.argv) > 1 else ""
if ROOT == "-":
    ROOT = ""
MATCH = sys.argv[2].lower() if len(sys.argv) > 2 else ""
MAXDEPTH = int(sys.argv[3]) if len(sys.argv) > 3 else 6

g = Gateway()


def walk(path, depth):
    if depth > MAXDEPTH:
        return
    try:
        entries = g.list(path)
    except Exception as exc:
        print("ERR", path, exc)
        return
    for entry in entries:
        name = entry.get("name", "")
        full = (path.rstrip("/") + "/" + name) if path else name
        if entry.get("dir"):
            if MATCH and MATCH in name.lower():
                print("D", full)
            walk(full, depth + 1)
        else:
            if not MATCH or MATCH in name.lower() or MATCH in full.lower():
                print("F", full, entry.get("size"))


walk(ROOT, 0)
g.close()
