// SPDX-License-Identifier: GPL-2.0-only
#include "pcd2grid/pmf.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "detail/edt.h"
#include "detail/morphology.h"
#include "pcd2grid/errors.h"

namespace pcd2grid {
namespace {

void validateParams(const PmfParams& params) {
    if (!std::isfinite(params.gridSize) || params.gridSize <= 0.0) {
        throw ParameterError("PMF gridSize must be finite and greater than zero");
    }
    if (params.initialWindow < 1 || params.maxWindow < 3) {
        throw ParameterError("PMF window sizes are invalid");
    }
    if (!std::isfinite(params.heightThresh) || params.heightThresh < 0.0) {
        throw ParameterError("PMF heightThresh must be finite and non-negative");
    }
    if (!std::isfinite(params.slope) || params.slope < 0.0) {
        throw ParameterError("PMF slope must be finite and non-negative");
    }
    if (params.hasClassThresh && !std::isfinite(params.classThresh)) {
        throw ParameterError("PMF classThresh must be finite");
    }
}

double sampleBilinear(
    const std::vector<double>& grid,
    int nx,
    int ny,
    double fx,
    double fy) {
    const int x0 = std::max(0, std::min(nx - 1, static_cast<int>(std::floor(fx))));
    const int y0 = std::max(0, std::min(ny - 1, static_cast<int>(std::floor(fy))));
    const int x1 = std::min(x0 + 1, nx - 1);
    const int y1 = std::min(y0 + 1, ny - 1);
    const double wx = std::max(0.0, std::min(1.0, fx - static_cast<double>(x0)));
    const double wy = std::max(0.0, std::min(1.0, fy - static_cast<double>(y0)));
    const std::size_t x0Row = static_cast<std::size_t>(x0) * static_cast<std::size_t>(ny);
    const std::size_t x1Row = static_cast<std::size_t>(x1) * static_cast<std::size_t>(ny);
    return (1.0 - wx) * (1.0 - wy) * grid[x0Row + static_cast<std::size_t>(y0)] +
           wx * (1.0 - wy) * grid[x1Row + static_cast<std::size_t>(y0)] +
           (1.0 - wx) * wy * grid[x0Row + static_cast<std::size_t>(y1)] +
           wx * wy * grid[x1Row + static_cast<std::size_t>(y1)];
}

} // namespace

PmfResult progressiveMorphologicalFilter(
    const PointCloud& points,
    const PmfParams& params,
    bool returnGroundHeight) {
    validateParams(params);
    if (points.empty()) {
        throw EmptyPointCloudError("PMF input point cloud is empty");
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (!std::isfinite(points[i].x) || !std::isfinite(points[i].y) ||
            !std::isfinite(points[i].z)) {
            throw ParameterError("PMF input contains non-finite XYZ values");
        }
    }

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

    const double gridSize = params.gridSize;
    const std::uint64_t nx64 = static_cast<std::uint64_t>(
        std::ceil((xMax - xMin) / gridSize)) + 1u;
    const std::uint64_t ny64 = static_cast<std::uint64_t>(
        std::ceil((yMax - yMin) / gridSize)) + 1u;
    if (nx64 > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) ||
        ny64 > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
        throw ParameterError("PMF grid dimensions are too large");
    }
    const int nx = static_cast<int>(nx64);
    const int ny = static_cast<int>(ny64);
    if (nx64 > std::numeric_limits<std::uint64_t>::max() / ny64) {
        throw ParameterError("PMF grid dimensions overflow");
    }
    const std::uint64_t cellCount64 = nx64 * ny64;
    if (cellCount64 > static_cast<std::uint64_t>(
                           std::numeric_limits<int>::max()) ||
        cellCount64 > static_cast<std::uint64_t>(
                           std::numeric_limits<std::size_t>::max() / sizeof(double))) {
        throw ParameterError("PMF grid is too large");
    }
    const std::size_t cellCount = static_cast<std::size_t>(cellCount64);

    const double infinity = std::numeric_limits<double>::infinity();
    std::vector<double> surface(cellCount, infinity);
    std::vector<std::uint8_t> hasPoint(cellCount, 0);

    for (std::size_t i = 0; i < points.size(); ++i) {
        int ix = static_cast<int>(std::floor((points[i].x - xMin) / gridSize));
        int iy = static_cast<int>(std::floor((points[i].y - yMin) / gridSize));
        ix = std::max(0, std::min(nx - 1, ix));
        iy = std::max(0, std::min(ny - 1, iy));
        const std::size_t index =
            static_cast<std::size_t>(ix) * static_cast<std::size_t>(ny) +
            static_cast<std::size_t>(iy);
        if (points[i].z < surface[index]) {
            surface[index] = points[i].z;
        }
        hasPoint[index] = 1;
    }

    std::vector<int> nearest;
    detail::nearestSourceIndices(hasPoint, nx, ny, nearest, nullptr);
    for (std::size_t i = 0; i < cellCount; ++i) {
        if (hasPoint[i] == 0) {
            if (nearest[i] < 0) {
                throw ParameterError("PMF nearest-neighbour fill failed");
            }
            surface[i] = surface[static_cast<std::size_t>(nearest[i])];
        }
    }

    std::vector<double> groundHeight = surface;
    std::vector<double> current = surface;

    int window = params.initialWindow | 1;
    const int maxWindow = params.maxWindow | 1;
    while (window <= maxWindow) {
        std::vector<double> opened = detail::greyOpen(current, nx, ny, window);
        const double threshold = params.heightThresh +
                                 params.slope * static_cast<double>(window) * gridSize;
        for (std::size_t i = 0; i < cellCount; ++i) {
            if (current[i] - opened[i] > threshold) {
                groundHeight[i] = opened[i];
            }
        }
        current.swap(opened);
        window = window * 2 + 1;
    }

    const double classThreshold =
        params.hasClassThresh ? params.classThresh : params.heightThresh;
    PmfResult result;
    result.nx = nx;
    result.ny = ny;
    result.xMin = xMin;
    result.yMin = yMin;
    result.groundMask.assign(points.size(), 0);

    for (std::size_t i = 0; i < points.size(); ++i) {
        int ix = static_cast<int>(std::floor((points[i].x - xMin) / gridSize));
        int iy = static_cast<int>(std::floor((points[i].y - yMin) / gridSize));
        ix = std::max(0, std::min(nx - 1, ix));
        iy = std::max(0, std::min(ny - 1, iy));
        double groundZ = 0.0;
        if (params.interpolate) {
            const double fx = (points[i].x - xMin) / gridSize - 0.5;
            const double fy = (points[i].y - yMin) / gridSize - 0.5;
            groundZ = sampleBilinear(groundHeight, nx, ny, fx, fy);
        } else {
            groundZ = groundHeight[static_cast<std::size_t>(ix) *
                                        static_cast<std::size_t>(ny) +
                                    static_cast<std::size_t>(iy)];
        }
        result.groundMask[i] = points[i].z <= groundZ + classThreshold ? 1u : 0u;
    }

    if (returnGroundHeight) {
        result.groundHeight.swap(groundHeight);
    }
    return result;
}

} // namespace pcd2grid
