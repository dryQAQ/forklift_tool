// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <string>

#include "pcd2grid/types.h"

namespace pcd2grid {

/// Serialize Metadata to the same JSON schema as the Python tool.
/// The returned string has no trailing newline and contains no NaN/Infinity.
std::string metadataToJson(const Metadata& metadata);

} // namespace pcd2grid
