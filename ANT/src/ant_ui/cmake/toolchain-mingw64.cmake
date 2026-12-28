# ============================================================================
# MinGW-w64 交叉编译工具链（Linux 主机 → Windows x64）
#
# 全部路径都可用环境变量覆盖，默认值与 tools/setup_mingw_toolchain.sh 一致：
#   MINGW_PREFIX  ~/toolchains/mingw64/usr
#   QT_WIN        ~/QtWin/5.12.8/mingw73_64
#
# 用法：
#   cmake -S src/ant_ui -B src/ant_ui/build-mingw \
#         -DCMAKE_TOOLCHAIN_FILE=src/ant_ui/cmake/toolchain-mingw64.cmake
# 或直接跑 tools/build_mingw_cross.sh。
# ============================================================================

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

# ---- 编译器 ----
if(DEFINED ENV{MINGW_PREFIX} AND NOT "$ENV{MINGW_PREFIX}" STREQUAL "")
  set(_mingw_prefix "$ENV{MINGW_PREFIX}")
else()
  set(_mingw_prefix "$ENV{HOME}/toolchains/mingw64/usr")
endif()
file(TO_CMAKE_PATH "${_mingw_prefix}" _mingw_prefix)

# HP-Socket 的 .lib 是 COFF 导入库，MinGW 能直接链接；但需要 .lib 参与 find_library。
set(CMAKE_FIND_LIBRARY_SUFFIXES ".dll.a" ".a" ".lib")

find_program(CMAKE_C_COMPILER NAMES x86_64-w64-mingw32-gcc-posix x86_64-w64-mingw32-gcc
  HINTS "${_mingw_prefix}/bin" NO_DEFAULT_PATH)
find_program(CMAKE_CXX_COMPILER NAMES x86_64-w64-mingw32-g++-posix x86_64-w64-mingw32-g++
  HINTS "${_mingw_prefix}/bin" NO_DEFAULT_PATH)
find_program(CMAKE_RC_COMPILER NAMES x86_64-w64-mingw32-windres
  HINTS "${_mingw_prefix}/bin" NO_DEFAULT_PATH)
find_program(CMAKE_AR NAMES x86_64-w64-mingw32-ar
  HINTS "${_mingw_prefix}/bin" NO_DEFAULT_PATH)
find_program(CMAKE_RANLIB NAMES x86_64-w64-mingw32-ranlib
  HINTS "${_mingw_prefix}/bin" NO_DEFAULT_PATH)
find_program(CMAKE_STRIP NAMES x86_64-w64-mingw32-strip
  HINTS "${_mingw_prefix}/bin" NO_DEFAULT_PATH)

if(NOT CMAKE_CXX_COMPILER)
  message(FATAL_ERROR
    "找不到 MinGW 交叉编译器。先运行 tools/setup_mingw_toolchain.sh，"
    "或设置 MINGW_PREFIX 指向包含 bin/x86_64-w64-mingw32-g++ 的目录。")
endif()

# 用 posix 线程模型（Qt 需要 std::thread / pthread 语义）
set(CMAKE_C_COMPILER_TARGET x86_64-w64-mingw32)
set(CMAKE_CXX_COMPILER_TARGET x86_64-w64-mingw32)

# ---- Qt for Windows ----
if(DEFINED ENV{QT_WIN} AND NOT "$ENV{QT_WIN}" STREQUAL "")
  set(_qt_win "$ENV{QT_WIN}")
else()
  set(_qt_win "$ENV{HOME}/QtWin/5.12.8/mingw73_64")
endif()
file(TO_CMAKE_PATH "${_qt_win}" _qt_win)
list(APPEND CMAKE_PREFIX_PATH "${_qt_win}")

# Qt 包里的 moc/uic/rcc 是 Windows 可执行文件，交叉编译时由宿主机同名程序代替
# （CMakeLists.txt 里有 find_program(HOST_moc ...)）。
set(QT_HOST_PATH "${_qt_win}" CACHE PATH "Qt for Windows 安装前缀")

# ---- 只在本项目与依赖目录里找库，避免误用宿主机的 Linux 库 ----
set(CMAKE_FIND_ROOT_PATH "${_mingw_prefix}" "${_qt_win}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
