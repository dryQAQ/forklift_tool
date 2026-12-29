/**
 * @file topic_spec.h
 * @brief 总线话题规格：tid、ROS 话题名、类型、频率、字段投影
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_TOPIC_SPEC_H
#define FORKLIFT_NAV_DEPLOY_BUS_TOPIC_SPEC_H

#include <cstdint>
#include <string>
#include <vector>

namespace forklift_nav {
namespace bus {

struct TopicSpec {
  std::uint16_t tid{0};
  std::string name;                 // ROS 话题绝对名
  std::string type;                 // 消息类型；"auto" 表示启动时解析
  int rateHz{10};                   // 推送频率上限
  bool retain{false};               // 订阅瞬间回放最新值
  bool enabled{true};
  std::vector<std::string> fields;  // 空 = 全量；"*" = 全量
  bool cloudChannel{false};          // 通道 3 的 ROS PointCloud2 二进制流
};

struct BusConfig {
  bool enabled{true};
  std::string bind{"127.0.0.1"};
  std::uint16_t port{9100};
  int maxClients{24};
  std::size_t maxFrameBytes{4 * 1024 * 1024};
  int drainIntervalMs{10};
  std::size_t backpressureBytes{8 * 1024 * 1024};
  /**
   * @brief 车体配置（声光输出 / 业务状态约束）两份 YAML 的绝对路径（bus.yaml 的 signal_config 段）。
   *
   * 网关在 pong 里上报给客户端，并允许文件服务按绝对路径读写这两个文件
   * （可在 fs_root 之外）。空 = 不启用。
   */
  std::string signalOutputsFile;
  std::string signalConstraintsFile;
  /**
   * @brief 车体感知配置模板（runtime.yaml）的绝对路径（bus.yaml 的 perception_config）。
   *
   * 网关在 pong 里上报给客户端，并允许文件服务按绝对路径 read/stat 该文件
   * （可在 fs_root 之外）。空 = 不启用/不上报。
   */
  std::string perceptionConfigFile;
  /**
   * @brief 允许客户端下行发布的话题（bus.yaml 的 publish 段）。
   *
   * 本期只支持 std_msgs/String：通用 JSON→ROS 反序列化没有现成实现，
   * 与其做半成品，不如把支持范围写死在配置里、并在越界时明确回错误。
   */
  std::vector<std::string> publishTopics;
  /**
   * @brief 文件服务沙箱根（bus.yaml 的 fs_root）。
   *
   * 为空表示不启用文件服务；写入类请求会被拒绝。
   * 所有路径都必须落在此目录之下，越界返回 sandbox-violation。
   */
  std::string fsRoot;
  std::string logRoot;
  /**
   * @brief 感知桥接 Business 服务在线校验模式（bus.yaml 顶层的
   * perception_service_check_mode）。
   *
   * 0 = 七个 /forklift_perception/* Business 服务全部在线才宣告 perception-console；
   * 1 = 七个中任意一个在线即可宣告；
   * 2 = 不检查服务是否在线（仅调试用；桥接自身初始化成功就宣告）。
   */
  int perceptionServiceCheckMode{0};
  std::string configFile;
};

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_TOPIC_SPEC_H
