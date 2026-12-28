#ifndef FORKLIFT_NAV_DEPLOY_JSON_GEOMETRY_TRANSFORM_H
#define FORKLIFT_NAV_DEPLOY_JSON_GEOMETRY_TRANSFORM_H

#include <cmath>

#include "forklift_nav_deploy/json/json_map_document.h"

namespace forklift_nav {
namespace jsonv2 {

struct JsonGeometryWorldPose {
    JsonPoint position;
    JsonQuaternion orientation;
};

inline JsonQuaternion normalizedQuaternion(const JsonQuaternion& value) {
    const double norm = std::sqrt(value.x * value.x + value.y * value.y +
                                  value.z * value.z + value.w * value.w);
    if (!std::isfinite(norm) || norm < 1e-9) return JsonQuaternion();
    return JsonQuaternion{value.x / norm, value.y / norm,
                          value.z / norm, value.w / norm};
}

inline JsonPoint rotatePoint(const JsonQuaternion& quaternion,
                             const JsonPoint& point) {
    const JsonQuaternion q = normalizedQuaternion(quaternion);
    return JsonPoint{
        (1.0 - 2.0 * (q.y*q.y + q.z*q.z)) * point.x +
            2.0 * (q.x*q.y - q.z*q.w) * point.y +
            2.0 * (q.x*q.z + q.y*q.w) * point.z,
        2.0 * (q.x*q.y + q.z*q.w) * point.x +
            (1.0 - 2.0 * (q.x*q.x + q.z*q.z)) * point.y +
            2.0 * (q.y*q.z - q.x*q.w) * point.z,
        2.0 * (q.x*q.z - q.y*q.w) * point.x +
            2.0 * (q.y*q.z + q.x*q.w) * point.y +
            (1.0 - 2.0 * (q.x*q.x + q.y*q.y)) * point.z};
}

inline bool isRenderableGeometry(const JsonGeometry& geometry) {
    return geometry.shape == QStringLiteral("box") &&
        std::isfinite(geometry.size.x) && geometry.size.x > 0.0 &&
        std::isfinite(geometry.size.y) && geometry.size.y > 0.0 &&
        std::isfinite(geometry.size.z) && geometry.size.z > 0.0 &&
        std::isfinite(geometry.posePosition.x) &&
        std::isfinite(geometry.posePosition.y) &&
        std::isfinite(geometry.posePosition.z) &&
        std::isfinite(geometry.poseYaw);
}

inline bool geometryWorldPose(const JsonNode& node, const JsonGeometry& geometry,
                              JsonGeometryWorldPose* result) {
    if (!result || !isRenderableGeometry(geometry)) return false;
    const JsonQuaternion nodeOrientation = normalizedQuaternion(node.quaternion);
    const JsonPoint offset = rotatePoint(nodeOrientation, geometry.posePosition);
    result->position = JsonPoint{node.position.x + offset.x,
                                 node.position.y + offset.y,
                                 node.position.z + offset.z};

    const double halfYaw = geometry.poseYaw * 0.5;
    const JsonQuaternion localYaw{0.0, 0.0, std::sin(halfYaw), std::cos(halfYaw)};
    result->orientation = normalizedQuaternion(JsonQuaternion{
        nodeOrientation.w * localYaw.x + nodeOrientation.x * localYaw.w +
            nodeOrientation.y * localYaw.z - nodeOrientation.z * localYaw.y,
        nodeOrientation.w * localYaw.y - nodeOrientation.x * localYaw.z +
            nodeOrientation.y * localYaw.w + nodeOrientation.z * localYaw.x,
        nodeOrientation.w * localYaw.z + nodeOrientation.x * localYaw.y -
            nodeOrientation.y * localYaw.x + nodeOrientation.z * localYaw.w,
        nodeOrientation.w * localYaw.w - nodeOrientation.x * localYaw.x -
            nodeOrientation.y * localYaw.y - nodeOrientation.z * localYaw.z});
    return true;
}

}  // namespace jsonv2
}  // namespace forklift_nav

#endif
