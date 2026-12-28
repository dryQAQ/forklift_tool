// SPDX-License-Identifier: GPL-2.0-only
#include "pcd2grid/pcd.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "pcd2grid/errors.h"
#include "detail/lzf.h"

namespace pcd2grid {
namespace {

struct PcdHeader {
    std::vector<std::string> fields;
    std::vector<int> sizes;
    std::vector<char> types;
    std::vector<int> counts;
    std::uint64_t points = 0;
    std::string encoding;
    std::size_t dataOffset = 0;
};

std::string trim(const std::string& value) {
    std::size_t begin = 0;
    while (begin < value.size() &&
           std::isspace(static_cast<unsigned char>(value[begin])) != 0) {
        ++begin;
    }
    std::size_t end = value.size();
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) {
        --end;
    }
    return value.substr(begin, end - begin);
}

std::string upper(std::string value) {
    for (std::size_t i = 0; i < value.size(); ++i) {
        value[i] = static_cast<char>(
            std::toupper(static_cast<unsigned char>(value[i])));
    }
    return value;
}

std::vector<std::string> splitWhitespace(const std::string& line) {
    std::vector<std::string> tokens;
    std::istringstream stream(line);
    std::string token;
    while (stream >> token) {
        tokens.push_back(token);
    }
    return tokens;
}

std::uint64_t parseUInt(const std::string& text, const char* what) {
    try {
        std::size_t used = 0;
        const unsigned long long value = std::stoull(text, &used, 10);
        if (used != text.size()) {
            throw PcdFormatError(std::string("invalid ") + what + " value: " + text);
        }
        return static_cast<std::uint64_t>(value);
    } catch (const PcdFormatError&) {
        throw;
    } catch (const std::exception&) {
        throw PcdFormatError(std::string("invalid ") + what + " value: " + text);
    }
}

int parseCountValue(const std::string& text, const char* what) {
    const std::uint64_t value = parseUInt(text, what);
    if (value > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
        throw PcdFormatError(std::string(what) + " value is too large");
    }
    return static_cast<int>(value);
}

const std::vector<std::string>& requireHeader(
    const std::map<std::string, std::vector<std::string> >& header,
    const std::string& key) {
    const std::map<std::string, std::vector<std::string> >::const_iterator it =
        header.find(key);
    if (it == header.end() || it->second.empty()) {
        throw PcdFormatError("PCD header is missing " + key);
    }
    return it->second;
}

std::map<std::string, std::vector<std::string> > readHeader(
    const std::uint8_t* data,
    std::size_t size,
    std::size_t& dataOffset) {
    std::map<std::string, std::vector<std::string> > header;
    std::size_t position = 0;
    bool sawData = false;
    while (position < size) {
        std::size_t lineEnd = position;
        while (lineEnd < size && data[lineEnd] != '\n') {
            ++lineEnd;
        }
        const std::size_t lineLength = lineEnd - position;
        std::string line(reinterpret_cast<const char*>(data + position), lineLength);
        if (lineEnd < size) {
            dataOffset = lineEnd + 1;
        } else {
            dataOffset = size;
        }
        position = dataOffset;

        line = trim(line);
        if (!line.empty() && line[0] != '#') {
            const std::vector<std::string> tokens = splitWhitespace(line);
            if (!tokens.empty()) {
                const std::string key = upper(tokens[0]);
                std::vector<std::string> values(tokens.begin() + 1, tokens.end());
                header[key] = values;
                if (key == "DATA") {
                    sawData = true;
                    break;
                }
            }
        }
    }
    if (!sawData) {
        throw PcdFormatError("PCD header is missing DATA");
    }
    return header;
}

void parseLayout(PcdHeader& header, const std::map<std::string, std::vector<std::string> >& raw) {
    const std::vector<std::string>& fields = requireHeader(raw, "FIELDS");
    const std::vector<std::string>& sizes = requireHeader(raw, "SIZE");
    const std::vector<std::string>& types = requireHeader(raw, "TYPE");
    std::vector<std::string> counts;
    const std::map<std::string, std::vector<std::string> >::const_iterator countIt =
        raw.find("COUNT");
    if (countIt == raw.end()) {
        counts.assign(fields.size(), "1");
    } else {
        counts = countIt->second;
    }
    if (fields.size() != sizes.size() || fields.size() != types.size() ||
        fields.size() != counts.size()) {
        throw PcdFormatError("PCD FIELDS/SIZE/TYPE/COUNT lengths do not match");
    }

    header.fields = fields;
    header.sizes.clear();
    header.types.clear();
    header.counts.clear();
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const int size = parseCountValue(sizes[i], "SIZE");
        if (size <= 0) {
            throw PcdFormatError("PCD SIZE must be positive");
        }
        if (types[i].empty()) {
            throw PcdFormatError("PCD TYPE must not be empty");
        }
        const char type = static_cast<char>(
            std::toupper(static_cast<unsigned char>(types[i][0])));
        if (type != 'F' && type != 'I' && type != 'U') {
            throw PcdFormatError(std::string("unsupported PCD TYPE: ") + types[i]);
        }
        const int count = parseCountValue(counts[i], "COUNT");
        if (count <= 0) {
            throw PcdFormatError("PCD COUNT must be positive");
        }
        header.sizes.push_back(size);
        header.types.push_back(type);
        header.counts.push_back(count);
    }

    const std::size_t xIndex = static_cast<std::size_t>(
        std::find(fields.begin(), fields.end(), "x") - fields.begin());
    const std::size_t yIndex = static_cast<std::size_t>(
        std::find(fields.begin(), fields.end(), "y") - fields.begin());
    const std::size_t zIndex = static_cast<std::size_t>(
        std::find(fields.begin(), fields.end(), "z") - fields.begin());
    if (xIndex == fields.size() || yIndex == fields.size() || zIndex == fields.size()) {
        throw PcdFormatError("PCD must contain x, y and z fields");
    }
    if (header.counts[xIndex] != 1 || header.counts[yIndex] != 1 ||
        header.counts[zIndex] != 1) {
        throw PcdFormatError("PCD x, y and z fields must have COUNT 1");
    }

    if (raw.find("POINTS") != raw.end()) {
        header.points = parseUInt(requireHeader(raw, "POINTS")[0], "POINTS");
    } else {
        const std::uint64_t width = parseUInt(requireHeader(raw, "WIDTH")[0], "WIDTH");
        std::uint64_t height = 1;
        if (raw.find("HEIGHT") != raw.end()) {
            height = parseUInt(requireHeader(raw, "HEIGHT")[0], "HEIGHT");
        }
        if (width != 0 && height > std::numeric_limits<std::uint64_t>::max() / width) {
            throw PcdFormatError("PCD point count overflows");
        }
        header.points = width * height;
    }
    if (header.points == 0) {
        throw PcdFormatError("PCD point cloud is empty");
    }
    header.encoding = requireHeader(raw, "DATA")[0];
    std::transform(header.encoding.begin(), header.encoding.end(),
                   header.encoding.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
}

std::uint64_t pointStride(const PcdHeader& header) {
    std::uint64_t stride = 0;
    for (std::size_t i = 0; i < header.fields.size(); ++i) {
        const std::uint64_t piece =
            static_cast<std::uint64_t>(header.sizes[i]) *
            static_cast<std::uint64_t>(header.counts[i]);
        if (std::numeric_limits<std::uint64_t>::max() - stride < piece) {
            throw PcdFormatError("PCD point stride overflows");
        }
        stride += piece;
    }
    return stride;
}

std::size_t fieldOffset(const PcdHeader& header, std::size_t fieldIndex) {
    std::size_t offset = 0;
    for (std::size_t i = 0; i < fieldIndex; ++i) {
        offset += static_cast<std::size_t>(header.sizes[i]) *
                  static_cast<std::size_t>(header.counts[i]);
    }
    return offset;
}

std::size_t fieldIndex(const PcdHeader& header, const std::string& name) {
    const std::vector<std::string>::const_iterator it =
        std::find(header.fields.begin(), header.fields.end(), name);
    if (it == header.fields.end()) {
        throw PcdFormatError("PCD is missing field " + name);
    }
    return static_cast<std::size_t>(it - header.fields.begin());
}

bool hostIsLittleEndian() {
    const std::uint16_t value = 1;
    return *reinterpret_cast<const std::uint8_t*>(&value) == 1;
}

template <typename T>
T readLittleEndian(const std::uint8_t* data) {
    T value;
    std::memcpy(&value, data, sizeof(T));
    if (!hostIsLittleEndian()) {
        std::uint8_t* bytes = reinterpret_cast<std::uint8_t*>(&value);
        std::reverse(bytes, bytes + sizeof(T));
    }
    return value;
}

double readNumeric(const std::uint8_t* data, char type, int size) {
    if (type == 'F') {
        if (size == 4) {
            return static_cast<double>(readLittleEndian<float>(data));
        }
        if (size == 8) {
            return readLittleEndian<double>(data);
        }
    } else if (type == 'I') {
        if (size == 1) {
            return static_cast<double>(readLittleEndian<std::int8_t>(data));
        }
        if (size == 2) {
            return static_cast<double>(readLittleEndian<std::int16_t>(data));
        }
        if (size == 4) {
            return static_cast<double>(readLittleEndian<std::int32_t>(data));
        }
        if (size == 8) {
            return static_cast<double>(readLittleEndian<std::int64_t>(data));
        }
    } else if (type == 'U') {
        if (size == 1) {
            return static_cast<double>(readLittleEndian<std::uint8_t>(data));
        }
        if (size == 2) {
            return static_cast<double>(readLittleEndian<std::uint16_t>(data));
        }
        if (size == 4) {
            return static_cast<double>(readLittleEndian<std::uint32_t>(data));
        }
        if (size == 8) {
            return static_cast<double>(readLittleEndian<std::uint64_t>(data));
        }
    }
    throw PcdFormatError("unsupported PCD numeric field type/size");
}

Point3 readPointFromBinary(const std::uint8_t* base, const PcdHeader& header) {
    const std::size_t xIndex = fieldIndex(header, "x");
    const std::size_t yIndex = fieldIndex(header, "y");
    const std::size_t zIndex = fieldIndex(header, "z");
    const std::size_t xOffset = fieldOffset(header, xIndex);
    const std::size_t yOffset = fieldOffset(header, yIndex);
    const std::size_t zOffset = fieldOffset(header, zIndex);
    Point3 point;
    point.x = readNumeric(base + xOffset, header.types[xIndex], header.sizes[xIndex]);
    point.y = readNumeric(base + yOffset, header.types[yIndex], header.sizes[yIndex]);
    point.z = readNumeric(base + zOffset, header.types[zIndex], header.sizes[zIndex]);
    return point;
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t end = text.find('\n', begin);
        if (end == std::string::npos) {
            lines.push_back(text.substr(begin));
            break;
        }
        lines.push_back(text.substr(begin, end - begin));
        begin = end + 1;
    }
    return lines;
}

PointCloud readAscii(
    const std::uint8_t* data,
    std::size_t size,
    std::size_t dataOffset,
    const PcdHeader& header) {
    const std::string text(reinterpret_cast<const char*>(data + dataOffset),
                           size - dataOffset);
    const std::vector<std::string> lines = splitLines(text);
    const std::vector<std::string> fields = header.fields;

    std::size_t xColumn = 0;
    std::size_t yColumn = 0;
    std::size_t zColumn = 0;
    std::size_t column = 0;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (fields[i] == "x") {
            xColumn = column;
        } else if (fields[i] == "y") {
            yColumn = column;
        } else if (fields[i] == "z") {
            zColumn = column;
        }
        column += static_cast<std::size_t>(header.counts[i]);
    }
    const std::size_t totalColumns = column;

    PointCloud points;
    points.reserve(static_cast<std::size_t>(header.points));
    for (std::size_t lineIndex = 0; lineIndex < lines.size(); ++lineIndex) {
        std::string line = lines[lineIndex];
        line = trim(line);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (points.size() >= header.points) {
            throw PcdFormatError("PCD ascii data has more points than POINTS");
        }

        const char* cursor = line.c_str();
        Point3 point;
        for (std::size_t col = 0; col < totalColumns; ++col) {
            while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r') {
                ++cursor;
            }
            if (*cursor == '\0' || *cursor == '#') {
                throw PcdFormatError("PCD ascii row has too few columns");
            }
            char* next = nullptr;
            const double value = std::strtod(cursor, &next);
            if (next == cursor) {
                throw PcdFormatError("PCD ascii value is not a number");
            }
            cursor = next;
            if (col == xColumn) {
                point.x = value;
            } else if (col == yColumn) {
                point.y = value;
            } else if (col == zColumn) {
                point.z = value;
            }
        }
        while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r') {
            ++cursor;
        }
        if (*cursor != '\0' && *cursor != '#') {
            throw PcdFormatError("PCD ascii row has too many columns");
        }
        points.push_back(point);
    }
    if (points.size() != header.points) {
        throw PcdFormatError("PCD ascii data has fewer points than POINTS");
    }
    return points;
}

PointCloud readBinary(
    const std::uint8_t* data,
    std::size_t size,
    std::size_t dataOffset,
    const PcdHeader& header) {
    const std::uint64_t stride = pointStride(header);
    if (stride == 0 ||
        header.points > std::numeric_limits<std::uint64_t>::max() / stride) {
        throw PcdFormatError("PCD binary point count overflows");
    }
    const std::uint64_t available = static_cast<std::uint64_t>(size - dataOffset);
    if (header.points > available / stride) {
        throw PcdFormatError("PCD binary data is truncated");
    }
    PointCloud points;
    points.reserve(static_cast<std::size_t>(header.points));
    for (std::uint64_t i = 0; i < header.points; ++i) {
        const std::uint8_t* base =
            data + dataOffset + static_cast<std::size_t>(i * stride);
        points.push_back(readPointFromBinary(base, header));
    }
    return points;
}

PointCloud readBinaryCompressed(
    const std::uint8_t* data,
    std::size_t size,
    std::size_t dataOffset,
    const PcdHeader& header) {
    if (size - dataOffset < 8) {
        throw PcdFormatError("PCD binary_compressed header is truncated");
    }
    const std::uint32_t compressedSize = readLittleEndian<std::uint32_t>(data + dataOffset);
    const std::uint32_t uncompressedSize =
        readLittleEndian<std::uint32_t>(data + dataOffset + 4);
    if (compressedSize > size - dataOffset - 8) {
        throw PcdFormatError("PCD binary_compressed data is truncated");
    }
    const std::uint64_t stride = pointStride(header);
    if (stride == 0 || header.points > std::numeric_limits<std::uint64_t>::max() / stride) {
        throw PcdFormatError("PCD binary_compressed point count overflows");
    }
    if (static_cast<std::uint64_t>(uncompressedSize) != header.points * stride) {
        throw PcdFormatError("PCD binary_compressed uncompressed size mismatch");
    }
    std::vector<std::uint8_t> uncompressed;
    if (!detail::lzfDecompress(data + dataOffset + 8, compressedSize,
                               uncompressed, uncompressedSize)) {
        throw PcdFormatError("PCD binary_compressed LZF stream is invalid");
    }

    const std::size_t xIndex = fieldIndex(header, "x");
    const std::size_t yIndex = fieldIndex(header, "y");
    const std::size_t zIndex = fieldIndex(header, "z");
    std::vector<std::size_t> fieldBases(header.fields.size(), 0);
    std::size_t fieldBase = 0;
    for (std::size_t i = 0; i < header.fields.size(); ++i) {
        fieldBases[i] = fieldBase;
        fieldBase += static_cast<std::size_t>(header.sizes[i]) *
                     static_cast<std::size_t>(header.counts[i]) *
                     static_cast<std::size_t>(header.points);
    }

    PointCloud points;
    points.reserve(static_cast<std::size_t>(header.points));
    for (std::uint64_t i = 0; i < header.points; ++i) {
        Point3 point;
        point.x = readNumeric(
            uncompressed.data() + fieldBases[xIndex] +
                static_cast<std::size_t>(i) * static_cast<std::size_t>(header.sizes[xIndex]),
            header.types[xIndex], header.sizes[xIndex]);
        point.y = readNumeric(
            uncompressed.data() + fieldBases[yIndex] +
                static_cast<std::size_t>(i) * static_cast<std::size_t>(header.sizes[yIndex]),
            header.types[yIndex], header.sizes[yIndex]);
        point.z = readNumeric(
            uncompressed.data() + fieldBases[zIndex] +
                static_cast<std::size_t>(i) * static_cast<std::size_t>(header.sizes[zIndex]),
            header.types[zIndex], header.sizes[zIndex]);
        points.push_back(point);
    }
    return points;
}

} // namespace

PointCloud parsePcd(const std::uint8_t* data, std::size_t size) {
    if (data == nullptr || size == 0) {
        throw PcdFormatError("PCD input is empty");
    }
    std::size_t dataOffset = 0;
    const std::map<std::string, std::vector<std::string> > raw =
        readHeader(data, size, dataOffset);
    PcdHeader header;
    parseLayout(header, raw);
    if (header.encoding == "ascii") {
        return readAscii(data, size, dataOffset, header);
    }
    if (header.encoding == "binary") {
        return readBinary(data, size, dataOffset, header);
    }
    if (header.encoding == "binary_compressed") {
        return readBinaryCompressed(data, size, dataOffset, header);
    }
    throw PcdFormatError("unsupported PCD DATA encoding: " + header.encoding);
}

PointCloud readPcd(std::istream& in) {
    std::vector<char> bytes(
        (std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.empty()) {
        throw PcdFormatError("PCD input is empty");
    }
    return parsePcd(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
}

PointCloud readPcdFile(const std::string& path) {
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in) {
        throw IoError("cannot open PCD file: " + path);
    }
    return readPcd(in);
}

void writePcdBinary(std::ostream& out, const PointCloud& points) {
    const std::uint64_t count = static_cast<std::uint64_t>(points.size());
    std::ostringstream header;
    header << "# .PCD v0.7\n"
           << "VERSION 0.7\n"
           << "FIELDS x y z\n"
           << "SIZE 4 4 4\n"
           << "TYPE F F F\n"
           << "COUNT 1 1 1\n"
           << "WIDTH " << count << "\n"
           << "HEIGHT 1\n"
           << "VIEWPOINT 0 0 0 1 0 0 0\n"
           << "POINTS " << count << "\n"
           << "DATA binary\n";
    const std::string headerText = header.str();
    out.write(headerText.data(), static_cast<std::streamsize>(headerText.size()));

    for (std::size_t i = 0; i < points.size(); ++i) {
        const float values[3] = {
            static_cast<float>(points[i].x),
            static_cast<float>(points[i].y),
            static_cast<float>(points[i].z)};
        std::uint8_t bytes[12];
        for (int axis = 0; axis < 3; ++axis) {
            float value = values[axis];
            if (!hostIsLittleEndian()) {
                std::uint8_t* raw = reinterpret_cast<std::uint8_t*>(&value);
                std::reverse(raw, raw + sizeof(float));
            }
            std::memcpy(bytes + axis * 4, &value, sizeof(float));
        }
        out.write(reinterpret_cast<const char*>(bytes), 12);
    }
}

void writePcdBinaryFile(const std::string& path, const PointCloud& points) {
    std::ofstream out(path.c_str(), std::ios::binary);
    if (!out) {
        throw IoError("cannot open PCD output file: " + path);
    }
    writePcdBinary(out, points);
    if (!out) {
        throw IoError("failed while writing PCD file: " + path);
    }
}

} // namespace pcd2grid
