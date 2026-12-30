/**
 * @file station_module.h
 * @brief 站点模块 - 负责站点添加功能，包括基于车辆当前位姿添加和批量添加
 *
 * 模块功能：
 * 1. 订阅 /current_pose 话题，获取车辆当前位姿
 * 2. 基于车辆当前位姿添加站点
 * 3. 批量添加站点（可设置距离、方向）
 *
 * 设计原则：
 * - 独立模块化设计，可复用
 * - 通过 OperationManager 执行操作，支持撤销/恢复
 * - 提供信号通知 UI 更新
 */
#ifndef STATION_MODULE_H
#define STATION_MODULE_H

#include <QObject>
#include <QWidget>
#include <QDialog>
#include <QFrame>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QComboBox>
#include <QPushButton>
#include <QCheckBox>
#include <QRadioButton>
#include <QButtonGroup>
#include <QGroupBox>
#include <QDialogButtonBox>
#include <QMutex>
#include <QTimer>

#include <ros/ros.h>
#include <ros/subscriber.h>
#include <ros/publisher.h>
#include <geometry_msgs/PoseStamped.h>
#include <visualization_msgs/MarkerArray.h>

#include <vector>
#include <memory>

namespace forklift_nav {

// Forward declarations
class MapManager;
class OperationManager;
class RvizEmbedWidget;

/**
 * @brief 站点添加方向枚举
 */
enum class EStationAddDirection {
    FORWARD,     // 前进方向（基于车辆航向）
    BACKWARD,    // 后退方向
    LEFT,        // 左侧
    RIGHT,       // 右侧
    FORWARD_LEFT,    // 左前方
    FORWARD_RIGHT,   // 右前方
    BACKWARD_LEFT,   // 左后方
    BACKWARD_RIGHT,  // 右后方
    CUSTOM_ANGLE     // 自定义角度
};


/**
 * @brief 批量添加基准类型枚举
 */
enum class EStationAddBaseType {
    VEHICLE_POSE,    // 以车辆当前位置为基准
    SELECTED_STATION  // 以选中的站点为基准
};

/**
 * @brief 批量添加参数结构
 */
struct BatchAddParams {
    int count = 1;
    double distance = 2.0;
    EStationAddDirection direction = EStationAddDirection::FORWARD;
    double customAngle = 0.0;
    bool useVehiclePose = true;
    bool alignWithVehicle = false;
    EStationAddBaseType baseType = EStationAddBaseType::VEHICLE_POSE;
    int baseStationId = -1;
    double baseStationYaw = 0.0;
};

/**
 * @brief 车辆当前位姿信息
 */
struct VehiclePoseInfo {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double roll = 0.0;
    double pitch = 0.0;
    double yaw = 0.0;
    double qx = 0.0;
    double qy = 0.0;
    double qz = 0.0;
    double qw = 1.0;
    bool valid = false;
    ros::Time timestamp;
};

/**
 * @brief 站点模块
 *
 * 负责站点添加功能的核心模块：
 * - 订阅车辆位姿
 * - 管理站点添加对话框
 * - 执行批量添加操作
 */
class StationModule : public QObject {
    Q_OBJECT

public:
    explicit StationModule(QObject* parent = nullptr);
    ~StationModule() override;

    void initialize(MapManager* mapManager,
                    OperationManager* operationManager,
                    RvizEmbedWidget* rvizWidget);

    const VehiclePoseInfo& getVehiclePose() const { return vehiclePose_; }
    bool isVehiclePoseValid() const { return vehiclePose_.valid; }

    QDialog* getBatchAddDialog(QWidget* parent);
    void addStationAtVehiclePose(QWidget* parent, int floor);
    std::vector<int> batchAddStations(QWidget* parent, int floor, const BatchAddParams& params);
    void refreshStationList();
    void setCurrentFloor(int floor);

signals:
    void requestPreviewUpdate();
    void updateVehiclePoseLabel(const VehiclePoseInfo& pose);
    void vehiclePoseUpdated(const VehiclePoseInfo& pose);
    void batchAddCompleted(const std::vector<int>& stationIds, int count);
    void stationAdded(int stationId);

private slots:
    void onBatchAddConfirmed();
    void onBatchAddCancelled();
    void onUpdateVehiclePoseLabel(const VehiclePoseInfo& pose);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void initRosSubscriptions();
    void onVehiclePoseCallback(const geometry_msgs::PoseStamped::ConstPtr& msg);

    std::tuple<double, double, double> calculatePosition(
        double baseX, double baseY, double baseYaw,
        EStationAddDirection direction, double distance, double customAngle = 0.0);

    std::tuple<double, double, double, double, double, double, double> calculatePositionWithQuaternion(
        double baseX, double baseY, double baseYaw,
        double baseQx, double baseQy, double baseQz, double baseQw, double baseZ,
        EStationAddDirection direction, double distance, double customAngle = 0.0,
        bool alignWithStation = false);

    QDialog* createSingleAddDialog(QWidget* parent, int floor);
    void updatePreview();
    void updateStationPoseLabel(int stationId);
    void clearPreviewMarkers();
    void updatePreviewMarkers();

    MapManager* mapManager_;
    OperationManager* operationManager_;
    RvizEmbedWidget* rvizWidget_;

    ros::NodeHandle* rosNode_;
    ros::Subscriber vehiclePoseSub_;
    ros::Publisher previewMarkerPub_;
    VehiclePoseInfo vehiclePose_;
    QMutex vehiclePoseMutex_;

    std::vector<std::tuple<double, double, double, double, double, double, double>> previewPositions_;
    bool previewEnabled_ = false;

    QDialog* batchAddDialog_;
    BatchAddParams batchAddParams_;
    int currentFloor_;

    QSpinBox* countSpinBox_;
    QDoubleSpinBox* distanceSpinBox_;
    QComboBox* directionComboBox_;
    QDoubleSpinBox* customAngleSpinBox_;
    QCheckBox* useVehiclePoseCheckBox_;
    QCheckBox* alignWithVehicleCheckBox_;
    QCheckBox* enablePreviewCheckBox_;
    QLabel* vehiclePoseLabel_;
    QLabel* previewLabel_;
    QTimer* previewUpdateTimer_;
    QTimer* previewPeriodicTimer_;  // 1Hz 周期性更新定时器

    QComboBox* baseTypeCombo_;
    QComboBox* stationComboBox_;
    QCheckBox* alignWithStationCheckBox_;
    QLabel* stationPoseLabel_;

    bool useVehiclePoseAsBase_ = true;
};

} // namespace forklift_nav

#endif // STATION_MODULE_H
