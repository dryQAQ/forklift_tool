#ifndef ANT_UI_PROTOCOL_PERCEPTION_CLOUD_TOPICS_H
#define ANT_UI_PROTOCOL_PERCEPTION_CLOUD_TOPICS_H

#include <QStringList>

namespace ant_ui
{
namespace protocol
{

inline bool isPerceptionCloudTopic(const QString& topic)
{
  static const QStringList topics{
      QStringLiteral("/forklift_perception/debug/bleft/calibration"),
      QStringLiteral("/forklift_perception/debug/bright/calibration"),
      QStringLiteral("/forklift_perception/debug/left/calibration"),
      QStringLiteral("/forklift_perception/debug/right/calibration"),
      QStringLiteral("/forklift_perception/debug/main/calibration"),
      QStringLiteral("/forklift_perception/debug/top/calibration"),
      QStringLiteral("/forklift_perception/debug/points_fused")};
  return topics.contains(topic);
}

}  // namespace protocol
}  // namespace ant_ui

#endif
