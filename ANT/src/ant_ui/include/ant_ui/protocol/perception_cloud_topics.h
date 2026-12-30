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
      QStringLiteral("/forklift_perception/bleft/filtered"),
      QStringLiteral("/forklift_perception/bright/filtered"),
      QStringLiteral("/forklift_perception/left/filtered"),
      QStringLiteral("/forklift_perception/right/filtered"),
      QStringLiteral("/forklift_perception/main/filtered"),
      QStringLiteral("/forklift_perception/top/filtered"),
      QStringLiteral("/forklift_perception/points_fused")};
  return topics.contains(topic);
}

}  // namespace protocol
}  // namespace ant_ui

#endif
