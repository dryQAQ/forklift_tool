// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace pcd2grid {
namespace detail {

/// liblzf-compatible decompressor used by PCD DATA binary_compressed.
/// Returns false on malformed input or size mismatch.
inline bool lzfDecompress(
    const std::uint8_t* input,
    std::size_t inputSize,
    std::vector<std::uint8_t>& output,
    std::size_t expectedSize) {
    output.clear();
    if (expectedSize == 0) {
        return inputSize == 0;
    }
    if (input == nullptr) {
        return false;
    }
    output.reserve(expectedSize);

    std::size_t ip = 0;
    while (ip < inputSize) {
        const std::uint32_t ctrl = input[ip++];
        if (ctrl < 32u) {
            const std::size_t length = static_cast<std::size_t>(ctrl) + 1u;
            if (length > inputSize - ip) {
                return false;
            }
            if (length > expectedSize - output.size()) {
                return false;
            }
            output.insert(output.end(), input + ip, input + ip + length);
            ip += length;
        } else {
            std::size_t length = static_cast<std::size_t>(ctrl >> 5);
            std::size_t offset = (static_cast<std::size_t>(ctrl & 0x1fu) << 8) + 1u;
            if (length == 7u) {
                if (ip >= inputSize) {
                    return false;
                }
                length += input[ip++];
            }
            if (ip >= inputSize) {
                return false;
            }
            offset += input[ip++];
            length += 2u;
            if (offset > output.size()) {
                return false;
            }
            if (length > expectedSize - output.size()) {
                return false;
            }
            std::size_t ref = output.size() - offset;
            for (std::size_t i = 0; i < length; ++i) {
                const std::uint8_t value = output[ref++];
                output.push_back(value);
            }
        }
    }
    return output.size() == expectedSize;
}

} // namespace detail
} // namespace pcd2grid
