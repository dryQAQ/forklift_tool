#include "forklift_perception_console/vehicle_model.h"
#include "forklift_perception_console/profile_model.h"

#include <cmath>
#include <exception>
#include <string>

#include <yaml-cpp/yaml.h>

namespace forklift_perception_console {
namespace {
bool finitePositive(double value) {
  return std::isfinite(value) && value > 0.0;
}

ReferencePointConfig offsetFor(const Profile& profile, VehicleReference reference) {
  switch (reference) {
    case VehicleReference::Front: return profile.frontReferenceOffset;
    case VehicleReference::Rear: return profile.rearReferenceOffset;
    case VehicleReference::Left: return profile.leftReferenceOffset;
    case VehicleReference::Right: return profile.rightReferenceOffset;
  }
  return {};
}

void setPoint(ReferencePointConfig* target, const VehiclePoint& point) {
  if (!target) return;
  target->x = point.x; target->y = point.y; target->z = point.z;
}
}

VehiclePoint VehicleModel::referencePoint(VehicleReference reference) const {
  const double centerX = length / 2.0 - rearOverhang;
  const double centerZ = height / 2.0;
  switch (reference) {
    case VehicleReference::Front:
      return VehiclePoint{length - rearOverhang, 0.0, centerZ};
    case VehicleReference::Rear:
      return VehiclePoint{-rearOverhang, 0.0, centerZ};
    case VehicleReference::Left:
      return VehiclePoint{centerX, width / 2.0, centerZ};
    case VehicleReference::Right:
      return VehiclePoint{centerX, -width / 2.0, centerZ};
  }
  return VehiclePoint{};
}

VehiclePoint resolveReferencePoint(const VehicleModel& model,
                                   VehicleReference reference,
                                   const ReferencePointConfig& offset) {
  const VehiclePoint base = model.referencePoint(reference);
  return VehiclePoint{base.x + offset.x, base.y + offset.y, base.z + offset.z};
}

VehiclePoint resolveProfileReference(const Profile& profile,
                                     const VehicleModel& model,
                                     VehicleReference reference) {
  return resolveReferencePoint(model, reference, offsetFor(profile, reference));
}

void normalizeProfileReferences(Profile* profile, const VehicleModel& model) {
  if (!profile) return;
  setPoint(&profile->front.referencePoint,
           resolveReferencePoint(model, VehicleReference::Front,
                                 profile->frontReferenceOffset));
  setPoint(&profile->left.referencePoint,
           resolveReferencePoint(model, VehicleReference::Left,
                                 profile->leftReferenceOffset));
  setPoint(&profile->right.referencePoint,
           resolveReferencePoint(model, VehicleReference::Right,
                                 profile->rightReferenceOffset));
  const VehiclePoint rear = resolveReferencePoint(
      model, VehicleReference::Rear, profile->rearReferenceOffset);
  setPoint(&profile->rearLeftFork.referencePoint, rear);
  setPoint(&profile->rearRightFork.referencePoint, rear);
}

QString VehicleModel::geometryWarning() const {
  if (!hasWheelbase || !hasFrontOverhang) return {};
  const double derivedLength = wheelbase + frontOverhang + rearOverhang;
  if (std::fabs(derivedLength - length) <= 0.01) return {};
  return QStringLiteral("车辆几何告警：wheelbase + front_overhang + rear_overhang = %1 m，与 length = %2 m 不一致；感知基准点仍按 length 和 rear_overhang 计算。")
      .arg(derivedLength, 0, 'f', 3)
      .arg(length, 0, 'f', 3);
}

bool VehicleModelLoader::loadFile(const QString& path, VehicleModel& model,
                                  QString& error) {
  try {
    const YAML::Node root = YAML::LoadFile(path.toStdString());
    const YAML::Node vehicle = root["vehicle_model"];
    if (!vehicle || !vehicle.IsMap()) {
      error = QStringLiteral("车辆参数缺少 vehicle_model 映射");
      return false;
    }
    const char* required[] = {"vehicle_id", "length", "width", "height", "rear_overhang"};
    for (const char* key : required) {
      if (!vehicle[key]) {
        error = QStringLiteral("车辆参数缺少 %1").arg(QString::fromLatin1(key));
        return false;
      }
    }
    VehicleModel loaded;
    loaded.vehicleId = QString::fromStdString(vehicle["vehicle_id"].as<std::string>());
    if (vehicle["model_name"]) loaded.modelName = QString::fromStdString(vehicle["model_name"].as<std::string>());
    if (vehicle["model_version"]) loaded.modelVersion = QString::fromStdString(vehicle["model_version"].as<std::string>());
    loaded.length = vehicle["length"].as<double>();
    loaded.width = vehicle["width"].as<double>();
    loaded.height = vehicle["height"].as<double>();
    loaded.rearOverhang = vehicle["rear_overhang"].as<double>();
    if (vehicle["wheelbase"]) {
      loaded.wheelbase = vehicle["wheelbase"].as<double>();
      loaded.hasWheelbase = true;
    }
    if (vehicle["front_overhang"]) {
      loaded.frontOverhang = vehicle["front_overhang"].as<double>();
      loaded.hasFrontOverhang = true;
    }
    if (!validate(loaded, error)) return false;
    model = loaded;
    return true;
  } catch (const std::exception& exception) {
    error = QString::fromUtf8(exception.what());
    return false;
  }
}

bool VehicleModelLoader::validate(const VehicleModel& model, QString& error) {
  if (model.vehicleId.trimmed().isEmpty()) {
    error = QStringLiteral("车辆参数 vehicle_id 不能为空");
    return false;
  }
  if (!finitePositive(model.length) || !finitePositive(model.width) ||
      !finitePositive(model.height)) {
    error = QStringLiteral("车辆 length、width、height 必须为有限正数");
    return false;
  }
  if (!std::isfinite(model.rearOverhang) || model.rearOverhang < 0.0 ||
      model.rearOverhang >= model.length) {
    error = QStringLiteral("车辆 rear_overhang 必须大于等于 0 且小于 length");
    return false;
  }
  if (model.hasWheelbase && !finitePositive(model.wheelbase)) {
    error = QStringLiteral("车辆 wheelbase 必须为有限正数");
    return false;
  }
  if (model.hasFrontOverhang && (!std::isfinite(model.frontOverhang) ||
                                 model.frontOverhang < 0.0)) {
    error = QStringLiteral("车辆 front_overhang 必须为有限非负数");
    return false;
  }
  return true;
}

}  // namespace forklift_perception_console
