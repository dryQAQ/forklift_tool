/**
 * @file station_module.cpp
 * @brief 站点模块实现
 */
#include "forklift_nav_deploy/ui/station_module/station_module.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/ui/operation_command.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"

#include <ros/ros.h>

#include <QCheckBox>
#include <QMessageBox>
#include <QCloseEvent>
#include <QtMath>

namespace forklift_nav {

// ==================== StationModule 实现 ====================

StationModule::StationModule(QObject* parent)
    : QObject(parent),
      mapManager_(nullptr),
      operationManager_(nullptr),
      rvizWidget_(nullptr),
      rosNode_(nullptr),
      batchAddDialog_(nullptr),
      currentFloor_(1),
      countSpinBox_(nullptr),
      distanceSpinBox_(nullptr),
      directionComboBox_(nullptr),
      customAngleSpinBox_(nullptr),
      useVehiclePoseCheckBox_(nullptr),
      alignWithVehicleCheckBox_(nullptr),
      enablePreviewCheckBox_(nullptr),
      vehiclePoseLabel_(nullptr),
      previewLabel_(nullptr),
      previewEnabled_(false),
      previewUpdateTimer_(new QTimer(this)),
      previewPeriodicTimer_(new QTimer(this)) {
    previewUpdateTimer_->setSingleShot(true);
    previewUpdateTimer_->setInterval(1000);  // 【优化】1000ms 节流，减少预览更新频率，提升性能
    previewPeriodicTimer_->setSingleShot(false);  // 非单次，用于周期性更新
    previewPeriodicTimer_->setInterval(1000);      // 1Hz 周期性更新
}

StationModule::~StationModule() {
    clearPreviewMarkers();
    if (batchAddDialog_) {
        batchAddDialog_->deleteLater();
    }
    if (vehiclePoseSub_.getTopic().empty() == false) {
        vehiclePoseSub_.shutdown();
    }
    if (previewMarkerPub_) {
        previewMarkerPub_.shutdown();
    }
    if (rosNode_) {
        delete rosNode_;
    }
}

void StationModule::initialize(MapManager* mapManager,
                                OperationManager* operationManager,
                                RvizEmbedWidget* rvizWidget) {
    mapManager_ = mapManager;
    operationManager_ = operationManager;
    rvizWidget_ = rvizWidget;

    initRosSubscriptions();
}

void StationModule::initRosSubscriptions() {
    // 初始化 ROS 节点（如果尚未初始化）
    if (!ros::isInitialized()) {
        int argc = 0;
        char** argv = nullptr;
        ros::init(argc, argv, "station_module", ros::init_options::NoSigintHandler);
    }

    rosNode_ = new ros::NodeHandle();

    // 订阅车辆当前位姿话题
    vehiclePoseSub_ = rosNode_->subscribe("/current_pose", 10,
                                          &StationModule::onVehiclePoseCallback,
                                          this,
                                          ros::TransportHints().tcpNoDelay());
    ROS_INFO("StationModule: Subscribed to /current_pose");

    // 创建预览标记发布器
    previewMarkerPub_ = rosNode_->advertise<visualization_msgs::MarkerArray>(
        "/station_module/preview_markers", 10, true);
}

void StationModule::onVehiclePoseCallback(const geometry_msgs::PoseStamped::ConstPtr& msg) {
    // 【调试】添加日志
    static int callCount = 0;
    callCount++;
    ROS_INFO_THROTTLE(5.0, "StationModule::onVehiclePoseCallback called #%d", callCount);

    // 【优化】检查位姿是否真的变化了，避免无意义的更新
    bool needUpdate = false;
    {
        QMutexLocker locker(&vehiclePoseMutex_);

        // 检查位置变化是否超过阈值（1mm）
        if (!vehiclePose_.valid ||
            std::abs(vehiclePose_.x - msg->pose.position.x) >= 0.001 ||
            std::abs(vehiclePose_.y - msg->pose.position.y) >= 0.001 ||
            std::abs(vehiclePose_.z - msg->pose.position.z) >= 0.001) {
            needUpdate = true;
        }

        vehiclePose_.x = msg->pose.position.x;
        vehiclePose_.y = msg->pose.position.y;
        vehiclePose_.z = msg->pose.position.z;

        // 保存四元数
        vehiclePose_.qx = msg->pose.orientation.x;
        vehiclePose_.qy = msg->pose.orientation.y;
        vehiclePose_.qz = msg->pose.orientation.z;
        vehiclePose_.qw = msg->pose.orientation.w;

        // 将四元数转换为欧拉角
        double qx = vehiclePose_.qx;
        double qy = vehiclePose_.qy;
        double qz = vehiclePose_.qz;
        double qw = vehiclePose_.qw;

        // Roll, Pitch, Yaw from quaternion
        double sinr_cosp = 2 * (qw * qx + qy * qz);
        double cosr_cosp = 1 - 2 * (qx * qx + qy * qy);
        vehiclePose_.roll = std::atan2(sinr_cosp, cosr_cosp);

        double sinp = 2 * (qw * qy - qz * qx);
        if (std::abs(sinp) >= 1) {
            vehiclePose_.pitch = std::copysign(M_PI / 2, sinp);
        } else {
            vehiclePose_.pitch = std::asin(sinp);
        }

        double siny_cosp = 2 * (qw * qz + qx * qy);
        double cosy_cosp = 1 - 2 * (qy * qy + qz * qz);
        vehiclePose_.yaw = std::atan2(siny_cosp, cosy_cosp);

        vehiclePose_.valid = true;
        vehiclePose_.timestamp = msg->header.stamp;
    }

    // 【优化】只有位置变化超过阈值时才发出信号
    if (!needUpdate) {
        return;  // 不需要更新
    }

    // 必须在主线程中更新 UI，通过信号机制
    emit vehiclePoseUpdated(vehiclePose_);

    // 触发预览更新（通过信号在主线程执行）
    // 【优化】只有预览启用时才发送信号
    if (previewEnabled_) {
        Q_EMIT requestPreviewUpdate();
    }
}

void StationModule::addStationAtVehiclePose(QWidget* parent, int floor) {
    if (!mapManager_) {
        QMessageBox::warning(parent, QStringLiteral("错误"), QStringLiteral("地图管理器未初始化"));
        return;
    }

    currentFloor_ = floor;

    // 检查车辆位姿是否有效
    if (!vehiclePose_.valid) {
        QMessageBox::StandardButton reply = QMessageBox::question(
            parent,
            QStringLiteral("车辆位姿无效"),
            QStringLiteral("未检测到有效车辆位姿，是否仍要在原点(0,0)添加站点？"),
            QMessageBox::Yes | QMessageBox::No);

        if (reply == QMessageBox::No) {
            return;
        }
    }

    // 【修复】使用完整的车辆位姿（包括 x, y, z 和四元数）
    double x = vehiclePose_.valid ? vehiclePose_.x : 0.0;
    double y = vehiclePose_.valid ? vehiclePose_.y : 0.0;
    double z = vehiclePose_.valid ? vehiclePose_.z : 0.0;
    double qx = vehiclePose_.valid ? vehiclePose_.qx : 0.0;
    double qy = vehiclePose_.valid ? vehiclePose_.qy : 0.0;
    double qz = vehiclePose_.valid ? vehiclePose_.qz : 0.0;
    double qw = vehiclePose_.valid ? vehiclePose_.qw : 1.0;

    if (operationManager_) {
        // 【修复】使用支持完整位姿的构造函数
        auto cmd = std::make_unique<AddStationCommand>(mapManager_, floor, x, y, z, qx, qy, qz, qw);
        AddStationCommand* executedCommand = cmd.get();
        operationManager_->execute(std::move(cmd));
        emit stationAdded(executedCommand->getNewStationId());
    } else {
        // 【修复】使用支持完整位姿的 addStation 重载
        int newId = mapManager_->addStation(floor, x, y, z, qx, qy, qz, qw);
        emit stationAdded(newId);
    }
}

std::tuple<double, double, double> StationModule::calculatePosition(
    double baseX, double baseY, double baseYaw,
    EStationAddDirection direction, double distance, double customAngle) {

    double dx = 0.0, dy = 0.0, newYaw = baseYaw;

    switch (direction) {
        case EStationAddDirection::FORWARD:
            dx = distance * std::cos(baseYaw);
            dy = distance * std::sin(baseYaw);
            newYaw = baseYaw;
            break;

        case EStationAddDirection::BACKWARD:
            dx = -distance * std::cos(baseYaw);
            dy = -distance * std::sin(baseYaw);
            newYaw = baseYaw + M_PI;
            break;

        case EStationAddDirection::LEFT:
            dx = -distance * std::sin(baseYaw);
            dy = distance * std::cos(baseYaw);
            newYaw = baseYaw + M_PI / 2;
            break;

        case EStationAddDirection::RIGHT:
            dx = distance * std::sin(baseYaw);
            dy = -distance * std::cos(baseYaw);
            newYaw = baseYaw - M_PI / 2;
            break;

        case EStationAddDirection::FORWARD_LEFT:
            dx = distance * 0.707 * (std::cos(baseYaw) - std::sin(baseYaw));
            dy = distance * 0.707 * (std::sin(baseYaw) + std::cos(baseYaw));
            newYaw = baseYaw + M_PI / 4;
            break;

        case EStationAddDirection::FORWARD_RIGHT:
            dx = distance * 0.707 * (std::cos(baseYaw) + std::sin(baseYaw));
            dy = distance * 0.707 * (std::sin(baseYaw) - std::cos(baseYaw));
            newYaw = baseYaw - M_PI / 4;
            break;

        case EStationAddDirection::BACKWARD_LEFT:
            dx = -distance * 0.707 * (std::cos(baseYaw) - std::sin(baseYaw));
            dy = -distance * 0.707 * (std::sin(baseYaw) + std::cos(baseYaw));
            newYaw = baseYaw + 3 * M_PI / 4;
            break;

        case EStationAddDirection::BACKWARD_RIGHT:
            dx = -distance * 0.707 * (std::cos(baseYaw) + std::sin(baseYaw));
            dy = -distance * 0.707 * (std::sin(baseYaw) - std::cos(baseYaw));
            newYaw = baseYaw - 3 * M_PI / 4;
            break;

        case EStationAddDirection::CUSTOM_ANGLE:
            dx = distance * std::cos(customAngle);
            dy = distance * std::sin(customAngle);
            newYaw = customAngle;
            break;
    }

    return {baseX + dx, baseY + dy, newYaw};
}

std::tuple<double, double, double, double, double, double, double>
StationModule::calculatePositionWithQuaternion(
    double baseX, double baseY, double baseYaw,
    double baseQx, double baseQy, double baseQz, double baseQw, double baseZ,
    EStationAddDirection direction, double distance, double customAngle,
    bool alignWithStation) {

    double dx = 0.0, dy = 0.0, newYaw = baseYaw;

    switch (direction) {
        case EStationAddDirection::FORWARD:
            dx = distance * std::cos(baseYaw);
            dy = distance * std::sin(baseYaw);
            newYaw = baseYaw;
            break;

        case EStationAddDirection::BACKWARD:
            dx = -distance * std::cos(baseYaw);
            dy = -distance * std::sin(baseYaw);
            newYaw = baseYaw + M_PI;
            break;

        case EStationAddDirection::LEFT:
            dx = -distance * std::sin(baseYaw);
            dy = distance * std::cos(baseYaw);
            newYaw = baseYaw + M_PI / 2;
            break;

        case EStationAddDirection::RIGHT:
            dx = distance * std::sin(baseYaw);
            dy = -distance * std::cos(baseYaw);
            newYaw = baseYaw - M_PI / 2;
            break;

        case EStationAddDirection::FORWARD_LEFT:
            dx = distance * 0.707 * (std::cos(baseYaw) - std::sin(baseYaw));
            dy = distance * 0.707 * (std::sin(baseYaw) + std::cos(baseYaw));
            newYaw = baseYaw + M_PI / 4;
            break;

        case EStationAddDirection::FORWARD_RIGHT:
            dx = distance * 0.707 * (std::cos(baseYaw) + std::sin(baseYaw));
            dy = distance * 0.707 * (std::sin(baseYaw) - std::cos(baseYaw));
            newYaw = baseYaw - M_PI / 4;
            break;

        case EStationAddDirection::BACKWARD_LEFT:
            dx = -distance * 0.707 * (std::cos(baseYaw) - std::sin(baseYaw));
            dy = -distance * 0.707 * (std::sin(baseYaw) + std::cos(baseYaw));
            newYaw = baseYaw + 3 * M_PI / 4;
            break;

        case EStationAddDirection::BACKWARD_RIGHT:
            dx = -distance * 0.707 * (std::cos(baseYaw) + std::sin(baseYaw));
            dy = -distance * 0.707 * (std::sin(baseYaw) - std::cos(baseYaw));
            newYaw = baseYaw - 3 * M_PI / 4;
            break;

        case EStationAddDirection::CUSTOM_ANGLE:
            dx = distance * std::cos(customAngle);
            dy = distance * std::sin(customAngle);
            newYaw = customAngle;
            break;
    }

    double x = baseX + dx;
    double y = baseY + dy;
    double z = baseZ;

    // 当朝向与基准点对齐时，使用基准点的四元数
    // 否则保留原始四元数
    double qx = alignWithStation ? baseQx : baseQx;
    double qy = alignWithStation ? baseQy : baseQy;
    double qz = alignWithStation ? baseQz : baseQz;
    double qw = alignWithStation ? baseQw : baseQw;

    // 返回顺序: (x, y, z, qx, qy, qz, qw) - 与 addStation 参数顺序一致
    return {x, y, z, qx, qy, qz, qw};
}

void StationModule::updatePreviewMarkers() {
    // 限制最大预览数量，避免性能问题
    static const int MAX_PREVIEW_COUNT = 20;  // 【优化】限制预览标记数量最多20个，减少渲染负担
    static const int MAX_MARKER_COUNT = MAX_PREVIEW_COUNT * 3;  // cylinder + text + arrow

    // 【调试】添加日志
    ROS_INFO("StationModule::updatePreviewMarkers() called, previewEnabled_=%d", (int)previewEnabled_);

    if (!previewMarkerPub_) {
        ROS_WARN_THROTTLE(2.0, "StationModule: previewMarkerPub_ is not initialized");
        return;
    }

    if (!previewEnabled_) {
        ROS_WARN("StationModule: previewEnabled_ is false, skipping");
        return;
    }

    int count = countSpinBox_ ? countSpinBox_->value() : 1;
    int displayCount = std::min(count, MAX_PREVIEW_COUNT);  // 最多显示 MAX_PREVIEW_COUNT 个

    // 获取基准位姿
    double baseX = 0.0, baseY = 0.0, baseYaw = 0.0;
    double baseQx = 0.0, baseQy = 0.0, baseQz = 0.0, baseQw = 1.0;
    double baseZ = 0.0;
    bool baseValid = false;

    if (!useVehiclePoseAsBase_ && stationComboBox_ && stationComboBox_->currentIndex() >= 0) {
        int stationId = stationComboBox_->currentData().toInt();
        Station* station = mapManager_ ? mapManager_->getStation(stationId) : nullptr;
        if (station) {
            baseX = station->pose.position.x;
            baseY = station->pose.position.y;
            baseZ = station->pose.position.z;
            baseQx = station->pose.orientation.x;
            baseQy = station->pose.orientation.y;
            baseQz = station->pose.orientation.z;
            baseQw = station->pose.orientation.w;
            baseYaw = std::atan2(
                2.0 * (baseQw * baseQz + baseQx * baseQy),
                (1.0 - 2.0 * (baseQy * baseQy + baseQz * baseQz)));
            baseValid = true;
        }
    } else {
        QMutexLocker locker(&vehiclePoseMutex_);
        if (vehiclePose_.valid) {
            baseX = vehiclePose_.x;
            baseY = vehiclePose_.y;
            baseZ = vehiclePose_.z;
            baseQx = vehiclePose_.qx;
            baseQy = vehiclePose_.qy;
            baseQz = vehiclePose_.qz;
            baseQw = vehiclePose_.qw;
            baseYaw = vehiclePose_.yaw;
            baseValid = true;
        }
    }

    if (!baseValid) {
        ROS_WARN_THROTTLE(2.0, "StationModule: baseValid is false, cannot update preview markers");
        return;
    }

    ROS_INFO("StationModule: Updating preview markers with %d stations, base=(%.2f, %.2f), yaw=%.2f",
             displayCount, baseX, baseY, baseYaw);

    double distance = distanceSpinBox_ ? distanceSpinBox_->value() : 2.0;
    int dirIndex = directionComboBox_ ? directionComboBox_->currentIndex() : 0;
    EStationAddDirection dir = static_cast<EStationAddDirection>(dirIndex);
    double customAngle = customAngleSpinBox_ ? customAngleSpinBox_->value() * M_PI / 180.0 : 0.0;
    bool alignWithStation = alignWithStationCheckBox_ && alignWithStationCheckBox_->isChecked();

    // 获取下一个可用的站点ID
    int nextStationId = 0;
    if (mapManager_) {
        const MapData* data = mapManager_->getData();
        if (data) {
            for (const auto& station : data->stations) {
                if (station.id >= nextStationId) {
                    nextStationId = station.id + 1;
                }
            }
        }
    }

    // 先删除旧的标记
    visualization_msgs::MarkerArray deleteArray;
    visualization_msgs::Marker deleteMarker;
    deleteMarker.action = visualization_msgs::Marker::DELETEALL;
    deleteMarker.header.frame_id = "map";
    deleteMarker.ns = "batch_preview_stations";
    deleteArray.markers.push_back(deleteMarker);
    previewMarkerPub_.publish(deleteArray);

    // 预分配空间以提高性能
    visualization_msgs::MarkerArray markerArray;
    markerArray.markers.reserve(MAX_MARKER_COUNT);

    previewPositions_.clear();

    for (int i = 0; i < displayCount; ++i) {
        double stepDistance = distance * (i + 1);
        auto [x, y, z, qx, qy, qz, qw] = calculatePositionWithQuaternion(
            baseX, baseY, baseYaw, baseQx, baseQy, baseQz, baseQw, baseZ,
            dir, stepDistance, customAngle, alignWithStation);

        previewPositions_.emplace_back(x, y, z, qx, qy, qz, qw);

        int stationId = nextStationId + i;

        // 创建圆形标记
        visualization_msgs::Marker marker;
        marker.header.frame_id = "map";
        marker.header.stamp = ros::Time::now();
        marker.ns = "batch_preview_stations";
        marker.id = stationId;
        marker.type = visualization_msgs::Marker::CYLINDER;
        marker.action = visualization_msgs::Marker::ADD;
        marker.pose.position.x = x;
        marker.pose.position.y = y;
        marker.pose.position.z = z + 0.2;
        marker.pose.orientation.x = qx;
        marker.pose.orientation.y = qy;
        marker.pose.orientation.z = qz;
        marker.pose.orientation.w = qw;
        marker.scale.x = 0.3;
        marker.scale.y = 0.3;
        marker.scale.z = 0.4;
        marker.color.r = 1.0;
        marker.color.g = 1.0;
        marker.color.b = 0.0;
        marker.color.a = 0.6;
        markerArray.markers.push_back(marker);

        // 添加标签
        visualization_msgs::Marker textMarker = marker;
        textMarker.id = stationId + 1000;
        textMarker.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
        textMarker.pose.position.z = z + 0.8;
        textMarker.pose.orientation.w = 1.0;
        textMarker.text = std::to_string(stationId);
        textMarker.scale.z = 0.25;
        textMarker.color.r = 1.0;
        textMarker.color.g = 1.0;
        textMarker.color.b = 0.0;
        textMarker.color.a = 1.0;
        markerArray.markers.push_back(textMarker);

        // 添加Yaw箭头
        visualization_msgs::Marker yawArrow;
        yawArrow.header.frame_id = "map";
        yawArrow.header.stamp = ros::Time::now();
        yawArrow.ns = "batch_preview_stations";
        yawArrow.id = stationId + 2000;
        yawArrow.type = visualization_msgs::Marker::ARROW;
        yawArrow.action = visualization_msgs::Marker::ADD;
        yawArrow.scale.x = 0.05;
        yawArrow.scale.y = 0.15;
        yawArrow.scale.z = 0.15;
        yawArrow.color.r = 0.0;
        yawArrow.color.g = 1.0;
        yawArrow.color.b = 0.0;
        yawArrow.color.a = 1.0;

        double yaw = std::atan2(2.0 * (qw * qz + qx * qy), 1.0 - 2.0 * (qy * qy + qz * qz));
        double arrowLength = 0.4;
        geometry_msgs::Point arrowStart, arrowEnd;
        arrowStart.x = x;
        arrowStart.y = y;
        arrowStart.z = z + 0.05;
        arrowEnd.x = x + arrowLength * std::cos(yaw);
        arrowEnd.y = y + arrowLength * std::sin(yaw);
        arrowEnd.z = z + 0.05;
        yawArrow.points.push_back(arrowStart);
        yawArrow.points.push_back(arrowEnd);
        markerArray.markers.push_back(yawArrow);
    }

    previewMarkerPub_.publish(markerArray);
}

void StationModule::clearPreviewMarkers() {
    // 先停止定时器，防止清除过程中被重新触发
    if (previewUpdateTimer_ && previewUpdateTimer_->isActive()) {
        previewUpdateTimer_->stop();
    }

    if (!previewMarkerPub_) {
        return;
    }

    visualization_msgs::MarkerArray markerArray;
    visualization_msgs::Marker deleteMarker;
    deleteMarker.action = visualization_msgs::Marker::DELETEALL;
    markerArray.markers.push_back(deleteMarker);
    previewMarkerPub_.publish(markerArray);

    previewPositions_.clear();
}

void StationModule::updatePreview() {
    if (!previewLabel_ || !stationComboBox_ || !countSpinBox_ ||
        !distanceSpinBox_ || !directionComboBox_ || !customAngleSpinBox_) {
        return;
    }

    // 判断基准类型 - 使用 useVehiclePoseAsBase_ 变量直接判断
    bool useStationBase = !useVehiclePoseAsBase_ && stationComboBox_ && stationComboBox_->currentIndex() >= 0;

    // 获取基准位姿
    double baseX = 0.0, baseY = 0.0, baseYaw = 0.0;
    bool baseValid = false;

    if (useStationBase) {
        // 以站点为基准
        int stationId = stationComboBox_->currentData().toInt();
        Station* station = mapManager_ ? mapManager_->getStation(stationId) : nullptr;
        if (station) {
            baseX = station->pose.position.x;
            baseY = station->pose.position.y;
            baseYaw = std::atan2(
                2.0 * (station->pose.orientation.w * station->pose.orientation.z +
                        station->pose.orientation.x * station->pose.orientation.y),
                (1.0 - 2.0 * (station->pose.orientation.y * station->pose.orientation.y +
                               station->pose.orientation.z * station->pose.orientation.z)));
            baseValid = true;
        }
    } else {
        // 以车辆为基准
        if (vehiclePose_.valid) {
            baseX = vehiclePose_.x;
            baseY = vehiclePose_.y;
            baseYaw = vehiclePose_.yaw;
            baseValid = true;
        }
    }

    if (!baseValid) {
        QString baseTypeStr = useStationBase ? QStringLiteral("站点位姿") : QStringLiteral("车辆位姿");
        previewLabel_->setText(QStringLiteral("预览：%1不可用").arg(baseTypeStr));
        clearPreviewMarkers();
        return;
    }

    int count = countSpinBox_->value();
    double distance = distanceSpinBox_->value();
    int dirIndex = directionComboBox_->currentIndex();
    EStationAddDirection dir = static_cast<EStationAddDirection>(dirIndex);
    double customAngle = customAngleSpinBox_->value() * M_PI / 180.0;

    QStringList previews;
    QString baseTypeStr = useStationBase ? QStringLiteral("站点") : QStringLiteral("车辆");
    previews << QStringLiteral("[基准: %1 (%2, %3) 朝向: %4°]")
                    .arg(baseTypeStr)
                    .arg(baseX, 6, 'f', 2)
                    .arg(baseY, 6, 'f', 2)
                    .arg(baseYaw * 180.0 / M_PI, 6, 'f', 1);

    for (int i = 0; i < std::min(count, 5); ++i) {
        double stepDistance = distance * (i + 1);
        auto [x, y, yaw] = calculatePosition(baseX, baseY, baseYaw, dir, stepDistance, customAngle);
        previews << QStringLiteral("站%1: (%2, %3) %4°")
                     .arg(i + 1)
                     .arg(x, 6, 'f', 2)
                     .arg(y, 6, 'f', 2)
                     .arg(yaw * 180.0 / M_PI, 6, 'f', 1);
    }

    if (count > 5) {
        previews << QStringLiteral("... 共 %1 个站点").arg(count);
    }

    previewLabel_->setText(previews.join(QStringLiteral("\n")));

    // 注意：不再在此处调用 updatePreviewMarkers()
    // updatePreviewMarkers() 仅通过 requestPreviewUpdate 信号 → 定时器 → updatePreviewMarkers() 链路调用
    // 这样可以避免双重更新，提高性能
}

void StationModule::onUpdateVehiclePoseLabel(const VehiclePoseInfo& pose) {
    if (vehiclePoseLabel_) {
        if (pose.valid) {
            QString newText = QStringLiteral("X: %1, Y: %2, Yaw: %3°")
                                     .arg(pose.x, 6, 'f', 2)
                                     .arg(pose.y, 6, 'f', 2)
                                     .arg(pose.yaw * 180.0 / M_PI, 6, 'f', 1);
            // 【优化】只有文本变化时才更新
            if (vehiclePoseLabel_->text() != newText) {
                vehiclePoseLabel_->setText(newText);
                vehiclePoseLabel_->setStyleSheet(QStringLiteral("color: #00ff00; font-family: Consolas, monospace; font-size: 12px;"));
            }
        } else {
            QString newText = QStringLiteral("等待数据...");
            if (vehiclePoseLabel_->text() != newText) {
                vehiclePoseLabel_->setText(newText);
                vehiclePoseLabel_->setStyleSheet(QStringLiteral("color: #ffaa00; font-family: Consolas, monospace; font-size: 12px;"));
            }
        }
    }
}

void StationModule::refreshStationList() {
    if (!stationComboBox_ || !mapManager_) return;

    stationComboBox_->blockSignals(true);
    stationComboBox_->clear();

    const MapData* data = mapManager_->getData();
    if (data) {
        for (const auto& station : data->stations) {
            // 只显示当前楼层的站点
            if (station.floor == currentFloor_) {
                QString name = station.name.empty()
                    ? QStringLiteral("站点 #%1").arg(station.id)
                    : QString::fromStdString(station.name);
                stationComboBox_->addItem(name, station.id);
            }
        }
    }

    // 默认选择第一个站点
    if (stationComboBox_->count() > 0) {
        stationComboBox_->setCurrentIndex(0);
        updateStationPoseLabel(stationComboBox_->currentData().toInt());
    } else {
        if (stationPoseLabel_) {
            stationPoseLabel_->setText(QStringLiteral("当前楼层无站点"));
        }
    }

    stationComboBox_->blockSignals(false);
}

void StationModule::setCurrentFloor(int floor) {
    if (currentFloor_ != floor) {
        currentFloor_ = floor;
        ROS_INFO("StationModule: Current floor changed to %d", floor);
    }
}

void StationModule::updateStationPoseLabel(int stationId) {
    if (!stationPoseLabel_ || !mapManager_) return;

    Station* station = mapManager_->getStation(stationId);
    if (station) {
        double yaw = std::atan2(
            2.0 * (station->pose.orientation.w * station->pose.orientation.z +
                    station->pose.orientation.x * station->pose.orientation.y),
            (1.0 - 2.0 * (station->pose.orientation.y * station->pose.orientation.y +
                           station->pose.orientation.z * station->pose.orientation.z)));
        stationPoseLabel_->setText(QStringLiteral("X: %1, Y: %2, 朝向: %3°")
                                       .arg(station->pose.position.x, 6, 'f', 2)
                                       .arg(station->pose.position.y, 6, 'f', 2)
                                       .arg(yaw * 180.0 / M_PI, 6, 'f', 1));
        stationPoseLabel_->setStyleSheet(QStringLiteral("color: #00ff00; font-family: Consolas, monospace; font-size: 12px;"));
    } else {
        stationPoseLabel_->setText(QStringLiteral("未选择"));
        stationPoseLabel_->setStyleSheet(QStringLiteral("color: #aaaaaa; font-family: Consolas, monospace; font-size: 12px;"));
    }
}

QDialog* StationModule::getBatchAddDialog(QWidget* parent) {
    if (batchAddDialog_) {
        return batchAddDialog_;
    }

    // 使用 nullptr 作为 parent，这样对话框可以自由移动
    batchAddDialog_ = new QDialog(nullptr);
    batchAddDialog_->setWindowTitle(QStringLiteral("批量添加站点"));
    batchAddDialog_->setMinimumWidth(450);
    batchAddDialog_->setMinimumHeight(450);
    batchAddDialog_->setWindowFlags(batchAddDialog_->windowFlags() | Qt::Window);

    QVBoxLayout* mainLayout = new QVBoxLayout(batchAddDialog_);

    // 基准点设置
    QGroupBox* baseGroup = new QGroupBox(QStringLiteral("基准点设置"));
    QVBoxLayout* baseLayout = new QVBoxLayout(baseGroup);

    // 基准类型选择（使用单选按钮）
    QHBoxLayout* baseTypeLayout = new QHBoxLayout();
    QRadioButton* vehiclePoseRadio = new QRadioButton(QStringLiteral("以车辆当前位置为基准"));
    QRadioButton* stationRadio = new QRadioButton(QStringLiteral("以已有站点为基准"));
    vehiclePoseRadio->setChecked(true);
    baseTypeLayout->addWidget(vehiclePoseRadio);
    baseTypeLayout->addWidget(stationRadio);
    baseTypeLayout->addStretch();
    baseLayout->addLayout(baseTypeLayout);

    // 车辆位姿信息
    QHBoxLayout* vehicleInfoLayout = new QHBoxLayout();
    vehicleInfoLayout->addWidget(new QLabel(QStringLiteral("车辆位姿:")));
    vehiclePoseLabel_ = new QLabel(vehiclePose_.valid
                                        ? QStringLiteral("X: %1, Y: %2, Yaw: %3°")
                                              .arg(vehiclePose_.x, 6, 'f', 2)
                                              .arg(vehiclePose_.y, 6, 'f', 2)
                                              .arg(vehiclePose_.yaw * 180.0 / M_PI, 6, 'f', 1)
                                        : QStringLiteral("不可用（未订阅到 /current_pose）"));
    vehiclePoseLabel_->setStyleSheet(QStringLiteral("color: #00ff00; font-family: Consolas, monospace; font-size: 12px;"));
    vehicleInfoLayout->addWidget(vehiclePoseLabel_);
    vehicleInfoLayout->addStretch();
    baseLayout->addLayout(vehicleInfoLayout);

    // 站点选择（当选择"以站点为基准"时显示）
    QHBoxLayout* stationSelectLayout = new QHBoxLayout();
    stationSelectLayout->addWidget(new QLabel(QStringLiteral("选择站点:")));
    stationComboBox_ = new QComboBox();
    stationComboBox_->setMinimumWidth(200);
    stationSelectLayout->addWidget(stationComboBox_);
    stationSelectLayout->addStretch();
    baseLayout->addLayout(stationSelectLayout);

    // 选中站点的位姿显示
    QHBoxLayout* stationPoseLayout = new QHBoxLayout();
    stationPoseLayout->addWidget(new QLabel(QStringLiteral("站点位姿:")));
    stationPoseLabel_ = new QLabel(QStringLiteral("未选择"));
    stationPoseLabel_->setStyleSheet(QStringLiteral("color: #aaaaaa; font-family: Consolas, monospace; font-size: 12px;"));
    stationPoseLayout->addWidget(stationPoseLabel_);
    stationPoseLayout->addStretch();
    baseLayout->addLayout(stationPoseLayout);

    mainLayout->addWidget(baseGroup);

    // 批量参数设置
    QGroupBox* paramsGroup = new QGroupBox(QStringLiteral("批量添加参数"));
    QGridLayout* paramsLayout = new QGridLayout(paramsGroup);

    // 数量
    QLabel* countLabel = new QLabel(QStringLiteral("添加数量:"));
    countSpinBox_ = new QSpinBox();
    countSpinBox_->setRange(1, 100);
    countSpinBox_->setValue(5);
    countSpinBox_->setSuffix(QStringLiteral(" 个"));
    paramsLayout->addWidget(countLabel, 0, 0);
    paramsLayout->addWidget(countSpinBox_, 0, 1);

    // 间距
    QLabel* distanceLabel = new QLabel(QStringLiteral("站点间距:"));
    distanceSpinBox_ = new QDoubleSpinBox();
    distanceSpinBox_->setRange(0.1, 100.0);
    distanceSpinBox_->setValue(2.0);
    distanceSpinBox_->setSuffix(QStringLiteral(" 米"));
    distanceSpinBox_->setDecimals(1);
    paramsLayout->addWidget(distanceLabel, 1, 0);
    paramsLayout->addWidget(distanceSpinBox_, 1, 1);

    // 方向
    QLabel* directionLabel = new QLabel(QStringLiteral("添加方向:"));
    directionComboBox_ = new QComboBox();
    directionComboBox_->addItem(QStringLiteral("前进方向"), static_cast<int>(EStationAddDirection::FORWARD));
    directionComboBox_->addItem(QStringLiteral("后退方向"), static_cast<int>(EStationAddDirection::BACKWARD));
    directionComboBox_->addItem(QStringLiteral("左侧"), static_cast<int>(EStationAddDirection::LEFT));
    directionComboBox_->addItem(QStringLiteral("右侧"), static_cast<int>(EStationAddDirection::RIGHT));
    directionComboBox_->addItem(QStringLiteral("左前方"), static_cast<int>(EStationAddDirection::FORWARD_LEFT));
    directionComboBox_->addItem(QStringLiteral("右前方"), static_cast<int>(EStationAddDirection::FORWARD_RIGHT));
    directionComboBox_->addItem(QStringLiteral("左后方"), static_cast<int>(EStationAddDirection::BACKWARD_LEFT));
    directionComboBox_->addItem(QStringLiteral("右后方"), static_cast<int>(EStationAddDirection::BACKWARD_RIGHT));
    directionComboBox_->addItem(QStringLiteral("自定义角度"), static_cast<int>(EStationAddDirection::CUSTOM_ANGLE));
    paramsLayout->addWidget(directionLabel, 2, 0);
    paramsLayout->addWidget(directionComboBox_, 2, 1);

    // 自定义角度
    QLabel* angleLabel = new QLabel(QStringLiteral("自定义角度:"));
    customAngleSpinBox_ = new QDoubleSpinBox();
    customAngleSpinBox_->setRange(-180, 180);
    customAngleSpinBox_->setValue(0);
    customAngleSpinBox_->setSuffix(QStringLiteral(" °"));
    customAngleSpinBox_->setDecimals(1);
    customAngleSpinBox_->setEnabled(false);
    paramsLayout->addWidget(angleLabel, 3, 0);
    paramsLayout->addWidget(customAngleSpinBox_, 3, 1);

    // 对齐选项
    alignWithStationCheckBox_ = new QCheckBox(QStringLiteral("新站点与基准点朝向对齐"));
    alignWithStationCheckBox_->setChecked(false);
    paramsLayout->addWidget(alignWithStationCheckBox_, 4, 0, 1, 2);

    mainLayout->addWidget(paramsGroup);

    // 预览区域
    QGroupBox* previewGroup = new QGroupBox(QStringLiteral("位置预览"));
    QVBoxLayout* previewLayout = new QVBoxLayout(previewGroup);

    // 启用预览复选框
    enablePreviewCheckBox_ = new QCheckBox(QStringLiteral("在地图上显示虚拟站点预览"));
    enablePreviewCheckBox_->setChecked(false);
    previewLayout->addWidget(enablePreviewCheckBox_);

    previewLabel_ = new QLabel();
    previewLabel_->setStyleSheet(QStringLiteral(
        "font-family: Consolas, monospace; font-size: 11px; "
        "color: #aaaaaa; background: #2a2a2a; padding: 8px;"));
    previewLabel_->setWordWrap(true);
    previewLayout->addWidget(previewLabel_);

    mainLayout->addWidget(previewGroup);

    // 按钮
    QDialogButtonBox* buttonBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    mainLayout->addWidget(buttonBox);

    // 信号连接
    connect(buttonBox, &QDialogButtonBox::accepted, this, &StationModule::onBatchAddConfirmed);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &StationModule::onBatchAddCancelled);

    // 【调试】添加日志
    connect(enablePreviewCheckBox_, &QCheckBox::toggled, this, [this](bool checked) {
        previewEnabled_ = checked;
        ROS_INFO("previewEnabled_ set to: %d", (int)previewEnabled_);
        if (checked) {
            updatePreviewMarkers();
            // 【修复】启动 1Hz 周期性更新定时器，确保车辆位姿变化时预览也会更新
            previewPeriodicTimer_->start();
            ROS_INFO("previewPeriodicTimer_ started");
        } else {
            clearPreviewMarkers();
            // 【修复】停止周期性更新定时器
            previewPeriodicTimer_->stop();
            ROS_INFO("previewPeriodicTimer_ stopped");
        }
    });

    // 【修复】1Hz 周期性更新：确保当参数或位姿变化时，预览会定期刷新
    connect(previewPeriodicTimer_, &QTimer::timeout, this, [this]() {
        if (previewEnabled_ && batchAddDialog_ && batchAddDialog_->isVisible()) {
            // 【修复】直接调用 updatePreviewMarkers()，而不是通过信号链
            updatePreview();
            updatePreviewMarkers();
        }
    });

    // 车辆位姿更新时触发预览更新（使用定时器节流，避免频繁更新）
    // 【优化】使用更强的防抖机制：500ms 间隔，最多每秒更新 2 次
    connect(this, &StationModule::requestPreviewUpdate, this, [this]() {
        // 立即停止之前的定时器，确保下次更新不会提前触发
        previewUpdateTimer_->stop();
        // 设置 500ms 延迟，大幅降低更新频率
        previewUpdateTimer_->start(500);
    });
    connect(previewUpdateTimer_, &QTimer::timeout, this, [this]() {
        // 定时器触发时再次检查是否应该更新
        if (previewEnabled_) {
            updatePreviewMarkers();
        }
    });

    // 参数变化时更新预览（使用防抖避免频繁更新）
    // 使用 lambda 包装，添加防抖逻辑
    QTimer* previewDebounceTimer = new QTimer(this);
    previewDebounceTimer->setSingleShot(true);
    previewDebounceTimer->setInterval(200);  // 200ms 防抖

    auto schedulePreviewUpdate = [this, previewDebounceTimer]() {
        previewDebounceTimer->stop();
        previewDebounceTimer->start();
    };

    connect(countSpinBox_, QOverload<int>::of(&QSpinBox::valueChanged), this, schedulePreviewUpdate);
    connect(distanceSpinBox_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, schedulePreviewUpdate);
    connect(directionComboBox_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, schedulePreviewUpdate);
    connect(customAngleSpinBox_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, schedulePreviewUpdate);
    connect(alignWithStationCheckBox_, &QCheckBox::toggled, this, schedulePreviewUpdate);

    // 【修复】参数变化时也需要触发 requestPreviewUpdate 以更新 RViz 标记
    // 同时更新文本预览和 RViz 标记
    connect(previewDebounceTimer, &QTimer::timeout, this, [this]() {
        ROS_INFO("previewDebounceTimer timeout triggered");
        // 【修复】直接调用 updatePreview() 和 updatePreviewMarkers()，而不是通过信号链
        updatePreview();
        if (previewEnabled_) {
            updatePreviewMarkers();
        }
    });

    // 基准类型切换时控制控件显示和预览更新
    connect(vehiclePoseRadio, &QRadioButton::toggled, this, [this, stationSelectLayout, stationPoseLayout](bool checked) {
        // 显示/隐藏站点相关控件
        stationSelectLayout->setEnabled(!checked);
        stationPoseLayout->setEnabled(!checked);
        // 更新基准类型追踪变量
        useVehiclePoseAsBase_ = checked;
        // 通过防抖定时器触发预览更新
        Q_EMIT requestPreviewUpdate();
    });

    // 站点选择变化时更新位姿显示和预览
    connect(stationComboBox_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index < 0) return;
        int stationId = stationComboBox_->itemData(index).toInt();
        updateStationPoseLabel(stationId);
        // 通过防抖定时器触发预览更新
        Q_EMIT requestPreviewUpdate();
    });

    // 方向变化时控制自定义角度控件
    connect(directionComboBox_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            [this](int index) {
                bool isCustom = (index == static_cast<int>(EStationAddDirection::CUSTOM_ANGLE));
                customAngleSpinBox_->setEnabled(isCustom);
            });

    // 初始化站点列表
    refreshStationList();

    // 初始化车辆位姿显示
    onUpdateVehiclePoseLabel(vehiclePose_);

    // 车辆位姿更新时刷新UI显示和预览（使用防抖避免频繁更新）
    connect(this, &StationModule::vehiclePoseUpdated, this, [this](const VehiclePoseInfo& pose) {
        onUpdateVehiclePoseLabel(pose);
        // 同时更新预览（如果对话框已显示），但使用防抖定时器
        if (batchAddDialog_ && batchAddDialog_->isVisible()) {
            // 只触发 requestPreviewUpdate，让它通过防抖定时器处理
            // 这样可以避免频繁调用 updatePreview()
            Q_EMIT requestPreviewUpdate();
        }
    });

    // 初始预览
    updatePreview();

    // 初始居中显示
    if (parent) {
        QPoint centerPos = parent->mapToGlobal(parent->rect().center());
        batchAddDialog_->move(centerPos.x() - batchAddDialog_->width() / 2,
                              centerPos.y() - batchAddDialog_->height() / 2);
    }

    // 安装事件过滤器，捕获窗口关闭事件（点击叉叉按钮）
    batchAddDialog_->installEventFilter(this);

    return batchAddDialog_;
}

bool StationModule::eventFilter(QObject* watched, QEvent* event) {
    // 处理对话框关闭事件（点击叉叉按钮）
    if (watched == batchAddDialog_ && event->type() == QEvent::Close) {
        // 【优化】先停止定时器，防止关闭后定时器还在触发预览更新
        previewUpdateTimer_->stop();
        previewPeriodicTimer_->stop();  // 【修复】停止周期性更新定时器

        // 清除预览标记
        clearPreviewMarkers();
        previewEnabled_ = false;
        if (enablePreviewCheckBox_) {
            enablePreviewCheckBox_->setChecked(false);
        }
        return false;  // 不拦截，让窗口正常关闭
    }
    return QObject::eventFilter(watched, event);
}

void StationModule::onBatchAddConfirmed() {
    if (!batchAddDialog_) return;

    // 【优化】先停止定时器，防止确认后定时器还在触发预览更新
    previewUpdateTimer_->stop();
    previewPeriodicTimer_->stop();  // 【修复】停止周期性更新定时器

    // 清除预览标记
    clearPreviewMarkers();
    previewEnabled_ = false;
    if (enablePreviewCheckBox_) {
        enablePreviewCheckBox_->setChecked(false);
    }

    // 收集参数
    batchAddParams_.count = countSpinBox_->value();
    batchAddParams_.distance = distanceSpinBox_->value();
    batchAddParams_.direction = static_cast<EStationAddDirection>(directionComboBox_->currentData().toInt());
    batchAddParams_.customAngle = customAngleSpinBox_->value() * M_PI / 180.0;
    batchAddParams_.alignWithVehicle = alignWithStationCheckBox_->isChecked();

    // 获取基准类型 - 使用 useVehiclePoseAsBase_ 变量直接判断
    if (!useVehiclePoseAsBase_ && stationComboBox_ && stationComboBox_->currentIndex() >= 0) {
        batchAddParams_.baseType = EStationAddBaseType::SELECTED_STATION;
        batchAddParams_.baseStationId = stationComboBox_->currentData().toInt();
        // 获取选中站点的朝向
        if (mapManager_) {
            Station* baseStation = mapManager_->getStation(batchAddParams_.baseStationId);
            if (baseStation) {
                batchAddParams_.baseStationYaw = std::atan2(
                    2.0 * (baseStation->pose.orientation.w * baseStation->pose.orientation.z +
                            baseStation->pose.orientation.x * baseStation->pose.orientation.y),
                    (1.0 - 2.0 * (baseStation->pose.orientation.y * baseStation->pose.orientation.y +
                                   baseStation->pose.orientation.z * baseStation->pose.orientation.z)));
            }
        }
    } else {
        batchAddParams_.baseType = EStationAddBaseType::VEHICLE_POSE;
        batchAddParams_.baseStationId = -1;
        batchAddParams_.baseStationYaw = 0.0;
    }

    // 关闭对话框前清除预览
    clearPreviewMarkers();

    // 关闭预览复选框
    previewEnabled_ = false;
    if (enablePreviewCheckBox_) {
        enablePreviewCheckBox_->setChecked(false);
    }

    // 执行批量添加
    batchAddStations(batchAddDialog_, currentFloor_, batchAddParams_);

    // 关闭窗口
    batchAddDialog_->close();
}

void StationModule::onBatchAddCancelled() {
    // 【优化】先停止定时器，防止取消后定时器还在触发预览更新
    previewUpdateTimer_->stop();
    previewPeriodicTimer_->stop();  // 【修复】停止周期性更新定时器

    // 清除预览
    clearPreviewMarkers();

    // 关闭预览复选框
    previewEnabled_ = false;
    if (enablePreviewCheckBox_) {
        enablePreviewCheckBox_->setChecked(false);
    }

    if (batchAddDialog_) {
        batchAddDialog_->close();
    }
}

std::vector<int> StationModule::batchAddStations(QWidget* parent, int floor, const BatchAddParams& params) {
    if (!mapManager_) {
        return {};
    }

    std::vector<std::tuple<double, double, double, double, double, double, double>> positions;

    // 确定基准点 - 支持四元数和z轴
    double baseX = 0.0, baseY = 0.0, baseYaw = 0.0;
    double baseQx = 0.0, baseQy = 0.0, baseQz = 0.0, baseQw = 1.0;
    double baseZ = 0.0;
    bool useBaseYaw = false;

    if (params.baseType == EStationAddBaseType::SELECTED_STATION && params.baseStationId >= 0) {
        Station* baseStation = mapManager_->getStation(params.baseStationId);
        if (baseStation) {
            baseX = baseStation->pose.position.x;
            baseY = baseStation->pose.position.y;
            baseZ = baseStation->pose.position.z;
            baseQx = baseStation->pose.orientation.x;
            baseQy = baseStation->pose.orientation.y;
            baseQz = baseStation->pose.orientation.z;
            baseQw = baseStation->pose.orientation.w;
            baseYaw = params.baseStationYaw;
            useBaseYaw = true;
            ROS_INFO("StationModule: Using station %d as base: (%.2f, %.2f, %.2f), yaw=%.1f deg",
                     params.baseStationId, baseX, baseY, baseZ, baseYaw * 180.0 / M_PI);
        }
    } else if (vehiclePose_.valid) {
        baseX = vehiclePose_.x;
        baseY = vehiclePose_.y;
        baseZ = vehiclePose_.z;
        baseQx = vehiclePose_.qx;
        baseQy = vehiclePose_.qy;
        baseQz = vehiclePose_.qz;
        baseQw = vehiclePose_.qw;
        baseYaw = vehiclePose_.yaw;
        useBaseYaw = true;
    }

    // 计算每个站点的位置 - 使用7元素元组 (x, y, z, qx, qy, qz, qw)
    for (int i = 0; i < params.count; ++i) {
        double stepDistance = params.distance * (i + 1);
        auto [x, y, z, qx, qy, qz, qw] = calculatePositionWithQuaternion(
            baseX, baseY, baseYaw, baseQx, baseQy, baseQz, baseQw, baseZ,
            params.direction, stepDistance, params.customAngle, params.alignWithVehicle);

        positions.emplace_back(x, y, z, qx, qy, qz, qw);
    }

    // 使用命令模式执行批量添加
    if (operationManager_) {
        auto cmd = std::make_unique<BatchAddStationsCommand>(mapManager_, floor, positions);
        std::vector<int> stationIds = cmd->getStationIds();
        operationManager_->execute(std::move(cmd));
        emit batchAddCompleted(stationIds, params.count);
        return stationIds;
    } else {
        // 备用方案：直接添加
        std::vector<int> stationIds;
        for (const auto& [x, y, z, qx, qy, qz, qw] : positions) {
            int id = mapManager_->addStation(floor, x, y, z, qx, qy, qz, qw);
            stationIds.push_back(id);
        }
        emit batchAddCompleted(stationIds, params.count);
        return stationIds;
    }
}

} // namespace forklift_nav







