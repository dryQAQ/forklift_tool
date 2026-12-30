#include "forklift_nav_deploy/json/json_curve_fit.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <QLineF>
#include <QMap>
#include <QSet>
#include <QVector>

namespace forklift_nav {
namespace jsonv2 {
namespace {

QPointF bezierPoint(double t, const QPointF& p0, const QPointF& p1,
                    const QPointF& p2, const QPointF& p3) {
    const double u = 1.0 - t;
    return p0 * (u*u*u) + p1 * (3.0*u*u*t) +
           p2 * (3.0*u*t*t) + p3 * (t*t*t);
}

QStringList topologyOrder(const JsonMapDocument& document, const QStringList& nodeIds) {
    if (nodeIds.size() <= 1) return nodeIds;
    QSet<QString> selected;
    for (const QString& id : nodeIds) selected.insert(id);
    QMap<QString, QStringList> adjacency;
    for (const QString& id : nodeIds) {
        if (!document.node(id)) return QStringList();
        adjacency.insert(id, QStringList());
    }
    for (const JsonEdge& edge : document.edges) {
        if (!selected.contains(edge.from) || !selected.contains(edge.to) || edge.from == edge.to)
            continue;
        if (!adjacency[edge.from].contains(edge.to)) adjacency[edge.from].push_back(edge.to);
        if (!adjacency[edge.to].contains(edge.from)) adjacency[edge.to].push_back(edge.from);
    }

    QStringList endpoints;
    for (const QString& id : nodeIds) {
        const int degree = adjacency.value(id).size();
        if (degree == 1) endpoints.push_back(id);
        else if (degree != 2) return QStringList();
    }
    if (endpoints.size() != 2) return QStringList();

    QStringList ordered;
    QSet<QString> visited;
    QString previous;
    QString current = endpoints.front();
    while (!current.isEmpty() && !visited.contains(current)) {
        ordered.push_back(current);
        visited.insert(current);
        QString next;
        for (const QString& neighbor : adjacency.value(current)) {
            if (neighbor != previous && !visited.contains(neighbor)) {
                next = neighbor;
                break;
            }
        }
        previous = current;
        current = next;
    }
    if (ordered.size() != nodeIds.size()) return QStringList();

    auto supportsDirection = [&document](const QString& from, const QString& to) {
        for (const JsonEdge& edge : document.edges) {
            if (edge.from == from && edge.to == to) return true;
            if (edge.direction == QStringLiteral("BOTH") &&
                edge.from == to && edge.to == from) return true;
        }
        return false;
    };
    bool supportsForward = true;
    bool supportsReverse = true;
    for (int index = 0; index + 1 < ordered.size(); ++index) {
        supportsForward = supportsForward &&
            supportsDirection(ordered.at(index), ordered.at(index + 1));
        supportsReverse = supportsReverse &&
            supportsDirection(ordered.at(index + 1), ordered.at(index));
    }
    if (!supportsForward && supportsReverse) std::reverse(ordered.begin(), ordered.end());
    return ordered;
}

}  // namespace

QStringList orderCurveNodesForFitting(const JsonMapDocument& document,
                                      const QStringList& nodeIds) {
    QStringList unique;
    for (const QString& id : nodeIds) {
        if (!id.isEmpty() && !unique.contains(id) && document.node(id)) unique.push_back(id);
    }
    const QStringList connected = topologyOrder(document, unique);
    if (connected.size() >= 2) return connected;
    if (unique.size() == 2) {
        const auto supportsDirection = [&document](const QString& from, const QString& to) {
            for (const JsonEdge& edge : document.edges) {
                if (edge.from == from && edge.to == to) return true;
                if (edge.direction == QStringLiteral("BOTH") &&
                    edge.from == to && edge.to == from) {
                    return true;
                }
            }
            return false;
        };
        const bool supportsForward = supportsDirection(unique.at(0), unique.at(1));
        const bool supportsReverse = supportsDirection(unique.at(1), unique.at(0));
        if (!supportsForward && supportsReverse) std::reverse(unique.begin(), unique.end());
        return unique;
    }
    if (unique.size() <= 1) return unique;

    struct Projection {
        QString id;
        QPointF point;
        double primary = 0.0;
        double secondary = 0.0;
    };
    QVector<Projection> points;
    double centerX = 0.0;
    double centerY = 0.0;
    for (const QString& id : unique) {
        const JsonNode* node = document.node(id);
        points.push_back({id, QPointF(node->position.x, node->position.y), 0.0, 0.0});
        centerX += node->position.x;
        centerY += node->position.y;
    }
    centerX /= points.size();
    centerY /= points.size();

    double covXX = 0.0;
    double covXY = 0.0;
    double covYY = 0.0;
    for (const Projection& value : points) {
        const double dx = value.point.x() - centerX;
        const double dy = value.point.y() - centerY;
        covXX += dx * dx;
        covXY += dx * dy;
        covYY += dy * dy;
    }
    double axisX = 1.0;
    double axisY = 0.0;
    if (std::abs(covXY) > 1e-9 || std::abs(covXX - covYY) > 1e-9) {
        const double trace = covXX + covYY;
        const double determinant = covXX * covYY - covXY * covXY;
        const double discriminant = std::sqrt(
            std::max(0.0, trace * trace * 0.25 - determinant));
        const double eigenvalue = trace * 0.5 + discriminant;
        if (std::abs(covXY) > 1e-9) {
            axisX = eigenvalue - covYY;
            axisY = covXY;
        } else if (covYY > covXX) {
            axisX = 0.0;
            axisY = 1.0;
        }
        const double norm = std::sqrt(axisX * axisX + axisY * axisY);
        if (norm > 1e-9) {
            axisX /= norm;
            axisY /= norm;
        }
    }
    const double perpendicularX = -axisY;
    const double perpendicularY = axisX;
    for (Projection& value : points) {
        const double dx = value.point.x() - centerX;
        const double dy = value.point.y() - centerY;
        value.primary = dx * axisX + dy * axisY;
        value.secondary = dx * perpendicularX + dy * perpendicularY;
    }
    std::sort(points.begin(), points.end(), [](const Projection& first,
                                                const Projection& second) {
        if (std::abs(first.primary - second.primary) > 1e-6)
            return first.primary < second.primary;
        if (std::abs(first.secondary - second.secondary) > 1e-6)
            return first.secondary < second.secondary;
        return first.id < second.id;
    });
    QStringList result;
    for (const Projection& value : points) result.push_back(value.id);
    return result;
}

void defaultCurveControls(const QPointF& start, const QPointF& end,
                          QPointF* control1, QPointF* control2) {
    if (!control1 || !control2) return;
    const QPointF midpoint = (start + end) / 2.0;
    QLineF line(start, end);
    if (line.length() < 1e-6) {
        *control1 = start;
        *control2 = end;
        return;
    }
    QLineF perpendicular = line.normalVector();
    perpendicular.setLength(line.length() * 0.3);
    perpendicular.translate(midpoint - perpendicular.pointAt(0.0));
    *control1 = perpendicular.pointAt(0.3);
    *control2 = perpendicular.pointAt(0.7);
}

bool fitCurveControls(const JsonMapDocument& document, const QStringList& orderedNodeIds,
                      QPointF* control1, QPointF* control2) {
    if (!control1 || !control2 || orderedNodeIds.size() < 3) return false;
    QVector<QPointF> points;
    points.reserve(orderedNodeIds.size());
    for (const QString& id : orderedNodeIds) {
        const JsonNode* node = document.node(id);
        if (!node) return false;
        points.push_back(QPointF(node->position.x, node->position.y));
    }
    const QPointF p0 = points.front();
    const QPointF p3 = points.back();
    QLineF line(p0, p3);
    const double length = line.length();
    if (length < 1e-6) return false;
    const QPointF lineDirection = line.unitVector().p2() - line.unitVector().p1();
    const QPointF perpendicularDirection(-lineDirection.y(), lineDirection.x());
    const QPointF midpoint = (p0 + p3) / 2.0;

    QVector<double> cumulative(points.size(), 0.0);
    for (int i = 1; i < points.size(); ++i) {
        const QPointF delta = points.at(i) - points.at(i - 1);
        cumulative[i] = cumulative.at(i - 1) +
                        std::sqrt(delta.x() * delta.x() + delta.y() * delta.y());
    }
    const double chordLength = cumulative.back();
    if (chordLength < 1e-6) return false;

    QVector<double> parameters;
    double m11 = 0.0, m12 = 0.0, m22 = 0.0;
    double bx1 = 0.0, bx2 = 0.0, by1 = 0.0, by2 = 0.0;
    for (int i = 1; i + 1 < points.size(); ++i) {
        const double t = std::max(0.05, std::min(0.95, cumulative.at(i) / chordLength));
        parameters.push_back(t);
        const double u = 1.0 - t;
        const double a = 3.0 * u * u * t;
        const double b = 3.0 * u * t * t;
        const QPointF rhs = points.at(i) - p0 * (u*u*u) - p3 * (t*t*t);
        m11 += a * a;
        m12 += a * b;
        m22 += b * b;
        bx1 += a * rhs.x();
        bx2 += b * rhs.x();
        by1 += a * rhs.y();
        by2 += b * rhs.y();
    }

    QPointF candidate1 = p0 + lineDirection * length * 0.33;
    QPointF candidate2 = p0 + lineDirection * length * 0.67;
    const double determinant = m11 * m22 - m12 * m12;
    if (std::abs(determinant) > 1e-9) {
        candidate1.setX((bx1 * m22 - bx2 * m12) / determinant);
        candidate2.setX((m11 * bx2 - m12 * bx1) / determinant);
        candidate1.setY((by1 * m22 - by2 * m12) / determinant);
        candidate2.setY((m11 * by2 - m12 * by1) / determinant);
    }

    auto error = [&](const QPointF& first, const QPointF& second) {
        double sum = 0.0;
        double maximum = 0.0;
        for (int i = 1; i + 1 < points.size(); ++i) {
            const QPointF delta = points.at(i) -
                                  bezierPoint(parameters.at(i - 1), p0, first, second, p3);
            const double squared = delta.x() * delta.x() + delta.y() * delta.y();
            sum += squared;
            maximum = std::max(maximum, std::sqrt(squared));
        }
        return qMakePair(sum, maximum);
    };
    auto project = [&](const QPointF& point) {
        const QPointF local = point - midpoint;
        return QPointF(local.x() * lineDirection.x() + local.y() * lineDirection.y(),
                       local.x() * perpendicularDirection.x() +
                       local.y() * perpendicularDirection.y());
    };
    auto unproject = [&](const QPointF& point) {
        return midpoint + lineDirection * point.x() + perpendicularDirection * point.y();
    };

    QPointF best1 = project(candidate1);
    QPointF best2 = project(candidate2);
    QPair<double, double> bestError = error(candidate1, candidate2);
    double stepAlong = std::max(0.2, length * 0.08);
    double stepPerpendicular = std::max(0.2, length * 0.08);
    const double maxAlong = length * 0.9;
    const double maxPerpendicular = std::max(length * 2.0, 1.0);
    for (int iteration = 0; iteration < 12; ++iteration) {
        bool improved = false;
        for (int da1 = -1; da1 <= 1; ++da1) {
            for (int dp1 = -1; dp1 <= 1; ++dp1) {
                for (int da2 = -1; da2 <= 1; ++da2) {
                    for (int dp2 = -1; dp2 <= 1; ++dp2) {
                        QPointF local1 = best1 + QPointF(da1 * stepAlong,
                                                          dp1 * stepPerpendicular);
                        QPointF local2 = best2 + QPointF(da2 * stepAlong,
                                                          dp2 * stepPerpendicular);
                        local1.setX(std::max(-maxAlong, std::min(maxAlong, local1.x())));
                        local2.setX(std::max(-maxAlong, std::min(maxAlong, local2.x())));
                        local1.setY(std::max(-maxPerpendicular,
                                             std::min(maxPerpendicular, local1.y())));
                        local2.setY(std::max(-maxPerpendicular,
                                             std::min(maxPerpendicular, local2.y())));
                        const QPair<double, double> candidateError =
                            error(unproject(local1), unproject(local2));
                        if (candidateError.first + 1e-9 < bestError.first ||
                            (std::abs(candidateError.first - bestError.first) <= 1e-9 &&
                             candidateError.second < bestError.second)) {
                            best1 = local1;
                            best2 = local2;
                            bestError = candidateError;
                            improved = true;
                        }
                    }
                }
            }
        }
        if (!improved) {
            stepAlong *= 0.5;
            stepPerpendicular *= 0.5;
            if (stepAlong < 0.02 && stepPerpendicular < 0.02) break;
        }
    }
    *control1 = unproject(best1);
    *control2 = unproject(best2);
    return true;
}

bool inheritCurveEdgeProperties(const JsonMapDocument& document,
                                const QStringList& orderedNodeIds,
                                JsonEdge* curveEdge) {
    if (!curveEdge || orderedNodeIds.size() < 2) return false;
    // 同一端点可能有多条路线（例如一条带属性、一条默认值），继承时选数据最完整的那条。
    const auto sourceScore = [](const JsonEdge& edge) {
        int score = 0;
        if (edge.curve && edge.curve->controlPoints.size() == 2) score += 100;
        if (!edge.name.isEmpty()) score += 4;
        if (!edge.extensions.isEmpty()) score += 3;
        for (const QString& type : edge.types) {
            if (type != QLatin1String("standard")) {
                score += 2;
                break;
            }
        }
        if (edge.avoidance) score += 1;
        if (edge.rotationAllowed.has_value()) score += 1;
        if (edge.maxAcceleration) score += 1;
        if (edge.maxDeceleration) score += 1;
        if (edge.maxLoad) score += 1;
        if (!edge.allowedVehicles.isEmpty()) score += 1;
        if (edge.perception) score += 1;
        if (std::abs(edge.maxSpeed - kDefaultJsonEdgeMaxSpeed) > 1e-9) score += 1;
        return score;
    };

    const JsonEdge* source = nullptr;
    int bestScore = std::numeric_limits<int>::min();
    const auto consider = [&source, &bestScore, &sourceScore](const JsonEdge& edge) {
        const int score = sourceScore(edge);
        if (!source || score > bestScore) {
            source = &edge;
            bestScore = score;
        }
    };
    for (int index = 0; index + 1 < orderedNodeIds.size(); ++index) {
        const QString& from = orderedNodeIds.at(index);
        const QString& to = orderedNodeIds.at(index + 1);
        for (const JsonEdge& edge : document.edges) {
            if (edge.from == from && edge.to == to) consider(edge);
        }
    }
    if (!source) {
        for (int index = 0; index + 1 < orderedNodeIds.size(); ++index) {
            const QString& from = orderedNodeIds.at(index);
            const QString& to = orderedNodeIds.at(index + 1);
            for (const JsonEdge& edge : document.edges) {
                if (edge.from == to && edge.to == from) consider(edge);
            }
        }
    }
    if (!source) return false;
    *curveEdge = *source;
    curveEdge->from = orderedNodeIds.front();
    curveEdge->to = orderedNodeIds.back();
    curveEdge->curve = JsonCurve();
    return true;
}

bool collapseNodeSequenceToCurve(JsonMapDocument* document,
                                 const QStringList& orderedNodeIds,
                                 int curveEdgeIndex, int* collapsedEdgeIndex) {
    if (!document || orderedNodeIds.size() < 2 || curveEdgeIndex < 0 ||
        curveEdgeIndex >= document->edges.size()) return false;
    const QString startId = orderedNodeIds.front();
    const QString endId = orderedNodeIds.back();
    const JsonEdge curveEdge = document->edges.at(curveEdgeIndex);
    if (curveEdge.from != startId || curveEdge.to != endId || !curveEdge.curve ||
        curveEdge.curve->controlPoints.size() != 2) return false;

    QSet<QString> removed;
    for (int index = 1; index + 1 < orderedNodeIds.size(); ++index)
        removed.insert(orderedNodeIds.at(index));
    if (!removed.isEmpty()) {
        document->nodes.erase(
            std::remove_if(document->nodes.begin(), document->nodes.end(),
                           [&removed](const JsonNode& node) { return removed.contains(node.id); }),
            document->nodes.end());
    }

    QVector<JsonEdge> retainedEdges;
    retainedEdges.reserve(document->edges.size());
    for (int index = 0; index < document->edges.size(); ++index) {
        if (index == curveEdgeIndex) continue;
        const JsonEdge& edge = document->edges.at(index);
        const bool touchesMiddle = removed.contains(edge.from) || removed.contains(edge.to);
        const bool replacesSameRoute =
            (edge.from == startId && edge.to == endId) ||
            (edge.from == endId && edge.to == startId);
        if (!touchesMiddle && !replacesSameRoute) retainedEdges.push_back(edge);
    }
    const int resultIndex = retainedEdges.size();
    retainedEdges.push_back(curveEdge);
    document->edges = retainedEdges;

    document->bindings.erase(
        std::remove_if(document->bindings.begin(), document->bindings.end(),
                       [&removed](const JsonBinding& binding) {
                           return removed.contains(binding.pointId);
                       }),
        document->bindings.end());
    document->landmarks.erase(
        std::remove_if(document->landmarks.begin(), document->landmarks.end(),
                       [&removed](const JsonLandmark& landmark) {
                           return removed.contains(landmark.nodeId);
                       }),
        document->landmarks.end());
    for (JsonZone& zone : document->zones) {
        for (JsonZoneMember& member : zone.members) {
            for (const QString& id : removed) member.nodes.removeAll(id);
        }
    }
    if (collapsedEdgeIndex) *collapsedEdgeIndex = resultIndex;
    return true;
}

}  // namespace jsonv2
}  // namespace forklift_nav
