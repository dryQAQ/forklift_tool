#ifndef FORKLIFT_NAV_DEPLOY_JSON_RVIZ_MARKER_BUILDER_H
#define FORKLIFT_NAV_DEPLOY_JSON_RVIZ_MARKER_BUILDER_H

#include <ros/time.h>
#include <visualization_msgs/MarkerArray.h>

#include <limits>

#include <QMap>
#include <QPointF>
#include <QStringList>
#include <QVector>

#include "forklift_nav_deploy/json/json_map_document.h"

namespace forklift_nav {
namespace jsonv2 {

enum class JsonMarkerRenderMode {
    Legacy,
    Batched
};

struct JsonRenderOverlay {
    QStringList selectedNodeIds;
    QStringList hiddenNodeIds;
    bool selectionRectVisible = false;
    QPointF selectionStart;
    QPointF selectionEnd;
    int activeCurveEdge = -1;
    int synchronizedReverseEdge = -1;
    QString virtualFrom;
    QString virtualTo;
    QStringList virtualNodeIds;
    QString virtualDirection = QStringLiteral("ONE");
    QVector<JsonPoint> batchPreviewPositions;
    QVector<JsonQuaternion> batchPreviewQuaternions;
    QVector<QVector<JsonPoint>> approachPreviewPaths;
    int approachPreviewFloor = std::numeric_limits<int>::min();
    // 避障区域虚线预览：优先使用 overrides 中的临时参数，否则使用路径自身配置。
    // 使用边 ID 的稳定文本键（jsonv2::edgeIdKey）而不是数组下标，
    // 避免编辑过程中删除/拆分路径导致下标位移后画到别的路径上。
    QVector<QString> avoidancePreviewEdgeIds;
    QMap<QString, JsonAvoidance> avoidancePreviewOverrides;
    // 框选整体旋转中心标记（选区包围盒中心）
    bool groupRotateCenterVisible = false;
    QPointF groupRotateCenter;
    // 框选整体旋转的"原位置"幽灵标记（蓝色球体 + 朝向箭头 + 路线）
    QVector<JsonPoint> groupRotateOriginPositions;
    QVector<JsonQuaternion> groupRotateOriginQuaternions;
    QVector<JsonPoint> groupRotateOriginPathStarts;
    QVector<JsonPoint> groupRotateOriginPathEnds;
};

visualization_msgs::MarkerArray buildEditorMarkers(
    const JsonMapDocument& document, int floor, const ros::Time& stamp,
    const JsonRenderOverlay& overlay = JsonRenderOverlay(),
    JsonMarkerRenderMode renderMode = JsonMarkerRenderMode::Legacy);

// Builds ADD/MODIFY markers only for changed nodes and their adjacent edges.
// Marker IDs match buildEditorMarkers(), so RViz can update objects in place.
visualization_msgs::MarkerArray buildEditorNodeDeltaMarkers(
    const JsonMapDocument& document, int floor, const ros::Time& stamp,
    const QStringList& nodeIds,
    const JsonRenderOverlay& overlay = JsonRenderOverlay(),
    JsonMarkerRenderMode renderMode = JsonMarkerRenderMode::Legacy);

visualization_msgs::MarkerArray buildEditorOverlayMarkers(
    const JsonMapDocument& document, int floor, const ros::Time& stamp,
    const JsonRenderOverlay& overlay);

visualization_msgs::MarkerArray buildZoneHighlightMarkers(
    const QVector<JsonPoint>& positions, const ros::Time& stamp,
    float red, float green, float blue, float alpha, double radius);

visualization_msgs::MarkerArray buildSelectionRectMarkers(
    bool visible, const QPointF& start, const QPointF& end, const ros::Time& stamp);

visualization_msgs::MarkerArray buildCurvePreviewMarkers(
    const JsonMapDocument& document, int floor, int edgeIndex, const ros::Time& stamp,
    bool synchronizedReverse = false);

}  // namespace jsonv2
}  // namespace forklift_nav

#endif
