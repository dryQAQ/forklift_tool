// SPDX-License-Identifier: GPL-2.0-only
#include "pcd2grid/raster.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "pcd2grid/errors.h"

namespace pcd2grid {

std::uint8_t GridMap::at(int u, int v) const {
    return pixels[static_cast<std::size_t>(v) * static_cast<std::size_t>(width) +
                  static_cast<std::size_t>(u)];
}

bool GridMap::contains(int u, int v) const {
    return u >= 0 && v >= 0 && u < width && v < height;
}

void GridMap::worldToPixel(double x, double y, int& u, int& v) const {
    u = static_cast<int>(std::floor((x - originX) / resolution));
    v = height - 1 - static_cast<int>(std::floor((y - originY) / resolution));
}

void GridMap::pixelCenterToWorld(double u, double v, double& x, double& y) const {
    x = originX + (u + 0.5) * resolution;
    y = originY + (static_cast<double>(height) - 0.5 - v) * resolution;
}

GridMap rasterize(
    const PointCloud& obstacles,
    const RasterConfig& config,
    const PointCloud* boundsPoints) {
    config.validate();
    if (obstacles.empty()) {
        throw EmptyPointCloudError("obstacle point cloud is empty");
    }
    const PointCloud& bounds = boundsPoints != nullptr ? *boundsPoints : obstacles;
    if (bounds.empty()) {
        throw EmptyPointCloudError("bounds point cloud is empty");
    }
    for (std::size_t i = 0; i < bounds.size(); ++i) {
        if (!std::isfinite(bounds[i].x) || !std::isfinite(bounds[i].y)) {
            throw ParameterError("bounds point cloud contains non-finite XY values");
        }
    }
    for (std::size_t i = 0; i < obstacles.size(); ++i) {
        if (!std::isfinite(obstacles[i].x) || !std::isfinite(obstacles[i].y)) {
            throw ParameterError("obstacle point cloud contains non-finite XY values");
        }
    }

    double minX = bounds[0].x;
    double maxX = bounds[0].x;
    double minY = bounds[0].y;
    double maxY = bounds[0].y;
    for (std::size_t i = 1; i < bounds.size(); ++i) {
        minX = std::min(minX, bounds[i].x);
        maxX = std::max(maxX, bounds[i].x);
        minY = std::min(minY, bounds[i].y);
        maxY = std::max(maxY, bounds[i].y);
    }

    const double resolution = config.resolution;
    const long long paddingPx = static_cast<long long>(
        std::ceil(config.padding / resolution));
    const double originX =
        std::floor(minX / resolution) * resolution -
        static_cast<double>(paddingPx) * resolution;
    const double originY =
        std::floor(minY / resolution) * resolution -
        static_cast<double>(paddingPx) * resolution;
    const long long lastCellX = static_cast<long long>(
        std::floor((maxX - originX) / resolution));
    const long long lastCellY = static_cast<long long>(
        std::floor((maxY - originY) / resolution));
    const long long width64 = lastCellX + 1 + paddingPx;
    const long long height64 = lastCellY + 1 + paddingPx;
    if (width64 <= 0 || height64 <= 0 ||
        width64 > static_cast<long long>(std::numeric_limits<int>::max()) ||
        height64 > static_cast<long long>(std::numeric_limits<int>::max())) {
        throw ParameterError("image dimensions are invalid or too large");
    }
    const int width = static_cast<int>(width64);
    const int height = static_cast<int>(height64);
    const std::uint64_t cells =
        static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
    if (cells > config.maxCells) {
        throw ParameterError("image is too large; increase resolution or check outliers");
    }

    std::vector<std::uint32_t> counts(static_cast<std::size_t>(cells), 0u);
    for (std::size_t i = 0; i < obstacles.size(); ++i) {
        const long long u = static_cast<long long>(
            std::floor((obstacles[i].x - originX) / resolution));
        const long long rawV = static_cast<long long>(
            std::floor((obstacles[i].y - originY) / resolution));
        const long long v = static_cast<long long>(height) - 1 - rawV;
        if (u < 0 || v < 0 || u >= width64 || v >= height64) {
            throw ParameterError("obstacle point lies outside the bounds point range");
        }
        ++counts[static_cast<std::size_t>(v) * static_cast<std::size_t>(width) +
                 static_cast<std::size_t>(u)];
    }

    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(cells), 255u);
    std::uint64_t occupiedPixels = 0;
    for (std::size_t i = 0; i < counts.size(); ++i) {
        if (counts[i] >= static_cast<std::uint32_t>(config.minPoints)) {
            pixels[i] = 0u;
            ++occupiedPixels;
        }
    }
    if (occupiedPixels == 0) {
        throw NoObstacleError("no pixel reaches minPoints; lower the threshold or adjust ground filtering");
    }

    GridMap map;
    map.width = width;
    map.height = height;
    map.originX = originX;
    map.originY = originY;
    map.resolution = resolution;
    map.pixels.swap(pixels);

    Metadata& metadata = map.metadata;
    metadata.projection = "XY; +X right, +Y up; Z is height; input unit assumed meters";
    metadata.widthPx = width;
    metadata.heightPx = height;
    metadata.resolutionMPerPixel = resolution;
    metadata.scalePixelsPerMeter = 1.0 / resolution;
    metadata.sizeM[0] = static_cast<double>(width) * resolution;
    metadata.sizeM[1] = static_cast<double>(height) * resolution;
    metadata.centerWorldXYM[0] =
        originX + static_cast<double>(width) * resolution / 2.0;
    metadata.centerWorldXYM[1] =
        originY + static_cast<double>(height) * resolution / 2.0;
    metadata.centerPixelUV[0] = (static_cast<double>(width) - 1.0) / 2.0;
    metadata.centerPixelUV[1] = (static_cast<double>(height) - 1.0) / 2.0;
    metadata.originLowerLeftXYM[0] = originX;
    metadata.originLowerLeftXYM[1] = originY;
    metadata.boundsWorldXYM.minX = originX;
    metadata.boundsWorldXYM.minY = originY;
    metadata.boundsWorldXYM.maxX =
        originX + static_cast<double>(width) * resolution;
    metadata.boundsWorldXYM.maxY =
        originY + static_cast<double>(height) * resolution;

    metadata.pixelCenterToWorldMatrix.m[0][0] = resolution;
    metadata.pixelCenterToWorldMatrix.m[0][1] = 0.0;
    metadata.pixelCenterToWorldMatrix.m[0][2] = originX + resolution / 2.0;
    metadata.pixelCenterToWorldMatrix.m[1][0] = 0.0;
    metadata.pixelCenterToWorldMatrix.m[1][1] = -resolution;
    metadata.pixelCenterToWorldMatrix.m[1][2] =
        originY + (static_cast<double>(height) - 0.5) * resolution;
    metadata.pixelCenterToWorldMatrix.m[2][0] = 0.0;
    metadata.pixelCenterToWorldMatrix.m[2][1] = 0.0;
    metadata.pixelCenterToWorldMatrix.m[2][2] = 1.0;

    metadata.worldToPixelCenterMatrix.m[0][0] = 1.0 / resolution;
    metadata.worldToPixelCenterMatrix.m[0][1] = 0.0;
    metadata.worldToPixelCenterMatrix.m[0][2] =
        -(originX + resolution / 2.0) / resolution;
    metadata.worldToPixelCenterMatrix.m[1][0] = 0.0;
    metadata.worldToPixelCenterMatrix.m[1][1] = -1.0 / resolution;
    metadata.worldToPixelCenterMatrix.m[1][2] =
        (originY + (static_cast<double>(height) - 0.5) * resolution) / resolution;
    metadata.worldToPixelCenterMatrix.m[2][0] = 0.0;
    metadata.worldToPixelCenterMatrix.m[2][1] = 0.0;
    metadata.worldToPixelCenterMatrix.m[2][2] = 1.0;

    metadata.pixelConvention = "u right, v down; (0,0) is top-left pixel center";
    metadata.pointToPixelFormula =
        "u=floor((x-origin_x)/resolution); v=height-1-floor((y-origin_y)/resolution)";
    metadata.obstacleColor = 0;
    metadata.backgroundColor = 255;
    metadata.occupiedPixels = occupiedPixels;
    metadata.backgroundNote =
        "White means no retained obstacle evidence, not verified free space.";
    return map;
}

} // namespace pcd2grid
