/**
 * @file context_menu_handler.h
 * @brief 右键上下文菜单功能处理器
 *
 * 提供地图编辑模式下的右键上下文菜单功能，支持：
 * - 单点右键菜单：删除站点/路径、修改位姿/楼层、属性操作、关联区域
 * - 多点右键菜单：批量删除、批量修改楼层、批量关联区域、设置默认参数
 */
#ifndef CONTEXT_MENU_HANDLER_H
#define CONTEXT_MENU_HANDLER_H

#include <QObject>
#include <QMenu>
#include <QPoint>
#include <QPointer>
#include <QWidget>
#include <QDialog>
#include <vector>
#include <memory>
#include <set>
#include <algorithm>

namespace forklift_nav {

class MapManager;
class StationDialogs;
class BoxSelectionHandler;
class VirtualPathHandler;
struct Station;
struct RegionInfo;
enum class ERegionType;

/**
 * @brief 虚拟路径默认参数设置
 *
 * 用于存储虚拟路径生成时的默认参数：
 * - 默认生成路径时的速度
 * - 默认移动距离（用于键盘移动站点）
 * - 默认旋转角度（用于键盘旋转站点）
 */
struct VirtualPathSettings {
    double defaultSpeed;      // 默认生成路径的速度（km/h），与 initpaths.txt 单位一致
    double defaultMoveStep;   // 默认移动步长（米），默认0.02
    double defaultRotateStep; // 默认旋转步长（度），默认2.0

    VirtualPathSettings()
        : defaultSpeed(1.8),
          defaultMoveStep(0.02),
          defaultRotateStep(2.0) {}
};

/**
 * @brief 上下文菜单动作类型
 */
enum class EContextMenuAction {
    // 删除操作
    DeleteStation,
    DeleteOutgoingPath,
    DeleteIncomingPath,
    DeleteSelectedStations,

    // 修改操作
    ModifyPose,
    ModifyFloor,
    ModifyPath,
    ModifySelectedStationsFloor,

    // 属性操作
    AddCharge, RemoveCharge, ModifyCharge,
    AddDetect, RemoveDetect, ModifyDetect,
    AddConnect, RemoveConnect, ModifyConnect,
    AddStop, RemoveStop, ModifyStop,
    AddWait, RemoveWait, ModifyWait,
    AddCarport, RemoveCarport, ModifyCarport,

    // 区域操作
    AddToRegion,
    RemoveFromRegion,
    CreateNewRegion,

    // 路径转换
    ConvertToRealPath
};

/**
 * @brief 上下文菜单处理器回调接口
 */
class IContextMenuCallback {
public:
    virtual ~IContextMenuCallback() = default;
    virtual void onContextMenuDataChanged() = 0;
    virtual void onContextMenuStationDeleted(int stationId) = 0;
    virtual void onContextMenuStationsDeleted(const std::vector<int>& stationIds) = 0;
    virtual void onContextMenuBoxSelectionCleared() = 0;
    virtual void onContextMenuShowPoseEditDialog(int stationId) = 0;
    virtual void onContextMenuShowFloorEditDialog(int stationId) = 0;
    virtual void onContextMenuShowMultiFloorEditDialog(const std::vector<int>& stationIds) = 0;
    virtual void onContextMenuShowSelectivePathTypeDialog(const std::vector<std::pair<int, int>>& paths) = 0;
    virtual void onContextMenuShowChargeConfigDialog(int stationId) = 0;
    virtual void onContextMenuShowDetectConfigDialog(int stationId) = 0;
    virtual void onContextMenuShowConnectConfigDialog(int stationId) = 0;
    virtual void onContextMenuShowStopConfigDialog(int stationId) = 0;
    virtual void onContextMenuShowWaitConfigDialog(int stationId) = 0;
    virtual void onContextMenuShowCarportConfigDialog(int stationId) = 0;
    virtual void onContextMenuShowMultiCarportConfigDialog(const std::vector<int>& stationIds, bool modify) = 0;
    virtual void onContextMenuRemoveMultiCarportAttribute(const std::vector<int>& stationIds) = 0;
    virtual void onContextMenuShowNewRegionAndAddDialog(int stationId) = 0;
    virtual void onContextMenuShowMultiNewRegionAndAddDialog(const std::vector<int>& stationIds) = 0;
    virtual void onContextMenuShowSelectiveStationDeleteDialog(const std::vector<int>& stationIds) = 0;
    virtual void onContextMenuShowSelectivePathDeleteDialog(const std::vector<std::pair<int, int>>& paths) = 0;
    virtual void onContextMenuReeditCurvePath(const std::vector<int>& stationIds) = 0;

    // 日志回调 - 用于记录右键菜单触发的操作
    virtual void onContextMenuLogOperation(const QString& description, int stationId, int relatedId = -1) = 0;

    // 批量删除回调 - 用于触发 EditorModeWidget 的批量删除（支持撤销和统一日志）
    virtual void onContextMenuDeleteStations(const std::vector<int>& stationIds) = 0;
    virtual void onContextMenuDeletePaths(const std::vector<std::pair<int, int>>& paths) = 0;

    // 批量从区域移除站点回调 - 用于触发 EditorModeWidget 的批量移除（支持撤销）
    virtual void onContextMenuRemoveStationsFromRegion(const std::vector<int>& stationIds, int regionId, const std::string& regionName) = 0;

    // 批量添加到区域回调 - 用于触发 EditorModeWidget 的批量添加（支持撤销）
    virtual void onContextMenuAddStationsToRegion(const std::vector<int>& stationIds, int regionId, const std::string& regionName) = 0;
};

/**
 * @brief 右键上下文菜单处理器
 *
 * 封装右键上下文菜单的所有状态和逻辑：
 * - 管理单点/多点右键菜单
 * - 创建和管理各种子菜单（删除、修改、属性、区域）
 * - 通过回调接口与外部交互
 */
class ContextMenuHandler : public QObject {
    Q_OBJECT

public:
    explicit ContextMenuHandler(IContextMenuCallback* callback, QWidget* dialogParent,
                                QObject* parent = nullptr);
    ~ContextMenuHandler() override;

    void setMapManager(MapManager* manager);
    void setStationDialogs(StationDialogs* dialogs);
    void setBoxSelectionHandler(BoxSelectionHandler* handler);
    void setVirtualPathHandler(VirtualPathHandler* handler);

    // 设置参数获取/设置
    VirtualPathSettings getSettings() const { return settings_; }
    void setSettings(const VirtualPathSettings& settings);
    void loadSettings();
    void saveSettings() const;

    void showSingleStationMenu(int stationId, const QPoint& globalPos);
    void showMultiStationMenu(const std::vector<int>& stationIds, const QPoint& globalPos);

signals:
    void settingsChanged(const VirtualPathSettings& settings);

private:
    void applyMenuStyle(QMenu* menu);

    Station* getStationById(int stationId) const;
    bool hasOutgoingPaths(int stationId) const;
    std::vector<RegionInfo> getAllRegions() const;
    std::vector<RegionInfo> getRegionsForStation(int stationId) const;
    bool isStationInRegion(int stationId, int regionId) const;

    void addStationToRegion(int stationId, int regionId, bool log = true);
    void removeStationFromRegion(int stationId, int regionId, bool log = true);
    void deleteSingleStation(int stationId);
    void deleteSelectedStations(const std::vector<int>& stationIds);

    // 单点菜单
    void createDeleteSubmenu(QMenu* parentMenu, Station* station, int stationId);
    void createModifySubmenu(QMenu* parentMenu, Station* station, int stationId);
    void createAttributeSubmenu(QMenu* parentMenu, Station* station, int stationId);
    void createRegionSubmenu(QMenu* parentMenu, Station* station, int stationId);

    void addAttributeOptions(QMenu* addMenu, Station* station, int stationId);
    void removeAttributeOptions(QMenu* removeMenu, Station* station, int stationId);
    void modifyAttributeOptions(QMenu* modifyMenu, Station* station, int stationId);
    void addToRegionOptions(QMenu* addMenu, Station* station, int stationId);
    void removeFromRegionOptions(QMenu* removeMenu, Station* station, int stationId);
    void removeEntireRegionOptions(QMenu* removeMenu);

    // 多点菜单
    void createMultiDeleteSubmenu(QMenu* parentMenu, const std::vector<int>& stationIds);
    void createMultiModifySubmenu(QMenu* parentMenu, const std::vector<int>& stationIds, const std::vector<std::pair<int, int>>& paths);
    void createMultiRegionSubmenu(QMenu* parentMenu, const std::vector<int>& stationIds);
    void createMultiSettingsSubmenu(QMenu* parentMenu);
    void createMultiAttributeSubmenu(QMenu* parentMenu, const std::vector<int>& stationIds);

    void addMultiToRegionOptions(QMenu* addMenu, const std::vector<int>& stationIds);
    void removeMultiFromRegionOptions(QMenu* removeMenu, const std::vector<int>& stationIds);
    bool canStationsBeOrderedAsPath(const std::vector<int>& stationIds) const;
    std::vector<int> buildOrderedPathSequence(const std::vector<int>& stationIds) const;

    // 设置对话框
    void showSettingsDialog();
    void applySettings(const VirtualPathSettings& newSettings);

    // 设置数据
    VirtualPathSettings settings_;
    static const QString SETTINGS_FILE_NAME;

    IContextMenuCallback* callback_;
    QPointer<QWidget> dialogParent_;
    MapManager* mapManager_;
    StationDialogs* stationDialogs_;
    BoxSelectionHandler* boxSelectionHandler_;
    VirtualPathHandler* virtualPathHandler_;

    int currentStationId_;
    std::vector<int> currentMultiStationIds_;
};

} // namespace forklift_nav

#endif // CONTEXT_MENU_HANDLER_H
