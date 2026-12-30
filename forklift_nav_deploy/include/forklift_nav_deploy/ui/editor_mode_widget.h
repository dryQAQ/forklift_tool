/**
 * @file editor_mode_widget.h
 * @brief 地图编辑模式：全窗 RViz + 黑色浮层控件（白字），布局参考 ui设计/编辑模式
 */
#ifndef FORKLIFT_NAV_DEPLOY_EDITOR_MODE_WIDGET_H
#define FORKLIFT_NAV_DEPLOY_EDITOR_MODE_WIDGET_H

#include <QWidget>
#include <QDialog>
#include <QKeyEvent>
#include <QPointF>
#include <QMenu>
#include <QResizeEvent>
#include <QPoint>
#include <QProgressDialog>
#include <vector>
#include <set>
#include <map>
#include <string>
#include <memory>
#include "forklift_nav_deploy/ui/editor_session_page.h"

#include <ros/publisher.h>
#include <visualization_msgs/MarkerArray.h>
#include <geometry_msgs/Pose.h>

#include "forklift_nav_deploy/ui/handlers/context_menu_handler.h"
#include "forklift_nav_deploy/ui/undo_redo/undo_redo_manager.h"

class QResizeEvent;
class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;
class QTimer;
class QToolButton;
class QListWidget;
class QListWidgetItem;
class QMessageBox;

namespace forklift_nav {

class MapManager;
class RvizEmbedWidget;
class EditorSearchDialog;
class RulerMeasureHandler;
class VirtualPathHandler;
class BoxSelectionHandler;
class EditorLayoutManager;
class RvizMarkerPublisher;
class StationDialogs;
class ContextMenuHandler;
class StationMoveHandler;
class EditorLogWidget;
class EditorActionSet;
class OperationManager;
class UndoRedoManager;
class StationModule;
class CurvePathDialog;  // 曲线路径对话框
class CurvePathPanel;   // 曲线路径浮动面板
class CurveControlHandler;  // 曲线控制处理器
class EditorPointCloudController;
struct Station;
struct MapData;
struct RegionInfo;
struct StationEditLogInfo;
enum class ERegionType;

class EditorModeWidget : public QWidget, public IContextMenuCallback, public IEditorSessionPage {
  Q_OBJECT

public:
  explicit EditorModeWidget(const QString& defaultMapDir = QString(), QWidget* parent = nullptr);
  ~EditorModeWidget() override;
  
  // 公开方法，供外部调用
  void forceRefreshEditorRviz();    // 强制刷新编辑器 RViz
  void clearRvizMarkers();           // 清除编辑器 RViz 标记（切换页面时调用）
  void triggerUpdateRvizMarkers();   // 触发刷新 RViz 标记
  bool isDirty() const override { return dirty_; }
  void newDocument() override { newTxtDocument(); }
  void openDocument() override { onImportMap(); }
  /** 保存入口：内部自行拦截重入（Ctrl+S 在模态提示框打开时仍可能再次触发）。 */
  bool saveSession();
  SaveResult save() override;
  SaveResult saveAs() override;
  void discardChanges() override;
  void activateSession();
  void deactivateSession();
  void activate() override { activateSession(); }
  void deactivate() override { deactivateSession(); }
  void setPointCloudDisplayMode(PointCloudDisplayMode mode,
                                bool importedDataAvailable) override;
  QString currentDirectory() const { return defaultMapDir_; }
  std::optional<RenderSnapshot> savedSnapshot() const override;

signals:
  void exitEditRequested();
  void mapDirectoryChanged(const QString& dir);

protected:
  void resizeEvent(QResizeEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;

private slots:
  void flushRvizMarkers();
  void onExitEdit();
  void onSaveMapTriggered();  // Ctrl+S 保存地图（带备份）
  void onImportPointCloud();
  void onExportPcdImage();
  void onImportMap();
  void onToolStationToggled(bool on);
  void onFloorSelectionChanged(int index);
  void updateFloorCombo();
  void onViewChanged(int index);  // 视角切换
  void onToolRouteToggled(bool on);
  void onAddPathRequested(int fromId, int toId, int direction);  // 添加路径对话框请求
  void onToolCurvePathClicked();  // 添加曲线路径按钮点击
  void onReeditCurvePathRequested(const std::vector<int>& stationIds);  // 按现有站点序列二次编辑曲线路径
  void onMapDataChanged();
  void onStationPropertyChanged(int stationId);
  void onPathsRemoved(const std::vector<std::pair<int, int>>& paths);
  void onPathsAdded(const std::vector<std::pair<int, int>>& paths);
  void onStationsAdded(const std::vector<int>& stationIds);
  void onMapLoadSuccess(const QString& mapName);
  void onMapLoadFailed(const QString& error);
  void onCarportNameDuplicateError(const QString& carportName);
  void onSearchPoint();

  // 曲线路径面板相关槽函数
  void onCurvePathPanelShown();
  void onCurvePathPanelHidden();
  void onCurvePathCreated(const std::vector<int>& stationIds,
                         const std::vector<std::pair<int, int>>& paths);
  void onCurvePathCancelled();

  // 右键菜单相关槽函数
  void onStationRightClicked(int stationId, const QPoint& globalPos);
  void onMultiStationRightClicked(const std::vector<int>& stationIds, const QPoint& globalPos);
  void onStationContextMenuAction(QAction* action);
  void onVehicleInfoClicked();  // 车体实时信息按钮点击
  void onInitPoseClicked();     // 初始化位置按钮点击

  // 框选完成回调
  void onBoxSelectionCompleted(const std::vector<int>& stationIds);

  // 框选整体旋转
  void beginGroupRotate();        // 点击"整体旋转"：记录基线并进入旋转预览态
  void applyGroupRotatePreview();  // 角度变化：基于基线重算预览，避免累积叠加
  void commitGroupRotate();        // 应用：通过命令提交进撤销栈
  void cancelGroupRotate();        // 重置/取消：还原到基线

  // 站点模块相关槽函数
  void onAddStationAtVehiclePose();     // 基于车辆位姿添加站点
  void onShowBatchAddStationDialog();   // 显示批量添加站点对话框

private:
  // 拖拽框选相关
  void installRvizEventHandlers();
  void configureActions();
  void newTxtDocument();

  void onImportMapTriggered(const QString& dir);
  void updateRvizMarkers();
  void showSearchDialog();
  void exitCurveEditMode(bool clearSelection);

  QTimer* markerRefreshTimer_;

  int maxBackupCount_;  // 最大备份文件数量
  QString defaultMapDir_;
  QString lastMapDirectory_;
  QString defaultPointcloudDir_;  // 上次选择的点云目录
  std::unique_ptr<MapManager> ownedMapManager_;
  MapManager* mapManager_;

  // 布局管理器
  EditorLayoutManager* layoutManager_;
  EditorActionSet* actions_ = nullptr;
  RvizMarkerPublisher* markerPublisher_;
  StationDialogs* stationDialogs_;

  // UI控件引用（由布局管理器创建）
  QWidget* canvasRoot_;
  RvizEmbedWidget* rvizWidget_;
  QFrame* topLeftFrame_;
  QFrame* toolStationFrame_;
  QFrame* toolRouteFrame_;
  QFrame* topCenterFrame_;
  QFrame* floatFloorFrame_;
  QPushButton* exitEditBtn_;
  QPushButton* importPcdBtn_;
  QPushButton* importMapBtn_;
  QToolButton* toolStationBtn_;
  QToolButton* toolRouteBtn_;
  QToolButton* toolCurvePathBtn_;  // 添加曲线路径按钮
  QLabel* titleLabel_;
  QFrame* orientationFrame_;
  QComboBox* floorCombo_;
  QComboBox* viewCombo_;
  QPushButton* vehicleInfoBtn_;
  int currentFloor_;

  // 框选整体旋转面板（正上方居中浮层）
  QFrame* groupRotatePanel_ = nullptr;
  QPushButton* groupRotateBtn_ = nullptr;
  QPushButton* groupRotateApplyBtn_ = nullptr;
  QPushButton* groupRotateCancelBtn_ = nullptr;
  QDoubleSpinBox* groupRotateAngleSpin_ = nullptr;
  QLabel* groupRotateCenterLabel_ = nullptr;
  QPointF groupRotateCenter_;                    // 选区包围盒中心（XY）
  std::vector<int> groupRotateSelectedIds_;      // 当前框选站点（用于执行整体旋转）
  bool groupRotateActive_ = false;               // 是否处于旋转预览态

  // 预览基线快照：位置 + 朝向都要备份，避免反复调角度累积叠加
  struct GroupRotateOriginalPose {
    double x, y, z;
    double qx, qy, qz, qw;
  };
  std::map<int, GroupRotateOriginalPose> groupRotateBasePoses_;

  // 进入预览前的脏标志：取消/重置后要把 dirty_ 还原成这个值，
  // 避免"数据已回到基线但仍被标记为有未保存修改"。
  bool groupRotateWasDirty_ = false;
  // 进入预览时的脏版本号：用于区分"预览造成的改写"与"预览期间其它操作造成的真实改写"
  int groupRotateDirtyEpoch_ = 0;
  QTimer* groupRotatePreviewTimer_ = nullptr;      // 角度输入防抖（80ms，与 JSON 页一致）
  double groupRotateLastAngleDeg_ = 0.0;           // 上次已应用的角度（增量应用用）

  // 属性面板控件（预留功能）
  QLineEdit* propXEdit_;
  QLineEdit* propYEdit_;
  QLineEdit* propAngleEdit_;

  // 搜索相关
  EditorSearchDialog* searchDialog_;
  int selectedStationId_;
  bool dialogActive_;  // 标记是否有对话框处于活跃状态

  // 拖拽框选相关
  BoxSelectionHandler* boxSelectionHandler_;  // 框选处理器

  // 虚拟路径处理器
  VirtualPathHandler* virtualPathHandler_;
  bool hasRealPaths_;  // 标记是否有已转为真实路径的虚拟路径
  bool manualAddStationMode_ = false;

  // 测距功能
  RulerMeasureHandler* rulerHandler_;  // 测距处理器

  // 右键菜单模块
  ContextMenuHandler* contextMenuHandler_;

  // 站点移动功能
  StationMoveHandler* stationMoveHandler_;  // 站点移动处理器

  // 日志记录模块
  EditorLogWidget* logWidget_;  // 日志记录控件

  // 操作管理器（用于撤销/恢复和统一日志记录）
  // 【重要】所有地图修改必须通过 OperationManager 执行，确保"一次操作只记录一次日志"
  OperationManager* operationManager_;

  // 撤销/恢复管理器（独立模块，处理 Ctrl+Z/Ctrl+Y 快捷键）
  UndoRedoManager* undoRedoManager_;

  // 站点模块（订阅 /current_pose，提供基于车辆位姿的站点添加功能）
  StationModule* stationModule_;

  // 曲线路径对话框
  CurvePathDialog* curvePathDialog_;  // 曲线路径对话框

  // 曲线路径浮动面板（方案二）
  CurvePathPanel* curvePathPanel_;      // 曲线路径浮动面板
  CurveControlHandler* curveControlHandler_;  // 曲线控制处理器

  EditorPointCloudController* pointCloudController_;
  bool dirty_ = false;
  // 脏状态版本号：每次"真正标脏"自增。整体旋转预览会临时改写真实数据但屏蔽标脏，
  // 取消时用版本号判断预览期间是否有其它操作真正改过地图，避免误清脏标志。
  int dirtyEpoch_ = 0;
  bool hasSavedDocument_ = false;
  bool suppressDirtyTracking_ = false;
  // 保存重入守卫：保存过程会弹出模态提示，Ctrl+S 在提示期间仍可命中快捷键，
  // 重入会重复打包/写盘并叠加多层模态框，因此同一时刻只允许一次保存。
  bool saveInProgress_ = false;

  // 标脏的唯一入口：同时递增版本号
  void markDirty() {
    dirty_ = true;
    ++dirtyEpoch_;
  }
  std::unique_ptr<MapData> savedMapData_;

  // 辅助方法
  bool saveSessionInternal();  // 不含重入守卫的实现，仅供 saveSession() 调用

  int findNearestStation(const QPointF& worldPos, double maxDistance = 0.5) const;
  Station* getStationById(int stationId) const;
  void clearVirtualPaths();  // 清除虚拟路径
  void refreshVirtualPathsForSelection(const std::vector<int>& stationIds);  // 按选区重算虚拟路径
  void clearBoxSelection();  // 清除框选
  void updateStationHighlightInRviz(int stationId, bool highlight);
  void deleteSingleStation(int stationId);  // 删除单个站点
  void deleteSelectedStations(const std::vector<int>& stationIds);  // 删除多个站点

  // 区域管理辅助方法
  std::vector<RegionInfo> getAllRegions() const;
  std::vector<RegionInfo> getRegionsForStation(int stationId) const;
  bool isStationInRegion(int stationId, int regionId) const;
  void addStationToRegion(int stationId, int regionId);
  void removeStationFromRegion(int stationId, int regionId);

  // 属性面板更新
  void updatePropertyPanelForStation(int stationId);

  // 选择性对话框
  void showSelectiveStationDeleteDialog(const std::vector<int>& stationIds);
  void showSelectivePathDeleteDialog(const std::vector<std::pair<int, int>>& paths);
  void showSelectivePathTypeDialog(const std::vector<std::pair<int, int>>& paths);
  void showPathPropertiesDialog(const std::vector<std::pair<int, int>>& paths, const QString& title);
  void showMultiFloorEditDialog(const std::vector<int>& stationIds);

  // 多站点区域操作
  void showMultiNewRegionAndAddMenu(const std::vector<int>& stationIds, QMenu* parentMenu);
  void showMultiRemoveFromRegionMenu(const std::vector<int>& stationIds, QMenu* parentMenu);

  // IContextMenuCallback 接口实现
  void onContextMenuDataChanged() override;
  void onContextMenuStationDeleted(int stationId) override;
  void onContextMenuStationsDeleted(const std::vector<int>& stationIds) override;
  void onContextMenuBoxSelectionCleared() override;
  void onContextMenuShowPoseEditDialog(int stationId) override;
  void onContextMenuShowFloorEditDialog(int stationId) override;
  void onContextMenuShowMultiFloorEditDialog(const std::vector<int>& stationIds) override;
  void onContextMenuShowSelectivePathTypeDialog(const std::vector<std::pair<int, int>>& paths) override;
  void onContextMenuShowChargeConfigDialog(int stationId) override;
  void onContextMenuShowDetectConfigDialog(int stationId) override;
  void onContextMenuShowConnectConfigDialog(int stationId) override;
  void onContextMenuShowStopConfigDialog(int stationId) override;
  void onContextMenuShowWaitConfigDialog(int stationId) override;
  void onContextMenuShowCarportConfigDialog(int stationId) override;
  void onContextMenuShowMultiCarportConfigDialog(const std::vector<int>& stationIds, bool modify) override;
  void onContextMenuRemoveMultiCarportAttribute(const std::vector<int>& stationIds) override;
  void onContextMenuShowNewRegionAndAddDialog(int stationId) override;
  void onContextMenuShowMultiNewRegionAndAddDialog(const std::vector<int>& stationIds) override;
  void onContextMenuShowSelectiveStationDeleteDialog(const std::vector<int>& stationIds) override;
  void onContextMenuShowSelectivePathDeleteDialog(const std::vector<std::pair<int, int>>& paths) override;
  void onContextMenuReeditCurvePath(const std::vector<int>& stationIds) override;
  void onContextMenuLogOperation(const QString& description, int stationId, int relatedId) override;
  void onContextMenuDeleteStations(const std::vector<int>& stationIds) override;
  void onContextMenuDeletePaths(const std::vector<std::pair<int, int>>& paths) override;
  void onContextMenuRemoveStationsFromRegion(const std::vector<int>& stationIds, int regionId, const std::string& regionName) override;
  void onContextMenuAddStationsToRegion(const std::vector<int>& stationIds, int regionId, const std::string& regionName) override;

  // 鼠标事件处理（由RvizWidget信号触发）
  void onRvizRightClick(const QPointF& worldPos, const QPoint& screenPos);
  void onRvizLeftClick(const QPointF& worldPos);

  // 站点移动处理（由StationMoveHandler信号触发）
  void onStationsMoved(const std::vector<int>& stationIds);

  // 虚拟路径转换处理（由VirtualPathHandler信号触发）
  void onVirtualPathsConverted(const std::vector<std::pair<int, int>>& addedPaths);

  // 框选整体旋转辅助
  void refreshGroupRotateUi();      // 刷新整体旋转面板：算中心、更新显示与按钮可用性
  void restoreGroupRotateBase();    // 把框选站点还原到基线快照（并局部刷新）

  // 析构期护栏：为 true 时所有整体旋转回调必须直接返回，
  // 避免析构链中子对象的信号回调访问已销毁的兄弟控件或已析构成员。
  bool tearingDown_ = false;
};

// 搜索结果项结构
struct SearchResultItem {
  int stationId;
  QString displayText;
  bool isCarport;
};

}  // namespace forklift_nav

#endif
