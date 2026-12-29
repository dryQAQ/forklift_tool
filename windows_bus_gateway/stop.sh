#!/usr/bin/env bash
# ============================================================================
# 关闭 windows_bus_gateway 的最短入口（等价于 ./start.sh stop）。
#
#   ./stop.sh              # 停止本脚本/start.sh 拉起的网关
#   ./stop.sh status       # 停完后再看端口/客户端
#   ./stop.sh logs 20      # 看最后 20 行日志
#
# 只处理 start.sh / tools/windows_bus_gateway_ctl.sh 拉起的进程。
# 如果是 systemd 安装的服务，请用：
#   sudo systemctl stop windows-bus-gateway
#   systemctl --user stop windows-bus-gateway
#
# 用 bash 显式执行：包经 zip/网盘传输时经常丢 exec 位，直接 exec 会报权限不够。
# ============================================================================
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CTL="$HERE/tools/windows_bus_gateway_ctl.sh"

if [[ $# -eq 0 ]]; then
  set -- stop
fi

bash "$CTL" "$@"
rc=$?

# ctl stop 只管它自己拉起的进程；如果端口还在监听，提示 systemd 方式。
if [[ "${1:-}" == "stop" ]]; then
  base="${XDG_CONFIG_HOME:-$HOME/.config}"
  conf="${BUS_CONFIG:-}"
  if [[ -z "$conf" ]]; then
    for candidate in \
      "$base/windows_bus_gateway/bus.yaml" \
      "$base/forklift_nav_deploy/bus.yaml" \
      "$HERE/config/bus.yaml"; do
      if [[ -f "$candidate" ]]; then
        conf="$candidate"
        break
      fi
    done
  fi
  port="$(awk '/^[[:space:]]*port:[[:space:]]*[0-9]+/ {print $2; exit}' \
    "$conf" 2>/dev/null || true)"
  port="${port:-9100}"
  if command -v ss >/dev/null 2>&1 &&
     ss -ltn 2>/dev/null | awk '{print $4}' | grep -qE "[:.]$port\$"; then
    echo
    echo "提示：TCP $port 仍在监听（可能由 systemd 管理，或端口被其他进程占用），请执行："
    echo "  sudo systemctl stop windows-bus-gateway"
    echo "  systemctl --user stop windows-bus-gateway"
    exit 1
  fi
fi

exit "$rc"
