#pragma once

#include <QString>

#include <forklift_perception_business/RouteAttributeStatus.h>

namespace forklift_perception_console {

struct RouteAttributeDisplay {
  QString received;
  QString accepted;
  QString state;
  bool fault{false};
};

inline QString routeAttributeName(const std::string& name,
                                  bool route_available) {
  if (!route_available) return QStringLiteral("等待路线");
  return name.empty() ? QStringLiteral("默认属性")
                      : QString::fromStdString(name);
}

inline RouteAttributeDisplay formatRouteAttributeStatus(
    const forklift_perception_business::RouteAttributeStatus& status) {
  RouteAttributeDisplay display;
  const QString state = QString::fromStdString(status.state);
  const bool route_available = state != QStringLiteral("WAITING_ROUTE") &&
      state != QStringLiteral("ROUTE_INVALID");
  display.received = routeAttributeName(status.received_name, route_available);
  display.accepted = routeAttributeName(status.accepted_name, true);

  if (state == QStringLiteral("WAITING_STABLE")) {
    display.state = QStringLiteral("等待稳定");
  } else if (state == QStringLiteral("MANUAL_APPLIED")) {
    display.state = QStringLiteral("手动提交已采用");
  } else if (state == QStringLiteral("APPLIED") ||
             state == QStringLiteral("UNCHANGED")) {
    display.state = QStringLiteral("已采用");
  } else if (state == QStringLiteral("UNMAPPED")) {
    display.state = QStringLiteral("未映射");
    display.fault = true;
  } else if (state == QStringLiteral("ROUTE_INVALID")) {
    display.state = QStringLiteral("路线无效");
    display.fault = true;
  } else if (state == QStringLiteral("PUBLISH_FAILED")) {
    display.state = QStringLiteral("发布失败");
    display.fault = true;
  } else {
    display.state = QStringLiteral("等待路线");
  }
  if (!status.reason.empty()) {
    display.state += QStringLiteral("：") +
        QString::fromStdString(status.reason);
  }
  return display;
}

}  // namespace forklift_perception_console
