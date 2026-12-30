/**
 * @file property_panel.cpp
 * @brief 属性面板组件实现
 */
#include "forklift_nav_deploy/ui/property_panel.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/ui/operation_command.h"
#include "forklift_nav_deploy/core/enums.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QGroupBox>
#include <QPushButton>

namespace forklift_nav {

PropertyPanel::PropertyPanel(QWidget* parent)
    : QWidget(parent)
    , mapManager_(nullptr)
    , operationManager_(nullptr)
    , currentStationId_(-1)
{
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(4, 4, 4, 4);
    
    // 基本属性组
    QGroupBox* basicGroup = new QGroupBox("基本属性", this);
    QGridLayout* basicLayout = new QGridLayout(basicGroup);
    
    basicLayout->addWidget(new QLabel("ID:", this), 0, 0);
    idLabel_ = new QLabel("-", this);
    basicLayout->addWidget(idLabel_, 0, 1);
    
    basicLayout->addWidget(new QLabel("楼层:", this), 1, 0);
    floorSpin_ = new QSpinBox(this);
    floorSpin_->setMinimum(1);
    floorSpin_->setMaximum(100);
    basicLayout->addWidget(floorSpin_, 1, 1);
    connect(floorSpin_, QOverload<int>::of(&QSpinBox::valueChanged), this, &PropertyPanel::onFloorChanged);
    
    basicLayout->addWidget(new QLabel("X:", this), 2, 0);
    posXSpin_ = new QDoubleSpinBox(this);
    posXSpin_->setRange(-10000, 10000);
    posXSpin_->setDecimals(3);
    basicLayout->addWidget(posXSpin_, 2, 1);
    connect(posXSpin_, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::onPoseChanged);
    
    basicLayout->addWidget(new QLabel("Y:", this), 3, 0);
    posYSpin_ = new QDoubleSpinBox(this);
    posYSpin_->setRange(-10000, 10000);
    posYSpin_->setDecimals(3);
    basicLayout->addWidget(posYSpin_, 3, 1);
    connect(posYSpin_, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::onPoseChanged);
    
    basicLayout->addWidget(new QLabel("Z:", this), 4, 0);
    posZSpin_ = new QDoubleSpinBox(this);
    posZSpin_->setRange(-10000, 10000);
    posZSpin_->setDecimals(3);
    basicLayout->addWidget(posZSpin_, 4, 1);
    connect(posZSpin_, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::onPoseChanged);
    
    basicLayout->addWidget(new QLabel("方向(Yaw):", this), 5, 0);
    yawSpin_ = new QDoubleSpinBox(this);
    yawSpin_->setRange(-180, 180);
    yawSpin_->setDecimals(2);
    basicLayout->addWidget(yawSpin_, 5, 1);
    connect(yawSpin_, &QDoubleSpinBox::editingFinished, this, &PropertyPanel::onPoseChanged);
    
    mainLayout->addWidget(basicGroup);
    
    // 路线属性组
    QGroupBox* pathGroup = new QGroupBox("路线", this);
    QVBoxLayout* pathLayout = new QVBoxLayout(pathGroup);
    
    pathListWidget_ = new QListWidget(this);
    pathLayout->addWidget(pathListWidget_);
    connect(pathListWidget_, &QListWidget::itemDoubleClicked, this, &PropertyPanel::onPathEdited);
    
    QHBoxLayout* pathBtnLayout = new QHBoxLayout();
    QPushButton* addPathBtn = new QPushButton("添加", this);
    connect(addPathBtn, &QPushButton::clicked, this, &PropertyPanel::onPathAdded);
    pathBtnLayout->addWidget(addPathBtn);
    
    QPushButton* removePathBtn = new QPushButton("删除", this);
    connect(removePathBtn, &QPushButton::clicked, this, &PropertyPanel::onPathRemoved);
    pathBtnLayout->addWidget(removePathBtn);
    pathLayout->addLayout(pathBtnLayout);
    
    mainLayout->addWidget(pathGroup);
    
    // 动作属性组
    QGroupBox* actionGroup = new QGroupBox("动作", this);
    QVBoxLayout* actionLayout = new QVBoxLayout(actionGroup);
    
    actionListWidget_ = new QListWidget(this);
    actionLayout->addWidget(actionListWidget_);
    
    QHBoxLayout* actionBtnLayout = new QHBoxLayout();
    QPushButton* addActionBtn = new QPushButton("添加", this);
    connect(addActionBtn, &QPushButton::clicked, this, &PropertyPanel::onActionAdded);
    actionBtnLayout->addWidget(addActionBtn);
    
    QPushButton* removeActionBtn = new QPushButton("删除", this);
    connect(removeActionBtn, &QPushButton::clicked, this, &PropertyPanel::onActionRemoved);
    actionBtnLayout->addWidget(removeActionBtn);
    actionLayout->addLayout(actionBtnLayout);
    
    mainLayout->addWidget(actionGroup);
    
    // 特殊配置组
    QGroupBox* specialGroup = new QGroupBox("特殊配置", this);
    QVBoxLayout* specialLayout = new QVBoxLayout(specialGroup);
    
    isChargeCheck_ = new QCheckBox("充电站", this);
    connect(isChargeCheck_, &QCheckBox::toggled, this, &PropertyPanel::onChargeToggled);
    specialLayout->addWidget(isChargeCheck_);
    
    chargeIpEdit_ = new QLineEdit(this);
    chargeIpEdit_->setPlaceholderText("充电桩IP");
    chargeIpEdit_->setEnabled(false);
    specialLayout->addWidget(chargeIpEdit_);
    
    isCarportCheck_ = new QCheckBox("库位点", this);
    connect(isCarportCheck_, &QCheckBox::toggled, this, &PropertyPanel::onCarportToggled);
    specialLayout->addWidget(isCarportCheck_);
    
    isDetectCheck_ = new QCheckBox("识别点", this);
    connect(isDetectCheck_, &QCheckBox::toggled, this, &PropertyPanel::onDetectToggled);
    specialLayout->addWidget(isDetectCheck_);
    
    isConnectCheck_ = new QCheckBox("对接点", this);
    connect(isConnectCheck_, &QCheckBox::toggled, this, &PropertyPanel::onConnectToggled);
    specialLayout->addWidget(isConnectCheck_);
    
    isStopCheck_ = new QCheckBox("停止点", this);
    connect(isStopCheck_, &QCheckBox::toggled, this, &PropertyPanel::onStopToggled);
    specialLayout->addWidget(isStopCheck_);
    
    isWaitCheck_ = new QCheckBox("等待点", this);
    connect(isWaitCheck_, &QCheckBox::toggled, this, &PropertyPanel::onWaitToggled);
    specialLayout->addWidget(isWaitCheck_);
    
    mainLayout->addWidget(specialGroup);
    
    mainLayout->addStretch();
}

void PropertyPanel::setMapManager(MapManager* manager) {
    mapManager_ = manager;
    if (mapManager_) {
        connect(mapManager_, &MapManager::dataChanged, this, &PropertyPanel::updateStationDisplay);
    }
}

void PropertyPanel::setOperationManager(OperationManager* manager) {
    operationManager_ = manager;
}

void PropertyPanel::setStation(int stationId) {
    currentStationId_ = stationId;
    updateStationDisplay();
}

void PropertyPanel::clear() {
    currentStationId_ = -1;
    idLabel_->setText("-");
    floorSpin_->setValue(1);
    posXSpin_->setValue(0);
    posYSpin_->setValue(0);
    posZSpin_->setValue(0);
    yawSpin_->setValue(0);
    pathListWidget_->clear();
    actionListWidget_->clear();
    
    isChargeCheck_->setChecked(false);
    isCarportCheck_->setChecked(false);
    isDetectCheck_->setChecked(false);
    isConnectCheck_->setChecked(false);
    isStopCheck_->setChecked(false);
    isWaitCheck_->setChecked(false);
}

void PropertyPanel::updateReferences(int oldId, int newId) {
    Q_UNUSED(oldId);
    Q_UNUSED(newId);
    updateStationDisplay();
}

void PropertyPanel::updateStationDisplay() {
    if (currentStationId_ < 0 || !mapManager_) {
        clear();
        return;
    }
    
    auto station = mapManager_->getStation(currentStationId_);
    if (!station) {
        clear();
        return;
    }
    
    // 基本属性
    idLabel_->setText(QString::number(station->id));
    floorSpin_->setValue(station->floor);
    
    posXSpin_->setValue(station->pose.position.x);
    posYSpin_->setValue(station->pose.position.y);
    posZSpin_->setValue(station->pose.position.z);
    
    // 计算 Yaw (绕Z轴旋转) - 使用标准四元数转欧拉角公式
    double qx = station->pose.orientation.x;
    double qy = station->pose.orientation.y;
    double qz = station->pose.orientation.z;
    double qw = station->pose.orientation.w;
    double yaw = atan2(2.0 * (qw * qz + qx * qy), 1.0 - 2.0 * (qy * qy + qz * qz));
    yawSpin_->setValue(yaw * 180.0 / M_PI);
    
    // 路线列表
    updatePathList();
    
    // 动作列表
    updateActionList();
    
    // 特殊配置
    isChargeCheck_->setChecked(station->charge != nullptr);
    isCarportCheck_->setChecked(station->carport != nullptr);
    isDetectCheck_->setChecked(station->detect != nullptr);
    isConnectCheck_->setChecked(station->connect != nullptr);
    isStopCheck_->setChecked(station->stop != nullptr);
    isWaitCheck_->setChecked(station->wait != nullptr);
}

void PropertyPanel::updatePathList() {
    pathListWidget_->clear();
    
    if (!mapManager_ || currentStationId_ < 0) return;
    
    auto station = mapManager_->getStation(currentStationId_);
    if (!station) return;
    
    for (const auto& path : station->outgoingPaths) {
        QString text = QString("→ %1 [%2] %3km/h")
            .arg(path.toStationId)
            .arg(QString::fromStdString(EnumHelper::pathTypeToString(path.type)))
            .arg(path.speed, 0, 'f', 1);
        pathListWidget_->addItem(text);
    }
}

void PropertyPanel::updateActionList() {
    actionListWidget_->clear();
    
    if (!mapManager_ || currentStationId_ < 0) return;
    
    auto station = mapManager_->getStation(currentStationId_);
    if (!station) return;
    
    for (size_t i = 0; i < station->actions.size(); ++i) {
        const auto& action = station->actions[i];
        QString text = QString("%1: %2 %3m")
            .arg(i)
            .arg(QString::fromStdString(EnumHelper::actionTypeToString(action.type)))
            .arg(action.param, 0, 'f', 2);
        actionListWidget_->addItem(text);
    }
}

void PropertyPanel::onPoseChanged() {
    if (!mapManager_ || currentStationId_ < 0) return;

    double yawRad = yawSpin_->value() * M_PI / 180.0;
    double halfYaw = yawRad / 2.0;

    geometry_msgs::Pose newPose;
    newPose.position.x = posXSpin_->value();
    newPose.position.y = posYSpin_->value();
    newPose.position.z = posZSpin_->value();
    newPose.orientation.x = 0;
    newPose.orientation.y = 0;
    newPose.orientation.z = sin(halfYaw);
    newPose.orientation.w = cos(halfYaw);

    // 使用 OperationManager 执行修改（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_) {
        operationManager_->execute(
            std::make_unique<ModifyStationCommand>(mapManager_, currentStationId_, newPose));
    }
}

void PropertyPanel::onFloorChanged(int floor) {
    if (!mapManager_ || currentStationId_ < 0) return;
    mapManager_->setStationFloor(currentStationId_, floor);
    // 注意：楼层修改暂不使用 OperationManager（涉及 ID 压缩等复杂逻辑）
}

void PropertyPanel::onPathAdded() {
    // TODO: 弹出对话框选择目标站点和属性
}

void PropertyPanel::onPathRemoved() {
    auto items = pathListWidget_->selectedItems();
    if (items.isEmpty()) return;

    // TODO: 实现删除路线
}

void PropertyPanel::onPathEdited(QListWidgetItem* item) {
    Q_UNUSED(item);
    // TODO: 弹出对话框编辑路线属性
}

void PropertyPanel::onActionAdded() {
    // TODO: 弹出对话框添加动作
}

void PropertyPanel::onActionRemoved() {
    auto items = actionListWidget_->selectedItems();
    if (items.isEmpty()) return;

    int row = actionListWidget_->row(items[0]);

    // 使用 OperationManager 执行修改（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_) {
        operationManager_->execute(
            std::make_unique<ModifyStationAttributeCommand>(
                mapManager_, currentStationId_,
                ModifyStationAttributeCommand::EAttributeType::ACTION_REMOVE,
                row));
    }
}

void PropertyPanel::onChargeToggled(bool checked) {
    if (!mapManager_ || currentStationId_ < 0) return;

    // 使用 OperationManager 执行修改（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_) {
        auto type = checked ? ModifyStationAttributeCommand::EAttributeType::CHARGE_ADD
                           : ModifyStationAttributeCommand::EAttributeType::CHARGE_REMOVE;
        operationManager_->execute(
            std::make_unique<ModifyStationAttributeCommand>(mapManager_, currentStationId_, type));
    }
}

void PropertyPanel::onCarportToggled(bool checked) {
    if (!mapManager_ || currentStationId_ < 0) return;

    // 使用 OperationManager 执行修改（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_) {
        auto type = checked ? ModifyStationAttributeCommand::EAttributeType::CARPORT_ADD
                           : ModifyStationAttributeCommand::EAttributeType::CARPORT_REMOVE;
        operationManager_->execute(
            std::make_unique<ModifyStationAttributeCommand>(mapManager_, currentStationId_, type));
    }
}

void PropertyPanel::onDetectToggled(bool checked) {
    if (!mapManager_ || currentStationId_ < 0) return;

    // 使用 OperationManager 执行修改（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_) {
        auto type = checked ? ModifyStationAttributeCommand::EAttributeType::DETECT_ADD
                           : ModifyStationAttributeCommand::EAttributeType::DETECT_REMOVE;
        operationManager_->execute(
            std::make_unique<ModifyStationAttributeCommand>(mapManager_, currentStationId_, type));
    }
}

void PropertyPanel::onConnectToggled(bool checked) {
    if (!mapManager_ || currentStationId_ < 0) return;

    // 使用 OperationManager 执行修改（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_) {
        auto type = checked ? ModifyStationAttributeCommand::EAttributeType::CONNECT_ADD
                           : ModifyStationAttributeCommand::EAttributeType::CONNECT_REMOVE;
        operationManager_->execute(
            std::make_unique<ModifyStationAttributeCommand>(mapManager_, currentStationId_, type));
    }
}

void PropertyPanel::onStopToggled(bool checked) {
    if (!mapManager_ || currentStationId_ < 0) return;

    // 使用 OperationManager 执行修改（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_) {
        auto type = checked ? ModifyStationAttributeCommand::EAttributeType::STOP_ADD
                           : ModifyStationAttributeCommand::EAttributeType::STOP_REMOVE;
        operationManager_->execute(
            std::make_unique<ModifyStationAttributeCommand>(mapManager_, currentStationId_, type));
    }
}

void PropertyPanel::onWaitToggled(bool checked) {
    if (!mapManager_ || currentStationId_ < 0) return;

    // 使用 OperationManager 执行修改（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_) {
        auto type = checked ? ModifyStationAttributeCommand::EAttributeType::WAIT_ADD
                           : ModifyStationAttributeCommand::EAttributeType::WAIT_REMOVE;
        operationManager_->execute(
            std::make_unique<ModifyStationAttributeCommand>(mapManager_, currentStationId_, type));
    }
}

} // namespace forklift_nav
