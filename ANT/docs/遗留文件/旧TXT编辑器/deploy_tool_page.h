/**
 * @file deploy_tool_page.h
 * @brief 部署工具页：把工具的编辑能力搬进 ant_ui 的薄编排层
 *
 * 设计：**编排，不重写**。业务逻辑、面板、对话框、撤销栈全部复用工具既有实现
 * （`MapManager` / `JsonMapWorkspace` / `OperationManager` / `PropertyPanel` /
 *  `StationListWidget` / `PathListWidget` / `StationDialogs` / `EditorActionSet` /
 *  6 个交互 handler）。本类只负责：布局、接线、状态与文件动作。
 *
 * 一键约束：屏幕上真正画图的只有 `GlMapView`；工具侧的 `RvizEmbedWidget`
 * 是 `tool_shim` 里的薄适配类，把调用转发给 `GlMapView`。
 */
#ifndef ANT_UI_TOOL_DEPLOY_TOOL_PAGE_H
#define ANT_UI_TOOL_DEPLOY_TOOL_PAGE_H

#include <QString>
#include <QByteArray>
#include <QHash>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include <memory>

#include "forklift_nav_deploy/ui/handlers/context_menu_handler.h"

class QComboBox;
class QLabel;
class QPushButton;
class QTabWidget;
class QToolButton;

namespace forklift_nav
{
class MapManager;
class OperationManager;
class UndoRedoManager;
class EditorLogWidget;
class PropertyPanel;
class StationListWidget;
class PathListWidget;
class EditorActionSet;
class StationDialogs;
class BoxSelectionHandler;
class StationMoveHandler;
class RulerMeasureHandler;
class VirtualPathHandler;
class CurveControlHandler;
class CurvePathPanel;
class RvizEmbedWidget;
class RvizMarkerPublisher;
}  // namespace forklift_nav

namespace ant_ui
{
namespace view
{
class GlMapView;
class IMapView;
class RemoteVehicleFs;
}  // namespace view

namespace tool
{

class DeployToolPage : public QWidget, public forklift_nav::IContextMenuCallback
{
  Q_OBJECT

public:
  explicit DeployToolPage(QWidget* parent = nullptr);
  ~DeployToolPage() override;

  /** @brief 打开地图目录（自动识别 TXT 或 JSON v2）。 */
  bool openDirectory(const QString& directory, QString* error = nullptr);

  /**
   * @brief 从车体打开地图：镜像到本地缓存后按本地流程编辑。
   *
   * @param fs 已连接的车体文件系统（不接管所有权）
   * @param remoteDir 车体侧目录（沙箱内相对路径）
   */
  bool openFromVehicle(view::RemoteVehicleFs* fs, const QString& remoteDir,
                       QString* error = nullptr);

  /** @brief 当前地图来源是否在车体上。 */
  bool isRemoteSource() const { return !remoteDirectory_.isEmpty(); }
  /** @brief 车体侧目录（空表示本地）。 */
  QString remoteDirectory() const { return remoteDirectory_; }

  /** @brief 当前地图目录（空表示未打开）。 */
  QString currentDirectory() const { return currentDirectory_; }

  /** @brief 是否有未保存修改。 */
  bool isDirty() const;

  /** @brief 保存到当前目录。 */
  bool save(QString* error = nullptr);

  /** @brief 保存到指定目录（另存为）。 */
  bool saveAs(const QString& directory, QString* error = nullptr);

  /** @brief 当前协议（"TXT" / "JSON v2" / "未打开"）。 */
  QString protocolName() const;

  view::GlMapView* view() const { return view_; }

  /** @brief 车体位姿联动：在地图上显示一个跟随的三角形（世界坐标，米）。 */
  void setVehiclePose(double x, double y, double yawRadians);

signals:
  void statusMessage(const QString& text);
  void dirtyChanged(bool dirty);

  // IContextMenuCallback（工具右键菜单回调）
public:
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
  void onContextMenuShowMultiCarportConfigDialog(const std::vector<int>& stationIds,
                                                 bool modify) override;
  void onContextMenuRemoveMultiCarportAttribute(const std::vector<int>& stationIds) override;
  void onContextMenuShowNewRegionAndAddDialog(int stationId) override;
  void onContextMenuShowMultiNewRegionAndAddDialog(const std::vector<int>& stationIds) override;
  void onContextMenuShowSelectiveStationDeleteDialog(const std::vector<int>& stationIds) override;
  void onContextMenuShowSelectivePathDeleteDialog(const std::vector<std::pair<int, int>>& paths) override;
  void onContextMenuReeditCurvePath(const std::vector<int>& stationIds) override;
  void onContextMenuLogOperation(const QString& description, int stationId, int relatedId) override;
  void onContextMenuDeleteStations(const std::vector<int>& stationIds) override;
  void onContextMenuDeletePaths(const std::vector<std::pair<int, int>>& paths) override;
  void onContextMenuRemoveStationsFromRegion(const std::vector<int>& stationIds, int regionId,
                                             const std::string& regionName) override;
  void onContextMenuAddStationsToRegion(const std::vector<int>& stationIds, int regionId,
                                        const std::string& regionName) override;

private:
  void setupUi();
  void setupHandlers();
  void connectMapManager();
  void rebuildBaseMarkers();
  void refreshSelectionUi();
  void updateFloorCombo();
  void updateDirty(bool dirty);
  void updateStatusbarText();
  void log(const QString& level, const QString& text);
  /** @brief 把本地目录的文件写回车体（hash 未变则跳过）。 */
  bool pushToVehicle(QString* error);

  void chooseDirectory();
  void saveAsDialog();
  void onStationSelected(int stationId);
  void onFloorChanged(int index);
  void onViewTypeChanged(int index);
  void onStationToolToggled(bool on);
  void onPathToolToggled(bool on);
  void onCurveToolToggled(bool on);
  void onMeasureToggled(bool on);
  void onSearchRequested();
  void onUndo();
  void onRedo();
  void onDeleteSelection();
  void onCancelCurrentTool();

  // ---- Windows/视图 ----
  view::GlMapView* view_{nullptr};
  forklift_nav::RvizEmbedWidget* viewShim_{nullptr};

  // ---- 工具侧对象（全部由 Qt 父子或 unique_ptr 管理）----
  forklift_nav::MapManager* mapManager_{nullptr};
  std::unique_ptr<forklift_nav::OperationManager> operationManager_;
  std::unique_ptr<forklift_nav::UndoRedoManager> undoRedo_;
  forklift_nav::EditorLogWidget* logWidget_{nullptr};
  forklift_nav::PropertyPanel* propertyPanel_{nullptr};
  forklift_nav::StationListWidget* stationList_{nullptr};
  forklift_nav::PathListWidget* pathList_{nullptr};
  forklift_nav::EditorActionSet* actions_{nullptr};
  forklift_nav::StationDialogs* dialogs_{nullptr};
  forklift_nav::BoxSelectionHandler* boxSelection_{nullptr};
  forklift_nav::StationMoveHandler* stationMove_{nullptr};
  forklift_nav::RulerMeasureHandler* ruler_{nullptr};
  forklift_nav::VirtualPathHandler* virtualPath_{nullptr};
  forklift_nav::CurveControlHandler* curveControl_{nullptr};
  forklift_nav::CurvePathPanel* curvePanel_{nullptr};
  forklift_nav::ContextMenuHandler* contextMenu_{nullptr};

  // ---- 顶部控件 ----
  QLabel* titleLabel_{nullptr};
  QComboBox* floorCombo_{nullptr};
  QComboBox* viewCombo_{nullptr};
  QToolButton* stationToolBtn_{nullptr};
  QToolButton* pathToolBtn_{nullptr};
  QToolButton* curveToolBtn_{nullptr};
  QToolButton* measureToolBtn_{nullptr};
  QPushButton* undoBtn_{nullptr};
  QPushButton* redoBtn_{nullptr};
  QTabWidget* listTabs_{nullptr};

  QString currentDirectory_;
  /** @brief 车体侧目录；非空表示这张图来自车体，保存时要写回。 */
  QString remoteDirectory_;
  view::RemoteVehicleFs* remoteFs_{nullptr};
  /** @brief 下载时各文件的内容 hash（用于写回冲突检测）。 */
  QHash<QString, QByteArray> remoteHashes_;
  int currentFloor_{1};
  int selectedStationId_{-1};
  bool manualAddStationMode_{false};
  bool vehiclePoseVisible_{false};
  double vehicleX_{0.0};
  double vehicleY_{0.0};
  double vehicleYaw_{0.0};
  bool dirty_{false};
};

}  // namespace tool
}  // namespace ant_ui

#endif  // ANT_UI_TOOL_DEPLOY_TOOL_PAGE_H
