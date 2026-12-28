/**
 * @file log.h
 * @brief ROS 日志宏在无 ROS 构建下的实现（ROS_INFO/ROS_WARN/...）
 *
 * 单独成头，避免 ros.h ↔ publisher.h ↔ node_handle.h 的循环包含：
 * 这个文件不依赖任何 ROS 类型。
 */
#ifndef ANT_UI_COMPAT_ROS_LOG_H
#define ANT_UI_COMPAT_ROS_LOG_H

#include <cstdarg>
#include <cstdio>
#include <iostream>
#include <mutex>

namespace ant_ui
{
namespace compat
{

inline void rosLog(const char* level, const char* format, ...)
{
  static std::mutex mutex;
  std::lock_guard<std::mutex> lock(mutex);
  std::fprintf(stderr, "[%s] ", level);
  va_list args;
  va_start(args, format);
  std::vfprintf(stderr, format, args);
  va_end(args);
  std::fputc('\n', stderr);
  std::fflush(stderr);
}

inline std::ostream& rosLogStream(const char* level)
{
  std::cerr << '[' << level << "] ";
  return std::cerr;
}

}  // namespace compat
}  // namespace ant_ui

#define ROS_INFO(...) ::ant_ui::compat::rosLog("INFO", __VA_ARGS__)
#define ROS_WARN(...) ::ant_ui::compat::rosLog("WARN", __VA_ARGS__)
#define ROS_ERROR(...) ::ant_ui::compat::rosLog("ERROR", __VA_ARGS__)
#define ROS_FATAL(...) ::ant_ui::compat::rosLog("FATAL", __VA_ARGS__)
#define ROS_DEBUG(...) ::ant_ui::compat::rosLog("DEBUG", __VA_ARGS__)

#define ROS_INFO_STREAM(args) ::ant_ui::compat::rosLogStream("INFO") << args
#define ROS_WARN_STREAM(args) ::ant_ui::compat::rosLogStream("WARN") << args
#define ROS_ERROR_STREAM(args) ::ant_ui::compat::rosLogStream("ERROR") << args
#define ROS_DEBUG_STREAM(args) ::ant_ui::compat::rosLogStream("DEBUG") << args

// 节流版本在无 ROS 环境下不节流：调试日志直接输出，避免行为差异被隐藏。
#define ROS_INFO_THROTTLE(period, ...) ROS_INFO(__VA_ARGS__)
#define ROS_WARN_THROTTLE(period, ...) ROS_WARN(__VA_ARGS__)
#define ROS_ERROR_THROTTLE(period, ...) ROS_ERROR(__VA_ARGS__)
#define ROS_DEBUG_THROTTLE(period, ...) ROS_DEBUG(__VA_ARGS__)
#define ROS_WARN_STREAM_THROTTLE(period, args) ROS_WARN_STREAM(args)
#define ROS_INFO_STREAM_THROTTLE(period, args) ROS_INFO_STREAM(args)

#endif  // ANT_UI_COMPAT_ROS_LOG_H

