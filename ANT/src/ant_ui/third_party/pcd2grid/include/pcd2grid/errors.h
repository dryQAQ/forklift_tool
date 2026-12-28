// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <stdexcept>
#include <string>

namespace pcd2grid {

/// Base class for all pcd2grid errors.
class Error : public std::runtime_error {
public:
    explicit Error(const std::string& message) : std::runtime_error(message) {}
    explicit Error(const char* message) : std::runtime_error(message) {}
};

/// File open/read/write failure.
class IoError : public Error {
public:
    using Error::Error;
};

/// Invalid or unsupported PCD content.
class PcdFormatError : public Error {
public:
    using Error::Error;
};

/// Invalid configuration, point array or output path.
class ParameterError : public Error {
public:
    using Error::Error;
};

/// No points, or no finite XYZ points.
class EmptyPointCloudError : public Error {
public:
    using Error::Error;
};

/// No retained obstacle points, or no pixel reaches min_points.
class NoObstacleError : public Error {
public:
    using Error::Error;
};

} // namespace pcd2grid
