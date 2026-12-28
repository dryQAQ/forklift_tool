#include "windows_bus_gateway/keyboard_control_command.h"

#include <QJsonValue>

#include <cmath>

namespace busgw {
namespace {

bool readNumber(const QJsonObject& object, const char* name, bool required, double* value,
                QString* error) {
  const QJsonValue node = object.value(QLatin1String(name));
  if (node.isUndefined() || node.isNull()) {
    if (required) {
      if (error != nullptr) {
        *error = QStringLiteral("KeyboardControl 缺少字段 %1").arg(QLatin1String(name));
      }
      return false;
    }
    *value = 0.0;
    return true;
  }
  if (!node.isDouble()) {
    if (error != nullptr) {
      *error = QStringLiteral("KeyboardControl.%1 必须是数值").arg(QLatin1String(name));
    }
    return false;
  }
  const double parsed = node.toDouble();
  if (!std::isfinite(parsed)) {
    if (error != nullptr) {
      *error = QStringLiteral("KeyboardControl.%1 不是有限数值").arg(QLatin1String(name));
    }
    return false;
  }
  *value = parsed;
  return true;
}

bool readUint8(const QJsonObject& object, const char* name, bool required,
               std::uint8_t defaultValue, std::uint8_t maxValue, std::uint8_t* value,
               QString* error) {
  const QJsonValue node = object.value(QLatin1String(name));
  if (node.isUndefined() || node.isNull()) {
    if (required) {
      if (error != nullptr) {
        *error = QStringLiteral("KeyboardControl 缺少字段 %1").arg(QLatin1String(name));
      }
      return false;
    }
    *value = defaultValue;
    return true;
  }
  if (!node.isDouble()) {
    if (error != nullptr) {
      *error = QStringLiteral("KeyboardControl.%1 必须是整数").arg(QLatin1String(name));
    }
    return false;
  }
  const double parsed = node.toDouble();
  if (!std::isfinite(parsed) || parsed < 0.0 || parsed > maxValue ||
      std::floor(parsed) != parsed) {
    if (error != nullptr) {
      *error = QStringLiteral("KeyboardControl.%1 必须是 0–%2 的整数")
                   .arg(QLatin1String(name))
                   .arg(static_cast<int>(maxValue));
    }
    return false;
  }
  *value = static_cast<std::uint8_t>(parsed);
  return true;
}

bool readAxis(const QJsonObject& object, const char* name, double* value,
              QString* error) {
  return readNumber(object, name, false, value, error);
}

bool readVector(const QJsonObject& twist, const char* section, double* x, double* y,
                double* z, QString* error) {
  const QJsonValue node = twist.value(QLatin1String(section));
  if (node.isUndefined() || node.isNull()) {
    *x = *y = *z = 0.0;
    return true;
  }
  if (!node.isObject()) {
    if (error != nullptr) {
      *error = QStringLiteral("KeyboardControl.twist.%1 必须是对象")
                   .arg(QLatin1String(section));
    }
    return false;
  }
  const QJsonObject vector = node.toObject();
  return readAxis(vector, "x", x, error) && readAxis(vector, "y", y, error) &&
         readAxis(vector, "z", z, error);
}

}  // namespace

bool parseKeyboardControlContent(const QJsonObject& content,
                                 const std::string& defaultFrameId,
                                 KeyboardControlCommand* command, QString* error) {
  if (command == nullptr) {
    if (error != nullptr) *error = QStringLiteral("KeyboardControlCommand 输出为空");
    return false;
  }

  const QJsonValue messageValue = content.value(QStringLiteral("msg"));
  if (!messageValue.isObject()) {
    if (error != nullptr) *error = QStringLiteral("KeyboardControl 缺少 content.msg 对象");
    return false;
  }
  const QJsonObject message = messageValue.toObject();

  KeyboardControlCommand parsed;
  const QJsonValue twistValue = message.value(QStringLiteral("twist"));
  if (!twistValue.isObject()) {
    if (error != nullptr) *error = QStringLiteral("KeyboardControl.msg 缺少 twist 对象");
    return false;
  }
  const QJsonObject twist = twistValue.toObject();
  if (!readVector(twist, "linear", &parsed.linearX, &parsed.linearY, &parsed.linearZ,
                  error)) {
    return false;
  }
  if (!readVector(twist, "angular", &parsed.angularX, &parsed.angularY,
                  &parsed.angularZ, error)) {
    return false;
  }
  if (!readUint8(message, "mode", true, 0, 1, &parsed.mode, error)) return false;
  if (!readUint8(message, "lift", false, 2, 2, &parsed.lift, error)) return false;
  if (!readUint8(message, "tilt", false, 3, 3, &parsed.tilt, error)) return false;
  if (!readUint8(message, "lift_speed_percent", false, 0, 100,
                 &parsed.liftSpeedPercent, error)) {
    return false;
  }
  if (!readUint8(message, "tilt_speed_percent", false, 0, 100,
                 &parsed.tiltSpeedPercent, error)) {
    return false;
  }

  parsed.frameId = defaultFrameId;
  const QJsonValue headerValue = message.value(QStringLiteral("header"));
  if (!headerValue.isUndefined() && !headerValue.isNull()) {
    if (!headerValue.isObject()) {
      if (error != nullptr) *error = QStringLiteral("KeyboardControl.msg.header 必须是对象");
      return false;
    }
    const QJsonValue frameValue =
        headerValue.toObject().value(QStringLiteral("frame_id"));
    if (!frameValue.isUndefined() && !frameValue.isNull()) {
      if (!frameValue.isString()) {
        if (error != nullptr) {
          *error = QStringLiteral("KeyboardControl.msg.header.frame_id 必须是字符串");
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
