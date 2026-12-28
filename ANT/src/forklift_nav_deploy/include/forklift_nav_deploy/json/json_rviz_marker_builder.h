#ifndef FORKLIFT_NAV_DEPLOY_JSON_RVIZ_MARKER_BUILDER_H
#define FORKLIFT_NAV_DEPLOY_JSON_RVIZ_MARKER_BUILDER_H

#include <ros/time.h>
#include <visualization_msgs/MarkerArray.h>

#include <limits>

#include <QColor>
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

/**
 * @brief 站点/路线/标签的显示尺寸与站点名颜色。
 *
 * 默认值来自部署工具实测：
 *   - 站点球直径 0.12；
 *   - 路线宽 0.20 × 站点直径 = 0.024；
 *   - 站点名标签文字高度 0.35；
 *   - 站点名标签文字颜色 #396059；
 *   - 库位名称/编号默认不上画布（show_stock_label=false，库位站点只显示 ID）；
 *   - 选中高亮球直径默认 2.5 × 站点直径，可用 selection_size 覆盖。
 *
 * ant_ui 的显示配置（ant_ui.json 的 display 段）会把这些键灌入兼容参数层；
 * 独立 ROS 工具也可通过同名 ROS 参数覆盖。配置只在进程内首次使用时读取一次，
 * 改动后需重启（ant_ui 设置窗口保存后会调用 reloadMarkerStyle() 立即重读）。
 */
struct JsonMarkerStyle {
    double nodeDiameter = 0.12;
    double edgeLineWidth = 0.024;
    double labelTextHeight = 0.35;
    /** 站点名标签文字颜色；对应显示配置 label_color，默认 #396059。 */
    QColor labelColor{0x39, 0x60, 0x59};
    /**
     * 是否在画布上显示库位名称/编号（display.show_stock_label，默认 false）。
     *
     * false：库位站点的标签只显示站点 ID，库位框上方也不显示库位名；
     * true：站点标签为「站点ID(库位名称)」，库位框上方显示库位名（旧口径）。
     */
    bool showStockLabel = false;
    /** 选中站点红色高亮球的直径（米）；0 = 自动取 2.5 × nodeDiameter。 */
    double selectionDiameter = 0.0;

    // ---- 需求 7：站点/路线配色 ----
    /** 站点球颜色；对应 display.station_color，默认 #396059。 */
    QColor nodeColor{0x39, 0x60, 0x59};
    /** 路线基色；对应 display.route_color，默认 #7A7F7B。 */
    QColor edgeColor{0x7a, 0x7f, 0x7b};
    /** 路线方向箭头颜色；对应 display.arrow_color，默认 #AB63B0。 */
    QColor arrowColor{0xab, 0x63, 0xb0};
    /** true = 仍按边类型着色（reverse/slope）；false（默认）= 统一用 edgeColor。 */
    bool routeTypeColor = false;

    // ---- 需求 9：停止点 / 充电点标识图标 ----
    /** 充电点标识图标底色；display.charge_color，默认 #17a673。 */
    QColor chargeColor{0x17, 0xa6, 0x73};
    /** 停止点标识图标底色；display.stop_color，默认 #d9534f。 */
    QColor stopColor{0xd9, 0x53, 0x4f};
    /** 充电点/停止点属性方框颜色；对应 display.charge_box_color / stop_box_color。 */
    QColor chargeBoxColor{0x17, 0xa6, 0x73};
    QColor stopBoxColor{0xd9, 0x53, 0x4f};
    /** 充电点方框边长（米）；display.charge_box_size_m，默认 1.0；0=沿用库位几何/connectBoxSize。 */
    double chargeBoxSize = 1.0;
    /** 停止点方框边长（米）；display.stop_box_size_m，默认 1.0；0=沿用库位几何/connectBoxSize。 */
    double stopBoxSize = 1.0;
    /** 充电点/停止点方框不透明度（0.05–1.0，默认 0.5=半透明）；display.charge_box_alpha / stop_box_alpha。 */
    float chargeBoxAlpha = 0.5f;
    float stopBoxAlpha = 0.5f;
    /** 是否生成旧的充电/停止站点标识图标；display.show_station_icons，默认 false。 */
    bool showStationIcons = false;

    // ---- 需求 15：对接点方框 ----
    /** 对接点半透明方框颜色；display.connect_box_color，默认 #ff9a2e。 */
    QColor connectColor{0xff, 0x9a, 0x2e};
    /** 对接点方框边长（米）；display.connect_box_size_m，默认 1.2。 */
    double connectBoxSize = 1.2;
    /** 普通对接点方框不透明度（0.05–1.0，默认 1=不透明）；display.connect_box_alpha。 */
    float connectBoxAlpha = 1.0f;
    /** 门控方框边长（米）；display.door_box_size_m，缺省回退 connectBoxSize。 */
    double doorBoxSize = 1.2;
    /** 门控方框不透明度（0.05–1.0，默认 0.5=半透明）；display.door_box_alpha，配置里有该键时优先。 */
    float doorBoxAlpha = 0.5f;
    /** 梯控方框边长（米）；display.elevator_box_size_m，缺省回退 connectBoxSize。 */
    double elevatorBoxSize = 1.2;
    /** 梯控方框不透明度（0.05–1.0，默认 0.5=半透明）；display.elevator_box_alpha，配置里有该键时优先。 */
    float elevatorBoxAlpha = 0.5f;
};

/** @brief 覆盖当前进程的显示尺寸（测试/宿主注入用）。 */
void setMarkerStyle(const JsonMarkerStyle& style);
/** @brief 当前显示尺寸；首次调用时从 ROS 参数读取，未配置则用默认值。 */
const JsonMarkerStyle& markerStyle();
/** @brief 重新从 ROS 参数读取显示尺寸（测试/配置重载用）。 */
void reloadMarkerStyle();

struct JsonRenderOverlay {
    QStringList selectedNodeIds;
    QStringList hiddenNodeIds;
    bool selectionRectVisible = false;
    QPointF selectionStart;
    QPointF selectionEnd;
    int activeCurveEdge = -1;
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

visualization_msgs::MarkerArray buildSelectionRectMarkers(
    bool visible, const QPointF& start, const QPointF& end, const ros::Time& stamp);

visualization_msgs::MarkerArray buildCurvePreviewMarkers(
    const JsonMapDocument& document, int floor, int edgeIndex, const ros::Time& stamp);

}  // namespace jsonv2
}  // namespace forklift_nav

#endif
