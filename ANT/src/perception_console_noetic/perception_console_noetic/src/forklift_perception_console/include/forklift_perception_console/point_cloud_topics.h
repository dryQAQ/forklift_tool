#pragma once

#include <QString>

namespace forklift_perception_console {

inline QString fusedPointCloudTopic() {
  return QStringLiteral("/forklift_perception/points_fused");
}

// All enabled sensors before processing filters. / 所有启用雷达的滤波前标定云。
inline QString fullCalibrationPointCloudTopic() {
  return QStringLiteral("/forklift_perception/debug/points_fused");
}

inline QString pointCloudTopicForSelection(const QString& selection) {
  if (selection == QStringLiteral("fused")) return fusedPointCloudTopic();
  return QStringLiteral("/forklift_perception/%1/filtered").arg(selection);
}

}  // namespace forklift_perception_console
