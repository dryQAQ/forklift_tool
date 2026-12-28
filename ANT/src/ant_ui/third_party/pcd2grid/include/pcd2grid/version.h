// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#define PCD2GRID_VERSION_MAJOR 0
#define PCD2GRID_VERSION_MINOR 1
#define PCD2GRID_VERSION_PATCH 0
#define PCD2GRID_VERSION_STRING "0.1.0"

namespace pcd2grid {

inline const char* versionString() {
    return PCD2GRID_VERSION_STRING;
}

} // namespace pcd2grid
