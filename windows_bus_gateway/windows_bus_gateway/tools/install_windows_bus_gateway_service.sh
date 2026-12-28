#!/usr/bin/env bash
# ============================================================================
# 把 windows_bus_gateway 装成 systemd 服务：开机自启、崩溃自动重启
#
#   sudo ./tools/install_windows_bus_gateway_service.sh          # 系统级
#   sudo ./tools/install_windows_bus_gateway_service.sh --no-start
#   sudo ./tools/install_windows_bus_gateway_service.sh --uninstall
#
#   ./tools/install_windows_bus_gateway_service.sh --user        # 用户级（无需 sudo）
#   ./tools/install_windows_bus_gateway_service.sh --print       # 只打印 unit
#
# 可选环境变量（安装时写进 unit）：
#   BUS_CONFIG      /path/to/bus.yaml
#   ROS_MASTER_URI  默认 http://127.0.0.1:11311
#   SERVICE_NAME    默认 windows-bus-gateway
# ============================================================================
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CTL="$HERE/windows_bus_gateway_ctl.sh"
SERVICE_NAME="${SERVICE_NAME:-windows-bus-gateway}"
ROS_MASTER_URI="${ROS_MASTER_URI:-http://127.0.0.1:11311}"
BUS_CONFIG="${BUS_CONFIG:-}"

mode="system"
do_start=1
do_uninstall=0
print_only=0
for arg in "$@"; do
  case "$arg" in
    --user) mode="user" ;;
    --system) mode="system" ;;
    --no-start) do_start=0 ;;
    --uninstall) do_uninstall=1 ;;
    --print) print_only=1 ;;
    -h|--help)
      sed -n '2,18p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
      exit 0 ;;
    *) echo "未知参数：$arg" >&2; exit 2 ;;
  esac
done

info() { printf '\033[36m%s\033[0m\n' "$*"; }
ok()   { printf '\033[32m  OK  %s\033[0m\n' "$*"; }
err()  { printf '\033[31m  XX  %s\033[0m\n' "$*" >&2; }

if [[ $mode == "system" && $EUID -ne 0 && $print_only -eq 0 ]]; then
  err "system 级安装需要 sudo；不想用 sudo 就加 --user"
  exit 1
fi
[[ -x "$CTL" ]] || { err "缺少可执行脚本：$CTL"; exit 1; }

run_user="${SUDO_USER:-$USER}"
run_home="$(getent passwd "$run_user" | cut -d: -f6)"
[[ -n "$run_home" ]] || run_home="$HOME"

# systemd 不做 shell 展开：环境路径必须在安装时解析成字面值。
detect_ros_setup() {
  local distro="${ROS_DISTRO:-}" candidate
  if [[ -n "$distro" && -f "/opt/ros/$distro/setup.bash" ]]; then
    printf '/opt/ros/%s/setup.bash' "$distro"
    return
  fi
  for candidate in /opt/ros/*/setup.bash; do
    [[ -f "$candidate" ]] && { printf '%s' "$candidate"; return; }
  done
  printf '/opt/ros/noetic/setup.bash'
}
ROS_SETUP_RESOLVED="$(detect_ros_setup)"

WS_SETUP_RESOLVED=""
for candidate in "$HERE/../../devel/setup.bash" "$run_home/catkin_ws/devel/setup.bash"; do
  if [[ -f "$candidate" ]]; then
    WS_SETUP_RESOLVED="$(cd "$(dirname "$candidate")" && pwd)/setup.bash"
    break
  fi
done
[[ -n "$WS_SETUP_RESOLVED" ]] || WS_SETUP_RESOLVED="$run_home/catkin_ws/devel/setup.bash"

if [[ $mode == "system" ]]; then
  UNIT_DIR="/etc/systemd/system"
  WANTED_BY="multi-user.target"
  RUN_DIR="/var/tmp/windows_bus_gateway"
  SYSTEMCTL=(systemctl)
else
  UNIT_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
  WANTED_BY="default.target"
  RUN_DIR="${XDG_RUNTIME_DIR:-/tmp}/windows_bus_gateway"
  SYSTEMCTL=(systemctl --user)
fi
UNIT="$UNIT_DIR/$SERVICE_NAME.service"

unit_text() {
  cat <<EOF
[Unit]
Description=windows_bus_gateway (ROS topics -> TCP, protocol v1)
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
EOF
  if [[ $mode == "system" ]]; then
    cat <<EOF
User=$run_user
WorkingDirectory=$run_home
EOF
  fi
  cat <<EOF
Environment=HOME=$run_home
Environment=ROS_SETUP=$ROS_SETUP_RESOLVED
Environment=WS_SETUP=$WS_SETUP_RESOLVED
Environment=ROS_MASTER_URI=$ROS_MASTER_URI
Environment=RUN_DIR=$RUN_DIR
EOF
  [[ -n "$BUS_CONFIG" ]] && echo "Environment=BUS_CONFIG=$BUS_CONFIG"
  cat <<EOF
ExecStart=$CTL run
Restart=always
RestartSec=3
TimeoutStopSec=15
KillMode=mixed

[Install]
WantedBy=$WANTED_BY
EOF
}

if [[ $print_only -eq 1 ]]; then
  unit_text
  exit 0
fi

if [[ $do_uninstall -eq 1 ]]; then
  info "卸载 $SERVICE_NAME（$mode）"
  "${SYSTEMCTL[@]}" stop "$SERVICE_NAME" 2>/dev/null || true
  "${SYSTEMCTL[@]}" disable "$SERVICE_NAME" 2>/dev/null || true
  rm -f "$UNIT"
  "${SYSTEMCTL[@]}" daemon-reload || true
  ok "已卸载（$UNIT）"
  exit 0
fi

info "安装 $SERVICE_NAME（$mode 级）"
mkdir -p "$UNIT_DIR"
unit_text >"$UNIT"
chmod 644 "$UNIT"
ok "写入 $UNIT"

"${SYSTEMCTL[@]}" daemon-reload || { err "systemctl daemon-reload 失败"; exit 1; }
"${SYSTEMCTL[@]}" enable "$SERVICE_NAME" >/dev/null 2>&1 && ok "已设为开机自启"

if [[ $do_start -eq 1 ]]; then
  "${SYSTEMCTL[@]}" restart "$SERVICE_NAME"
  sleep 1
  if "${SYSTEMCTL[@]}" is-active --quiet "$SERVICE_NAME"; then
    ok "服务已启动"
  else
    err "服务未起来，最近日志："
    "${SYSTEMCTL[@]}" status "$SERVICE_NAME" --no-pager -l | tail -20
    exit 1
  fi
fi

echo
echo "常用命令："
if [[ $mode == "system" ]]; then
  echo "  systemctl status $SERVICE_NAME"
  echo "  journalctl -u $SERVICE_NAME -f"
  echo "  sudo systemctl restart $SERVICE_NAME"
else
  echo "  systemctl --user status $SERVICE_NAME"
  echo "  journalctl --user -u $SERVICE_NAME -f"
  echo "  systemctl --user restart $SERVICE_NAME"
  echo "  用户级服务默认只在该用户登录后启动；开机即起："
  echo "    sudo loginctl enable-linger $USER"
fi
