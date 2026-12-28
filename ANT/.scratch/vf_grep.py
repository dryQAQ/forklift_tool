#!/usr/bin/env python3
"""Grep text files under a vehicle directory via the gateway file service."""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(__file__))
from vehicle_fs import Gateway

ROOT = sys.argv[1]
PATTERN = re.compile(sys.argv[2], re.IGNORECASE)
EXTS = sys.argv[3].split(",") if len(sys.argv) > 3 else [".cpp", ".h", ".hpp", ".py", ".launch", ".xml", ".yaml", ".yml", ".txt", ".md"]
MAXSIZE = 2 * 1024 * 1024
MAXDEPTH = 12

g = Gateway()
count = 0


def walk(path, depth):
    global count
    if depth > MAXDEPTH:
        return
    try:
        entries = g.list(path)
    except Exception as exc:
        print("ERR", path, exc)
        return
    for entry in entries:
        name = entry.get("name", "")
        full = path.rstrip("/") + "/" + name
        if entry.get("dir"):
            walk(full, depth + 1)
            continue
        if not any(name.endswith(x) for x in EXTS):
            continue
        if entry.get("size", 0) > MAXSIZE:
            continue
        count += 1
        try:
            data = g.read(full)
        except Exception as exc:
            print("READERR", full, exc)
            continue
        text = data.decode("utf-8", "replace")
        for i, line in enumerate(text.splitlines(), 1):
            if PATTERN.search(line):
                print("%s:%d: %s" % (full, i, line.strip()[:300]))


walk(ROOT, 0)
print("scanned", count, "files")
g.close()
