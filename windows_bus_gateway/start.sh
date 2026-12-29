#!/usr/bin/env bash
# ============================================================================
# 最短入口：在包根目录直接 ./start.sh
#
#   ./start.sh                # = start（没编译会自动编译，已在跑则复用）
#   ./start.sh status         # 等价 ./tools/windows_bus_gateway_ctl.sh status
#   ./start.sh stop | logs -f | check -q | build | install
#
# 和 tools/windows_bus_gateway_ctl.sh 完全等价，只是少打一段路径。
# 想在任何目录都能用，执行一次：./start.sh install   （生成 ~/.local/bin/gw）
# ============================================================================
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# 用 bash 显式执行：包经 zip/网盘传输时经常丢 exec 位，
# 直接 exec 会报"权限不够"，这里绕开该问题。
exec bash "$HERE/tools/windows_bus_gateway_ctl.sh" "$@"
