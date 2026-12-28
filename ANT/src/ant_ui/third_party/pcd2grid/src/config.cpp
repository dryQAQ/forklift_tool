// SPDX-License-Identifier: GPL-2.0-only
#include "pcd2grid/config.h"

#include <cmath>
#include <string>

#include "pcd2grid/errors.h"

namespace pcd2grid {
namespace {

void requireFinite(double value, const char* name) {
    if (!std::isfinite(value)) {
        throw ParameterError(std::string(name) + " must be finite");
    }
}

void requireFiniteNonNegative(double value, const char* name) {
    if (!std::isfinite(value) || value < 0.0) {
        throw ParameterError(std::string(name) + " must be finite and non-negative");
    }
}

} // namespace

void GroundFilterConfig::validate() const {
    if (method != GroundMethod::Pmf && method != GroundMethod::Height) {
        throw ParameterError("ground method must be pmf or height");
    }
    if (hasGroundZ) {
        requireFinite(groundZ, "groundZ");
    }
    if (method == GroundMethod::Height && !hasGroundZ) {
        throw ParameterError("height mode requires groundZ");
    }
    requireFiniteNonNegative(threshold, "groundThreshold");
    if (!std::isfinite(gridSize) || gridSize <= 0.0) {
        throw ParameterError("groundGrid must be finite and greater than zero");
    }
    if (maxWindow < 3 || (maxWindow % 2) == 0) {
        throw ParameterError("groundWindow must be an odd integer of at least 3");
    }
    requireFiniteNonNegative(slope, "groundSlope");
    if (hasMaxHeight) {
        if (!std::isfinite(maxHeight) || maxHeight <= threshold) {
            throw ParameterError("maxHeight must be finite and greater than groundThreshold");
        }
    }
    if (hasMaxZ) {
        requireFinite(maxZ, "maxZ");
    }
}

void RasterConfig::validate() const {
    if (!std::isfinite(resolution) || resolution <= 0.0) {
        throw ParameterError("resolution must be finite and greater than zero");
    }
    requireFiniteNonNegative(padding, "padding");
    if (minPoints < 1) {
        throw ParameterError("minPoints must be a positive integer");
    }
    if (maxCells < 1) {
        throw ParameterError("maxCells must be a positive integer");
    }
}

void ConversionConfig::validate() const {
    ground.validate();
    raster.validate();
}

std::string groundMethodName(GroundMethod method) {
    switch (method) {
        case GroundMethod::Pmf:
            return "pmf";
        case GroundMethod::Height:
            return "height";
    }
    throw ParameterError("ground method must be pmf or height");
}

} // namespace pcd2grid
