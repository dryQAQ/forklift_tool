#include "forklift_nav_deploy/json/json_batch_node_generator.h"

#include <cmath>

namespace forklift_nav {
namespace jsonv2 {
namespace {

constexpr double kPi = 3.14159265358979323846;

bool finitePoint(const JsonPoint& point) {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

JsonQuaternion normalizedQuaternion(const JsonQuaternion& quaternion) {
    const double norm = std::sqrt(
        quaternion.x * quaternion.x + quaternion.y * quaternion.y +
        quaternion.z * quaternion.z + quaternion.w * quaternion.w);
    if (!std::isfinite(norm) || norm < 1e-9) return JsonQuaternion();
    return {quaternion.x / norm, quaternion.y / norm,
            quaternion.z / norm, quaternion.w / norm};
}

}  // namespace

double jsonQuaternionYaw(const JsonQuaternion& quaternion) {
    const JsonQuaternion normalized = normalizedQuaternion(quaternion);
    return std::atan2(
        2.0 * (normalized.w * normalized.z + normalized.x * normalized.y),
        1.0 - 2.0 * (normalized.y * normalized.y + normalized.z * normalized.z));
}

bool generateJsonBatchNodePoses(const JsonBatchNodeRequest& request,
                                QVector<JsonPoint>* positions,
                                QVector<JsonQuaternion>* quaternions,
                                QString* errorMessage) {
    if (positions) positions->clear();
    if (quaternions) quaternions->clear();
    if (!positions || !quaternions) {
        if (errorMessage) *errorMessage = QStringLiteral("输出容器不能为空");
        return false;
    }
    if (request.count < 1 || request.count > 100 || !std::isfinite(request.distance) ||
        request.distance <= 0.0 || !finitePoint(request.basePosition) ||
        !std::isfinite(request.customAngleDegrees)) {
        if (errorMessage) *errorMessage = QStringLiteral("批量添加参数无效");
        return false;
    }

    const JsonQuaternion baseQuaternion = normalizedQuaternion(request.baseQuaternion);
    const double baseYaw = jsonQuaternionYaw(baseQuaternion);
    double pathYaw = baseYaw;
    switch (request.direction) {
    case JsonBatchNodeDirection::Forward: break;
    case JsonBatchNodeDirection::Backward: pathYaw += kPi; break;
    case JsonBatchNodeDirection::Left: pathYaw += kPi / 2.0; break;
    case JsonBatchNodeDirection::Right: pathYaw -= kPi / 2.0; break;
    case JsonBatchNodeDirection::ForwardLeft: pathYaw += kPi / 4.0; break;
    case JsonBatchNodeDirection::ForwardRight: pathYaw -= kPi / 4.0; break;
    case JsonBatchNodeDirection::BackwardLeft: pathYaw += 3.0 * kPi / 4.0; break;
    case JsonBatchNodeDirection::BackwardRight: pathYaw -= 3.0 * kPi / 4.0; break;
    case JsonBatchNodeDirection::CustomAngle:
        pathYaw = request.customAngleDegrees * kPi / 180.0;
        break;
    }

    const JsonQuaternion pathQuaternion{
        0.0, 0.0, std::sin(pathYaw / 2.0), std::cos(pathYaw / 2.0)};
    positions->reserve(request.count);
    quaternions->reserve(request.count);
    for (int index = 1; index <= request.count; ++index) {
        const double step = index * request.distance;
        positions->push_back({request.basePosition.x + step * std::cos(pathYaw),
                              request.basePosition.y + step * std::sin(pathYaw),
                              request.basePosition.z});
        quaternions->push_back(request.alignWithBase ? baseQuaternion : pathQuaternion);
    }
    return true;
}

}  // namespace jsonv2
}  // namespace forklift_nav
