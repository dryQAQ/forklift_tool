#!/usr/bin/env bash
# ============================================================================
# 把 HP-Socket 的 Linux C++ 库收进本源码包（third_party/hp-socket），
# 之后把整个目录拷到别的机器也能直接 cmake，不必再配 HPSOCKET_ROOT。
#
#   ./tools/vendor_hp_socket.sh --from ~/hp-socket          # 从已有 SDK 复制
#   ./tools/vendor_hp_socket.sh --check                     # 只检查现有 third_party
#   ./tools/vendor_hp_socket.sh --clean                     # 删除 third_party/hp-socket
#
# 需要的来源目录布局（HP-Socket 6.x Linux 包解压后就长这样）：
#   <from>/include/hpsocket/HPSocket.h
#   <from>/lib/hpsocket/x64/libhpsocket.so
#
# 注意：这里要的是 **C++ 版 libhpsocket**（CTcpServer/CTcpClient），
# 不是 ant_ui 用的 C API libhpsocket4c —— 两者不能互换。
# ============================================================================
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PKG_DIR="$(dirname "$HERE")"
DEST="$PKG_DIR/third_party/hp-socket"

info() { printf '\033[36m%s\033[0m\n' "$*"; }
ok()   { printf '\033[32m  OK  %s\033[0m\n' "$*"; }
err()  { printf '\033[31m  XX  %s\033[0m\n' "$*" >&2; }

check_dest() {
  local fail=0
  [[ -f "$DEST/include/hpsocket/HPSocket.h" ]] && \
    ok "include/hpsocket/HPSocket.h" || { err "缺 include/hpsocket/HPSocket.h"; fail=1; }
  [[ -f "$DEST/lib/hpsocket/x64/libhpsocket.so" ]] && \
    ok "lib/hpsocket/x64/libhpsocket.so（$(du -h "$DEST/lib/hpsocket/x64/libhpsocket.so" | cut -f1)）" || \
    { err "缺 lib/hpsocket/x64/libhpsocket.so"; fail=1; }
  return $fail
}

from=""
clean=0
check_only=0
while [[ $# -gt 0 ]]; do
  case "$1" in
    --from) from="${2:-}"; shift 2 ;;
    --from=*) from="${1#*=}"; shift ;;
    --check) check_only=1; shift ;;
    --clean) clean=1; shift ;;
    -h|--help) sed -n '2,20p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) err "未知参数：$1"; exit 2 ;;
  esac
done

if [[ $clean -eq 1 ]]; then
  rm -rf "$DEST"
  ok "已删除 $DEST"
  exit 0
fi

if [[ $check_only -eq 1 ]]; then
  info "检查 $DEST"
  check_dest && ok "源码包自带 HP-Socket，可直接 cmake" || {
    err "未自带；运行 ./tools/vendor_hp_socket.sh --from <HP-Socket 根目录>"; exit 1; }
  exit 0
fi

if [[ -z "$from" ]]; then
  # 自动猜：环境变量 / 常见路径
  for candidate in "${HPSOCKET_ROOT:-}" "$HOME/hp-socket" "$HOME/sdk/hp-socket" \
                   "$HOME/sdk/hp-socket-linux" /opt/hp-socket /usr/local; do
    [[ -n "$candidate" && -f "$candidate/include/hpsocket/HPSocket.h" ]] && { from="$candidate"; break; }
  done
fi

if [[ -z "$from" ]]; then
  err "没找到 HP-Socket SDK。用 --from 指定解压后的根目录，例如："
  err "  ./tools/vendor_hp_socket.sh --from ~/hp-socket"
  err "（下载 HP-Socket 6.0.9 Linux 包，解压后该目录含 include/ 与 lib/）"
  exit 1
fi
[[ -d "$from" ]] || { err "目录不存在：$from"; exit 1; }

info "来源：$from"

# 头文件：官方布局 <root>/include/hpsocket；也接受 <root>/hpsocket
inc=""
[[ -f "$from/include/hpsocket/HPSocket.h" ]] && inc="$from/include"
[[ -z "$inc" && -f "$from/hpsocket/HPSocket.h" ]] && inc="$(dirname "$from")"
if [[ -z "$inc" ]]; then
  err "在 $from 下找不到 hpsocket/HPSocket.h"
  exit 1
fi

# 库：官方布局 lib/hpsocket/x64，也接受扁平 lib/
lib=""
for candidate in "$from/lib/hpsocket/x64/libhpsocket.so" \
                 "$from/lib/x64/libhpsocket.so" \
                 "$from/lib/libhpsocket.so"; do
  [[ -f "$candidate" ]] && { lib="$candidate"; break; }
done
if [[ -z "$lib" ]]; then
  err "在 $from 下找不到 libhpsocket.so（需要 C++ 版，不是 libhpsocket4c）"
  if find "$from" -name "libhpsocket4c*" -print -quit 2>/dev/null | grep -q .; then
    err "只找到了 libhpsocket4c（C API 版）——网关用的是 C++ 版，两者不能互换"
  fi
  exit 1
fi

rm -rf "$DEST"
mkdir -p "$DEST/include" "$DEST/lib/hpsocket/x64"
cp -a "$inc/hpsocket" "$DEST/include/"
cp -a "$lib" "$DEST/lib/hpsocket/x64/"
# 可选：静态库与调试库不复制（体积大，且网关用 .so）

info "已写入 $DEST"
check_dest || exit 1
echo
ok "完成：$(du -sh "$DEST" | cut -f1)，之后可直接 cmake -S . -B build"
echo "   也可以把 $DEST 整个删掉，改用 -DHPSOCKET_ROOT=<路径>"
