/**
 * @file gateway_main.cpp
 * @brief 独立数据接口网关：ROS 订阅隔离层 + JSON 适配层 + HP-Socket TCP 服务端。
 *
 * 该进程是唯一直接订阅业务话题的进程。GUI 只通过 TCP 客户端取数，
 * 从而隔离软件与 ROS master 的话题直连。
 */
#include <QCoreApplication>
#include <QTimer>

#include <ros/console.h>
#include <ros/ros.h>

#include "forklift_nav_deploy/bus/bus_runtime.h"
#if defined(FORKLIFT_ENABLE_PERCEPTION_BRIDGE)
#include "forklift_nav_deploy/bus/ros_perception_backend.h"
#endif

int main(int argc, char** argv) {
  ros::init(argc, argv, "forklift_bus_gateway");

  QCoreApplication app(argc, argv);
  app.setApplicationName(QStringLiteral("forklift_bus_gateway"));
  app.setApplicationVersion(QStringLiteral("1.0.0"));
  app.setOrganizationName(QStringLiteral("forklift_nav"));

  ros::NodeHandle privateNode("~");
  QString error;
  auto& runtime = forklift_nav::bus::BusRuntime::instance();
  if (!runtime.startFromParams(&privateNode, &error)) {
    ROS_ERROR_STREAM("bus gateway: 启动失败: " << error.toStdString());
    return 1;
  }

#if defined(FORKLIFT_ENABLE_PERCEPTION_BRIDGE)
  {
    auto perceptionBackend = std::make_unique<forklift_nav::bus::RosPerceptionBackend>(
        runtime.table().config().perceptionServiceCheckMode);
    const QString backendError = perceptionBackend->startupError();
    if (backendError.isEmpty())
    {
      const bool servicesReady = perceptionBackend->ready();
      runtime.installPerceptionBackend(std::move(perceptionBackend));
      if (servicesReady)
      {
        ROS_INFO("bus gateway: 感知控制台后端已启用");
      }
      else
      {
        ROS_WARN("bus gateway: 感知控制台后端已装载，但车体感知 Business 服务未运行；"
                 "pong 暂不声明 perception-console，服务就绪后自动启用");
      }
    }
    else
    {
      ROS_WARN_STREAM("bus gateway: 感知控制台后端未启用: "
                      << backendError.toStdString());
    }
  }
#endif

  ROS_INFO("bus gateway: listening on %s:%u, topics=%zu",
           runtime.table().config().bind.c_str(),
           static_cast<unsigned>(runtime.port()), runtime.table().topics().size());

  // ros::init 的默认 SIGINT 处理会调用 ros::shutdown；这里把 ROS 的退出
  // 状态转成 Qt 事件循环退出，保证 HP-Socket 与订阅被有序关闭。
  QTimer shutdownWatch;
  QObject::connect(&shutdownWatch, &QTimer::timeout, []() {
    if (!ros::ok()) QCoreApplication::quit();
  });
  shutdownWatch.start(200);

  QObject::connect(&app, &QCoreApplication::aboutToQuit, []() {
    forklift_nav::bus::BusRuntime::instance().stop();
    if (ros::isStarted()) ros::shutdown();
  });

  const int result = app.exec();
  runtime.stop();
  if (ros::isStarted()) ros::shutdown();
  return result;
}
