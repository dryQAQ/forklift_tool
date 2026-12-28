#ifndef FORKLIFT_NAV_DEPLOY_POINT_CLOUD_DISPLAY_MODE_H
#define FORKLIFT_NAV_DEPLOY_POINT_CLOUD_DISPLAY_MODE_H

#include <QString>

namespace forklift_nav {

enum class PointCloudDisplayMode {
    Auto,
    External,
    Imported,
    Both,
    Hidden
};

struct PointCloudDisplaySelection {
    bool external = false;
    bool imported = false;
};

inline PointCloudDisplaySelection resolvePointCloudDisplayMode(
        PointCloudDisplayMode mode, bool importedDataAvailable) {
    switch (mode) {
    case PointCloudDisplayMode::Auto:
        return importedDataAvailable ? PointCloudDisplaySelection{false, true}
                                     : PointCloudDisplaySelection{true, false};
    case PointCloudDisplayMode::External:
        return {true, false};
    case PointCloudDisplayMode::Imported:
        return {false, true};
    case PointCloudDisplayMode::Both:
        return {true, true};
    case PointCloudDisplayMode::Hidden:
        return {false, false};
    }
    return {false, false};
}

inline QString pointCloudDisplayModeKey(PointCloudDisplayMode mode) {
    switch (mode) {
    case PointCloudDisplayMode::Auto: return QStringLiteral("auto");
    case PointCloudDisplayMode::External: return QStringLiteral("external");
    case PointCloudDisplayMode::Imported: return QStringLiteral("imported");
    case PointCloudDisplayMode::Both: return QStringLiteral("both");
    case PointCloudDisplayMode::Hidden: return QStringLiteral("hidden");
    }
    return QStringLiteral("auto");
}

inline PointCloudDisplayMode pointCloudDisplayModeFromKey(
        const QString& key, PointCloudDisplayMode fallback = PointCloudDisplayMode::Auto) {
    const QString normalized = key.trimmed().toLower();
    if (normalized == QStringLiteral("auto")) return PointCloudDisplayMode::Auto;
    if (normalized == QStringLiteral("external")) return PointCloudDisplayMode::External;
    if (normalized == QStringLiteral("imported")) return PointCloudDisplayMode::Imported;
    if (normalized == QStringLiteral("both")) return PointCloudDisplayMode::Both;
    if (normalized == QStringLiteral("hidden")) return PointCloudDisplayMode::Hidden;
    return fallback;
}

}  // namespace forklift_nav

#endif
