#!/usr/bin/env bash
set -euo pipefail
GW='/mnt/d/ui/1222/ANT(1)/ANT/windows_bus_gateway/windows_bus_gateway'
cd "$GW"
g++ -std=c++17 -fsyntax-only -fPIC -Iinclude -Ithird_party/hp-socket/include \
  $(pkg-config --cflags Qt5Core) -I/opt/ros/noetic/include \
  src/bus_runtime.cpp src/topic_table.cpp src/file_service.cpp 2>&1 | head -60
