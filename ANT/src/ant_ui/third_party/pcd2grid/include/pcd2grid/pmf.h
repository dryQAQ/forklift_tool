// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstdint>
#include <vector>

#include "pcd2grid/types.h"

namespace pcd2grid {

struct PmfParams {
    double gridSize = 0.5;
    int initialWindow = 3;
    int maxWindow = 33;
    double heightThresh = 0.30;
    double slope = 0.15;
    bool hasClassThresh = false;
    double classThresh = 0.0;
    bool interpolate = true;
};

struct PmfResult {
    std::vector<std::uint8_t> groundMask;
    std::vector<double> groundHeight; // nx * ny when requested
    int nx = 0;
    int ny = 0;
    double xMin = 0.0;
    double yMin = 0.0;
};

/// Progressive morphological filter ground/object separation.
///
/// This mirrors dimian.py (Zhang et al., IEEE TGRS 2003): a grid of minimum
/// heights, nearest-neighbour filling, progressive grey opening with a
/// reflected boundary, and a height-threshold classification.
PmfResult progressiveMorphologicalFilter(
    const PointCloud& points,
    const PmfParams& params,
    bool returnGroundHeight = false);

} // namespace pcd2grid
