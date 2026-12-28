// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "pcd2grid/version.h"

namespace pcd2grid {

struct Point3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

using PointCloud = std::vector<Point3>;

struct PointCounts {
    std::uint64_t input = 0;
    std::uint64_t valid = 0;
    std::uint64_t ground = 0;
    std::uint64_t projected = 0;
};

struct Bounds2D {
    double minX = 0.0;
    double minY = 0.0;
    double maxX = 0.0;
    double maxY = 0.0;
};

struct Matrix3x3 {
    double m[3][3] = {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
};

struct FilterSettings {
    std::string groundMethod;
    bool hasGroundZ = false;
    double groundZ = 0.0;
    double groundThreshold = 0.3;
    double groundGrid = 0.5;
    int groundWindow = 33;
    double groundSlope = 0.15;
    bool hasMaxHeight = false;
    double maxHeight = 0.0;
    bool hasMaxZ = false;
    double maxZ = 0.0;
    int minPoints = 1;
};

struct Metadata {
    std::string projection;
    int widthPx = 0;
    int heightPx = 0;
    double resolutionMPerPixel = 0.0;
    double scalePixelsPerMeter = 0.0;
    double sizeM[2] = {0.0, 0.0};
    double centerWorldXYM[2] = {0.0, 0.0};
    double centerPixelUV[2] = {0.0, 0.0};
    double originLowerLeftXYM[2] = {0.0, 0.0};
    Bounds2D boundsWorldXYM;
    Matrix3x3 pixelCenterToWorldMatrix;
    Matrix3x3 worldToPixelCenterMatrix;
    std::string pixelConvention;
    std::string pointToPixelFormula;
    int obstacleColor = 0;
    int backgroundColor = 255;
    std::uint64_t occupiedPixels = 0;
    std::string backgroundNote;
    std::string inputPcd;
    std::string image;
    PointCounts points;
    FilterSettings filter;
    int schemaVersion = 1;
    std::string generatorName = "pcd2grid";
    std::string generatorVersion = PCD2GRID_VERSION_STRING;
};

struct GridMap {
    int width = 0;
    int height = 0;
    double originX = 0.0;
    double originY = 0.0;
    double resolution = 0.0;
    std::vector<std::uint8_t> pixels; // row-major, 0 = obstacle, 255 = background
    Metadata metadata;

    std::uint8_t at(int u, int v) const;
    bool contains(int u, int v) const;
    void worldToPixel(double x, double y, int& u, int& v) const;
    void pixelCenterToWorld(double u, double v, double& x, double& y) const;
};

struct GroundRemovalResult {
    PointCloud points;
    std::vector<std::uint8_t> groundMask;
    std::vector<std::uint8_t> keepMask;
    std::vector<double> groundHeight;
    PointCloud obstacles;
    std::uint64_t groundCount = 0;
};

struct ConversionResult {
    GridMap grid;
    PointCloud retainedPoints;
    PointCounts counts;
};

} // namespace pcd2grid
