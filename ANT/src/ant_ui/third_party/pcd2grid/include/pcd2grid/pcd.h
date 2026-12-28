// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <string>

#include "pcd2grid/types.h"

namespace pcd2grid {

/// Parse a PCD file already loaded in memory. Supports ascii, binary and
/// binary_compressed (PCL single-block LZF format).
PointCloud parsePcd(const std::uint8_t* data, std::size_t size);

/// Read all remaining bytes from a stream and parse them as PCD.
PointCloud readPcd(std::istream& in);

/// Read a PCD file. On Windows, prefer the Qt overload for non-ASCII paths.
PointCloud readPcdFile(const std::string& path);

/// Write an XYZ-only binary PCD (the same layout as the Python
/// --save-non-ground output).
void writePcdBinary(std::ostream& out, const PointCloud& points);
void writePcdBinaryFile(const std::string& path, const PointCloud& points);

} // namespace pcd2grid
