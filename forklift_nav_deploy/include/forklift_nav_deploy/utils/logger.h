/**
 * @file logger.h
 * @brief 日志管理工具：集中控制终端日志打印
 */
#ifndef FORKLIFT_NAV_DEPLOY_LOGGER_H
#define FORKLIFT_NAV_DEPLOY_LOGGER_H

#include <ros/ros.h>
#include <sstream>
#include <QDebug>

namespace forklift_nav {

class Logger {
public:
  static bool& enablePrint() {
    static bool enabled = true;
    return enabled;
  }

  static void setEnablePrint(bool enable) {
    enablePrint() = enable;
  }

  static bool isPrintEnabled() {
    return enablePrint();
  }
};

}  // namespace forklift_nav

// 统一的日志宏定义
// LOG_INFO: 信息日志
#define LOG_INFO(msg ...) \
    do { \
        if (forklift_nav::Logger::isPrintEnabled()) { \
            ROS_INFO(msg); \
        } \
    } while(0)

// LOG_WARN: 警告日志
#define LOG_WARN(msg ...) \
    do { \
        if (forklift_nav::Logger::isPrintEnabled()) { \
            ROS_WARN(msg); \
        } \
    } while(0)

// LOG_ERROR: 错误日志（始终打印）
#define LOG_ERROR(msg ...) \
    do { \
        ROS_ERROR(msg); \
    } while(0)

// LOG_DEBUG: 调试日志（始终打印）
#define LOG_DEBUG(msg ...) \
    do { \
        ROS_DEBUG(msg); \
    } while(0)

// Qt 日志宏（与上面的 ROS 日志宏行为一致）
// QLOG_INFO: Qt 信息日志
#define QLOG_INFO() \
    if (forklift_nav::Logger::isPrintEnabled()) qDebug()

// QLOG_WARN: Qt 警告日志
#define QLOG_WARN() \
    if (forklift_nav::Logger::isPrintEnabled()) qWarning()

// QLOG_ERROR: Qt 错误日志（始终打印）
#define QLOG_ERROR() qCritical()

// 控制台输出宏（使用 std::cout，但受 enablePrint 控制）
#define CONSOLE_PRINT(msg ...) \
    do { \
        if (forklift_nav::Logger::isPrintEnabled()) { \
            printf(msg); \
            printf("\n"); \
        } \
    } while(0)

#define CONSOLE_LOG(msg ...) \
    do { \
        if (forklift_nav::Logger::isPrintEnabled()) { \
            printf(msg); \
            printf("\n"); \
        } \
    } while(0)

#endif  // FORKLIFT_NAV_DEPLOY_LOGGER_H
