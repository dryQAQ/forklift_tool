#pragma once

#include "forklift_perception_console/profile_model.h"
#include "forklift_perception_console/vehicle_model.h"

#include <forklift_perception_business/Forklift3DProtectionConfigSnapshot.h>
#include <forklift_perception_business/ForkliftTrajectoryEvaluatorConfigSnapshot.h>

namespace forklift_perception_console {

Profile protectionProfileFromSnapshot(
    const forklift_perception_business::Forklift3DProtectionConfigSnapshot& snapshot,
    const VehicleModel& vehicle_model,
    QString* compatibility_warning = nullptr);

void applyProfileToProtectionSnapshot(
    const Profile& profile, const VehicleModel& vehicle_model,
    forklift_perception_business::Forklift3DProtectionConfigSnapshot* snapshot);

void applyEvaluatorSnapshotToProfile(
    const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& snapshot,
    Profile* profile);

void applyProfileToEvaluatorSnapshot(
    const Profile& profile,
    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* snapshot);

}  // namespace forklift_perception_console
