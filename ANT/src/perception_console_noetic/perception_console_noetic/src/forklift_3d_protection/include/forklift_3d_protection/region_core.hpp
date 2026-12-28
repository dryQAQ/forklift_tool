#pragma once
#include <sensor_msgs/PointCloud2.h>
#include <cstdint>
#include <algorithm>
#include <cmath>
#include <string>

namespace forklift_3d_protection {
enum Level : uint8_t {Disabled=0, Clear=1, Decelerate=2, Stop=3, Unknown=4};
enum class Health : uint8_t {Ok=0, Degraded=1, Fault=2, Unknown=3};
enum class RequestedAction : uint8_t {None=0, Decelerate=1, Stop=2};

inline const char* levelName(Level level) {
  switch (level) {
    case Disabled: return "DISABLED";
    case Clear: return "CLEAR";
    case Decelerate: return "DECELERATE";
    case Stop: return "STOP";
    case Unknown: return "UNKNOWN";
  }
  return "UNKNOWN";
}

inline const char* healthName(Health health) {
  switch (health) {
    case Health::Ok: return "HEALTH_OK";
    case Health::Degraded: return "HEALTH_DEGRADED";
    case Health::Fault: return "HEALTH_FAULT";
    case Health::Unknown: return "HEALTH_UNKNOWN";
  }
  return "HEALTH_UNKNOWN";
}

inline const char* requestedActionName(RequestedAction action) {
  switch (action) {
    case RequestedAction::None: return "ACTION_NONE";
    case RequestedAction::Decelerate: return "ACTION_DECELERATE";
    case RequestedAction::Stop: return "ACTION_STOP";
  }
  return "ACTION_STOP";
}

struct CloudValidation {
  bool valid = false;
  std::string error;
};

// Validate the packed XYZ layout before a detection thread iterates the cloud.
// 在检测线程遍历点云前校验紧凑 XYZ 布局，避免非法字段触发未定义访问。
inline CloudValidation validateCloud(const sensor_msgs::PointCloud2& cloud,
                                     const std::string& expected_frame) {
  CloudValidation result;
  if (cloud.header.frame_id != expected_frame) {
    result.error = "SOURCE_FRAME_MISMATCH";
    return result;
  }
  if (cloud.is_bigendian || cloud.point_step == 0) {
    result.error = "POINTCLOUD_ENDIAN_OR_POINT_STEP_INVALID";
    return result;
  }
  const uint64_t row_bytes = uint64_t(cloud.width) * cloud.point_step;
  if (row_bytes != cloud.row_step ||
      uint64_t(cloud.height) * cloud.row_step != cloud.data.size()) {
    result.error = "POINTCLOUD_ROW_LAYOUT_INVALID";
    return result;
  }
  for (const std::string axis : {"x", "y", "z"}) {
    unsigned matches = 0;
    for (const auto& field : cloud.fields) {
      if (field.name != axis) continue;
      ++matches;
      if (field.datatype != sensor_msgs::PointField::FLOAT32 ||
          field.count != 1 || uint64_t(field.offset) + 4 > cloud.point_step) {
        result.error = "POINTCLOUD_XYZ_FIELD_INVALID";
        return result;
      }
    }
    if (matches != 1) {
      result.error = "POINTCLOUD_XYZ_FIELD_MISSING_OR_DUPLICATE";
      return result;
    }
  }
  result.valid = true;
  return result;
}

inline bool finitePoint(float x, float y, float z) {
  return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
}
// Pure C++ hold logic: invalid evidence cannot clear a previous STOP.
// 纯 C++ 迟滞状态机：无效输入不能释放已经触发的停车。
class RegionState {
 public:
  Level update(bool enabled,bool valid,bool stop_hit,bool decel_hit,double now,double clear_seconds){
    if(!enabled){*this=RegionState();return Disabled;}
    if(!std::isfinite(now)||!std::isfinite(clear_seconds)||clear_seconds<0)return Unknown;
    if(stop_hit){stop_=true;stop_absent_=-1;}
    if(decel_hit){decel_=true;decel_absent_=-1;}
    if(!valid){stop_absent_=decel_absent_=-1;return stop_?Stop:Unknown;}
    expire(stop_,stop_absent_,stop_hit,now,clear_seconds);
    expire(decel_,decel_absent_,decel_hit,now,clear_seconds);
    return stop_?Stop:(decel_?Decelerate:Clear);
  }
 private:
  static void expire(bool& held,double& absent,bool hit,double now,double clear_seconds){
    if(hit)return;
    if(absent<0||now<absent)absent=now;
    if(now-absent>=clear_seconds)held=false;
  }
  bool stop_=false,decel_=false;double stop_absent_=-1,decel_absent_=-1;
};
// Speed follows held safety state. / 建议速度跟随保持后的安全状态。
class RegionSpeed {
 public:
  double update(Level level, bool valid, bool hit, double speed) {
    if (level == Clear || level == Disabled) { last_ = -1.0; return -1.0; }
    if (valid && hit) last_ = std::isfinite(speed) && speed >= 0.0 ? speed : 0.0;
    if (level == Stop || level == Unknown || !valid) return 0.0;
    return std::isfinite(last_) && last_ >= 0.0 ? last_ : 0.0;
  }
 private:
  double last_ = -1.0;
};
// Include zero and reject invalid candidates conservatively. / 零速参与聚合，非法值保守停车。
inline double minimumSpeed(double current, double candidate) {
  if (!std::isfinite(candidate) || candidate < 0.0) candidate = 0.0;
  return current < 0.0 ? candidate : std::min(current, candidate);
}
inline double globalSpeed(RequestedAction action, double minimum) {
  if (action == RequestedAction::None) return -1.0;
  if (action == RequestedAction::Decelerate && std::isfinite(minimum) && minimum >= 0.0)
    return minimum;
  return 0.0;
}
inline Level aggregate(Level a,Level b){
  if(a==Stop||b==Stop)return Stop;
  if(a==Unknown||b==Unknown)return Unknown;
  if(a==Decelerate||b==Decelerate)return Decelerate;
  if(a==Clear||b==Clear)return Clear;
  return Disabled;
}
}
