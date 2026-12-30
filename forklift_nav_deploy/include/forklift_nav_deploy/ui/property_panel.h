/**
 * @file property_panel.h
 * @brief 属性面板组件
 */
#ifndef PROPERTY_PANEL_H
#define PROPERTY_PANEL_H

#include <QWidget>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QListWidget>
#include <QLabel>

namespace forklift_nav {

class MapManager;
class OperationManager;
class Station;

class PropertyPanel : public QWidget {
    Q_OBJECT

public:
    explicit PropertyPanel(QWidget* parent = nullptr);
    void setMapManager(MapManager* manager);
    void setOperationManager(OperationManager* manager);  // 设置操作管理器，用于统一日志

public slots:
    void setStation(int stationId);
    void clear();
    void updateReferences(int oldId, int newId);

private slots:
    void onPoseChanged();
    void onFloorChanged(int floor);
    void onPathAdded();
    void onPathRemoved();
    void onPathEdited(QListWidgetItem* item);
    void onActionAdded();
    void onActionRemoved();
    void onChargeToggled(bool checked);
    void onCarportToggled(bool checked);
    void onDetectToggled(bool checked);
    void onConnectToggled(bool checked);
    void onStopToggled(bool checked);
    void onWaitToggled(bool checked);

private:
    void buildStationPropertyForm();
    void updateStationDisplay();
    void updatePathList();
    void updateActionList();

    MapManager* mapManager_;
    OperationManager* operationManager_;  // 操作管理器，用于统一日志
    int currentStationId_;

    // 基本属性
    QLabel* idLabel_;
    QSpinBox* floorSpin_;
    QDoubleSpinBox* posXSpin_;
    QDoubleSpinBox* posYSpin_;
    QDoubleSpinBox* posZSpin_;
    QDoubleSpinBox* yawSpin_;

    // 路线属性
    QListWidget* pathListWidget_;
    // 动作属性
    QListWidget* actionListWidget_;

    // 特殊配置
    QCheckBox* isChargeCheck_;
    QLineEdit* chargeIpEdit_;

    QCheckBox* isCarportCheck_;

    QCheckBox* isDetectCheck_;
    QCheckBox* isConnectCheck_;
    QCheckBox* isStopCheck_;
    QCheckBox* isWaitCheck_;
};

} // namespace forklift_nav

#endif // PROPERTY_PANEL_H
