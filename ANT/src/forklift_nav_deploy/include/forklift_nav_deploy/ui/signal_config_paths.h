#ifndef FORKLIFT_NAV_DEPLOY_SIGNAL_CONFIG_PATHS_H
#define FORKLIFT_NAV_DEPLOY_SIGNAL_CONFIG_PATHS_H

#include <QString>

namespace forklift_nav {

struct SignalConfigPaths {
  QString outputs;
  QString constraints;
};

SignalConfigPaths findDefaultSignalConfigPaths(const QString& packageDirectory, const QString& homeDirectory);
SignalConfigPaths resolveSignalConfigPaths();

}  // namespace forklift_nav

#endif
