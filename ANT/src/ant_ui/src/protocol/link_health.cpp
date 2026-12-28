#include "ant_ui/protocol/link_health.h"

namespace ant_ui
{
namespace protocol
{

LinkHealth::LinkHealth(int pingPeriodMs, int lostAfterMs, int degradedAfterMs)
{
  configure(pingPeriodMs, lostAfterMs, degradedAfterMs);
}

void LinkHealth::configure(int pingPeriodMs, int lostAfterMs, int degradedAfterMs)
{
  pingPeriodMs_ = pingPeriodMs > 0 ? pingPeriodMs : 2000;
  lostAfterMs_ = lostAfterMs > 0 ? lostAfterMs : pingPeriodMs_ * 3;
  if (lostAfterMs_ < pingPeriodMs_)
  {
    lostAfterMs_ = pingPeriodMs_;
  }
  degradedAfterMs_ =
      degradedAfterMs > 0 ? degradedAfterMs : pingPeriodMs_ + pingPeriodMs_ / 2;
  if (degradedAfterMs_ > lostAfterMs_)
  {
    degradedAfterMs_ = lostAfterMs_;
  }
  reset();
}

void LinkHealth::onPong(std::int64_t nowMs, std::int64_t rttMs, std::uint64_t dropped)
{
  lastPongMs_ = nowMs;
  lastRttMs_ = rttMs < 0 ? 0 : rttMs;
  dropped_ = dropped;
  ++pongs_;
  // 收到回应：重新开始“无应答”窗口；下一次 ping 才会开启新窗口。
  firstPingMs_ = -1;

  if (minRttMs_ < 0 || lastRttMs_ < minRttMs_)
  {
    minRttMs_ = lastRttMs_;
  }
  if (maxRttMs_ < 0 || lastRttMs_ > maxRttMs_)
  {
    maxRttMs_ = lastRttMs_;
  }
  if (previousRttMs_ >= 0)
  {
    const std::int64_t delta = lastRttMs_ >= previousRttMs_
                                   ? lastRttMs_ - previousRttMs_
                                   : previousRttMs_ - lastRttMs_;
    // 抖动同样用指数平滑，避免单个尖峰让数字乱跳。
    jitterMs_ = (jitterMs_ * 8 + delta * 2) / 10;
  }
  previousRttMs_ = lastRttMs_;

  // RTT 指数平滑：首包直接取原值，之后 0.8 旧 + 0.2 新，避免数字抖动太厉害。
  if (smoothedRttMs_ < 0)
  {
    smoothedRttMs_ = lastRttMs_;
  }
  else
  {
    smoothedRttMs_ = (smoothedRttMs_ * 8 + lastRttMs_ * 2) / 10;
  }
}

void LinkHealth::onPingSent(std::int64_t nowMs)
{
  lastPingMs_ = nowMs;
  if (firstPingMs_ < 0)
  {
    firstPingMs_ = nowMs;
  }
  ++pingsSent_;
}

LinkState LinkHealth::stateAt(std::int64_t nowMs) const
{
  if (pongs_ == 0)
  {
    // 一个周期内还没 pong：正在建链；首个未应答 ping 超过窗口：判定丢失。
    // 注意不能用 lastPingMs_ 判定：心跳每个周期都会刷新它，窗口永远不会到。
    if (firstPingMs_ < 0)
    {
      return LinkState::Unknown;
    }
    return (nowMs - firstPingMs_ > lostAfterMs_) ? LinkState::Lost : LinkState::Unknown;
  }

  const std::int64_t sincePong = nowMs - lastPongMs_;
  if (sincePong <= degradedAfterMs_)
  {
    return LinkState::Healthy;
  }
  if (sincePong <= lostAfterMs_)
  {
    return LinkState::Degraded;
  }
  return LinkState::Lost;
}

void LinkHealth::reset()
{
  lastPongMs_ = -1;
  lastPingMs_ = -1;
  firstPingMs_ = -1;
  lastRttMs_ = -1;
  smoothedRttMs_ = -1;
  previousRttMs_ = -1;
  minRttMs_ = -1;
  maxRttMs_ = -1;
  jitterMs_ = 0;
  dropped_ = 0;
  pingsSent_ = 0;
  pongs_ = 0;
  missedPings_ = 0;
}

const char* LinkHealth::describe(LinkState state)
{
  switch (state)
  {
    case LinkState::Healthy: return "正常";
    case LinkState::Degraded: return "延迟升高";
    case LinkState::Lost: return "链路中断";
    case LinkState::Unknown: break;
  }
  return "等待心跳";
}

}  // namespace protocol
}  // namespace ant_ui
