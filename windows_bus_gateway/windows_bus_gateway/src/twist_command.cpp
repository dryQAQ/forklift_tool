#include "windows_bus_gateway/twist_command.h"

#include <QJsonValue>

#include <cmath>

namespace busgw {
namespace {

bool readAxis(const QJsonObject& object, const char* name, double* value,
              QString* error) {
  const QJsonValue node = object.value(QLatin1String(name));
  if (node.isUndefined() || node.isNull()) {
    *value = 0.0;
    return true;
  }
  if (!node.isDouble()) {
    if (error != nullptr) {
      *error = QStringLiteral("TwistStamped 字段 %1 必须是数值").arg(QLatin1String(name));
    }
    return false;
  }
  const double parsed = node.toDouble();
  if (!std::isfinite(parsed)) {
    if (error != nullptr) {
      *error = QStringLiteral("TwistStamped 字段 %1 不是有限数值").arg(QLatin1String(name));
    }
    return false;
  }
  *value = parsed;
  return true;
}

bool readVector(const QJsonObject& twist, const char* section,
                double* x, double* y, double* z, QString* error) {
  const QJsonValue node = twist.value(QLatin1String(section));
  if (node.isUndefined() || node.isNull()) {
    *x = *y = *z = 0.0;
    return true;
  }
  if (!node.isObject()) {
    if (error != nullptr) {
      *error = QStringLiteral("TwistStamped 字段 %1 必须是对象").arg(QLatin1String(section));
    }
    return false;
  }
  const QJsonObject vector = node.toObject();
  return readAxis(vector, "x", x, error) && readAxis(vector, "y", y, error) &&
         readAxis(vector, "z", z, error);
}

}  // namespace

bool parseTwistStampedContent(const QJsonObject& content,
                              const std::string& defaultFrameId,
                              TwistCommand* command, QString* error) {
  if (command == nullptr) {
    if (error != nullptr) *error = QStringLiteral("TwistCommand 输出为空");
    return false;
  }

  const QJsonValue twistValue = content.value(QStringLiteral("twist"));
  if (!twistValue.isObject()) {
    if (error != nullptr) *error = QStringLiteral("TwistStamped 缺少 twist 对象");
    return false;
  }
  const QJsonObject twist = twistValue.toObject();

  TwistCommand parsed;
  if (!readVector(twist, "linear", &parsed.linearX, &parsed.linearY, &parsed.linearZ,
                  error)) {
    return false;
  }
  if (!readVector(twist, "angular", &parsed.angularX, &parsed.angularY, &parsed.angularZ,
                  error)) {
    return false;
  }

  parsed.frameId = defaultFrameId;
  const QJsonValue headerValue = content.value(QStringLiteral("header"));
  if (!headerValue.isUndefined() && !headerValue.isNull()) {
    if (!headerValue.isObject()) {
      if (error != nullptr) *error = QStringLiteral("TwistStamped.header 必须是对象");
      return false;
    }
    const QJsonValue frameValue =
        headerValue.toObject().value(QStringLiteral("frame_id"));
    if (!frameValue.isUndefined() && !frameValue.isNull()) {
      if (!frameValue.isString()) {
        if (error != nullptr) {
          *error = QStringLiteral("TwistStamped.header.frame_id 必须是字符串");
        }
        return false;
      }
      const std::string frame = frameValue.toString().toStdString();
      if (!frame.empty()) parsed.frameId = frame;
    }
  }
  if (parsed.frameId.empty()) parsed.frameId = "base_link";

  *command = parsed;
  return true;
}

}  // namespace busgw
