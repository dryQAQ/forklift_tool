/**
 * @file time.h
 * @brief 最小 ros::Time / ros::Duration（无 ROS 构建用）
 *
 * 只实现工具业务层与 Marker 生成实际用到的能力：
 *   - 构造、fromSec、toSec、isZero、now
 *   - 相减得到 Duration，比较
 *
 * **刻意不提供** NodeHandle / init / spin / param 等运行时入口：
 * 一旦某个文件真的需要 ROS 运行时，编译期就会失败，而不是静默跑错语义。
 */
#ifndef ANT_UI_COMPAT_ROS_TIME_H
#define ANT_UI_COMPAT_ROS_TIME_H

#include <chrono>
#include <cstdint>

namespace ros
{

struct Duration
{
  std::int32_t sec{0};
  std::int32_t nsec{0};

  Duration() = default;
  Duration(std::int32_t s, std::int32_t ns) : sec(s), nsec(ns) {}
  /** 整数秒构造（工具里用 ros::Duration(0) 表示永久）。 */
  explicit Duration(int seconds) : sec(seconds), nsec(0) {}
  explicit Duration(double seconds) : sec(static_cast<std::int32_t>(seconds)), nsec(0) {}

  static Duration fromSec(double seconds)
  {
    const auto whole = static_cast<std::int32_t>(seconds);
    return Duration(whole, static_cast<std::int32_t>((seconds - whole) * 1e9));
  }

  double toSec() const { return static_cast<double>(sec) + static_cast<double>(nsec) * 1e-9; }

  bool isZero() const { return sec == 0 && nsec == 0; }
};

struct Time
{
  std::uint32_t sec{0};
  std::uint32_t nsec{0};

  Time() = default;
  Time(std::uint32_t s, std::uint32_t ns) : sec(s), nsec(ns) {}

  static Time fromSec(double seconds)
  {
    if (seconds <= 0.0)
    {
      return Time();
    }
    const auto whole = static_cast<std::uint32_t>(seconds);
    return Time(whole, static_cast<std::uint32_t>((seconds - whole) * 1e9));
  }

  static Time now()
  {
    const auto sinceEpoch = std::chrono::system_clock::now().time_since_epoch();
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(sinceEpoch).count();
    return Time(static_cast<std::uint32_t>(ns / 1000000000LL),
                static_cast<std::uint32_t>(ns % 1000000000LL));
  }

  double toSec() const { return static_cast<double>(sec) + static_cast<double>(nsec) * 1e-9; }

  bool isZero() const { return sec == 0 && nsec == 0; }

  Duration operator-(const Time& other) const
  {
    return Duration(static_cast<std::int32_t>(sec - other.sec),
                    static_cast<std::int32_t>(nsec) - static_cast<std::int32_t>(other.nsec));
  }

  bool operator==(const Time& other) const { return sec == other.sec && nsec == other.nsec; }
  bool operator!=(const Time& other) const { return !(*this == other); }
  bool operator<(const Time& other) const
  {
    return sec != other.sec ? sec < other.sec : nsec < other.nsec;
  }
};

}  // namespace ros

#endif  // ANT_UI_COMPAT_ROS_TIME_H
