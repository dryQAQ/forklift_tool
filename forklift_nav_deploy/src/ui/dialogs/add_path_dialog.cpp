#include "forklift_nav_deploy/ui/dialogs/add_path_dialog.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QMessageBox>

namespace forklift_nav {

AddPathDialog::AddPathDialog(MapManager* mapManager, QWidget* parent)
    : QDialog(parent),
      mapManager_(mapManager) {

    setWindowTitle(QStringLiteral("添加路径"));
    setWindowFlags(Qt::Dialog | Qt::WindowStaysOnTopHint | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
    setModal(false);  // 非模态对话框
    setMinimumWidth(400);
    setSizeGripEnabled(true);

    // 支持拖拽移动
    setAttribute(Qt::WA_DeleteOnClose);

    setupUi();

    // 初始化时更新站点位置显示
    validateInputs();
}

void AddPathDialog::setupUi() {
    QVBoxLayout* mainLay = new QVBoxLayout(this);
    mainLay->setSpacing(10);

    // ===== 站点选择区域 =====
    QGroupBox* stationGroup = new QGroupBox(QStringLiteral("站点选择"), this);
    QGridLayout* stationLayout = new QGridLayout(stationGroup);

    stationLayout->addWidget(new QLabel(QStringLiteral("起点站点ID:")), 0, 0);
    startStationIdBox_ = new QSpinBox(this);
    startStationIdBox_->setRange(0, 9999);
    startStationIdBox_->setValue(0);
    connect(startStationIdBox_, QOverload<int>::of(&QSpinBox::valueChanged), this, &AddPathDialog::validateInputs);
    stationLayout->addWidget(startStationIdBox_, 0, 1);

    startPositionLabel_ = new QLabel(QStringLiteral("位置: -"), this);
    stationLayout->addWidget(startPositionLabel_, 0, 2, 1, 2);

    stationLayout->addWidget(new QLabel(QStringLiteral("终点站点ID:")), 1, 0);
    endStationIdBox_ = new QSpinBox(this);
    endStationIdBox_->setRange(0, 9999);
    endStationIdBox_->setValue(1);
    connect(endStationIdBox_, QOverload<int>::of(&QSpinBox::valueChanged), this, &AddPathDialog::validateInputs);
    stationLayout->addWidget(endStationIdBox_, 1, 1);

    endPositionLabel_ = new QLabel(QStringLiteral("位置: -"), this);
    stationLayout->addWidget(endPositionLabel_, 1, 2, 1, 2);

    mainLay->addWidget(stationGroup);

    // ===== 路径方向区域 =====
    QGroupBox* directionGroup = new QGroupBox(QStringLiteral("路径方向"), this);
    QVBoxLayout* directionLayout = new QVBoxLayout(directionGroup);

    bidirectionalRadio_ = new QRadioButton(QStringLiteral("双向 (两条路径)"), this);
    bidirectionalRadio_->setChecked(true);
    directionLayout->addWidget(bidirectionalRadio_);

    outgoingRadio_ = new QRadioButton(QStringLiteral("出去 (仅起点→终点)"), this);
    directionLayout->addWidget(outgoingRadio_);

    incomingRadio_ = new QRadioButton(QStringLiteral("进去 (仅终点→起点)"), this);
    directionLayout->addWidget(incomingRadio_);

    mainLay->addWidget(directionGroup);

    // ===== 状态提示 =====
    statusLabel_ = new QLabel(this);
    statusLabel_->setStyleSheet(QStringLiteral("color: #666;"));
    mainLay->addWidget(statusLabel_);

    // ===== 按钮区域 =====
    QHBoxLayout* btnLay = new QHBoxLayout();
    btnLay->addStretch();

    confirmBtn_ = new QPushButton(QStringLiteral("确认"), this);
    confirmBtn_->setDefault(true);
    connect(confirmBtn_, &QPushButton::clicked, this, &AddPathDialog::onConfirmClicked);
    btnLay->addWidget(confirmBtn_);

    cancelBtn_ = new QPushButton(QStringLiteral("取消"), this);
    connect(cancelBtn_, &QPushButton::clicked, this, &AddPathDialog::onCancelClicked);
    btnLay->addWidget(cancelBtn_);

    mainLay->addLayout(btnLay);
}

void AddPathDialog::validateInputs() {
    int startId = startStationIdBox_->value();
    int endId = endStationIdBox_->value();

    // 更新起点位置显示
    auto startStation = mapManager_->getStation(startId);
    if (startStation) {
        startPositionLabel_->setText(QStringLiteral("位置: (%.1f, %.1f)")
            .arg(startStation->pose.position.x)
            .arg(startStation->pose.position.y));
    } else {
        startPositionLabel_->setText(QStringLiteral("位置: 不存在"));
    }

    // 更新终点位置显示
    auto endStation = mapManager_->getStation(endId);
    if (endStation) {
        endPositionLabel_->setText(QStringLiteral("位置: (%.1f, %.1f)")
            .arg(endStation->pose.position.x)
            .arg(endStation->pose.position.y));
    } else {
        endPositionLabel_->setText(QStringLiteral("位置: 不存在"));
    }

    // 检查路径是否已存在
    QString status;
    QColor statusColor("#666");

    if (startId == endId) {
        status = QStringLiteral("起点和终点不能相同");
        statusColor = QColor("#c00");
    } else if (!startStation || !endStation) {
        // 站点不存在，跳过路径检查
        status = QStringLiteral("请选择有效的起点和终点站点");
        statusColor = QColor("#c00");
    } else {
        // 检查路径是否已存在
        const OutgoingPath* path1 = startStation->getPathTo(endId);
        const OutgoingPath* path2 = endStation->getPathTo(startId);

        if (path1) {
            status = QStringLiteral("路径 %1→%2 已存在").arg(startId).arg(endId);
            statusColor = QColor("#c00");
        }
        if (path2) {
            if (!status.isEmpty()) status += "\n";
            status += QStringLiteral("路径 %2→%1 已存在").arg(startId).arg(endId);
            statusColor = QColor("#c00");
        }
        if (!path1 && !path2) {
            status = QStringLiteral("可以添加路径 %1→%2").arg(startId).arg(endId);
            statusColor = QColor("#060");
        }
    }

    statusLabel_->setText(status);
    statusLabel_->setStyleSheet(QStringLiteral("color: %1;").arg(statusColor.name()));

    confirmBtn_->setEnabled(startId != endId && startStation && endStation);
}

AddPathDialog::PathDirection AddPathDialog::getPathDirection() const {
    if (bidirectionalRadio_->isChecked()) {
        return PathDirection::BIDIRECTIONAL;
    } else if (outgoingRadio_->isChecked()) {
        return PathDirection::OUTGOING;
    } else {
        return PathDirection::INCOMING;
    }
}

void AddPathDialog::onConfirmClicked() {
    int startId = startStationIdBox_->value();
    int endId = endStationIdBox_->value();
    PathDirection direction = getPathDirection();

    // 验证站点是否存在
    auto startStation = mapManager_->getStation(startId);
    auto endStation = mapManager_->getStation(endId);

    if (!startStation || !endStation) {
        QMessageBox::warning(this, QStringLiteral("错误"), QStringLiteral("站点不存在！"));
        return;
    }

    if (startId == endId) {
        QMessageBox::warning(this, QStringLiteral("错误"), QStringLiteral("起点和终点不能相同！"));
        return;
    }

    // 转换方向枚举为 int: 0=双向, 1=出去, 2=进去
    int directionInt = 0;
    switch (direction) {
        case PathDirection::BIDIRECTIONAL: directionInt = 0; break;
        case PathDirection::OUTGOING: directionInt = 1; break;
        case PathDirection::INCOMING: directionInt = 2; break;
    }

    // 发送信号，通知路径添加
    emit pathAdded(startId, endId, directionInt);

    // 关闭对话框
    accept();
}

void AddPathDialog::onCancelClicked() {
    reject();
}

// 重写mousePressEvent以支持拖拽移动
void AddPathDialog::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        dragPosition_ = event->globalPos() - frameGeometry().topLeft();
        event->accept();
    }
}

// 重写mouseMoveEvent以支持拖拽移动
void AddPathDialog::mouseMoveEvent(QMouseEvent* event) {
    if (event->buttons() & Qt::LeftButton) {
        move(event->globalPos() - dragPosition_);
        event->accept();
    }
}

}  // namespace forklift_nav
