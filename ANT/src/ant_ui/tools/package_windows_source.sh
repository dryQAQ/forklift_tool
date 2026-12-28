#!/usr/bin/env bash
# ============================================================================
# 打 Windows「源码包」：ant_ui + forklift_nav_deploy + third_party
#
#   ./tools/package_windows_source.sh                # 生成源码 zip
#   VERSION=2.3.0 ./tools/package_windows_source.sh  # 自定义版本号（默认日期）
#
# 产物：
#   build-win-src/ant_ui-win-src-<version>.zip
#   build-win-src/ant_ui-win-src-<version>.zip.sha256
#
# 解压后在 Windows 10/11 x64 上用 QtCreator（Qt 5.12.8 mingw73_64）直接构建，
# 目标的运行时发布包由 tools/package_windows.sh 产出，两者互不替代。
# ============================================================================
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PKG_DIR="$(dirname "$HERE")"
WS="$(cd "$PKG_DIR/../.." && pwd)"
TOOL_DIR="$WS/src/forklift_nav_deploy"

VERSION="${VERSION:-$(date +%Y%m%d)}"
NAME="ant_ui-win-src-$VERSION"
OUT_DIR="$PKG_DIR/build-win-src"
STAGE="$OUT_DIR/$NAME"
ARCHIVE="$OUT_DIR/$NAME.zip"

step() { printf '\n\033[36m== %s\033[0m\n' "$1"; }
fail() { printf '\033[31mFAIL\033[0m %s\n' "$1"; exit 1; }

command -v rsync >/dev/null 2>&1 || fail "需要 rsync"
command -v zip >/dev/null 2>&1 || fail "需要 zip"
command -v sha256sum >/dev/null 2>&1 || fail "需要 sha256sum"

step "1. 校验随包依赖"
for f in \
  third_party/hp-socket/include/hpsocket/HPSocket4C.h \
  third_party/hp-socket/lib/HPSocket4C.lib \
  third_party/hp-socket/bin/HPSocket4C.dll \
  third_party/yaml-cpp/include/yaml-cpp/yaml.h \
  third_party/yaml-cpp/lib/libyaml-cpp.a \
  third_party/libyaml/include/yaml.h \
  third_party/libyaml/lib/libyaml.a; do
  [[ -f "$PKG_DIR/$f" ]] || fail "缺少 $f"
  printf '  ok  %s\n' "$f"
done

for f in install_ant_ui.bat; do
  [[ -f "$PKG_DIR/packaging/windows/$f" ]] || fail "缺少 packaging/windows/$f"
done

[[ -d "$TOOL_DIR/include/forklift_nav_deploy" ]] || \
  fail "缺少工具源码：$TOOL_DIR（部署工具页需要它）"

step "2. 刷新 qmake 源清单"
python3 "$PKG_DIR/tools/gen_qmake_pri.py" || fail "生成 ant_ui_tool.pri 失败"

step "3. 组装 $NAME"
rm -rf "$STAGE" "$ARCHIVE" "$ARCHIVE.sha256"
mkdir -p "$STAGE/ant_ui" "$STAGE/forklift_nav_deploy"

# ant_ui：排除构建产物与归档，避免把 Windows/Linux 的中间文件带进去
rsync -a \
  --exclude 'build-mingw/' \
  --exclude 'build-qmake/' \
  --exclude 'build-win*/' \
  --exclude 'build-win-src/' \
  --exclude '*.zip' \
  --exclude '*.sha256' \
  --exclude '.git/' \
  "$PKG_DIR/" "$STAGE/ant_ui/"

# 工具源码：同样排除构建产物
rsync -a \
  --exclude 'build/' \
  --exclude 'build-*/' \
  --exclude '*.zip' \
  --exclude '.git/' \
  "$TOOL_DIR/" "$STAGE/forklift_nav_deploy/"

cp "$PKG_DIR/docs/README-Windows-Build.md" "$STAGE/README-Windows-Build.md" || \
  fail "缺少 docs/README-Windows-Build.md"

# 文本换行保持仓库原状：.bat 已是 CRLF（cmd 对 LF 容错差），.md 用 LF 即可。

step "4. 关键文件自检"
check() { [[ -e "$STAGE/$1" ]] || fail "源码包缺少 $1"; printf '  ok  %s\n' "$1"; }
check "ant_ui/CMakeLists.txt"
check "ant_ui/ant_ui.pro"
check "ant_ui/ant_ui_tool.pri"
check "ant_ui/build_win_cmake.bat"
check "ant_ui/build_win_qmake.bat"
check "ant_ui/third_party/hp-socket/lib/HPSocket4C.lib"
check "ant_ui/third_party/yaml-cpp/lib/libyaml-cpp.a"
check "ant_ui/third_party/libyaml/lib/libyaml.a"
check "forklift_nav_deploy/include/forklift_nav_deploy/core/map_data.h"
check "README-Windows-Build.md"

step "5. 打包"
( cd "$OUT_DIR" && zip -qr "$ARCHIVE" "$NAME" ) || fail "zip 失败"
( cd "$OUT_DIR" && sha256sum "$(basename "$ARCHIVE")" > "$(basename "$ARCHIVE").sha256" )

printf '\n\033[32mOK\033[0m %s\n' "$ARCHIVE"
printf '大小：%s\n' "$(du -h "$ARCHIVE" | cut -f1)"
printf '校验：%s\n' "$ARCHIVE.sha256"
printf 'Windows 上：解压 → 用 QtCreator 打开 ant_ui/CMakeLists.txt（或 ant_ui.pro）\n'
