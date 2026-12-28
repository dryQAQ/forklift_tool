/**
 * @file station_dialogs.h
 * @brief 站点对话框模块
 *
 * 封装所有站点相关的对话框，包括：
 * - 站点属性配置对话框（充电点、识别点、对接点、停止点、等待点、库位点）
 * - 站点信息编辑对话框（位姿编辑、楼层编辑）
 */
#ifndef STATION_DIALOGS_H
#define STATION_DIALOGS_H

#include <QDialog>
#include <QWidget>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QPushButton>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QTableWidget>
#include <QHeaderView>
#include <QMessageBox>
#include <vector>
#include <memory>

namespace forklift_nav {

class MapManager;
class OperationManager;

enum class ERegionType;
enum class EActionType;
struct Station;
struct ChargeConfig;
struct DetectConfig;
struct ConnectConfig;
struct StopConfig;
struct WaitConfig;
struct CarportConfig;
struct ModuleBind;
struct CarportAction;
struct RegionInfo;

/**
 * @brief 站点编辑日志信息结构
 *
 * 用于统一记录站点编辑操作的日志信息。
 * 当对话框完成编辑时，emit 此结构体作为信号参数。
 */
struct StationEditLogInfo {
    int stationId;              // 被编辑的站点ID
    QString editDescription;    // 编辑操作的描述（用于日志显示）
    int relatedId;             // 相关ID（路径目标站点ID、区域ID等，无则为-1）
    int oldValue;              // 旧值（用于记录变更前的值，如旧楼层）
    int newValue;              // 新值（用于记录变更后的值，如新楼层）

    // 便捷构造函数
    StationEditLogInfo(int id, const QString& desc)
        : stationId(id), editDescription(desc), relatedId(-1), oldValue(0), newValue(0) {}
    StationEditLogInfo(int id, const QString& desc, int relId)
        : stationId(id), editDescription(desc), relatedId(relId), oldValue(0), newValue(0) {}
    StationEditLogInfo(int id, const QString& desc, int oldV, int newV)
        : stationId(id), editDescription(desc), relatedId(-1), oldValue(oldV), newValue(newV) {}
};

/**
 * @brief 站点对话框管理器
 *
 * 提供所有站点相关对话框的创建和显示功能
 */
class StationDialogs : public QObject {
    Q_OBJECT

public:
    explicit StationDialogs(QObject* parent = nullptr);
    ~StationDialogs() override;

    void setMapManager(MapManager* manager);
    void setOperationManager(OperationManager* manager);

    // 站点编辑对话框
    void showPoseEditDialog(QWidget* parent, int stationId);
    void showFloorEditDialog(QWidget* parent, int stationId);

    // 属性配置对话框
    void showChargeConfigDialog(QWidget* parent, int stationId);
    void showDetectConfigDialog(QWidget* parent, int stationId);
    void showConnectConfigDialog(QWidget* parent, int stationId);
    void showStopConfigDialog(QWidget* parent, int stationId);
    void showWaitConfigDialog(QWidget* parent, int stationId);
    void showCarportConfigDialog(QWidget* parent, int stationId);

    /**
     * @brief 多站点库位属性配置对话框（复用单站点对话框）
     * @param modify true 表示“修改属性”（仅作用于已有库位属性的站点），false 表示“添加属性”
     */
    void showMultiCarportConfigDialog(QWidget* parent, const std::vector<int>& stationIds, bool modify);

    /**
     * @brief 批量删除库位属性（弹窗确认后通过 OperationManager 执行，支持一次撤销）
     */
    void removeMultiCarportAttribute(QWidget* parent, const std::vector<int>& stationIds);

    // 区域对话框
    void showNewRegionAndAddDialog(QWidget* parent, int stationId);

    // 属性添加/删除方法（供EditorModeWidget调用）
    void addChargeAttribute(int stationId);
    void addDetectAttribute(int stationId);
    void addConnectAttribute(int stationId);
    void addStopAttribute(int stationId);
    void addWaitAttribute(int stationId);
    void addCarportAttribute(int stationId);
    void removeChargeAttribute(int stationId);
    void removeDetectAttribute(int stationId);
    void removeConnectAttribute(int stationId);
    void removeStopAttribute(int stationId);
    void removeWaitAttribute(int stationId);
    void removeCarportAttribute(int stationId);

signals:
    /**
     * @brief 站点编辑完成信号
     *
     * 当任何对话框完成编辑（点击确定）时 emit 此信号。
     * 接收者应使用 editDescription 来记录日志。
     *
     * @param info 编辑信息结构体，包含站点ID、编辑描述、相关ID等
     */
    void stationEditCompleted(const StationEditLogInfo& info);

private:
    MapManager* mapManager_;
    OperationManager* operationManager_;

    // 辅助方法
    Station* getStationById(int stationId) const;

    // 充电配置对话框实现
    void createChargeConfigDialog(QWidget* parent, Station* station, int stationId);

    // 识别配置对话框实现
    void createDetectConfigDialog(QWidget* parent, Station* station, int stationId);

    // 对接配置对话框实现
    void createConnectConfigDialog(QWidget* parent, Station* station, int stationId);

    // 停止配置对话框实现
    void createStopConfigDialog(QWidget* parent, Station* station, int stationId);

    // 等待配置对话框实现
    void createWaitConfigDialog(QWidget* parent, Station* station, int stationId);

    // 库位配置对话框实现（单站点与多站点共用；modify 为 true 时仅作用于已有库位属性的站点）
    void createCarportConfigDialog(QWidget* parent, const std::vector<int>& stationIds, bool modify);

    // 位姿编辑对话框实现
    void createPoseEditDialog(QWidget* parent, Station* station, int stationId);

    // 楼层编辑对话框实现
    void createFloorEditDialog(QWidget* parent, Station* station, int stationId);

    // 新建区域对话框实现
    void createNewRegionDialog(QWidget* parent, int stationId);

    // 统一的通知方法（在对话框确认时调用）
    void notifyStationEdit(int stationId, const QString& description);
    void notifyStationEdit(int stationId, const QString& description, int relatedId);
    void notifyStationEdit(int stationId, const QString& description, int oldValue, int newValue);
};

} // namespace forklift_nav

#endif // STATION_DIALOGS_H
