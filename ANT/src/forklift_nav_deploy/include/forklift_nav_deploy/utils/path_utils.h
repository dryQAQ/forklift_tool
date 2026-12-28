#ifndef FORKLIFT_NAV_DEPLOY_PATH_UTILS_H
#define FORKLIFT_NAV_DEPLOY_PATH_UTILS_H

#include <QDir>
#include <QString>

namespace forklift_nav {

inline QString expandHomePath(const QString& path) {
    if (path == QLatin1String("~")) return QDir::homePath();
    if (path.startsWith(QLatin1String("~/")))
        return QDir::cleanPath(QDir::home().absoluteFilePath(path.mid(2)));
    return path;
}

}  // namespace forklift_nav

#endif
