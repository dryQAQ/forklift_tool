#pragma once

#include <QString>
#include <QStringList>
#include <QVector>
#include <forklift_perception_business/PerceptionSuiteMetadata.h>
#include <yaml-cpp/yaml.h>

namespace forklift_perception_console {
struct BoxConfig { double length{1.0}; double width{1.0}; double height{1.0}; double x{0.0}; double y{0.0}; double z{0.0}; double recommendedSpeedKmh{1.0}; };
struct NamedBox { QString key; bool enabled{true}; BoxConfig box; QString sourceId; };
struct ReferencePointConfig { double x{0.0}; double y{0.0}; double z{0.0}; };
struct ZoneConfig {
  bool enabled{true};
  ReferencePointConfig referencePoint;
  QStringList cloudSources;
  QVector<NamedBox> decelBoxes;
  QVector<NamedBox> stopBoxes;
  ZoneConfig() {
    cloudSources.append(QStringLiteral("fused"));
    decelBoxes.append(NamedBox{QStringLiteral("decel"), true, BoxConfig{}});
    stopBoxes.append(NamedBox{QStringLiteral("stop"), true, BoxConfig{}});
  }
};
using RearForkConfig = ZoneConfig;
// 真实区域组为权威模型，旧字段仅兼容旧草稿。 / Actual groups are authoritative; old fields support legacy drafts.
struct RegionGroup {
  QString id;
  ZoneConfig zone;
};
struct DirectionGroups {
  QString direction;
  bool enabled{true};
  QVector<RegionGroup> groups;
};
struct Profile {
  int schemaVersion{2}; QString profileId{"default"}; QString name{"默认叉车感知参数"}; QString description; int version{1}; bool enabled{true};
  QString vehicleId{"forklift-01"};
  forklift_perception_business::PerceptionSuiteMetadata suiteMetadata;
  QVector<DirectionGroups> directionGroups;
  // Editable direction offsets. Effective points are vehicle geometry plus
  // these offsets; the four zone referencePoint fields are compatibility
  // caches populated by normalizeProfileReferences().
  ReferencePointConfig frontReferenceOffset;
  ReferencePointConfig rearReferenceOffset;
  ReferencePointConfig leftReferenceOffset;
  ReferencePointConfig rightReferenceOffset;
  bool bodyEnabled{true}; QString geometryMode{"adjacent"}; ZoneConfig front; ZoneConfig left; ZoneConfig right;
  bool rearEnabled{true}; RearForkConfig rearLeftFork; RearForkConfig rearRightFork;
  bool routeEnabled{true}; double startOffset{0.0}; BoxConfig routeStop; BoxConfig routeDecel;
};
// 固定工况身份不能降级为普通套件。 / Reserved condition identities cannot become ordinary suites.
inline bool isOperatingConditionSuite(const QString& id) {
  return id == QStringLiteral("special_rotation") ||
      id == QStringLiteral("special_pickup_approach") ||
      id == QStringLiteral("special_unloading");
}
inline QString suiteKindForId(const QString& id) {
  if (id == QStringLiteral("special_rotation")) return QStringLiteral("rotation");
  if (id == QStringLiteral("special_pickup_approach")) return QStringLiteral("pickup_approach");
  if (id == QStringLiteral("special_unloading")) return QStringLiteral("unloading");
  return QStringLiteral("base");
}
class ProfileModel {
public:
  static bool loadFile(const QString& path, Profile& profile, QString& error);
  static bool saveFile(const QString& path, const Profile& profile, QString& error);
  static bool validate(const Profile& profile, QString& error);
  // Non-blocking coverage warnings for saving. / 保存时使用的非阻断覆盖提示。
  static QStringList missingSafetyBoxWarnings(const Profile& profile);
  static QStringList rearForkInputWarnings(const Profile& profile);
  static QStringList findProfileFiles(const QString& directory);
  static BoxConfig readBox(const YAML::Node& node, const BoxConfig& defaults);
  static void writeBox(YAML::Emitter& out, const BoxConfig& box);
};
}
