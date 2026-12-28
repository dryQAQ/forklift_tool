/**
 * @file station_move_handler.cpp
 * @brief 站点移动功能处理器实现
 *
 * 【重要】日志格式：
 * - 移动站点：移动站点 [站点a、站点b] 向右平移0.5m
 * - 一次按键触发算一次操作，记录一次日志
 */
#include "forklift_nav_deploy/ui/handlers/station_move_handler.h"
#include "forklift_nav_deploy/ui/handlers/box_selection_handler.h"
#include "forklift_nav_deploy/ui/handlers/virtual_path_handler.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/ui/editor_log_widget.h"
#include "forklift_nav_deploy/ui/operation_command.h"
#include "forklift_nav_deploy/utils/logger.h"

#include <visualization_msgs/MarkerArray.h>
#include <geometry_msgs/Point.h>

#include <cmath>
#include <algorithm>
#include <QDebug>

namespace forklift_nav {

StationMoveHandler::StationMoveHandler(QWidget* parent)
    : QObject(parent),
      mapManager_(nullptr),
      boxSelectionHandler_(nullptr),
      moveInfoLabel_(nullptr),
      parentWidget_(parent),
      logWidget_(nullptr),
      operationManager_(nullptr) {

    // 初始化ROS publisher
    if (!moveInfoPub_) {
        moveInfoPub_ = nh_.advertise<visualization_msgs::MarkerArray>("move_info_markers", 10, true);
    }
}

StationMoveHandler::~StationMoveHandler() {
    if (moveInfoLabel_) {
        moveInfoLabel_->deleteLater();
        moveInfoLabel_ = nullptr;
    }
}

void StationMoveHandler::setMapManager(MapManager* manager) {
    mapManager_ = manager;
}

void StationMoveHandler::setBoxSelectionHandler(BoxSelectionHandler* handler) {
    boxSelectionHandler_ = handler;
}

void StationMoveHandler::setVirtualPathHandler(VirtualPathHandler* handler) {
    virtualPathHandler_ = handler;
}

void StationMoveHandler::setLogWidget(EditorLogWidget* logWidget) {
    logWidget_ = logWidget;
}

void StationMoveHandler::setOperationManager(OperationManager* manager) {
    operationManager_ = manager;
}

void StationMoveHandler::setMoveStep(double step) {
    if (step > 0 && step < 10.0) {  // 限制在合理范围
        params_.moveStep = step;
        refreshInfoLabel();
        emit stepChanged(params_.moveStep, params_.rotateStep);
    }
}

void StationMoveHandler::setRotateStep(double radians) {
    if (radians > 0 && radians < M_PI) {  // 限制在合理范围
        params_.rotateStep = radians;
        refreshInfoLabel();
        emit stepChanged(params_.moveStep, params_.rotateStep);
    }
}

bool StationMoveHandler::handleKeyPress(int key, bool ctrlPressed, bool shiftPressed) {
    // 只有在有选择时才处理移动
    if (!hasSelectedStations()) {
        hideInfoLabel();
        QLOG_INFO() << "[StationMoveHandler] No selection, cannot move";
        return false;
    }

    QLOG_INFO() << "[StationMoveHandler] Key pressed:" << key << "Ctrl:" << ctrlPressed << "Shift:" << shiftPressed;
    showInfoLabel();

    switch (key) {
        // ===== 地图坐标系移动 =====
        case Qt::Key_Up:
            if (ctrlPressed && getSelectedCount() == 1) {
                // Ctrl+上：沿yaw正方向移动
                moveSelectedStationsAlongYaw(params_.moveStep);
            } else {
                // 上：沿Y轴正向移动
                moveSelectedStations(0, params_.moveStep, 0, EMoveDirection::UP);
            }
            return true;

        case Qt::Key_Down:
            if (ctrlPressed && getSelectedCount() == 1) {
                // Ctrl+下：沿yaw负方向移动
                moveSelectedStationsAlongYaw(-params_.moveStep);
            } else {
                // 下：沿Y轴负向移动
                moveSelectedStations(0, -params_.moveStep, 0, EMoveDirection::DOWN);
            }
            return true;

        case Qt::Key_Left:
            if (ctrlPressed && getSelectedCount() == 1) {
                // Ctrl+左：沿yaw负90度方向移动（垂直向左）
                moveSelectedStationsAlongYawLeft(params_.moveStep);
            } else {
                // 左：沿X轴负向移动
                moveSelectedStations(-params_.moveStep, 0, 0, EMoveDirection::LEFT);
            }
            return true;

        case Qt::Key_Right:
            if (ctrlPressed && getSelectedCount() == 1) {
                // Ctrl+右：沿yaw正90度方向移动（垂直向右）
                moveSelectedStationsAlongYawRight(params_.moveStep);
            } else {
                // 右：沿X轴正向移动
                moveSelectedStations(params_.moveStep, 0, 0, EMoveDirection::RIGHT);
            }
            return true;

        // ===== 旋转 =====
        case Qt::Key_A:
            // A：逆时针旋转（负角度）
            rotateSelectedStations(-params_.rotateStep);
            return true;

        case Qt::Key_D:
            // D：顺时针旋转（正角度）
            rotateSelectedStations(params_.rotateStep);
            return true;

        // ===== Z轴移动 =====
        case Qt::Key_W:
            // W：抬升（Z轴正向）
            moveSelectedStations(0, 0, params_.moveStep, EMoveDirection::Z_UP);
            return true;

        case Qt::Key_S:
            // S：下降（Z轴负向）
            moveSelectedStations(0, 0, -params_.moveStep, EMoveDirection::Z_DOWN);
            return true;

        default:
            return false;
    }
}

int StationMoveHandler::getSelectedCount() const {
    if (!boxSelectionHandler_) return 0;
    return boxSelectionHandler_->selectionCount();
}

bool StationMoveHandler::hasSelection() const {
    return hasSelectedStations();
}

void StationMoveHandler::refreshInfoLabel() {
    // 只更新文本，不重复设置位置和显示
    if (moveInfoLabel_ && moveInfoLabel_->isVisible()) {
        updateInfoLabel();
    }
}

void StationMoveHandler::showInfoLabel() {
    if (!moveInfoLabel_) {
        moveInfoLabel_ = new QLabel();
        moveInfoLabel_->setStyleSheet(QStringLiteral(
            "QLabel { background: rgba(0, 0, 0, 180); color: #00FF00; "
            "padding: 8px 12px; border-radius: 4px; font-size: 13px; font-family: monospace; }"));
        moveInfoLabel_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        moveInfoLabel_->setFixedSize(280, 130);
    }

    // 只在需要时设置位置
    if (parentWidget_) {
        QPoint bottomLeft = parentWidget_->rect().bottomLeft();
        moveInfoLabel_->move(bottomLeft.x() + 10, bottomLeft.y() - 130 - 10);
    }

    updateInfoLabel();
    moveInfoLabel_->show();
}

void StationMoveHandler::hideInfoLabel() {
    if (moveInfoLabel_) {
        moveInfoLabel_->hide();
    }

    // 清除RViz中的信息标记
    visualization_msgs::MarkerArray markerArray;
    visualization_msgs::Marker deleteAll;
    deleteAll.action = visualization_msgs::Marker::DELETEALL;
    deleteAll.ns = "move_info";
    markerArray.markers.push_back(deleteAll);
    moveInfoPub_.publish(markerArray);
}

void StationMoveHandler::refreshVisualization() {
    // 刷新高亮点
    if (boxSelectionHandler_) {
        boxSelectionHandler_->refreshHighlights();
    }
    // 刷新虚拟路径
    if (virtualPathHandler_) {
        virtualPathHandler_->refreshPaths();
    }
}

void StationMoveHandler::moveSelectedStations(double dx, double dy, double dz, EMoveDirection direction) {
    if (!mapManager_ || !hasSelectedStations()) return;

    std::vector<int> stationIds = getSelectedStationIds();
    if (stationIds.empty()) return;

    // 吸收模式：直接修改（并入整体旋转预览，不建命令、不记日志）
    if (absorbMode_) {
        for (int id : stationIds) {
            Station* station = mapManager_->getStation(id);
            if (station) {
                station->pose.position.x += dx;
                station->pose.position.y += dy;
                station->pose.position.z += dz;
                mapManager_->notifyStationPropertyChanged(id);
            }
        }
        refreshVisualization();
        emit stationsMoved(stationIds);
        refreshInfoLabel();
        return;
    }

    // 【重要】通过 OperationManager 执行移动操作以支持撤销/恢复
    if (operationManager_) {
        auto cmd = std::make_unique<MoveStationsCommand>(mapManager_, stationIds, dx, dy, dz);
        operationManager_->execute(std::move(cmd));
    } else {
        // 兜底：直接修改（不支持撤销）
        for (int id : stationIds) {
            Station* station = mapManager_->getStation(id);
            if (station) {
                station->pose.position.x += dx;
                station->pose.position.y += dy;
                station->pose.position.z += dz;
            }
        }
        mapManager_->notifyDataChanged();
    }

    refreshVisualization();
    emit stationsMoved(stationIds);
    refreshInfoLabel();

    // 【重要】日志由 OperationManager 统一记录，这里不再单独记录
}

void StationMoveHandler::rotateSelectedStations(double dYaw) {
    if (!mapManager_ || !hasSelectedStations()) return;

    std::vector<int> stationIds = getSelectedStationIds();
    if (stationIds.empty()) return;

    // 吸收模式：直接修改（并入整体旋转预览，不建命令、不记日志）
    if (absorbMode_) {
        for (int id : stationIds) {
            Station* station = mapManager_->getStation(id);
            if (!station) continue;
            const double qx = station->pose.orientation.x;
            const double qy = station->pose.orientation.y;
            const double qz = station->pose.orientation.z;
            const double qw = station->pose.orientation.w;
            const double siny_cosp = 2.0 * (qw * qz + qx * qy);
            const double cosy_cosp = 1.0 - 2.0 * (qy * qy + qz * qz);
            const double newYaw = normalizeAngle(std::atan2(siny_cosp, cosy_cosp) + dYaw);
            const double cy = std::cos(newYaw * 0.5);
            const double sy = std::sin(newYaw * 0.5);
            station->pose.orientation.w = cy;
            station->pose.orientation.x = 0;
            station->pose.orientation.y = 0;
            station->pose.orientation.z = sy;
            mapManager_->notifyStationPropertyChanged(id);
        }
        refreshVisualization();
        emit stationsMoved(stationIds);
        refreshInfoLabel();
        return;
    }

    // 【重要】通过 OperationManager 执行旋转操作以支持撤销/恢复和日志记录
    if (operationManager_) {
        auto cmd = std::make_unique<RotateStationsCommand>(mapManager_, stationIds, dYaw);
        operationManager_->execute(std::move(cmd));
    } else {
        // 兜底：直接修改（不支持撤销）
        for (int id : stationIds) {
            Station* station = mapManager_->getStation(id);
            if (station) {
                // 获取当前yaw角
                double qx = station->pose.orientation.x;
                double qy = station->pose.orientation.y;
                double qz = station->pose.orientation.z;
                double qw = station->pose.orientation.w;

                // 从四元数计算yaw角
                double siny_cosp = 2.0 * (qw * qz + qx * qy);
                double cosy_cosp = 1.0 - 2.0 * (qy * qy + qz * qz);
                double currentYaw = std::atan2(siny_cosp, cosy_cosp);

                // 计算新yaw角
                double newYaw = currentYaw + dYaw;
                newYaw = normalizeAngle(newYaw);

                // 转换回四元数
                double cy = std::cos(newYaw * 0.5);
                double sy = std::sin(newYaw * 0.5);
                station->pose.orientation.w = cy;
                station->pose.orientation.x = 0;
                station->pose.orientation.y = 0;
                station->pose.orientation.z = sy;
            }
        }
        mapManager_->notifyDataChanged();
    }

    refreshVisualization();
    emit stationsMoved(stationIds);
    refreshInfoLabel();

    // 【重要】日志由 OperationManager 统一记录，这里不再单独记录
}

void StationMoveHandler::logMove(EMoveDirection direction, double delta, bool isRotation) {
    if (!logWidget_) {
        QLOG_WARN() << "[StationMoveHandler] logWidget_ is null!";
        return;
    }

    std::vector<int> stationIds = getSelectedStationIds();
    if (stationIds.empty()) {
        QLOG_WARN() << "[StationMoveHandler] No station IDs selected!";
        return;
    }

    QLOG_INFO() << "[StationMoveHandler] Logging move for" << stationIds.size() << "stations";
    // 使用新的日志格式
    logWidget_->logStationMove(stationIds, direction, delta, isRotation);
}

void StationMoveHandler::moveSelectedStationsAlongYaw(double distance) {
    if (!mapManager_ || !hasSelectedStations()) return;

    std::vector<int> stationIds = getSelectedStationIds();
    if (stationIds.empty()) return;

    // 沿yaw移动需要根据每个站点的朝向计算dx, dy
    // 由于 MoveStationsCommand 不支持沿yaw移动，这里直接执行并记录日志
    for (int id : stationIds) {
        Station* station = mapManager_->getStation(id);
        if (station) {
            double qx = station->pose.orientation.x;
            double qy = station->pose.orientation.y;
            double qz = station->pose.orientation.z;
            double qw = station->pose.orientation.w;

            double siny_cosp = 2.0 * (qw * qz + qx * qy);
            double cosy_cosp = 1.0 - 2.0 * (qy * qy + qz * qz);
            double currentYaw = std::atan2(siny_cosp, cosy_cosp);

            station->pose.position.x += distance * std::cos(currentYaw);
            station->pose.position.y += distance * std::sin(currentYaw);
        }
    }
    mapManager_->notifyDataChanged();

    refreshVisualization();
    emit stationsMoved(stationIds);
    refreshInfoLabel();
}

void StationMoveHandler::moveSelectedStationsAlongYawLeft(double distance) {
    if (!mapManager_ || !hasSelectedStations()) return;

    std::vector<int> stationIds = getSelectedStationIds();
    if (stationIds.empty()) return;

    // 沿yaw左侧移动
    for (int id : stationIds) {
        Station* station = mapManager_->getStation(id);
        if (station) {
            double qx = station->pose.orientation.x;
            double qy = station->pose.orientation.y;
            double qz = station->pose.orientation.z;
            double qw = station->pose.orientation.w;

            double siny_cosp = 2.0 * (qw * qz + qx * qy);
            double cosy_cosp = 1.0 - 2.0 * (qy * qy + qz * qz);
            double currentYaw = std::atan2(siny_cosp, cosy_cosp);

            double leftYaw = currentYaw - M_PI / 2.0;
            station->pose.position.x += distance * std::cos(leftYaw);
            station->pose.position.y += distance * std::sin(leftYaw);
        }
    }
    mapManager_->notifyDataChanged();

    refreshVisualization();
    emit stationsMoved(stationIds);
    refreshInfoLabel();
}

void StationMoveHandler::moveSelectedStationsAlongYawRight(double distance) {
    if (!mapManager_ || !hasSelectedStations()) return;

    std::vector<int> stationIds = getSelectedStationIds();
    if (stationIds.empty()) return;

    // 沿yaw右侧移动
    for (int id : stationIds) {
        Station* station = mapManager_->getStation(id);
        if (station) {
            double qx = station->pose.orientation.x;
            double qy = station->pose.orientation.y;
            double qz = station->pose.orientation.z;
            double qw = station->pose.orientation.w;

            double siny_cosp = 2.0 * (qw * qz + qx * qy);
            double cosy_cosp = 1.0 - 2.0 * (qy * qy + qz * qz);
            double currentYaw = std::atan2(siny_cosp, cosy_cosp);

            double rightYaw = currentYaw + M_PI / 2.0;
            station->pose.position.x += distance * std::cos(rightYaw);
            station->pose.position.y += distance * std::sin(rightYaw);
        }
    }
    mapManager_->notifyDataChanged();

    refreshVisualization();
    emit stationsMoved(stationIds);
    refreshInfoLabel();
}

bool StationMoveHandler::hasSelectedStations() const {
    if (!boxSelectionHandler_) return false;
    return boxSelectionHandler_->hasSelection();
}

std::vector<int> StationMoveHandler::getSelectedStationIds() const {
    if (!boxSelectionHandler_) return std::vector<int>();
    return boxSelectionHandler_->getSelectedStationIds();
}

void StationMoveHandler::updateInfoLabel() {
    if (!moveInfoLabel_) return;

    int selectedCount = getSelectedCount();
    double moveStepM = params_.moveStep;
    double rotateStepDeg = params_.rotateStep * 180.0 / M_PI;

    QString infoText = QStringLiteral(
        "<div style='line-height: 1.6;'>"
        "<b>移动操作</b><br>"
        "已选站点: %1 个<br>"
        "<hr style='margin: 4px 0;'>"
        "移动步长: %2 m<br>"
        "旋转步长: %3 °<br>"
        "<hr style='margin: 4px 0;'>"
        "↑↓←→ : 地图坐标移动<br>"
        "A/D : 逆/顺时针旋转<br>"
        "W/S : 抬升/下降<br>"
        "Ctrl+↑↓ : 沿yaw前后移<br>"
        "Ctrl+←→ : 沿yaw左右移"
    ).arg(selectedCount)
     .arg(moveStepM, 0, 'f', 3)
     .arg(rotateStepDeg, 0, 'f', 1);

    moveInfoLabel_->setText(infoText);
}

void StationMoveHandler::publishInfoMarker() {
    visualization_msgs::MarkerArray markerArray;

    // 清除旧标记
    visualization_msgs::Marker deleteAll;
    deleteAll.action = visualization_msgs::Marker::DELETEALL;
    deleteAll.ns = "move_info";
    markerArray.markers.push_back(deleteAll);

    if (parentWidget_) {
        QPoint bottomLeft = parentWidget_->rect().bottomLeft();
        double screenX = bottomLeft.x() + 10;
        double screenY = bottomLeft.y() - 130 - 10;

        visualization_msgs::Marker textMarker;
        textMarker.header.frame_id = "map";
        textMarker.header.stamp = ros::Time::now();
        textMarker.ns = "move_info";
        textMarker.id = 1;
        textMarker.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
        textMarker.action = visualization_msgs::Marker::ADD;

        int selectedCount = getSelectedCount();
        double moveStepM = params_.moveStep;
        double rotateStepDeg = params_.rotateStep * 180.0 / M_PI;

        textMarker.text = QString("Move: %1 stations\nStep: %2m %3deg")
            .arg(selectedCount)
            .arg(moveStepM, 0, 'f', 2)
            .arg(rotateStepDeg, 0, 'f', 1)
            .toStdString();

        textMarker.pose.position.x = screenX * 0.01;  // 假设屏幕坐标到世界坐标的转换
        textMarker.pose.position.y = screenY * 0.01;
        textMarker.pose.position.z = 0.5;
        textMarker.pose.orientation.w = 1.0;
        textMarker.scale.z = 0.3;
        textMarker.color.r = 0.0;
        textMarker.color.g = 1.0;
        textMarker.color.b = 0.0;
        textMarker.color.a = 0.8;

        markerArray.markers.push_back(textMarker);
    }

    moveInfoPub_.publish(markerArray);
}

double StationMoveHandler::normalizeAngle(double angle) {
    while (angle > M_PI) angle -= 2.0 * M_PI;
    while (angle < -M_PI) angle += 2.0 * M_PI;
    return angle;
}

double StationMoveHandler::degToRad(double deg) {
    return deg * M_PI / 180.0;
}

}  // namespace forklift_nav
