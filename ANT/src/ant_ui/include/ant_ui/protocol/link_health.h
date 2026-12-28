/**
 * @file link_health.h
 * @brief 链路健康：RTT、丢帧、心跳超时判定
 *
 * 纯数据 + 纯函数，不依赖 Qt 定时器，便于单测。
 * 语义见《协议v1规范.md》§5.1：客户端每 2 s 发 ping，默认连续 3 次（6 s）无 pong
 * 判为断链；窗口可通过 protocol.json 的 heartbeat 段放宽，用于高延迟/高抖动现场。
 */
#ifndef ANT_UI_PROTOCOL_LINK_HEALTH_H
#define ANT_UI_PROTOCOL_LINK_HEALTH_H

#include <cstdint>

namespace ant_ui
{
namespace protocol
{

enum class LinkState
{
  Unknown,    // 尚未收到任何 pong
  Healthy,    // 在 degraded_after_ms 内收到 pong
  Degraded,   // 超过 degraded_after_ms，但还没到 lost_after_ms
  Lost,       // 超过 lost_after_ms（默认 3 个周期）未收到
};

class LinkHealth
{
public:
  /**
   * @param pingPeriodMs 心跳周期
   * @param lostAfterMs 无 pong 判定断链的窗口；<=0 时取 3×周期
   * @param degradedAfterMs “延迟升高”窗口；<=0 时取 1.5×周期
   */
  explicit LinkHealth(int pingPeriodMs = 2000, int lostAfterMs = 0,
                      int degradedAfterMs = 0);

  /** @brief 重设周期/窗口并清空统计（加载 protocol.json 后调用）。 */
  void configure(int pingPeriodMs, int lostAfterMs = 0, int degradedAfterMs = 0);

  /** @brief 记录一次 pong；rttMs 由调用方按发送时间戳算好。 */
  void onPong(std::int64_t nowMs, std::int64_t rttMs, std::uint64_t dropped);

  /** @brief 记录一次 ping 发出（用于判定窗口与丢失计数）。 */
  void onPingSent(std::int64_t nowMs);

  /** @brief 按当前时间刷新状态（不改变已记录的统计）。 */
  LinkState stateAt(std::int64_t nowMs) const;

  std::int64_t lastRttMs() const { return lastRttMs_; }
  std::int64_t smoothedRttMs() const { return smoothedRttMs_; }
  std::int64_t minRttMs() const { return minRttMs_; }
  std::int64_t maxRttMs() const { return maxRttMs_; }
  std::int64_t jitterMs() const { return jitterMs_; }
  std::uint64_t dropped() const { return dropped_; }
  std::uint64_t pingsSent() const { return pingsSent_; }
  std::uint64_t pongs() const { return pongs_; }
  std::uint64_t missedPings() const { return missedPings_; }
  bool hasPong() const { return pongs_ > 0; }

  int pingPeriodMs() const { return pingPeriodMs_; }
  int timeoutMs() const { return lostAfterMs_; }
  int degradedAfterMs() const { return degradedAfterMs_; }

  void reset();

  /** @brief 状态的中文短标签（状态栏用）。 */
  static const char* describe(LinkState state);

private:
  int pingPeriodMs_{2000};
  int lostAfterMs_{6000};
  int degradedAfterMs_{3000};
  std::int64_t lastPongMs_{-1};
  std::int64_t lastPingMs_{-1};
  // 首个“还没被 pong 消掉”的 ping 时间：没有 pong 时用它判定 Lost。
  // 旧实现只看 lastPingMs_，而心跳每 2 s 刷新一次，导致“从不回 pong”永远判不出 Lost。
  std::int64_t firstPingMs_{-1};
  std::int64_t lastRttMs_{-1};
  std::int64_t smoothedRttMs_{-1};
  std::int64_t previousRttMs_{-1};
  std::int64_t minRttMs_{-1};
  std::int64_t maxRttMs_{-1};
  std::int64_t jitterMs_{0};
  std::uint64_t dropped_{0};
  std::uint64_t pingsSent_{0};
  std::uint64_t pongs_{0};
  std::uint64_t missedPings_{0};
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_LINK_HEALTH_H
