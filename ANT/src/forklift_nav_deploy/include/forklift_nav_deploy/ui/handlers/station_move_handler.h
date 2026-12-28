/**
 * @file station_move_handler.h
 * @brief 站点移动功能处理器
 *
 * 提供站点键盘移动功能，支持：
 * - 上下左右键沿地图坐标系移动站点
 * - A/D键旋转站点（偏航角）
 * - W/S键抬升/下降站点（Z轴）
 * - Ctrl+方向键沿站点yaw方向移动（仅单选时）
 * - 显示移动步长和旋转步长信息
 *
 * 【重要】日志格式：
 * - 移动站点：移动站点 [站点a、站点b] 向右平移0.5m
 * - 一次按键触发算一次操作，记录一次日志
 */
#ifndef STATION_MOVE_HANDLER_H
#define STATION_MOVE_HANDLER_H

#include <QObject>
#include <QWidget>
#include <QLabel>
#include <QKeyEvent>
#include <vector>
#include <cmath>
#include <ros/node_handle.h>
#include <ros/publisher.h>

#include "forklift_nav_deploy/ui/editor_log_widget.h"

namespace forklift_nav {

class MapManager;
class BoxSelectionHandler;
class VirtualPathHandler;
class EditorLogWidget;
class OperationManager;

/**
 * @brief 移动步长信息结构
 */
struct MoveStepParams {
    double moveStep;     // 移动步长（米），默认0.02
    double rotateStep;   // 旋转步长（弧度），默认2度

    MoveStepParams() : moveStep(0.02), rotateStep(2.0 * M_PI / 180.0) {}
};

/**
 * @brief 站点移动功能处理器
 *
 * 封装站点移动功能的所有状态和逻辑：
 * - 管理移动/旋转步长
 * - 处理键盘事件执行移动/旋转
 * - 发布步长信息UI到RViz
 * - 协调BoxSelectionHandler选择状态
 *
 * 使用方式：
 * 1. 创建实例，设置parent、mapManager和boxSelectionHandler
 * 2. 处理键盘事件，调用 handleKeyPress()
 * 3. 选中有站点时自动显示步长信息
 */
class StationMoveHandler : public QObject {
    Q_OBJECT

public:
    explicit StationMoveHandler(QWidget* parent = nullptr);
    ~StationMoveHandler() override;

    // 设置依赖
    void setMapManager(MapManager* manager);
    void setBoxSelectionHandler(BoxSelectionHandler* handler);
    void setVirtualPathHandler(VirtualPathHandler* handler);
    void setLogWidget(EditorLogWidget* logWidget);
    void setOperationManager(OperationManager* manager);

    // 步长设置
    void setMoveStep(double step);
    void setRotateStep(double radians);
    double getMoveStep() const { return params_.moveStep; }
    double getRotateStep() const { return params_.rotateStep; }

    // 吸收模式：整体旋转预览期间为 true。
    // 此时 move/rotate 直接修改 MapData（不建命令、不记日志），
    // 让快捷键效果并入整体旋转预览，由整体旋转的"应用"一次性提交为一条撤销。
    void setAbsorbMode(bool absorb) { absorbMode_ = absorb; }
    bool absorbMode() const { return absorbMode_; }

    // 键盘事件处理
    bool handleKeyPress(int key, bool ctrlPressed, bool shiftPressed);

    // 获取选中的站点数量
    int getSelectedCount() const;
    bool hasSelection() const;

    // 刷新UI显示
    void refreshInfoLabel();
    void showInfoLabel();
    void hideInfoLabel();

signals:
    // 站点位置变化信号
    void stationsMoved(const std::vector<int>& stationIds);
    // 步长变化信号
    void stepChanged(double moveStep, double rotateStep);

private:
    // 移动站点（带方向信息）
    void moveSelectedStations(double dx, double dy, double dz, EMoveDirection direction);
    void rotateSelectedStations(double dYaw);
    void moveSelectedStationsAlongYaw(double distance);
    void moveSelectedStationsAlongYawLeft(double distance);   // 沿yaw左侧移动
    void moveSelectedStationsAlongYawRight(double distance);  // 沿yaw右侧移动

    // 记录移动日志
    void logMove(EMoveDirection direction, double delta, bool isRotation = false);

    // 发布信息标签
    void updateInfoLabel();
    void publishInfoMarker();

    // 刷新高亮和虚拟路径显示
    void refreshVisualization();

    // 检查是否有选择
    bool hasSelectedStations() const;
    std::vector<int> getSelectedStationIds() const;

    // 工具方法
    double normalizeAngle(double angle);
    double degToRad(double deg);

    // 步长参数
    MoveStepParams params_;

    // 依赖
    MapManager* mapManager_;
    BoxSelectionHandler* boxSelectionHandler_;
    VirtualPathHandler* virtualPathHandler_;
    EditorLogWidget* logWidget_;  // 日志记录器
    OperationManager* operationManager_;  // 操作管理器（用于撤销/恢复）

    // 吸收模式：整体旋转预览期间为 true，快捷键效果并入预览、不单独撤销
    bool absorbMode_ = false;

    // UI
    QLabel* moveInfoLabel_;
    QWidget* parentWidget_;  // 保存父窗口指针

    // ROS
    ros::NodeHandle nh_;
    ros::Publisher moveInfoPub_;
};

}  // namespace forklift_nav

#endif  // STATION_MOVE_HANDLER_H
