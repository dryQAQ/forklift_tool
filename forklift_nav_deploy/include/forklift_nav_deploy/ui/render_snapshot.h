#ifndef FORKLIFT_NAV_DEPLOY_RENDER_SNAPSHOT_H
#define FORKLIFT_NAV_DEPLOY_RENDER_SNAPSHOT_H

#include <QString>
#include <QVector>
#include <QVector3D>
#include <geometry_msgs/Pose.h>

namespace forklift_nav {

struct RenderNode {
    QString key;
    QString label;
    geometry_msgs::Pose pose;
    int floor = 1;
};

struct RenderEdge {
    QString key;
    QVector<QVector3D> points;
    int floor = 1;
    bool bidirectional = false;
};

enum class RenderGeometryKind {
    Stock,
    Charge
};

struct RenderGeometry {
    QString key;
    QString label;
    geometry_msgs::Pose pose;
    QVector3D size;
    int floor = 1;
    RenderGeometryKind kind = RenderGeometryKind::Stock;
};

struct RenderSnapshot {
    QString protocol;
    QString directory;
    QVector<RenderNode> nodes;
    QVector<RenderEdge> edges;
    QVector<RenderGeometry> geometries;

    bool isEmpty() const {
        return nodes.isEmpty() && edges.isEmpty() && geometries.isEmpty();
    }
};

}  // namespace forklift_nav

#endif
