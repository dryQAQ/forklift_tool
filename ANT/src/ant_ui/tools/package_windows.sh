#!/usr/bin/env bash
# ============================================================================
# 打 Windows 发布包：交叉编译 → 收集 → 打包 (zip/tar.gz) → 附一键安装脚本
#
#   ./tools/package_windows.sh              # 复用已有 dist（不存在则先编译）
#   ./tools/package_windows.sh --rebuild     # 强制重新交叉编译
#   VERSION=2.3.0 ./tools/package_windows.sh # 自定义版本号（默认取日期）
#
# 产物：
#   build-mingw/ant_ui-win-x64-<version>.zip
#     ├── ant_ui.exe / HPSocket4C.dll / Qt5*.dll / libwinpthread-1.dll
#     ├── platforms/qwindows.dll
#     ├── imageformats/*.dll（PNG/JPG 导出用）
#     ├── install_ant_ui.bat        ← 双击即可安装
#     ├── install_ant_ui.ps1        ← 同上（PowerShell 版）
#     ├── 文件清单.txt              ← 转移清单（每个文件的用途）
#     └── README-Windows.txt        ← 三步上手
#
# 同时输出 <zip>.sha256 便于核对传输完整性。
# ============================================================================
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PKG_DIR="$(dirname "$HERE")"
BUILD_DIR="${ANT_UI_BUILD_DIR:-$PKG_DIR/build-mingw}"
DIST_DIR="$BUILD_DIR/dist"
VERSION="${VERSION:-$(date +%Y%m%d)}"
NAME="ant_ui-win-x64-$VERSION"
STAGE="$BUILD_DIR/$NAME"
ARCHIVE="$BUILD_DIR/$NAME.zip"

rebuild=0
for arg in "$@"; do
  case "$arg" in
    --rebuild) rebuild=1 ;;
    -h|--help) sed -n '2,20p' "$0"; exit 0 ;;
  esac
done

step() { printf '\n\033[36m== %s\033[0m\n' "$1"; }
fail() { printf '\033[31mFAIL\033[0m %s\n' "$1"; exit 1; }

if [[ $rebuild -eq 1 || ! -f "$DIST_DIR/ant_ui.exe" ]]; then
  step "交叉编译"
  "$HERE/build_mingw_cross.sh" || fail "交叉编译失败"
fi

step "组装发布目录 $NAME"
rm -rf "$STAGE" "$ARCHIVE" "$ARCHIVE.sha256"
mkdir -p "$STAGE"
cp -a "$DIST_DIR/." "$STAGE/"
# 可现场修改的统一配置（协议/显示/话题）：缺失时程序用内置默认值。
cp -f "$PKG_DIR/ant_ui.json" "$STAGE/ant_ui.json"
# 只读诊断脚本。
cp -f "$PKG_DIR/tools/link_check.ps1" "$STAGE/link_check.ps1"

# ---- 安装脚本的编码处理（这是现场最容易踩的坑）----
# · .bat 必须是纯 ASCII 且【无 BOM】：cmd 会把 BOM 当成命令的一部分而报错；
#   中文提示会因控制台代码页不同变成乱码，因此脚本内一律英文。
# · .ps1 同样保持纯 ASCII（Windows PowerShell 5.1 在中文系统上按 GBK 读取
#   无 BOM 的 .ps1，非 ASCII 字符会被解坏 → 解析失败）；为防将来加入中文，
#   这里再补一个 UTF-8 BOM（PowerShell 对 BOM 友好）。
copy_installer() {
  local src="$1" dst="$2" need_bom="$3"
  [[ -f "$src" ]] || { echo "  缺少安装脚本：$src"; exit 1; }
  # 去掉可能存在的 BOM（编辑器另存为会加）
  sed -i '1s/^ï»¿//' "$src"
  if command -v perl >/dev/null 2>&1; then
    if ! LC_ALL=C perl -ne 'exit 1 if /[^\x00-\x7f]/; END{exit 0}' "$src"; then
      echo "  [警告] $(basename "$src") 含非 ASCII 字符：某些 Windows 代码页下会乱码"
    fi
  fi
  if [[ "$need_bom" == "1" ]]; then
    { printf '\xEF\xBB\xBF'; cat "$src"; } > "$dst"
  else
    cp -f "$src" "$dst"
  fi
}

copy_installer "$PKG_DIR/packaging/windows/install_ant_ui.bat" "$STAGE/install_ant_ui.bat" 0
copy_installer "$PKG_DIR/packaging/windows/install_ant_ui.ps1" "$STAGE/install_ant_ui.ps1" 1

# 证据：BOM 状态直接影响能否运行，打包时打印出来
printf '  install_ant_ui.bat 前 3 字节：'
head -c 3 "$STAGE/install_ant_ui.bat" | xxd -p
printf '  install_ant_ui.ps1 前 3 字节：'
head -c 3 "$STAGE/install_ant_ui.ps1" | xxd -p

# ---- 转移清单（用户问的就是"需要转移哪些文件"）----
{
  echo "ant_ui Windows x64 发布包  版本 $VERSION"
  echo "生成时间：$(date '+%Y-%m-%d %H:%M:%S')"
  echo
  echo "【必须转移】—— 少一个都起不来或功能缺失"
  printf '  %-34s %-10s %s\n' "文件" "大小" "用途"
  echo "  ----------------------------------------------------------------------------"
  printf '  %-34s %-10s %s\n' "ant_ui.exe" "$(du -h "$STAGE/ant_ui.exe" | cut -f1)" "主程序（GUI，双击不弹黑框）"
  printf '  %-34s %-10s %s\n' "HPSocket4C.dll" "$(du -h "$STAGE/HPSocket4C.dll" 2>/dev/null | cut -f1)" "TCP 协议（HP-Socket C API）"
  for dll in Qt5Core.dll Qt5Gui.dll Qt5Widgets.dll Qt5Network.dll libwinpthread-1.dll; do
    [[ -f "$STAGE/$dll" ]] && printf '  %-34s %-10s %s\n' "$dll" "$(du -h "$STAGE/$dll" | cut -f1)" "Qt / MinGW 运行时"
  done
  printf '  %-34s %-10s %s\n' "platforms/qwindows.dll" "$(du -h "$STAGE/platforms/qwindows.dll" 2>/dev/null | cut -f1)" "Qt 平台插件（缺它无法建窗口）"
  echo
  echo "【建议转移】—— 少了不影响启动，但对应功能不可用"
  if [[ -d "$STAGE/imageformats" ]]; then
    for f in "$STAGE"/imageformats/*.dll; do
      [[ -f "$f" ]] && printf '  %-34s %-10s %s\n' "imageformats/$(basename "$f")" "$(du -h "$f" | cut -f1)" "导出 PNG/JPG 图片"
    done
  fi
  printf '  %-34s %-10s %s\n' "install_ant_ui.bat" "$(du -h "$STAGE/install_ant_ui.bat" | cut -f1)" "一键安装（批处理）"
  printf '  %-34s %-10s %s\n' "install_ant_ui.ps1" "$(du -h "$STAGE/install_ant_ui.ps1" | cut -f1)" "一键安装（PowerShell）"
  printf '  %-34s %-10s %s\n' "ant_ui.json" "$(du -h "$STAGE/ant_ui.json" | cut -f1)" "统一配置（protocol/display/topics 三段，带注释）"
  printf '  %-34s %-10s %s\n' "link_check.ps1" "$(du -h "$STAGE/link_check.ps1" | cut -f1)" "现场链路诊断脚本（只读，输出 link_report.txt）"
  echo
  echo "【不需要转移】"
  echo "  models/*.STL     车体模型在 Windows 端按路径选择；发布包不带（生产环境由 GlobalParam.yaml 指向）"
  echo "  地图数据(JSON)   地图是现场数据，用 ant_ui 从车体读取或本地选择目录"
  echo
  echo "【Windows 端不需要装】"
  echo "  Qt 运行库安装包、Visual C++ Redistributable、MinGW 运行时安装包"
  echo "  —— 上述 DLL 已随包提供（Qt 5.12 + MinGW 构建，无 MSVC 依赖）"
} > "$STAGE/文件清单.txt.raw"
{ printf '\xEF\xBB\xBF'; cat "$STAGE/文件清单.txt.raw"; } > "$STAGE/文件清单.txt"
rm -f "$STAGE/文件清单.txt.raw"

# ---- 三步上手 ----
{
  echo "ant_ui（Windows x64，版本 $VERSION）"
  echo
  echo "1) 解压整个文件夹（不要只复制 exe）"
  echo "2) 双击 install_ant_ui.bat（推荐）—— 默认装到 %LOCALAPPDATA%\\ant_ui 并建桌面快捷方式"
  echo "   或：install_ant_ui.bat /portable   只在当前目录生成启动脚本"
  echo "   也可用 PowerShell：powershell -ExecutionPolicy Bypass -File .\\install_ant_ui.ps1"
  echo "3) 启动后：文件 - 打开地图目录（选含 nodes.json 的文件夹）"
  echo "           连接 - 连接车体...（默认 192.168.1.100:9100）"
  echo
  echo "要求：Windows 10/11 x64 + OpenGL 3.3（近十年显卡驱动都满足）"
  echo "     没有 OpenGL 3.3 时窗口内显示降级提示，协议与地图数据功能不受影响"
  echo
  echo "排障："
  echo "  · 双击闪退 → 在该目录执行  ant_ui.exe --selftest  看协议栈是否正常"
  echo "  · 报 cannot load platform plugin → platforms\\qwindows.dll 没解压出来"
  echo "  · 报缺 Qt5*.dll → 只复制了 exe，请复制整个目录"
  echo "  · install_ant_ui.ps1 报「意外的标记」→ 脚本编码被改坏，改用 install_ant_ui.bat"
  echo "  · ping 车体平均 100–300ms → 改 ant_ui.json 的 protocol.heartbeat/protocol.file，并跑 link_check.ps1（docs/high-latency-runbook.md）"
} > "$STAGE/README-Windows.txt.raw"
{ printf '\xEF\xBB\xBF'; cat "$STAGE/README-Windows.txt.raw"; } > "$STAGE/README-Windows.txt"
rm -f "$STAGE/README-Windows.txt.raw"

step "打包"
(cd "$BUILD_DIR" && zip -qr "$NAME.zip" "$NAME") || fail "zip 打包失败"
( cd "$BUILD_DIR" && sha256sum "$NAME.zip" > "$NAME.zip.sha256" )

step "完成"
du -h "$ARCHIVE" "$ARCHIVE.sha256" | sed 's/^/  /'
echo "  解压后目录：$STAGE"
echo "  Windows 端：解压 → 双击 install_ant_ui.bat"
