#!/usr/bin/env bash
# ============================================================================
# 打「可移植源码包」：把 windows_bus_gateway 连同 HP-Socket 一起打包，
# 目标是拷到另一台车体（或笔记本）解压即可 cmake，不必再装 SDK。
#
#   ./tools/package_source.sh                  # -> build-src/windows_bus_gateway-src-<日期>.zip
#   VERSION=1.1.0 ./tools/package_source.sh
#   ./tools/package_source.sh --no-vendor      # 不带 HP-Socket（包更小，目标机需自备）
#
# 打包前会检查 third_party/hp-socket 是否存在；不存在时按 --from 自动找，
# 找不到就提示先跑 tools/vendor_hp_socket.sh。
# ============================================================================
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PKG_DIR="$(dirname "$HERE")"
NAME_BASE="windows_bus_gateway"
VERSION="${VERSION:-$(date +%Y%m%d)}"
NAME="${NAME_BASE}-src-${VERSION}"
OUT_DIR="$PKG_DIR/build-src"
STAGE="$OUT_DIR/$NAME"
ARCHIVE="$OUT_DIR/$NAME.zip"

vendor=1
for arg in "$@"; do
  case "$arg" in
    --no-vendor) vendor=0 ;;
    -h|--help) sed -n '2,16p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "未知参数：$arg" >&2; exit 2 ;;
  esac
done

step() { printf '\n\033[36m== %s\033[0m\n' "$1"; }
fail() { printf '\033[31mFAIL\033[0m %s\n' "$1"; exit 1; }
ok()   { printf '\033[32m  OK  %s\033[0m\n' "$1"; }

command -v zip >/dev/null 2>&1 || fail "需要 zip"
command -v rsync >/dev/null 2>&1 || fail "需要 rsync"

step "1. 检查随包依赖"
if [[ $vendor -eq 1 ]]; then
  if [[ ! -f "$PKG_DIR/third_party/hp-socket/lib/hpsocket/x64/libhpsocket.so" ]]; then
    "$HERE/vendor_hp_socket.sh" || \
      fail "包内没有 HP-Socket；先跑 tools/vendor_hp_socket.sh --from <SDK 根目录>"
  fi
  ok "third_party/hp-socket（$(du -sh "$PKG_DIR/third_party/hp-socket" | cut -f1)）"
else
  echo "  跳过 HP-Socket（--no-vendor）：目标机需要自备 SDK 并设 HPSOCKET_ROOT"
fi

step "2. 组装 $NAME"
rm -rf "$STAGE" "$ARCHIVE" "$ARCHIVE.sha256"
mkdir -p "$STAGE/$NAME_BASE"

rsync -a \
  --exclude 'build/' \
  --exclude 'build.previous.*/' \
  --exclude 'build.retry.*/' \
  --exclude 'build-src/' \
  --exclude '*.zip' \
  --exclude '*.sha256' \
  --exclude '.git/' \
  "$PKG_DIR/" "$STAGE/$NAME_BASE/"

if [[ $vendor -eq 0 ]]; then
  rm -rf "$STAGE/$NAME_BASE/third_party"
fi

# 脚本必须可执行：从别处拷来的包可能丢了 exec 位，解压后就会"权限不够"。
chmod +x "$STAGE/$NAME_BASE"/tools/*.sh "$STAGE/$NAME_BASE"/start.sh 2>/dev/null || true

step "3. 关键文件自检"
check() { [[ -e "$STAGE/$NAME_BASE/$1" ]] || fail "源码包缺少 $1"; printf '  ok  %s\n' "$1"; }
check "CMakeLists.txt"
check "package.xml"
check "config/bus.yaml"
check "launch/windows_bus_gateway.launch"
check "start.sh"
check "tools/windows_bus_gateway_ctl.sh"
check "tools/vendor_hp_socket.sh"
check "docs/网关一键启动.md"
check "include/windows_bus_gateway/bus_runtime.h"
check "include/windows_bus_gateway/vehicle_log_service.h"
check "src/vehicle_log_service.cpp"
for script in windows_bus_gateway_ctl.sh vendor_hp_socket.sh install_windows_bus_gateway_service.sh; do
  [[ -x "$STAGE/$NAME_BASE/tools/$script" ]] || fail "tools/$script 缺少可执行位"
done
[[ -x "$STAGE/$NAME_BASE/start.sh" ]] || fail "start.sh 缺少可执行位"
ok "tools/*.sh 可执行"

if [[ $vendor -eq 1 ]]; then
  check "third_party/hp-socket/include/hpsocket/HPSocket.h"
  check "third_party/hp-socket/lib/hpsocket/x64/libhpsocket.so"
fi

step "4. 打包"
( cd "$OUT_DIR" && zip -qr "$ARCHIVE" "$NAME" ) || fail "zip 失败"
( cd "$OUT_DIR" && sha256sum "$(basename "$ARCHIVE")" > "$(basename "$ARCHIVE").sha256" )

printf '\n\033[32mOK\033[0m %s（%s）\n' "$ARCHIVE" "$(du -h "$ARCHIVE" | cut -f1)"
printf '校验：%s\n' "$ARCHIVE.sha256"
echo
echo "目标机（一条命令）："
echo "  unzip $(basename "$ARCHIVE") && cd $NAME_BASE && ./start.sh"
