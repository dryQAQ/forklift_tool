// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <iosfwd>
#include <string>

#include "pcd2grid/config.h"
#include "pcd2grid/types.h"

namespace pcd2grid {

/// Full in-memory pipeline: finite filter -> ground removal -> height
/// filters -> rasterization. Throws EmptyPointCloudError/NoObstacleError when
/// no retained obstacle point exists.
ConversionResult convertPoints(
    const PointCloud& points,
    const ConversionConfig& config = ConversionConfig());

ConversionResult convertPcd(
    std::istream& in,
    const ConversionConfig& config = ConversionConfig(),
    const std::string& inputPcd = std::string());

ConversionResult convertPcdFile(
    const std::string& path,
    const ConversionConfig& config = ConversionConfig());

} // namespace pcd2grid
