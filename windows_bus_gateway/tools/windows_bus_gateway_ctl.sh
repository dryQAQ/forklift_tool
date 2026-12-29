#!/usr/bin/env bash
# ============================================================================
# windows_bus_gateway 控制脚本：一条命令把 roscore + 网关拉起来
#
#   ./tools/windows_bus_gateway_ctl.sh            # 等价 start（最常用）
#   ./tools/windows_bus_gateway_ctl.sh start      # 后台启动（没编译会自动编译；已在跑则复用）
#   ./tools/windows_bus_gateway_ctl.sh stop       # 停止（自起的 roscore 一并停）
#   ./tools/windows_bus_gateway_ctl.sh restart    # 先准备新程序，成功后才重启网关
#   ./tools/windows_bus_gateway_ctl.sh status     # 监听端点 / 自身 IP / 已连客户端 / 配置来源
#   ./tools/windows_bus_gateway_ctl.sh logs [-f]  # 看日志
#   ./tools/windows_bus_gateway_ctl.sh check [-q] # 体检：环境/依赖/配置/端口/话题
#   ./tools/windows_bus_gateway_ctl.sh build      # 只编译（不改运行状态）
#   ./tools/windows_bus_gateway_ctl.sh install    # 建个短命令 gw（~/.local/bin/gw）
#   ./tools/windows_bus_gateway_ctl.sh run        # 前台运行（systemd 用）
#
# 装好短命令后，日常只需要：
#   gw              # 启动（或复用）
#   gw status       # 看有没有客户端连上
#   gw stop
#
# 环境变量（有默认值，通常不用设）：
#   ROS_SETUP   ROS 环境脚本        默认 /opt/ros/${ROS_DISTRO:-noetic}/setup.bash
#   WS_SETUP    工作区环境脚本      默认 <工作区>/devel/setup.bash
#   BUS_CONFIG  指定 bus.yaml       默认空 = 新用户配置 > 旧用户配置 > 包内
#   WBGW_ENABLE_PERCEPTION_BRIDGE   编译时指定感知桥接 AUTO / ON / OFF
#   RUN_DIR     pid/日志目录        默认 ${XDG_RUNTIME_DIR:-/tmp}/windows_bus_gateway
#
# 设计原则：
#   - 幂等：重复 start 不会起第二份；端口已监听就复用
#   - 不打扰：roscore 已在跑就复用，只在自己起的情况下才停
#   - 快速失败：环境/依赖/配置/话题有问题时给出可执行的修复建议
# ============================================================================
set -uo pipefail

# 通过 ~/.local/bin/gw 这类软链调用时，必须解析到真实脚本再定位包根目录。
_SELF="$(readlink -f "${BASH_SOURCE[0]}" 2>/dev/null || printf '%s' "${BASH_SOURCE[0]}")"
HERE="$(cd "$(dirname "$_SELF")" && pwd)"
PKG_DIR="$(dirname "$HERE")"
WS="$(cd "$PKG_DIR/../.." 2>/dev/null && pwd || true)"

PKG_NAME="windows_bus_gateway"
BIN_NAME="windows_bus_gateway"
LEGACY_PKG="forklift_nav_deploy"
LEGACY_BIN="forklift_bus_gateway"

ROS_SETUP="${ROS_SETUP:-/opt/ros/${ROS_DISTRO:-noetic}/setup.bash}"
WS_SETUP="${WS_SETUP:-$WS/devel/setup.bash}"
BUS_CONFIG="${BUS_CONFIG:-}"
RUN_DIR="${RUN_DIR:-${XDG_RUNTIME_DIR:-/tmp}/windows_bus_gateway}"
LOG="$RUN_DIR/gateway.log"
RCORE_LOG="$RUN_DIR/roscore.log"
GW_PID_FILE="$RUN_DIR/gateway.pid"
RCORE_PID_FILE="$RUN_DIR/roscore.pid"
RCORE_OWNED_FILE="$RUN_DIR/roscore.owned"

mkdir -p "$RUN_DIR" 2>/dev/null || true

cmd="${1:-}"
shift || true

WARN_COUNT=0
say()  { printf '%s\n' "$*"; }
info() { printf '\033[36m%s\033[0m\n' "$*"; }
ok()   { printf '\033[32m  OK  %s\033[0m\n' "$*"; }
warn() { printf '\033[33m  !!  %s\033[0m\n' "$*"; WARN_COUNT=$((WARN_COUNT + 1)); }
err()  { printf '\033[31m  XX  %s\033[0m\n' "$*" >&2; }

# ---------------------------------------------------------------- 环境准备 --
# 让网关无论从哪个路径/机器启动都能找到随包的 HP-Socket。
# 新构建：build/hpsocket-runtime/libhpsocket.so.6（实体拷贝）+ $ORIGIN RPATH；
# 旧构建/整包拷贝：旧 RPATH 可能指向别台机器的绝对路径，这里用 LD_LIBRARY_PATH 兜底。
prepare_hpsocket_env() {
  local lib="" dir
  local -a extra=()
  for dir in \
    "${HPSOCKET_ROOT:-}/lib/hpsocket/x64" \
    "${HPSOCKET_ROOT:-}/lib/x64" \
    "${HPSOCKET_ROOT:-}/lib" \
    "$PKG_DIR/third_party/hp-socket/lib/hpsocket/x64" \
    "$PKG_DIR/third_party/hp-socket/lib/x64" \
    "$PKG_DIR/third_party/hp-socket/lib" \
    "$HOME/hp-socket/lib/hpsocket/x64" \
    "$HOME/sdk/hp-socket/lib/hpsocket/x64" \
    "/opt/hp-socket/lib/hpsocket/x64" \
    "/usr/local/lib"; do
    [[ -z "$dir" ]] && continue
    if [[ -f "$dir/libhpsocket.so.6" ]]; then
      extra+=("$dir")
      [[ -z "$lib" && -f "$dir/libhpsocket.so" ]] && lib="$dir/libhpsocket.so"
      [[ -z "$lib" ]] && lib="$dir/libhpsocket.so.6"
      break
    fi
    if [[ -f "$dir/libhpsocket.so" ]]; then
      lib="$dir/libhpsocket.so"
      break
    fi
  done
  for dir in "$PKG_DIR/build/hpsocket-runtime" "$PKG_DIR/build"; do
    [[ -e "$dir/libhpsocket.so.6" ]] && extra+=("$dir")
  done
  if [[ -n "$lib" ]]; then
    local runtime="$RUN_DIR/hpsocket-lib"
    mkdir -p "$runtime" 2>/dev/null || true
    if [[ ! -e "$runtime/libhpsocket.so.6" ||
          "$(readlink "$runtime/libhpsocket.so.6" 2>/dev/null || true)" != "$lib" ]]; then
      ln -sfn "$lib" "$runtime/libhpsocket.so.6" 2>/dev/null || true
      ln -sfn "$lib" "$runtime/libhpsocket.so" 2>/dev/null || true
    fi
    [[ -e "$runtime/libhpsocket.so.6" ]] && extra+=("$runtime")
  fi
  if [[ ${#extra[@]} -gt 0 ]]; then
    local joined
    joined="$(IFS=:; printf '%s' "${extra[*]}")"
    if [[ -n "${LD_LIBRARY_PATH:-}" ]]; then
      LD_LIBRARY_PATH="$joined:$LD_LIBRARY_PATH"
    else
      LD_LIBRARY_PATH="$joined"
    fi
    export LD_LIBRARY_PATH
  fi
}

load_env() {
  # ROS 的 setup.bash 会读未定义的 $ROS_DISTRO 等变量，与 set -u 冲突。
  set +u
  if [[ -f "$ROS_SETUP" ]]; then
    # shellcheck disable=SC1090
    source "$ROS_SETUP"
  fi
  if [[ -n "$WS_SETUP" && -f "$WS_SETUP" ]]; then
    # shellcheck disable=SC1090
    source "$WS_SETUP"
  fi
  set -u
  prepare_hpsocket_env
  if ! command -v rospack >/dev/null 2>&1; then
    err "ROS 环境不可用（source $ROS_SETUP 后仍找不到 rospack）"
    return 1
  fi
  return 0
}

binary_missing_libs() {
  local bin="$1"
  command -v ldd >/dev/null 2>&1 || return 1
  ldd "$bin" 2>/dev/null | grep -q "not found"
}

# 可执行文件的 RUNPATH 里若有本机不存在的绝对路径，通常是整包从别的机器/路径
# 拷贝来的旧构建；即使当前能靠 LD_LIBRARY_PATH 兜底，也提示并重新编译。
binary_rpath_stale() {
  local bin="$1" rpath entry
  command -v readelf >/dev/null 2>&1 || return 1
  rpath="$(readelf -d "$bin" 2>/dev/null |
    sed -n 's/.*(\(RPATH\|RUNPATH\)).*\[\(.*\)\].*/\2/p' | head -n 1)"
  [[ -n "$rpath" ]] || return 1
  local IFS=':'
  for entry in $rpath; do
    [[ "$entry" == /* && "$entry" != *'$ORIGIN'* && ! -e "$entry" ]] && return 0
  done
  return 1
}

package_gateway_bin() {
  local candidate
  for candidate in \
    "$PKG_DIR/build/$BIN_NAME" \
    "$PKG_DIR/build/Release/$BIN_NAME" \
    "$PKG_DIR/build/bin/$BIN_NAME"; do
    [[ -x "$candidate" ]] && { printf '%s' "$candidate"; return 0; }
  done
  return 1
}

gateway_bin() {
  local candidate pkg
  package_gateway_bin && return 0
  # 工作区 devel / install
  for candidate in \
    "$WS/devel/lib/$PKG_NAME/$BIN_NAME" \
    "$WS/install/lib/$PKG_NAME/$BIN_NAME"; do
    [[ -x "$candidate" ]] && { printf '%s' "$candidate"; return 0; }
  done
  # 迁移期兼容：旧包里的同名程序也能用（协议一致）
  for candidate in \
    "$WS/devel/lib/$LEGACY_PKG/$LEGACY_BIN" \
    "$WS/install/lib/$LEGACY_PKG/$LEGACY_BIN"; do
    [[ -x "$candidate" ]] && { printf '%s' "$candidate"; return 0; }
  done
  for pkg in "$PKG_NAME" "$LEGACY_PKG"; do
    local root
    root="$(rospack find "$pkg" 2>/dev/null)" || continue
    for candidate in \
      "$root/../../devel/lib/$pkg/$BIN_NAME" \
      "$root/../../install/lib/$pkg/$BIN_NAME" \
      "$root/../../devel/lib/$pkg/$LEGACY_BIN" \
      "$root/../../install/lib/$pkg/$LEGACY_BIN"; do
      [[ -x "$candidate" ]] && {
        printf '%s/%s' "$(cd "$(dirname "$candidate")" && pwd)" "$(basename "$candidate")"
        return 0
      }
    done
  done
  return 1
}

config_path() {
  local base="${XDG_CONFIG_HOME:-$HOME/.config}"
  if [[ -n "$BUS_CONFIG" ]]; then
    printf '%s' "$BUS_CONFIG"
  elif [[ -f "$base/$PKG_NAME/bus.yaml" ]]; then
    printf '%s' "$base/$PKG_NAME/bus.yaml"
  elif [[ -f "$base/$LEGACY_PKG/bus.yaml" ]]; then
    printf '%s' "$base/$LEGACY_PKG/bus.yaml"
  elif [[ -f "$PKG_DIR/config/bus.yaml" ]]; then
    printf '%s' "$PKG_DIR/config/bus.yaml"
  fi
}

is_legacy_config() {
  local conf="$1"
  [[ "$conf" == *"/$LEGACY_PKG/bus.yaml" ]]
}

# 端口只有一个来源：配置文件。不要用环境变量覆盖——
# 脚本按覆盖值判断、网关按配置监听，两者不一致时会"看起来起了但连不上"。
port_of() {
  local conf p=""
  conf="$(config_path)"
  if [[ -n "$conf" && -f "$conf" ]]; then
    p="$(awk '/^[[:space:]]*port:[[:space:]]*[0-9]+/ {print $2; exit}' "$conf")"
  fi
  printf '%s' "${p:-9100}"
}

# 监听地址 / 自身 IP 同样只从配置文件读（理由同上）：
# 取标量原文，去行内注释与首尾空白，再去掉一层 YAML 引号。
config_scalar() {  # config_scalar <键名>
  local key="$1" conf value=""
  conf="$(config_path)"
  if [[ -n "$conf" && -f "$conf" ]]; then
    value="$(awk -v key="$key" '
      $0 ~ "^[[:space:]]*" key ":[[:space:]]*" {
        sub("^[[:space:]]*" key ":[[:space:]]*", "")
        sub(/[[:space:]]*#.*$/, "")
        gsub(/^[[:space:]]+|[[:space:]]+$/, "")
        print
        exit
      }' "$conf")"
  fi
  value="${value#\"}"; value="${value%\"}"
  value="${value#\'}"; value="${value%\'}"
  printf '%s' "$value"
}

bind_of() {
  local value
  value="$(config_scalar bind)"
  printf '%s' "${value:-127.0.0.1}"   # 与 BusConfig 的代码兜底一致
}

self_ip_of() {
  local value
  value="$(config_scalar self_ip)"
  case "$value" in
    "~"|null|Null|NULL) value="" ;;
  esac
  printf '%s' "$value"
}

port_listening() {
  ss -ltn 2>/dev/null | awk '{print $4}' | grep -qE "[:.]$1\$"
}

master_port() {
  local uri="${ROS_MASTER_URI:-http://localhost:11311}" port
  port="${uri##*:}"
  port="${port%%/*}"
  printf '%s' "${port:-11311}"
}

master_running() { port_listening "$(master_port)"; }

# 本机非回环 IPv4：每行「网卡 地址」；没有 ip 命令时退化为「- 地址」。
# 多网卡时全部列出，避免只取第一个地址猜错（可用 bus.self_ip 固定）。
local_ipv4s() {
  local output=""
  if command -v ip >/dev/null 2>&1; then
    output="$(ip -4 -o addr show 2>/dev/null |
      awk '$2 != "lo" {split($4, a, "/"); print $2, a[1]}')"
  fi
  if [[ -z "$output" ]]; then
    output="$(hostname -I 2>/dev/null | tr ' ' '\n' |
      grep -E '^([0-9]{1,3}\.){3}[0-9]{1,3}$' | grep -vE '^127\.' | sed 's/^/- /')"
  fi
  printf '%s\n' "$output" | grep -v '^[[:space:]]*$' || true
}

ip_is_local() {
  local_ipv4s | awk -v ip="$1" '$NF == ip {found = 1} END {exit found ? 0 : 1}'
}

# 与 C++ 端 validateBusConfig 的规则一致：点分十进制、无前导 0、0..255。
is_ipv4() {
  local value="$1"
  local re='^(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})$'
  [[ "$value" =~ $re ]] || return 1
  local IFS='.' octet
  for octet in $value; do
    ((octet <= 255)) || return 1
  done
  return 0
}

pid_alive() {
  local file="$1" pid
  [[ -f "$file" ]] || return 1
  pid="$(cat "$file" 2>/dev/null)"
  [[ -n "$pid" ]] && kill -0 "$pid" 2>/dev/null
}

wait_for() {  # wait_for <秒> <函数> [参数...]
  local seconds="$1"; shift
  local i
  for ((i = 0; i < seconds * 10; i++)); do
    if "$@" >/dev/null 2>&1; then return 0; fi
    sleep 0.1
  done
  return 1
}

# 配置里启用的上行话题（name: 后的第一个字段）。
# 只统计 enabled != false 的条目：登记但默认关闭的话题（如旧工具的可视化话题）
# 不参与 check，避免"配置了但车体没有"的假告警。
# 解析假设：topics: 下每条是单行流式映射（- {…}），或跨行映射但 enabled 写在
# 条目内任意一行；注释行忽略。
configured_topics() {
  local conf="$1"
  [[ -f "$conf" ]] || return 0
  awk '
    /^[[:space:]]*topics:/ { in_topics = 1; next }
    in_topics && /^[a-z_]+:/ { in_topics = 0; next }
    in_topics && /^[[:space:]]*#/ { next }
    in_topics && /^[[:space:]]*-[[:space:]]/ {
      if (name != "" && !disabled) print name
      name = ""
      disabled = 0
    }
    in_topics && /name:[[:space:]]*\/[^,}[:space:]]+/ {
      line = $0
      sub(/.*name:[[:space:]]*/, "", line)
      sub(/[[:space:],}].*/, "", line)
      name = line
    }
    in_topics && /enabled:[[:space:]]*false([[:space:],}]|$)/ { disabled = 1 }
    END { if (name != "" && !disabled) print name }
  ' "$conf"
}

configured_publish_topics() {
  local conf="$1"
  [[ -f "$conf" ]] || return 0
  awk '
    /^publish:/ { in_pub = 1; next }
    in_pub && /^[a-z_]+:/ { in_pub = 0 }
    in_pub && /^[[:space:]]*#/ { next }
    # 纯字符串：  - /ant_ui/command
    in_pub && /^[[:space:]]*-[[:space:]]*\/[^[:space:]]+/ {
      line = $0
      sub(/^[[:space:]]*-[[:space:]]*/, "", line)
      sub(/[[:space:]].*/, "", line)
      print line
      next
    }
    # 映射：  - name: /twist_deploy
    in_pub && /^[[:space:]]*-[[:space:]]*name:[[:space:]]*\/[^,}[:space:]]+/ {
      line = $0
      sub(/.*name:[[:space:]]*/, "", line)
      sub(/[[:space:],}].*/, "", line)
      print line
      next
    }
  ' "$conf"
}

# 车体配置（顶层 signal_config）的两个路径：配了就必须存在。
# 它们在 pong 里上报给 Windows 端「配置 → 车体配置」，读不到就只是白等/报错，
# 所以在这里提前点名，而不是等客户端弹「读取车体配置失败」。
# 只取 signal_config: 段内的键，避免误匹配 topics: 里的同名字段。
signal_config_path() {  # signal_config_path <配置文件> <键名>
  local conf="$1" key="$2"
  [[ -f "$conf" ]] || return 0
  awk -v key="$key" '
    /^signal_config:/ { in_sig = 1; next }
    in_sig && /^[^[:space:]]/ { in_sig = 0 }
    in_sig && $0 ~ "^[[:space:]]*" key ":[[:space:]]*" {
      sub("^[[:space:]]*" key ":[[:space:]]*", "")
      sub(/[[:space:]]*#.*$/, "")
      gsub(/^[[:space:]]+|[[:space:]]+$/, "")
      print
      exit
    }
  ' "$conf"
}

check_signal_config() {  # check_signal_config <配置文件>
  local conf="$1" outputs constraints path
  [[ -f "$conf" ]] || return 0
  outputs="$(signal_config_path "$conf" outputs)"
  constraints="$(signal_config_path "$conf" constraints)"
  outputs="${outputs#\"}"; outputs="${outputs%\"}"
  constraints="${constraints#\"}"; constraints="${constraints%\"}"

  if [[ -z "$outputs" && -z "$constraints" ]]; then
    info "signal_config 未配置：Windows 端「车体配置」会回退成本机路径"
    return 0
  fi
  if [[ -z "$outputs" || -z "$constraints" ]]; then
    warn "signal_config 必须成对配置（outputs + constraints），只配了一条 → 整组不生效"
    return 0
  fi
  for path in "$outputs" "$constraints"; do
    path="${path/#\~/$HOME}"
    if [[ "$path" != /* ]]; then
      warn "signal_config 必须是绝对路径或以 ~/ 开头：$path"
    elif [[ -f "$path" ]]; then
      ok "车体配置 $path"
    else
      warn "signal_config 指向的文件不存在：$path（Windows 端打开「车体配置」会读取失败）"
    fi
  done
  return 0
}

# ------------------------------------------------------------------- check --
check_deps() {
  local bin="$1" missing=0 line lib
  local deps
  deps="$(ldd "$bin" 2>/dev/null)" || { warn "ldd 不可用，跳过依赖检查"; return 0; }

  for lib in libtopic_tools libroscpp libhpsocket libQt5Core libyaml-cpp libsqlite3; do
    if grep -F "$lib" <<<"$deps" | grep -q "not found"; then
      err "依赖 $lib 缺失（not found）"
      missing=1
    elif grep -Fq "$lib" <<<"$deps"; then
      ok "依赖 $lib"
    else
      warn "未见 $lib（可能被静态链接或版本名不同）"
      missing=1
    fi
  done

  if grep -Eq "libpcl|libopencv|librviz" <<<"$deps"; then
    warn "出现了 rviz/PCL/OpenCV 依赖（本包不应有）：$(grep -E 'libpcl|libopencv|librviz' <<<"$deps" | awk '{print $1}' | tr '\n' ' ')"
  else
    ok "无 rviz / PCL / OpenCV 依赖"
  fi
  return 0
}

check_topics() {
  local conf="$1"
  local -a configured
  mapfile -t configured < <(configured_topics "$conf")
  if [[ ${#configured[@]} -eq 0 ]]; then
    warn "配置里没有解析到已启用的 topics（检查 YAML 缩进与 enabled）"
    return 0
  fi

  if ! command -v rostopic >/dev/null 2>&1; then
    warn "缺少 rostopic，跳过话题核对"
    return 0
  fi
  local live
  live="$(timeout 8 rostopic list 2>/dev/null || true)"
  if [[ -z "$live" ]]; then
    warn "取不到 rostopic list（master 未起？），跳过话题核对"
    return 0
  fi

  local t
  local -a lacking=()
  for t in "${configured[@]}"; do
    if grep -qx "$t" <<<"$live"; then
      ok "话题在线 $t"
    else
      lacking+=("$t")
    fi
  done
  local lacking_count=${#lacking[@]}
  if [[ $lacking_count -gt 0 ]]; then
    warn "配置里启用但当前不存在（$lacking_count 个）：${lacking[*]}"
    say "     → 车体没发布该话题，或名字/命名空间不同；确认后可改名或改 enabled: false"
    say "     → 这些话题客户端收不到数据（其余话题不受影响）"
  fi

  local -a pub
  mapfile -t pub < <(configured_publish_topics "$conf")
  for t in "${pub[@]}"; do
    local type
    type="$(timeout 5 rostopic type "$t" 2>/dev/null || true)"
    if [[ -z "$type" ]]; then
      warn "下行话题 $t 不存在（客户端发布会被拒绝）"
    elif [[ "$type" == "std_msgs/String" || "$type" == "geometry_msgs/TwistStamped" || "$type" == "warehouse_msgs/KeyboardControl" ]]; then
      ok "下行话题 $t（$type）"
    else
      warn "下行话题 $t 类型为 $type；本版只支持 std_msgs/String、geometry_msgs/TwistStamped、warehouse_msgs/KeyboardControl"
      lacking_count=$((lacking_count + 1))
    fi
  done
  return $lacking_count
}

do_check() {
  local fail=0 conf bin port quiet=0
  [[ "${1:-}" == "-q" || "${1:-}" == "--quiet" ]] && quiet=1
  WARN_COUNT=0
  # quiet 模式只输出警告/错误与最终结论，适合日常"一条命令确认没问题"。
  if [[ $quiet -eq 1 ]]; then
    ok()   { :; }
    info() { :; }
  fi

  info "1. 环境"
  [[ -f "$ROS_SETUP" ]] && ok "ROS_SETUP=$ROS_SETUP" || { err "缺 $ROS_SETUP"; fail=1; }
  [[ -f "$WS_SETUP" ]] && ok "WS_SETUP=$WS_SETUP" || warn "缺 $WS_SETUP（install 空间可忽略）"
  load_env || fail=1

  info "2. 网关可执行"
  bin="$(gateway_bin)" || true
  if [[ -z "$bin" ]]; then
    err "未找到 $BIN_NAME（先执行 bash start.sh build）"; fail=1
  elif gateway_outdated "$bin"; then
    warn "网关程序需要重新编译：$bin（执行 bash start.sh build）"
  else
    ok "$bin"
  fi

  info "3. 运行库依赖"
  [[ -n "$bin" ]] && check_deps "$bin"

  info "4. 配置"
  conf="$(config_path)"
  if [[ -z "$conf" ]]; then
    err "找不到 bus.yaml（包内 config/bus.yaml 或用户目录）"; fail=1
  else
    ok "$conf"
    if is_legacy_config "$conf"; then
      warn "正在使用旧位置配置；建议迁移："
      say "     mkdir -p ~/.config/$PKG_NAME && mv '$conf' ~/.config/$PKG_NAME/bus.yaml"
    fi
    local bind self_ip local_ips fs_root
    bind="$(bind_of)"
    self_ip="$(self_ip_of)"
    local_ips="$(local_ipv4s)"
    case "$bind" in
      0.0.0.0|::)
        ok "bind=$bind（所有网卡）" ;;
      127.0.0.1|localhost)
        warn "bind=$bind 只监听本机，Windows 连不上；应设 0.0.0.0 或车体网卡地址" ;;
      *)
        if ! is_ipv4 "$bind"; then
          info "bind=$bind 不是 IPv4 字面量，跳过本机地址检查"
        elif [[ -z "$local_ips" ]]; then
          info "无法枚举本机 IPv4，跳过 bind 本机性检查"
        elif ip_is_local "$bind"; then
          ok "bind=$bind（仅该网卡）"
        else
          warn "bind=$bind 不属于本机网卡，网关会启动失败；本机地址："
          printf '%s\n' "$local_ips" | sed 's/^/       /'
        fi ;;
    esac
    if [[ -n "$self_ip" ]]; then
      if [[ "$self_ip" == "0.0.0.0" ]]; then
        warn "self_ip=0.0.0.0 不是某块网卡的地址（网关会拒绝启动）"
      elif ! is_ipv4 "$self_ip"; then
        warn "self_ip=$self_ip 不是 IPv4 点分十进制地址（网关会拒绝启动）"
      elif [[ "$self_ip" == 127.* ]]; then
        warn "self_ip=$self_ip 是回环地址，Windows 连不上"
      elif [[ -z "$local_ips" ]]; then
        info "无法枚举本机 IPv4，跳过 self_ip 本机性检查"
      elif ! ip_is_local "$self_ip"; then
        warn "self_ip=$self_ip 不属于本机网卡（Windows 会超时；若为 NAT/映射地址可忽略）"
      else
        ok "self_ip=$self_ip"
      fi
      if is_ipv4 "$self_ip" &&
        [[ "$bind" != "0.0.0.0" && "$bind" != "::" && "$self_ip" != "$bind" ]]; then
        warn "self_ip=$self_ip 与 bind=$bind 不是同一块网卡：Windows 连 self_ip 会超时"
      fi
    else
      info "self_ip 未配置：多网卡时建议在 bus.yaml 写 Windows 要连的网卡地址"
    fi
    fs_root="$(awk '/^[[:space:]]*fs_root:/ {print $2; exit}' "$conf")"
    if [[ -z "$fs_root" ]]; then
      warn "fs_root 为空：文件服务不可用（「从车体打开地图」会失败）"
    else
      fs_root="${fs_root/#\~/$HOME}"
      [[ -d "$fs_root" ]] && ok "fs_root=$fs_root" || warn "fs_root 目录不存在：$fs_root"
    fi
    check_signal_config "$conf"
  fi

  info "5. 端口 / ROS master"
  port="$(port_of)"
  if port_listening "$port"; then ok "TCP $port 已在监听"; else ok "TCP $port 空闲"; fi
  if master_running; then ok "master 在跑（端口 $(master_port)）"; else warn "master 未运行，start 会自动拉起 roscore"; fi

  info "6. 话题核对（bus.yaml vs 实际 ROS）"
  local topic_issues=0
  if [[ -n "$conf" ]]; then
    check_topics "$conf" || topic_issues=$?
  fi

  say ""
  if [[ $fail -ne 0 ]]; then
    err "体检未通过，按上面的提示修好再启动"; return 1
  fi
  if [[ $topic_issues -gt 0 ]]; then
    warn "体检通过，但有 $topic_issues 个话题/类型问题（见上）：客户端的这些数据会是空的"
  elif [[ $quiet -eq 1 ]]; then
    # quiet 模式屏蔽了 ok 行，这里补一句明确结论（脚本化时也可只看退出码）
    if [[ $WARN_COUNT -gt 0 ]]; then
      say "OK 体检通过（$WARN_COUNT 条建议见上）"
    else
      say "OK 体检通过"
    fi
  else
    ok "体检通过：./tools/windows_bus_gateway_ctl.sh start"
  fi
  return 0
}

# ------------------------------------------------------------------- start --
start_roscore_if_needed() {
  if master_running; then
    say "  roscore 已在运行，复用"
    return 0
  fi
  command -v roscore >/dev/null 2>&1 || { err "找不到 roscore（ROS 环境不完整）"; return 1; }
  local mport
  mport="$(master_port)"
  say "  启动 roscore（端口 $mport，日志 $RCORE_LOG）"
  setsid roscore -p "$mport" >"$RCORE_LOG" 2>&1 &
  printf '%s' "$!" >"$RCORE_PID_FILE"
  : >"$RCORE_OWNED_FILE"
  if wait_for 15 master_running; then
    say "  roscore 就绪"
    return 0
  fi
  err "roscore 15 s 内没起来，看 $RCORE_LOG"
  return 1
}

# 复制工作区可能重置时间戳。早期 VLG1J 网关会直接读取持续轮转的 WAL。
has_log_protocol() {
  LC_ALL=C grep -aFq 'VLG1J' "$1" &&
    LC_ALL=C grep -aFq -e 'sqlite3_backup_step' -e 'SQLite format 3' "$1"
}

gateway_outdated() {
  local bin="$1" input
  [[ -f "$PKG_DIR/src/vehicle_log_service.cpp" ]] || return 1
  has_log_protocol "$bin" || return 0
  for input in "$PKG_DIR/CMakeLists.txt" "$PKG_DIR"/src/*.cpp "$PKG_DIR"/include/windows_bus_gateway/*.h; do
    [[ "$input" -nt "$bin" ]] && return 0
  done
  return 1
}

# ------------------------------------------------------------------ build --
# 显式 build 必须交给 CMake 增量构建。工作区 devel/ 中可能仍有旧版本。
do_build() {
  load_env || return 1

  local build_dir="$PKG_DIR/build"
  command -v cmake >/dev/null 2>&1 || { err "找不到 cmake（sudo apt install cmake）"; return 1; }
  [[ -f "$PKG_DIR/CMakeLists.txt" ]] || { err "缺少 $PKG_DIR/CMakeLists.txt"; return 1; }

  local build_log="$RUN_DIR/build.log"
  local jobs
  jobs="${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
  local built
  local build_args=()
  if built="$(package_gateway_bin)" && { binary_missing_libs "$built" || binary_rpath_stale "$built" ||
      ! has_log_protocol "$built"; }; then
    # 旧对象可能比拷入的源码还新，强制重新编译该目标及其依赖。
    build_args+=(--clean-first)
  fi

  # CMakeCache 里是绝对路径。build/ 从另一台机器/另一个路径拷来时，复用旧缓存
  # 会去链接本机不存在的带版本号的库（典型报错：没有规则可制作目标
  # “/usr/lib/x86_64-linux-gnu/libyaml-cpp.so.0.5.2”）。属于旧路径就先清掉。
  local cmake_args=()
  if [[ -f "$build_dir/CMakeCache.txt" ]]; then
    local cache_home=""
    cache_home="$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "$build_dir/CMakeCache.txt" | head -n 1)"
    if [[ -n "$cache_home" && "$cache_home" != "$PKG_DIR" ]]; then
      warn "build/ 的 CMakeCache 属于旧路径，保留原目录并重新配置"
      mv -- "$build_dir" "$build_dir.previous.$$" || return 1
    fi
    # 旧版把这个开关定义为 BOOL=ON 并默认强制开启；升级后改为 AUTO，由 CMake
    # 按感知消息包是否齐全自动决定，避免旧缓存继续强制开启导致编译失败。
    if [[ -f "$build_dir/CMakeCache.txt" ]] &&
       grep -q '^WBGW_ENABLE_PERCEPTION_BRIDGE:BOOL=ON$' "$build_dir/CMakeCache.txt"; then
      warn "检测到旧版 WBGW_ENABLE_PERCEPTION_BRIDGE=ON 缓存，改为 AUTO 重新检测"
      cmake_args+=(-U WBGW_ENABLE_PERCEPTION_BRIDGE "-DWBGW_ENABLE_PERCEPTION_BRIDGE:STRING=AUTO")
    fi
  fi

  if [[ -n "${WBGW_ENABLE_PERCEPTION_BRIDGE:-}" ]]; then
    cmake_args+=("-DWBGW_ENABLE_PERCEPTION_BRIDGE:STRING=$WBGW_ENABLE_PERCEPTION_BRIDGE")
  fi
  say "  编译到 $build_dir（无需 catkin 工作区，不污染 devel）"
  : > "$build_log"
  local attempt
  for attempt in 1 2; do
    if [[ "$attempt" == "2" ]]; then
      warn "检测到失效的构建缓存，保留原目录并重试一次"
      mv -- "$build_dir" "$build_dir.retry.$$" || return 1
      : > "$build_log"
    fi
    if ! cmake -S "$PKG_DIR" -B "$build_dir" ${cmake_args[@]+"${cmake_args[@]}"} >> "$build_log" 2>&1; then
      break
    fi
    if cmake --build "$build_dir" --target "$BIN_NAME" --parallel "$jobs" "${build_args[@]}" >> "$build_log" 2>&1; then
      built="$(package_gateway_bin)" || { err "编译完成但 $build_dir 中缺少 $BIN_NAME"; return 1; }
      if ! has_log_protocol "$built"; then
        err "新程序缺少车体日志服务或 SQLite 在线快照支持，请检查源码和 $build_log"
        return 1
      fi
      ok "编译完成：$built"
      return 0
    fi
    # 旧缓存引用了已不在本机的绝对库路径时，make 只会报“没有规则可制作目标”；
    # 清掉缓存后 fresh configure 会解析到本机实际的库路径。
    if [[ "$attempt" == "1" ]] && grep -qE 'No rule to make target|没有规则可制作目标' "$build_log"; then
      continue
    fi
    break
  done

  err "编译失败，见 $build_log"
  grep -m5 "error:" "$build_log" || tail -n 15 "$build_log"
  return 1
}

# ---------------------------------------------------------------- install --
do_install() {
  local bindir="$HOME/.local/bin"
  local link="$bindir/gw"
  mkdir -p "$bindir"
  ln -sf "$HERE/windows_bus_gateway_ctl.sh" "$link"
  ok "已创建 $link → windows_bus_gateway_ctl.sh"
  case ":$PATH:" in
    *":$bindir:"*) ok "PATH 已包含 $bindir，现在可以直接用：gw" ;;
    *)
      warn "$bindir 不在 PATH 里，加一次即可（写进 ~/.bashrc）："
      say "     echo 'export PATH=\"\$HOME/.local/bin:\$PATH\"' >> ~/.bashrc && source ~/.bashrc"
      ;;
  esac
  say ""
  say "之后日常用法："
  say "  gw            # 启动（没编译会自动编译）"
  say "  gw status     # 看监听与客户端数"
  say "  gw logs -f    # 跟日志"
  say "  gw stop"
  return 0
}

# 所有启动入口都使用同一个已验证的程序。重启时先构建，再停止原进程。
prepare_gateway() {
  if ! GATEWAY_BIN="$(gateway_bin)" || gateway_outdated "$GATEWAY_BIN" ||
      binary_missing_libs "$GATEWAY_BIN" || binary_rpath_stale "$GATEWAY_BIN"; then
    warn "网关程序缺失、版本过旧或依赖失效，重新编译（当前：${GATEWAY_BIN:-无}）"
    do_build || return 1
    GATEWAY_BIN="$(package_gateway_bin)" || return 1
  fi
  if binary_missing_libs "$GATEWAY_BIN"; then
    err "可执行仍缺少动态库："
    ldd "$GATEWAY_BIN" 2>/dev/null | grep "not found" | sed 's/^/     /' || true
    err "请确认 third_party/hp-socket 存在（./tools/vendor_hp_socket.sh --from <SDK目录>）"
    return 1
  fi
  say "  网关程序：$GATEWAY_BIN"
}

do_start() {
  info "启动 $PKG_NAME"
  load_env || return 1

  local port conf
  port="$(port_of)"
  conf="$(config_path)"
  if [[ "$cmd" != restart ]] && port_listening "$port"; then
    ok "TCP $port 已在监听，无需重复启动"
    do_status
    show_client_hint "$port"
    return 0
  fi
  prepare_gateway || return 1
  if [[ "$cmd" == restart ]]; then
    if port_listening "$port" && ! pid_alive "$GW_PID_FILE"; then
      err "TCP $port 由其他进程监听，请使用原启动方式重启网关"
      return 1
    fi
    do_stop || return 1
  fi
  if pid_alive "$GW_PID_FILE"; then
    warn "pid 文件指向存活进程 $(cat "$GW_PID_FILE")，但端口未监听；先 stop 再 start"
    return 1
  fi

  start_roscore_if_needed || return 1

  say "  启动网关（日志 $LOG）"
  local args=()
  [[ -n "$conf" ]] && args+=("_bus_config:=$conf")
  : >"$LOG"
  setsid "$GATEWAY_BIN" "${args[@]}" >>"$LOG" 2>&1 &
  printf '%s' "$!" >"$GW_PID_FILE"

  if wait_for 20 port_listening "$port"; then
    ok "网关已监听 TCP $port（pid=$(cat "$GW_PID_FILE")）"
  else
    err "20 s 内端口 $port 未监听，最后 20 行日志："
    tail -n 20 "$LOG" 2>/dev/null
    return 1
  fi
  show_client_hint "$port"
  return 0
}

# 启动后只给两条最需要的信息：Windows 连什么、怎么确认连上了。
# 多网卡时优先用 bus.self_ip；没配就列出全部候选，不再只猜第一个地址。
show_client_hint() {
  local port="$1" bind self_ip local_ips iface addr found=0
  bind="$(bind_of)"
  self_ip="$(self_ip_of)"
  local_ips="$(local_ipv4s)"
  say ""
  if [[ "$bind" == "127.0.0.1" || "$bind" == "localhost" ]]; then
    warn "网关监听在回环地址 $bind:$port，Windows 无法连接；请把 bus.bind 改成 0.0.0.0 或网卡地址"
  fi
  if [[ -n "$self_ip" ]]; then
    if [[ -n "$local_ips" ]] && ! ip_is_local "$self_ip"; then
      warn "bus.self_ip=$self_ip 不是本机当前地址（DHCP 未就绪？），Windows 可能连不上"
    fi
    if is_ipv4 "$bind" &&
      [[ "$bind" != "0.0.0.0" && "$bind" != "::" && "$self_ip" != "$bind" ]]; then
      warn "bus.bind=$bind 与 bus.self_ip=$self_ip 不是同一块网卡：Windows 连 self_ip 会超时"
    fi
    ok "Windows 端连接：ant_ui.exe --connect $self_ip:$port（bus.self_ip）"
  elif [[ "$bind" == "0.0.0.0" || "$bind" == "::" ]]; then
    while read -r iface addr; do
      [[ -n "$addr" ]] || continue
      found=1
      if [[ "$iface" == "-" ]]; then
        ok "Windows 端连接：ant_ui.exe --connect $addr:$port"
      else
        ok "Windows 端连接：ant_ui.exe --connect $addr:$port（$iface）"
      fi
    done < <(printf '%s\n' "$local_ips")
    if [[ $found -eq 0 ]]; then
      ok "Windows 端连接：ant_ui.exe --connect <车体IP>:$port"
      warn "没枚举到本机 IPv4；确认网卡已起，或直接写 bus.self_ip"
    else
      say "     多网卡时可用 bus.yaml 的 bus.self_ip 固定给 Windows 的地址"
    fi
  elif is_ipv4 "$bind"; then
    ok "Windows 端连接：ant_ui.exe --connect $bind:$port（bus.bind）"
  else
    ok "Windows 端连接：ant_ui.exe --connect $bind:$port"
  fi
  say "     确认：本机再执行一次本脚本（不带参数）看「已连客户端」是否变 1"
}

# -------------------------------------------------------------------- stop --
do_stop() {
  info "停止 $PKG_NAME"
  if pid_alive "$GW_PID_FILE"; then
    local pid
    pid="$(cat "$GW_PID_FILE")"
    kill "$pid" 2>/dev/null && say "  已发送 TERM（pid=$pid）"
    for _ in $(seq 1 30); do
      kill -0 "$pid" 2>/dev/null || break
      sleep 0.1
    done
    if kill -0 "$pid" 2>/dev/null; then
      kill -9 "$pid" 2>/dev/null
      warn "未在 3 s 内退出，已强杀"
    fi
  else
    say "  没有本脚本启动的网关在跑"
  fi
  rm -f "$GW_PID_FILE"

  if [[ "$cmd" == restart ]]; then
    say "  重启网关时复用 roscore"
  elif [[ -f "$RCORE_OWNED_FILE" ]]; then
    if pid_alive "$RCORE_PID_FILE"; then
      local rpid
      rpid="$(cat "$RCORE_PID_FILE")"
      kill "$rpid" 2>/dev/null && say "  已停止本脚本启动的 roscore（pid=$rpid）"
    fi
    rm -f "$RCORE_PID_FILE" "$RCORE_OWNED_FILE"
  else
    say "  roscore 不是本脚本启动的，保持运行"
  fi
  ok "已停止"
  return 0
}

# ------------------------------------------------------------------ status --
# 向监听中的进程查询，避免将磁盘上的新配置误报为当前运行状态。
show_vehicle_log_status() {
  local address="$1" port="$2" state
  command -v python3 >/dev/null 2>&1 || return 0
  case "$address" in
    0.0.0.0) address=127.0.0.1 ;;
    ::) address=::1 ;;
  esac
  state="$(python3 - "$address" "$port" <<'PY'
import json
import socket
import struct
import sys

ping = json.dumps({"topic": "/ant_ui/link", "op": "ping", "msg_type": "ant_ui/Ping",
                   "content": {"seq": 1, "ts_ms": 0}}).encode()
try:
    with socket.create_connection((sys.argv[1], int(sys.argv[2])), timeout=1) as sock:
        sock.sendall(struct.pack(">2sIB9x", b"\xaa\x55", len(ping), 1) + ping)
        with sock.makefile("rb") as stream:
            magic, size, channel = struct.unpack(">2sIB9x", stream.read(16))
            if magic != b"\xaa\x55" or channel != 1 or not 0 < size <= 4 * 1024 * 1024:
                sys.exit(1)
            reply = json.loads(stream.read(size))
            if reply.get("op") != "pong":
                sys.exit(1)
            print(reply["content"].get("vehicle_log_state", "legacy"))
except (OSError, ValueError, KeyError, AttributeError, struct.error):
    sys.exit(1)
PY
  )" || state=unknown
  case "$state" in
    ready) ok "接收车体日志已就绪（vehicle_log_state=ready）" ;;
    unconfigured) warn "车体日志目录不可用，请核对 bus.log_root 和目录读取权限" ;;
    legacy) warn "当前监听的程序未报告日志能力，请核对运行程序并重新编译、重启网关" ;;
    *) warn "未能读取网关心跳，请检查 $LOG" ;;
  esac
}

do_status() {
  local port conf bound clients bind self_ip local_ips
  port="$(port_of)"
  conf="$(config_path)"
  bind="$(bind_of)"
  self_ip="$(self_ip_of)"

  say ""
  say "监听端点   : $bind:$port（TCP，协议 v2 / 16 字节头，v1 兼容）"
  if [[ -n "$self_ip" ]]; then
    say "自身 IP    : $self_ip（bus.self_ip，Windows 连这个地址）"
  else
    local_ips="$(local_ipv4s | awk '{print $NF}' | tr '\n' ' ' | sed 's/[[:space:]]*$//')"
    say "自身 IP    : 未配置（bus.self_ip）；本机可用：${local_ips:-未枚举到}"
  fi
  say "配置       : ${conf:-（未找到）}$(is_legacy_config "$conf" && printf '（旧位置，建议迁移）')"
  say "日志       : $LOG"
  if master_running; then say "ROS master : 运行中（$(master_port)）"; else say "ROS master : 未运行"; fi

  if port_listening "$port"; then
    ok "端口监听中"
    bound="$(ss -ltn 2>/dev/null | awk -v p=":$port" '$4 ~ p {print $4}' | head -1)"
    [[ -n "$bound" ]] && say "实际监听   : $bound（ss）"
    clients="$(ss -tn state established 2>/dev/null | awk -v p=":$port" '$3 ~ p || $4 ~ p' | wc -l)"
    say "已连客户端 : $clients"
    if pid_alive "$GW_PID_FILE"; then
      local pid
      pid="$(cat "$GW_PID_FILE")"
      say "网关 pid   : $pid（本脚本管理）"
      say "运行程序   : $(readlink "/proc/$pid/exe")"
      if gateway_outdated "/proc/$pid/exe"; then
        warn "运行中的网关版本过旧，请执行 bash start.sh restart"
      fi
    fi
    show_vehicle_log_status "$bind" "$port"
  else
    warn "端口未监听（用 start 启动）"
  fi
}

# -------------------------------------------------------------------- logs --
do_logs() {
  [[ -f "$LOG" ]] || { err "还没有日志：$LOG"; return 1; }
  if [[ "${1:-}" == "-f" ]]; then tail -n 50 -f "$LOG"; else tail -n "${1:-50}" "$LOG"; fi
}

# --------------------------------------------------------------------- run --
do_run() {
  load_env || return 1
  local port conf child_roscore=""
  port="$(port_of)"
  conf="$(config_path)"
  prepare_gateway || return 1

  if ! master_running; then
    say "run: 启动 roscore（端口 $(master_port)）"
    roscore -p "$(master_port)" >"$RCORE_LOG" 2>&1 &
    child_roscore=$!
    if ! wait_for 15 master_running; then
      err "roscore 起不来，见 $RCORE_LOG"
      kill "$child_roscore" 2>/dev/null
      return 1
    fi
  fi

  local args=()
  [[ -n "$conf" ]] && args+=("_bus_config:=$conf")
  say "run: 启动网关（端口 $port）"
  "$GATEWAY_BIN" "${args[@]}" &
  local gw=$!

  trap 'kill -TERM "$gw" 2>/dev/null; [[ -n "$child_roscore" ]] && kill -TERM "$child_roscore" 2>/dev/null; wait' TERM INT
  wait "$gw"
  local rc=$?
  if [[ -n "$child_roscore" ]]; then
    kill -TERM "$child_roscore" 2>/dev/null
    wait "$child_roscore" 2>/dev/null
  fi
  return $rc
}

# ------------------------------------------------------------------- 分发 --
# 不带参数 = start：日常最常用的一条命令。
case "$cmd" in
  ""|start) do_start ;;
  stop)     do_stop ;;
  restart)  do_start ;;
  status)   load_env >/dev/null 2>&1; do_status ;;
  logs)     do_logs "$@" ;;
  check)    do_check "$@" ;;
  build)    do_build ;;
  install)  do_install ;;
  run)      do_run ;;
  -h|--help|help)
    # 只取文件头的注释块（遇到第一行非注释就停），并去掉 ==== 分隔线
    awk 'NR>1 { if ($0 !~ /^#/) exit; sub(/^# ?/, ""); if ($0 ~ /^====+$/) next; print }' \
      "${BASH_SOURCE[0]}"
    ;;
  *)
    err "未知命令：$cmd（默认 start；可用 start|stop|restart|status|logs|check|build|install|run）"
    exit 2 ;;
esac
