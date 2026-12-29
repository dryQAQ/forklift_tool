/**
 * @file bus_runtime.h
 * @brief 数据接口网关运行时：话题表 + 槽 + TCP 服务端 + ROS 桥
 *
 * 由独立进程 windows_bus_gateway 持有；客户端（ant_ui）只通过 TCP 取数。
 * 线程模型：ROS 回调与 TCP 帧处理都汇聚到 Qt 主线程（QTimer 排空），
 * 因此槽表与订阅表只由主线程访问。
 */
#ifndef WINDOWS_BUS_GATEWAY_RUNTIME_H
#define WINDOWS_BUS_GATEWAY_RUNTIME_H

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <ros/node_handle.h>

#include "windows_bus_gateway/file_service.h"
#include "windows_bus_gateway/vehicle_log_service.h"
#include "windows_bus_gateway/frame.h"
#include "windows_bus_gateway/ros_bridge.h"
#include "windows_bus_gateway/topic_registry.h"
#include "windows_bus_gateway/topic_slot.h"
#include "windows_bus_gateway/topic_table.h"

namespace busgw {

class GatewayServer;
class PerceptionBackend;
class PerceptionBridge;

/**
 * @brief 连接标识。
 *
 * 与 HP-Socket 的 CONNID 同宽（UINT_PTR），但不在头文件中暴露其定义，
 * 避免 HP-Socket 的宏污染 ROS/tf 的编译单元。
 */
using BusConnId = std::uintptr_t;

class BusRuntime : public QObject {
  Q_OBJECT

 public:
  explicit BusRuntime(QObject* parent = nullptr);
  ~BusRuntime() override;

  static BusRuntime& instance();

  /**
   * @brief 从 ROS 参数启动：~bus_enabled / ~bus_config，缺省用包内 config/bus.yaml。
   * @return false 表示未启动（可能被禁用或端口冲突），error 给出原因
   */
  bool startFromParams(ros::NodeHandle* privateNode, QString* error);
  bool startWithConfigFile(const QString& path, QString* error);
  /**
   * @brief 安装感知控制后端（nullptr 移除）；仅在新鲜空闲等门控满足时开放写。
   *
   * 后端就绪后 pong 才声明 perception-console，并把 op=perception 的
   * 专用控制帧交给桥接；点云二进制帧沿通道 3 原样回发。
   */
  bool installPerceptionBackend(std::unique_ptr<PerceptionBackend> backend);
  void setPerceptionBridgeEnabled(bool enabled);
  bool perceptionBridgeEnabled() const;
  /**
   * @brief 应用新的配置文本（设置页保存后调用）。
   *
   * 只有监听地址或端口变化时才重启监听；仅改动频率/启用状态时保留现有连接，
   * 避免无谓地断开客户端。结果通过 applyResult 返回是否发生过重连。
   */
  bool reloadFromText(const std::string& yamlText, QString* error,
                      bool* connectionsPreserved = nullptr);
  void stop();

  /** @brief 当前生效的配置文件路径（可能为空）。 */
  const QString& configPath() const { return configPath_; }

  /**
   * @brief 用户级覆盖文件路径（见 bus_paths.h 的三级回退）。
   *
   * 设置页优先写入该文件，避免改动包内配置并避免丢失其注释；
   * 删除该文件即恢复包内默认。
   */
  static QString userOverridePath();

  /** @brief 包内默认配置文件路径；解析失败时返回空。 */
  static QString packageConfigPath();

  bool active() const { return active_; }
  std::uint16_t port() const { return table_.config().port; }
  const TopicTable& table() const { return table_; }
  /** @brief 当前槽位数（启动时为已生效静态话题；运行期含已发现的动态话题）。 */
  std::size_t slotCount() const { return slots_.size(); }
  const QString& lastError() const { return lastError_; }

  std::uint64_t publishedFrames() const { return publishedFrames_; }
  std::uint64_t droppedFrames() const { return droppedFrames_; }

  /** @brief 单话题运行期状态，用于设置页的调试视图。 */
  struct TopicStatus {
    bool hasValue{false};       // 是否已收到过数据
    std::uint32_t seq{0};       // 已推送序号
    std::uint64_t published{0}; // 已推送次数
    std::int64_t lastUpdateMs{0};  // 最近收到数据的墙上时钟
    std::size_t bytes{0};       // 最新 payload 字节数
    int subscribers{0};         // 当前订阅该 tid 的连接数
  };

  bool topicStatus(std::uint16_t tid, TopicStatus* status) const;

  /** @brief 复制最新 payload 原文；供“查看最新值”使用。 */
  bool latestPayload(std::uint16_t tid, std::string* out) const;

 signals:
  void statusChanged(const QString& text);
  /** @brief 监听端点变化后发出，供客户端切换到新地址。 */
  void endpointChanged(const QString& host, std::uint16_t port);

 private slots:
  void onTick();

 private:
  /** @brief 处理一帧；meta 带该帧的版本/通道（v1 时 channel 为 None）。 */
  void handleFrame(BusConnId connId, const FrameMeta& meta, std::string body);
  /**
   * @brief 绑定连接版本/通道（首帧或 v1 超时兜底），并按通道决定是否收话题。
   */
  void bindConnection(BusConnId connId, const FrameMeta& meta);
  /** @brief 该连接是否承载话题数据：v1 或 v2 channel 1。 */
  bool connectionCarriesTopics(BusConnId connId) const;
  /** @brief 回 pong（含链路统计与话题清单），供客户端测 RTT 与断链判定。 */
  void replyPong(BusConnId connId, const QJsonObject& pingContent);
  /** @brief 应用订阅白名单；topics 为空表示恢复全推。 */
  void applySubscription(BusConnId connId, const QJsonObject& content);
  /** @brief 处理下行 publish（String / TwistStamped / KeyboardControl，白名单见 bus.yaml）。 */
  void publishFromClient(BusConnId connId, const QJsonObject& object);
  /** @brief 处理文件服务请求（op:"fs"），回一条 fs 响应帧。 */
  void handleFileRequest(BusConnId connId, const QJsonObject& object);
  /** @brief 回一条 status 帧说明处理结果（成功/拒绝/未知 op）。 */
  void sendStatus(BusConnId connId, const std::string& code, const std::string& message);
  void handleAccepted(BusConnId connId);
  void handleClosed(BusConnId connId);
  void syncCloudSources();
  void publishDue(std::int64_t nowNs);
  // 每条点云连接独立轮转。慢链路只保留各话题最近一帧，不能拖住实时控制。
  struct CloudFlow {
    struct Pending {
      std::shared_ptr<const std::string> body;
      std::int64_t queuedNs;
    };
    std::map<std::uint16_t, Pending> latest;
    std::uint16_t cursor{0};
    int window{0};
    std::deque<std::size_t> outstanding;
    std::size_t outstandingBytes{0};
  };
  std::map<BusConnId, CloudFlow> cloudFlows_;
  void flushClouds(BusConnId connId, CloudFlow& flow, std::int64_t nowNs);
  /** @brief 按 discovery.interval_ms 刷新 master 话题目录，增删动态订阅。 */
  void refreshDiscoveredTopics();
  /** @brief 确保话题存在（静态查表 / 动态分配 tid 并订阅）。 */
  bool ensureTopic(const std::string& name, const std::string& type, std::uint16_t* tid,
                   std::string* error);
  /** @brief 按该连接的规则重算订阅集合；lazy 模式下按需订阅/退订。 */
  void recomputeSubscriptions(BusConnId connId);
  /** @brief 该连接是否要这个话题（空规则 = 全收）。 */
  bool topicWanted(BusConnId connId, const std::string& name) const;
  bool anyConnectionWants(const std::string& name) const;
  /** @brief 当前配置下该话题是否允许通行（topic_allowlist 关闭时恒为 true）。 */
  bool topicAllowed(const std::string& name) const;
  /** @brief 移除一个动态话题（槽 + 订阅 + 各连接集合）。 */
  void dropTopic(const std::string& name);
  /** @brief 每连接预算：返回 false 表示本帧应丢弃。 */
  bool budgetAllows(BusConnId connId, const TopicSpec& spec, std::size_t bytes);
  struct ConnBudget {
    std::int64_t windowMs{0};
    int frames{0};
    std::size_t bytes{0};
  };
  /** @brief 保留连接与监听，仅重建槽表、订阅表与内存配置。 */
  bool applyInPlace(const TopicTable& candidate, QString* error);
  /**
   * @brief 应用文件服务配置：展开 `fs_root` / `signal_config` 的 `~/`，
   *        校验后设置沙箱根与车体配置白名单。
   *
   * 校验失败只告警、不上报（客户端回退本机布局），不阻断网关启动。
   */
  void applyFileServiceConfig();
  TopicSlot* slotFor(std::uint16_t tid);
  /** @brief 按总线信封封装 body：topic / op / msg_type / content（不再含外层 mode）。 */
  std::string wrapEnvelopeBody(const std::string& topic,
                               const std::string& configuredType,
                               const std::string& payloadJson) const;

  /** @brief 从 payload 顶层提取 _type；找不到返回空串。 */
  static std::string extractTypeFromPayload(const std::string& payloadJson);

  TopicTable table_;
  std::vector<std::unique_ptr<TopicSlot>> slots_;
  std::map<std::uint16_t, std::size_t> slotIndex_;
  std::unique_ptr<GatewayServer> server_;
  std::unique_ptr<PerceptionBridge> perceptionBridge_;
  std::unique_ptr<PerceptionBackend> perceptionBackend_;
  RosBridge bridge_;
  QTimer tick_;
  std::map<BusConnId, std::set<std::uint16_t>> subscriptions_;
  /** @brief 每连接已绑定的版本/通道；只由首帧或 v1 超时兜底写入。 */
  std::map<BusConnId, FrameMeta> connectionMeta_;
  /** @brief 连接代次：防止 ConnId 复用后，旧的首帧超时定时器串到新连接。 */
  std::map<BusConnId, std::uint64_t> connGeneration_;
  std::uint64_t nextGeneration_{0};
  /** @brief 每个连接要的话题规则（精确名或前缀模式）；空 = 全收。 */
  std::map<BusConnId, std::vector<std::string>> connRules_;
  std::map<BusConnId, ConnBudget> budgets_;
  /** @brief lazy 模式下每个话题最近一次被需要的时间。 */
  std::map<std::string, std::int64_t> lastWantedMs_;
  TopicRegistry registry_;
  std::int64_t lastDiscoveryMs_{0};
  FileService fileService_;
  ant_vehicle_logs::Service vehicleLogService_;
  /** @brief 车体配置（声光/业务约束）的绝对路径；未配置或校验失败时为空。 */
  QString signalOutputs_;
  QString signalConstraints_;
  QString lastError_;
  QString configPath_;
  bool active_{false};
  std::int64_t startedAtMs_{0};
  std::uint64_t publishedFrames_{0};
  std::uint64_t droppedFrames_{0};
  std::uint64_t oversizedDropped_{0};
};

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_RUNTIME_H
