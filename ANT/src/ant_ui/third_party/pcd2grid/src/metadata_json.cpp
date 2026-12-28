// SPDX-License-Identifier: GPL-2.0-only
#include "pcd2grid/metadata_json.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

#include "pcd2grid/errors.h"

namespace pcd2grid {
namespace {

std::string quote(const std::string& value) {
    std::string result;
    result.reserve(value.size() + 2);
    result.push_back('"');
    static const char* hex = "0123456789abcdef";
    for (std::size_t i = 0; i < value.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(value[i]);
        switch (c) {
            case '"':
                result += "\\\"";
                break;
            case '\\':
                result += "\\\\";
                break;
            case '\b':
                result += "\\b";
                break;
            case '\f':
                result += "\\f";
                break;
            case '\n':
                result += "\\n";
                break;
            case '\r':
                result += "\\r";
                break;
            case '\t':
                result += "\\t";
                break;
            default:
                if (c < 0x20) {
                    result += "\\u00";
                    result.push_back(hex[(c >> 4) & 0x0fu]);
                    result.push_back(hex[c & 0x0fu]);
                } else {
                    result.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    result.push_back('"');
    return result;
}

std::string formatDouble(double value) {
    if (!std::isfinite(value)) {
        throw ParameterError("metadata contains a non-finite number");
    }
    if (value == 0.0) {
        return "0";
    }
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    for (int precision = 1; precision <= 17; ++precision) {
        stream.str(std::string());
        stream.clear();
        stream << std::setprecision(precision) << value;
        const std::string text = stream.str();
        std::istringstream parser(text);
        parser.imbue(std::locale::classic());
        double parsed = 0.0;
        if ((parser >> parsed) && parsed == value) {
            return text;
        }
    }
    stream.str(std::string());
    stream.clear();
    stream << std::setprecision(17) << value;
    return stream.str();
}

std::string numberArray(const double* values, int count) {
    std::string result = "[";
    for (int i = 0; i < count; ++i) {
        if (i != 0) {
            result += ", ";
        }
        result += formatDouble(values[i]);
    }
    result += "]";
    return result;
}

std::string matrixJson(const Matrix3x3& matrix) {
    std::string result = "[";
    for (int row = 0; row < 3; ++row) {
        if (row != 0) {
            result += ", ";
        }
        result += numberArray(matrix.m[row], 3);
    }
    result += "]";
    return result;
}

std::string boundsJson(const Bounds2D& bounds) {
    const double minValues[2] = {bounds.minX, bounds.minY};
    const double maxValues[2] = {bounds.maxX, bounds.maxY};
    return std::string("{\"min\": ") + numberArray(minValues, 2) +
           ", \"max\": " + numberArray(maxValues, 2) + "}";
}

std::string pointsJson(const PointCounts& points) {
    std::ostringstream stream;
    stream << "{\"input\": " << points.input
           << ", \"valid\": " << points.valid
           << ", \"ground\": " << points.ground
           << ", \"projected\": " << points.projected << "}";
    return stream.str();
}

std::string filterJson(const FilterSettings& filter) {
    std::ostringstream stream;
    stream << "{"
           << "\"ground_method\": " << quote(filter.groundMethod) << ", "
           << "\"ground_z\": "
           << (filter.hasGroundZ ? formatDouble(filter.groundZ) : std::string("null"))
           << ", "
           << "\"ground_threshold\": " << formatDouble(filter.groundThreshold) << ", "
           << "\"ground_grid\": " << formatDouble(filter.groundGrid) << ", "
           << "\"ground_window\": " << filter.groundWindow << ", "
           << "\"ground_slope\": " << formatDouble(filter.groundSlope) << ", "
           << "\"max_height\": "
           << (filter.hasMaxHeight ? formatDouble(filter.maxHeight) : std::string("null"))
           << ", "
           << "\"max_z\": "
           << (filter.hasMaxZ ? formatDouble(filter.maxZ) : std::string("null"))
           << ", "
           << "\"min_points\": " << filter.minPoints << "}";
    return stream.str();
}

} // namespace

std::string metadataToJson(const Metadata& metadata) {
    std::string json = "{\n";
    bool first = true;
    const auto member = [&json, &first](const std::string& key,
                                        const std::string& value) {
        if (!first) {
            json += ",\n";
        }
        first = false;
        json += "  ";
        json += quote(key);
        json += ": ";
        json += value;
    };

    member("projection", quote(metadata.projection));
    member("width_px", std::to_string(metadata.widthPx));
    member("height_px", std::to_string(metadata.heightPx));
    member("resolution_m_per_pixel", formatDouble(metadata.resolutionMPerPixel));
    member("scale_pixels_per_meter", formatDouble(metadata.scalePixelsPerMeter));
    member("size_m", numberArray(metadata.sizeM, 2));
    member("center_world_xy_m", numberArray(metadata.centerWorldXYM, 2));
    member("center_pixel_uv", numberArray(metadata.centerPixelUV, 2));
    member("origin_lower_left_xy_m", numberArray(metadata.originLowerLeftXYM, 2));
    member("bounds_world_xy_m", boundsJson(metadata.boundsWorldXYM));
    member("pixel_center_to_world_matrix",
           matrixJson(metadata.pixelCenterToWorldMatrix));
    member("world_to_pixel_center_matrix",
           matrixJson(metadata.worldToPixelCenterMatrix));
    member("pixel_convention", quote(metadata.pixelConvention));
    member("point_to_pixel_formula", quote(metadata.pointToPixelFormula));
    member("colors", std::string("{\"obstacle\": ") +
                         std::to_string(metadata.obstacleColor) +
                         ", \"background\": " +
                         std::to_string(metadata.backgroundColor) + "}");
    member("occupied_pixels", std::to_string(metadata.occupiedPixels));
    member("background_note", quote(metadata.backgroundNote));
    if (!metadata.inputPcd.empty()) {
        member("input_pcd", quote(metadata.inputPcd));
    }
    if (!metadata.image.empty()) {
        member("image", quote(metadata.image));
    }
    member("points", pointsJson(metadata.points));
    member("filter", filterJson(metadata.filter));
    member("schema_version", std::to_string(metadata.schemaVersion));
    member("generator", std::string("{\"name\": ") + quote(metadata.generatorName) +
                            ", \"version\": " + quote(metadata.generatorVersion) + "}");
    json += "\n}";
    return json;
}

} // namespace pcd2grid
