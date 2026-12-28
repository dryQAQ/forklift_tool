// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstddef>
#include <vector>

namespace pcd2grid {
namespace detail {

/// SciPy ndimage mode='reflect' (half-sample symmetric) index mapping.
inline int reflectIndex(int index, int size) {
    if (size <= 1) {
        return 0;
    }
    const int period = 2 * size;
    int k = index % period;
    if (k < 0) {
        k += period;
    }
    if (k >= size) {
        k = period - 1 - k;
    }
    return k;
}

/// Sliding minimum/maximum of a line, with reflected boundaries.
inline std::vector<double> slidingExtreme(
    const std::vector<double>& values,
    int window,
    bool maximum) {
    const int n = static_cast<int>(values.size());
    std::vector<double> result(static_cast<std::size_t>(n), 0.0);
    if (n == 0) {
        return result;
    }
    if (window < 1) {
        window = 1;
    }
    const int radius = window / 2;
    const int extendedLength = n + 2 * radius;
    std::vector<double> extended(static_cast<std::size_t>(extendedLength));
    for (int i = 0; i < extendedLength; ++i) {
        extended[static_cast<std::size_t>(i)] =
            values[static_cast<std::size_t>(reflectIndex(i - radius, n))];
    }

    std::vector<int> queue(static_cast<std::size_t>(extendedLength));
    int head = 0;
    int tail = 0;
    for (int i = 0; i < extendedLength; ++i) {
        const double value = extended[static_cast<std::size_t>(i)];
        while (head < tail) {
            const double back = extended[static_cast<std::size_t>(queue[tail - 1])];
            const bool remove = maximum ? (back <= value) : (back >= value);
            if (!remove) {
                break;
            }
            --tail;
        }
        queue[static_cast<std::size_t>(tail++)] = i;
        while (queue[head] < i - window + 1) {
            ++head;
        }
        if (i >= window - 1) {
            result[static_cast<std::size_t>(i - window + 1)] =
                extended[static_cast<std::size_t>(queue[head])];
        }
    }
    return result;
}

/// Separable rectangular min/max filter on an ix*ny+iy grid.
inline std::vector<double> extremeFilter2D(
    const std::vector<double>& grid,
    int nx,
    int ny,
    int window,
    bool maximum) {
    std::vector<double> temporary(static_cast<std::size_t>(nx) * static_cast<std::size_t>(ny));
    std::vector<double> result(static_cast<std::size_t>(nx) * static_cast<std::size_t>(ny));
    std::vector<double> line;

    line.resize(static_cast<std::size_t>(ny));
    for (int ix = 0; ix < nx; ++ix) {
        for (int iy = 0; iy < ny; ++iy) {
            line[static_cast<std::size_t>(iy)] =
                grid[static_cast<std::size_t>(ix) * static_cast<std::size_t>(ny) +
                     static_cast<std::size_t>(iy)];
        }
        const std::vector<double> filtered = slidingExtreme(line, window, maximum);
        for (int iy = 0; iy < ny; ++iy) {
            temporary[static_cast<std::size_t>(ix) * static_cast<std::size_t>(ny) +
                      static_cast<std::size_t>(iy)] = filtered[static_cast<std::size_t>(iy)];
        }
    }

    line.resize(static_cast<std::size_t>(nx));
    for (int iy = 0; iy < ny; ++iy) {
        for (int ix = 0; ix < nx; ++ix) {
            line[static_cast<std::size_t>(ix)] =
                temporary[static_cast<std::size_t>(ix) * static_cast<std::size_t>(ny) +
                          static_cast<std::size_t>(iy)];
        }
        const std::vector<double> filtered = slidingExtreme(line, window, maximum);
        for (int ix = 0; ix < nx; ++ix) {
            result[static_cast<std::size_t>(ix) * static_cast<std::size_t>(ny) +
                   static_cast<std::size_t>(iy)] = filtered[static_cast<std::size_t>(ix)];
        }
    }
    return result;
}

/// Grey opening = erosion followed by dilation, matching
/// scipy.ndimage.grey_opening(..., mode='reflect').
inline std::vector<double> greyOpen(
    const std::vector<double>& grid,
    int nx,
    int ny,
    int window) {
    const std::vector<double> eroded = extremeFilter2D(grid, nx, ny, window, false);
    return extremeFilter2D(eroded, nx, ny, window, true);
}

} // namespace detail
} // namespace pcd2grid
