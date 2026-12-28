// SPDX-License-Identifier: GPL-2.0-only
#include "pcd2grid/ground.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "pcd2grid/errors.h"
#include "pcd2grid/pmf.h"

namespace pcd2grid {

GroundRemovalResult removeGround(
    const PointCloud& points,
    const GroundFilterConfig& config,
    std::uint64_t maxCells) {
    config.validate();
    if (maxCells < 1) {
        throw ParameterError("maxCells must be a positive integer");
    }
    if (points.empty()) {
        throw EmptyPointCloudError("point cloud is empty");
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (!std::isfinite(points[i].x) || !std::isfinite(points[i].y) ||
            !std::isfinite(points[i].z)) {
            throw ParameterError("point cloud contains non-finite XYZ values");
        }
    }

    GroundRemovalResult result;
    result.points = points;
    result.groundMask.assign(points.size(), 0);
    result.keepMask.assign(points.size(), 0);
    result.groundHeight.assign(points.size(), 0.0);

    if (config.method == GroundMethod::Height) {
        const double groundZ = config.groundZ;
        for (std::size_t i = 0; i < points.size(); ++i) {
            result.groundHeight[i] = groundZ;
            result.groundMask[i] =
                points[i].z <= groundZ + config.threshold ? 1u : 0u;
        }
    } else {
        double xMin = points[0].x;
        double xMax = points[0].x;
        double yMin = points[0].y;
        double yMax = points[0].y;
        for (std::size_t i = 1; i < points.size(); ++i) {
            xMin = std::min(xMin, points[i].x);
            xMax = std::max(xMax, points[i].x);
            yMin = std::min(yMin, points[i].y);
            yMax = std::max(yMax, points[i].y);
        }
        const std::uint64_t nx = static_cast<std::uint64_t>(
            std::ceil((xMax - xMin) / config.gridSize)) + 1u;
        const std::uint64_t ny = static_cast<std::uint64_t>(
            std::ceil((yMax - yMin) / config.gridSize)) + 1u;
        if (nx > maxCells || ny > maxCells || nx > maxCells / ny) {
            throw ParameterError("ground grid is too large; increase groundGrid or check outliers");
        }

        PmfParams params;
        params.gridSize = config.gridSize;
        params.maxWindow = config.maxWindow;
        params.heightThresh = config.threshold;
        params.slope = config.slope;
        params.interpolate = false;
        params.hasClassThresh = false;
        const PmfResult pmf =
            progressiveMorphologicalFilter(points, params, true);
        if (pmf.nx <= 0 || pmf.ny <= 0 ||
            pmf.groundHeight.size() !=
                static_cast<std::size_t>(pmf.nx) * static_cast<std::size_t>(pmf.ny)) {
            throw ParameterError("PMF returned an invalid ground height grid");
        }
        result.groundMask = pmf.groundMask;
        for (std::size_t i = 0; i < points.size(); ++i) {
            int ix = static_cast<int>(
                std::floor((points[i].x - pmf.xMin) / config.gridSize));
            int iy = static_cast<int>(
                std::floor((points[i].y - pmf.yMin) / config.gridSize));
            ix = std::max(0, std::min(pmf.nx - 1, ix));
            iy = std::max(0, std::min(pmf.ny - 1, iy));
            result.groundHeight[i] =
                pmf.groundHeight[static_cast<std::size_t>(ix) *
                                     static_cast<std::size_t>(pmf.ny) +
                                 static_cast<std::size_t>(iy)];
        }
    }

    result.obstacles.reserve(points.size());
    std::uint64_t groundCount = 0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const bool isGround = result.groundMask[i] != 0;
        if (isGround) {
            ++groundCount;
        }
        bool keep = !isGround;
        if (keep && config.hasMaxHeight) {
            keep = points[i].z <= result.groundHeight[i] + config.maxHeight;
        }
        if (keep && config.hasMaxZ) {
            keep = points[i].z <= config.maxZ;
        }
        result.keepMask[i] = keep ? 1u : 0u;
        if (keep) {
            result.obstacles.push_back(points[i]);
        }
    }
    result.groundCount = groundCount;
    return result;
}

} // namespace pcd2grid
