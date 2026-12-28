// SPDX-License-Identifier: GPL-2.0-only
#include "pcd2grid/convert.h"

#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include "pcd2grid/errors.h"
#include "pcd2grid/ground.h"
#include "pcd2grid/pcd.h"
#include "pcd2grid/raster.h"

namespace pcd2grid {
namespace {

FilterSettings makeFilterSettings(const ConversionConfig& config) {
    FilterSettings filter;
    filter.groundMethod = groundMethodName(config.ground.method);
    filter.hasGroundZ = config.ground.hasGroundZ;
    filter.groundZ = config.ground.groundZ;
    filter.groundThreshold = config.ground.threshold;
    filter.groundGrid = config.ground.gridSize;
    filter.groundWindow = config.ground.maxWindow;
    filter.groundSlope = config.ground.slope;
    filter.hasMaxHeight = config.ground.hasMaxHeight;
    filter.maxHeight = config.ground.maxHeight;
    filter.hasMaxZ = config.ground.hasMaxZ;
    filter.maxZ = config.ground.maxZ;
    filter.minPoints = config.raster.minPoints;
    return filter;
}

} // namespace

ConversionResult convertPoints(
    const PointCloud& points,
    const ConversionConfig& config) {
    config.validate();
    const std::uint64_t inputCount = static_cast<std::uint64_t>(points.size());
    PointCloud valid;
    valid.reserve(points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (std::isfinite(points[i].x) && std::isfinite(points[i].y) &&
            std::isfinite(points[i].z)) {
            valid.push_back(points[i]);
        }
    }
    if (valid.empty()) {
        throw EmptyPointCloudError("point cloud has no valid XYZ points");
    }

    const GroundRemovalResult ground =
        removeGround(valid, config.ground, config.raster.maxCells);
    if (ground.obstacles.empty()) {
        throw NoObstacleError(
            "no non-ground points remain; lower groundThreshold or check "
            "groundZ/maxHeight/maxZ");
    }

    GridMap map = rasterize(ground.obstacles, config.raster, &valid);
    ConversionResult result;
    result.counts.input = inputCount;
    result.counts.valid = static_cast<std::uint64_t>(valid.size());
    result.counts.ground = ground.groundCount;
    result.counts.projected = static_cast<std::uint64_t>(ground.obstacles.size());
    result.grid = std::move(map);
    result.grid.metadata.points = result.counts;
    result.grid.metadata.filter = makeFilterSettings(config);
    result.grid.metadata.schemaVersion = 1;
    result.grid.metadata.generatorName = "pcd2grid";
    result.grid.metadata.generatorVersion = versionString();
    result.retainedPoints = ground.obstacles;
    return result;
}

ConversionResult convertPcd(
    std::istream& in,
    const ConversionConfig& config,
    const std::string& inputPcd) {
    const PointCloud points = readPcd(in);
    ConversionResult result = convertPoints(points, config);
    if (!inputPcd.empty()) {
        result.grid.metadata.inputPcd = inputPcd;
    }
    return result;
}

ConversionResult convertPcdFile(
    const std::string& path,
    const ConversionConfig& config) {
    const PointCloud points = readPcdFile(path);
    ConversionResult result = convertPoints(points, config);
    result.grid.metadata.inputPcd = path;
    return result;
}

} // namespace pcd2grid
