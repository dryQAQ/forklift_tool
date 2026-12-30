/**
 * @file station_dialogs.cpp
 * @brief 站点对话框模块实现
 */
#include "forklift_nav_deploy/ui/dialogs/station_dialogs.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/ui/operation_command.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/core/station.h"
#include "forklift_nav_deploy/core/enums.h"
#include "forklift_nav_deploy/utils/logger.h"

#include <ros/ros.h>
#include <cmath>
#include <algorithm>
#include <set>

namespace forklift_nav {

StationDialogs::StationDialogs(QObject* parent)
    : QObject(parent),
      mapManager_(nullptr),
      operationManager_(nullptr) {
}

StationDialogs::~StationDialogs() = default;

void StationDialogs::setMapManager(MapManager* manager) {
    mapManager_ = manager;
}

void StationDialogs::setOperationManager(OperationManager* manager) {
    operationManager_ = manager;
}

Station* StationDialogs::getStationById(int stationId) const {
    if (!mapManager_) return nullptr;
    return mapManager_->getStation(stationId);
}

// ==================== 统一通知方法 ====================

void StationDialogs::notifyStationEdit(int stationId, const QString& description) {
    mapManager_->notifyStationPropertyChanged(stationId);
    emit stationEditCompleted(StationEditLogInfo(stationId, description));
}

void StationDialogs::notifyStationEdit(int stationId, const QString& description, int relatedId) {
    mapManager_->notifyStationPropertyChanged(stationId);
    emit stationEditCompleted(StationEditLogInfo(stationId, description, relatedId));
}

void StationDialogs::notifyStationEdit(int stationId, const QString& description, int oldValue, int newValue) {
    mapManager_->notifyStationPropertyChanged(stationId);
    emit stationEditCompleted(StationEditLogInfo(stationId, description, oldValue, newValue));
}

// 辅助方法：生成属性名称字符串
static QString getAttributeNameFromDescription(const QString& description) {
    if (description.contains(QStringLiteral("充电"))) return QStringLiteral("充电属性");
    if (description.contains(QStringLiteral("识别"))) return QStringLiteral("识别属性");
    if (description.contains(QStringLiteral("对接"))) return QStringLiteral("对接属性");
    if (description.contains(QStringLiteral("停止"))) return QStringLiteral("停止属性");
    if (description.contains(QStringLiteral("等待"))) return QStringLiteral("等待属性");
    if (description.contains(QStringLiteral("库位"))) return QStringLiteral("库位属性");
    if (description.contains(QStringLiteral("位姿"))) return QStringLiteral("位姿");
    if (description.contains(QStringLiteral("楼层"))) return QStringLiteral("楼层");
    if (description.contains(QStringLiteral("区域"))) return QStringLiteral("区域属性");
    return QStringLiteral("属性");
}

// 辅助方法：判断是否为删除操作
static bool isDeleteOperation(const QString& description) {
    return description.contains(QStringLiteral("删除")) || description.contains(QStringLiteral("移除"));
}

// 辅助方法：判断是否为增加操作
static bool isAddOperation(const QString& description) {
    return description.contains(QStringLiteral("添加")) ||
           description.contains(QStringLiteral("配置")) ||
           description.contains(QStringLiteral("新建"));
}

// ==================== 公共对话框接口 ====================

void StationDialogs::showPoseEditDialog(QWidget* parent, int stationId) {
    Station* station = getStationById(stationId);
    if (!station) return;
    createPoseEditDialog(parent, station, stationId);
}

void StationDialogs::showFloorEditDialog(QWidget* parent, int stationId) {
    Station* station = getStationById(stationId);
    if (!station) return;
    createFloorEditDialog(parent, station, stationId);
}

void StationDialogs::showChargeConfigDialog(QWidget* parent, int stationId) {
    Station* station = getStationById(stationId);
    if (!station) return;
    createChargeConfigDialog(parent, station, stationId);
}

void StationDialogs::showDetectConfigDialog(QWidget* parent, int stationId) {
    Station* station = getStationById(stationId);
    if (!station) return;
    createDetectConfigDialog(parent, station, stationId);
}

void StationDialogs::showConnectConfigDialog(QWidget* parent, int stationId) {
    Station* station = getStationById(stationId);
    if (!station) return;
    createConnectConfigDialog(parent, station, stationId);
}

void StationDialogs::showStopConfigDialog(QWidget* parent, int stationId) {
    Station* station = getStationById(stationId);
    if (!station) return;
    createStopConfigDialog(parent, station, stationId);
}

void StationDialogs::showWaitConfigDialog(QWidget* parent, int stationId) {
    Station* station = getStationById(stationId);
    if (!station) return;
    createWaitConfigDialog(parent, station, stationId);
}

void StationDialogs::showCarportConfigDialog(QWidget* parent, int stationId) {
    Station* station = getStationById(stationId);
    if (!station) return;
    // 修改模式：已有库位属性时按“修改”处理，否则按“添加”处理
    createCarportConfigDialog(parent, {stationId}, station->carport != nullptr);
}

void StationDialogs::showNewRegionAndAddDialog(QWidget* parent, int stationId) {
    createNewRegionDialog(parent, stationId);
}

// ==================== 位姿编辑对话框 ====================

void StationDialogs::createPoseEditDialog(QWidget* parent, Station* station, int stationId) {
    QDialog dialog(parent);
    dialog.setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    dialog.setWindowTitle(QStringLiteral("修改 Pose - 站点 %1").arg(stationId));
    dialog.setMinimumSize(400, 500);

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    QGridLayout* grid = new QGridLayout();

    QLabel* xLabel = new QLabel(QStringLiteral("X:"), &dialog);
    QLineEdit* xEdit = new QLineEdit(QString::number(station->pose.position.x, 'f', 3), &dialog);
    grid->addWidget(xLabel, 0, 0);
    grid->addWidget(xEdit, 0, 1);

    QLabel* yLabel = new QLabel(QStringLiteral("Y:"), &dialog);
    QLineEdit* yEdit = new QLineEdit(QString::number(station->pose.position.y, 'f', 3), &dialog);
    grid->addWidget(yLabel, 1, 0);
    grid->addWidget(yEdit, 1, 1);

    QLabel* zLabel = new QLabel(QStringLiteral("Z:"), &dialog);
    QLineEdit* zEdit = new QLineEdit(QString::number(station->pose.position.z, 'f', 3), &dialog);
    grid->addWidget(zLabel, 2, 0);
    grid->addWidget(zEdit, 2, 1);

    double yaw = std::atan2(2.0 * (station->pose.orientation.w * station->pose.orientation.z),
                            (1 - 2 * (station->pose.orientation.y * station->pose.orientation.y + station->pose.orientation.z * station->pose.orientation.z)));
    double pitch = std::asin(2.0 * (station->pose.orientation.w * station->pose.orientation.y - station->pose.orientation.z * station->pose.orientation.x));
    double roll = std::atan2(2.0 * (station->pose.orientation.w * station->pose.orientation.x + station->pose.orientation.y * station->pose.orientation.z),
                              (1 - 2 * (station->pose.orientation.x * station->pose.orientation.x + station->pose.orientation.y * station->pose.orientation.y)));

    double yawDeg = yaw * 180.0 / M_PI;
    double pitchDeg = pitch * 180.0 / M_PI;
    double rollDeg = roll * 180.0 / M_PI;

    QLabel* orientationLabel = new QLabel(QStringLiteral("朝向角度:"), &dialog);
    orientationLabel->setStyleSheet("font-weight: bold; font-size: 14px;");
    grid->addWidget(orientationLabel, 3, 0, 1, 2);
    grid->setRowMinimumHeight(3, 30);

    mainLayout->addLayout(grid);

    QHBoxLayout* clockLayout = new QHBoxLayout();
    clockLayout->setSpacing(20);

    auto createArrowWidget = [&](const QString& name, double value, const QString& color) -> QWidget* {
        QWidget* widget = new QWidget(&dialog);
        QVBoxLayout* vLayout = new QVBoxLayout(widget);
        vLayout->setContentsMargins(5, 5, 5, 5);

        QLabel* arrowLabel = new QLabel(widget);
        arrowLabel->setFixedSize(120, 80);
        arrowLabel->setAlignment(Qt::AlignCenter);

        double normalizedAngle = value;
        if (normalizedAngle > 180) normalizedAngle -= 360;
        if (normalizedAngle < -180) normalizedAngle += 360;

        arrowLabel->setText(QString(
            "<div style='width: 120px; height: 80px;'>"
            "<svg viewBox='0 0 120 80' style='width: 120px; height: 80px;'>"
            "<path d='M 15 70 A 45 45 0 0 1 105 70' fill='none' stroke='#e0e0e0' stroke-width='4'/>"
            "<line x1='15' y1='70' x2='20' y2='60' stroke='#999' stroke-width='2'/>"
            "<line x1='30' y1='40' x2='32' y2='50' stroke='#999' stroke-width='2'/>"
            "<line x1='60' y1='25' x2='60' y2='37' stroke='#999' stroke-width='2'/>"
            "<line x1='90' y1='40' x2='88' y2='50' stroke='#999' stroke-width='2'/>"
            "<line x1='105' y1='70' x2='100' y2='60' stroke='#999' stroke-width='2'/>"
            "<text x='8' y='78' font-size='8' fill='#666'>-180°</text>"
            "<text x='52' y='20' font-size='8' fill='#666'>0°</text>"
            "<text x='100' y='78' font-size='8' fill='#666'>180°</text>"
            "<g transform='rotate(%1 60 70)'>"
            "<line x1='60' y1='70' x2='100' y2='70' stroke='%2' stroke-width='3' stroke-linecap='round'/>"
            "<polygon points='100,65 112,70 100,75' fill='%2'/>"
            "</g>"
            "</svg>"
            "</div>"
        ).arg(normalizedAngle).arg(color));

        QLabel* nameLabel = new QLabel(name, widget);
        nameLabel->setAlignment(Qt::AlignCenter);
        nameLabel->setStyleSheet("font-size: 12px; font-weight: bold; color: " + color.mid(1) + ";");

        QLineEdit* edit = new QLineEdit(QString::number(value, 'f', 1), widget);
        edit->setFixedWidth(70);
        edit->setAlignment(Qt::AlignCenter);
        edit->setStyleSheet("border: 1px solid " + color + "; border-radius: 3px; padding: 2px;");

        vLayout->addWidget(arrowLabel, 0, Qt::AlignHCenter);
        vLayout->addWidget(nameLabel, 0, Qt::AlignHCenter);
        vLayout->addWidget(edit, 0, Qt::AlignHCenter);

        return widget;
    };

    clockLayout->addWidget(createArrowWidget("Roll", rollDeg, "#5C6BC0"));
    clockLayout->addWidget(createArrowWidget("Pitch", pitchDeg, "#26A69A"));
    clockLayout->addWidget(createArrowWidget("Yaw", yawDeg, "#EF5350"));
    clockLayout->addStretch();

    mainLayout->addLayout(clockLayout);

    QList<QLineEdit*> clockEdits = dialog.findChildren<QLineEdit*>();
    QLineEdit* rollEdit = nullptr;
    QLineEdit* pitchEdit = nullptr;
    QLineEdit* yawEdit = nullptr;
    for (QLineEdit* edit : clockEdits) {
        if (edit->text().contains(".")) {
            if (!rollEdit) rollEdit = edit;
            else if (!pitchEdit) pitchEdit = edit;
            else if (!yawEdit) yawEdit = edit;
        }
    }

    QHBoxLayout* btnLayout = new QHBoxLayout();
    QPushButton* okBtn = new QPushButton(QStringLiteral("确定"), &dialog);
    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);
    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);
    mainLayout->addLayout(btnLayout);

    QObject::connect(okBtn, &QPushButton::clicked, &dialog, [&, station, stationId]() {
        bool okX, okY, okZ, okYaw, okPitch, okRoll;
        double x = xEdit->text().toDouble(&okX);
        double y = yEdit->text().toDouble(&okY);
        double z = zEdit->text().toDouble(&okZ);
        double yawDegVal = yawEdit->text().toDouble(&okYaw);
        double pitchDegVal = pitchEdit->text().toDouble(&okPitch);
        double rollDegVal = rollEdit->text().toDouble(&okRoll);

        if (!okX || !okY || !okZ || !okYaw || !okPitch || !okRoll) {
            QMessageBox::warning(&dialog, QStringLiteral("输入错误"), QStringLiteral("请输入有效的数值"));
            return;
        }

        double yawRad = yawDegVal * M_PI / 180.0;
        double pitchRad = pitchDegVal * M_PI / 180.0;
        double rollRad = rollDegVal * M_PI / 180.0;

        double cy = std::cos(yawRad * 0.5);
        double sy = std::sin(yawRad * 0.5);
        double cp = std::cos(pitchRad * 0.5);
        double sp = std::sin(pitchRad * 0.5);
        double cr = std::cos(rollRad * 0.5);
        double sr = std::sin(rollRad * 0.5);

        // 构建新的位姿
        geometry_msgs::Pose newPose;
        newPose.position.x = x;
        newPose.position.y = y;
        newPose.position.z = z;
        newPose.orientation.w = cr * cp * cy + sr * sp * sy;
        newPose.orientation.x = sr * cp * cy - cr * sp * sy;
        newPose.orientation.y = cr * sp * cy + sr * cp * sy;
        newPose.orientation.z = cr * cp * sy - sr * sp * cy;

        // 使用 OperationCommand 执行修改（支持撤销）
        if (operationManager_) {
            auto cmd = std::make_unique<ModifyStationCommand>(mapManager_, stationId, newPose, QString(), QStringLiteral("位姿"));
            operationManager_->execute(std::move(cmd));
        } else {
            // 回退：直接修改
            station->pose = newPose;
            mapManager_->notifyStationPropertyChanged(stationId);
        }

        // 注意：日志由 OperationManager 统一记录，无需再调用 notifyStationEdit
        dialog.accept();
    });

    QObject::connect(cancelBtn, &QPushButton::clicked, &dialog, [&]() {
        dialog.reject();
    });

    DialogPresenter::exec(&dialog, parent);
}

// ==================== 楼层编辑对话框 ====================

void StationDialogs::createFloorEditDialog(QWidget* parent, Station* station, int stationId) {
    QDialog dialog(parent);
    dialog.setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    dialog.setWindowTitle(QStringLiteral("修改楼层 - 站点 %1").arg(stationId));
    dialog.setMinimumSize(300, 120);

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    QLabel* floorLabel = new QLabel(QStringLiteral("楼层:"), &dialog);
    QSpinBox* floorSpin = new QSpinBox(&dialog);
    floorSpin->setRange(-10, 100);
    floorSpin->setValue(station->floor);

    // 保存原始楼层值，用于日志记录
    int oldFloor = station->floor;

    QHBoxLayout* rowLayout = new QHBoxLayout();
    rowLayout->addWidget(floorLabel);
    rowLayout->addWidget(floorSpin);
    mainLayout->addLayout(rowLayout);

    QHBoxLayout* btnLayout = new QHBoxLayout();
    QPushButton* okBtn = new QPushButton(QStringLiteral("确定"), &dialog);
    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);
    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);
    mainLayout->addLayout(btnLayout);

    QObject::connect(okBtn, &QPushButton::clicked, &dialog, [&, oldFloor, stationId]() {
        int newFloor = floorSpin->value();

        // 使用 OperationCommand 执行修改（支持撤销）
        if (operationManager_) {
            auto cmd = std::make_unique<ChangeFloorCommand>(mapManager_, std::vector<int>{stationId}, newFloor, std::map<int, int>{{stationId, oldFloor}});
            operationManager_->execute(std::move(cmd));
        } else {
            // 回退：直接修改
            station->floor = newFloor;
            mapManager_->notifyStationPropertyChanged(stationId);
        }

        // 注意：日志由 OperationManager 统一记录
        dialog.accept();
    });

    QObject::connect(cancelBtn, &QPushButton::clicked, &dialog, [&]() {
        dialog.reject();
    });

    DialogPresenter::exec(&dialog, parent);
}

// ==================== 充电配置对话框 ====================

void StationDialogs::addChargeAttribute(int stationId) {
    Station* station = getStationById(stationId);
    if (!station || station->charge) return;
    station->charge = std::make_unique<ChargeConfig>();
    mapManager_->notifyStationPropertyChanged(stationId);
}

void StationDialogs::createChargeConfigDialog(QWidget* parent, Station* station, int stationId) {
    QDialog dialog(parent);
    dialog.setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    dialog.setWindowTitle(QStringLiteral("配置充电点 - 站点 %1").arg(stationId));
    dialog.setMinimumSize(400, 200);

    // 备份修改前的站点状态（用于撤销）
    Station oldStation = *station;

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    QHBoxLayout* chargerRow = new QHBoxLayout();
    chargerRow->addWidget(new QLabel(QStringLiteral("充电桩IP:"), &dialog));
    QLineEdit* chargerEdit = new QLineEdit(&dialog);
    chargerEdit->setText(QString::fromStdString(station->charge ? station->charge->chargerIp : ""));
    chargerRow->addWidget(chargerEdit);
    mainLayout->addLayout(chargerRow);

    QHBoxLayout* vehicleRow = new QHBoxLayout();
    vehicleRow->addWidget(new QLabel(QStringLiteral("车辆IP(逗号分隔):"), &dialog));
    QLineEdit* vehicleEdit = new QLineEdit(&dialog);
    if (station->charge) {
        QString ips = QString::fromStdString(station->charge->vehicleIps.empty() ? "" : station->charge->vehicleIps[0]);
        for (size_t i = 1; i < station->charge->vehicleIps.size(); ++i) {
            ips += ", " + QString::fromStdString(station->charge->vehicleIps[i]);
        }
        vehicleEdit->setText(ips);
    }
    vehicleRow->addWidget(vehicleEdit);
    mainLayout->addLayout(vehicleRow);

    QHBoxLayout* btnLayout = new QHBoxLayout();
    QPushButton* okBtn = new QPushButton(QStringLiteral("确定"), &dialog);
    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);
    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);
    mainLayout->addLayout(btnLayout);

    QObject::connect(okBtn, &QPushButton::clicked, &dialog, [&, oldStation, stationId]() {
        bool isNew = !station->charge;
        if (!station->charge) {
            station->charge = std::make_unique<ChargeConfig>();
        }
        station->charge->chargerIp = chargerEdit->text().trimmed().toStdString();
        station->charge->vehicleIps.clear();
        QStringList ips = vehicleEdit->text().split(',', QString::SkipEmptyParts);
        for (const QString& ip : ips) {
            station->charge->vehicleIps.push_back(ip.trimmed().toStdString());
        }
        // 使用 OperationManager 执行修改（支持撤销）
        if (operationManager_) {
            auto cmd = std::make_unique<ModifyStationFullCommand>(
                mapManager_, stationId, oldStation,
                isNew ? ModifyStationFullCommand::EAttributeOperation::ADD : ModifyStationFullCommand::EAttributeOperation::MODIFY);
            operationManager_->execute(std::move(cmd));
        }

        dialog.accept();
    });
    QObject::connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);
    DialogPresenter::exec(&dialog, parent);
}

// ==================== 识别配置对话框 ====================

void StationDialogs::addDetectAttribute(int stationId) {
    Station* station = getStationById(stationId);
    if (!station || station->detect) return;
    station->detect = std::make_unique<DetectConfig>();
    mapManager_->notifyStationPropertyChanged(stationId);
}

void StationDialogs::createDetectConfigDialog(QWidget* parent, Station* station, int stationId) {
    QDialog dialog(parent);
    dialog.setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    dialog.setWindowTitle(QStringLiteral("配置识别点 - 站点 %1").arg(stationId));
    dialog.setMinimumSize(400, 250);

    // 备份修改前的站点状态（用于撤销）
    Station oldStation = *station;

    // 调试日志
    LOG_INFO("createDetectConfigDialog: stationId=%d, detect=%p", stationId, (void*)station->detect.get());
    if (station->detect) {
        LOG_INFO("createDetectConfigDialog: modules.size=%zu", station->detect->modules.size());
        for (size_t i = 0; i < station->detect->modules.size(); ++i) {
            const auto& mod = station->detect->modules[i];
            LOG_INFO("  module[%zu]: code='%s', type=%d", i, mod.code.c_str(), mod.type);
        }
    }

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    QHBoxLayout* requestRow = new QHBoxLayout();
    requestRow->addWidget(new QLabel(QStringLiteral("请求:"), &dialog));
    QComboBox* requestCombo = new QComboBox(&dialog);
    requestCombo->addItem(QStringLiteral("开启"), 0);
    requestCombo->addItem(QStringLiteral("关闭"), 1);
    if (station->detect) requestCombo->setCurrentIndex(station->detect->request);
    requestRow->addWidget(requestCombo);
    mainLayout->addLayout(requestRow);

    QHBoxLayout* actionTypeRow = new QHBoxLayout();
    actionTypeRow->addWidget(new QLabel(QStringLiteral("动作类型:"), &dialog));
    QSpinBox* actionTypeSpin = new QSpinBox(&dialog);
    actionTypeSpin->setRange(0, 255);
    if (station->detect) actionTypeSpin->setValue(station->detect->actionType);
    actionTypeRow->addWidget(actionTypeSpin);
    mainLayout->addLayout(actionTypeRow);

    QHBoxLayout* cmdRow = new QHBoxLayout();
    cmdRow->addWidget(new QLabel(QStringLiteral("命令:"), &dialog));
    QSpinBox* cmdSpin = new QSpinBox(&dialog);
    cmdSpin->setRange(0, 255);
    if (station->detect) cmdSpin->setValue(station->detect->cmd);
    cmdRow->addWidget(cmdSpin);
    mainLayout->addLayout(cmdRow);

    mainLayout->addWidget(new QLabel(QStringLiteral("模块绑定列表:"), &dialog));

    QTableWidget* moduleTable = new QTableWidget(&dialog);
    moduleTable->setColumnCount(2);
    moduleTable->setHorizontalHeaderLabels({QStringLiteral("编码"), QStringLiteral("类型")});
    moduleTable->setRowCount(0);
    moduleTable->horizontalHeader()->setStretchLastSection(true);

    if (station->detect) {
        for (size_t i = 0; i < station->detect->modules.size(); ++i) {
            const auto& mod = station->detect->modules[i];
            moduleTable->insertRow(i);
            moduleTable->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(mod.code)));
            moduleTable->setItem(i, 1, new QTableWidgetItem(QString::number(mod.type)));
        }
    }
    mainLayout->addWidget(moduleTable);

    QHBoxLayout* moduleBtnRow = new QHBoxLayout();
    QPushButton* addModuleBtn = new QPushButton(QStringLiteral("添加模块"), &dialog);
    QPushButton* delModuleBtn = new QPushButton(QStringLiteral("删除选中"), &dialog);
    moduleBtnRow->addWidget(addModuleBtn);
    moduleBtnRow->addWidget(delModuleBtn);
    moduleBtnRow->addStretch();
    mainLayout->addLayout(moduleBtnRow);

    QObject::connect(addModuleBtn, &QPushButton::clicked, [&]() {
        int row = moduleTable->rowCount();
        moduleTable->insertRow(row);
        moduleTable->setItem(row, 0, new QTableWidgetItem(QStringLiteral("")));
        moduleTable->setItem(row, 1, new QTableWidgetItem(QStringLiteral("0")));
    });

    QObject::connect(delModuleBtn, &QPushButton::clicked, [&]() {
        int row = moduleTable->currentRow();
        if (row >= 0) moduleTable->removeRow(row);
    });

    QHBoxLayout* btnLayout = new QHBoxLayout();
    QPushButton* okBtn = new QPushButton(QStringLiteral("确定"), &dialog);
    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);
    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);
    mainLayout->addLayout(btnLayout);

    QObject::connect(okBtn, &QPushButton::clicked, &dialog, [&, oldStation, stationId]() {
        bool isNew = !station->detect;
        if (!station->detect) {
            station->detect = std::make_unique<DetectConfig>();
        }
        station->detect->request = requestCombo->currentData().toInt();
        station->detect->actionType = actionTypeSpin->value();
        station->detect->cmd = cmdSpin->value();
        station->detect->modules.clear();
        for (int i = 0; i < moduleTable->rowCount(); ++i) {
            QString code = moduleTable->item(i, 0)->text().trimmed();
            int type = moduleTable->item(i, 1)->text().toInt();
            if (!code.isEmpty()) {
                station->detect->modules.emplace_back(code.toStdString(), type);
            }
        }

        // 调试日志
        LOG_INFO("OK clicked: modules.size=%zu", station->detect->modules.size());
        for (size_t i = 0; i < station->detect->modules.size(); ++i) {
            const auto& mod = station->detect->modules[i];
            LOG_INFO("  saved module[%zu]: code='%s', type=%d", i, mod.code.c_str(), mod.type);
        }

        // 使用 OperationManager 执行修改（支持撤销）
        if (operationManager_) {
            auto cmd = std::make_unique<ModifyStationFullCommand>(
                mapManager_, stationId, oldStation,
                isNew ? ModifyStationFullCommand::EAttributeOperation::ADD : ModifyStationFullCommand::EAttributeOperation::MODIFY);
            operationManager_->execute(std::move(cmd));
        }

        dialog.accept();
    });
    QObject::connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);
    DialogPresenter::exec(&dialog, parent);
}

// ==================== 对接配置对话框 ====================

void StationDialogs::addConnectAttribute(int stationId) {
    Station* station = getStationById(stationId);
    if (!station || station->connect) return;
    station->connect = std::make_unique<ConnectConfig>();
    mapManager_->notifyStationPropertyChanged(stationId);
}

void StationDialogs::createConnectConfigDialog(QWidget* parent, Station* station, int stationId) {
    QDialog dialog(parent);
    dialog.setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    dialog.setWindowTitle(QStringLiteral("配置对接点 - 站点 %1").arg(stationId));
    dialog.setMinimumSize(400, 250);

    // 备份修改前的站点状态（用于撤销）
    Station oldStation = *station;

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    QHBoxLayout* requestRow = new QHBoxLayout();
    requestRow->addWidget(new QLabel(QStringLiteral("请求:"), &dialog));
    QComboBox* requestCombo = new QComboBox(&dialog);
    requestCombo->addItem(QStringLiteral("开启"), 0);
    requestCombo->addItem(QStringLiteral("关闭"), 1);
    if (station->connect) requestCombo->setCurrentIndex(station->connect->request);
    requestRow->addWidget(requestCombo);
    mainLayout->addLayout(requestRow);

    QHBoxLayout* actionTypeRow = new QHBoxLayout();
    actionTypeRow->addWidget(new QLabel(QStringLiteral("动作类型:"), &dialog));
    QSpinBox* actionTypeSpin = new QSpinBox(&dialog);
    actionTypeSpin->setRange(0, 255);
    if (station->connect) actionTypeSpin->setValue(station->connect->actionType);
    actionTypeRow->addWidget(actionTypeSpin);
    mainLayout->addLayout(actionTypeRow);

    QHBoxLayout* cmdRow = new QHBoxLayout();
    cmdRow->addWidget(new QLabel(QStringLiteral("命令:"), &dialog));
    QSpinBox* cmdSpin = new QSpinBox(&dialog);
    cmdSpin->setRange(0, 255);
    if (station->connect) cmdSpin->setValue(station->connect->cmd);
    cmdRow->addWidget(cmdSpin);
    mainLayout->addLayout(cmdRow);

    mainLayout->addWidget(new QLabel(QStringLiteral("模块绑定列表:"), &dialog));

    QTableWidget* moduleTable = new QTableWidget(&dialog);
    moduleTable->setColumnCount(2);
    moduleTable->setHorizontalHeaderLabels({QStringLiteral("编码"), QStringLiteral("类型")});
    moduleTable->setRowCount(0);
    moduleTable->horizontalHeader()->setStretchLastSection(true);

    if (station->connect) {
        for (size_t i = 0; i < station->connect->modules.size(); ++i) {
            const auto& mod = station->connect->modules[i];
            moduleTable->insertRow(i);
            moduleTable->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(mod.code)));
            moduleTable->setItem(i, 1, new QTableWidgetItem(QString::number(mod.type)));
        }
    }
    mainLayout->addWidget(moduleTable);

    QHBoxLayout* moduleBtnRow = new QHBoxLayout();
    QPushButton* addModuleBtn = new QPushButton(QStringLiteral("添加模块"), &dialog);
    QPushButton* delModuleBtn = new QPushButton(QStringLiteral("删除选中"), &dialog);
    moduleBtnRow->addWidget(addModuleBtn);
    moduleBtnRow->addWidget(delModuleBtn);
    moduleBtnRow->addStretch();
    mainLayout->addLayout(moduleBtnRow);

    QObject::connect(addModuleBtn, &QPushButton::clicked, [&]() {
        int row = moduleTable->rowCount();
        moduleTable->insertRow(row);
        moduleTable->setItem(row, 0, new QTableWidgetItem(QStringLiteral("")));
        moduleTable->setItem(row, 1, new QTableWidgetItem(QStringLiteral("0")));
    });

    QObject::connect(delModuleBtn, &QPushButton::clicked, [&]() {
        int row = moduleTable->currentRow();
        if (row >= 0) moduleTable->removeRow(row);
    });

    QHBoxLayout* btnLayout = new QHBoxLayout();
    QPushButton* okBtn = new QPushButton(QStringLiteral("确定"), &dialog);
    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);
    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);
    mainLayout->addLayout(btnLayout);

    QObject::connect(okBtn, &QPushButton::clicked, &dialog, [&, oldStation, stationId]() {
        bool isNew = !station->connect;
        if (!station->connect) {
            station->connect = std::make_unique<ConnectConfig>();
        }
        station->connect->request = requestCombo->currentData().toInt();
        station->connect->actionType = actionTypeSpin->value();
        station->connect->cmd = cmdSpin->value();
        station->connect->modules.clear();
        for (int i = 0; i < moduleTable->rowCount(); ++i) {
            QString code = moduleTable->item(i, 0)->text().trimmed();
            int type = moduleTable->item(i, 1)->text().toInt();
            if (!code.isEmpty()) {
                station->connect->modules.emplace_back(code.toStdString(), type);
            }
        }

        // 使用 OperationManager 执行修改（支持撤销）
        if (operationManager_) {
            auto cmd = std::make_unique<ModifyStationFullCommand>(
                mapManager_, stationId, oldStation,
                isNew ? ModifyStationFullCommand::EAttributeOperation::ADD : ModifyStationFullCommand::EAttributeOperation::MODIFY);
            operationManager_->execute(std::move(cmd));
        }

        dialog.accept();
    });
    QObject::connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);
    DialogPresenter::exec(&dialog, parent);
}

// ==================== 停止配置对话框 ====================

void StationDialogs::addStopAttribute(int stationId) {
    Station* station = getStationById(stationId);
    if (!station || station->stop) return;
    station->stop = std::make_unique<StopConfig>();
    mapManager_->notifyStationPropertyChanged(stationId);
}

void StationDialogs::createStopConfigDialog(QWidget* parent, Station* station, int stationId) {
    QDialog dialog(parent);
    dialog.setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    dialog.setWindowTitle(QStringLiteral("配置停止点 - 站点 %1").arg(stationId));
    dialog.setMinimumSize(400, 150);

    // 备份修改前的站点状态（用于撤销）
    Station oldStation = *station;

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    QHBoxLayout* vehicleRow = new QHBoxLayout();
    vehicleRow->addWidget(new QLabel(QStringLiteral("车辆IP(逗号分隔):"), &dialog));
    QLineEdit* vehicleEdit = new QLineEdit(&dialog);
    if (station->stop) {
        QString ips;
        for (size_t i = 0; i < station->stop->vehicleIps.size(); ++i) {
            if (i > 0) ips += ", ";
            ips += QString::fromStdString(station->stop->vehicleIps[i]);
        }
        vehicleEdit->setText(ips);
    }
    vehicleRow->addWidget(vehicleEdit);
    mainLayout->addLayout(vehicleRow);

    QHBoxLayout* btnLayout = new QHBoxLayout();
    QPushButton* okBtn = new QPushButton(QStringLiteral("确定"), &dialog);
    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);
    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);
    mainLayout->addLayout(btnLayout);

    QObject::connect(okBtn, &QPushButton::clicked, &dialog, [&, oldStation, stationId]() {
        bool isNew = !station->stop;
        if (!station->stop) {
            station->stop = std::make_unique<StopConfig>();
        }
        station->stop->vehicleIps.clear();
        QStringList ips = vehicleEdit->text().split(',', QString::SkipEmptyParts);
        for (const QString& ip : ips) {
            station->stop->vehicleIps.push_back(ip.trimmed().toStdString());
        }

        // 使用 OperationManager 执行修改（支持撤销）
        if (operationManager_) {
            auto cmd = std::make_unique<ModifyStationFullCommand>(
                mapManager_, stationId, oldStation,
                isNew ? ModifyStationFullCommand::EAttributeOperation::ADD : ModifyStationFullCommand::EAttributeOperation::MODIFY);
            operationManager_->execute(std::move(cmd));
        }

        dialog.accept();
    });
    QObject::connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);
    DialogPresenter::exec(&dialog, parent);
}

// ==================== 等待配置对话框 ====================

void StationDialogs::addWaitAttribute(int stationId) {
    Station* station = getStationById(stationId);
    if (!station || station->wait) return;
    station->wait = std::make_unique<WaitConfig>();
    mapManager_->notifyStationPropertyChanged(stationId);
}

void StationDialogs::createWaitConfigDialog(QWidget* parent, Station* station, int stationId) {
    QDialog dialog(parent);
    dialog.setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    dialog.setWindowTitle(QStringLiteral("配置等待点 - 站点 %1").arg(stationId));
    dialog.setMinimumSize(350, 120);

    // 备份修改前的站点状态（用于撤销）
    Station oldStation = *station;

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    QHBoxLayout* requestRow = new QHBoxLayout();
    requestRow->addWidget(new QLabel(QStringLiteral("行走请求:"), &dialog));
    QSpinBox* requestSpin = new QSpinBox(&dialog);
    requestSpin->setRange(0, 255);
    if (station->wait) requestSpin->setValue(station->wait->walkRequest);
    requestRow->addWidget(requestSpin);
    mainLayout->addLayout(requestRow);

    QHBoxLayout* btnLayout = new QHBoxLayout();
    QPushButton* okBtn = new QPushButton(QStringLiteral("确定"), &dialog);
    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);
    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);
    mainLayout->addLayout(btnLayout);

    QObject::connect(okBtn, &QPushButton::clicked, &dialog, [&, oldStation, stationId]() {
        bool isNew = !station->wait;
        if (!station->wait) {
            station->wait = std::make_unique<WaitConfig>();
        }
        station->wait->walkRequest = requestSpin->value();

        // 使用 OperationManager 执行修改（支持撤销）
        if (operationManager_) {
            auto cmd = std::make_unique<ModifyStationFullCommand>(
                mapManager_, stationId, oldStation,
                isNew ? ModifyStationFullCommand::EAttributeOperation::ADD : ModifyStationFullCommand::EAttributeOperation::MODIFY);
            operationManager_->execute(std::move(cmd));
        }

        dialog.accept();
    });
    QObject::connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);
    DialogPresenter::exec(&dialog, parent);
}

// ==================== 库位配置对话框 ====================

void StationDialogs::addCarportAttribute(int stationId) {
    Station* station = getStationById(stationId);
    if (!station || station->carport) return;
    station->carport = std::make_unique<CarportConfig>();
    mapManager_->notifyStationPropertyChanged(stationId);
}

void StationDialogs::createCarportConfigDialog(QWidget* parent, const std::vector<int>& stationIds, bool modify) {
    // 修改属性仅作用于已有库位属性的站点
    std::vector<Station*> stations;
    stations.reserve(stationIds.size());
    for (int id : stationIds) {
        Station* station = getStationById(id);
        if (!station) continue;
        if (modify && !station->carport) continue;
        stations.push_back(station);
    }
    if (stations.empty()) return;

    const bool multi = stations.size() > 1;
    Station* primary = stations.front();
    MapData* mapData = mapManager_ ? mapManager_->getData() : nullptr;

    QDialog dialog(parent);
    dialog.setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    dialog.setWindowTitle(multi
        ? QStringLiteral("配置库位点 - %1 个站点").arg(stations.size())
        : QStringLiteral("配置库位点 - 站点 %1").arg(primary->id));
    dialog.setMinimumSize(450, 320);

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    QHBoxLayout* nameRow = new QHBoxLayout();
    nameRow->addWidget(new QLabel(QStringLiteral("库位名称:"), &dialog));
    QLineEdit* nameEdit = new QLineEdit(&dialog);
    nameEdit->setClearButtonEnabled(true);
    nameRow->addWidget(nameEdit);
    mainLayout->addLayout(nameRow);

    QHBoxLayout* codeRow = new QHBoxLayout();
    codeRow->addWidget(new QLabel(QStringLiteral("库位编号:"), &dialog));
    QLineEdit* codeEdit = new QLineEdit(&dialog);
    codeEdit->setClearButtonEnabled(true);
    codeRow->addWidget(codeEdit);
    mainLayout->addLayout(codeRow);

    QLabel* hintLabel = new QLabel(&dialog);
    hintLabel->setWordWrap(true);
    hintLabel->setStyleSheet(QStringLiteral("color: #8a8a8a;"));
    mainLayout->addWidget(hintLabel);

    // 编号默认跟随名称；仅在编号未被手工修改时联动
    bool codeFollowsName = true;
    bool nameManuallyEdited = false;
    bool codeManuallyEdited = false;

    if (multi) {
        hintLabel->setText(QStringLiteral(
            "库位名称/编号默认使用各站点自身站点名，修改后会统一应用到全部选中站点；"
            "通道宽度与动作序列统一设置。"));
        nameEdit->setPlaceholderText(QStringLiteral("默认使用各站点自身站点名"));
        codeEdit->setPlaceholderText(QStringLiteral("默认跟随库位名称"));
        if (modify) {
            dialog.setWindowTitle(QStringLiteral("修改库位点 - %1 个站点").arg(stations.size()));
        }
    } else if (primary->carport) {
        const QString existingName = QString::fromStdString(primary->carport->name);
        const QString existingCode = QString::fromStdString(primary->carport->code);
        nameEdit->setText(existingName);
        codeEdit->setText(existingCode.isEmpty() ? existingName : existingCode);
        // 已导入的独立编号保持不动，只有自动派生（空或与名称相同）时才跟随名称
        codeFollowsName = existingCode.isEmpty() || existingCode == existingName;
        hintLabel->setText(QStringLiteral(
            "库位名称默认取站点名，可按需修改；库位编号未手工修改时跟随库位名称。"));
    } else {
        const QString stationName = QString::fromStdString(primary->name);
        nameEdit->setText(stationName);
        codeEdit->setText(stationName);
        codeFollowsName = true;
        hintLabel->setText(QStringLiteral(
            "库位名称/编号默认取站点名，可按需修改；库位编号未手工修改时跟随库位名称。"));
    }

    QObject::connect(nameEdit, &QLineEdit::textEdited, &dialog, [&]() {
        nameManuallyEdited = true;
    });
    QObject::connect(codeEdit, &QLineEdit::textEdited, &dialog, [&]() {
        codeManuallyEdited = true;
    });
    QObject::connect(nameEdit, &QLineEdit::textChanged, &dialog, [&]() {
        if (!codeFollowsName || codeManuallyEdited) return;
        codeEdit->setText(nameEdit->text());
    });

    QHBoxLayout* widthRow = new QHBoxLayout();
    widthRow->addWidget(new QLabel(QStringLiteral("通道宽度(米):"), &dialog));
    QDoubleSpinBox* widthSpin = new QDoubleSpinBox(&dialog);
    widthSpin->setRange(0.0, 10.0);
    widthSpin->setSingleStep(0.1);
    widthSpin->setDecimals(1);
    widthSpin->setSuffix(QStringLiteral(" m"));
    if (!multi && primary->carport) widthSpin->setValue(primary->carport->width);
    widthRow->addWidget(widthSpin);
    widthRow->addStretch();
    mainLayout->addLayout(widthRow);

    mainLayout->addWidget(new QLabel(QStringLiteral("动作序列:"), &dialog));

    QTableWidget* actionTable = new QTableWidget(&dialog);
    actionTable->setColumnCount(3);
    actionTable->setHorizontalHeaderLabels({QStringLiteral("序号"), QStringLiteral("类型"), QStringLiteral("参数")});
    actionTable->setRowCount(0);
    actionTable->horizontalHeader()->setStretchLastSection(true);

    if (!multi && primary->carport) {
        for (size_t i = 0; i < primary->carport->actions.size(); ++i) {
            const auto& action = primary->carport->actions[i];
            actionTable->insertRow(static_cast<int>(i));
            actionTable->setItem(static_cast<int>(i), 0, new QTableWidgetItem(QString::number(i)));
            actionTable->setItem(static_cast<int>(i), 1,
                                 new QTableWidgetItem(QString::number(static_cast<int>(action.type))));
            actionTable->setItem(static_cast<int>(i), 2,
                                 new QTableWidgetItem(QString::number(action.param)));
        }
    }
    mainLayout->addWidget(actionTable);

    QHBoxLayout* actionBtnRow = new QHBoxLayout();
    QPushButton* addActionBtn = new QPushButton(QStringLiteral("添加动作"), &dialog);
    QPushButton* delActionBtn = new QPushButton(QStringLiteral("删除选中"), &dialog);
    actionBtnRow->addWidget(addActionBtn);
    actionBtnRow->addWidget(delActionBtn);
    actionBtnRow->addStretch();
    mainLayout->addLayout(actionBtnRow);

    QObject::connect(addActionBtn, &QPushButton::clicked, [&]() {
        int row = actionTable->rowCount();
        actionTable->insertRow(row);
        actionTable->setItem(row, 0, new QTableWidgetItem(QString::number(row)));
        actionTable->setItem(row, 1, new QTableWidgetItem("0"));
        actionTable->setItem(row, 2, new QTableWidgetItem("0"));
    });

    QObject::connect(delActionBtn, &QPushButton::clicked, [&]() {
        int row = actionTable->currentRow();
        if (row >= 0) actionTable->removeRow(row);
    });

    QHBoxLayout* btnLayout = new QHBoxLayout();
    QPushButton* okBtn = new QPushButton(QStringLiteral("确定"), &dialog);
    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);
    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);
    mainLayout->addLayout(btnLayout);

    QObject::connect(okBtn, &QPushButton::clicked, &dialog, [&, stations, multi, modify]() {
        const QString typedName = nameEdit->text().trimmed();
        const QString typedCode = codeEdit->text().trimmed();

        std::vector<ActionItem> actions;
        for (int i = 0; i < actionTable->rowCount(); ++i) {
            QTableWidgetItem* typeItem = actionTable->item(i, 1);
            QTableWidgetItem* paramItem = actionTable->item(i, 2);
            if (!typeItem || !paramItem) continue;
            actions.emplace_back(static_cast<EActionType>(typeItem->text().toInt()),
                                 paramItem->text().toDouble());
        }

        std::vector<CarportEntry> entries;
        entries.reserve(stations.size());
        for (Station* station : stations) {
            if (!station) continue;

            CarportEntry entry;
            entry.stationId = station->id;

            if (multi) {
                // 未手工修改 → 各站点使用自身站点名；修改后 → 统一应用
                entry.name = nameManuallyEdited ? typedName.toStdString() : station->name;
                // 编号未手工修改时跟随名称（名称未修改时即各站点自身站点名）
                QString codeValue = codeManuallyEdited ? typedCode : QString::fromStdString(entry.name);
                if (codeValue.isEmpty()) codeValue = QString::fromStdString(entry.name);
                entry.code = codeValue.toStdString();
            } else {
                entry.name = typedName.toStdString();
                entry.code = (typedCode.isEmpty() ? typedName : typedCode).toStdString();
            }

            entry.actions = actions;
            entry.width = widthSpin->value();
            entries.push_back(entry);
        }

        if (entries.empty()) {
            QMessageBox::warning(&dialog, QStringLiteral("无可修改的站点"),
                QStringLiteral("选中的站点均未配置库位属性。"));
            return;
        }

        // 名称冲突校验：批内重复 + 与其他站点重复（排除本次涉及的站点）
        std::set<int> selectedIds;
        for (const auto& entry : entries) selectedIds.insert(entry.stationId);

        QString conflict;
        std::set<std::string> batchNames;
        for (const auto& entry : entries) {
            if (entry.name.empty()) continue;
            if (!batchNames.insert(entry.name).second) {
                conflict = QStringLiteral("多个站点将使用相同的库位名称 '%1'，请修改名称后重试。")
                    .arg(QString::fromStdString(entry.name));
                break;
            }
            if (mapData) {
                for (const auto& other : mapData->stations) {
                    if (selectedIds.count(other.id) > 0) continue;
                    if (other.carport && other.carport->name == entry.name) {
                        conflict = QStringLiteral("库位名称 '%1' 已存在，请使用不同的名称。")
                            .arg(QString::fromStdString(entry.name));
                        break;
                    }
                }
            }
            if (!conflict.isEmpty()) break;
        }
        if (!conflict.isEmpty()) {
            QMessageBox::warning(&dialog, QStringLiteral("库位名称重复"), conflict);
            return;
        }

        const auto operation = modify ? BatchCarportCommand::EOperation::MODIFY
                                      : BatchCarportCommand::EOperation::ADD;
        if (operationManager_) {
            operationManager_->execute(
                std::make_unique<BatchCarportCommand>(mapManager_, entries, operation));
        } else {
            for (const auto& entry : entries) {
                Station* station = getStationById(entry.stationId);
                if (!station) continue;
                if (!station->carport) station->carport = std::make_unique<CarportConfig>();
                station->carport->name = entry.name;
                station->carport->code = entry.code;
                station->carport->actions = entry.actions;
                station->carport->width = entry.width;
                mapManager_->notifyStationPropertyChanged(entry.stationId);
            }
        }

        dialog.accept();
    });
    QObject::connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);
    DialogPresenter::exec(&dialog, parent);
}

void StationDialogs::showMultiCarportConfigDialog(QWidget* parent, const std::vector<int>& stationIds, bool modify) {
    if (stationIds.empty()) return;
    createCarportConfigDialog(parent, stationIds, modify);
}

void StationDialogs::removeMultiCarportAttribute(QWidget* parent, const std::vector<int>& stationIds) {
    std::vector<int> targets;
    targets.reserve(stationIds.size());
    for (int id : stationIds) {
        Station* station = getStationById(id);
        if (station && station->carport) targets.push_back(id);
    }
    if (targets.empty()) return;

    QStringList stationList;
    for (int id : targets) {
        stationList << QStringLiteral("站点%1").arg(id);
    }

    const auto answer = QMessageBox::question(DialogPresenter::ownerFor(parent), QStringLiteral("删除库位属性"),
        QStringLiteral("确定删除以下站点的库位属性？\n%1").arg(stationList.join(QStringLiteral("、"))),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) return;

    std::vector<CarportEntry> entries;
    entries.reserve(targets.size());
    for (int id : targets) {
        CarportEntry entry;
        entry.stationId = id;
        entries.push_back(entry);
    }

    if (operationManager_) {
        operationManager_->execute(std::make_unique<BatchCarportCommand>(
            mapManager_, entries, BatchCarportCommand::EOperation::REMOVE));
        return;
    }

    for (int id : targets) {
        Station* station = getStationById(id);
        if (!station) continue;
        station->carport.reset();
        mapManager_->notifyStationPropertyChanged(id);
    }
}

// ==================== 新建区域对话框 ====================

void StationDialogs::createNewRegionDialog(QWidget* parent, int stationId) {
    QDialog dialog(parent);
    dialog.setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    dialog.setWindowTitle(QStringLiteral("新建关联区域 - 站点 %1").arg(stationId));
    dialog.setMinimumSize(350, 150);

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    QHBoxLayout* nameRow = new QHBoxLayout();
    QLabel* nameLabel = new QLabel(QStringLiteral("区域名称:"), &dialog);
    QLineEdit* nameEdit = new QLineEdit(&dialog);
    nameRow->addWidget(nameLabel);
    nameRow->addWidget(nameEdit);
    mainLayout->addLayout(nameRow);

    QHBoxLayout* typeRow = new QHBoxLayout();
    QLabel* typeLabel = new QLabel(QStringLiteral("区域类型:"), &dialog);
    QComboBox* typeCombo = new QComboBox(&dialog);
    typeCombo->addItem(QStringLiteral("关联点"), QVariant::fromValue(static_cast<int>(ERegionType::NODE)));
    typeCombo->addItem(QStringLiteral("关联区域"), QVariant::fromValue(static_cast<int>(ERegionType::ZONE)));
    typeRow->addWidget(typeLabel);
    typeRow->addWidget(typeCombo);
    mainLayout->addLayout(typeRow);

    QHBoxLayout* btnLayout = new QHBoxLayout();
    QPushButton* okBtn = new QPushButton(QStringLiteral("确定"), &dialog);
    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);
    btnLayout->addStretch();
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);
    mainLayout->addLayout(btnLayout);

    QObject::connect(okBtn, &QPushButton::clicked, &dialog, [&]() {
        QString name = nameEdit->text().trimmed();
        if (name.isEmpty()) {
            QMessageBox::warning(&dialog, QStringLiteral("输入错误"), QStringLiteral("请输入区域名称"));
            return;
        }

        Station* station = getStationById(stationId);
        if (!station) return;

        int newRegionId = 0;
        std::set<int> seenIds;
        if (mapManager_->getData()) {
            for (const auto& s : mapManager_->getData()->stations) {
                for (const auto& r : s.regions) {
                    if (r.regionId > newRegionId) {
                        newRegionId = r.regionId;
                    }
                }
            }
        }
        newRegionId++;

        ERegionType type = static_cast<ERegionType>(typeCombo->currentData().toInt());
        station->regions.emplace_back(newRegionId, name.toStdString(), type);
        mapManager_->notifyStationPropertyChanged(stationId);
        emit stationEditCompleted(StationEditLogInfo(stationId, QStringLiteral("新建区域: %1").arg(name), newRegionId));
        dialog.accept();
    });

    QObject::connect(cancelBtn, &QPushButton::clicked, &dialog, [&]() {
        dialog.reject();
    });

    DialogPresenter::exec(&dialog, parent);
}

// ==================== 属性删除方法 ====================

void StationDialogs::removeChargeAttribute(int stationId) {
    Station* station = getStationById(stationId);
    if (!station || !station->charge) return;

    // 备份删除前的站点状态（用于撤销）
    Station oldStation = *station;

    // 执行删除
    station->charge.reset();
    mapManager_->notifyStationPropertyChanged(stationId);

    // 使用 OperationManager 执行（支持撤销）
    if (operationManager_) {
        auto cmd = std::make_unique<ModifyStationFullCommand>(
            mapManager_, stationId, oldStation,
            ModifyStationFullCommand::EAttributeOperation::REMOVE);
        operationManager_->execute(std::move(cmd));
    }
}

void StationDialogs::removeDetectAttribute(int stationId) {
    Station* station = getStationById(stationId);
    if (!station || !station->detect) return;

    Station oldStation = *station;

    station->detect.reset();
    mapManager_->notifyStationPropertyChanged(stationId);

    if (operationManager_) {
        auto cmd = std::make_unique<ModifyStationFullCommand>(
            mapManager_, stationId, oldStation,
            ModifyStationFullCommand::EAttributeOperation::REMOVE);
        operationManager_->execute(std::move(cmd));
    }
}

void StationDialogs::removeConnectAttribute(int stationId) {
    Station* station = getStationById(stationId);
    if (!station || !station->connect) return;

    Station oldStation = *station;

    station->connect.reset();
    mapManager_->notifyStationPropertyChanged(stationId);

    if (operationManager_) {
        auto cmd = std::make_unique<ModifyStationFullCommand>(
            mapManager_, stationId, oldStation,
            ModifyStationFullCommand::EAttributeOperation::REMOVE);
        operationManager_->execute(std::move(cmd));
    }
}

void StationDialogs::removeStopAttribute(int stationId) {
    Station* station = getStationById(stationId);
    if (!station || !station->stop) return;

    Station oldStation = *station;

    station->stop.reset();
    mapManager_->notifyStationPropertyChanged(stationId);

    if (operationManager_) {
        auto cmd = std::make_unique<ModifyStationFullCommand>(
            mapManager_, stationId, oldStation,
            ModifyStationFullCommand::EAttributeOperation::REMOVE);
        operationManager_->execute(std::move(cmd));
    }
}

void StationDialogs::removeWaitAttribute(int stationId) {
    Station* station = getStationById(stationId);
    if (!station || !station->wait) return;

    Station oldStation = *station;

    station->wait.reset();
    mapManager_->notifyStationPropertyChanged(stationId);

    if (operationManager_) {
        auto cmd = std::make_unique<ModifyStationFullCommand>(
            mapManager_, stationId, oldStation,
            ModifyStationFullCommand::EAttributeOperation::REMOVE);
        operationManager_->execute(std::move(cmd));
    }
}

void StationDialogs::removeCarportAttribute(int stationId) {
    Station* station = getStationById(stationId);
    if (!station || !station->carport) return;

    Station oldStation = *station;

    station->carport.reset();
    mapManager_->notifyStationPropertyChanged(stationId);

    if (operationManager_) {
        auto cmd = std::make_unique<ModifyStationFullCommand>(
            mapManager_, stationId, oldStation,
            ModifyStationFullCommand::EAttributeOperation::REMOVE);
        operationManager_->execute(std::move(cmd));
    }
}

} // namespace forklift_nav
