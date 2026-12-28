#!/usr/bin/env bash
# ============================================================================
# ant_ui 一键安装（Ubuntu 笔记本，只用界面，不装 ROS）
#
#   ./install_ubuntu_laptop.sh                 # 一条命令走完：依赖 → 下载 → 构建 → 自检
#   ./install_ubuntu_laptop.sh --yes           # 全程免交互（apt 也不再询问）
#   ./install_ubuntu_laptop.sh --check         # 只做环境检查
#   ./install_ubuntu_laptop.sh --offline       # 不联网，只用本机已有的 HP-Socket
#   ./install_ubuntu_laptop.sh --sdk-dir DIR   # 指定 HP-Socket 存放/解压目录
#
# 做四件事：
#   1. 检查并安装 apt 依赖（qtbase5-dev / qtbase5-private-dev / libqt5opengl5-dev / yaml / 7z ...）
#   2. 找 HP-Socket Linux SDK；没有就自动下载并解压（gitee 优先，GitHub 兜底）
#   3. 纯 CMake 构建 ant_ui（ANT_UI_WITH_ROS=OFF，保留部署工具页）
#   4. 无界面回环自检
#
# 详细说明见 docs/安装编译使用-Ubuntu笔记本.md
# ============================================================================
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PKG_DIR="$HERE"
SETUP="$HERE/tools/setup_ubuntu_laptop.sh"

ACTION="all"
ASSUME_YES=0
OFFLINE=0
SKIP_DEPS=0
SDK_DIR="${HPSOCKET_ROOT:-$HOME/hp-socket}"
HPSOCKET=""
HP_VERSION="${HP_VERSION:-6.0.9}"
BUILD_DIR=""
JOBS="$(nproc 2>/dev/null || echo 4)"
BUILD_TESTS=1
MAP_DIR=""
EXTRA_SETUP_ARGS=()

if [[ -t 1 ]]; then
  C_RED=$'\033[31m'; C_GREEN=$'\033[32m'; C_YELLOW=$'\033[33m'; C_BLUE=$'\033[36m'; C_OFF=$'\033[0m'
else
  C_RED=""; C_GREEN=""; C_YELLOW=""; C_BLUE=""; C_OFF=""
fi

step() { printf '\n%s==> %s%s\n' "$C_BLUE" "$*" "$C_OFF"; }
info() { printf '  %s\n' "$*"; }
ok()   { printf '  %sPASS%s %s\n' "$C_GREEN" "$C_OFF" "$*"; }
bad()  { printf '  %sFAIL%s %s\n' "$C_RED" "$C_OFF" "$*"; }
warn() { printf '  %sWARN%s %s\n' "$C_YELLOW" "$C_OFF" "$*"; }

usage() {
  awk 'NR > 1 && /^#/ { sub(/^# ?/, ""); print; next } NR > 1 { exit }' "${BASH_SOURCE[0]}"
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --check)        ACTION="check" ;;
    --build)        ACTION="build" ;;
    --selftest)     ACTION="selftest" ;;
    --yes|-y)       ASSUME_YES=1 ;;
    --offline)      OFFLINE=1 ;;
    --skip-deps)    SKIP_DEPS=1 ;;
    --sdk-dir)      SDK_DIR="${2:?--sdk-dir 需要目录}"; shift ;;
    --hpsocket)     HPSOCKET="${2:?--hpsocket 需要目录}"; shift ;;
    --hp-version)   HP_VERSION="${2:?--hp-version 需要版本号}"; shift ;;
    --build-dir)    BUILD_DIR="${2:?--build-dir 需要目录}"; shift ;;
    --jobs)         JOBS="${2:?--jobs 需要数字}"; shift ;;
    --map)          MAP_DIR="${2:?--map 需要目录}"; shift ;;
    --no-tests)     BUILD_TESTS=0 ;;
    -h|--help)      usage; exit 0 ;;
    *) echo "未知参数：$1（--help 查看用法）" >&2; exit 2 ;;
  esac
  shift
done

if [[ ! -x "$SETUP" ]]; then
  bad "缺少 $SETUP（本脚本依赖它完成检查/构建/自检）"
  exit 1
fi

have_sudo() { command -v sudo >/dev/null 2>&1; }

# 需要 sudo 时：--yes 直接跑；否则交互终端里问一次；非交互则只打印命令。
run_sudo() {
  if [[ $EUID -eq 0 ]]; then
    "$@"
    return
  fi
  if ! have_sudo; then
    bad "需要 root 权限但找不到 sudo，请手动执行：sudo $*"
    return 1
  fi
  # 免密 sudo（或已在 sudo 会话内）直接执行
  if sudo -n true 2>/dev/null; then
    sudo "$@"
    return
  fi
  if [[ -t 0 ]]; then
    info "即将执行：sudo $*"
    read -r -p "  继续？[Y/n] " reply
    case "${reply:-y}" in
      [yY]*) sudo "$@" ;;
      *) warn "已跳过：sudo $*"; return 1 ;;
    esac
    return
  fi
  warn "当前没有终端也没有免密 sudo，未执行：sudo $*"
  return 1
}

pkg_installed() {
  [[ "$(dpkg-query -W -f='${Status}' "$1" 2>/dev/null || true)" == *"install ok installed"* ]]
}

# ---------------------------------------------------------------- 1. 依赖 --
ensure_apt() {
  # qtbase5-private-dev：QZipReader/QZipWriter 在 QtGui 私有头里，zip_archive 模块需要。
  local pkgs=(build-essential cmake pkg-config
              qtbase5-dev qtbase5-private-dev libqt5opengl5-dev libx11-dev
              libyaml-cpp-dev libyaml-dev
              libgtest-dev ffmpeg p7zip-full)
  local missing=() p
  for p in "${pkgs[@]}"; do
    pkg_installed "$p" || missing+=("$p")
  done

  if ((${#missing[@]} == 0)); then
    ok "apt 依赖齐全"
    return 0
  fi

  info "缺少：${missing[*]}"
  if ((SKIP_DEPS)); then
    warn "按 --skip-deps 跳过安装；构建可能失败"
    return 0
  fi
  if ! run_sudo apt-get update; then
    warn "apt-get update 未完成，继续尝试安装"
  fi
  run_sudo apt-get install -y "${missing[@]}" || {
    bad "apt 安装未完成"
    info "手动执行： sudo apt install -y ${missing[*]}"
    return 1
  }
  ok "apt 依赖安装完成"
}

# ------------------------------------------------------------ 2. HP-Socket --
resolve_existing_sdk() {
  local args=(--print-hpsocket)
  [[ -n "$HPSOCKET" ]] && args+=(--hpsocket "$HPSOCKET")
  local found
  if found="$("$SETUP" "${args[@]}" 2>/dev/null)" && [[ -n "$found" ]]; then
    HPSOCKET="$found"
    return 0
  fi
  return 1
}

sdk_asset() {
  case "$(uname -m)" in
    x86_64|amd64)  printf 'lib-linux\n' ;;
    aarch64|arm64) printf 'lib-arm-raspberry\n' ;;
    *)             printf 'lib-linux\n' ;;
  esac
}

download_sdk() {
  local asset url list=() tmp
  asset="$(sdk_asset)"
  local file="hp-socket-${HP_VERSION}-${asset}.7z"

  list=(
    "https://gitee.com/ldcsaa/hp-socket/releases/download/v${HP_VERSION}/${file}"
    "https://github.com/ldcsaa/HP-Socket/releases/download/v${HP_VERSION}/${file}"
  )

  mkdir -p "$SDK_DIR"
  tmp="$SDK_DIR/$file"

  if [[ -s "$tmp" ]]; then
    ok "已有压缩包，跳过下载：$tmp" >&2
    printf '%s\n' "$tmp"
    return 0
  fi
  if ! command -v curl >/dev/null 2>&1 && ! command -v wget >/dev/null 2>&1; then
    bad "需要 curl 或 wget 下载 SDK" >&2
    return 1
  fi

  for url in "${list[@]}"; do
    info "下载：$url" >&2
    if command -v curl >/dev/null 2>&1; then
      curl -fL --retry 3 --connect-timeout 15 --max-time 900 -o "$tmp.part" "$url" && mv "$tmp.part" "$tmp" && {
        ok "下载完成（$(du -h "$tmp" | cut -f1)）" >&2; printf '%s\n' "$tmp"; return 0; }
    else
      wget -O "$tmp.part" --timeout=60 --tries=3 "$url" && mv "$tmp.part" "$tmp" && {
        ok "下载完成（$(du -h "$tmp" | cut -f1)）" >&2; printf '%s\n' "$tmp"; return 0; }
    fi
    rm -f "$tmp.part"
    warn "该源失败，换下一个" >&2
  done
  return 1
}

# 解压 7z：优先系统工具；没有就用 apt-get download 把 p7zip 解到用户目录
# （不需要 sudo，和 setup_mingw_toolchain.sh 取 .deb 的做法一致），最后才用 py7zr。
extract_with_p7zip_deb() {
  local archive="$1" tools="$HOME/.local/p7zip" tmpd deb
  tmpd="$(mktemp -d)"
  if ! (cd "$tmpd" && apt-get download p7zip-full p7zip >/dev/null 2>&1); then
    rm -rf "$tmpd"
    return 1
  fi
  mkdir -p "$tools"
  for deb in "$tmpd"/*.deb; do
    dpkg-deb -x "$deb" "$tools" || { rm -rf "$tmpd"; return 1; }
  done
  rm -rf "$tmpd"
  local bin="$tools/usr/lib/p7zip/7z"
  [[ -x "$bin" ]] || return 1
  "$bin" x -y -o"$SDK_DIR" "$archive" >/dev/null
}

extract_with_py7zr() {
  local archive="$1"
  python3 -c 'import py7zr' 2>/dev/null \
    || python3 -m pip install --user -q py7zr 2>/dev/null \
    || python3 -m pip install --user -q --break-system-packages py7zr 2>/dev/null \
    || return 1
  python3 -m py7zr x "$archive" "$SDK_DIR" >/dev/null 2>&1
}

extract_sdk() {
  local archive="$1" magic
  magic="$(head -c 6 "$archive" 2>/dev/null | od -An -tx1 | tr -d ' \n')"

  if [[ "$magic" == "377abcaf271c" ]]; then
    if command -v 7z >/dev/null 2>&1 && 7z x -y -o"$SDK_DIR" "$archive" >/dev/null; then
      :
    elif command -v 7za >/dev/null 2>&1 && 7za x -y -o"$SDK_DIR" "$archive" >/dev/null; then
      :
    elif command -v 7zr >/dev/null 2>&1 && 7zr x -y -o"$SDK_DIR" "$archive" >/dev/null; then
      :
    elif command -v bsdtar >/dev/null 2>&1 && bsdtar -xf "$archive" -C "$SDK_DIR"; then
      :
    else
      info "系统没有 7z，改用免 sudo 的方式（apt-get download p7zip）"
      if extract_with_p7zip_deb "$archive"; then
        :
      elif extract_with_py7zr "$archive"; then
        :
      else
        bad "解压失败：没有可用的 7z 解压器"
        info "手动执行任一方式后重跑："
        info "  sudo apt install -y p7zip-full"
        info "  cd \"$SDK_DIR\" && 7z x \"$archive\""
        return 1
      fi
    fi
  elif [[ "$magic" == "504b0304"* ]]; then
    command -v unzip >/dev/null 2>&1 || { bad "需要 unzip"; return 1; }
    unzip -oq "$archive" -d "$SDK_DIR"
  else
    bad "下载内容不是 7z/zip 压缩包（可能被网络拦截或返回了网页）"
    return 1
  fi
  ok "已解压到 $SDK_DIR"
}

ensure_hpsocket() {
  if resolve_existing_sdk; then
    ok "HP-Socket：$HPSOCKET"
    return 0
  fi

  if ((OFFLINE)); then
    bad "本机没有 HP-Socket，且指定了 --offline"
    "$SETUP" --check --hpsocket "$SDK_DIR" >/dev/null 2>&1 || true
    info "请手动把 Linux SDK 解压到 $SDK_DIR，或用 --hpsocket <目录> 指定"
    return 1
  fi

  local archive
  archive="$(download_sdk)" || {
    bad "HP-Socket 下载失败"
    info "手动下载后解压到 $SDK_DIR 再重跑本脚本："
    info "  https://gitee.com/ldcsaa/hp-socket/releases/tag/v${HP_VERSION}"
    return 1
  }
  extract_sdk "$archive" || return 1

  if resolve_existing_sdk; then
    ok "HP-Socket：$HPSOCKET"
    return 0
  fi
  bad "解压后仍未找到 include/hpsocket/HPSocket.h"
  "$SETUP" --print-hpsocket --hpsocket "$SDK_DIR" 2>&1 | sed 's/^/  /' || true
  return 1
}

# ---------------------------------------------------------------- 主流程 --
main() {
  echo "ant_ui 一键安装（Ubuntu 笔记本 / 不装 ROS）"
  echo "工作区：$(cd "$PKG_DIR/../.." && pwd)"

  if ! grep -qi ubuntu /etc/os-release 2>/dev/null; then
    warn "非 Ubuntu 系统，apt 依赖可能需要自行调整"
  fi

  step "1/4 系统依赖"
  if [[ "$ACTION" == "check" ]]; then
    ok "check 模式跳过 apt 安装"
  else
    ensure_apt || warn "依赖不完整，继续尝试构建"
  fi

  step "2/4 HP-Socket Linux SDK"
  if [[ "$ACTION" == "check" ]]; then
    if resolve_existing_sdk; then ok "HP-Socket：$HPSOCKET"; else
      bad "未找到 HP-Socket（--check 不下载）"
      "$SETUP" --check 2>&1 | sed -n '/== 3/,/== 4/p' | sed 's/^/  /' || true
      exit 1
    fi
  else
    ensure_hpsocket || exit 1
  fi

  # 把结果交给 setup 脚本，避免两套查找/构建逻辑漂移
  EXTRA_SETUP_ARGS=(--hpsocket "$HPSOCKET" --jobs "$JOBS")
  [[ -n "$BUILD_DIR" ]] && EXTRA_SETUP_ARGS+=(--build-dir "$BUILD_DIR")
  [[ -n "$MAP_DIR" ]] && EXTRA_SETUP_ARGS+=(--map "$MAP_DIR")
  ((BUILD_TESTS)) || EXTRA_SETUP_ARGS+=(--no-tests)

  if [[ "$ACTION" == "check" ]]; then
    step "3/4 环境检查"
    "$SETUP" --check "${EXTRA_SETUP_ARGS[@]}"
    return
  fi

  step "3/4 构建"
  "$SETUP" --build "${EXTRA_SETUP_ARGS[@]}"

  if [[ "$ACTION" == "build" ]]; then
    return
  fi

  step "4/4 自检"
  "$SETUP" --selftest "${EXTRA_SETUP_ARGS[@]}"
}

main
