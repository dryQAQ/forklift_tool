// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSaveFile>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <exception>
#include <limits>
#include <sstream>
#include <string>

#include "pcd2grid/pcd2grid.h"

namespace pcd2grid {
namespace qt {

inline QString fromUtf8(const std::string& value) {
    return QString::fromUtf8(value.data(), static_cast<int>(value.size()));
}

inline std::string toUtf8(const QString& value) {
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

inline void setError(QString* error, const QString& message) {
    if (error != nullptr) {
        *error = message;
    }
}

inline QString normalizedPath(const QString& path) {
    QString absolute = QFileInfo(path).absoluteFilePath();
    absolute = QDir::cleanPath(absolute);
#ifdef Q_OS_WIN
    return absolute.toLower();
#else
    return absolute;
#endif
}

inline bool ensureParentDirectory(const QString& path, QString* error) {
    const QString parent = QFileInfo(path).absolutePath();
    if (parent.isEmpty()) {
        return true;
    }
    if (QDir().exists(parent) || QDir().mkpath(parent)) {
        return true;
    }
    setError(error, QString::fromUtf8("无法创建输出目录：") + parent);
    return false;
}

inline QString jsonPathForPng(const QString& pngPath) {
    const QFileInfo info(pngPath);
    const QString baseName = info.completeBaseName() + QStringLiteral(".json");
    const QString directory = info.path();
    if (directory.isEmpty() || directory == QStringLiteral(".")) {
        return baseName;
    }
    return info.dir().filePath(baseName);
}

inline bool validateResultPaths(
    const QString& pngPath,
    const QString& nonGroundPcdPath,
    const QString& inputPcdPath,
    QString* error = nullptr) {
    if (pngPath.isEmpty()) {
        setError(error, QString::fromUtf8("输出 PNG 路径不能为空"));
        return false;
    }
    const QFileInfo pngInfo(pngPath);
    if (pngInfo.suffix().compare(QStringLiteral("png"), Qt::CaseInsensitive) != 0) {
        setError(error, QString::fromUtf8("输出图片扩展名必须是 .png"));
        return false;
    }
    if (pngInfo.completeBaseName().isEmpty()) {
        setError(error, QString::fromUtf8("输出 PNG 文件名不能为空"));
        return false;
    }

    QStringList targets;
    targets << normalizedPath(pngPath);
    targets << normalizedPath(jsonPathForPng(pngPath));
    if (!nonGroundPcdPath.isEmpty()) {
        targets << normalizedPath(nonGroundPcdPath);
    }
    for (int i = 0; i < targets.size(); ++i) {
        for (int j = i + 1; j < targets.size(); ++j) {
            if (targets[i] == targets[j]) {
                setError(error, QString::fromUtf8("输出文件之间不能重名"));
                return false;
            }
        }
    }
    if (!inputPcdPath.isEmpty()) {
        const QString input = normalizedPath(inputPcdPath);
        for (int i = 0; i < targets.size(); ++i) {
            if (targets[i] == input) {
                setError(error, QString::fromUtf8("输出文件不能与输入文件重名"));
                return false;
            }
        }
    }
    return true;
}

inline QImage toQImage(const GridMap& grid) {
    if (grid.width <= 0 || grid.height <= 0 ||
        grid.pixels.size() != static_cast<std::size_t>(grid.width) *
                                   static_cast<std::size_t>(grid.height)) {
        throw ParameterError("grid image dimensions are invalid");
    }
    QImage image(grid.width, grid.height, QImage::Format_Grayscale8);
    if (image.isNull()) {
        throw Error("failed to allocate QImage");
    }
    image.fill(0);
    for (int y = 0; y < grid.height; ++y) {
        std::memcpy(
            image.scanLine(y),
            grid.pixels.data() +
                static_cast<std::size_t>(y) * static_cast<std::size_t>(grid.width),
            static_cast<std::size_t>(grid.width));
    }
    return image;
}

inline bool savePng(const GridMap& grid, const QString& path, QString* error = nullptr) {
    if (path.isEmpty()) {
        setError(error, QString::fromUtf8("PNG 路径不能为空"));
        return false;
    }
    if (!ensureParentDirectory(path, error)) {
        return false;
    }
    try {
        const QImage image = toQImage(grid);
        if (!image.save(path, "PNG")) {
            setError(error, QString::fromUtf8("PNG 保存失败：") + path);
            return false;
        }
    } catch (const std::exception& exception) {
        setError(error, fromUtf8(exception.what()));
        return false;
    }
    return true;
}

inline bool saveMetadata(
    const Metadata& metadata,
    const QString& path,
    QString* error = nullptr) {
    if (path.isEmpty()) {
        setError(error, QString::fromUtf8("JSON 路径不能为空"));
        return false;
    }
    if (!ensureParentDirectory(path, error)) {
        return false;
    }
    try {
        const std::string text = metadataToJson(metadata) + "\n";
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            setError(error, QString::fromUtf8("JSON 写入失败：") + file.errorString());
            return false;
        }
        const qint64 expected = static_cast<qint64>(text.size());
        if (file.write(text.data(), expected) != expected) {
            setError(error, QString::fromUtf8("JSON 写入失败：") + file.errorString());
            return false;
        }
        if (!file.commit()) {
            setError(error, QString::fromUtf8("JSON 写入失败：") + file.errorString());
            return false;
        }
    } catch (const std::exception& exception) {
        setError(error, fromUtf8(exception.what()));
        return false;
    }
    return true;
}

inline bool saveNonGroundPcd(
    const PointCloud& points,
    const QString& path,
    QString* error = nullptr) {
    if (path.isEmpty()) {
        setError(error, QString::fromUtf8("非地面 PCD 路径不能为空"));
        return false;
    }
    if (!ensureParentDirectory(path, error)) {
        return false;
    }
    try {
        std::ostringstream stream(std::ios::out | std::ios::binary);
        writePcdBinary(stream, points);
        const std::string text = stream.str();
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            setError(error, QString::fromUtf8("PCD 写入失败：") + file.errorString());
            return false;
        }
        const qint64 expected = static_cast<qint64>(text.size());
        if (file.write(text.data(), expected) != expected) {
            setError(error, QString::fromUtf8("PCD 写入失败：") + file.errorString());
            return false;
        }
        if (!file.commit()) {
            setError(error, QString::fromUtf8("PCD 写入失败：") + file.errorString());
            return false;
        }
    } catch (const std::exception& exception) {
        setError(error, fromUtf8(exception.what()));
        return false;
    }
    return true;
}

inline bool saveResult(
    const ConversionResult& result,
    const QString& pngPath,
    const QString& nonGroundPcdPath = QString(),
    QString* error = nullptr) {
    const QString inputPcd = fromUtf8(result.grid.metadata.inputPcd);
    if (!validateResultPaths(pngPath, nonGroundPcdPath, inputPcd, error)) {
        return false;
    }

    Metadata metadata = result.grid.metadata;
    metadata.image = toUtf8(QFileInfo(pngPath).fileName());

    if (!savePng(result.grid, pngPath, error)) {
        return false;
    }
    if (!saveMetadata(metadata, jsonPathForPng(pngPath), error)) {
        return false;
    }
    if (!nonGroundPcdPath.isEmpty() &&
        !saveNonGroundPcd(result.retainedPoints, nonGroundPcdPath, error)) {
        return false;
    }
    return true;
}

inline PointCloud readPcdFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        throw IoError("cannot open PCD file: " + toUtf8(path) + " (" +
                      toUtf8(file.errorString()) + ")");
    }
    const qint64 size = file.size();
    if (size <= 0) {
        throw PcdFormatError("PCD input is empty");
    }
    if (static_cast<std::uint64_t>(size) >
        static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        throw IoError("PCD file is too large for this platform");
    }

    uchar* mapped = file.map(0, size);
    if (mapped != nullptr) {
        try {
            const PointCloud points = parsePcd(
                reinterpret_cast<const std::uint8_t*>(mapped),
                static_cast<std::size_t>(size));
            file.unmap(mapped);
            return points;
        } catch (...) {
            file.unmap(mapped);
            throw;
        }
    }

    const QByteArray bytes = file.readAll();
    if (bytes.isEmpty()) {
        throw PcdFormatError("PCD input is empty");
    }
    return parsePcd(
        reinterpret_cast<const std::uint8_t*>(bytes.constData()),
        static_cast<std::size_t>(bytes.size()));
}

inline ConversionResult convertPcdFile(
    const QString& path,
    const ConversionConfig& config = ConversionConfig()) {
    const PointCloud points = readPcdFile(path);
    ConversionResult result = convertPoints(points, config);
    QString absolute = QFileInfo(path).canonicalFilePath();
    if (absolute.isEmpty()) {
        absolute = QFileInfo(path).absoluteFilePath();
    }
    result.grid.metadata.inputPcd = toUtf8(absolute);
    return result;
}

} // namespace qt
} // namespace pcd2grid
