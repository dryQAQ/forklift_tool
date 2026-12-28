#!/usr/bin/env bash
# ============================================================================
# 交叉编译 ant_ui → Windows x64，并收集成可直接拷贝运行的目录
#
#   ./tools/build_mingw_cross.sh                 # 配置 + 编译 + 收集 + 自检
#   ./tools/build_mingw_cross.sh --clean          # 先删构建目录
#   ./tools/build_mingw_cross.sh --no-check       # 跳过导入表自检
#
# 产物：src/ant_ui/build-mingw/dist/   （整目录拷到 Windows 即可运行）
# 退出码：0 成功；1 失败（编译错误 / 缺 DLL / 缺平台插件）
# ============================================================================
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PKG_DIR="$(dirname "$HERE")"
WS="$(cd "$PKG_DIR/../.." && pwd)"

MINGW_PREFIX="${MINGW_PREFIX:-$HOME/toolchains/mingw64/usr}"
QT_WIN="${QT_WIN:-$HOME/QtWin/5.12.8/mingw73_64}"
HPSOCKET_ROOT="${HPSOCKET_ROOT:-$HOME/sdk/hp-socket-win}"
YAML_CPP_ROOT="${YAML_CPP_ROOT:-$HOME/sdk/yaml-cpp-win}"
LIBYAML_ROOT="${LIBYAML_ROOT:-$HOME/sdk/libyaml-win}"
TOOL_ROOT="${ANT_UI_TOOL_ROOT:-$WS/src/forklift_nav_deploy}"
BUILD_DIR="${ANT_UI_BUILD_DIR:-$PKG_DIR/build-mingw}"
DIST_DIR="$BUILD_DIR/dist"

clean=0; do_check=1
for arg in "$@"; do
  case "$arg" in
    --clean) clean=1 ;;
    --no-check) do_check=0 ;;
    -h|--help) sed -n '2,14p' "$0"; exit 0 ;;
  esac
done

step() { printf '\n\033[36m== %s\033[0m\n' "$1"; }
fail() { printf '\033[31mFAIL\033[0m %s\n' "$1"; exit 1; }

step "0. 前置检查"
"$HERE/setup_mingw_toolchain.sh" --check || fail "交叉编译环境不完整（见上）"

[[ $clean -eq 1 ]] && rm -rf "$BUILD_DIR" && echo "已清理 $BUILD_DIR"

step "1. 配置（CMake + MinGW 工具链）"
MINGW_PREFIX="$MINGW_PREFIX" QT_WIN="$QT_WIN" \
cmake -S "$PKG_DIR" -B "$BUILD_DIR" \
  -DCMAKE_TOOLCHAIN_FILE="$PKG_DIR/cmake/toolchain-mingw64.cmake" \
  -DCMAKE_BUILD_TYPE=Release \
  -DANT_UI_WITH_ROS=OFF \
  -DANT_UI_WITH_TOOL=ON \
  -DANT_UI_TOOL_ROOT="$TOOL_ROOT" \
  -DHPSOCKET_ROOT="$HPSOCKET_ROOT" \
  -DANT_UI_YAML_CPP_ROOT="$YAML_CPP_ROOT" \
  -DANT_UI_LIBYAML_ROOT="$LIBYAML_ROOT" \
  -DANT_UI_BUILD_TESTS=OFF \
  || fail "配置失败"

step "2. 编译"
cmake --build "$BUILD_DIR" -j"$(nproc)" || fail "编译失败"

EXE="$BUILD_DIR/ant_ui.exe"
[[ -f "$EXE" ]] || fail "没有生成 ant_ui.exe"

step "3. 收集运行库"
rm -rf "$DIST_DIR"
mkdir -p "$DIST_DIR/platforms"
cp "$EXE" "$DIST_DIR/"

copy_if_exists() { [[ -f "$1" ]] && cp -f "$1" "$DIST_DIR/"; }

# HP-Socket（exe 直接导入 HPSocket4C.dll）
for dir in "$HPSOCKET_ROOT/bin" "$HPSOCKET_ROOT/lib" "$HPSOCKET_ROOT/Lib/HPSocket4C/x64"; do
  for dll in HPSocket4C.dll hpsocket4c.dll; do
    src="$dir/$dll"
    # POST_BUILD 已经把它拷到 exe 旁，这里跳过同文件，避免 cp 报错刷屏
    if [[ -f "$src" && "$src" != "$DIST_DIR/$dll" ]]; then
      cp -f "$src" "$DIST_DIR/"
    fi
  done
done

# Qt 运行库：按 objdump 的导入表逐个取，避免手工维护清单。
OBJDUMP="$MINGW_PREFIX/bin/x86_64-w64-mingw32-objdump"
[[ -x "$OBJDUMP" ]] || OBJDUMP="$(command -v x86_64-w64-mingw32-objdump)"
[[ -x "$OBJDUMP" ]] || fail "找不到 x86_64-w64-mingw32-objdump"

mapfile -t needed < <("$OBJDUMP" -p "$EXE" | sed -n 's/^\s*DLL Name:\s*//p' | sort -u)

QT_BIN="$QT_WIN/bin"
MINGW_BIN="$MINGW_PREFIX/bin"
# 线程模型要和链接时用的编译器一致：同版本 MinGW 常同时提供
# lib/gcc/.../9.3-posix 与 /9.3-win32 两份运行时，拿错会破坏 std::thread。
if [[ -x "$MINGW_BIN/x86_64-w64-mingw32-g++-posix" ]]; then
  MINGW_FLAVOR="posix"
elif [[ -x "$MINGW_BIN/x86_64-w64-mingw32-g++-win32" ]]; then
  MINGW_FLAVOR="win32"
else
  MINGW_FLAVOR=""
fi

# MinGW 运行时 DLL 的实际位置（某些发行版放在 lib 或 lib/gcc 下）。
# 优先返回路径里带当前线程模型的那一份。
_mingw_runtime_dir() {
  local matches best=""
  mapfile -t matches < <(find "$MINGW_PREFIX" -name "$1" -print 2>/dev/null)
  [[ ${#matches[@]} -eq 0 ]] && return 0
  if [[ -n "$MINGW_FLAVOR" ]]; then
    for m in "${matches[@]}"; do
      if [[ "$m" == *"-$MINGW_FLAVOR"* || "$m" == *"/$MINGW_FLAVOR/"* ]]; then best="$m"; break; fi
    done
  fi
  [[ -z "$best" ]] && best="${matches[0]}"
  dirname "$best"
}
MINGW_RUNTIME_DIRS=("$MINGW_BIN")
for _dll in libwinpthread-1.dll libstdc++-6.dll libgcc_s_seh-1.dll; do
  _dir="$(_mingw_runtime_dir "$_dll")"
  [[ -n "$_dir" ]] && MINGW_RUNTIME_DIRS+=("$_dir")
done
# 去重（某些发行版把三者放在同一目录）
_uniq=()
for _dir in "${MINGW_RUNTIME_DIRS[@]}"; do
  [[ -z "$_dir" ]] && continue
  _seen=0
  for _have in "${_uniq[@]}"; do [[ "$_have" == "$_dir" ]] && _seen=1 && break; done
  [[ $_seen -eq 0 ]] && _uniq+=("$_dir")
done
MINGW_RUNTIME_DIRS=("${_uniq[@]}")

# Windows 自带 DLL：不需要随包，也不参与"缺失"判定。
# 注意大小写：PE 导入表里常见大写（OLE32.dll），统一转小写再比较。
is_system_dll() {
  local name
  name="$(printf '%s' "$1" | tr '[:upper:]' '[:lower:]')"
  case "$name" in
    kernel32.dll|user32.dll|gdi32.dll|shell32.dll|advapi32.dll|ws2_32.dll|ole32.dll|\
    oleaut32.dll|comdlg32.dll|imm32.dll|winmm.dll|version.dll|msvcrt.dll|ntdll.dll|\
    shlwapi.dll|mpr.dll|netapi32.dll|userenv.dll|crypt32.dll|dnsapi.dll|iphlpapi.dll|\
    dwmapi.dll|uxtheme.dll|comctl32.dll|setupapi.dll|bcrypt.dll|rpcrt4.dll|secur32.dll|\
    normaliz.dll|gdiplus.dll|msimg32.dll|psapi.dll|dbghelp.dll|powrprof.dll|winspool.drv|\
    api-ms-win-*.dll|ext-ms-*.dll)
      return 0 ;;
  esac
  return 1
}

# 取一个依赖：系统 DLL 视为已满足；否则从 Qt / MinGW 目录复制到 dist。
copy_dependency() {
  local dep="$1" dir
  is_system_dll "$dep" && return 0
  [[ -f "$DIST_DIR/$dep" ]] && return 0
  for dir in "$QT_BIN" "${MINGW_RUNTIME_DIRS[@]}"; do
    if [[ -n "$dir" && -f "$dir/$dep" ]]; then
      cp -f "$dir/$dep" "$DIST_DIR/"
      echo "  + $dep"
      return 0
    fi
  done
  return 1
}

for dll in "${needed[@]}"; do
  [[ -z "$dll" ]] && continue
  if ! copy_dependency "$dll"; then
    echo "  缺少 $dll（在 $QT_BIN 与 $MINGW_PREFIX 下都没找到）"
  fi
done

# 传递依赖：Qt 的 DLL 自己也依赖 MinGW 运行时（libstdc++-6.dll、libgcc_s_seh-1.dll）。
# 只按 exe 的导入表收集会漏掉它们，真机表现为"缺 libstdc++-6.dll"。
# 迭代到不再新增为止（最多 5 轮，防止异常输入导致死循环）。
for _round in 1 2 3 4 5; do
  _added=0
  for _file in "$DIST_DIR"/*.dll; do
    [[ -f "$_file" ]] || continue
    while read -r dep; do
      [[ -z "$dep" ]] && continue
      if copy_dependency "$dep"; then _added=1; fi
    done < <("$OBJDUMP" -p "$_file" | sed -n 's/^\s*DLL Name:\s*//p' | sort -u)
  done
  [[ $_added -eq 0 ]] && break
done

# MinGW 自带的 libstdc++-6.dll 未 strip（约 27 MB）；strip 后约 1.7 MB。
# PE 的导出表不受 --strip-unneeded 影响，只去掉调试符号，Qt 仍能正常导入。
STRIP="$MINGW_PREFIX/bin/x86_64-w64-mingw32-strip"
[[ -x "$STRIP" ]] || STRIP="$(command -v x86_64-w64-mingw32-strip 2>/dev/null || true)"
if [[ -n "$STRIP" ]]; then
  for dll in libstdc++-6.dll libgcc_s_seh-1.dll; do
    if [[ -f "$DIST_DIR/$dll" ]]; then
      "$STRIP" --strip-unneeded "$DIST_DIR/$dll" 2>/dev/null || true
    fi
  done
fi

# Qt 平台插件：缺 qwindows.dll 会报 "could not find or load the Qt platform plugin"
if [[ -f "$QT_WIN/plugins/platforms/qwindows.dll" ]]; then
  cp -f "$QT_WIN/plugins/platforms/qwindows.dll" "$DIST_DIR/platforms/"
else
  fail "缺少 $QT_WIN/plugins/platforms/qwindows.dll"
fi
# 图片格式插件（导出 PNG/JPG 需要）
if [[ -d "$QT_WIN/plugins/imageformats" ]]; then
  mkdir -p "$DIST_DIR/imageformats"
  for plugin in qjpeg.dll qgif.dll qico.dll qsvg.dll; do
    [[ -f "$QT_WIN/plugins/imageformats/$plugin" ]] && \
      cp -f "$QT_WIN/plugins/imageformats/$plugin" "$DIST_DIR/imageformats/"
  done
fi

step "4. 导入表自检"
if [[ $do_check -eq 1 ]]; then
  present=$(cd "$DIST_DIR" && ls *.dll 2>/dev/null | tr 'A-Z' 'a-z')
  missing=0
  # 检查 exe 与**每个已收集 DLL**的导入：Qt 的 DLL 还依赖 libstdc++-6 等，
  # 只看 exe 会漏（旧版发布包就缺这两个 MinGW 运行时）。
  check_file() {
    local file="$1" dep
    while read -r dep; do
      [[ -z "$dep" ]] && continue
      is_system_dll "$dep" && continue
      if ! grep -qx "$(echo "$dep" | tr 'A-Z' 'a-z')" <<<"$present"; then
        echo "  缺失：$dep（被 $(basename "$file") 引用）"
        missing=$((missing+1))
      fi
    done < <("$OBJDUMP" -p "$file" | sed -n 's/^\s*DLL Name:\s*//p' | sort -u)
  }
  check_file "$DIST_DIR/ant_ui.exe"
  for _file in "$DIST_DIR"/*.dll; do
    [[ -f "$_file" ]] && check_file "$_file"
  done
  [[ $missing -eq 0 ]] || fail "$missing 个依赖 DLL 未收集"
  [[ -f "$DIST_DIR/platforms/qwindows.dll" ]] || fail "缺平台插件"
  echo "  依赖齐全（$(ls "$DIST_DIR"/*.dll | wc -l) 个 DLL + platforms/qwindows.dll）"
fi

step "完成"
du -sh "$DIST_DIR"
echo "产物目录：$DIST_DIR"
echo "下一步：./tools/package_windows.sh   # 打成 zip 并生成 Windows 一键安装脚本"
