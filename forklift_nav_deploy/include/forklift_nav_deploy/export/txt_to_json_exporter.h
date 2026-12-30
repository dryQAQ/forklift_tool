#ifndef FORKLIFT_NAV_DEPLOY_TXT_TO_JSON_EXPORTER_H
#define FORKLIFT_NAV_DEPLOY_TXT_TO_JSON_EXPORTER_H

#include <QString>
#include <QStringList>
#include <optional>

namespace forklift_nav {

struct MapData;

struct ExportResult {
    bool success = false;
    QString outputDirectory;
    QString error;
    QStringList errors;
    QStringList warnings;
};

struct TxtJsonExportOptions {
    std::optional<double> stockLength;
    std::optional<double> stockWidth;
    std::optional<double> stockHeight;
    double stockPoseX = 0.0;
    double stockPoseY = 0.0;
    double stockPoseZ = 0.0;
    double stockPoseYaw = 0.0;
};

class TxtToJsonExporter {
public:
    ExportResult exportMap(const MapData& source, const QString& parentDirectory,
                           const TxtJsonExportOptions& options = {}) const;
};

}  // namespace forklift_nav

#endif
