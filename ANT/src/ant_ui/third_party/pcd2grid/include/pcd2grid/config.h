// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstdint>
#include <string>

namespace pcd2grid {

enum class GroundMethod {
    Pmf,
    Height
};

struct GroundFilterConfig {
    GroundMethod method = GroundMethod::Pmf;
    bool hasGroundZ = false;
    double groundZ = 0.0;
    double threshold = 0.3;
    double gridSize = 0.5;
    int maxWindow = 33;
    double slope = 0.15;
    bool hasMaxHeight = false;
    double maxHeight = 0.0;
    bool hasMaxZ = false;
    double maxZ = 0.0;

    void validate() const;

    static GroundFilterConfig fixedHeight(double groundZ, double threshold = 0.3) {
        GroundFilterConfig config;
        config.method = GroundMethod::Height;
        config.hasGroundZ = true;
        config.groundZ = groundZ;
        config.threshold = threshold;
        return config;
    }
};

struct RasterConfig {
    double resolution = 0.05;
    double padding = 1.0;
    int minPoints = 1;
    std::uint64_t maxCells = 20000000;

    void validate() const;
};

struct ConversionConfig {
    GroundFilterConfig ground;
    RasterConfig raster;

    void validate() const;
};

std::string groundMethodName(GroundMethod method);

} // namespace pcd2grid
