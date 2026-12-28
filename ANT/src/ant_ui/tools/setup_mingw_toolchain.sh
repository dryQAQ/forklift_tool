#!/usr/bin/env bash
# ============================================================================
# 准备 MinGW 交叉编译环境（全部装在用户目录，不需要 sudo）
#
#   ./tools/setup_mingw_toolchain.sh --check    # 只检查，不安装
#   ./tools/setup_mingw_toolchain.sh            # 安装缺失的部分
#
# 装四样东西（与 README 6.1 一致）：
#   1) MinGW-w64 交叉编译器   → ~/toolchains/mingw64
#      （apt download + dpkg-deb -x，避免 sudo 与污染系统）
#   2) Qt5 for Windows (MinGW) → ~/QtWin/5.12.8/mingw73_64（aqtinstall，只取 qtbase）
#   3) HP-Socket Windows SDK   → ~/sdk/hp-socket-win
#   4) yaml-cpp / libyaml      → ~/sdk/yaml-cpp-win、~/sdk/libyaml-win（源码交叉编译）
#
# 版本必须与宿主机的 moc 一致：ant_ui 用宿主 moc 生成代码，Qt 版本不一致会
# 在运行期出现 vtable/metaobject 不匹配。脚本末尾会核对版本。
# ============================================================================
set -uo pipefail

MINGW_PREFIX="${MINGW_PREFIX:-$HOME/toolchains/mingw64/usr}"
QT_VERSION="${QT_VERSION:-5.12.8}"
QT_WIN="${QT_WIN:-$HOME/QtWin/$QT_VERSION/mingw73_64}"
HPSOCKET_ROOT="${HPSOCKET_ROOT:-$HOME/sdk/hp-socket-win}"
YAML_CPP_ROOT="${YAML_CPP_ROOT:-$HOME/sdk/yaml-cpp-win}"
LIBYAML_ROOT="${LIBYAML_ROOT:-$HOME/sdk/libyaml-win}"

check_only=0
for arg in "$@"; do
  case "$arg" in
    --check) check_only=1 ;;
    -h|--help) sed -n '2,20p' "$0"; exit 0 ;;
  esac
done

pass=0; fail=0; missing=()
ok()  { printf '  \033[32mOK\033[0m   %s\n' "$1"; pass=$((pass+1)); }
bad() { printf '  \033[31mMISS\033[0m %s\n' "$1"; fail=$((fail+1)); missing+=("$1"); }
note(){ printf '  \033[33mNOTE\033[0m %s\n' "$1"; }

echo "== 1. MinGW-w64 交叉编译器"
if [[ -x "$MINGW_PREFIX/bin/x86_64-w64-mingw32-g++" || -x "$MINGW_PREFIX/bin/x86_64-w64-mingw32-g++-posix" ]]; then
  ok "编译器：$MINGW_PREFIX/bin"
else
  bad "编译器缺失（期望 $MINGW_PREFIX/bin/x86_64-w64-mingw32-g++）"
  if [[ $check_only -eq 0 ]]; then
    echo "     → 安装：apt-get download g++-mingw-w64-x86-64 && dpkg-deb -x *.deb ~/toolchains/mingw64"
  fi
fi

echo "== 2. Qt5 for Windows（MinGW 版）"
if [[ -f "$QT_WIN/lib/cmake/Qt5/Qt5Config.cmake" ]]; then
  ok "Qt5：$QT_WIN"
  if [[ $check_only -eq 0 ]]; then
    host_moc_ver=$(moc -v 2>&1 | grep -oE '[0-9]+\.[0-9]+\.[0-9]+' | head -1)
    if [[ -n "$host_moc_ver" && "$host_moc_ver" != "$QT_VERSION" ]]; then
      note "宿主机 moc 版本 $host_moc_ver ≠ 目标 Qt $QT_VERSION；交叉编译会用到宿主 moc，"
      note "请安装同版本 qtbase5-dev，否则运行期可能 metaobject 不匹配。"
    elif [[ -n "$host_moc_ver" ]]; then
      ok "宿主 moc 版本一致：$host_moc_ver"
    else
      note "未找到宿主 moc（apt install qtbase5-dev qtbase5-dev-tools）"
    fi
  fi
else
  bad "Qt5 缺失（期望 $QT_WIN）"
  if [[ $check_only -eq 0 ]]; then
    echo "     → pip install aqtinstall && aqt install-qt windows desktop $QT_VERSION win64_mingw73 -O ~/QtWin"
  fi
fi

echo "== 3. HP-Socket Windows SDK"
if compgen -G "$HPSOCKET_ROOT/include/hpsocket/*.h" >/dev/null; then
  ok "HP-Socket：$HPSOCKET_ROOT"
  compgen -G "$HPSOCKET_ROOT/**/HPSocket4C.lib" >/dev/null || \
    compgen -G "$HPSOCKET_ROOT/lib/HPSocket4C.lib" >/dev/null || \
    note "未见 HPSocket4C.lib，确认 x64 版本已解压"
else
  bad "HP-Socket 缺失（期望 $HPSOCKET_ROOT/include/hpsocket）"
fi

echo "== 4. yaml-cpp / libyaml（工具的信号配置与 YAML 编辑用）"
[[ -f "$YAML_CPP_ROOT/include/yaml-cpp/yaml.h" ]] && ok "yaml-cpp：$YAML_CPP_ROOT" || \
  bad "yaml-cpp 缺失（期望 $YAML_CPP_ROOT/include/yaml-cpp/yaml.h）"
[[ -f "$LIBYAML_ROOT/include/yaml.h" ]] && ok "libyaml：$LIBYAML_ROOT" || \
  bad "libyaml 缺失（期望 $LIBYAML_ROOT/include/yaml.h）"
if [[ $check_only -eq 0 && ( ! -f "$YAML_CPP_ROOT/lib/libyaml-cpp.a" || ! -f "$LIBYAML_ROOT/lib/libyaml.a" ) ]]; then
  note "两者都可用源码交叉编译（见 docs/Windows部署与验收.md §2）"
fi

echo
echo "汇总：ok=$pass miss=$fail"
if [[ $fail -gt 0 ]]; then
  echo "缺失项："
  printf '  - %s\n' "${missing[@]}"
  exit 1
fi
echo "环境就绪：可以运行 ./tools/build_mingw_cross.sh"
