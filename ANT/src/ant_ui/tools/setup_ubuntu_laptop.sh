#!/usr/bin/env bash
# ============================================================================
# Ubuntu 笔记本（只用界面，不装 ROS）构建/自检 ant_ui
#
#   ./tools/setup_ubuntu_laptop.sh --check        # 环境检查（默认）
#   ./tools/setup_ubuntu_laptop.sh --deps         # 打印 apt 安装命令
#   ./tools/setup_ubuntu_laptop.sh --deps --yes   # 真正执行 apt 安装
#   ./tools/setup_ubuntu_laptop.sh --build        # 纯 CMake 构建
#   ./tools/setup_ubuntu_laptop.sh --selftest     # 无界面回环自检
#   ./tools/setup_ubuntu_laptop.sh --all          # 检查 + 构建 + 自检
#
# 详细说明见 docs/安装编译使用-Ubuntu笔记本.md
# ============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PKG_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
WORKSPACE="$(cd "$PKG_DIR/../.." && pwd)"

ACTION="check"
BUILD_DIR="$WORKSPACE/build-ant-ui"
TOOL_ROOT="$WORKSPACE/src/forklift_nav_deploy"
HPSOCKET="${HPSOCKET_ROOT:-}"
JOBS="$(nproc 2>/dev/null || echo 4)"
BUILD_TESTS=1
ASSUME_YES=0
SELFTEST_PORT=19201
MAP_DIR=""

# qtbase5-private-dev：QZipReader/QZipWriter 在 QtGui 私有头里，zip_archive 模块需要。
APT_PACKAGES=(
  build-essential cmake pkg-config
  qtbase5-dev qtbase5-private-dev libqt5opengl5-dev libx11-dev
  libyaml-cpp-dev libyaml-dev
  libgtest-dev ffmpeg
)

if [[ -t 1 ]]; then
  C_RED=$'\033[31m'; C_GREEN=$'\033[32m'; C_YELLOW=$'\033[33m'; C_OFF=$'\033[0m'
else
  C_RED=""; C_GREEN=""; C_YELLOW=""; C_OFF=""
fi

info() { printf '  %s\n' "$*"; }
ok()   { printf '  %sPASS%s %s\n' "$C_GREEN" "$C_OFF" "$*"; }
bad()  { printf '  %sFAIL%s %s\n' "$C_RED" "$C_OFF" "$*"; }
warn() { printf '  %sWARN%s %s\n' "$C_YELLOW" "$C_OFF" "$*"; }

usage() {
  awk 'NR > 1 && /^#/ { sub(/^# ?/, ""); print; next } NR > 1 { exit }' "${BASH_SOURCE[0]}"
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --check)          ACTION="check" ;;
    --deps)           ACTION="deps" ;;
    --build)          ACTION="build" ;;
    --selftest)       ACTION="selftest" ;;
    --all)            ACTION="all" ;;
    --print-hpsocket) ACTION="print_hpsocket" ;;
    --hpsocket)       HPSOCKET="${2:?--hpsocket 需要目录}"; shift ;;
    --tool-root)      TOOL_ROOT="${2:?--tool-root 需要目录}"; shift ;;
    --build-dir)      BUILD_DIR="${2:?--build-dir 需要目录}"; shift ;;
    --jobs)           JOBS="${2:?--jobs 需要数字}"; shift ;;
    --selftest-port)  SELFTEST_PORT="${2:?--selftest-port 需要端口}"; shift ;;
    --map)            MAP_DIR="${2:?--map 需要目录}"; shift ;;
    --no-tests)       BUILD_TESTS=0 ;;
    --yes|-y)         ASSUME_YES=1 ;;
    -h|--help)        usage; exit 0 ;;
    *) echo "未知参数：$1（--help 查看用法）" >&2; exit 2 ;;
  esac
  shift
done

# 返回第一个满足条件的位置
first_existing() {
  local candidate
  for candidate in "$@"; do
    [[ -n "$candidate" && -e "$candidate" ]] && { printf '%s\n' "$candidate"; return 0; }
  done
  return 1
}

# HP-Socket Linux 包里 C API 的库可能叫 libhpsocket4c.so / .a，也可能只带 _d 调试版。
find_hpsocket_lib() {
  local root="$1"
  first_existing \
    "$root/lib/hpsocket4c/x64/libhpsocket4c.so" \
    "$root/lib/hpsocket4c/libhpsocket4c.so" \
    "$root/lib/libhpsocket4c.so" \
    "$root/lib/hpsocket4c/x64/libhpsocket4c.a" \
    "$root/lib/hpsocket4c/libhpsocket4c.a" \
    "$root/lib/libhpsocket4c.a" \
    "$root/lib/hpsocket4c/x64/libhpsocket4c_d.so" \
    "$root/lib/hpsocket4c/libhpsocket4c_d.so"
}

# 官方包解压后常多一层目录（hp-socket-6.0.9-lib-linux/include/...），
# 所以在一个候选目录下按 0~2 层展开，找到真正含 include/hpsocket 的那层。
expand_sdk_dirs() {
  local base="$1"
  [[ -d "$base" ]] || return 0
  printf '%s\n' "$base"
  local sub
  for sub in "$base"/*/; do
    [[ -d "$sub" ]] || continue
    printf '%s\n' "${sub%/}"
    local subsub
    for subsub in "$sub"*/; do
      [[ -d "$subsub" ]] || continue
      printf '%s\n' "${subsub%/}"
    done
  done
}

HP_SEARCHED=()

resolve_hpsocket() {
  local bases=() roots=() root lib
  if [[ -n "$HPSOCKET" ]]; then
    bases=("$HPSOCKET")
  else
    bases=(
      "${HPSOCKET_ROOT:-}"
      "$HOME/hp-socket"
      "$HOME/sdk/hp-socket-linux"
      "$HOME/sdk/hp-socket"
      "$HOME/sdk"
      "$PKG_DIR/third_party/hp-socket"
      "$PKG_DIR/third_party"
      "/opt/hp-socket"
      "/usr/local"
    )
  fi

  HP_SEARCHED=()
  shopt -s nullglob
  for root in "${bases[@]}"; do
    [[ -z "$root" ]] && continue
    while IFS= read -r sub; do
      roots+=("$sub")
    done < <(expand_sdk_dirs "$root")
  done
  shopt -u nullglob

  for root in "${roots[@]}"; do
    [[ -f "$root/include/hpsocket/HPSocket.h" ]] || continue
    HP_SEARCHED+=("$root")
    lib="$(find_hpsocket_lib "$root" || true)"
    if [[ -n "$lib" ]]; then
      HPSOCKET="$root"
      return 0
    fi
  done
  return 1
}

# 给出可执行的修复建议：区分「没下载」「只有 Windows SDK」「解压后多一层」「7z 未解压」。
hpsocket_hint() {
  info "查找过的目录（含其下 1~2 层子目录）："
  local checked=("${HPSOCKET:-}" "${HPSOCKET_ROOT:-}" "$HOME/hp-socket" "$HOME/sdk" \
                 "$PKG_DIR/third_party" "/opt/hp-socket")
  local base
  for base in "${checked[@]}"; do
    [[ -n "$base" ]] && info "  - $base"
  done

  if ((${#HP_SEARCHED[@]})); then
    info "以下目录有头文件但缺少 lib/hpsocket4c 的库：${HP_SEARCHED[*]}"
    info "  → 需要完整 Linux 包（lib-linux），不是只有 include 的裁剪版"
  fi

  local win_sdk="$HOME/sdk/hp-socket-win"
  if [[ -f "$win_sdk/include/hpsocket/HPSocket.h" ]]; then
    info "检测到 $win_sdk 是 Windows SDK（含 .lib/.dll），不能用于 Linux 构建"
  fi

  shopt -s nullglob
  local archive
  for archive in "$HOME"/hp-socket*.7z "$HOME"/hp-socket*.zip \
                 "$HOME"/sdk/*.7z "$HOME"/sdk/*.zip; do
    info "发现压缩包：$archive（先解压再重试）"
  done
  shopt -u nullglob

  info "Linux SDK 解压后应满足下面任一种布局（多层目录也能识别）："
  info "  <任意目录>/include/hpsocket/HPSocket.h"
  info "  <任意目录>/lib/hpsocket4c/x64/libhpsocket4c.so"
  info "修复方式：把 Linux 包解压到 ~/hp-socket，或传 --hpsocket <目录>，"
  info "          也可 export HPSOCKET_ROOT=<目录>。详见 docs/安装编译使用-Ubuntu笔记本.md 第 3 节。"
}

pkg_installed() {
  [[ "$(dpkg-query -W -f='${Status}' "$1" 2>/dev/null || true)" == *"install ok installed"* ]]
}

tool_enabled() {
  [[ -f "$TOOL_ROOT/include/forklift_nav_deploy/core/map_data.h" ]]
}

run_check() {
  local failures=0 missing_apt=()

  echo "== 1. 主机与工具链"
  if command -v cmake >/dev/null 2>&1; then
    ok "cmake $(cmake --version | head -1 | awk '{print $3}')"
  else
    bad "未安装 cmake"; missing_apt+=(cmake); failures=$((failures+1))
  fi
  for tool in g++ make; do
    if command -v "$tool" >/dev/null 2>&1; then
      ok "$tool 可用"
    else
      bad "未找到 $tool（sudo apt install build-essential）"
      missing_apt+=(build-essential); failures=$((failures+1))
    fi
  done

  echo "== 2. 系统依赖"
  local required=(build-essential qtbase5-dev qtbase5-private-dev libqt5opengl5-dev)
  local recommended=(libx11-dev)
  local optional=(libgtest-dev ffmpeg)
  if tool_enabled; then
    required+=(libyaml-cpp-dev libyaml-dev)
  else
    recommended+=(libyaml-cpp-dev libyaml-dev)
  fi

  local pkg
  for pkg in "${required[@]}"; do
    if pkg_installed "$pkg"; then
      ok "$pkg"
    else
      bad "$pkg 未安装"
      missing_apt+=("$pkg"); failures=$((failures+1))
    fi
  done
  for pkg in "${recommended[@]}"; do
    if pkg_installed "$pkg"; then
      ok "$pkg"
    else
      warn "$pkg 未安装（对应功能会降级）"
      missing_apt+=("$pkg")
    fi
  done
  for pkg in "${optional[@]}"; do
    if pkg_installed "$pkg"; then
      ok "$pkg"
    else
      warn "$pkg 未安装（测试或音频试听会不可用）"
    fi
  done

  echo "== 3. HP-Socket"
  if resolve_hpsocket; then
    ok "HP-Socket: $HPSOCKET"
    ok "库: $(find_hpsocket_lib "$HPSOCKET")"
  else
    bad "未找到可用的 HP-Socket Linux SDK"
    hpsocket_hint
    failures=$((failures+1))
  fi

  echo "== 4. 部署工具层"
  if tool_enabled; then
    ok "工具源码: $TOOL_ROOT"
    if [[ -f "$PKG_DIR/src/tool/json_editor_page.cpp" ]]; then
      ok "部署工具页源码存在"
    else
      bad "缺少 $PKG_DIR/src/tool/json_editor_page.cpp"
      failures=$((failures+1))
    fi
  else
    warn "未找到 $TOOL_ROOT/include/forklift_nav_deploy/core/map_data.h"
    info "「部署工具」页会被跳过；只编壳可忽略"
  fi

  echo "== 5. 已有构建"
  if [[ -x "$BUILD_DIR/ant_ui" ]]; then
    ok "$BUILD_DIR/ant_ui"
  else
    info "尚未构建：$BUILD_DIR"
  fi

  if ((${#missing_apt[@]})); then
    echo
    info "可用以下命令补齐（去重）："
    printf '    sudo apt install -y %s\n' "$(printf '%s\n' "${missing_apt[@]}" | awk '!seen[$0]++' | tr '\n' ' ')"
  fi

  if ((failures > 0)); then
    echo
    bad "检查未通过（$failures 项）"
    return 1
  fi
  echo
  ok "检查通过"
}

run_deps() {
  printf '将执行：\n  sudo apt-get update\n  sudo apt-get install -y %s\n' "${APT_PACKAGES[*]}"
  if ((ASSUME_YES)); then
    sudo apt-get update
    sudo apt-get install -y "${APT_PACKAGES[@]}"
  else
    info "未执行。确认后加 --yes，或直接复制上面的命令。"
  fi
}

run_build() {
  if ! resolve_hpsocket; then
    bad "未找到可用的 HP-Socket Linux SDK"
    hpsocket_hint
    return 1
  fi
  if [[ -d "$BUILD_DIR" && -f "$BUILD_DIR/CMakeCache.txt" ]]; then
    local cached
    cached="$(sed -n 's/^HPSOCKET_ROOT:PATH=//p' "$BUILD_DIR/CMakeCache.txt" | head -1)"
    if [[ -n "$cached" && "$cached" != "$HPSOCKET" ]]; then
      warn "构建缓存里的 HPSOCKET_ROOT=$cached，本次用 $HPSOCKET 覆盖"
    fi
  fi

  echo "== 配置"
  local args=(
    -S "$PKG_DIR" -B "$BUILD_DIR"
    -DCMAKE_BUILD_TYPE=Release
    -DANT_UI_WITH_ROS=OFF
    -DANT_UI_TOOL_ROOT="$TOOL_ROOT"
    -DHPSOCKET_ROOT="$HPSOCKET"
  )
  if tool_enabled; then
    args+=(-DANT_UI_WITH_TOOL=ON)
  else
    warn "未找到工具源码，按只编壳处理"
    args+=(-DANT_UI_WITH_TOOL=OFF)
  fi
  ((BUILD_TESTS)) || args+=(-DANT_UI_BUILD_TESTS=OFF)

  printf '  cmake'; printf ' %q' "${args[@]}"; printf '\n'
  cmake "${args[@]}"

  echo "== 编译（-j$JOBS）"
  cmake --build "$BUILD_DIR" -j "$JOBS"

  if [[ -x "$BUILD_DIR/ant_ui" ]]; then
    ok "产物: $BUILD_DIR/ant_ui"
  else
    bad "未生成 $BUILD_DIR/ant_ui"
    return 1
  fi
}

run_selftest() {
  local bin="$BUILD_DIR/ant_ui"
  if [[ ! -x "$bin" ]]; then
    bad "未找到 $bin，先执行 --build"
    return 1
  fi
  echo "== 自检（端口 $SELFTEST_PORT）"
  local output
  if ! output="$(QT_QPA_PLATFORM=offscreen timeout 60 "$bin" --selftest "$SELFTEST_PORT" 2>&1)"; then
    printf '%s\n' "$output"
    bad "自检进程失败（构建目录被移动过？用 ldd $bin 检查 HP-Socket）"
    return 1
  fi
  printf '  %s\n' "$output"
  if [[ "$output" == *"-> OK"* ]]; then
    ok "协议回环正常"
  else
    bad "输出中没有 '-> OK'"
    return 1
  fi
}

print_map_hint() {
  [[ -z "$MAP_DIR" ]] && return 0
  if [[ ! -d "$MAP_DIR" ]]; then
    warn "地图目录不存在：$MAP_DIR"
    return 0
  fi
  printf '\n用该地图启动：\n  %q --open-map %q\n' "$BUILD_DIR/ant_ui" "$MAP_DIR"
}

case "$ACTION" in
  check)    run_check && print_map_hint ;;
  deps)     run_deps ;;
  build)    run_build && print_map_hint ;;
  selftest) run_selftest ;;
  all)      run_check && run_build && run_selftest && print_map_hint ;;
  # 供 install_ubuntu_laptop.sh 复用查找逻辑：只输出命中的 SDK 根目录。
  print_hpsocket)
    resolve_hpsocket || { hpsocket_hint >&2; exit 1; }
    printf '%s\n' "$HPSOCKET" ;;
esac
