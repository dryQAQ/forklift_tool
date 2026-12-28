#pragma once

#include <QString>

namespace forklift_perception_console {

struct Profile;
struct ReferencePointConfig;

struct VehiclePoint {
  double x{0.0};
  double y{0.0};
  double z{0.0};
};

enum class VehicleReference { Front, Rear, Left, Right };

struct VehicleModel {
  QString vehicleId;
  QString modelName;
  QString modelVersion;
  double length{0.0};
  double width{0.0};
  double height{0.0};
  double rearOverhang{0.0};
  double wheelbase{0.0};
  double frontOverhang{0.0};
  bool hasWheelbase{false};
  bool hasFrontOverhang{false};

  VehiclePoint referencePoint(VehicleReference reference) const;
  QString geometryWarning() const;
};

class VehicleModelLoader {
public:
  static bool loadFile(const QString& path, VehicleModel& model, QString& error);
  static bool validate(const VehicleModel& model, QString& error);
};

VehiclePoint resolveReferencePoint(const VehicleModel& model,
                                   VehicleReference reference,
                                   const ReferencePointConfig& offset);
VehiclePoint resolveProfileReference(const Profile& profile,
                                     const VehicleModel& model,
                                     VehicleReference reference);
void normalizeProfileReferences(Profile* profile, const VehicleModel& model);

}  // namespace forklift_perception_console
