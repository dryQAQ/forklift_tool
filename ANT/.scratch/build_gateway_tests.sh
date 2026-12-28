#!/usr/bin/env bash
set -euo pipefail
GW='/mnt/d/ui/1222/ANT(1)/ANT/windows_bus_gateway/windows_bus_gateway'
OUT='/mnt/d/ui/1222/ANT(1)/ANT/ANT/.scratch/gateway-tests-build'
mkdir -p "$OUT"
g++ -std=c++17 -O2 -fPIC -I"$GW/include" $(pkg-config --cflags Qt5Core yaml-cpp) \
  "$GW/src/topic_table.cpp" "$GW/test/topic_table_test.cpp" \
  $(pkg-config --libs Qt5Core yaml-cpp) -lgtest_main -lgtest -pthread \
  -o "$OUT/config_test"
g++ -std=c++17 -O2 -fPIC -I"$GW/include" $(pkg-config --cflags Qt5Core) \
  "$GW/src/file_service.cpp" "$GW/test/file_service_test.cpp" \
  $(pkg-config --libs Qt5Core) -lgtest_main -lgtest -pthread \
  -o "$OUT/file_service_test"
"$OUT/config_test"
"$OUT/file_service_test"
