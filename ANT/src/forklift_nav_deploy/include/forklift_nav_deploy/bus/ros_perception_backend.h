/**
 * @file ros_perception_backend.h
 * @brief 车端只读感知后端：代理原 Business 查询服务与已应用快照。
 *
 * 本阶段只声明 runtime-read；写服务、完整快照合并、管理员编辑会话和点云
 * 预览尚未实现，不能向客户端声明 runtime-write/cloud-preview。
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_ROS_PERCEPTION_BACKEND_H
#define FORKLIFT_NAV_DEPLOY_BUS_ROS_PERCEPTION_BACKEND_H

#include "forklift_nav_deploy/bus/perception_bridge.h"

#include <memory>

namespace forklift_nav {
namespace bus {

class RosPerceptionBackend final : public PerceptionBackend {
 public:
  /** @param perceptionServiceCheckMode 0=全部 7 个 Business 服务在线；1=任一服务在线；2=不检查（调试）。 */
  explicit RosPerceptionBackend(int perceptionServiceCheckMode = 0);
  ~RosPerceptionBackend() override;

  bool ready() const override;
  QJsonObject helloResult() const override;
  void request(const PerceptionRequest& request) override;
  void connectionClosed(quint64 connId) override;
  void attach(PerceptionBridge* bridge) override;

  void shutdown();
  QString startupError() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_ROS_PERCEPTION_BACKEND_H
