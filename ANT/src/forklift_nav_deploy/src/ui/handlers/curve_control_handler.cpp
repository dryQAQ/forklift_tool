/**
 * @file curve_control_handler.cpp
 * @brief 曲线控制点拖拽处理器实现
 */
#include "forklift_nav_deploy/ui/handlers/curve_control_handler.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"
#include "forklift_nav_deploy/ui/curve_path_panel.h"
#include "forklift_nav_deploy/utils/logger.h"

#include <visualization_msgs/MarkerArray.h>
#include <geometry_msgs/Point.h>
#include <ros/ros.h>
#include <cmath>

namespace forklift_nav {

CurveControlHandler::CurveControlHandler(QObject* parent)
    : QObject(parent),
      isActive_(false),
      currentState_(CurveControlState::INACTIVE),
      rvizWidget_(nullptr),
      curvePathPanel_(nullptr) {
}

CurveControlHandler::~CurveControlHandler() {
    clearControlPoints();
}

void CurveControlHandler::setRvizWidget(RvizEmbedWidget* widget) {
    rvizWidget_ = widget;
    if (!controlPointPub_) {
        controlPointPub_ = nh_.advertise<visualization_msgs::MarkerArray>("curve_control_point_markers", 10, true);
    }
}

void CurveControlHandler::setCurvePathPanel(CurvePathPanel* panel) {
    curvePathPanel_ = panel;
}

void CurveControlHandler::activate() {
    isActive_ = true;

    // 从 CurvePathPanel 获取当前控制点位置
    if (curvePathPanel_) {
        QPointF cp1 = curvePathPanel_->getControlPoint1();
        QPointF cp2 = curvePathPanel_->getControlPoint2();
        LOG_INFO("CurveControlHandler::activate: panel control points, cp1=(%.2f, %.2f), cp2=(%.2f, %.2f)",
                 cp1.x(), cp1.y(), cp2.x(), cp2.y());
        setControlPoints(cp1, cp2);
    } else {
        LOG_WARN("CurveControlHandler::activate: curvePathPanel_ is null!");
    }

    LOG_INFO("CurveControlHandler: Activated");
}

void CurveControlHandler::deactivate() {
    isActive_ = false;
    currentState_ = CurveControlState::INACTIVE;
    clearControlPoints();
    LOG_INFO("CurveControlHandler: Deactivated");
}

void CurveControlHandler::setControlPoints(const QPointF& cp1, const QPointF& cp2) {
    controlPoint1_ = cp1;
    controlPoint2_ = cp2;
    if (isActive_) {
        publishControlPointMarkers();
    }
}

void CurveControlHandler::clearControlPoints() {
    clearControlPointMarkers();
    controlPoint1_ = QPointF();
    controlPoint2_ = QPointF();
    currentState_ = CurveControlState::INACTIVE;
}

bool CurveControlHandler::startDrag(const QPointF& worldPos) {
    if (!isActive_) {
        LOG_WARN("CurveControlHandler::startDrag: not active");
        return false;
    }

    LOG_INFO("CurveControlHandler::startDrag: pos=(%.2f, %.2f), cp1=(%.2f, %.2f), cp2=(%.2f, %.2f)",
             worldPos.x(), worldPos.y(), controlPoint1_.x(), controlPoint1_.y(),
             controlPoint2_.x(), controlPoint2_.y());

    int hitResult = hitTestControlPoint(worldPos);
    LOG_INFO("CurveControlHandler::startDrag: hitResult=%d", hitResult);
    if (hitResult == 0) {
        return false;
    }

    if (hitResult == 1) {
        currentState_ = CurveControlState::DRAGGING_CP1;
    } else if (hitResult == 2) {
        currentState_ = CurveControlState::DRAGGING_CP2;
    }

    emit dragStarted();
    LOG_INFO("CurveControlHandler: Started dragging CP%d", hitResult);
    return true;
}

void CurveControlHandler::updateDrag(const QPointF& worldPos) {
    if (currentState_ == CurveControlState::INACTIVE) {
        return;
    }

    if (currentState_ == CurveControlState::DRAGGING_CP1) {
        controlPoint1_ = worldPos;
    } else if (currentState_ == CurveControlState::DRAGGING_CP2) {
        controlPoint2_ = worldPos;
    }

    // 更新标记
    publishControlPointMarkers();

    // 通知面板
    if (curvePathPanel_) {
        curvePathPanel_->updateControlPointDisplay(controlPoint1_, controlPoint2_);
    }

    // 发送控制点改变信号
    emit controlPointChanged(controlPoint1_, controlPoint2_);
}

void CurveControlHandler::endDrag() {
    if (currentState_ == CurveControlState::INACTIVE) {
        return;
    }

    LOG_INFO("CurveControlHandler: Ended dragging");
    currentState_ = CurveControlState::INACTIVE;
    emit dragEnded();
}

int CurveControlHandler::hitTestControlPoint(const QPointF& worldPos) {
    // 检测是否点击了控制点1
    double dist1 = std::sqrt((worldPos.x() - controlPoint1_.x()) * (worldPos.x() - controlPoint1_.x()) +
                         (worldPos.y() - controlPoint1_.y()) * (worldPos.y() - controlPoint1_.y()));
    if (dist1 <= CONTROL_POINT_HIT_RADIUS) {
        return 1;
    }

    // 检测是否点击了控制点2
    double dist2 = std::sqrt((worldPos.x() - controlPoint2_.x()) * (worldPos.x() - controlPoint2_.x()) +
                         (worldPos.y() - controlPoint2_.y()) * (worldPos.y() - controlPoint2_.y()));
    if (dist2 <= CONTROL_POINT_HIT_RADIUS) {
        return 2;
    }

    return 0;
}

void CurveControlHandler::publishControlPointMarkers() {
    visualization_msgs::MarkerArray markerArray;

    ros::Time now = ros::Time::now();

    // 控制点1标记（橙色）
    if (!controlPoint1_.isNull()) {
        visualization_msgs::Marker cp1Marker;
        cp1Marker.header.frame_id = "map";
        cp1Marker.header.stamp = now;
        cp1Marker.ns = "curve_control_points";
        cp1Marker.action = visualization_msgs::Marker::ADD;
        cp1Marker.id = 0;
        cp1Marker.type = visualization_msgs::Marker::SPHERE;
        cp1Marker.pose.position.x = controlPoint1_.x();
        cp1Marker.pose.position.y = controlPoint1_.y();
        cp1Marker.pose.position.z = 0.15;
        cp1Marker.pose.orientation.w = 1.0;
        cp1Marker.scale.x = 0.3;
        cp1Marker.scale.y = 0.3;
        cp1Marker.scale.z = 0.3;
        cp1Marker.color.r = 1.0;
        cp1Marker.color.g = 0.5;
        cp1Marker.color.b = 0.0;
        cp1Marker.color.a = 1.0;
        markerArray.markers.push_back(cp1Marker);

        // CP1标签
        visualization_msgs::Marker cp1Label;
        cp1Label.header.frame_id = "map";
        cp1Label.header.stamp = now;
        cp1Label.ns = "curve_control_point_labels";
        cp1Label.action = visualization_msgs::Marker::ADD;
        cp1Label.id = 0;
        cp1Label.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
        cp1Label.pose.position.x = controlPoint1_.x();
        cp1Label.pose.position.y = controlPoint1_.y();
        cp1Label.pose.position.z = 0.4;
        cp1Label.pose.orientation.w = 1.0;
        cp1Label.scale.z = 0.2;
        cp1Label.color.r = 1.0;
        cp1Label.color.g = 0.5;
        cp1Label.color.b = 0.0;
        cp1Label.color.a = 1.0;
        cp1Label.text = "CP1";
        markerArray.markers.push_back(cp1Label);
    }

    // 控制点2标记（绿色）
    if (!controlPoint2_.isNull()) {
        visualization_msgs::Marker cp2Marker;
        cp2Marker.header.frame_id = "map";
        cp2Marker.header.stamp = now;
        cp2Marker.ns = "curve_control_points";
        cp2Marker.action = visualization_msgs::Marker::ADD;
        cp2Marker.id = 1;
        cp2Marker.type = visualization_msgs::Marker::SPHERE;
        cp2Marker.pose.position.x = controlPoint2_.x();
        cp2Marker.pose.position.y = controlPoint2_.y();
        cp2Marker.pose.position.z = 0.15;
        cp2Marker.pose.orientation.w = 1.0;
        cp2Marker.scale.x = 0.3;
        cp2Marker.scale.y = 0.3;
        cp2Marker.scale.z = 0.3;
        cp2Marker.color.r = 0.0;
        cp2Marker.color.g = 1.0;
        cp2Marker.color.b = 0.5;
        cp2Marker.color.a = 1.0;
        markerArray.markers.push_back(cp2Marker);

        // CP2标签
        visualization_msgs::Marker cp2Label;
        cp2Label.header.frame_id = "map";
        cp2Label.header.stamp = now;
        cp2Label.ns = "curve_control_point_labels";
        cp2Label.action = visualization_msgs::Marker::ADD;
        cp2Label.id = 1;
        cp2Label.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
        cp2Label.pose.position.x = controlPoint2_.x();
        cp2Label.pose.position.y = controlPoint2_.y();
        cp2Label.pose.position.z = 0.4;
        cp2Label.pose.orientation.w = 1.0;
        cp2Label.scale.z = 0.2;
        cp2Label.color.r = 0.0;
        cp2Label.color.g = 1.0;
        cp2Label.color.b = 0.5;
        cp2Label.color.a = 1.0;
        cp2Label.text = "CP2";
        markerArray.markers.push_back(cp2Label);
    }

    controlPointPub_.publish(markerArray);
}

void CurveControlHandler::clearControlPointMarkers() {
    visualization_msgs::MarkerArray markerArray;

    // 删除控制点标记
    visualization_msgs::Marker deleteCp;
    deleteCp.header.frame_id = "map";
    deleteCp.header.stamp = ros::Time::now();
    deleteCp.ns = "curve_control_points";
    deleteCp.action = visualization_msgs::Marker::DELETEALL;
    markerArray.markers.push_back(deleteCp);

    // 删除标签标记
    visualization_msgs::Marker deleteLabel;
    deleteLabel.header.frame_id = "map";
    deleteLabel.header.stamp = ros::Time::now();
    deleteLabel.ns = "curve_control_point_labels";
    deleteLabel.action = visualization_msgs::Marker::DELETEALL;
    markerArray.markers.push_back(deleteLabel);

    controlPointPub_.publish(markerArray);
}

} // namespace forklift_nav
