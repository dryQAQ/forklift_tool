#pragma once

#include <chrono>
#include <cstdint>
#include <string>

namespace forklift_perception_console {

// 无 ROS 的车辆空闲编辑策略；调用方负责同步。 / ROS-free idle gate; caller synchronizes access.
class TaskEditPolicy {
 public:
  using Clock = std::chrono::steady_clock;
  using TimePoint = Clock::time_point;
  struct State {
    bool live{false};
    bool received{false};
    bool expired{false};
    bool editable{false};
    int vehicleState{-1};
    std::string description;
  };

  // 开始新的通信生命周期，清除旧状态。 / Begin a transport lifecycle, clearing old status.
  void start(std::chrono::milliseconds timeout) {
    timeout_ = timeout.count() > 0 ? timeout : std::chrono::milliseconds(2000);
    live_ = true;
    received_ = false;
    vehicle_state_ = -1;
    description_.clear();
    expiry_recorded_ = false;
    ++epoch_;
  }

  // 停止通信并使所有旧请求失效。 / Stop transport and invalidate all old requests.
  void stop() {
    live_ = false;
    received_ = false;
    ++epoch_;
  }

  // 输入真实车辆状态与到达时刻；描述仅展示，不决定权限。
  // Observe vehicle status and receipt time; description never grants permission.
  bool observe(int vehicle_state, const std::string& description, TimePoint now) {
    if (!live_) return false;
    bool invalidated = refresh(now);
    const bool was_editable = snapshot(now).editable;
    received_ = true;
    received_at_ = now;
    vehicle_state_ = vehicle_state;
    description_ = description;
    expiry_recorded_ = false;
    if (was_editable != snapshot(now).editable) {
      ++epoch_;
      invalidated = true;
    }
    return invalidated;
  }

  // 超时只撤销一次当前代令牌，后续空闲心跳不能使旧确认请求复活。
  // Revoke once on expiry so a later idle heartbeat cannot revive a confirmed request.
  bool refresh(TimePoint now) {
    if (!live_ || !received_ || expiry_recorded_ ||
        now - received_at_ < timeout_) return false;
    expiry_recorded_ = true;
    ++epoch_;
    return true;
  }

  // 仅明确、新鲜的数值 1 允许编辑；未知、缺失、超时均锁定。
  // Only fresh explicit state 1 permits edits; unknown, missing and stale status lock.
  State snapshot(TimePoint now) const {
    State value;
    value.live = live_;
    value.received = received_;
    value.vehicleState = vehicle_state_;
    value.description = description_;
    value.expired = live_ && received_ && now - received_at_ >= timeout_;
    value.editable = live_ && received_ && !value.expired && vehicle_state_ == 1;
    return value;
  }

  // 令牌跨空闲权限周期、状态超时和通信重启均失效。
  // Tokens cannot survive idle permission cycles, expiry or transport restarts.
  uint64_t token() const { return epoch_; }
  bool tokenValid(uint64_t token, TimePoint now) const {
    const State state = snapshot(now);
    return token != 0 && token == epoch_ && state.editable;
  }

 private:
  bool live_{false};
  bool received_{false};
  uint64_t epoch_{1};
  std::chrono::milliseconds timeout_{2000};
  TimePoint received_at_{};
  int vehicle_state_{-1};
  std::string description_;
  bool expiry_recorded_{false};
};

}  // namespace forklift_perception_console
