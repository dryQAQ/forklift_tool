#ifndef FORKLIFT_NAV_DEPLOY_CONFIG_FILE_TRANSACTION_H
#define FORKLIFT_NAV_DEPLOY_CONFIG_FILE_TRANSACTION_H

#include <QByteArray>
#include <QString>
#include <array>
#include <functional>

class QSaveFile;

namespace forklift_nav {

struct ConfigFileVersion {
  bool exists = false;
  QByteArray bytes;
};

using ConfigFileCommit = std::function<bool(int, QSaveFile&, QString*)>;

bool readConfigFileVersion(const QString& path, ConfigFileVersion* version, QString* error);
bool writeConfigFiles(const std::array<QString, 2>& paths, const std::array<QByteArray, 2>& bytes,
                      const std::array<bool, 2>& changed,
                      const std::array<ConfigFileVersion, 2>& expected, QString* error,
                      const ConfigFileCommit& commit = {});

}  // namespace forklift_nav

#endif
