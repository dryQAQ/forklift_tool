/**
 * @file bus_runtime.h
 * @brief 数据接口网关运行时：话题表 + 槽 + TCP 服务端 + ROS 桥
 *
 * 由独立 forklift_bus_gateway 进程持有；GUI 只通过 GatewayClient 取数。
 * 线程模型：ROS 回调与 TCP 帧处理都汇聚到 Qt 主线程（QTimer 排空），
 * 因此槽表与订阅表只由主线程访问。
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_RUNTIME_H
#define FORKLIFT_NAV_DEPLOY_BUS_RUNTIME_H

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QTimer>

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <ros/node_handle.h>

#include "forklift_nav_deploy/bus/file_service.h"
#include "forklift_nav_deploy/bus/vehicle_log_service.h"
#include "forklift_nav_deploy/bus/frame.h"
#include "forklift_nav_deploy/bus/ros_bridge.h"
#include "forklift_nav_deploy/bus/topic_slot.h"
#include "forklift_nav_deploy/bus/topic_table.h"

namespace forklift_nav {
namespace bus {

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
   * @brief 安装感知控制后端；nullptr 清除。
   *
   * 后端就绪后网关 pong 才声明 perception-console，并把 op=subscribe
   * 的专用控制帧交给桥接。点云二进制帧由后端通过桥接沿通道 3 回发。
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
   * @brief 用户级覆盖文件路径：~/.config/forklift_nav_deploy/bus.yaml。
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

  /** @brief 文件 worker 完成回调；内部使用，公开仅为 QRunnable 回调访问。 */
  void sendFileResponse(BusConnId connId, const QJsonObject& response);

 signals:
  void statusChanged(const QString& text);
  /** @brief 监听端点变化后发出，供客户端切换到新地址。 */
  void endpointChanged(const QString& host, std::uint16_t port);

 private slots:
  void onTick();

 private:
  friend class BusFileTask;
  void handleFrame(BusConnId connId, const FrameMeta& meta, std::string body);
  /** @brief 按连接已绑定的 v1/v2 + channel 回帧。 */
  bool sendTo(BusConnId connId, const std::string& body);
  /** @brief 回 pong（含链路统计与话题清单），供客户端测 RTT 与断链判定。 */
  void replyPong(BusConnId connId, const QJsonObject& pingContent);
  /** @brief 应用订阅白名单；topics 为空表示恢复全推。 */
  void applySubscription(BusConnId connId, const QJsonObject& content);
  /** @brief 处理下行 publish（本期仅支持 publish 段声明的 String 话题）。 */
  void publishFromClient(BusConnId connId, const QJsonObject& object);
  /** @brief 处理文件服务请求（op:"fs"），回一条 fs 响应帧。 */
  void handleFileRequest(BusConnId connId, const QJsonObject& object);
  /** @brief 回一条 status 帧说明处理结果（成功/拒绝/未知 op）。 */
  void sendStatus(BusConnId connId, const std::string& code, const std::string& message);
  void handleAccepted(BusConnId connId);
  void handleClosed(BusConnId connId);
  void publishDue(std::int64_t nowNs);
  /** @brief 保留连接与监听，仅重建槽表、订阅表与内存配置。 */
  bool applyInPlace(const TopicTable& candidate, QString* error);
  /** @brief 按当前配置应用文件服务沙箱与车体配置白名单（启动/热更新共用）。 */
  void applyFileServiceConfig();
  TopicSlot* slotFor(std::uint16_t tid);
  /** @brief 按总线信封封装 body：topic / op / mode / msg_type / content。 */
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
  /** @brief fs 请求 worker：主线程只入队，文件 IO/哈希在池里执行。 */
  QThreadPool filePool_;
  /** @brief 写类请求串行，避免同文件并发写；读可并行。 */
  std::mutex fileWriteMutex_;
  QTimer tick_;
  std::map<BusConnId, std::set<std::uint16_t>> subscriptions_;
  std::map<BusConnId, FrameMeta> connectionMeta_;
  FileService fileService_;
  ant_vehicle_logs::Service vehicleLogService_;
  /** @brief 车体配置（声光输出/业务约束）绝对路径；空 = 未配置/未启用。 */
  QString signalOutputs_;
  QString signalConstraints_;
  /** @brief 车体感知配置模板（runtime.yaml）绝对路径；空 = 未配置/未启用。 */
  QString perceptionConfig_;
  QString lastError_;
  QString configPath_;
  bool active_{false};
  std::int64_t startedAtMs_{0};
  std::uint64_t publishedFrames_{0};
  std::uint64_t droppedFrames_{0};
};

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_RUNTIME_H
