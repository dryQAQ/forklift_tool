// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "pcd2grid/config.h"
#include "pcd2grid/types.h"

namespace pcd2grid {

/// Rasterize obstacle XY coordinates into an 8-bit occupancy image.
///
/// boundsPoints controls the image extent (typically all valid points,
/// including ground). When nullptr, the obstacle cloud itself defines the
/// extent. Image rows are ordered from +Y (top) to -Y (bottom); columns from
/// -X (left) to +X (right).
GridMap rasterize(
    const PointCloud& obstacles,
    const RasterConfig& config = RasterConfig(),
    const PointCloud* boundsPoints = nullptr);

} // namespace pcd2grid
