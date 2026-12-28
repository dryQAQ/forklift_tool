#ifndef FORKLIFT_NAV_DEPLOY_MAP_SELECTION_GEOMETRY_H
#define FORKLIFT_NAV_DEPLOY_MAP_SELECTION_GEOMETRY_H

#include <QPolygonF>

#include <cmath>

namespace forklift_nav {

inline bool mapSelectionContains(const QPolygonF& polygon, const QPointF& point) {
    if (polygon.size() < 3 || !std::isfinite(point.x()) || !std::isfinite(point.y()))
        return false;
    if (polygon.containsPoint(point, Qt::OddEvenFill)) return true;

    // Include boundary points, as the previous map-axis rectangle did.
    for (int i = 0; i < polygon.size(); ++i) {
        const QPointF a = polygon.at(i);
        const QPointF edge = polygon.at((i + 1) % polygon.size()) - a;
        const QPointF offset = point - a;
        const double lengthSquared = edge.x() * edge.x() + edge.y() * edge.y();
        if (lengthSquared == 0.0) continue;
        const double cross = edge.x() * offset.y() - edge.y() * offset.x();
        const double dot = edge.x() * offset.x() + edge.y() * offset.y();
        const double tolerance = 1e-6 * lengthSquared;
        if (std::abs(cross) <= tolerance && dot >= -tolerance &&
            dot <= lengthSquared + tolerance) return true;
    }
    return false;
}

}  // namespace forklift_nav

#endif
