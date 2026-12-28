// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace pcd2grid {
namespace detail {

/// 1D squared Euclidean distance transform with source index recovery.
/// f[i] is 0 for a source and infinity otherwise; arbitrary finite f is also
/// accepted. Ties prefer the smaller source index.
inline void edt1d(
    const std::vector<double>& f,
    std::vector<double>& distance,
    std::vector<int>& argument) {
    const int n = static_cast<int>(f.size());
    const double infinity = std::numeric_limits<double>::infinity();
    distance.assign(static_cast<std::size_t>(n), infinity);
    argument.assign(static_cast<std::size_t>(n), -1);
    if (n == 0) {
        return;
    }

    std::vector<int> v(static_cast<std::size_t>(n));
    std::vector<double> z(static_cast<std::size_t>(n) + 1);
    int k = -1;

    for (int q = 0; q < n; ++q) {
        if (!std::isfinite(f[static_cast<std::size_t>(q)])) {
            continue;
        }
        if (k < 0) {
            k = 0;
            v[0] = q;
            z[0] = -infinity;
            z[1] = infinity;
            continue;
        }
        double s = 0.0;
        while (true) {
            const int vk = v[static_cast<std::size_t>(k)];
            const double denominator = 2.0 * static_cast<double>(q) -
                                       2.0 * static_cast<double>(vk);
            s = ((f[static_cast<std::size_t>(q)] + static_cast<double>(q) * q) -
                 (f[static_cast<std::size_t>(vk)] + static_cast<double>(vk) * vk)) /
                denominator;
            if (s <= z[static_cast<std::size_t>(k)] && k > 0) {
                --k;
                continue;
            }
            break;
        }
        ++k;
        v[static_cast<std::size_t>(k)] = q;
        z[static_cast<std::size_t>(k)] = s;
        z[static_cast<std::size_t>(k + 1)] = infinity;
    }

    if (k < 0) {
        return;
    }
    int j = 0;
    for (int q = 0; q < n; ++q) {
        while (j < k && z[static_cast<std::size_t>(j + 1)] < static_cast<double>(q)) {
            ++j;
        }
        const int vj = v[static_cast<std::size_t>(j)];
        const double delta = static_cast<double>(q - vj);
        distance[static_cast<std::size_t>(q)] =
            delta * delta + f[static_cast<std::size_t>(vj)];
        argument[static_cast<std::size_t>(q)] = vj;
    }
}

/// Exact Euclidean nearest-source index for every empty cell of an ix*ny+iy
/// grid. Source cells point to themselves. Ties are resolved deterministically:
/// smaller ix first, then smaller iy. The result is not guaranteed to match
/// SciPy's tie choice, but distances are identical.
inline void nearestSourceIndices(
    const std::vector<std::uint8_t>& isSource,
    int nx,
    int ny,
    std::vector<int>& sourceIndex,
    std::vector<double>* distanceSquared = nullptr) {
    const std::size_t count = static_cast<std::size_t>(nx) * static_cast<std::size_t>(ny);
    const double infinity = std::numeric_limits<double>::infinity();
    sourceIndex.assign(count, -1);
    if (distanceSquared != nullptr) {
        distanceSquared->assign(count, infinity);
    }
    if (nx <= 0 || ny <= 0 || isSource.size() != count) {
        return;
    }

    bool hasAny = false;
    for (std::size_t i = 0; i < count; ++i) {
        if (isSource[i] != 0) {
            hasAny = true;
            break;
        }
    }
    if (!hasAny) {
        return;
    }

    std::vector<double> horizontal(count, infinity);
    std::vector<int> nearestY(count, -1);

    for (int ix = 0; ix < nx; ++ix) {
        const std::size_t row = static_cast<std::size_t>(ix) * static_cast<std::size_t>(ny);
        int lastSource = -1;
        for (int iy = 0; iy < ny; ++iy) {
            const std::size_t index = row + static_cast<std::size_t>(iy);
            if (isSource[index] != 0) {
                lastSource = iy;
            }
            if (lastSource >= 0) {
                const double delta = static_cast<double>(iy - lastSource);
                horizontal[index] = delta * delta;
                nearestY[index] = lastSource;
            }
        }
        int nextSource = -1;
        for (int iy = ny - 1; iy >= 0; --iy) {
            const std::size_t index = row + static_cast<std::size_t>(iy);
            if (isSource[index] != 0) {
                nextSource = iy;
            }
            if (nextSource < 0) {
                continue;
            }
            const double delta = static_cast<double>(nextSource - iy);
            const double candidate = delta * delta;
            if (candidate < horizontal[index]) {
                horizontal[index] = candidate;
                nearestY[index] = nextSource;
            }
        }
    }

    std::vector<double> f(static_cast<std::size_t>(nx));
    std::vector<double> d;
    std::vector<int> arg;
    for (int iy = 0; iy < ny; ++iy) {
        for (int ix = 0; ix < nx; ++ix) {
            f[static_cast<std::size_t>(ix)] =
                horizontal[static_cast<std::size_t>(ix) * static_cast<std::size_t>(ny) +
                           static_cast<std::size_t>(iy)];
        }
        edt1d(f, d, arg);
        for (int ix = 0; ix < nx; ++ix) {
            const int sourceX = arg[static_cast<std::size_t>(ix)];
            if (sourceX < 0) {
                continue;
            }
            const int sourceY =
                nearestY[static_cast<std::size_t>(sourceX) * static_cast<std::size_t>(ny) +
                         static_cast<std::size_t>(iy)];
            if (sourceY < 0) {
                continue;
            }
            const std::size_t index =
                static_cast<std::size_t>(ix) * static_cast<std::size_t>(ny) +
                static_cast<std::size_t>(iy);
            sourceIndex[index] =
                sourceX * ny + sourceY;
            if (distanceSquared != nullptr) {
                (*distanceSquared)[index] = d[static_cast<std::size_t>(ix)];
            }
        }
    }
}

} // namespace detail
} // namespace pcd2grid
