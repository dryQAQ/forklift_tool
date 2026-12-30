#ifndef FORKLIFT_NAV_DEPLOY_JSON_BATCH_NODE_GENERATOR_H
#define FORKLIFT_NAV_DEPLOY_JSON_BATCH_NODE_GENERATOR_H

#include <QString>
#include <QVector>

#include "forklift_nav_deploy/json/json_map_document.h"

namespace forklift_nav {
namespace jsonv2 {

enum class JsonBatchNodeDirection {
    Forward,
    Backward,
    Left,
    Right,
    ForwardLeft,
    ForwardRight,
    BackwardLeft,
    BackwardRight,
    CustomAngle
};

struct JsonBatchNodeRequest {
    JsonPoint basePosition;
    JsonQuaternion baseQuaternion;
    int count = 1;
    double distance = 2.0;
    JsonBatchNodeDirection direction = JsonBatchNodeDirection::Forward;
    // TXT compatibility: custom angles are absolute map yaw values in degrees.
    double customAngleDegrees = 0.0;
    bool alignWithBase = false;
};

bool generateJsonBatchNodePoses(const JsonBatchNodeRequest& request,
                                QVector<JsonPoint>* positions,
                                QVector<JsonQuaternion>* quaternions,
                                QString* errorMessage = nullptr);

double jsonQuaternionYaw(const JsonQuaternion& quaternion);

}  // namespace jsonv2
}  // namespace forklift_nav

#endif
