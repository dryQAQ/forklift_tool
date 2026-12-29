/**
 * @file main.cpp
 * @brief windows_bus_gateway：ROS 订阅隔离层 + JSON 适配层 + HP-Socket TCP 服务端。
 *
 * 车体侧唯一对外提供 TCP 端口的进程（默认 0.0.0.0:9100）。Windows 端的 ant_ui
 * 通过网线/WiFi 连这个端口取数，因此车体不需要 rviz、PCL、OpenCV 或编辑器。
 *
 * 配置查找见 bus_paths.h：`_bus_config` > 新用户目录 > 旧用户目录 > 包内默认。
 */
#include <QCoreApplication>
#include <QTimer>

#include <ros/console.h>
#include <ros/ros.h>

#include "windows_bus_gateway/bus_runtime.h"
#ifdef WBGW_ENABLE_PERCEPTION_BRIDGE
#include "windows_bus_gateway/ros_perception_backend.h"
#endif

int main(int argc, char** argv) {
  ros::init(argc, argv, "windows_bus_gateway");

  QCoreApplication app(argc, argv);
  app.setApplicationName(QStringLiteral("windows_bus_gateway"));
  app.setApplicationVersion(QStringLiteral("1.1.0"));
  app.setOrganizationName(QStringLiteral("windows_bus_gateway"));

  ros::NodeHandle privateNode("~");
  QString error;
  auto& runtime = busgw::BusRuntime::instance();
  if (!runtime.startFromParams(&privateNode, &error)) {
    ROS_ERROR_STREAM("windows_bus_gateway: 启动失败: " << error.toStdString());
    return 1;
  }

#ifdef WBGW_ENABLE_PERCEPTION_BRIDGE
  {
    auto perceptionBackend = std::make_unique<busgw::RosPerceptionBackend>(
        runtime.table().config().perceptionServiceCheckMode);
    if (!perceptionBackend->startupError().isEmpty()) {
      ROS_ERROR_STREAM("windows_bus_gateway: 感知控制后端未就绪: "
                       << perceptionBackend->startupError().toStdString());
    } else {
      const bool servicesReady = perceptionBackend->ready();
      runtime.installPerceptionBackend(std::move(perceptionBackend));
      if (servicesReady) {
        ROS_INFO("windows_bus_gateway: 感知控制桥接已启用（op=perception）");
      } else {
        ROS_WARN("windows_bus_gateway: 感知控制桥接已装载，但车体感知 Business 服务"
                 "未运行；pong 暂不声明 perception-console，服务就绪后自动启用");
      }
    }
  }
#endif

  const auto& config = runtime.table().config();
  ROS_INFO(
      "windows_bus_gateway: 协议 v2 默认（16 字节头，v1 兼容）；"
      "channel 1/2/3 单帧上限 %zu/%zu/%zu 字节，max_clients=%d",
      config.realtimeBodyBytes, config.fileBodyBytes, config.cloudBodyBytes,
      config.maxClients);
  if (config.selfIp.empty()) {
    ROS_INFO("windows_bus_gateway: listening on %s:%u, topics=%zu",
             config.bind.c_str(), static_cast<unsigned>(config.port),
             runtime.slotCount());
  } else {
    ROS_INFO("windows_bus_gateway: listening on %s:%u, self_ip=%s, topics=%zu",
             config.bind.c_str(), static_cast<unsigned>(config.port),
             config.selfIp.c_str(), runtime.slotCount());
  }

  // ros::init 的默认 SIGINT 处理会调用 ros::shutdown；这里把 ROS 的退出
  // 状态转成 Qt 事件循环退出，保证 HP-Socket 与订阅被有序关闭。
  QTimer shutdownWatch;
  QObject::connect(&shutdownWatch, &QTimer::timeout, []() {
    if (!ros::ok()) QCoreApplication::quit();
  });
  shutdownWatch.start(200);

  QObject::connect(&app, &QCoreApplication::aboutToQuit, []() {
    busgw::BusRuntime::instance().stop();
    if (ros::isStarted()) ros::shutdown();
  });

  const int result = app.exec();
  runtime.stop();
  if (ros::isStarted()) ros::shutdown();
  return result;
}
