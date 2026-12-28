/**
 * @file rviz_marker_publisher.cpp
 * @brief RViz标记发布器实现
 */
#include "forklift_nav_deploy/ui/layout/rviz_marker_publisher.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"
#include "forklift_nav_deploy/ui/pose_render_axes.h"
#include "forklift_nav_deploy/core/station.h"
#include "forklift_nav_deploy/core/enums.h"

#include <QThread>
#include <QApplication>
#include <QVector3D>

#include <cmath>
#include <algorithm>

namespace forklift_nav {

namespace {

geometry_msgs::Point makePoint(double x, double y, double z) {
    geometry_msgs::Point point;
    point.x = x;
    point.y = y;
    point.z = z;
    return point;
}

geometry_msgs::Point cubicBezierPoint(double t,
                                      const geometry_msgs::Point& p0,
                                      const geometry_msgs::Point& p1,
                                      const geometry_msgs::Point& p2,
                                      const geometry_msgs::Point& p3) {
    const double u = 1.0 - t;
    const double tt = t * t;
    const double uu = u * u;
    const double uuu = uu * u;
    const double ttt = tt * t;
    return makePoint(uuu * p0.x + 3.0 * uu * t * p1.x + 3.0 * u * tt * p2.x + ttt * p3.x,
                     uuu * p0.y + 3.0 * uu * t * p1.y + 3.0 * u * tt * p2.y + ttt * p3.y,
                     uuu * p0.z + 3.0 * uu * t * p1.z + 3.0 * u * tt * p2.z + ttt * p3.z);
}

} // namespace

RvizMarkerPublisher::RvizMarkerPublisher(QObject* parent)
    : QObject(parent),
      mapManager_(nullptr),
      rvizWidget_(nullptr),
      currentFloor_(1),
      initialized_(false),
      flushTimer_(new QTimer(this)) {
    // 【优化】设置批量刷新间隔为 200ms（约5fps），大幅降低 CPU 占用
    // 预览更新已经使用 500ms 防抖，这里不需要太频繁
    flushTimer_->setInterval(200);
    connect(flushTimer_, &QTimer::timeout, this, &RvizMarkerPublisher::flushPendingUpdates);
}

RvizMarkerPublisher::~RvizMarkerPublisher() = default;

void RvizMarkerPublisher::setMapManager(MapManager* manager) {
    mapManager_ = manager;
}

void RvizMarkerPublisher::setRvizWidget(RvizEmbedWidget* widget) {
    rvizWidget_ = widget;
    initializePublishers();
}

bool RvizMarkerPublisher::isValid() const {
    return initialized_;
}

void RvizMarkerPublisher::setTemporarilyHiddenStations(const std::vector<int>& stationIds) {
    temporarilyHiddenStationIds_.clear();
    for (int id : stationIds) {
        temporarilyHiddenStationIds_.insert(id);
    }
}

void RvizMarkerPublisher::clearTemporarilyHiddenStations() {
    temporarilyHiddenStationIds_.clear();
}

void RvizMarkerPublisher::initializePublishers() {
    if (!markerPub_) {
        markerPub_ = nh_.advertise<visualization_msgs::MarkerArray>("map_markers", 10, true);
    }
    if (!curvePreviewPub_) {
        // 独立的曲线预览发布者，使用单独的 topic，不会影响真实站点
        curvePreviewPub_ = nh_.advertise<visualization_msgs::MarkerArray>("curve_preview_markers", 10, true);
    }
    if (!multiSelectPub_) {
        // 多选站点预览发布者，用于突出显示被选中的中间站点
        multiSelectPub_ = nh_.advertise<visualization_msgs::MarkerArray>("multi_select_preview", 10, true);
    }
    if (!groupRotateOriginPub_) {
        // 整体旋转"原位置"幽灵标记发布者，使用独立 topic，不影响真实站点
        groupRotateOriginPub_ = nh_.advertise<visualization_msgs::MarkerArray>("group_rotate_origin_markers", 10, true);
    }
    initialized_ = true;
}

void RvizMarkerPublisher::publish(int currentFloor) {
    if (!mapManager_ || !isValid()) return;

    const MapData* data = mapManager_->getData();
    if (!data) return;

    // 先发布 DELETEALL 清空之前的 markers
    deleteAllMarkers();

    // 收集当前楼层的站点指针
    std::vector<Station*> floorStations;
    for (const auto& station : data->stations) {
        if (station.floor != currentFloor) continue;
        if (temporarilyHiddenStationIds_.contains(station.id)) continue;
        floorStations.push_back(const_cast<Station*>(&station));
    }

    // 发布站点标记
    int stationCount = 0;
    publishStationMarkers(floorStations, currentFloor, stationCount);

    // 发布路径标记
    int pathCount = 0;
    publishPathMarkers(floorStations, currentFloor);

    int totalMarkers = stationCount + pathCount;
    emit publishCompleted(totalMarkers, stationCount, pathCount);
}

void RvizMarkerPublisher::deleteAllMarkers() {
    visualization_msgs::MarkerArray markerArray;
    visualization_msgs::Marker deleteAll;
    deleteAll.action = visualization_msgs::Marker::DELETEALL;
    deleteAll.header.stamp = ros::Time::now();
    deleteAll.header.frame_id = "map";

    std::vector<std::string> namespaces = {
        "basic_shapes", "MapMrkrArr", "yaw_arrows", "pitch_arrows",
        "roll_arrows", "pitch_z_lines", "roll_z_lines",
        "station_spheres", "path_arrows", "preview_stations", "v2_curve_paths", "v2_curve_path_arrows",
        // 注意：curve_preview 相关命名空间现在使用独立的 topic
    };

    for (const auto& ns : namespaces) {
        deleteAll.ns = ns;
        markerArray.markers.push_back(deleteAll);
    }

    markerPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}

void RvizMarkerPublisher::publishStationMarkers(const std::vector<Station*>& stations, int currentFloor, int& stationCount) {
    Q_UNUSED(currentFloor);

    visualization_msgs::MarkerArray markerArray;

    for (const Station* station : stations) {
        if (!station) continue;

        // 使用固定 ID：stationId * 10 + offset
        int baseId = station->id * 10;

        // 获取四元数
        double qx = station->pose.orientation.x;
        double qy = station->pose.orientation.y;
        double qz = station->pose.orientation.z;
        double qw = station->pose.orientation.w;

        // 标准化四元数
        double q_norm = std::sqrt(qx*qx + qy*qy + qz*qz + qw*qw);
        if (qw < 0) {
            qx = -qx; qy = -qy; qz = -qz; qw = -qw;
        }
        qx /= q_norm; qy /= q_norm; qz /= q_norm; qw /= q_norm;

        // 计算欧拉角
        double yaw, pitch, roll;
        computeEulerAngles(qx, qy, qz, qw, yaw, pitch, roll);

        // 计算旋转矩阵
        double r00, r01, r02, r10, r11, r12, r20, r21, r22;
        computeRotationMatrix(qx, qy, qz, qw, r00, r01, r02, r10, r11, r12, r20, r21, r22);

        // ========== 文字标签 ==========
        visualization_msgs::Marker textMarker;
        textMarker.header.frame_id = "map";
        textMarker.header.stamp = ros::Time::now();
        textMarker.ns = "basic_shapes";
        textMarker.action = visualization_msgs::Marker::ADD;
        textMarker.id = baseId;
        textMarker.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
        textMarker.pose.orientation.w = 1.0;
        textMarker.scale.x = 0.5;
        textMarker.scale.y = 0.5;
        textMarker.scale.z = 0.5;
        textMarker.color.r = 1.0;
        textMarker.color.g = 1.0;
        textMarker.color.b = 1.0;
        textMarker.color.a = 1.0;

        geometry_msgs::Point textPos;
        textPos.x = std::cos(yaw - M_PI / 2) * 0.25 + station->pose.position.x;
        textPos.y = std::sin(yaw - M_PI / 2) * 0.25 + station->pose.position.y;
        textPos.z = station->pose.position.z + 0.3;
        textMarker.pose.position = textPos;

        std::string stationLabel;
        if (station->carport && !station->carport->name.empty()) {
            // 库位站点显示格式: "站点ID(库位名称)"
            stationLabel = std::to_string(station->id) + "(" + station->carport->name + ")";
        } else if (!station->name.empty()) {
            stationLabel = station->name;
        } else {
            stationLabel = std::to_string(station->id);
        }
        textMarker.text = stationLabel;
        markerArray.markers.push_back(textMarker);

        // ========== Yaw箭头（黄色） ==========
        visualization_msgs::Marker yawArrow;
        yawArrow.header.frame_id = "map";
        yawArrow.header.stamp = ros::Time::now();
        yawArrow.ns = "yaw_arrows";
        yawArrow.action = visualization_msgs::Marker::ADD;
        yawArrow.type = visualization_msgs::Marker::ARROW;
        yawArrow.id = baseId + 1;
        yawArrow.scale.x = 0.05;
        yawArrow.scale.y = 0.275;
        yawArrow.scale.z = 0.275;
        yawArrow.color.r = 1.0;
        yawArrow.color.g = 0.85;
        yawArrow.color.b = 0.0;
        yawArrow.color.a = 1.0;

        geometry_msgs::Point yawStart, yawEnd;
        yawStart.x = station->pose.position.x;
        yawStart.y = station->pose.position.y;
        yawStart.z = station->pose.position.z + 0.05;
        yawEnd.x = station->pose.position.x + r00 * 0.5;
        yawEnd.y = station->pose.position.y - r10 * 0.5;
        yawEnd.z = station->pose.position.z + 0.05;
        yawArrow.points.push_back(yawStart);
        yawArrow.points.push_back(yawEnd);
        markerArray.markers.push_back(yawArrow);

        // ========== Pitch箭头（蓝色） ==========
        visualization_msgs::Marker pitchArrow;
        pitchArrow.header.frame_id = "map";
        pitchArrow.header.stamp = ros::Time::now();
        pitchArrow.ns = "pitch_arrows";
        pitchArrow.action = visualization_msgs::Marker::ADD;
        pitchArrow.type = visualization_msgs::Marker::ARROW;
        pitchArrow.id = baseId + 2;
        pitchArrow.scale.x = 0.05;
        pitchArrow.scale.y = 0.275;
        pitchArrow.scale.z = 0.275;
        pitchArrow.color.r = 0.0;
        pitchArrow.color.g = 0.5;
        pitchArrow.color.b = 1.0;
        pitchArrow.color.a = 1.0;

        double pitchLength = 0.4;
        geometry_msgs::Point pitchStart, pitchEnd;
        pitchStart.x = station->pose.position.x;
        pitchStart.y = station->pose.position.y;
        pitchStart.z = station->pose.position.z + 0.05;
        pitchEnd.x = pitchStart.x - r01 * pitchLength;
        pitchEnd.y = pitchStart.y + r11 * pitchLength;
        pitchEnd.z = station->pose.position.z + 0.05;
        pitchArrow.points.push_back(pitchStart);
        pitchArrow.points.push_back(pitchEnd);
        markerArray.markers.push_back(pitchArrow);

        // 注意：Pitch Z线和Roll Z线是可选的，跳过它们以保持ID一致性
        // 如果需要这些线，需要在 doUpdateStations 中单独处理

        // ========== Roll箭头（绿色） ==========
        visualization_msgs::Marker rollArrow;
        rollArrow.header.frame_id = "map";
        rollArrow.header.stamp = ros::Time::now();
        rollArrow.ns = "roll_arrows";
        rollArrow.action = visualization_msgs::Marker::ADD;
        rollArrow.type = visualization_msgs::Marker::ARROW;
        rollArrow.id = baseId + 3;
        rollArrow.scale.x = 0.05;
        rollArrow.scale.y = 0.275;
        rollArrow.scale.z = 0.275;
        rollArrow.color.r = 0.0;
        rollArrow.color.g = 1.0;
        rollArrow.color.b = 0.0;
        rollArrow.color.a = 1.0;

        double rollLength = 0.35;
        geometry_msgs::Point rollStart, rollEnd;
        rollStart.x = station->pose.position.x;
        rollStart.y = station->pose.position.y;
        rollStart.z = station->pose.position.z + 0.05;
        rollEnd.x = rollStart.x + r02 * rollLength;
        rollEnd.y = rollStart.y + r12 * rollLength;
        rollEnd.z = rollStart.z + r22 * rollLength;
        rollArrow.points.push_back(rollStart);
        rollArrow.points.push_back(rollEnd);
        markerArray.markers.push_back(rollArrow);

        // ========== 黄色球体 ==========
        visualization_msgs::Marker sphere;
        sphere.header.frame_id = "map";
        sphere.header.stamp = ros::Time::now();
        sphere.ns = "station_spheres";
        sphere.action = visualization_msgs::Marker::ADD;
        sphere.type = visualization_msgs::Marker::SPHERE;
        sphere.id = baseId + 4;
        sphere.scale.x = 0.08;
        sphere.scale.y = 0.08;
        sphere.scale.z = 0.06;
        sphere.color.r = 1.0;
        sphere.color.g = 0.9;
        sphere.color.b = 0.2;
        sphere.color.a = 1.0;
        sphere.pose.position.x = station->pose.position.x;
        sphere.pose.position.y = station->pose.position.y;
        sphere.pose.position.z = station->pose.position.z + 0.06;
        sphere.pose.orientation.w = 1.0;
        markerArray.markers.push_back(sphere);

        ++stationCount;
    }

    markerPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}

void RvizMarkerPublisher::publishPathMarkers(const std::vector<Station*>& stations, int currentFloor) {
    if (!mapManager_) return;

    const MapData* data = mapManager_->getData();
    if (!data) return;

    visualization_msgs::MarkerArray markerArray;
    for (const Station* station : stations) {
        if (!station) continue;

        for (const auto& path : station->outgoingPaths) {
            const Station* toStation = data->getStation(path.toStationId);
            if (!toStation) continue;

            visualization_msgs::Marker pathArrow;
            pathArrow.header.frame_id = "map";
            pathArrow.header.stamp = ros::Time::now();
            pathArrow.ns = "MapMrkrArr";
            pathArrow.action = visualization_msgs::Marker::ADD;
            pathArrow.type = visualization_msgs::Marker::ARROW;
            // 使用固定ID：2000 + fromId*100 + toId（与 doUpdateStations 保持一致）
            pathArrow.id = 2000 + station->id * 100 + path.toStationId;

            geometry_msgs::Point start, end;
            start.x = station->pose.position.x;
            start.y = station->pose.position.y;
            start.z = station->pose.position.z + 0.05;
            end.x = toStation->pose.position.x;
            end.y = toStation->pose.position.y;
            end.z = toStation->pose.position.z + 0.05;
            pathArrow.points.push_back(start);
            pathArrow.points.push_back(end);

            pathArrow.scale.x = 0.05;
            pathArrow.scale.y = 0.05 * 5.5;
            pathArrow.scale.z = 0.05 * 5.5;

            bool isCrossFloor = (toStation->floor != currentFloor);

            if (isCrossFloor) {
                pathArrow.color.r = 0.0;
                pathArrow.color.g = 0.8;
                pathArrow.color.b = 0.8;
                pathArrow.color.a = 0.7;
            } else {
                switch (path.type) {
                    case EPathType::NORMAL:
                        pathArrow.color.r = 0.0; pathArrow.color.g = 1.0; pathArrow.color.b = 0.0; break;
                    case EPathType::NO_AVOID:
                        pathArrow.color.r = 1.0; pathArrow.color.g = 0.0; pathArrow.color.b = 0.0; break;
                    case EPathType::REVERSE:
                        pathArrow.color.r = 1.0; pathArrow.color.g = 0.5; pathArrow.color.b = 0.0; break;
                    case EPathType::RAMP:
                        pathArrow.color.r = 0.5; pathArrow.color.g = 0.0; pathArrow.color.b = 1.0; break;
                    default:
                        pathArrow.color.r = 0.5; pathArrow.color.g = 0.5; pathArrow.color.b = 0.5; break;
                }
                pathArrow.color.a = 1.0;
            }

            markerArray.markers.push_back(pathArrow);
        }
    }

    markerPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}

void RvizMarkerPublisher::clearAll() {
    if (!isValid()) return;

    visualization_msgs::MarkerArray markerArray;
    visualization_msgs::Marker deleteAll;
    deleteAll.action = visualization_msgs::Marker::DELETEALL;

    std::vector<std::string> namespaces = {
        "basic_shapes", "MapMrkrArr", "yaw_arrows", "pitch_arrows",
        "roll_arrows", "pitch_z_lines", "roll_z_lines",
        "station_spheres", "path_arrows", "preview_stations", "v2_curve_paths", "v2_curve_path_arrows"
    };

    for (const auto& ns : namespaces) {
        deleteAll.ns = ns;
        markerArray.markers.push_back(deleteAll);
    }


    markerPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}

void RvizMarkerPublisher::computeEulerAngles(double qx, double qy, double qz, double qw,
                                            double& yaw, double& pitch, double& roll) {
    // Roll (绕 X 轴)
    double sinr_cosp = 2.0 * (qw * qx + qy * qz);
    double cosr_cosp = 1.0 - 2.0 * (qx * qx + qy * qy);
    roll = std::atan2(sinr_cosp, cosr_cosp);

    // Pitch (绕 Y 轴)
    double sinp = 2.0 * (qw * qy - qz * qx);
    if (std::fabs(sinp) >= 1.0) {
        pitch = std::copysign(M_PI / 2, sinp);
    } else {
        pitch = std::asin(sinp);
    }

    // Yaw (绕 Z 轴)
    double siny_cosp = 2.0 * (qw * qz + qx * qy);
    double cosy_cosp = 1.0 - 2.0 * (qy * qy + qz * qz);
    yaw = std::atan2(siny_cosp, cosy_cosp);
}

void RvizMarkerPublisher::computeRotationMatrix(double qx, double qy, double qz, double qw,
                                               double& r00, double& r01, double& r02,
                                               double& r10, double& r11, double& r12,
                                               double& r20, double& r21, double& r22) {
    const PoseRenderAxes axes = poseRenderAxes(qx, qy, qz, qw);
    r00 = axes.r00; r01 = axes.r01; r02 = axes.r02;
    r10 = axes.r10; r11 = axes.r11; r12 = axes.r12;
    r20 = axes.r20; r21 = axes.r21; r22 = axes.r22;
}

void RvizMarkerPublisher::updateStations(const std::vector<int>& stationIds) {
    if (!mapManager_ || !isValid() || stationIds.empty()) return;

    // 将站点ID添加到待处理集合
    for (int id : stationIds) {
        pendingStationIds_.insert(id);
    }

    // 启动定时器（如果尚未启动）
    if (!flushTimer_->isActive()) {
        flushTimer_->start();
    }
}

void RvizMarkerPublisher::flushPendingUpdates() {
    if (pendingStationIds_.isEmpty()) {
        flushTimer_->stop();
        return;
    }

    // 取出所有待处理的站点ID
    QSet<int> idsToUpdate = pendingStationIds_;
    pendingStationIds_.clear();

    // 停止定时器
    flushTimer_->stop();

    // 执行更新
    doUpdateStations(idsToUpdate);
}

void RvizMarkerPublisher::doUpdateStations(const QSet<int>& stationIds) {
    if (!mapManager_ || !isValid() || stationIds.isEmpty()) return;

    const MapData* data = mapManager_->getData();
    if (!data) return;

    visualization_msgs::MarkerArray markerArray;
    int markerId = 0;

    for (int stationId : stationIds) {
        Station* station = mapManager_->getStation(stationId);
        if (!station || station->floor != currentFloor_) continue;

        // 获取四元数
        double qx = station->pose.orientation.x;
        double qy = station->pose.orientation.y;
        double qz = station->pose.orientation.z;
        double qw = station->pose.orientation.w;

        // 标准化四元数
        double q_norm = std::sqrt(qx*qx + qy*qy + qz*qz + qw*qw);
        if (qw < 0) {
            qx = -qx; qy = -qy; qz = -qz; qw = -qw;
        }
        if (q_norm > 0.001) {
            qx /= q_norm; qy /= q_norm; qz /= q_norm; qw /= q_norm;
        }

        // 计算欧拉角
        double yaw, pitch, roll;
        computeEulerAngles(qx, qy, qz, qw, yaw, pitch, roll);

        // 计算旋转矩阵
        double r00, r01, r02, r10, r11, r12, r20, r21, r22;
        computeRotationMatrix(qx, qy, qz, qw, r00, r01, r02, r10, r11, r12, r20, r21, r22);

        // ========== 文字标签 (ID: stationId * 10) ==========
        visualization_msgs::Marker textMarker;
        textMarker.header.frame_id = "map";
        textMarker.header.stamp = ros::Time::now();
        textMarker.ns = "basic_shapes";
        textMarker.action = visualization_msgs::Marker::MODIFY;
        textMarker.id = stationId * 10;
        textMarker.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
        textMarker.pose.orientation.w = 1.0;
        textMarker.scale.x = 0.5;
        textMarker.scale.y = 0.5;
        textMarker.scale.z = 0.5;
        textMarker.color.r = 1.0;
        textMarker.color.g = 1.0;
        textMarker.color.b = 1.0;
        textMarker.color.a = 1.0;

        geometry_msgs::Point textPos;
        textPos.x = std::cos(yaw - M_PI / 2) * 0.25 + station->pose.position.x;
        textPos.y = std::sin(yaw - M_PI / 2) * 0.25 + station->pose.position.y;
        textPos.z = station->pose.position.z + 0.3;
        textMarker.pose.position = textPos;

        std::string stationLabel;
        if (station->carport && !station->carport->name.empty()) {
            // 库位站点显示格式: "站点ID(库位名称)"
            stationLabel = std::to_string(station->id) + "(" + station->carport->name + ")";
        } else if (!station->name.empty()) {
            stationLabel = station->name;
        } else {
            stationLabel = std::to_string(station->id);
        }
        textMarker.text = stationLabel;
        markerArray.markers.push_back(textMarker);

        // ========== Yaw箭头 (ID: stationId * 10 + 1) ==========
        visualization_msgs::Marker yawArrow;
        yawArrow.header.frame_id = "map";
        yawArrow.header.stamp = ros::Time::now();
        yawArrow.ns = "yaw_arrows";
        yawArrow.action = visualization_msgs::Marker::MODIFY;
        yawArrow.type = visualization_msgs::Marker::ARROW;
        yawArrow.id = stationId * 10 + 1;
        yawArrow.scale.x = 0.05;
        yawArrow.scale.y = 0.275;
        yawArrow.scale.z = 0.275;
        yawArrow.color.r = 1.0;
        yawArrow.color.g = 0.85;
        yawArrow.color.b = 0.0;
        yawArrow.color.a = 1.0;

        geometry_msgs::Point yawStart, yawEnd;
        yawStart.x = station->pose.position.x;
        yawStart.y = station->pose.position.y;
        yawStart.z = station->pose.position.z + 0.05;
        yawEnd.x = station->pose.position.x + r00 * 0.5;
        yawEnd.y = station->pose.position.y - r10 * 0.5;
        yawEnd.z = station->pose.position.z + 0.05;
        yawArrow.points.push_back(yawStart);
        yawArrow.points.push_back(yawEnd);
        markerArray.markers.push_back(yawArrow);

        // ========== Pitch箭头 (ID: stationId * 10 + 2) ==========
        visualization_msgs::Marker pitchArrow;
        pitchArrow.header.frame_id = "map";
        pitchArrow.header.stamp = ros::Time::now();
        pitchArrow.ns = "pitch_arrows";
        pitchArrow.action = visualization_msgs::Marker::MODIFY;
        pitchArrow.type = visualization_msgs::Marker::ARROW;
        pitchArrow.id = stationId * 10 + 2;
        pitchArrow.scale.x = 0.05;
        pitchArrow.scale.y = 0.275;
        pitchArrow.scale.z = 0.275;
        pitchArrow.color.r = 0.0;
        pitchArrow.color.g = 0.5;
        pitchArrow.color.b = 1.0;
        pitchArrow.color.a = 1.0;

        double pitchLength = 0.4;
        geometry_msgs::Point pitchStart, pitchEnd;
        pitchStart.x = station->pose.position.x;
        pitchStart.y = station->pose.position.y;
        pitchStart.z = station->pose.position.z + 0.05;
        pitchEnd.x = pitchStart.x - r01 * pitchLength;
        pitchEnd.y = pitchStart.y + r11 * pitchLength;
        pitchEnd.z = station->pose.position.z + 0.05;
        pitchArrow.points.push_back(pitchStart);
        pitchArrow.points.push_back(pitchEnd);
        markerArray.markers.push_back(pitchArrow);

        // ========== Roll箭头 (ID: stationId * 10 + 3) ==========
        visualization_msgs::Marker rollArrow;
        rollArrow.header.frame_id = "map";
        rollArrow.header.stamp = ros::Time::now();
        rollArrow.ns = "roll_arrows";
        rollArrow.action = visualization_msgs::Marker::MODIFY;
        rollArrow.type = visualization_msgs::Marker::ARROW;
        rollArrow.id = stationId * 10 + 3;
        rollArrow.scale.x = 0.05;
        rollArrow.scale.y = 0.275;
        rollArrow.scale.z = 0.275;
        rollArrow.color.r = 0.0;
        rollArrow.color.g = 1.0;
        rollArrow.color.b = 0.0;
        rollArrow.color.a = 1.0;

        double rollLength = 0.35;
        geometry_msgs::Point rollStart, rollEnd;
        rollStart.x = station->pose.position.x;
        rollStart.y = station->pose.position.y;
        rollStart.z = station->pose.position.z + 0.05;
        rollEnd.x = rollStart.x + r02 * rollLength;
        rollEnd.y = rollStart.y + r12 * rollLength;
        rollEnd.z = rollStart.z + r22 * rollLength;
        rollArrow.points.push_back(rollStart);
        rollArrow.points.push_back(rollEnd);
        markerArray.markers.push_back(rollArrow);

        // ========== 黄色球体 (ID: stationId * 10 + 4) ==========
        visualization_msgs::Marker sphere;
        sphere.header.frame_id = "map";
        sphere.header.stamp = ros::Time::now();
        sphere.ns = "station_spheres";
        sphere.action = visualization_msgs::Marker::MODIFY;
        sphere.type = visualization_msgs::Marker::SPHERE;
        sphere.id = stationId * 10 + 4;
        sphere.scale.x = 0.08;
        sphere.scale.y = 0.08;
        sphere.scale.z = 0.06;
        sphere.color.r = 1.0;
        sphere.color.g = 0.9;
        sphere.color.b = 0.2;
        sphere.color.a = 1.0;
        sphere.pose.position.x = station->pose.position.x;
        sphere.pose.position.y = station->pose.position.y;
        sphere.pose.position.z = station->pose.position.z + 0.06;
        sphere.pose.orientation.w = 1.0;
        markerArray.markers.push_back(sphere);
    }

    // 更新路径（连接到被移动站点的路径）
    for (int stationId : stationIds) {
        Station* station = mapManager_->getStation(stationId);
        if (!station || station->floor != currentFloor_) continue;

        for (const auto& path : station->outgoingPaths) {
            const Station* toStation = data->getStation(path.toStationId);
            if (!toStation || toStation->floor != currentFloor_) continue;

            visualization_msgs::Marker pathArrow;
            pathArrow.header.frame_id = "map";
            pathArrow.header.stamp = ros::Time::now();
            pathArrow.ns = "MapMrkrArr";
            pathArrow.action = visualization_msgs::Marker::MODIFY;
            pathArrow.type = visualization_msgs::Marker::ARROW;
            pathArrow.id = 2000 + stationId * 100 + path.toStationId;

            geometry_msgs::Point start, end;
            start.x = station->pose.position.x;
            start.y = station->pose.position.y;
            start.z = station->pose.position.z + 0.05;
            end.x = toStation->pose.position.x;
            end.y = toStation->pose.position.y;
            end.z = toStation->pose.position.z + 0.05;
            pathArrow.points.push_back(start);
            pathArrow.points.push_back(end);

            pathArrow.scale.x = 0.05;
            pathArrow.scale.y = 0.05 * 5.5;
            pathArrow.scale.z = 0.05 * 5.5;

            switch (path.type) {
                case EPathType::NORMAL:
                    pathArrow.color.r = 0.0; pathArrow.color.g = 1.0; pathArrow.color.b = 0.0; break;
                case EPathType::NO_AVOID:
                    pathArrow.color.r = 1.0; pathArrow.color.g = 0.0; pathArrow.color.b = 0.0; break;
                case EPathType::REVERSE:
                    pathArrow.color.r = 1.0; pathArrow.color.g = 0.5; pathArrow.color.b = 0.0; break;
                case EPathType::RAMP:
                    pathArrow.color.r = 0.5; pathArrow.color.g = 0.0; pathArrow.color.b = 1.0; break;
                default:
                    pathArrow.color.r = 0.5; pathArrow.color.g = 0.5; pathArrow.color.b = 0.5; break;
            }
            pathArrow.color.a = 1.0;

            markerArray.markers.push_back(pathArrow);
        }

        // 反向路径（指向该站点的路径）
        for (const auto& s : data->stations) {
            for (const auto& path : s.outgoingPaths) {
                if (path.toStationId == stationId && s.floor == currentFloor_) {
                    Station* fromStation = mapManager_->getStation(s.id);
                    if (!fromStation) continue;

                    visualization_msgs::Marker pathArrow;
                    pathArrow.header.frame_id = "map";
                    pathArrow.header.stamp = ros::Time::now();
                    pathArrow.ns = "MapMrkrArr";
                    pathArrow.action = visualization_msgs::Marker::MODIFY;
                    pathArrow.type = visualization_msgs::Marker::ARROW;
                    pathArrow.id = 2000 + s.id * 100 + stationId;

                    geometry_msgs::Point start, end;
                    start.x = fromStation->pose.position.x;
                    start.y = fromStation->pose.position.y;
                    start.z = fromStation->pose.position.z + 0.05;
                    end.x = station->pose.position.x;
                    end.y = station->pose.position.y;
                    end.z = station->pose.position.z + 0.05;
                    pathArrow.points.push_back(start);
                    pathArrow.points.push_back(end);

                    pathArrow.scale.x = 0.05;
                    pathArrow.scale.y = 0.05 * 5.5;
                    pathArrow.scale.z = 0.05 * 5.5;

                    switch (path.type) {
                        case EPathType::NORMAL:
                            pathArrow.color.r = 0.0; pathArrow.color.g = 1.0; pathArrow.color.b = 0.0; break;
                        case EPathType::NO_AVOID:
                            pathArrow.color.r = 1.0; pathArrow.color.g = 0.0; pathArrow.color.b = 0.0; break;
                        case EPathType::REVERSE:
                            pathArrow.color.r = 1.0; pathArrow.color.g = 0.5; pathArrow.color.b = 0.0; break;
                        case EPathType::RAMP:
                            pathArrow.color.r = 0.5; pathArrow.color.g = 0.0; pathArrow.color.b = 1.0; break;
                        default:
                            pathArrow.color.r = 0.5; pathArrow.color.g = 0.5; pathArrow.color.b = 0.5; break;
                    }
                    pathArrow.color.a = 1.0;

                    markerArray.markers.push_back(pathArrow);
                }
            }
        }
    }

    markerPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}

void RvizMarkerPublisher::deletePaths(const std::vector<std::pair<int, int>>& paths) {
    if (!isValid() || paths.empty()) return;

    visualization_msgs::MarkerArray markerArray;

    for (const auto& p : paths) {
        int fromId = p.first;
        int toId = p.second;

        // 删除正向路径标记 (ID: 2000 + fromId * 100 + toId)
        visualization_msgs::Marker deleteMarker;
        deleteMarker.header.frame_id = "map";
        deleteMarker.header.stamp = ros::Time::now();
        deleteMarker.ns = "MapMrkrArr";
        deleteMarker.action = visualization_msgs::Marker::DELETE;
        deleteMarker.id = 2000 + fromId * 100 + toId;
        markerArray.markers.push_back(deleteMarker);

        // 删除反向路径标记 (ID: 2000 + toId * 100 + fromId)
        visualization_msgs::Marker deleteReverseMarker;
        deleteReverseMarker.header.frame_id = "map";
        deleteReverseMarker.header.stamp = ros::Time::now();
        deleteReverseMarker.ns = "MapMrkrArr";
        deleteReverseMarker.action = visualization_msgs::Marker::DELETE;
        deleteReverseMarker.id = 2000 + toId * 100 + fromId;
        markerArray.markers.push_back(deleteReverseMarker);
    }

    markerPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}

void RvizMarkerPublisher::addPaths(const std::vector<std::pair<int, int>>& paths) {
    if (!isValid() || !mapManager_ || paths.empty()) return;

    MapData* data = mapManager_->getData();
    if (!data) return;

    visualization_msgs::MarkerArray markerArray;

    for (const auto& p : paths) {
        int fromId = p.first;
        int toId = p.second;

        Station* fromStation = data->getStation(fromId);
        Station* toStation = data->getStation(toId);

        if (!fromStation || !toStation) continue;

        if (fromStation->floor != currentFloor_ || toStation->floor != currentFloor_) continue;

        auto it = std::find_if(fromStation->outgoingPaths.begin(), fromStation->outgoingPaths.end(),
                               [toId](const OutgoingPath& path) { return path.toStationId == toId; });

        if (it == fromStation->outgoingPaths.end()) continue;

        const OutgoingPath& path = *it;

        double fromX = fromStation->pose.position.x;
        double fromY = fromStation->pose.position.y;
        double fromZ = fromStation->pose.position.z;
        double toX = toStation->pose.position.x;
        double toY = toStation->pose.position.y;
        double toZ = toStation->pose.position.z;

        visualization_msgs::Marker pathArrow;
        pathArrow.header.frame_id = "map";
        pathArrow.header.stamp = ros::Time::now();
        pathArrow.ns = "MapMrkrArr";
        pathArrow.id = 2000 + fromId * 100 + toId;
        pathArrow.type = visualization_msgs::Marker::ARROW;
        pathArrow.action = visualization_msgs::Marker::ADD;

        pathArrow.points.resize(2);
        pathArrow.points[0].x = fromX;
        pathArrow.points[0].y = fromY;
        pathArrow.points[0].z = fromZ;
        pathArrow.points[1].x = toX;
        pathArrow.points[1].y = toY;
        pathArrow.points[1].z = toZ;

        pathArrow.scale.x = 0.05;
        pathArrow.scale.y = 0.15;
        pathArrow.scale.z = 0.05 * 5.5;

        switch (path.type) {
            case EPathType::NORMAL:
                pathArrow.color.r = 0.0; pathArrow.color.g = 1.0; pathArrow.color.b = 0.0; break;
            case EPathType::NO_AVOID:
                pathArrow.color.r = 1.0; pathArrow.color.g = 0.0; pathArrow.color.b = 0.0; break;
            case EPathType::REVERSE:
                pathArrow.color.r = 1.0; pathArrow.color.g = 0.5; pathArrow.color.b = 0.0; break;
            case EPathType::RAMP:
                pathArrow.color.r = 0.5; pathArrow.color.g = 0.0; pathArrow.color.b = 1.0; break;
            default:
                pathArrow.color.r = 0.5; pathArrow.color.g = 0.5; pathArrow.color.b = 0.5; break;
        }
        pathArrow.color.a = 1.0;

        markerArray.markers.push_back(pathArrow);
    }

    markerPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}

void RvizMarkerPublisher::publishCurvePathPreview(const QPointF& startPos, const QPointF& endPos,
                                              const QPointF& cp1, const QPointF& cp2,
                                              const std::vector<QPointF>& curvePoints,
                                              const std::vector<QVector3D>& stationPositions) {
    if (!isValid()) return;

    visualization_msgs::MarkerArray markerArray;
    ros::Time now = ros::Time::now();

    // 【关键修复】先清除所有曲线预览命名空间，防止旧预览残留
    // 由于使用独立的 topic，不会影响真实站点
    std::vector<std::string> previewNamespaces = {
        "curve_preview",
        "curve_preview_labels",
        "curve_preview_control_lines",
        "curve_preview_virtual_stations"
    };
    for (const auto& ns : previewNamespaces) {
        visualization_msgs::Marker deleteAll;
        deleteAll.header.frame_id = "map";
        deleteAll.header.stamp = now;
        deleteAll.ns = ns;
        deleteAll.action = visualization_msgs::Marker::DELETEALL;
        markerArray.markers.push_back(deleteAll);
    }

    // ===== 1. 发布曲线线段 =====
    if (!curvePoints.empty()) {
        visualization_msgs::Marker curveMarker;
        curveMarker.header.frame_id = "map";
        curveMarker.header.stamp = now;
        curveMarker.ns = "curve_preview";
        curveMarker.action = visualization_msgs::Marker::ADD;
        curveMarker.id = 0;
        curveMarker.type = visualization_msgs::Marker::LINE_STRIP;
        curveMarker.pose.orientation.w = 1.0;
        curveMarker.scale.x = 0.035;  // 线宽
        curveMarker.color.r = 0.3;
        curveMarker.color.g = 0.6;
        curveMarker.color.b = 1.0;  // 蓝色
        curveMarker.color.a = 0.9;

        for (const auto& pt : curvePoints) {
            geometry_msgs::Point p;
            p.x = pt.x();
            p.y = pt.y();
            p.z = 0.05;
            curveMarker.points.push_back(p);
        }
        markerArray.markers.push_back(curveMarker);
    }

    // ===== 2. 发布起点标记（橙色圆点） =====
    visualization_msgs::Marker startMarker;
    startMarker.header.frame_id = "map";
    startMarker.header.stamp = now;
    startMarker.ns = "curve_preview";
    startMarker.action = visualization_msgs::Marker::ADD;
    startMarker.id = 1;
    startMarker.type = visualization_msgs::Marker::SPHERE;
    startMarker.pose.position.x = startPos.x();
    startMarker.pose.position.y = startPos.y();
    startMarker.pose.position.z = 0.1;
    startMarker.pose.orientation.w = 1.0;
    startMarker.scale.x = 0.4;
    startMarker.scale.y = 0.4;
    startMarker.scale.z = 0.4;
    startMarker.color.r = 1.0;
    startMarker.color.g = 0.6;
    startMarker.color.b = 0.0;  // 橙色
    startMarker.color.a = 1.0;
    markerArray.markers.push_back(startMarker);

    // 起点标签
    visualization_msgs::Marker startLabel;
    startLabel.header.frame_id = "map";
    startLabel.header.stamp = now;
    startLabel.ns = "curve_preview_labels";
    startLabel.action = visualization_msgs::Marker::ADD;
    startLabel.id = 1;
    startLabel.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
    startLabel.pose.position.x = startPos.x();
    startLabel.pose.position.y = startPos.y();
    startLabel.pose.position.z = 0.4;
    startLabel.pose.orientation.w = 1.0;
    startLabel.scale.z = 0.25;
    startLabel.color.r = 1.0;
    startLabel.color.g = 0.6;
    startLabel.color.b = 0.0;
    startLabel.color.a = 1.0;
    startLabel.text = "起点";
    markerArray.markers.push_back(startLabel);

    // ===== 3. 发布终点标记（青色圆点） =====
    visualization_msgs::Marker endMarker;
    endMarker.header.frame_id = "map";
    endMarker.header.stamp = now;
    endMarker.ns = "curve_preview";
    endMarker.action = visualization_msgs::Marker::ADD;
    endMarker.id = 2;
    endMarker.type = visualization_msgs::Marker::SPHERE;
    endMarker.pose.position.x = endPos.x();
    endMarker.pose.position.y = endPos.y();
    endMarker.pose.position.z = 0.1;
    endMarker.pose.orientation.w = 1.0;
    endMarker.scale.x = 0.4;
    endMarker.scale.y = 0.4;
    endMarker.scale.z = 0.4;
    endMarker.color.r = 0.0;
    endMarker.color.g = 0.8;
    endMarker.color.b = 1.0;  // 青色
    endMarker.color.a = 1.0;
    markerArray.markers.push_back(endMarker);

    // 终点标签
    visualization_msgs::Marker endLabel;
    endLabel.header.frame_id = "map";
    endLabel.header.stamp = now;
    endLabel.ns = "curve_preview_labels";
    endLabel.action = visualization_msgs::Marker::ADD;
    endLabel.id = 2;
    endLabel.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
    endLabel.pose.position.x = endPos.x();
    endLabel.pose.position.y = endPos.y();
    endLabel.pose.position.z = 0.4;
    endLabel.pose.orientation.w = 1.0;
    endLabel.scale.z = 0.25;
    endLabel.color.r = 0.0;
    endLabel.color.g = 0.8;
    endLabel.color.b = 1.0;
    endLabel.color.a = 1.0;
    endLabel.text = "终点";
    markerArray.markers.push_back(endLabel);

    // ===== 4. 发布控制点1（橙色大圆点） =====
    visualization_msgs::Marker cp1Marker;
    cp1Marker.header.frame_id = "map";
    cp1Marker.header.stamp = now;
    cp1Marker.ns = "curve_preview";
    cp1Marker.action = visualization_msgs::Marker::ADD;
    cp1Marker.id = 3;
    cp1Marker.type = visualization_msgs::Marker::SPHERE;
    cp1Marker.pose.position.x = cp1.x();
    cp1Marker.pose.position.y = cp1.y();
    cp1Marker.pose.position.z = 0.15;
    cp1Marker.pose.orientation.w = 1.0;
    cp1Marker.scale.x = 0.35;
    cp1Marker.scale.y = 0.35;
    cp1Marker.scale.z = 0.35;
    cp1Marker.color.r = 1.0;
    cp1Marker.color.g = 0.4;
    cp1Marker.color.b = 0.0;  // 橙色
    cp1Marker.color.a = 1.0;
    markerArray.markers.push_back(cp1Marker);

    // CP1标签
    visualization_msgs::Marker cp1Label;
    cp1Label.header.frame_id = "map";
    cp1Label.header.stamp = now;
    cp1Label.ns = "curve_preview_labels";
    cp1Label.action = visualization_msgs::Marker::ADD;
    cp1Label.id = 3;
    cp1Label.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
    cp1Label.pose.position.x = cp1.x();
    cp1Label.pose.position.y = cp1.y();
    cp1Label.pose.position.z = 0.45;
    cp1Label.pose.orientation.w = 1.0;
    cp1Label.scale.z = 0.22;
    cp1Label.color.r = 1.0;
    cp1Label.color.g = 0.4;
    cp1Label.color.b = 0.0;
    cp1Label.color.a = 1.0;
    cp1Label.text = "CP1 (Ctrl+拖拽)";
    markerArray.markers.push_back(cp1Label);

    // ===== 5. 发布控制点2（绿色大圆点） =====
    visualization_msgs::Marker cp2Marker;
    cp2Marker.header.frame_id = "map";
    cp2Marker.header.stamp = now;
    cp2Marker.ns = "curve_preview";
    cp2Marker.action = visualization_msgs::Marker::ADD;
    cp2Marker.id = 4;
    cp2Marker.type = visualization_msgs::Marker::SPHERE;
    cp2Marker.pose.position.x = cp2.x();
    cp2Marker.pose.position.y = cp2.y();
    cp2Marker.pose.position.z = 0.15;
    cp2Marker.pose.orientation.w = 1.0;
    cp2Marker.scale.x = 0.35;
    cp2Marker.scale.y = 0.35;
    cp2Marker.scale.z = 0.35;
    cp2Marker.color.r = 0.0;
    cp2Marker.color.g = 1.0;
    cp2Marker.color.b = 0.3;  // 绿色
    cp2Marker.color.a = 1.0;
    markerArray.markers.push_back(cp2Marker);

    // CP2标签
    visualization_msgs::Marker cp2Label;
    cp2Label.header.frame_id = "map";
    cp2Label.header.stamp = now;
    cp2Label.ns = "curve_preview_labels";
    cp2Label.action = visualization_msgs::Marker::ADD;
    cp2Label.id = 4;
    cp2Label.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
    cp2Label.pose.position.x = cp2.x();
    cp2Label.pose.position.y = cp2.y();
    cp2Label.pose.position.z = 0.45;
    cp2Label.pose.orientation.w = 1.0;
    cp2Label.scale.z = 0.22;
    cp2Label.color.r = 0.0;
    cp2Label.color.g = 1.0;
    cp2Label.color.b = 0.3;
    cp2Label.color.a = 1.0;
    cp2Label.text = "CP2 (Ctrl+拖拽)";
    markerArray.markers.push_back(cp2Label);

    // ===== 6. 发布控制线（虚线连接） =====
    visualization_msgs::Marker controlLine;
    controlLine.header.frame_id = "map";
    controlLine.header.stamp = now;
    controlLine.ns = "curve_preview_control_lines";
    controlLine.action = visualization_msgs::Marker::ADD;
    controlLine.id = 0;
    controlLine.type = visualization_msgs::Marker::LINE_LIST;
    controlLine.pose.orientation.w = 1.0;
    controlLine.scale.x = 0.03;  // 线宽
    controlLine.color.r = 0.5;
    controlLine.color.g = 0.5;
    controlLine.color.b = 0.5;  // 灰色
    controlLine.color.a = 0.6;  // 半透明

    // 起点 -> CP1
    geometry_msgs::Point p1, p2;
    p1.x = startPos.x(); p1.y = startPos.y(); p1.z = 0.05;
    p2.x = cp1.x(); p2.y = cp1.y(); p2.z = 0.05;
    controlLine.points.push_back(p1);
    controlLine.points.push_back(p2);

    // CP1 -> CP2
    p1.x = cp1.x(); p1.y = cp1.y(); p1.z = 0.05;
    p2.x = cp2.x(); p2.y = cp2.y(); p2.z = 0.05;
    controlLine.points.push_back(p1);
    controlLine.points.push_back(p2);

    // CP2 -> 终点
    p1.x = cp2.x(); p1.y = cp2.y(); p1.z = 0.05;
    p2.x = endPos.x(); p2.y = endPos.y(); p2.z = 0.05;
    controlLine.points.push_back(p1);
    controlLine.points.push_back(p2);

    markerArray.markers.push_back(controlLine);

    // ===== 7. 发布虚拟站点标记（绿色小圆点） =====
    // Z 轴进行线性插值，使用 stationPositions 中的 z 值
    int stationId = 100;  // 起始ID
    for (const auto& stationPos : stationPositions) {
        visualization_msgs::Marker stationMarker;
        stationMarker.header.frame_id = "map";
        stationMarker.header.stamp = now;
        stationMarker.ns = "curve_preview_virtual_stations";
        stationMarker.action = visualization_msgs::Marker::ADD;
        stationMarker.id = stationId++;
        stationMarker.type = visualization_msgs::Marker::SPHERE;
        stationMarker.pose.position.x = stationPos.x();
        stationMarker.pose.position.y = stationPos.y();
        stationMarker.pose.position.z = stationPos.z();  // 使用插值后的 Z 值
        stationMarker.pose.orientation.w = 1.0;
        stationMarker.scale.x = 0.2;
        stationMarker.scale.y = 0.2;
        stationMarker.scale.z = 0.2;
        stationMarker.color.r = 0.2;
        stationMarker.color.g = 1.0;
        stationMarker.color.b = 0.2;  // 绿色
        stationMarker.color.a = 0.8;
        markerArray.markers.push_back(stationMarker);
    }

    // 使用独立的曲线预览发布者，不会影响真实站点
    curvePreviewPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}

void RvizMarkerPublisher::clearCurvePathPreview() {
    if (!isValid()) return;

    visualization_msgs::MarkerArray markerArray;
    ros::Time now = ros::Time::now();

    // 删除曲线预览相关命名空间
    std::vector<std::string> namespaces = {
        "curve_preview",
        "curve_preview_labels",
        "curve_preview_control_lines",
        "curve_preview_virtual_stations"
    };

    for (const auto& ns : namespaces) {
        visualization_msgs::Marker deleteAll;
        deleteAll.header.frame_id = "map";
        deleteAll.header.stamp = now;
        deleteAll.ns = ns;
        deleteAll.action = visualization_msgs::Marker::DELETEALL;
        markerArray.markers.push_back(deleteAll);
    }

    // 使用独立的曲线预览发布者，不会影响真实站点
    curvePreviewPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}

void RvizMarkerPublisher::publishMultiSelectPreview(const std::vector<int>& stationIds) {
    if (!isValid() || !mapManager_) {
        ROS_WARN("RvizMarkerPublisher::publishMultiSelectPreview: not valid or no mapManager");
        return;
    }

    visualization_msgs::MarkerArray markerArray;
    ros::Time now = ros::Time::now();
    int markerId = 0;

    // 获取站点数据
    const MapData* data = mapManager_->getData();
    if (!data) {
        ROS_WARN("RvizMarkerPublisher::publishMultiSelectPreview: no map data");
        return;
    }

    ROS_INFO("RvizMarkerPublisher::publishMultiSelectPreview: currentFloor_=%d, processing %zu stations", currentFloor_, stationIds.size());

    // 遍历所有需要突出显示的站点
    for (int stationId : stationIds) {
        for (const auto& station : data->stations) {
            if (station.id == stationId && station.floor == currentFloor_) {
                ROS_INFO("RvizMarkerPublisher::publishMultiSelectPreview: highlighting station %d at (%.2f, %.2f, %.2f)",
                         station.id, station.pose.position.x, station.pose.position.y, station.pose.position.z);
                // 创建大号高亮球体（使用橙色/黄色突出显示）
                visualization_msgs::Marker marker;
                marker.header.frame_id = "map";
                marker.header.stamp = now;
                marker.ns = "multi_select_preview";
                marker.id = markerId++;
                marker.type = visualization_msgs::Marker::SPHERE;
                marker.action = visualization_msgs::Marker::ADD;

                // 位置
                geometry_msgs::Point point;
                point.x = station.pose.position.x;
                point.y = station.pose.position.y;
                point.z = station.pose.position.z;
                marker.pose.position = point;
                marker.pose.orientation.w = 1.0;

                // 使用红色高亮（更容易看到）
                marker.color.r = 1.0;
                marker.color.g = 0.0;
                marker.color.b = 0.0;
                marker.color.a = 0.9;

                // 大尺寸（正常站点的2倍）
                marker.scale.x = 0.6;
                marker.scale.y = 0.6;
                marker.scale.z = 0.6;

                marker.lifetime = ros::Duration(0);  // 永久显示
                markerArray.markers.push_back(marker);

                // 添加文字标签
                visualization_msgs::Marker textMarker;
                textMarker.header.frame_id = "map";
                textMarker.header.stamp = now;
                textMarker.ns = "multi_select_preview_labels";
                textMarker.id = markerId++;
                textMarker.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
                textMarker.action = visualization_msgs::Marker::ADD;
                textMarker.pose.position = point;
                textMarker.pose.position.z += 0.8;
                textMarker.pose.orientation.w = 1.0;
                textMarker.color.r = 1.0;
                textMarker.color.g = 0.0;
                textMarker.color.b = 0.0;
                textMarker.color.a = 1.0;
                textMarker.text = QString("选中 #%1").arg(stationId).toStdString();
                textMarker.scale.z = 0.3;
                textMarker.lifetime = ros::Duration(0);
                markerArray.markers.push_back(textMarker);

                break;
            }
        }
    }

    ROS_INFO("RvizMarkerPublisher::publishMultiSelectPreview: publishing %zu markers to topic", markerArray.markers.size());
    multiSelectPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}

void RvizMarkerPublisher::clearMultiSelectPreview() {
    if (!isValid()) return;

    visualization_msgs::MarkerArray markerArray;
    ros::Time now = ros::Time::now();

    // 删除多选预览相关命名空间
    std::vector<std::string> namespaces = {
        "multi_select_preview",
        "multi_select_preview_labels"
    };

    for (const auto& ns : namespaces) {
        visualization_msgs::Marker deleteAll;
        deleteAll.header.frame_id = "map";
        deleteAll.header.stamp = now;
        deleteAll.ns = ns;
        deleteAll.action = visualization_msgs::Marker::DELETEALL;
        markerArray.markers.push_back(deleteAll);
    }

    multiSelectPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}

void RvizMarkerPublisher::publishGroupRotateOrigin(
    const std::vector<GroupRotateOriginMarker>& markers,
    const std::vector<GroupRotateOriginPath>& paths) {
    if (!isValid()) return;
    if (markers.empty()) {
        clearGroupRotateOrigin();
        return;
    }

    visualization_msgs::MarkerArray markerArray;
    const ros::Time now = ros::Time::now();
    int markerId = 0;

    // 蓝色半透明（用于"原位置"参考）
    std_msgs::ColorRGBA originColor;
    originColor.r = 0.2f;
    originColor.g = 0.5f;
    originColor.b = 1.0f;
    originColor.a = 0.45f;

    for (const GroupRotateOriginMarker& marker : markers) {
        // 蓝色半透明球体（原位置）
        visualization_msgs::Marker sphere;
        sphere.header.frame_id = "map";
        sphere.header.stamp = now;
        sphere.ns = "group_rotate_origin";
        sphere.id = markerId++;
        sphere.type = visualization_msgs::Marker::SPHERE;
        sphere.action = visualization_msgs::Marker::ADD;
        sphere.pose.position.x = marker.x;
        sphere.pose.position.y = marker.y;
        sphere.pose.position.z = marker.z + 0.06;
        sphere.pose.orientation.w = 1.0;
        sphere.scale.x = sphere.scale.y = sphere.scale.z = 0.32;
        sphere.color = originColor;
        markerArray.markers.push_back(sphere);

        // 蓝色朝向箭头（原朝向）
        visualization_msgs::Marker arrow;
        arrow.header.frame_id = "map";
        arrow.header.stamp = now;
        arrow.ns = "group_rotate_origin";
        arrow.id = markerId++;
        arrow.type = visualization_msgs::Marker::ARROW;
        arrow.action = visualization_msgs::Marker::ADD;
        arrow.pose.position.x = marker.x;
        arrow.pose.position.y = marker.y;
        arrow.pose.position.z = marker.z + 0.1;
        arrow.pose.orientation.x = marker.qx;
        arrow.pose.orientation.y = marker.qy;
        arrow.pose.orientation.z = marker.qz;
        arrow.pose.orientation.w = marker.qw;
        arrow.scale.x = 0.6;
        arrow.scale.y = arrow.scale.z = 0.09;
        arrow.color = originColor;
        markerArray.markers.push_back(arrow);
    }

    // 原位置路线：蓝色半透明连线（LINE_LIST，每段一个独立 line marker）
    for (const GroupRotateOriginPath& path : paths) {
        visualization_msgs::Marker line;
        line.header.frame_id = "map";
        line.header.stamp = now;
        line.ns = "group_rotate_origin_path";
        line.id = markerId++;
        line.type = visualization_msgs::Marker::LINE_LIST;
        line.action = visualization_msgs::Marker::ADD;
        line.scale.x = 0.06;
        line.color = originColor;
        line.color.a = 0.5f;
        geometry_msgs::Point from;
        from.x = path.fromX;
        from.y = path.fromY;
        from.z = path.fromZ + 0.05;
        geometry_msgs::Point to;
        to.x = path.toX;
        to.y = path.toY;
        to.z = path.toZ + 0.05;
        line.points.push_back(from);
        line.points.push_back(to);
        markerArray.markers.push_back(line);
    }

    groupRotateOriginPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}

void RvizMarkerPublisher::clearGroupRotateOrigin() {
    if (!isValid()) return;

    visualization_msgs::MarkerArray markerArray;
    for (const char* ns : {"group_rotate_origin", "group_rotate_origin_path"}) {
        visualization_msgs::Marker deleteAll;
        deleteAll.header.frame_id = "map";
        deleteAll.header.stamp = ros::Time::now();
        deleteAll.ns = ns;
        deleteAll.action = visualization_msgs::Marker::DELETEALL;
        markerArray.markers.push_back(deleteAll);
    }

    groupRotateOriginPub_.publish(markerArray);
    if (rvizWidget_) rvizWidget_->forceRefresh();
}
} // namespace forklift_nav
