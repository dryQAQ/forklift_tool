/**
 * @file topic_spec.h
 * @brief 总线话题规格：tid、ROS 话题名、类型、频率、字段投影
 */
#ifndef WINDOWS_BUS_GATEWAY_TOPIC_SPEC_H
#define WINDOWS_BUS_GATEWAY_TOPIC_SPEC_H

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace busgw {

struct TopicSpec {
  std::uint16_t tid{0};
  std::string name;                 // ROS 话题绝对名
  std::string type;                 // 消息类型；"auto" 表示启动时解析
  int rateHz{10};                   // 推送频率上限
  bool retain{false};               // 订阅瞬间回放最新值
  bool enabled{true};
  std::vector<std::string> fields;  // 空 = 全量；"*" = 全量
  bool cloudChannel{false};          // 通道 3 的 ROS PointCloud2 二进制流
  /**
   * @brief 是否来自自动发现（bus.yaml 的 topics: 之外的运行期话题）。
   *
   * 动态话题不参与 YAML 回写；它只影响日志、预算与调试统计。
   */
  bool dynamic{false};
};

/**
 * @brief 下行发布白名单的一条（bus.yaml 的 publish:）。
 *
 * - String：`{name: /ant_ui/command}` 或纯字符串；内容取 `content.data`/整段 JSON。
 * - TwistStamped：`{name: /twist_deploy, type: geometry_msgs/TwistStamped,
 *   frame_id: base_link}`；内容取 `content.twist` 与可选 `content.header.frame_id`。
 * - KeyboardControl：`{name: /twist_deploy, type: warehouse_msgs/KeyboardControl,
 *   frame_id: base_link}`；内容取 `content.msg`（header/twist/mode/lift/tilt/
 *   lift_speed_percent/tilt_speed_percent），linear.x 为 km/h，angular.z 为转向角 rad。
 */
struct PublishSpec {
  std::string name;                                  // ROS 话题绝对名
  std::string type{"std_msgs/String"};               // 目前支持 String / TwistStamped
  std::string frameId{"base_link"};                  // TwistStamped 缺省 frame_id
};

/**
 * @brief 自动发现（bus.yaml 可选段 discovery:）的取值。
 *
 * 默认开启：网关自己发现并订阅 ROS 话题，客户端再用 JSON 列表决定收哪些；
 * 关掉即回到"只订阅 topics: 里静态声明的话题"的旧行为。
 */
struct DiscoveryConfig {
  bool enabled{true};
  int intervalMs{3000};           // 目录刷新周期
  int defaultRateHz{1};           // 动态话题默认推送频率
  int maxTopics{0};               // 动态话题数量上限；0 = 不限，正数 = 上限（1..65535）
  bool lazy{false};               // true = 有人要才订阅；false = 发现即订阅
  int idleUnsubscribeMs{30000};   // lazy 模式下无人订阅多久后释放
  std::vector<std::string> allow; // 名字前缀白名单；空 = 全部允许
  std::vector<std::string> deny;  // 名字前缀黑名单；优先级高于 allow
  std::vector<std::string> denyTypes;  // 类型黑名单（如 sensor_msgs/Image）
  int budgetFps{60};                   // 每连接每秒帧数预算
  std::size_t budgetBytesPerSec{512 * 1024};  // 每连接每秒字节预算
};

/**
 * @brief 话题通行白名单（bus.yaml 顶层 topic_allowlist: 段）。
 *
 * enabled=true 时，只有 topics 中精确列出的车体话题允许通过总线；
 * enabled=false 时忽略本模块，不限制话题（保持原有行为）。
 * 只限制“车体 → Windows”的上行数据；下行发布由 publish: 段单独控制。
 */
struct TopicAllowlistConfig {
  bool enabled{false};
  std::vector<std::string> topics;  // 精确话题名，以 / 开头；不支持通配符

  /** @brief 该话题是否允许通行；模块关闭时恒为 true。 */
  bool allows(const std::string& name) const {
    if (!enabled) return true;
    return std::find(topics.begin(), topics.end(), name) != topics.end();
  }
};

struct BusConfig {
  bool enabled{true};
  std::string bind{"127.0.0.1"};
  /**
   * @brief 自身 IP（bus.yaml 的 self_ip）。
   *
   * 车体上供 Windows 连接的那块网卡地址。车体有多块网卡时用它固定“告诉
   * Windows 连哪个地址”，避免脚本靠 hostname -I 猜错。
   *
   * 只用于日志、gw status 与 pong 的告知/诊断，**不参与监听**（监听仍由
   * bind 决定）。留空表示不指定；非空时只接受标准 IPv4 点分十进制字面量。
   */
  std::string selfIp;
  std::uint16_t port{9100};
  /** @brief 最大同时连接数；默认 24 是按 3 连接/客户端（v2 三通道）留的余量。 */
  int maxClients{24};
  /** @brief v1（8 字节头）单帧 body 上限；v2 用下面三档通道上限。 */
  std::size_t maxFrameBytes{1024 * 1024};
  int drainIntervalMs{10};
  std::size_t backpressureBytes{8 * 1024 * 1024};
  /**
   * @brief 新连接首帧等待时间（ms）。
   *
   * 网关要靠首帧判定 v1/v2。超时仍没有首帧时按 v1 兼容处理并全推话题，
   * 以照顾“只收不发”的旧客户端；0 = 关闭该兜底（严格等待首帧）。
   */
  int firstFrameTimeoutMs{500};
  /** @brief v2 三通道单帧 body 上限（字节）。 */
  std::size_t realtimeBodyBytes{64 * 1024};
  std::size_t fileBodyBytes{1024 * 1024};
  std::size_t cloudBodyBytes{4 * 1024 * 1024};
  /**
   * @brief 允许客户端下行发布的话题（bus.yaml 的 publish 段）。
   *
   * 支持 std_msgs/String、geometry_msgs/TwistStamped 与
   * warehouse_msgs/KeyboardControl；其它类型在启动时直接报配置错误。未声明的话题即使客户端发 publish 也会被拒绝。
   */
  std::vector<PublishSpec> publishSpecs;

  /** @brief 按话题名查下行白名单；未声明返回 nullptr。 */
  const PublishSpec* findPublish(const std::string& name) const {
    for (const auto& spec : publishSpecs) {
      if (spec.name == name) return &spec;
    }
    return nullptr;
  }
  /**
   * @brief 文件服务沙箱根（bus.yaml 的 fs_root）。
   *
   * 为空表示不启用文件服务；写入类请求会被拒绝。
   * 除 `signal_config` 登记的两份车体配置外，所有路径都必须落在此目录之下，
   * 越界返回 sandbox-violation。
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
   * 仅影响 perception-console 能力位与 op=perception 入口。
   */
  int perceptionServiceCheckMode{0};
  std::string configFile;
  /**
   * @brief 车体配置（声光输出 / 业务状态约束）两份 YAML 的路径。
   *
   * 来自 bus.yaml **顶层** `signal_config:` 段（与 `bus:` 同级）。
   * 填写后网关在 pong 里上报绝对路径，ant_ui 的「配置 → 车体配置」据此
   * 经文件服务直接读写**车体**文件；留空则不上报，客户端回退本机
   * `~/work/workspace/config/sensor/` 布局。
   *
   * `~/` 开头时由运行期展开为 `$HOME`；两条必须成对、不同且为绝对路径，
   * 否则整组忽略（只告警，不阻断启动）。
   */
  std::string signalOutputs;
  std::string signalConstraints;
  /** @brief 自动发现策略（bus.yaml 的 discovery: 段）。 */
  DiscoveryConfig discovery;
  /** @brief 话题通行白名单（bus.yaml 顶层的 topic_allowlist: 段）。 */
  TopicAllowlistConfig topicAllowlist;
};

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_TOPIC_SPEC_H
