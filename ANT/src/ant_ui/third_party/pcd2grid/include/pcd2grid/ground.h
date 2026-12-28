// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstdint>

#include "pcd2grid/config.h"
#include "pcd2grid/types.h"

namespace pcd2grid {

/// Remove ground points and apply maxHeight/maxZ filters.
///
/// The input must contain finite XYZ values. The returned points/obstacles
/// preserve the input order.
GroundRemovalResult removeGround(
    const PointCloud& points,
    const GroundFilterConfig& config = GroundFilterConfig(),
    std::uint64_t maxCells = 20000000);

} // namespace pcd2grid
