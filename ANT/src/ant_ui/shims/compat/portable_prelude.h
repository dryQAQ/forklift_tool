/**
 * @file portable_prelude.h
 * @brief 用 -include 强制注入的可移植性前置头
 *
 * 工具的部分源文件依赖 GCC 隐式提供的声明（典型是 <cmath>），
 * MSVC 不提供。与其修改工具源码，不如在编译选项里统一注入。
 */
#ifndef ANT_UI_COMPAT_PORTABLE_PRELUDE_H
#define ANT_UI_COMPAT_PORTABLE_PRELUDE_H

#include <cmath>
#include <cstdint>

// windows.h 会把 DELETE / ERROR / ADD 定义为宏，而工具的枚举里有
// `EditMode::DELETE`、`Marker::DELETE`，会直接编译失败。
//
// 只在"用完再 undef"是不够的：windows.h 可能被后面的 Qt/QtGui 头再次引入
// （有 include guard，但宏已经定义过且我们 undef 了，重复 include 不会重定义——
// 前提是我们先把它拉进来）。因此这里**先包含 windows.h 再清理宏**，
// 保证之后的翻译单元里这些宏始终不存在。
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#ifdef DELETE
#undef DELETE
#endif
#ifdef ERROR
#undef ERROR
#endif
#ifdef ADD
#undef ADD
#endif
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

// GDI 的系统颜色常量（wingdi.h）会撞上工具的静态成员名
// 例如 MapCanvasWidget::COLOR_BACKGROUND。
#ifdef COLOR_BACKGROUND
#undef COLOR_BACKGROUND
#endif
#ifdef COLOR_WINDOW
#undef COLOR_WINDOW
#endif
#ifdef COLOR_WINDOWTEXT
#undef COLOR_WINDOWTEXT
#endif
#ifdef COLOR_HIGHLIGHT
#undef COLOR_HIGHLIGHT
#endif
#ifdef COLOR_GRAYTEXT
#undef COLOR_GRAYTEXT
#endif
#endif  // _WIN32

#if defined(_WIN32)
#include <sys/stat.h>
// Windows 的 struct stat 只有 st_mtime / st_ctime（秒级），
// 没有 POSIX 的 st_mtim / st_ctim（timespec）。工具用它比较文件版本，
// 秒级精度足够，这里做字段别名让同一份源码可编译。
#ifndef st_mtim
#define st_mtim st_mtime
#endif
#ifndef st_ctim
#define st_ctim st_ctime
#endif
#endif

#endif  // ANT_UI_COMPAT_PORTABLE_PRELUDE_H
