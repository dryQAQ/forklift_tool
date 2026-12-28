#!/usr/bin/env bash
set -eo pipefail
source /opt/ros/noetic/setup.bash
set -u
GW='/mnt/d/ui/1222/ANT(1)/ANT/windows_bus_gateway/windows_bus_gateway'
OUT='/tmp/wbgw_build_perception_config'
PERC_DEVEL='/mnt/d/ui/1222/ANT(1)/ANT/ANT/src/perception_console_noetic/perception_console_noetic/devel'
export CMAKE_PREFIX_PATH="/opt/ros/noetic:${PERC_DEVEL}"
cmake -S "$GW" -B "$OUT" -DWBGW_ENABLE_PERCEPTION_BRIDGE=OFF -DWBGW_BUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build "$OUT" -j4
ctest --test-dir "$OUT" --output-on-failure
