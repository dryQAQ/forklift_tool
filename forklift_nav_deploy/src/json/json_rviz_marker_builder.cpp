#include "forklift_nav_deploy/json/json_rviz_marker_builder.h"
#include "forklift_nav_deploy/json/json_geometry_transform.h"
#include "forklift_nav_deploy/ui/pose_render_axes.h"

#include <algorithm>
#include <array>
#include <cmath>

#include <QHash>
#include <QMap>
#include <QSet>
#include <QByteArray>

namespace forklift_nav {
namespace jsonv2 {
namespace {

constexpr double kDirectionArrowShaftWidth = 0.05;
constexpr double kDirectionArrowHeadDiameter = 0.275;
constexpr double kDirectionArrowHeadLength = 0.275;
constexpr double kDirectionArrowZOffset = 0.002;

geometry_msgs::Point positionOf(const JsonPoint& value, double zOffset = 0.0) {
    geometry_msgs::Point point;
    point.x = value.x;
    point.y = value.y;
    point.z = value.z + zOffset;
    return point;
}

geometry_msgs::Point interpolate(const JsonPoint& from, const JsonPoint& to,
                                 const QVector<JsonPoint>& controls, double t) {
    const double u = 1.0 - t;
    geometry_msgs::Point point;
    if (controls.size() == 2) {
        const JsonPoint& c1 = controls.at(0);
        const JsonPoint& c2 = controls.at(1);
        auto bezier = [u, t](double p0, double p1, double p2, double p3) {
            return u*u*u*p0 + 3.0*u*u*t*p1 + 3.0*u*t*t*p2 + t*t*t*p3;
        };
        point.x = bezier(from.x, c1.x, c2.x, to.x);
        point.y = bezier(from.y, c1.y, c2.y, to.y);
        point.z = bezier(from.z, c1.z, c2.z, to.z);
    } else {
        point.x = from.x * u + to.x * t;
        point.y = from.y * u + to.y * t;
        point.z = from.z * u + to.z * t;
    }
    point.z += 0.05;
    return point;
}

double distance3d(const JsonPoint& first, const JsonPoint& second) {
    const double dx = first.x - second.x;
    const double dy = first.y - second.y;
    const double dz = first.z - second.z;
    return std::sqrt(dx*dx + dy*dy + dz*dz);
}

std_msgs::ColorRGBA edgeColor(const QStringList& types) {
    std_msgs::ColorRGBA color;
    color.a = 1.0f;
    bool reverse = false;
    bool slope = false;
    for (const QString& type : types) {
        reverse = reverse || type == QStringLiteral("reverse");
        slope = slope || type == QStringLiteral("slope_up") || type == QStringLiteral("slope_down");
    }
    if (reverse) { color.r = 1.0f; color.g = 0.5f; }
    else if (slope) { color.r = 0.5f; color.b = 1.0f; }
    else color.g = 1.0f;
    return color;
}

visualization_msgs::Marker markerBase(const ros::Time& stamp, const std::string& ns,
                                      int id, int type) {
    visualization_msgs::Marker marker;
    marker.header.frame_id = "map";
    marker.header.stamp = stamp;
    marker.ns = ns;
    marker.id = id;
    marker.type = type;
    marker.action = visualization_msgs::Marker::ADD;
    marker.pose.orientation.w = 1.0;
    return marker;
}

void appendNodeMarkers(visualization_msgs::MarkerArray* array,
                       const JsonNode& node, int markerId,
                       const ros::Time& stamp) {
    const PoseRenderAxes axes = poseRenderAxes(
        node.quaternion.x, node.quaternion.y, node.quaternion.z, node.quaternion.w);
    visualization_msgs::Marker label = markerBase(
        stamp, "json_v2_editor_labels", markerId,
        visualization_msgs::Marker::TEXT_VIEW_FACING);
    label.pose.position = positionOf(node.position, 0.5);
    label.pose.position.x -= axes.r01 * 0.3;
    label.pose.position.y -= axes.r11 * 0.3;
    label.scale.x = label.scale.y = label.scale.z = 0.35;
    label.color.r = label.color.g = label.color.b = label.color.a = 1.0f;
    label.text = (node.name.isEmpty() ? node.id : node.name).toStdString();
    array->markers.push_back(label);

    auto addPoseArrow = [&](const std::string& ns, const geometry_msgs::Point& end,
                            float red, float green, float blue) {
        visualization_msgs::Marker arrow = markerBase(
            stamp, ns, markerId, visualization_msgs::Marker::ARROW);
        arrow.points.push_back(positionOf(node.position, 0.05));
        arrow.points.push_back(end);
        arrow.scale.x = 0.05;
        arrow.scale.y = arrow.scale.z = 0.275;
        arrow.color.r = red;
        arrow.color.g = green;
        arrow.color.b = blue;
        arrow.color.a = 1.0f;
        array->markers.push_back(arrow);
    };
    geometry_msgs::Point yawEnd = positionOf(node.position, 0.05);
    yawEnd.x += axes.r00 * 0.5;
    yawEnd.y -= axes.r10 * 0.5;
    addPoseArrow("json_v2_editor_yaw", yawEnd, 1.0f, 0.85f, 0.0f);
    geometry_msgs::Point pitchEnd = positionOf(node.position, 0.05);
    pitchEnd.x -= axes.r01 * 0.4;
    pitchEnd.y += axes.r11 * 0.4;
    addPoseArrow("json_v2_editor_pitch", pitchEnd, 0.0f, 0.5f, 1.0f);
    geometry_msgs::Point rollEnd = positionOf(node.position, 0.05);
    rollEnd.x += axes.r02 * 0.35;
    rollEnd.y += axes.r12 * 0.35;
    rollEnd.z += axes.r22 * 0.35;
    addPoseArrow("json_v2_editor_roll", rollEnd, 0.0f, 1.0f, 0.0f);

    visualization_msgs::Marker sphere = markerBase(
        stamp, "json_v2_editor_nodes", markerId,
        visualization_msgs::Marker::SPHERE);
    sphere.pose.position = positionOf(node.position, 0.06);
    sphere.scale.x = sphere.scale.y = sphere.scale.z = 0.12;
    sphere.color.r = 1.0f;
    sphere.color.g = 0.9f;
    sphere.color.b = 0.2f;
    sphere.color.a = 1.0f;
    array->markers.push_back(sphere);
}

void appendCurvedDirectionArrow(visualization_msgs::Marker* shaft,
                                visualization_msgs::Marker* head,
                                const JsonPoint& from, const JsonPoint& to,
                                const QVector<JsonPoint>& controls,
                                double startT, double endT,
                                double headDiameter, double requestedHeadLength);

void appendEdgeMarkers(visualization_msgs::MarkerArray* array,
                       const JsonEdge& edge, int edgeIndex,
                       const JsonNode& fromNode, const JsonNode& toNode,
                       const ros::Time& stamp, bool curvePreview = false) {
    QVector<JsonPoint> controls;
    if (edge.curve && edge.curve->controlPoints.size() == 2)
        controls = edge.curve->controlPoints;
    std_msgs::ColorRGBA color = edgeColor(edge.types);
    if (curvePreview) {
        color.r = 0.3f;
        color.g = 0.6f;
        color.b = 1.0f;
        color.a = 0.95f;
    }
    visualization_msgs::Marker line = markerBase(
        stamp, curvePreview ? "curve_preview" : "json_v2_editor_edges",
        curvePreview ? 0 : edgeIndex,
        visualization_msgs::Marker::LINE_STRIP);
    line.scale.x = curvePreview ? 0.035 : 0.05;
    line.color = color;
    int samples = 1;
    if (controls.size() == 2) {
        const double sampleDistance = std::max(0.01, edge.curve->sampleDistance);
        const double controlLength = distance3d(fromNode.position, controls.at(0)) +
                                     distance3d(controls.at(0), controls.at(1)) +
                                     distance3d(controls.at(1), toNode.position);
        samples = std::clamp(static_cast<int>(std::ceil(controlLength / sampleDistance)),
                             8, 500);
    }
    for (int index = 0; index <= samples; ++index) {
        line.points.push_back(interpolate(
            fromNode.position, toNode.position, controls,
            static_cast<double>(index) / samples));
    }
    array->markers.push_back(line);

    auto addDirectionArrow = [&](int arrowOffset, double startT, double endT) {
        if (controls.size() == 2) {
            visualization_msgs::Marker shaft = markerBase(
                stamp, "json_v2_editor_edge_direction_shafts",
                100000 + edgeIndex * 2 + arrowOffset,
                visualization_msgs::Marker::LINE_LIST);
            shaft.scale.x = kDirectionArrowShaftWidth;
            shaft.color = color;
            visualization_msgs::Marker head = markerBase(
                stamp, "json_v2_editor_edge_directions", edgeIndex * 2 + arrowOffset,
                visualization_msgs::Marker::TRIANGLE_LIST);
            head.scale.x = head.scale.y = head.scale.z = 1.0;
            head.color = color;
            appendCurvedDirectionArrow(&shaft, &head,
                                       fromNode.position, toNode.position, controls,
                                       startT, endT, kDirectionArrowHeadDiameter,
                                       kDirectionArrowHeadLength);
            array->markers.push_back(shaft);
            array->markers.push_back(head);
            return;
        }
        visualization_msgs::Marker arrow = markerBase(
            stamp, "json_v2_editor_edge_directions", edgeIndex * 2 + arrowOffset,
            visualization_msgs::Marker::ARROW);
        arrow.points.push_back(interpolate(
            fromNode.position, toNode.position, controls, startT));
        arrow.points.push_back(interpolate(
            fromNode.position, toNode.position, controls, endT));
        arrow.scale.x = kDirectionArrowShaftWidth;
        arrow.scale.y = arrow.scale.z = kDirectionArrowHeadDiameter;
        arrow.color = color;
        array->markers.push_back(arrow);
    };
    if (edge.direction.toUpper() == QStringLiteral("BOTH")) {
        addDirectionArrow(0, 0.52, 0.68);
        addDirectionArrow(1, 0.48, 0.32);
    } else {
        addDirectionArrow(0, 0.42, 0.58);
    }
}

constexpr double kAvoidanceDashLength = 0.18;
constexpr double kAvoidanceGapLength = 0.12;
constexpr double kAvoidanceLineWidth = 0.045;
constexpr double kAvoidanceZOffset = 0.03;

geometry_msgs::Point midpointOf(const geometry_msgs::Point& first,
                                const geometry_msgs::Point& second) {
    geometry_msgs::Point point;
    point.x = (first.x + second.x) * 0.5;
    point.y = (first.y + second.y) * 0.5;
    point.z = (first.z + second.z) * 0.5;
    return point;
}

// RViz 的 Marker 不支持虚线样式，按弧长交替输出线段对模拟虚线。
void appendDashedPolyline(visualization_msgs::Marker* marker,
                          const QVector<geometry_msgs::Point>& points,
                          double dashLength, double gapLength) {
    if (points.size() < 2) return;
    // 0 / 负数步长会让内层循环原地打转，这里兜底为最小可见长度。
    dashLength = std::max(dashLength, 1e-3);
    gapLength = std::max(gapLength, 1e-3);
    bool drawing = true;
    double remaining = dashLength;
    for (int index = 0; index + 1 < points.size(); ++index) {
        const geometry_msgs::Point& from = points.at(index);
        const geometry_msgs::Point& to = points.at(index + 1);
        const double dx = to.x - from.x;
        const double dy = to.y - from.y;
        const double dz = to.z - from.z;
        const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (length < 1e-9) continue;
        const double ux = dx / length;
        const double uy = dy / length;
        const double uz = dz / length;
        double travelled = 0.0;
        while (travelled < length - 1e-9) {
            const double step = std::min(remaining, length - travelled);
            if (drawing) {
                geometry_msgs::Point start;
                start.x = from.x + ux * travelled;
                start.y = from.y + uy * travelled;
                start.z = from.z + uz * travelled;
                geometry_msgs::Point end;
                end.x = from.x + ux * (travelled + step);
                end.y = from.y + uy * (travelled + step);
                end.z = from.z + uz * (travelled + step);
                marker->points.push_back(start);
                marker->points.push_back(end);
            }
            travelled += step;
            remaining -= step;
            if (remaining <= 1e-9) {
                drawing = !drawing;
                remaining = drawing ? dashLength : gapLength;
            }
        }
    }
}

// 沿路径中心线按避障距离向左右法向偏移，并在首尾按前/后距离延伸。
void appendAvoidanceZoneMarkers(visualization_msgs::MarkerArray* array,
                                const JsonEdge& edge,
                                const JsonNode& fromNode, const JsonNode& toNode,
                                const JsonAvoidance& avoidance, const ros::Time& stamp,
                                int* markerId) {
    QVector<JsonPoint> controls;
    if (edge.curve && edge.curve->controlPoints.size() == 2)
        controls = edge.curve->controlPoints;
    int samples = 1;
    if (controls.size() == 2) {
        const double sampleDistance = std::max(0.01, edge.curve->sampleDistance);
        const double controlLength = distance3d(fromNode.position, controls.at(0)) +
                                     distance3d(controls.at(0), controls.at(1)) +
                                     distance3d(controls.at(1), toNode.position);
        samples = std::clamp(static_cast<int>(std::ceil(controlLength / sampleDistance)),
                             8, 500);
    }
    QVector<geometry_msgs::Point> center;
    center.reserve(samples + 3);
    for (int index = 0; index <= samples; ++index) {
        center.push_back(interpolate(fromNode.position, toNode.position, controls,
                                     static_cast<double>(index) / samples));
    }
    if (center.size() < 2) return;

    auto normalize2d = [](double dx, double dy) {
        const double length = std::sqrt(dx * dx + dy * dy);
        return length > 1e-9 ? QPointF(dx / length, dy / length) : QPointF(1.0, 0.0);
    };
    const QPointF startDirection = normalize2d(
        center.at(1).x - center.at(0).x, center.at(1).y - center.at(0).y);
    const QPointF endDirection = normalize2d(
        center.last().x - center.at(center.size() - 2).x,
        center.last().y - center.at(center.size() - 2).y);
    if (avoidance.rear > 1e-6) {
        geometry_msgs::Point start = center.first();
        start.x -= startDirection.x() * avoidance.rear;
        start.y -= startDirection.y() * avoidance.rear;
        center.push_front(start);
    }
    if (avoidance.front > 1e-6) {
        geometry_msgs::Point end = center.last();
        end.x += endDirection.x() * avoidance.front;
        end.y += endDirection.y() * avoidance.front;
        center.push_back(end);
    }

    QVector<geometry_msgs::Point> leftBoundary;
    QVector<geometry_msgs::Point> rightBoundary;
    leftBoundary.reserve(center.size());
    rightBoundary.reserve(center.size());
    for (int index = 0; index < center.size(); ++index) {
        const geometry_msgs::Point& previous = center.at(std::max(0, index - 1));
        const geometry_msgs::Point& next =
            center.at(std::min(center.size() - 1, index + 1));
        const QPointF tangent = normalize2d(next.x - previous.x, next.y - previous.y);
        // 车辆沿切线方向行驶，左法向为切线逆时针旋转 90 度。
        const QPointF leftNormal(-tangent.y(), tangent.x());

        geometry_msgs::Point left = center.at(index);
        left.x += leftNormal.x() * avoidance.left;
        left.y += leftNormal.y() * avoidance.left;
        left.z += kAvoidanceZOffset;
        leftBoundary.push_back(left);

        geometry_msgs::Point right = center.at(index);
        right.x -= leftNormal.x() * avoidance.right;
        right.y -= leftNormal.y() * avoidance.right;
        right.z += kAvoidanceZOffset;
        rightBoundary.push_back(right);
    }

    std_msgs::ColorRGBA color;
    color.r = 1.0f;
    color.g = 0.85f;
    color.b = 0.1f;
    color.a = 0.95f;

    visualization_msgs::Marker lines = markerBase(
        stamp, "json_v2_avoidance_preview", (*markerId)++,
        visualization_msgs::Marker::LINE_LIST);
    lines.scale.x = kAvoidanceLineWidth;
    lines.color = color;
    appendDashedPolyline(&lines, leftBoundary, kAvoidanceDashLength, kAvoidanceGapLength);
    appendDashedPolyline(&lines, rightBoundary, kAvoidanceDashLength, kAvoidanceGapLength);
    appendDashedPolyline(&lines,
                         QVector<geometry_msgs::Point>{leftBoundary.first(),
                                                       rightBoundary.first()},
                         kAvoidanceDashLength, kAvoidanceGapLength);
    appendDashedPolyline(&lines,
                         QVector<geometry_msgs::Point>{leftBoundary.last(),
                                                       rightBoundary.last()},
                         kAvoidanceDashLength, kAvoidanceGapLength);
    array->markers.push_back(lines);

    auto addLabel = [&](const geometry_msgs::Point& position, const QString& text) {
        visualization_msgs::Marker label = markerBase(
            stamp, "json_v2_avoidance_preview_labels", (*markerId)++,
            visualization_msgs::Marker::TEXT_VIEW_FACING);
        label.pose.position = position;
        label.pose.position.z += 0.28;
        label.scale.z = 0.24;
        label.color = color;
        label.text = text.toStdString();
        array->markers.push_back(label);
    };
    addLabel(leftBoundary.at(leftBoundary.size() / 2),
             QStringLiteral("左 %1").arg(avoidance.left, 0, 'f', 2));
    addLabel(rightBoundary.at(rightBoundary.size() / 2),
             QStringLiteral("右 %1").arg(avoidance.right, 0, 'f', 2));
    addLabel(midpointOf(leftBoundary.first(), rightBoundary.first()),
             QStringLiteral("后 %1").arg(avoidance.rear, 0, 'f', 2));
    addLabel(midpointOf(leftBoundary.last(), rightBoundary.last()),
             QStringLiteral("前 %1").arg(avoidance.front, 0, 'f', 2));
}

struct BindingGeometry {
    const JsonGeometry* geometry = nullptr;
    bool stock = false;
    QString label;
};

BindingGeometry bindingGeometry(const JsonBinding& binding) {
    BindingGeometry result;
    if (const auto* stock = std::get_if<JsonStockBinding>(&binding.payload)) {
        if (!stock->geometry) return result;
        result.geometry = &*stock->geometry;
        result.stock = true;
        result.label = stock->stockProperties.value(QStringLiteral("shelfName")).toString();
        if (result.label.isEmpty())
            result.label = stock->stockProperties.value(QStringLiteral("shelfCode")).toString();
    } else if (const auto* charge = std::get_if<JsonChargeBinding>(&binding.payload)) {
        if (!charge->geometry) return result;
        result.geometry = &*charge->geometry;
    }
    if (result.geometry && result.label.isEmpty())
        result.label = binding.pointName.isEmpty() ? binding.pointId : binding.pointName;
    return result;
}

int geometryMarkerId(const JsonBinding& binding) {
    const QByteArray key = (binding.type + QLatin1Char('\x1f') + binding.pointId).toUtf8();
    quint32 hash = 2166136261u;
    for (const char byte : key) {
        hash ^= static_cast<unsigned char>(byte);
        hash *= 16777619u;
    }
    return static_cast<int>(hash & 0x7fffffffu);
}

std_msgs::ColorRGBA geometryColor(bool stock, float alpha) {
    std_msgs::ColorRGBA color;
    if (stock) {
        color.r = 0.08f; color.g = 0.42f; color.b = 1.0f;
    } else {
        color.r = 1.0f; color.g = 0.42f; color.b = 0.04f;
    }
    color.a = alpha;
    return color;
}

enum class EdgeColorGroup { Standard = 0, Reverse = 1, Slope = 2 };

EdgeColorGroup edgeColorGroup(const QStringList& types) {
    for (const QString& type : types) {
        if (type == QStringLiteral("reverse")) return EdgeColorGroup::Reverse;
    }
    for (const QString& type : types) {
        if (type == QStringLiteral("slope_up") || type == QStringLiteral("slope_down"))
            return EdgeColorGroup::Slope;
    }
    return EdgeColorGroup::Standard;
}

geometry_msgs::Point addPoint(const geometry_msgs::Point& point,
                              double x, double y, double z) {
    geometry_msgs::Point result = point;
    result.x += x;
    result.y += y;
    result.z += z;
    return result;
}

void appendTriangle(visualization_msgs::Marker* marker,
                    const geometry_msgs::Point& a,
                    const geometry_msgs::Point& b,
                    const geometry_msgs::Point& c) {
    marker->points.push_back(a);
    marker->points.push_back(b);
    marker->points.push_back(c);
    // RViz Melodic 会对没有顶点颜色的 TRIANGLE_LIST 启用光照，而这些网格没有法线，
    // 走材质路径可能被渲染成黑色；逐顶点写入颜色可保留原标记颜色，不受场景光照影响。
    marker->colors.push_back(marker->color);
    marker->colors.push_back(marker->color);
    marker->colors.push_back(marker->color);
}

void appendArrowTriangles(visualization_msgs::Marker* marker,
                          const geometry_msgs::Point& start,
                          const geometry_msgs::Point& end,
                          double shaftDiameter, double headDiameter,
                          double requestedHeadLength) {
    const double dx = end.x - start.x;
    const double dy = end.y - start.y;
    const double dz = end.z - start.z;
    const double length = std::sqrt(dx*dx + dy*dy + dz*dz);
    if (!marker || !std::isfinite(length) || length < 1e-6) return;

    const double ux = dx / length;
    const double uy = dy / length;
    const double uz = dz / length;
    const double referenceX = std::abs(uz) < 0.9 ? 0.0 : 1.0;
    const double referenceY = 0.0;
    const double referenceZ = std::abs(uz) < 0.9 ? 1.0 : 0.0;
    double vx = uy * referenceZ - uz * referenceY;
    double vy = uz * referenceX - ux * referenceZ;
    double vz = ux * referenceY - uy * referenceX;
    const double vLength = std::sqrt(vx*vx + vy*vy + vz*vz);
    if (vLength < 1e-9) return;
    vx /= vLength; vy /= vLength; vz /= vLength;
    const double wx = uy * vz - uz * vy;
    const double wy = uz * vx - ux * vz;
    const double wz = ux * vy - uy * vx;

    const double headLength = std::min(std::max(requestedHeadLength, 0.0), length);
    const double shaftLength = std::max(0.0, length - headLength);
    const geometry_msgs::Point neck = addPoint(
        start, ux * shaftLength, uy * shaftLength, uz * shaftLength);
    const double shaftRadius = std::max(shaftDiameter, 0.0) * 0.5;
    const double headRadius = std::max(headDiameter, 0.0) * 0.5;
    constexpr int kSegments = 8;
    for (int index = 0; index < kSegments; ++index) {
        const double angle0 = 2.0 * M_PI * index / kSegments;
        const double angle1 = 2.0 * M_PI * (index + 1) / kSegments;
        auto radial = [&](double angle, double radius) {
            return std::array<double, 3>{
                radius * (std::cos(angle) * vx + std::sin(angle) * wx),
                radius * (std::cos(angle) * vy + std::sin(angle) * wy),
                radius * (std::cos(angle) * vz + std::sin(angle) * wz)};
        };
        const auto shaft0 = radial(angle0, shaftRadius);
        const auto shaft1 = radial(angle1, shaftRadius);
        const auto head0 = radial(angle0, headRadius);
        const auto head1 = radial(angle1, headRadius);
        if (shaftLength > 1e-6 && shaftRadius > 0.0) {
            const geometry_msgs::Point start0 = addPoint(start, shaft0[0], shaft0[1], shaft0[2]);
            const geometry_msgs::Point start1 = addPoint(start, shaft1[0], shaft1[1], shaft1[2]);
            const geometry_msgs::Point neck0 = addPoint(neck, shaft0[0], shaft0[1], shaft0[2]);
            const geometry_msgs::Point neck1 = addPoint(neck, shaft1[0], shaft1[1], shaft1[2]);
            appendTriangle(marker, start0, neck0, neck1);
            appendTriangle(marker, start0, neck1, start1);
        }
        if (headLength > 1e-6 && headRadius > 0.0) {
            const geometry_msgs::Point base0 = addPoint(neck, head0[0], head0[1], head0[2]);
            const geometry_msgs::Point base1 = addPoint(neck, head1[0], head1[1], head1[2]);
            appendTriangle(marker, base0, end, base1);
            appendTriangle(marker, neck, base1, base0);
        }
    }
}

geometry_msgs::Point curveTangentAt(const JsonPoint& from, const JsonPoint& to,
                                    const QVector<JsonPoint>& controls, double t) {
    geometry_msgs::Point tangent;
    if (controls.size() == 2) {
        const JsonPoint& c1 = controls.at(0);
        const JsonPoint& c2 = controls.at(1);
        const double u = 1.0 - t;
        auto derivative = [u, t](double p0, double p1, double p2, double p3) {
            return 3.0 * u * u * (p1 - p0) + 6.0 * u * t * (p2 - p1) +
                   3.0 * t * t * (p3 - p2);
        };
        tangent.x = derivative(from.x, c1.x, c2.x, to.x);
        tangent.y = derivative(from.y, c1.y, c2.y, to.y);
        tangent.z = derivative(from.z, c1.z, c2.z, to.z);
    } else {
        tangent.x = to.x - from.x;
        tangent.y = to.y - from.y;
        tangent.z = to.z - from.z;
    }
    return tangent;
}

double curveArcLength(const JsonPoint& from, const JsonPoint& to,
                      const QVector<JsonPoint>& controls,
                      double startT, double endT) {
    constexpr int kSamples = 64;
    double total = 0.0;
    geometry_msgs::Point previous = interpolate(from, to, controls, startT);
    for (int index = 1; index <= kSamples; ++index) {
        const double t = startT + (endT - startT) * index / kSamples;
        const geometry_msgs::Point current = interpolate(from, to, controls, t);
        total += std::hypot(
            std::hypot(current.x - previous.x, current.y - previous.y),
            current.z - previous.z);
        previous = current;
    }
    return total;
}

double curveParameterAtArc(const JsonPoint& from, const JsonPoint& to,
                           const QVector<JsonPoint>& controls,
                           double startT, double endT, double targetArc) {
    constexpr int kSamples = 64;
    double accumulated = 0.0;
    geometry_msgs::Point previous = interpolate(from, to, controls, startT);
    for (int index = 1; index <= kSamples; ++index) {
        const double previousT = startT + (endT - startT) * (index - 1) / kSamples;
        const double t = startT + (endT - startT) * index / kSamples;
        const geometry_msgs::Point current = interpolate(from, to, controls, t);
        const double step = std::hypot(
            std::hypot(current.x - previous.x, current.y - previous.y),
            current.z - previous.z);
        if (accumulated + step >= targetArc) {
            const double ratio = step > 1e-12 ? (targetArc - accumulated) / step : 0.0;
            return previousT + (t - previousT) * std::clamp(ratio, 0.0, 1.0);
        }
        accumulated += step;
        previous = current;
    }
    return endT;
}

void appendCurvedDirectionArrow(visualization_msgs::Marker* shaft,
                                visualization_msgs::Marker* head,
                                const JsonPoint& from, const JsonPoint& to,
                                const QVector<JsonPoint>& controls,
                                double startT, double endT,
                                double headDiameter, double requestedHeadLength) {
    constexpr int kShaftSegments = 8;

    const geometry_msgs::Point spanStart = interpolate(from, to, controls, startT);
    const geometry_msgs::Point spanEnd = interpolate(from, to, controls, endT);
    const double span = std::hypot(
        std::hypot(spanEnd.x - spanStart.x, spanEnd.y - spanStart.y),
        spanEnd.z - spanStart.z);
    if (!std::isfinite(span) || span < 1e-6) return;

    const double headLength = std::min(std::max(requestedHeadLength, 0.0), span);

    if (head) {
        const double sign = endT >= startT ? 1.0 : -1.0;
        geometry_msgs::Point tip = interpolate(from, to, controls, endT);
        tip.z += kDirectionArrowZOffset;
        geometry_msgs::Point tangent = curveTangentAt(from, to, controls, endT);
        double length = std::sqrt(tangent.x * tangent.x + tangent.y * tangent.y +
                                  tangent.z * tangent.z);
        if (length < 1e-9) {
            geometry_msgs::Point previous = interpolate(from, to, controls,
                                                       std::clamp(endT - sign * 0.01,
                                                                  0.0, 1.0));
            previous.z += kDirectionArrowZOffset;
            tangent.x = tip.x - previous.x;
            tangent.y = tip.y - previous.y;
            tangent.z = tip.z - previous.z;
            length = std::sqrt(tangent.x * tangent.x + tangent.y * tangent.y +
                               tangent.z * tangent.z);
        }
        if (length >= 1e-9 && headLength > 1e-6) {
            const double ux = sign * tangent.x / length;
            const double uy = sign * tangent.y / length;
            const double uz = sign * tangent.z / length;
            const geometry_msgs::Point tail = addPoint(
                tip, -ux * headLength, -uy * headLength, -uz * headLength);
            appendArrowTriangles(head, tail, tip, 0.0, headDiameter, headLength);
        }
    }

    if (!shaft) return;
    const double totalArc = curveArcLength(from, to, controls, startT, endT);
    if (totalArc - headLength <= 1e-6) return;
    const double neckT = curveParameterAtArc(
        from, to, controls, startT, endT, totalArc - headLength);
    geometry_msgs::Point previous = spanStart;
    previous.z += kDirectionArrowZOffset;
    for (int index = 1; index <= kShaftSegments; ++index) {
        const double t = startT + (neckT - startT) * index / kShaftSegments;
        geometry_msgs::Point current = interpolate(from, to, controls, t);
        current.z += kDirectionArrowZOffset;
        shaft->points.push_back(previous);
        shaft->points.push_back(current);
        previous = current;
    }
}

struct BatchedMarkers {
    explicit BatchedMarkers(const ros::Time& stamp)
        : nodes(markerBase(stamp, "json_v2_editor_nodes", -1,
                           visualization_msgs::Marker::SPHERE_LIST)),
          yaw(markerBase(stamp, "json_v2_editor_yaw", -1,
                         visualization_msgs::Marker::TRIANGLE_LIST)),
          pitch(markerBase(stamp, "json_v2_editor_pitch", -1,
                           visualization_msgs::Marker::TRIANGLE_LIST)),
          roll(markerBase(stamp, "json_v2_editor_roll", -1,
                          visualization_msgs::Marker::TRIANGLE_LIST)) {
        nodes.scale.x = nodes.scale.y = nodes.scale.z = 0.12;
        nodes.color.r = 1.0f; nodes.color.g = 0.9f;
        nodes.color.b = 0.2f; nodes.color.a = 1.0f;
        yaw.color.r = 1.0f; yaw.color.g = 0.85f; yaw.color.a = 1.0f;
        pitch.color.b = 1.0f; pitch.color.g = 0.5f; pitch.color.a = 1.0f;
        roll.color.g = 1.0f; roll.color.a = 1.0f;
        yaw.scale.x = yaw.scale.y = yaw.scale.z = 1.0;
        pitch.scale.x = pitch.scale.y = pitch.scale.z = 1.0;
        roll.scale.x = roll.scale.y = roll.scale.z = 1.0;
        for (int index = 0; index < 3; ++index) {
            straightEdges[index] = markerBase(
                stamp, "json_v2_editor_edges", -1 - index,
                visualization_msgs::Marker::LINE_LIST);
            straightEdges[index].scale.x = 0.05;
            edgeDirections[index] = markerBase(
                stamp, "json_v2_editor_edge_directions", -1 - index,
                visualization_msgs::Marker::TRIANGLE_LIST);
            edgeDirections[index].scale.x = edgeDirections[index].scale.y =
                edgeDirections[index].scale.z = 1.0;
            edgeDirectionShafts[index] = markerBase(
                stamp, "json_v2_editor_edge_direction_shafts", -1 - index,
                visualization_msgs::Marker::LINE_LIST);
            edgeDirectionShafts[index].scale.x = kDirectionArrowShaftWidth;
        }
        straightEdges[0].color = edgeColor({});
        straightEdges[1].color = edgeColor({QStringLiteral("reverse")});
        straightEdges[2].color = edgeColor({QStringLiteral("slope_up")});
        for (int index = 0; index < 3; ++index) {
            edgeDirections[index].color = straightEdges[index].color;
            edgeDirectionShafts[index].color = straightEdges[index].color;
        }
        stockFill = geometryBatch(stamp, true, false);
        stockOutline = geometryBatch(stamp, true, true);
        chargeFill = geometryBatch(stamp, false, false);
        chargeOutline = geometryBatch(stamp, false, true);
    }

    static visualization_msgs::Marker geometryBatch(
            const ros::Time& stamp, bool stock, bool outline) {
        const std::string prefix = stock
            ? "json_v2_editor_stock_geometry" : "json_v2_editor_charge_geometry";
        visualization_msgs::Marker marker = markerBase(
            stamp, outline ? prefix + "_outline" : prefix, -1,
            outline ? visualization_msgs::Marker::LINE_LIST
                    : visualization_msgs::Marker::TRIANGLE_LIST);
        marker.color = geometryColor(stock, outline ? 1.0f : 0.28f);
        if (outline) marker.scale.x = 0.035;
        else marker.scale.x = marker.scale.y = marker.scale.z = 1.0;
        return marker;
    }

    visualization_msgs::Marker nodes;
    visualization_msgs::Marker yaw;
    visualization_msgs::Marker pitch;
    visualization_msgs::Marker roll;
    std::array<visualization_msgs::Marker, 3> straightEdges;
    std::array<visualization_msgs::Marker, 3> edgeDirections;
    std::array<visualization_msgs::Marker, 3> edgeDirectionShafts;
    visualization_msgs::Marker stockFill;
    visualization_msgs::Marker stockOutline;
    visualization_msgs::Marker chargeFill;
    visualization_msgs::Marker chargeOutline;
};

void appendBatchedNode(BatchedMarkers* batches,
                       visualization_msgs::MarkerArray* array,
                       const JsonNode& node, int markerId,
                       const ros::Time& stamp, bool includeLabel) {
    const PoseRenderAxes axes = poseRenderAxes(
        node.quaternion.x, node.quaternion.y, node.quaternion.z, node.quaternion.w);
    batches->nodes.points.push_back(positionOf(node.position, 0.06));
    const geometry_msgs::Point start = positionOf(node.position, 0.05);
    geometry_msgs::Point yawEnd = start;
    yawEnd.x += axes.r00 * 0.5; yawEnd.y -= axes.r10 * 0.5;
    appendArrowTriangles(&batches->yaw, start, yawEnd, 0.05, 0.275, 0.275);
    geometry_msgs::Point pitchEnd = start;
    pitchEnd.x -= axes.r01 * 0.4; pitchEnd.y += axes.r11 * 0.4;
    appendArrowTriangles(&batches->pitch, start, pitchEnd, 0.05, 0.275, 0.275);
    geometry_msgs::Point rollEnd = start;
    rollEnd.x += axes.r02 * 0.35; rollEnd.y += axes.r12 * 0.35;
    rollEnd.z += axes.r22 * 0.35;
    appendArrowTriangles(&batches->roll, start, rollEnd, 0.05, 0.275, 0.275);
    if (!includeLabel) return;
    visualization_msgs::Marker label = markerBase(
        stamp, "json_v2_editor_labels", markerId,
        visualization_msgs::Marker::TEXT_VIEW_FACING);
    label.pose.position = positionOf(node.position, 0.5);
    label.pose.position.x -= axes.r01 * 0.3;
    label.pose.position.y -= axes.r11 * 0.3;
    label.scale.x = label.scale.y = label.scale.z = 0.35;
    label.color.r = label.color.g = label.color.b = label.color.a = 1.0f;
    label.text = (node.name.isEmpty() ? node.id : node.name).toStdString();
    array->markers.push_back(label);
}

void appendBatchedEdge(BatchedMarkers* batches,
                       visualization_msgs::MarkerArray* array,
                       const JsonEdge& edge, int edgeIndex,
                       const JsonNode& fromNode, const JsonNode& toNode,
                       const ros::Time& stamp, bool includeCurveLine) {
    QVector<JsonPoint> controls;
    if (edge.curve && edge.curve->controlPoints.size() == 2)
        controls = edge.curve->controlPoints;
    const int group = static_cast<int>(edgeColorGroup(edge.types));
    if (controls.size() == 2) {
        if (includeCurveLine) {
            visualization_msgs::Marker line = markerBase(
                stamp, "json_v2_editor_edges", edgeIndex,
                visualization_msgs::Marker::LINE_STRIP);
            line.scale.x = 0.05;
            line.color = edgeColor(edge.types);
            const double sampleDistance = std::max(0.01, edge.curve->sampleDistance);
            const double controlLength = distance3d(fromNode.position, controls.at(0)) +
                                         distance3d(controls.at(0), controls.at(1)) +
                                         distance3d(controls.at(1), toNode.position);
            const int samples = std::clamp(
                static_cast<int>(std::ceil(controlLength / sampleDistance)), 8, 500);
            for (int index = 0; index <= samples; ++index) {
                line.points.push_back(interpolate(
                    fromNode.position, toNode.position, controls,
                    static_cast<double>(index) / samples));
            }
            array->markers.push_back(line);
        }
    } else {
        batches->straightEdges[group].points.push_back(
            interpolate(fromNode.position, toNode.position, controls, 0.0));
        batches->straightEdges[group].points.push_back(
            interpolate(fromNode.position, toNode.position, controls, 1.0));
    }
    auto addDirection = [&](double startT, double endT) {
        if (controls.size() == 2) {
            appendCurvedDirectionArrow(
                &batches->edgeDirectionShafts[group],
                &batches->edgeDirections[group],
                fromNode.position, toNode.position, controls,
                startT, endT, kDirectionArrowHeadDiameter,
                kDirectionArrowHeadLength);
            return;
        }
        appendArrowTriangles(
            &batches->edgeDirections[group],
            interpolate(fromNode.position, toNode.position, controls, startT),
            interpolate(fromNode.position, toNode.position, controls, endT),
            kDirectionArrowShaftWidth, kDirectionArrowHeadDiameter,
            kDirectionArrowHeadLength);
    };
    if (edge.direction.toUpper() == QStringLiteral("BOTH")) {
        addDirection(0.52, 0.68);
        addDirection(0.48, 0.32);
    } else {
        addDirection(0.42, 0.58);
    }
}

std::array<geometry_msgs::Point, 8> geometryCorners(
        const JsonGeometryWorldPose& world, const JsonGeometry& geometry) {
    const double hx = geometry.size.x * 0.5;
    const double hy = geometry.size.y * 0.5;
    const double hz = geometry.size.z * 0.5;
    const std::array<JsonPoint, 8> local{{
        {-hx, -hy, -hz}, {hx, -hy, -hz}, {hx, hy, -hz}, {-hx, hy, -hz},
        {-hx, -hy, hz}, {hx, -hy, hz}, {hx, hy, hz}, {-hx, hy, hz}}};
    std::array<geometry_msgs::Point, 8> result;
    for (size_t index = 0; index < local.size(); ++index) {
        const JsonPoint rotated = rotatePoint(world.orientation, local[index]);
        result[index] = positionOf({world.position.x + rotated.x,
                                    world.position.y + rotated.y,
                                    world.position.z + rotated.z});
    }
    return result;
}

void appendBatchedGeometry(BatchedMarkers* batches,
                           visualization_msgs::MarkerArray* array,
                           const JsonBinding& binding, const JsonNode& node,
                           const ros::Time& stamp, bool includeLabel) {
    const BindingGeometry value = bindingGeometry(binding);
    if (!value.geometry) return;
    JsonGeometryWorldPose world;
    if (!geometryWorldPose(node, *value.geometry, &world)) return;
    const auto corners = geometryCorners(world, *value.geometry);
    visualization_msgs::Marker* fill = value.stock
        ? &batches->stockFill : &batches->chargeFill;
    visualization_msgs::Marker* outline = value.stock
        ? &batches->stockOutline : &batches->chargeOutline;
    constexpr int kTriangles[12][3] = {
        {0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7},
        {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5},
        {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}};
    for (const auto& triangle : kTriangles)
        appendTriangle(fill, corners[triangle[0]], corners[triangle[1]], corners[triangle[2]]);
    constexpr int kEdges[12][2] = {
        {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
        {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto& edge : kEdges) {
        outline->points.push_back(corners[edge[0]]);
        outline->points.push_back(corners[edge[1]]);
    }
    if (!includeLabel) return;
    visualization_msgs::Marker label = markerBase(
        stamp, value.stock ? "json_v2_editor_stock_geometry_label"
                           : "json_v2_editor_charge_geometry_label",
        geometryMarkerId(binding), visualization_msgs::Marker::TEXT_VIEW_FACING);
    const JsonPoint top = rotatePoint(
        world.orientation, JsonPoint{0.0, 0.0, value.geometry->size.z * 0.5});
    label.pose.position = positionOf({world.position.x + top.x,
                                      world.position.y + top.y,
                                      world.position.z + top.z + 0.25});
    label.scale.z = 0.28;
    label.color = geometryColor(value.stock, 1.0f);
    label.text = value.label.toStdString();
    array->markers.push_back(label);
}

void flushBatches(visualization_msgs::MarkerArray* array, BatchedMarkers* batches,
                  bool deleteEmpty) {
    auto append = [array, deleteEmpty](visualization_msgs::Marker& marker) {
        if (marker.points.empty()) {
            if (!deleteEmpty) return;
            marker.action = visualization_msgs::Marker::DELETE;
        }
        array->markers.push_back(marker);
    };
    append(batches->nodes);
    append(batches->yaw);
    append(batches->pitch);
    append(batches->roll);
    for (auto& marker : batches->straightEdges) append(marker);
    for (auto& marker : batches->edgeDirectionShafts) append(marker);
    for (auto& marker : batches->edgeDirections) append(marker);
    append(batches->stockFill);
    append(batches->stockOutline);
    append(batches->chargeFill);
    append(batches->chargeOutline);
}

void appendGeometryMarkers(visualization_msgs::MarkerArray* array,
                           const JsonBinding& binding, const JsonNode& node,
                           const ros::Time& stamp) {
    const BindingGeometry value = bindingGeometry(binding);
    if (!value.geometry) return;
    JsonGeometryWorldPose world;
    if (!geometryWorldPose(node, *value.geometry, &world)) return;

    const int markerId = geometryMarkerId(binding);
    const std::string prefix = value.stock
        ? "json_v2_editor_stock_geometry" : "json_v2_editor_charge_geometry";
    visualization_msgs::Marker fill = markerBase(
        stamp, prefix, markerId, visualization_msgs::Marker::CUBE);
    fill.pose.position = positionOf(world.position);
    fill.pose.orientation.x = world.orientation.x;
    fill.pose.orientation.y = world.orientation.y;
    fill.pose.orientation.z = world.orientation.z;
    fill.pose.orientation.w = world.orientation.w;
    fill.scale.x = value.geometry->size.x;
    fill.scale.y = value.geometry->size.y;
    fill.scale.z = value.geometry->size.z;
    fill.color = geometryColor(value.stock, 0.28f);
    array->markers.push_back(fill);

    visualization_msgs::Marker outline = markerBase(
        stamp, prefix + "_outline", markerId, visualization_msgs::Marker::LINE_LIST);
    outline.pose = fill.pose;
    outline.scale.x = 0.035;
    outline.color = geometryColor(value.stock, 1.0f);
    const double hx = value.geometry->size.x * 0.5;
    const double hy = value.geometry->size.y * 0.5;
    const double hz = value.geometry->size.z * 0.5;
    auto corner = [](double x, double y, double z) {
        geometry_msgs::Point point; point.x = x; point.y = y; point.z = z; return point;
    };
    const geometry_msgs::Point corners[8] = {
        corner(-hx, -hy, -hz), corner(hx, -hy, -hz),
        corner(hx, hy, -hz), corner(-hx, hy, -hz),
        corner(-hx, -hy, hz), corner(hx, -hy, hz),
        corner(hx, hy, hz), corner(-hx, hy, hz)};
    const int edges[12][2] = {
        {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
        {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto& edge : edges) {
        outline.points.push_back(corners[edge[0]]);
        outline.points.push_back(corners[edge[1]]);
    }
    array->markers.push_back(outline);

    visualization_msgs::Marker label = markerBase(
        stamp, prefix + "_label", markerId,
        visualization_msgs::Marker::TEXT_VIEW_FACING);
    const JsonPoint localTop{0.0, 0.0, hz};
    const JsonPoint top = rotatePoint(world.orientation, localTop);
    label.pose.position = positionOf(JsonPoint{
        world.position.x + top.x, world.position.y + top.y,
        world.position.z + top.z + 0.25});
    label.scale.z = 0.28;
    label.color = geometryColor(value.stock, 1.0f);
    label.text = value.label.toStdString();
    array->markers.push_back(label);
}

bool hideEditorEdge(const JsonMapDocument& document, int edgeIndex,
                    const JsonRenderOverlay& overlay) {
    if (edgeIndex == overlay.activeCurveEdge || edgeIndex == overlay.synchronizedReverseEdge)
        return true;
    const JsonEdge& edge = document.edges.at(edgeIndex);
    if (overlay.hiddenNodeIds.contains(edge.from) || overlay.hiddenNodeIds.contains(edge.to))
        return true;

    // 多节点拟合会替换首尾直连路径，预览时也隐藏这些待替换路径。
    if (overlay.hiddenNodeIds.isEmpty() || overlay.activeCurveEdge < 0 ||
        overlay.activeCurveEdge >= document.edges.size()) return false;
    const JsonEdge& fitted = document.edges.at(overlay.activeCurveEdge);
    return (edge.from == fitted.from && edge.to == fitted.to) ||
           (edge.from == fitted.to && edge.to == fitted.from);
}

}  // namespace

visualization_msgs::MarkerArray buildSelectionRectMarkers(
    bool visible, const QPointF& start, const QPointF& end, const ros::Time& stamp) {
    visualization_msgs::MarkerArray array;
    visualization_msgs::Marker fill = markerBase(
        stamp, "json_v2_editor_selection_rect_fill", 0, visualization_msgs::Marker::CUBE);
    visualization_msgs::Marker rectangle = markerBase(
        stamp, "json_v2_editor_selection_rect", 0, visualization_msgs::Marker::LINE_STRIP);
    if (!visible) {
        fill.action = visualization_msgs::Marker::DELETE;
        rectangle.action = visualization_msgs::Marker::DELETE;
        array.markers.push_back(fill);
        array.markers.push_back(rectangle);
        return array;
    }
    const double minX = std::min(start.x(), end.x());
    const double maxX = std::max(start.x(), end.x());
    const double minY = std::min(start.y(), end.y());
    const double maxY = std::max(start.y(), end.y());
    fill.pose.position.x = (minX + maxX) / 2.0;
    fill.pose.position.y = (minY + maxY) / 2.0;
    fill.pose.position.z = 0.05;
    fill.scale.x = std::max(maxX - minX, 0.001);
    fill.scale.y = std::max(maxY - minY, 0.001);
    fill.scale.z = 0.1;
    fill.color.r = 0.6f; fill.color.g = 0.9f; fill.color.b = 0.4f; fill.color.a = 0.15f;
    array.markers.push_back(fill);
    rectangle.scale.x = 0.08;
    rectangle.color.r = 0.0f; rectangle.color.g = 0.5f;
    rectangle.color.b = 0.0f; rectangle.color.a = 0.8f;
    auto append = [&rectangle](double x, double y) {
        geometry_msgs::Point point; point.x = x; point.y = y; point.z = 0.12;
        rectangle.points.push_back(point);
    };
    append(start.x(), start.y()); append(end.x(), start.y());
    append(end.x(), end.y()); append(start.x(), end.y()); append(start.x(), start.y());
    array.markers.push_back(rectangle);
    return array;
}

visualization_msgs::MarkerArray buildEditorOverlayMarkers(
    const JsonMapDocument& document, int floor, const ros::Time& stamp,
    const JsonRenderOverlay& overlay) {
    visualization_msgs::MarkerArray array;
    visualization_msgs::Marker clear = markerBase(
        stamp, "json_v2_editor_overlay", 0, visualization_msgs::Marker::SPHERE);
    clear.action = visualization_msgs::Marker::DELETEALL;
    array.markers.push_back(clear);

    int markerId = 1;
    QMap<QString, const JsonNode*> nodes;
    const bool needsNodeLookup = !overlay.selectedNodeIds.isEmpty() ||
        !overlay.virtualNodeIds.isEmpty() || !overlay.virtualFrom.isEmpty() ||
        !overlay.virtualTo.isEmpty() || !overlay.avoidancePreviewEdgeIds.isEmpty();
    if (needsNodeLookup) {
        for (const JsonNode& node : document.nodes) nodes.insert(node.id, &node);
    }

    for (int index = 0; index < overlay.batchPreviewPositions.size(); ++index) {
        const JsonPoint& position = overlay.batchPreviewPositions.at(index);
        const JsonQuaternion quaternion = index < overlay.batchPreviewQuaternions.size()
            ? overlay.batchPreviewQuaternions.at(index) : JsonQuaternion();
        const double yaw = std::atan2(
            2.0 * (quaternion.w * quaternion.z + quaternion.x * quaternion.y),
            1.0 - 2.0 * (quaternion.y * quaternion.y + quaternion.z * quaternion.z));

        visualization_msgs::Marker sphere = markerBase(
            stamp, "json_v2_batch_preview_nodes", markerId++, visualization_msgs::Marker::SPHERE);
        sphere.pose.position = positionOf(position, 0.08);
        sphere.scale.x = sphere.scale.y = 0.22;
        sphere.scale.z = 0.12;
        sphere.color.r = 0.05f; sphere.color.g = 0.85f;
        sphere.color.b = 1.0f; sphere.color.a = 0.85f;
        array.markers.push_back(sphere);

        visualization_msgs::Marker arrow = markerBase(
            stamp, "json_v2_batch_preview_yaw", markerId++, visualization_msgs::Marker::ARROW);
        arrow.points.push_back(positionOf(position, 0.1));
        geometry_msgs::Point arrowEnd = positionOf(position, 0.1);
        arrowEnd.x += std::cos(yaw) * 0.55;
        arrowEnd.y += std::sin(yaw) * 0.55;
        arrow.points.push_back(arrowEnd);
        arrow.scale.x = 0.05;
        arrow.scale.y = arrow.scale.z = 0.22;
        arrow.color = sphere.color;
        array.markers.push_back(arrow);

        visualization_msgs::Marker label = markerBase(
            stamp, "json_v2_batch_preview_labels", markerId++,
            visualization_msgs::Marker::TEXT_VIEW_FACING);
        label.pose.position = positionOf(position, 0.42);
        label.scale.z = 0.3;
        label.color = sphere.color;
        label.color.a = 1.0f;
        label.text = QStringLiteral("预览 %1").arg(index + 1).toStdString();
        array.markers.push_back(label);
    }

    if (overlay.approachPreviewFloor == floor && !overlay.approachPreviewPaths.isEmpty()) {
        std_msgs::ColorRGBA color;
        color.r = 1.0f; color.g = 0.55f; color.b = 0.05f; color.a = 0.95f;
        for (const QVector<JsonPoint>& path : overlay.approachPreviewPaths) {
            if (path.size() < 2) continue;
            visualization_msgs::Marker line = markerBase(
                stamp, "json_v2_stock_approach_preview", markerId++,
                visualization_msgs::Marker::LINE_STRIP);
            line.scale.x = 0.055;
            line.color = color;
            for (const JsonPoint& point : path) line.points.push_back(positionOf(point, 0.16));
            array.markers.push_back(line);

            for (int index = 0; index < path.size(); ++index) {
                const JsonPoint& point = path.at(index);
                visualization_msgs::Marker marker = markerBase(
                    stamp, "json_v2_stock_approach_preview_points", markerId++,
                    visualization_msgs::Marker::SPHERE);
                marker.pose.position = positionOf(point, 0.16);
                marker.scale.x = marker.scale.y = marker.scale.z = 0.18;
                marker.color = color;
                array.markers.push_back(marker);

                visualization_msgs::Marker label = markerBase(
                    stamp, "json_v2_stock_approach_preview_labels", markerId++,
                    visualization_msgs::Marker::TEXT_VIEW_FACING);
                label.pose.position = positionOf(point, 0.38);
                label.scale.z = 0.25;
                label.color = color;
                label.text = (index == 0 ? "A" : index == 1 ? "B" :
                              index == 2 ? "C" : "S");
                array.markers.push_back(label);
            }
        }
    }

    QStringList virtualNodeIds = overlay.virtualNodeIds;
    if (virtualNodeIds.isEmpty() && !overlay.virtualFrom.isEmpty() &&
        !overlay.virtualTo.isEmpty()) {
        virtualNodeIds << overlay.virtualFrom << overlay.virtualTo;
    }
    for (int segment = 0; segment + 1 < virtualNodeIds.size(); ++segment) {
        const JsonNode* fromNode = nodes.value(virtualNodeIds.at(segment), nullptr);
        const JsonNode* toNode = nodes.value(virtualNodeIds.at(segment + 1), nullptr);
        if (!fromNode || !toNode || fromNode->floor != floor || toNode->floor != floor) continue;
        const QVector<JsonPoint> controls;
        std_msgs::ColorRGBA color;
        color.r = 0.1f; color.g = 0.85f; color.b = 1.0f; color.a = 0.8f;
        visualization_msgs::Marker line = markerBase(
            stamp, "json_v2_editor_virtual_path", markerId++,
            visualization_msgs::Marker::LINE_STRIP);
        line.scale.x = 0.035;
        line.color = color;
        line.points.push_back(interpolate(fromNode->position, toNode->position, controls, 0.0));
        line.points.push_back(interpolate(fromNode->position, toNode->position, controls, 1.0));
        array.markers.push_back(line);
        auto addArrow = [&](double startT, double endT) {
            visualization_msgs::Marker arrow = markerBase(
                stamp, "json_v2_editor_virtual_direction", markerId++,
                visualization_msgs::Marker::ARROW);
            arrow.points.push_back(interpolate(fromNode->position, toNode->position, controls, startT));
            arrow.points.push_back(interpolate(fromNode->position, toNode->position, controls, endT));
            arrow.scale.x = 0.045;
            arrow.scale.y = arrow.scale.z = 0.24;
            arrow.color = color;
            array.markers.push_back(arrow);
        };
        if (overlay.virtualDirection == QStringLiteral("BOTH")) {
            addArrow(0.52, 0.68);
            addArrow(0.48, 0.32);
        } else {
            addArrow(0.42, 0.58);
        }
    }

    for (const QString& nodeId : overlay.selectedNodeIds) {
        const JsonNode* node = nodes.value(nodeId, nullptr);
        if (!node || node->floor != floor) continue;
        visualization_msgs::Marker highlight = markerBase(
            stamp, "json_v2_editor_selection", markerId++, visualization_msgs::Marker::SPHERE);
        highlight.pose.position = positionOf(node->position, 0.1);
        highlight.scale.x = highlight.scale.y = highlight.scale.z = 0.5;
        highlight.color.r = 1.0f;
        highlight.color.a = 1.0f;
        array.markers.push_back(highlight);
    }
    if (overlay.groupRotateCenterVisible) {
        // 整体旋转中心：一个扁平的圆盘 + "中心"文字标签，标记选区包围盒中心
        const JsonPoint center{overlay.groupRotateCenter.x(), overlay.groupRotateCenter.y(), 0.0};
        visualization_msgs::Marker disc = markerBase(
            stamp, "json_v2_group_rotate_center", markerId++,
            visualization_msgs::Marker::SPHERE);
        disc.pose.position = positionOf(center, 0.05);
        disc.scale.x = disc.scale.y = 0.4;
        disc.scale.z = 0.06;
        disc.color.r = 1.0f; disc.color.g = 0.55f; disc.color.b = 0.05f;
        disc.color.a = 0.9f;
        array.markers.push_back(disc);

        visualization_msgs::Marker label = markerBase(
            stamp, "json_v2_group_rotate_center_label", markerId++,
            visualization_msgs::Marker::TEXT_VIEW_FACING);
        label.pose.position = positionOf(center, 0.42);
        label.scale.z = 0.28;
        label.color = disc.color;
        label.color.a = 1.0f;
        label.text = QStringLiteral("旋转中心").toStdString();
        array.markers.push_back(label);
    }
    // 框选整体旋转"原位置"幽灵标记：灰色半透明球体 + 朝向箭头
    for (int index = 0; index < overlay.groupRotateOriginPositions.size(); ++index) {
        const JsonPoint& position = overlay.groupRotateOriginPositions.at(index);
        const JsonQuaternion quaternion = index < overlay.groupRotateOriginQuaternions.size()
            ? overlay.groupRotateOriginQuaternions.at(index) : JsonQuaternion();

        visualization_msgs::Marker sphere = markerBase(
            stamp, "json_v2_group_rotate_origin", markerId++,
            visualization_msgs::Marker::SPHERE);
        sphere.pose.position = positionOf(position, 0.06);
        sphere.scale.x = sphere.scale.y = sphere.scale.z = 0.32;
        sphere.color.r = 0.2f; sphere.color.g = 0.5f; sphere.color.b = 1.0f;
        sphere.color.a = 0.45f;
        array.markers.push_back(sphere);

        visualization_msgs::Marker arrow = markerBase(
            stamp, "json_v2_group_rotate_origin", markerId++,
            visualization_msgs::Marker::ARROW);
        arrow.pose.position = positionOf(position, 0.1);
        arrow.pose.orientation.x = quaternion.x;
        arrow.pose.orientation.y = quaternion.y;
        arrow.pose.orientation.z = quaternion.z;
        arrow.pose.orientation.w = quaternion.w;
        arrow.scale.x = 0.6;
        arrow.scale.y = arrow.scale.z = 0.09;
        arrow.color = sphere.color;
        array.markers.push_back(arrow);
    }
    // 框选整体旋转"原位置"路线：蓝色半透明连线
    for (int index = 0; index < overlay.groupRotateOriginPathStarts.size(); ++index) {
        if (index >= overlay.groupRotateOriginPathEnds.size()) break;
        const JsonPoint& from = overlay.groupRotateOriginPathStarts.at(index);
        const JsonPoint& to = overlay.groupRotateOriginPathEnds.at(index);
        visualization_msgs::Marker line = markerBase(
            stamp, "json_v2_group_rotate_origin_path", markerId++,
            visualization_msgs::Marker::LINE_LIST);
        line.scale.x = 0.06;
        line.color.r = 0.2f; line.color.g = 0.5f; line.color.b = 1.0f;
        line.color.a = 0.5f;
        line.points.push_back(positionOf(from, 0.05));
        line.points.push_back(positionOf(to, 0.05));
        array.markers.push_back(line);
    }
    if (!overlay.avoidancePreviewEdgeIds.isEmpty()) {
        // 按稳定 ID 解析，删除/拆分路径后仍指向同一条路径。
        QHash<QString, const JsonEdge*> edgesById;
        for (const JsonEdge& edge : document.edges) edgesById.insert(edgeIdKey(edge.id), &edge);
        for (const QString& edgeKey : overlay.avoidancePreviewEdgeIds) {
            const JsonEdge* edge = edgesById.value(edgeKey, nullptr);
            if (!edge) continue;
            const JsonNode* fromNode = nodes.value(edge->from, nullptr);
            const JsonNode* toNode = nodes.value(edge->to, nullptr);
            if (!fromNode || !toNode || fromNode->floor != floor || toNode->floor != floor)
                continue;
            JsonAvoidance avoidance;
            if (overlay.avoidancePreviewOverrides.contains(edgeKey)) {
                avoidance = overlay.avoidancePreviewOverrides.value(edgeKey);
            } else if (edge->avoidance) {
                avoidance = *edge->avoidance;
            } else {
                continue;
            }
            if (!avoidance.enabled) continue;
            appendAvoidanceZoneMarkers(&array, *edge, *fromNode, *toNode, avoidance,
                                       stamp, &markerId);
        }
    }
    if (overlay.selectionRectVisible) {
        const visualization_msgs::MarkerArray selection = buildSelectionRectMarkers(
            true, overlay.selectionStart, overlay.selectionEnd, stamp);
        array.markers.insert(array.markers.end(), selection.markers.begin(), selection.markers.end());
    }
    return array;
}

visualization_msgs::MarkerArray buildZoneHighlightMarkers(
    const QVector<JsonPoint>& positions, const ros::Time& stamp,
    float red, float green, float blue, float alpha, double radius) {
    visualization_msgs::MarkerArray array;
    visualization_msgs::Marker clear = markerBase(
        stamp, "json_zone_station_highlight", 0, visualization_msgs::Marker::TRIANGLE_LIST);
    clear.action = visualization_msgs::Marker::DELETEALL;
    array.markers.push_back(clear);

    constexpr int segments = 64;
    constexpr double twoPi = 6.28318530717958647692;
    for (int index = 0; index < positions.size(); ++index) {
        const JsonPoint& center = positions.at(index);
        visualization_msgs::Marker disc = markerBase(
            stamp, "json_zone_station_highlight", index + 1,
            visualization_msgs::Marker::TRIANGLE_LIST);
        disc.scale.x = disc.scale.y = disc.scale.z = 1.0;
        disc.color.r = red;
        disc.color.g = green;
        disc.color.b = blue;
        disc.color.a = alpha;
        for (int segment = 0; segment < segments; ++segment) {
            const double angle0 = twoPi * segment / segments;
            const double angle1 = twoPi * (segment + 1) / segments;
            geometry_msgs::Point origin = positionOf(center, 0.01);
            geometry_msgs::Point edge0 = origin;
            geometry_msgs::Point edge1 = origin;
            edge0.x += radius * std::cos(angle0);
            edge0.y += radius * std::sin(angle0);
            edge1.x += radius * std::cos(angle1);
            edge1.y += radius * std::sin(angle1);
            disc.points.push_back(origin);
            disc.points.push_back(edge0);
            disc.points.push_back(edge1);
        }
        array.markers.push_back(disc);
    }
    return array;
}

visualization_msgs::MarkerArray buildCurvePreviewMarkers(
    const JsonMapDocument& document, int floor, int edgeIndex, const ros::Time& stamp,
    bool synchronizedReverse) {
    visualization_msgs::MarkerArray array;
    visualization_msgs::Marker clear = markerBase(stamp, "curve_preview", 0,
                                                   visualization_msgs::Marker::SPHERE);
    clear.action = visualization_msgs::Marker::DELETEALL;
    array.markers.push_back(clear);
    if (edgeIndex < 0 || edgeIndex >= document.edges.size()) return array;
    QMap<QString, const JsonNode*> nodes;
    for (const JsonNode& node : document.nodes) nodes.insert(node.id, &node);
    JsonEdge edge = document.edges.at(edgeIndex);
    const JsonNode* fromNode = nodes.value(edge.from, nullptr);
    const JsonNode* toNode = nodes.value(edge.to, nullptr);
    if (!fromNode || !toNode || !edge.curve || edge.curve->controlPoints.size() != 2 ||
        fromNode->floor != floor || toNode->floor != floor) return array;
    const JsonPoint& from = fromNode->position;
    const JsonPoint& to = toNode->position;
    const QVector<JsonPoint>& controls = edge.curve->controlPoints;
    // 同步编辑的两条边共用曲线几何，拖动时在预览曲线上标出两个方向。
    if (synchronizedReverse) edge.direction = QStringLiteral("BOTH");
    appendEdgeMarkers(&array, edge, edgeIndex, *fromNode, *toNode, stamp, true);
    auto addPoint = [&](const JsonPoint& position, int id, float red, float green,
                        float blue, double diameter, const char* labelText) {
        visualization_msgs::Marker point = markerBase(stamp, "curve_preview", id,
                                                       visualization_msgs::Marker::SPHERE);
        point.pose.position = positionOf(position, 0.15);
        point.scale.x = point.scale.y = point.scale.z = diameter;
        point.color.r = red; point.color.g = green; point.color.b = blue; point.color.a = 1.0f;
        array.markers.push_back(point);
        visualization_msgs::Marker label = markerBase(stamp, "curve_preview_labels", id,
                                                       visualization_msgs::Marker::TEXT_VIEW_FACING);
        label.pose.position = positionOf(position, 0.48);
        label.scale.z = id <= 2 ? 0.25 : 0.28;
        label.color = point.color; label.text = labelText;
        array.markers.push_back(label);
    };
    addPoint(from, 1, 1.0f, 0.6f, 0.0f, 0.4, "起点");
    addPoint(to, 2, 0.0f, 0.8f, 1.0f, 0.4, "终点");
    addPoint(controls.at(0), 3, 1.0f, 0.4f, 0.0f, 0.35, "CP1 (Ctrl+拖拽)");
    addPoint(controls.at(1), 4, 0.0f, 1.0f, 0.3f, 0.35, "CP2 (Ctrl+拖拽)");
    visualization_msgs::Marker guides = markerBase(stamp, "curve_preview_control_lines", 0,
                                                    visualization_msgs::Marker::LINE_LIST);
    guides.scale.x = 0.03; guides.color.r = guides.color.g = guides.color.b = 0.7f;
    guides.color.a = 0.8f;
    guides.points.push_back(positionOf(from, 0.08)); guides.points.push_back(positionOf(controls.at(0), 0.08));
    guides.points.push_back(positionOf(controls.at(0), 0.08)); guides.points.push_back(positionOf(controls.at(1), 0.08));
    guides.points.push_back(positionOf(controls.at(1), 0.08)); guides.points.push_back(positionOf(to, 0.08));
    array.markers.push_back(guides);
    return array;
}

visualization_msgs::MarkerArray buildEditorNodeDeltaMarkers(
    const JsonMapDocument& document, int floor, const ros::Time& stamp,
    const QStringList& nodeIds, const JsonRenderOverlay& overlay,
    JsonMarkerRenderMode renderMode) {
    visualization_msgs::MarkerArray array;
    if (nodeIds.isEmpty()) return array;

    QSet<QString> changed;
    for (const QString& nodeId : nodeIds) changed.insert(nodeId);
    const QMap<QString, int> nodeIndices = document.nodeIndex();
    QMap<QString, const JsonNode*> nodes;
    for (const JsonNode& node : document.nodes) nodes.insert(node.id, &node);

    if (renderMode == JsonMarkerRenderMode::Batched) {
        BatchedMarkers batches(stamp);
        for (int nodeIndex = 0; nodeIndex < document.nodes.size(); ++nodeIndex) {
            const JsonNode& node = document.nodes.at(nodeIndex);
            if (node.id.isEmpty() || node.floor != floor ||
                overlay.hiddenNodeIds.contains(node.id)) {
                continue;
            }
            appendBatchedNode(&batches, &array, node, nodeIndex, stamp,
                              changed.contains(node.id));
        }

        for (int edgeIndex = 0; edgeIndex < document.edges.size(); ++edgeIndex) {
            if (hideEditorEdge(document, edgeIndex, overlay)) continue;
            const JsonEdge& edge = document.edges.at(edgeIndex);
            const JsonNode* fromNode = nodes.value(edge.from, nullptr);
            const JsonNode* toNode = nodes.value(edge.to, nullptr);
            if (!fromNode || !toNode || fromNode->floor != floor || toNode->floor != floor)
                continue;
            const bool changedEdge = changed.contains(edge.from) || changed.contains(edge.to);
            appendBatchedEdge(&batches, &array, edge, edgeIndex, *fromNode, *toNode,
                              stamp, changedEdge);
        }
        for (const JsonBinding& binding : document.bindings) {
            if (overlay.hiddenNodeIds.contains(binding.pointId)) continue;
            const JsonNode* node = nodes.value(binding.pointId, nullptr);
            if (!node || node->floor != floor) continue;
            appendBatchedGeometry(&batches, &array, binding, *node, stamp,
                                  changed.contains(binding.pointId));
        }

        for (const QString& nodeId : changed) {
            const int nodeIndex = nodeIndices.value(nodeId, -1);
            const JsonNode* node = nodes.value(nodeId, nullptr);
            if (nodeIndex >= 0 && node && node->floor == floor &&
                overlay.hiddenNodeIds.contains(nodeId)) {
                visualization_msgs::Marker label = markerBase(
                    stamp, "json_v2_editor_labels", nodeIndex,
                    visualization_msgs::Marker::TEXT_VIEW_FACING);
                label.action = visualization_msgs::Marker::DELETE;
                array.markers.push_back(label);
            }
        }
        flushBatches(&array, &batches, true);
        return array;
    }

    for (const QString& nodeId : changed) {
        const int nodeIndex = nodeIndices.value(nodeId, -1);
        const JsonNode* node = nodes.value(nodeId, nullptr);
        if (nodeIndex < 0 || !node || node->id.isEmpty() || node->floor != floor ||
            overlay.hiddenNodeIds.contains(nodeId)) {
            continue;
        }
        appendNodeMarkers(&array, *node, nodeIndex, stamp);
    }

    for (int edgeIndex = 0; edgeIndex < document.edges.size(); ++edgeIndex) {
        const JsonEdge& edge = document.edges.at(edgeIndex);
        if (!changed.contains(edge.from) && !changed.contains(edge.to)) continue;
        if (hideEditorEdge(document, edgeIndex, overlay)) continue;
        const JsonNode* fromNode = nodes.value(edge.from, nullptr);
        const JsonNode* toNode = nodes.value(edge.to, nullptr);
        if (!fromNode || !toNode || fromNode->floor != floor || toNode->floor != floor)
            continue;
        appendEdgeMarkers(&array, edge, edgeIndex, *fromNode, *toNode, stamp);
    }
    for (const JsonBinding& binding : document.bindings) {
        if (!changed.contains(binding.pointId) ||
            overlay.hiddenNodeIds.contains(binding.pointId)) continue;
        const JsonNode* node = nodes.value(binding.pointId, nullptr);
        if (!node || node->floor != floor) continue;
        appendGeometryMarkers(&array, binding, *node, stamp);
    }
    return array;
}

visualization_msgs::MarkerArray buildEditorMarkers(
    const JsonMapDocument& document, int floor, const ros::Time& stamp,
    const JsonRenderOverlay& overlay, JsonMarkerRenderMode renderMode) {
    visualization_msgs::MarkerArray array;
    visualization_msgs::Marker clear = markerBase(stamp, "json_v2_editor", 0,
                                                   visualization_msgs::Marker::SPHERE);
    clear.action = visualization_msgs::Marker::DELETEALL;
    array.markers.push_back(clear);
    int markerId = 1;
    QMap<QString, const JsonNode*> nodes;
    BatchedMarkers batches(stamp);
    for (int nodeIndex = 0; nodeIndex < document.nodes.size(); ++nodeIndex) {
        const JsonNode& node = document.nodes.at(nodeIndex);
        nodes.insert(node.id, &node);
        if (node.id.isEmpty() || overlay.hiddenNodeIds.contains(node.id) || node.floor != floor) continue;
        if (renderMode == JsonMarkerRenderMode::Batched)
            appendBatchedNode(&batches, &array, node, nodeIndex, stamp, true);
        else
            appendNodeMarkers(&array, node, nodeIndex, stamp);
    }
    for (int index = 0; index < overlay.batchPreviewPositions.size(); ++index) {
        const JsonPoint& position = overlay.batchPreviewPositions.at(index);
        const JsonQuaternion quaternion = index < overlay.batchPreviewQuaternions.size()
            ? overlay.batchPreviewQuaternions.at(index) : JsonQuaternion();
        const double yaw = std::atan2(
            2.0 * (quaternion.w * quaternion.z + quaternion.x * quaternion.y),
            1.0 - 2.0 * (quaternion.y * quaternion.y + quaternion.z * quaternion.z));

        visualization_msgs::Marker sphere = markerBase(
            stamp, "json_v2_batch_preview_nodes", markerId++,
            visualization_msgs::Marker::SPHERE);
        sphere.pose.position = positionOf(position, 0.08);
        sphere.scale.x = sphere.scale.y = 0.22;
        sphere.scale.z = 0.12;
        sphere.color.r = 0.05f;
        sphere.color.g = 0.85f;
        sphere.color.b = 1.0f;
        sphere.color.a = 0.85f;
        array.markers.push_back(sphere);

        visualization_msgs::Marker arrow = markerBase(
            stamp, "json_v2_batch_preview_yaw", markerId++,
            visualization_msgs::Marker::ARROW);
        arrow.points.push_back(positionOf(position, 0.1));
        geometry_msgs::Point arrowEnd = positionOf(position, 0.1);
        arrowEnd.x += std::cos(yaw) * 0.55;
        arrowEnd.y += std::sin(yaw) * 0.55;
        arrow.points.push_back(arrowEnd);
        arrow.scale.x = 0.05;
        arrow.scale.y = arrow.scale.z = 0.22;
        arrow.color = sphere.color;
        array.markers.push_back(arrow);

        visualization_msgs::Marker label = markerBase(
            stamp, "json_v2_batch_preview_labels", markerId++,
            visualization_msgs::Marker::TEXT_VIEW_FACING);
        label.pose.position = positionOf(position, 0.42);
        label.scale.z = 0.3;
        label.color = sphere.color;
        label.color.a = 1.0f;
        label.text = QStringLiteral("预览 %1").arg(index + 1).toStdString();
        array.markers.push_back(label);
    }
    for (int edgeIndex = 0; edgeIndex < document.edges.size(); ++edgeIndex) {
        if (hideEditorEdge(document, edgeIndex, overlay)) continue;
        const JsonEdge& edge = document.edges.at(edgeIndex);
        const JsonNode* fromNode = nodes.value(edge.from, nullptr);
        const JsonNode* toNode = nodes.value(edge.to, nullptr);
        if (!fromNode || !toNode || fromNode->floor != floor || toNode->floor != floor) continue;
        if (renderMode == JsonMarkerRenderMode::Batched)
            appendBatchedEdge(&batches, &array, edge, edgeIndex, *fromNode, *toNode,
                              stamp, true);
        else
            appendEdgeMarkers(&array, edge, edgeIndex, *fromNode, *toNode, stamp);
    }
    for (const JsonBinding& binding : document.bindings) {
        if (overlay.hiddenNodeIds.contains(binding.pointId)) continue;
        const JsonNode* node = nodes.value(binding.pointId, nullptr);
        if (!node || node->floor != floor) continue;
        if (renderMode == JsonMarkerRenderMode::Batched)
            appendBatchedGeometry(&batches, &array, binding, *node, stamp, true);
        else
            appendGeometryMarkers(&array, binding, *node, stamp);
    }
    if (renderMode == JsonMarkerRenderMode::Batched)
        flushBatches(&array, &batches, false);
    QStringList virtualNodeIds = overlay.virtualNodeIds;
    if (virtualNodeIds.isEmpty() && !overlay.virtualFrom.isEmpty() && !overlay.virtualTo.isEmpty())
        virtualNodeIds << overlay.virtualFrom << overlay.virtualTo;
    for (int segment = 0; segment + 1 < virtualNodeIds.size(); ++segment) {
        const JsonNode* fromNode = nodes.value(virtualNodeIds.at(segment), nullptr);
        const JsonNode* toNode = nodes.value(virtualNodeIds.at(segment + 1), nullptr);
        if (!fromNode || !toNode || fromNode->floor != floor || toNode->floor != floor) continue;
        QVector<JsonPoint> controls;
        std_msgs::ColorRGBA color; color.r = 0.1f; color.g = 0.85f; color.b = 1.0f; color.a = 0.8f;
        visualization_msgs::Marker line = markerBase(stamp, "json_v2_editor_virtual_path", markerId++, visualization_msgs::Marker::LINE_STRIP);
        line.scale.x = 0.035; line.color = color;
        line.points.push_back(interpolate(fromNode->position, toNode->position, controls, 0.0));
        line.points.push_back(interpolate(fromNode->position, toNode->position, controls, 1.0));
        array.markers.push_back(line);
        auto addVirtualArrow = [&](double startT, double endT) {
            visualization_msgs::Marker arrow = markerBase(stamp, "json_v2_editor_virtual_direction", markerId++, visualization_msgs::Marker::ARROW);
            arrow.points.push_back(interpolate(fromNode->position, toNode->position, controls, startT));
            arrow.points.push_back(interpolate(fromNode->position, toNode->position, controls, endT));
            arrow.scale.x = 0.045; arrow.scale.y = arrow.scale.z = 0.24; arrow.color = color;
            array.markers.push_back(arrow);
        };
        if (overlay.virtualDirection == QStringLiteral("BOTH")) {
            addVirtualArrow(0.52, 0.68); addVirtualArrow(0.48, 0.32);
        } else addVirtualArrow(0.42, 0.58);
    }
    for (const QString& nodeId : overlay.selectedNodeIds) {
        const JsonNode* node = nodes.value(nodeId, nullptr);
        if (!node || node->floor != floor) continue;
        visualization_msgs::Marker highlight = markerBase(stamp, "json_v2_editor_selection", markerId++, visualization_msgs::Marker::SPHERE);
        highlight.pose.position = positionOf(node->position, 0.1);
        highlight.scale.x = highlight.scale.y = highlight.scale.z = 0.5;
        highlight.color.r = 1.0f; highlight.color.g = 0.0f; highlight.color.b = 0.0f; highlight.color.a = 1.0f;
        array.markers.push_back(highlight);
    }
    if (overlay.selectionRectVisible) {
        const visualization_msgs::MarkerArray selection = buildSelectionRectMarkers(true, overlay.selectionStart, overlay.selectionEnd, stamp);
        array.markers.insert(array.markers.end(), selection.markers.begin(), selection.markers.end());
    }
    return array;
}

}  // namespace jsonv2
}  // namespace forklift_nav
