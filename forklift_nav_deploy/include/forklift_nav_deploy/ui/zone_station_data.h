#ifndef FORKLIFT_NAV_DEPLOY_ZONE_STATION_DATA_H
#define FORKLIFT_NAV_DEPLOY_ZONE_STATION_DATA_H

#include <QString>
#include <QStringList>

namespace forklift_nav {

struct ZoneStation {
    QString zoneId;
    QString zoneName;
    QString zoneType;
    QStringList subTypes;
    QString nodeId;
    QString nodeName;
    int floor = 1;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct ZoneHighlightStation {
    QString id;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

}  // namespace forklift_nav

#endif
