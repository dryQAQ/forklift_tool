/**
 * @file editor_mode_widget.cpp
 * @brief 地图编辑模式
 */
#include "forklift_nav_deploy/ui/editor_mode_widget.h"
#include "forklift_nav_deploy/export/txt_to_json_exporter.h"
#include "forklift_nav_deploy/ui/editor_point_cloud_controller.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"

#include "forklift_nav_deploy/ui/dialogs/editor_search_dialog.h"
#include "forklift_nav_deploy/ui/dialogs/curve_path_dialog.h"
#include "forklift_nav_deploy/ui/curve_path_panel.h"
#include "forklift_nav_deploy/ui/handlers/curve_control_handler.h"
#include "forklift_nav_deploy/ui/handlers/ruler_measure_handler.h"
#include "forklift_nav_deploy/ui/handlers/virtual_path_handler.h"
#include "forklift_nav_deploy/ui/handlers/box_selection_handler.h"
#include "forklift_nav_deploy/ui/layout/editor_layout_manager.h"
#include "forklift_nav_deploy/ui/vehicle_model_selector.h"

#include "forklift_nav_deploy/ui/layout/rviz_marker_publisher.h"
#include "forklift_nav_deploy/ui/dialogs/station_dialogs.h"
#include "forklift_nav_deploy/ui/dialogs/add_path_dialog.h"
#include "forklift_nav_deploy/ui/dialogs/ndt_init_pose_dialog.h"
#include "forklift_nav_deploy/ui/handlers/context_menu_handler.h"
#include "forklift_nav_deploy/ui/handlers/station_move_handler.h"
#include "forklift_nav_deploy/ui/operation_command.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"
#include "forklift_nav_deploy/ui/editor_log_widget.h"
#include "forklift_nav_deploy/ui/editor_action_set.h"
#include "forklift_nav_deploy/ui/station_module/station_module.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/point_cloud/point_cloud_manager.h"
#include "forklift_nav_deploy/point_cloud/point_cloud_widget.h"
#include "forklift_nav_deploy/core/map_data.h"
#include "forklift_nav_deploy/core/nested_models.h"
#include "forklift_nav_deploy/utils/logger.h"
#include "forklift_nav_deploy/utils/station_transform.h"
#include "forklift_nav_deploy/version.h"

#include <ros/ros.h>
#include <visualization_msgs/MarkerArray.h>
#include <std_msgs/ColorRGBA.h>
#include <geometry_msgs/Point.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include <QThread>
#include <QApplication>
#include <QAction>
#include <QScreen>
#include <QAbstractItemView>
#include <QShortcut>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPointer>
#include <QMenu>
#include <QPushButton>
#include <QResizeEvent>
#include <QHeaderView>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <QProgressBar>
#include <QRadioButton>
#include <QButtonGroup>
#include <QDoubleSpinBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QDateTime>
#include <QDir>
#include <QCursor>
#include <QProcess>
#include <QProgressDialog>
#include <QMap>



namespace forklift_nav {

namespace {

void styleFormRow(QLabel* lab, QWidget* field) {
  lab->setStyleSheet(QStringLiteral("color: #e0e0e0; font-size: 12px;"));
  field->setStyleSheet(QStringLiteral(
      "QLineEdit, QComboBox { color: white; background: #383838; border: 1px solid #555; "
      "border-radius: 3px; padding: 3px 6px; font-size: 12px; min-height: 22px; }"
      "QComboBox::drop-down { border: none; width: 18px; }"
      "QComboBox QAbstractItemView { color: white; background: #383838; selection-background-color: #505050; }"));
}

QPoint pathEditDialogPosition(QWidget* source, QDialog* dialog) {
  QWidget* const owner = DialogPresenter::ownerFor(source);
  const QRect ownerFrame = owner ? owner->frameGeometry()
                                 : (source ? source->frameGeometry() : QRect());
  const QSize dialogSize = dialog->size().expandedTo(
      dialog->sizeHint().expandedTo(dialog->minimumSize()));
  return QPoint(ownerFrame.right() - dialogSize.width() - 24,
                ownerFrame.top() + 72);
}

/**
 * @brief 作用域内临时屏蔽「标脏」的 RAII 工具
 *
 * 整体旋转预览直接改写真实 MapData（TXT 侧没有预览副本），
 * 每次改写都会触发 stationPropertyChanged → onStationPropertyChanged 置 dirty_。
 * 预览只是临时呈现，取消/重置后数据会回到基线，因此预览期间必须屏蔽标脏，
 * 否则用户取消后仍被误判为「有未保存修改」。
 * 采用保存/恢复原值的方式，可安全嵌套。
 */
class ScopedDirtySuppression {
public:
  explicit ScopedDirtySuppression(bool& flag) : flag_(flag), previous_(flag) {
    flag_ = true;
  }
  ~ScopedDirtySuppression() { flag_ = previous_; }

  ScopedDirtySuppression(const ScopedDirtySuppression&) = delete;
  ScopedDirtySuppression& operator=(const ScopedDirtySuppression&) = delete;

private:
  bool& flag_;
  bool previous_;
};

/** 打包/写盘期间显示忙光标（RAII 保证任何返回路径都会恢复）。 */
class ScopedBusyCursor {
public:
  ScopedBusyCursor() { QApplication::setOverrideCursor(Qt::BusyCursor); }
  ~ScopedBusyCursor() { QApplication::restoreOverrideCursor(); }

  ScopedBusyCursor(const ScopedBusyCursor&) = delete;
  ScopedBusyCursor& operator=(const ScopedBusyCursor&) = delete;
};

/**
 * @brief 非阻塞的保存结果提示。
 *
 * 保存流程里若用 QMessageBox::information() 阻塞提示，控制器会停在提示框的
 * 嵌套事件循环里，此时再按 Ctrl+S 会重入保存（弹窗层层嵌套，最终可能把界面锁死）。
 * 这里改为 open() 非阻塞显示，并复用同一个提示窗口，确保一次保存只留一个提示。
 */
void showSaveNotice(QWidget* owner, const QString& title, const QString& text,
                    QMessageBox::Icon icon) {
  static QPointer<QMessageBox> notice;
  if (notice) notice->close();  // 已设置 WA_DeleteOnClose，关闭即释放
  auto* box = new QMessageBox(icon, title, text, QMessageBox::Ok,
                              owner ? owner->window() : nullptr);
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setWindowModality(Qt::WindowModal);
  notice = box;
  box->open();
}

}  // namespace

EditorModeWidget::EditorModeWidget(const QString& defaultMapDir, QWidget* parent)
    : QWidget(parent),
      maxBackupCount_(10),
      defaultMapDir_(),
      lastMapDirectory_(defaultMapDir),
      defaultPointcloudDir_(),
      ownedMapManager_(std::make_unique<MapManager>()),
      mapManager_(ownedMapManager_.get()),
      layoutManager_(nullptr),
      markerPublisher_(nullptr),
      stationDialogs_(nullptr),
      markerRefreshTimer_(nullptr),
      searchDialog_(nullptr),
      selectedStationId_(-1),
      dialogActive_(false),
      currentFloor_(1),
      boxSelectionHandler_(nullptr),
      hasRealPaths_(false),
      virtualPathHandler_(nullptr),
      rulerHandler_(nullptr),
      contextMenuHandler_(nullptr),
      stationMoveHandler_(nullptr),
      propXEdit_(nullptr),
      propYEdit_(nullptr),
      propAngleEdit_(nullptr),
      logWidget_(nullptr),
      operationManager_(nullptr),
      undoRedoManager_(nullptr),
      stationModule_(nullptr),
      curvePathDialog_(nullptr),
      curvePathPanel_(nullptr),
      curveControlHandler_(nullptr),
      pointCloudController_(new EditorPointCloudController(this)) {
  setStyleSheet(QStringLiteral("EditorModeWidget { background: #303030; }"));
  setFocusPolicy(Qt::StrongFocus);

  auto* rootLay = new QVBoxLayout(this);
  rootLay->setContentsMargins(0, 0, 0, 0);

  canvasRoot_ = new QWidget(this);
  rootLay->addWidget(canvasRoot_, 1);

  rvizWidget_ = new RvizEmbedWidget(canvasRoot_, QStringLiteral("config/editor_view.rviz"));
  rvizWidget_->setDisplayOnly(false);
  rvizWidget_->setEditModeActive(true);

  // 初始化地图管理器
  savedMapData_ = std::make_unique<MapData>(*mapManager_->getData());
  connect(mapManager_, &MapManager::dataChanged, this, &EditorModeWidget::onMapDataChanged);
  connect(mapManager_, &MapManager::loadSuccess, this, &EditorModeWidget::onMapLoadSuccess);
  connect(mapManager_, &MapManager::loadFailed, this, &EditorModeWidget::onMapLoadFailed);
  // 局部更新信号：只更新特定站点
  connect(mapManager_, &MapManager::stationPropertyChanged, this, &EditorModeWidget::onStationPropertyChanged);
  // 路径删除信号：删除指定的路径标记
  connect(mapManager_, &MapManager::pathsRemoved, this, &EditorModeWidget::onPathsRemoved);
  // 路径添加信号：添加指定的路径标记
  connect(mapManager_, &MapManager::pathsAdded, this, &EditorModeWidget::onPathsAdded);
  // 站点添加信号：添加指定的站点标记
  connect(mapManager_, &MapManager::stationsAdded, this, &EditorModeWidget::onStationsAdded);
  // 库位名称重复错误信号
  connect(mapManager_, &MapManager::carportNameDuplicateError, this, &EditorModeWidget::onCarportNameDuplicateError);

  // 从 ROS 参数读取最大备份数量
  {
    ros::NodeHandle nh;
    int maxBackup;
    if (nh.getParam("max_backup_count", maxBackup)) {
      maxBackupCount_ = maxBackup;
      LOG_INFO("EditorModeWidget: max_backup_count = %d", maxBackupCount_);
    } else {
      LOG_INFO("EditorModeWidget: max_backup_count not set, using default %d", maxBackupCount_);
    }
  }

  markerRefreshTimer_ = new QTimer(this);
  markerRefreshTimer_->setSingleShot(true);
  markerRefreshTimer_->setInterval(200);  // 【优化】从 50ms 改为 200ms，降低刷新频率
  connect(markerRefreshTimer_, &QTimer::timeout, this, &EditorModeWidget::flushRvizMarkers);

  // 初始化虚拟路径处理器
  virtualPathHandler_ = new VirtualPathHandler(this);
  virtualPathHandler_->setMapManager(mapManager_);
  // 连接虚拟路径转换完成信号，用于记录日志
  connect(virtualPathHandler_, &VirtualPathHandler::pathsConverted,
          this, &EditorModeWidget::onVirtualPathsConverted);

  // 初始化测距处理器
  rulerHandler_ = new RulerMeasureHandler(this);
  rulerHandler_->setRvizWidget(rvizWidget_);

  // 初始化框选处理器
  boxSelectionHandler_ = new BoxSelectionHandler(this);
  boxSelectionHandler_->setMapManager(mapManager_);
  boxSelectionHandler_->setRvizWidget(rvizWidget_);
  boxSelectionHandler_->setCurrentFloor(currentFloor_);
  connect(boxSelectionHandler_, &BoxSelectionHandler::selectionCompleted,
          this, &EditorModeWidget::onBoxSelectionCompleted);
  // 选区变化（含清空）时先退出整体旋转预览态，再刷新面板
  connect(boxSelectionHandler_, &BoxSelectionHandler::selectionChanged,
          this, [this]() {
              if (groupRotateActive_) cancelGroupRotate();
              refreshGroupRotateUi();
          });

  // 初始化布局管理器
  layoutManager_ = new EditorLayoutManager(this);
  layoutManager_->initialize(canvasRoot_, rvizWidget_, EditorLayoutManager::LayoutParams());

  // TXT 页面持有自己的 legacy 曲线业务面板，布局管理器只负责摆放。
  curvePathPanel_ = new CurvePathPanel(canvasRoot_);
  layoutManager_->setSidePanel(curvePathPanel_);
  if (curvePathPanel_) {
      curvePathPanel_->setMapManager(mapManager_);
      curvePathPanel_->setOperationManager(operationManager_);
      curvePathPanel_->setMarkerPublisher(markerPublisher_);
      curvePathPanel_->setCurrentFloor(currentFloor_);

      // 连接曲线路径面板信号
      connect(curvePathPanel_, &CurvePathPanel::curvePathCreated,
              this, &EditorModeWidget::onCurvePathCreated);
      connect(curvePathPanel_, &CurvePathPanel::curvePathCancelled,
              this, &EditorModeWidget::onCurvePathCancelled);

      // 【新增】连接控制点改变信号，同步到 CurveControlHandler
      connect(curvePathPanel_, &CurvePathPanel::controlPointsChanged,
              this, [this](const QPointF& cp1, const QPointF& cp2) {
          if (curveControlHandler_) {
              curveControlHandler_->setControlPoints(cp1, cp2);
              LOG_INFO("EditorModeWidget: Synced control points to handler: cp1=(%.2f, %.2f), cp2=(%.2f, %.2f)",
                       cp1.x(), cp1.y(), cp2.x(), cp2.y());
          }
      });
  }

  // 初始化曲线控制处理器
  curveControlHandler_ = new CurveControlHandler(this);
  curveControlHandler_->setRvizWidget(rvizWidget_);
  curveControlHandler_->setCurvePathPanel(curvePathPanel_);

  // 连接曲线控制处理器信号
  connect(curveControlHandler_, &CurveControlHandler::dragEnded,
          this, [this]() {
              // 拖拽结束时刷新预览
              if (curvePathPanel_) {
                  curvePathPanel_->updatePreview();
              }
          });

  // 连接布局管理器信号
  connect(layoutManager_, &EditorLayoutManager::exitEditClicked,
          this, &EditorModeWidget::onExitEdit);
  connect(layoutManager_, &EditorLayoutManager::importPcdClicked,
          this, &EditorModeWidget::onImportPointCloud);
  connect(layoutManager_, &EditorLayoutManager::exportPcdImageClicked,
          this, &EditorModeWidget::onExportPcdImage);
  connect(layoutManager_, &EditorLayoutManager::importMapClicked,
          this, &EditorModeWidget::onImportMap);
  connect(layoutManager_, &EditorLayoutManager::floorSelectionChanged,
          this, &EditorModeWidget::onFloorSelectionChanged);
  connect(layoutManager_, &EditorLayoutManager::viewChanged,
          this, &EditorModeWidget::onViewChanged);
  connect(layoutManager_, &EditorLayoutManager::vehicleInfoClicked,
          this, &EditorModeWidget::onVehicleInfoClicked);
  connect(layoutManager_, &EditorLayoutManager::initPoseClicked,
          this, &EditorModeWidget::onInitPoseClicked);
  connect(layoutManager_, &EditorLayoutManager::toolStationToggled,
          this, &EditorModeWidget::onToolStationToggled);
  connect(layoutManager_, &EditorLayoutManager::toolRouteClicked, this, [this]() {
      auto* dialog = new AddPathDialog(mapManager_, canvasRoot_);
      dialog->setAttribute(Qt::WA_DeleteOnClose);
      connect(dialog, &AddPathDialog::pathAdded,
              this, &EditorModeWidget::onAddPathRequested);
      DialogPresenter::present(dialog, this);
      dialog->activateWindow();
  });
  connect(layoutManager_, &EditorLayoutManager::toolCurvePathClicked,
          this, &EditorModeWidget::onToolCurvePathClicked);

  // 框选整体旋转面板（右上角浮层，与曲线路径面板同级）
  groupRotatePanel_ = new QFrame(canvasRoot_);
  groupRotatePanel_->setObjectName(QStringLiteral("txtGroupRotatePanel"));
  groupRotatePanel_->setStyleSheet(QStringLiteral(
      "QFrame#txtGroupRotatePanel { background: rgba(48, 48, 48, 0.98); "
      "border: 1px solid #666666; border-radius: 6px; }"
      "QLabel { color: #e0e0e0; font-size: 12px; }"
      "QDoubleSpinBox { color: white; background: #383838; border: 1px solid #555; "
      "border-radius: 3px; padding: 3px 6px; font-size: 12px; min-height: 22px; }"
      "QPushButton { color: white; background: #404040; border: 1px solid #666; "
      "border-radius: 3px; padding: 5px 10px; font-size: 12px; min-height: 26px; }"
      "QPushButton:hover { background: #505050; }"
      "QPushButton:pressed { background: #303030; }"
      "QPushButton:disabled { color: #888888; background: #333333; }"));
  auto* rotatePanelLayout = new QVBoxLayout(groupRotatePanel_);
  rotatePanelLayout->setContentsMargins(10, 8, 10, 8);
  rotatePanelLayout->setSpacing(6);

  groupRotateCenterLabel_ = new QLabel(QStringLiteral("中心 (—, —)"), groupRotatePanel_);
  rotatePanelLayout->addWidget(groupRotateCenterLabel_);

  auto* rotateRow = new QHBoxLayout();
  rotateRow->setSpacing(6);
  groupRotateBtn_ = new QPushButton(QStringLiteral("整体旋转"), groupRotatePanel_);
  groupRotateAngleSpin_ = new QDoubleSpinBox(groupRotatePanel_);
  // 允许任意角度（含负值、>360°），与方案约定一致；旋转以 360° 为周期
  groupRotateAngleSpin_->setRange(-3600.0, 3600.0);
  groupRotateAngleSpin_->setSingleStep(1.0);
  groupRotateAngleSpin_->setDecimals(1);
  groupRotateAngleSpin_->setSuffix(QStringLiteral("°"));
  groupRotateAngleSpin_->setValue(0.0);
  groupRotateApplyBtn_ = new QPushButton(QStringLiteral("应用"), groupRotatePanel_);
  groupRotateCancelBtn_ = new QPushButton(QStringLiteral("重置"), groupRotatePanel_);
  // 应用/重置按钮放在角度设置的同一行右侧，与 JSON 页保持一致
  rotateRow->addWidget(groupRotateBtn_);
  rotateRow->addWidget(groupRotateAngleSpin_);
  rotateRow->addWidget(groupRotateApplyBtn_);
  rotateRow->addWidget(groupRotateCancelBtn_);
  rotateRow->addStretch();
  rotatePanelLayout->addLayout(rotateRow);

  groupRotateBtn_->setEnabled(false);
  groupRotateApplyBtn_->setEnabled(false);
  groupRotateCancelBtn_->setEnabled(false);
  groupRotatePanel_->hide();

  // 角度输入防抖（80ms，与 JSON 页一致）：连续调角度时合并为一次预览计算
  groupRotatePreviewTimer_ = new QTimer(this);
  groupRotatePreviewTimer_->setSingleShot(true);
  groupRotatePreviewTimer_->setInterval(80);
  connect(groupRotatePreviewTimer_, &QTimer::timeout,
          this, &EditorModeWidget::applyGroupRotatePreview);

  connect(groupRotateBtn_, &QPushButton::clicked,
          this, &EditorModeWidget::beginGroupRotate);
  connect(groupRotateAngleSpin_, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
          this, [this](double) {
              if (!groupRotateActive_) return;
              if (groupRotatePreviewTimer_) groupRotatePreviewTimer_->start();
          });
  // 输入完成（回车或焦点离开）后，把键盘焦点还给画布，
  // 使方向键/旋转键/升降键等快捷键能立即衔接使用，不再停留在角度输入框。
  connect(groupRotateAngleSpin_, &QDoubleSpinBox::editingFinished,
          this, [this]() {
              if (groupRotatePreviewTimer_) groupRotatePreviewTimer_->start();
              if (rvizWidget_) rvizWidget_->focusRenderPanel();
          });
  connect(groupRotateApplyBtn_, &QPushButton::clicked,
          this, &EditorModeWidget::commitGroupRotate);
  connect(groupRotateCancelBtn_, &QPushButton::clicked,
          this, &EditorModeWidget::cancelGroupRotate);

  // 初始化RViz标记发布器
  markerPublisher_ = new RvizMarkerPublisher(this);
  markerPublisher_->setMapManager(mapManager_);
  markerPublisher_->setRvizWidget(rvizWidget_);

  // 初始化站点对话框管理器
  stationDialogs_ = new StationDialogs(this);
  stationDialogs_->setMapManager(mapManager_);
  // 统一日志记录：所有对话框编辑完成都通过这个信号记录日志
  // 【重要】一次操作只记录一次日志，使用符合用户要求的格式
  connect(stationDialogs_, &StationDialogs::stationEditCompleted, this, [this](const StationEditLogInfo& info) {
      if (!logWidget_) return;

      // 根据编辑描述选择合适的日志方法
      if (info.editDescription.contains(QStringLiteral("楼层"))) {
          // 楼层修改
          logWidget_->log(ELogOperation::STATION_FLOOR_CHANGE,
              QStringLiteral("站点%1 修改楼层").arg(info.stationId),
              QStringLiteral("从 %1楼 移动到 %2楼").arg(info.oldValue).arg(info.newValue),
              info.stationId);
      } else if (info.editDescription.contains(QStringLiteral("位姿"))) {
          // 位姿修改 - 符合用户格式
          logWidget_->log(ELogOperation::STATION_POSE_CHANGE,
              QStringLiteral("站点%1 修改属性  位姿").arg(info.stationId),
              QString(),
              info.stationId);
      } else if (info.editDescription.contains(QStringLiteral("区域")) || info.editDescription.contains(QStringLiteral("新建"))) {
          if (info.editDescription.contains(QStringLiteral("删除")) || info.editDescription.contains(QStringLiteral("移除"))) {
              // 区域删除 - 符合用户格式：AAA关联区域删除站点 [站点a、站点b]
              logWidget_->log(ELogOperation::REGION_DELETE,
                  QStringLiteral("%1关联区域删除站点 [站点%2]").arg(info.relatedId).arg(info.stationId),
                  QStringLiteral("从区域 %1 移除").arg(info.relatedId),
                  info.stationId);
          } else {
              // 区域添加 - 符合用户格式：AAA关联区域添加站点 [站点a、站点b]
              logWidget_->log(ELogOperation::REGION_ADD,
                  QStringLiteral("%1关联区域添加站点 [站点%2]").arg(info.relatedId).arg(info.stationId),
                  QStringLiteral("添加到区域 %1").arg(info.relatedId),
                  info.stationId);
          }
      } else if (info.editDescription.contains(QStringLiteral("充电"))) {
          // 充电属性 - 符合用户格式
          ELogOperation op = info.editDescription.contains(QStringLiteral("删除")) ?
              ELogOperation::ATTRIBUTE_DELETE : ELogOperation::ATTRIBUTE_ADD;
          logWidget_->log(op,
              QStringLiteral("站点%1 %2 充电属性")
                  .arg(info.stationId)
                  .arg(info.editDescription.contains(QStringLiteral("删除")) ? QStringLiteral("删除") : QStringLiteral("增加")),
              QString(),
              info.stationId);
      } else if (info.editDescription.contains(QStringLiteral("识别"))) {
          // 识别属性 - 符合用户格式
          ELogOperation op = info.editDescription.contains(QStringLiteral("删除")) ?
              ELogOperation::ATTRIBUTE_DELETE : ELogOperation::ATTRIBUTE_ADD;
          logWidget_->log(op,
              QStringLiteral("站点%1 %2 识别属性")
                  .arg(info.stationId)
                  .arg(info.editDescription.contains(QStringLiteral("删除")) ? QStringLiteral("删除") : QStringLiteral("增加")),
              QString(),
              info.stationId);
      } else if (info.editDescription.contains(QStringLiteral("对接"))) {
          // 对接属性 - 符合用户格式
          ELogOperation op = info.editDescription.contains(QStringLiteral("删除")) ?
              ELogOperation::ATTRIBUTE_DELETE : ELogOperation::ATTRIBUTE_ADD;
          logWidget_->log(op,
              QStringLiteral("站点%1 %2 对接属性")
                  .arg(info.stationId)
                  .arg(info.editDescription.contains(QStringLiteral("删除")) ? QStringLiteral("删除") : QStringLiteral("增加")),
              QString(),
              info.stationId);
      } else if (info.editDescription.contains(QStringLiteral("停止"))) {
          // 停止属性 - 符合用户格式
          ELogOperation op = info.editDescription.contains(QStringLiteral("删除")) ?
              ELogOperation::ATTRIBUTE_DELETE : ELogOperation::ATTRIBUTE_ADD;
          logWidget_->log(op,
              QStringLiteral("站点%1 %2 停止属性")
                  .arg(info.stationId)
                  .arg(info.editDescription.contains(QStringLiteral("删除")) ? QStringLiteral("删除") : QStringLiteral("增加")),
              QString(),
              info.stationId);
      } else if (info.editDescription.contains(QStringLiteral("等待"))) {
          // 等待属性 - 符合用户格式
          ELogOperation op = info.editDescription.contains(QStringLiteral("删除")) ?
              ELogOperation::ATTRIBUTE_DELETE : ELogOperation::ATTRIBUTE_ADD;
          logWidget_->log(op,
              QStringLiteral("站点%1 %2 等待属性")
                  .arg(info.stationId)
                  .arg(info.editDescription.contains(QStringLiteral("删除")) ? QStringLiteral("删除") : QStringLiteral("增加")),
              QString(),
              info.stationId);
      } else if (info.editDescription.contains(QStringLiteral("库位"))) {
          // 库位属性 - 符合用户格式
          if (info.editDescription.contains(QStringLiteral("删除"))) {
              logWidget_->log(ELogOperation::ATTRIBUTE_DELETE,
                  QStringLiteral("站点%1 删除 库位属性").arg(info.stationId),
                  QString(),
                  info.stationId);
          } else if (info.editDescription.contains(QStringLiteral("新增"))) {
              logWidget_->log(ELogOperation::ATTRIBUTE_ADD,
                  QStringLiteral("站点%1 增加 库位属性").arg(info.stationId),
                  QString(),
                  info.stationId);
          } else {
              logWidget_->log(ELogOperation::ATTRIBUTE_MODIFY,
                  QStringLiteral("站点%1 修改 库位属性").arg(info.stationId),
                  QString(),
                  info.stationId);
          }
      } else {
          // 其他属性修改 - 符合用户格式
          QString action = info.editDescription.contains(QStringLiteral("删除")) ?
              QStringLiteral("删除") : QStringLiteral("修改");
          logWidget_->log(ELogOperation::STATION_MODIFY,
              QStringLiteral("站点%1 %2 %3").arg(info.stationId).arg(action).arg(info.editDescription),
              QString(),
              info.stationId);
      }
  });

  // 初始化右键菜单处理器
  contextMenuHandler_ = new ContextMenuHandler(this, this, this);
  contextMenuHandler_->setMapManager(mapManager_);
  contextMenuHandler_->setStationDialogs(stationDialogs_);
  contextMenuHandler_->setBoxSelectionHandler(boxSelectionHandler_);
  contextMenuHandler_->setVirtualPathHandler(virtualPathHandler_);

  // 初始化站点移动处理器
  stationMoveHandler_ = new StationMoveHandler(this);
  stationMoveHandler_->setMapManager(mapManager_);
  stationMoveHandler_->setBoxSelectionHandler(boxSelectionHandler_);
  stationMoveHandler_->setVirtualPathHandler(virtualPathHandler_);
  connect(stationMoveHandler_, &StationMoveHandler::stationsMoved,
          this, &EditorModeWidget::onStationsMoved);

  // 连接设置变更信号 - 当右键菜单中修改设置时，同步更新 StationMoveHandler 的步长
  connect(contextMenuHandler_, &ContextMenuHandler::settingsChanged,
          this, [this](const VirtualPathSettings& settings) {
              if (stationMoveHandler_) {
                  stationMoveHandler_->setMoveStep(settings.defaultMoveStep);
                  stationMoveHandler_->setRotateStep(settings.defaultRotateStep * M_PI / 180.0);
              }
          });

  // 同步初始设置到 StationMoveHandler
  {
      VirtualPathSettings settings = contextMenuHandler_->getSettings();
      stationMoveHandler_->setMoveStep(settings.defaultMoveStep);
      stationMoveHandler_->setRotateStep(settings.defaultRotateStep * M_PI / 180.0);
  }

  // 同步控件引用
  topLeftFrame_ = layoutManager_->topLeftFrame();
  exitEditBtn_ = layoutManager_->exitEditBtn();
  importPcdBtn_ = layoutManager_->importPcdBtn();
  importMapBtn_ = layoutManager_->importMapBtn();
  toolStationFrame_ = layoutManager_->toolStationFrame();
  toolRouteFrame_ = layoutManager_->toolRouteFrame();
  toolStationBtn_ = layoutManager_->toolStationBtn();
  toolRouteBtn_ = layoutManager_->toolRouteBtn();
  toolCurvePathBtn_ = layoutManager_->toolCurvePathBtn();
  topCenterFrame_ = layoutManager_->topCenterFrame();
  titleLabel_ = layoutManager_->titleLabel();
  orientationFrame_ = layoutManager_->orientationFrame();
  floatFloorFrame_ = layoutManager_->floatFloorFrame();
  floorCombo_ = layoutManager_->floorCombo();
  viewCombo_ = layoutManager_->viewCombo();
  connect(layoutManager_, &EditorLayoutManager::vehicleModelChanged, this,
          [this](const QString& path) {
            if (rvizWidget_) rvizWidget_->setVehicleModelFile(path);
          });
  connect(layoutManager_, &EditorLayoutManager::vehicleModelTransformChanged, this,
          [this](const VehicleModelTransform& transform) {
            if (rvizWidget_) applyVehicleModelTransform(*rvizWidget_, transform);
          });
  if (rvizWidget_ && layoutManager_->modelCombo()) {
    applyVehicleModelTransform(*rvizWidget_, layoutManager_->modelCombo()->modelTransform());
    rvizWidget_->setVehicleModelFile(layoutManager_->modelCombo()->currentModelFile());
  }
  vehicleInfoBtn_ = layoutManager_->vehicleInfoBtn();
  logWidget_ = layoutManager_->logWidget();

  // 【重要】在logWidget_赋值后设置日志记录器
  stationMoveHandler_->setLogWidget(logWidget_);

  // 初始化操作管理器（用于撤销/恢复和日志记录）
  operationManager_ = new OperationManager(this);
  operationManager_->setLogWidget(logWidget_);

  // 【重要】在operationManager_初始化后设置给stationMoveHandler_
  stationMoveHandler_->setOperationManager(operationManager_);

  // 初始化撤销/恢复管理器（独立模块）
  undoRedoManager_ = new UndoRedoManager(this);
  undoRedoManager_->initialize(operationManager_, logWidget_, this);

  // 设置 OperationManager 给 stationDialogs_（用于位姿修改等操作的撤销支持）
  stationDialogs_->setOperationManager(operationManager_);

  // 初始化站点模块（订阅 /current_pose，提供基于车辆位姿的站点添加功能）
  stationModule_ = new StationModule(this);
  stationModule_->initialize(mapManager_, operationManager_, rvizWidget_);
  // 连接站点模块信号
  connect(stationModule_, &StationModule::stationAdded, this, [this](int stationId) {
      this->onStationsAdded({stationId});
  });
  connect(stationModule_, &StationModule::batchAddCompleted, this, [this](const std::vector<int>& stationIds, int count) {
      if (logWidget_ && !stationIds.empty()) {
          logWidget_->logStationAdded(stationIds.front(), stationIds.size(), 0, 0);
      }
      this->onStationsAdded(stationIds);
  });

  // 【重要】所有地图修改都通过 OperationManager 执行，日志由 OperationManager 统一记录
  // 禁止直接调用 MapManager 的 add/remove/update/delete 方法后再单独记录日志
  //
  // 注意：以下信号连接仅用于 UI 实时反馈，不用于日志记录
  if (logWidget_ && mapManager_) {
    connect(mapManager_, &MapManager::loadSuccess, this, [this](const QString& mapName) {
      if (logWidget_) {
        const MapData* data = mapManager_->getData();
        int stationCount = data ? data->getStationCount() : 0;
        int pathCount = data ? data->getPathCount() : 0;
        logWidget_->logMapLoaded(mapName, stationCount, pathCount);
      }
    });

    // 连接日志折叠状态变化，用于触发布局重新调整
    connect(logWidget_, &EditorLogWidget::collapseStateChanged, this, [this](bool collapsed) {
      Q_UNUSED(collapsed);
      if (layoutManager_) {
        layoutManager_->relayout();
      }
    });
  }

  // 安装 RViz 事件处理器
  installRvizEventHandlers();
  configureActions();
}

EditorModeWidget::~EditorModeWidget() {
  LOG_INFO("EditorModeWidget: Destructor called, cleaning up resources...");

  // 【关键】先置析构标志并断开子对象信号：
  // 子对象（子 QWidget、handler）在本对象析构过程中会被逐个删除，
  // 若它们在析构里发信号，回调会访问已销毁的兄弟控件/已析构成员导致段错误。
  tearingDown_ = true;
  if (boxSelectionHandler_) {
    disconnect(boxSelectionHandler_, nullptr, this, nullptr);
  }

  // 【重要】停止所有定时器
  if (markerRefreshTimer_) {
    markerRefreshTimer_->stop();
  }

  // 断开与 MapManager 的所有连接
  if (mapManager_) {
    disconnect(mapManager_, nullptr, this, nullptr);
  }

  // 【重要】不手动 delete 子对象，因为它们都使用 this 作为 parent
  // Qt 的 parent-child 机制会自动在 EditorModeWidget 销毁时删除所有子对象
  // 手动 delete 会导致双重删除问题！
  // 以下对象都使用 new XXX(this) 创建，Qt 会自动管理：
  // - rulerHandler_, boxSelectionHandler_, virtualPathHandler_
  // - contextMenuHandler_, stationMoveHandler_, stationDialogs_
  // - markerPublisher_, layoutManager_, logWidget_
  // - operationManager_, undoRedoManager_, stationModule_
  // - markerRefreshTimer_, searchDialog_, pointCloudController_

  // 只需要处理没有设置父对象的子对象（如果有的话）
  // 这里不需要做任何事，因为所有动态分配的对象都设置了父对象

  LOG_INFO("EditorModeWidget: Destructor complete, Qt will auto-delete children");
}

void EditorModeWidget::configureActions() {
  actions_ = new EditorActionSet(this, rvizWidget_, this);
  actions_->bind(EditorActionId::NewDocument, [this]() { newTxtDocument(); });
  actions_->bind(EditorActionId::OpenDocument, [this]() { onImportMap(); });
  actions_->bind(EditorActionId::Save, [this]() { onSaveMapTriggered(); });
  actions_->bind(EditorActionId::SaveAs, [this]() { saveAs(); });
  actions_->bind(EditorActionId::Search, [this]() { showSearchDialog(); });
  actions_->bind(EditorActionId::Measure, [this]() {
    if (rulerHandler_->isActive()) rulerHandler_->finish();
    else rulerHandler_->start();
  });
  actions_->bind(EditorActionId::Undo, [this]() {
    if (undoRedoManager_) undoRedoManager_->onUndoTriggered();
  });
  actions_->bind(EditorActionId::Redo, [this]() {
    if (undoRedoManager_) undoRedoManager_->onRedoTriggered();
  });
  actions_->bind(EditorActionId::DeleteSelection, [this]() {
    if (!boxSelectionHandler_ || !boxSelectionHandler_->hasSelection()) return;
    deleteSelectedStations(boxSelectionHandler_->getSelectedStationIds());
    clearBoxSelection();
    clearVirtualPaths();
  });
  actions_->bind(EditorActionId::Cancel, [this]() {
    if (rulerHandler_ && rulerHandler_->isActive()) rulerHandler_->finish();
    manualAddStationMode_ = false;
    if (toolStationBtn_) toolStationBtn_->setChecked(false);
    clearVirtualPaths();
    clearBoxSelection();
  });
  auto move = [this](int key, bool ctrl = false) {
    if (!stationMoveHandler_) return;
    if (groupRotateActive_) {
      // 整体旋转预览中：快捷键吸收进预览（直接改数据、不建命令），
      // 屏蔽标脏，由"应用"一次性提交为一条撤销。
      ScopedDirtySuppression dirtyGuard(suppressDirtyTracking_);
      stationMoveHandler_->setAbsorbMode(true);
      stationMoveHandler_->handleKeyPress(key, ctrl, false);
      stationMoveHandler_->setAbsorbMode(false);
      // XY 移动会改变选区包围盒中心：角度清0、中心按当前位置重算。
      // 旋转(A/D)与升降(W/S)不改变 XY 中心，故不清0。
      const bool isXYMove = (key == Qt::Key_Left || key == Qt::Key_Right ||
                             key == Qt::Key_Up || key == Qt::Key_Down);
      if (isXYMove) {
        groupRotateLastAngleDeg_ = 0.0;
        if (groupRotateAngleSpin_) {
          groupRotateAngleSpin_->blockSignals(true);
          groupRotateAngleSpin_->setValue(0.0);
          groupRotateAngleSpin_->blockSignals(false);
        }
        refreshGroupRotateUi();
      }
    } else {
      stationMoveHandler_->handleKeyPress(key, ctrl, false);
    }
  };
  actions_->bind(EditorActionId::MoveLeft, [move]() { move(Qt::Key_Left); });
  actions_->bind(EditorActionId::MoveRight, [move]() { move(Qt::Key_Right); });
  actions_->bind(EditorActionId::MoveUp, [move]() { move(Qt::Key_Up); });
  actions_->bind(EditorActionId::MoveDown, [move]() { move(Qt::Key_Down); });
  actions_->bind(EditorActionId::MoveForward, [move]() { move(Qt::Key_Up, true); });
  actions_->bind(EditorActionId::MoveBackward, [move]() { move(Qt::Key_Down, true); });
  actions_->bind(EditorActionId::MoveYawLeft, [move]() { move(Qt::Key_Left, true); });
  actions_->bind(EditorActionId::MoveYawRight, [move]() { move(Qt::Key_Right, true); });
  actions_->bind(EditorActionId::RotateLeft, [move]() { move(Qt::Key_A); });
  actions_->bind(EditorActionId::RotateRight, [move]() { move(Qt::Key_D); });
  actions_->bind(EditorActionId::MoveZUp, [move]() { move(Qt::Key_W); });
  actions_->bind(EditorActionId::MoveZDown, [move]() { move(Qt::Key_S); });
  actions_->bind(EditorActionId::CyclePathDirection, [this]() {
    if (virtualPathHandler_ && virtualPathHandler_->hasPaths()) virtualPathHandler_->cycleDirection();
  });
  actions_->bind(EditorActionId::CommitVirtualPaths, [this]() {
    if (virtualPathHandler_ && virtualPathHandler_->hasPaths()) virtualPathHandler_->convertToReal();
  });
}

void EditorModeWidget::newTxtDocument() {
  if (dirty_) {
    QMessageBox box(QMessageBox::Question, QStringLiteral("未保存的修改"),
                    QStringLiteral("当前 TXT 地图存在未保存修改。"),
                    QMessageBox::NoButton, this);
    QPushButton* saveButton = box.addButton(QStringLiteral("保存"), QMessageBox::AcceptRole);
    QPushButton* discardButton = box.addButton(QStringLiteral("放弃"), QMessageBox::DestructiveRole);
    box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
    DialogPresenter::exec(&box, this);
    if (box.clickedButton() == saveButton && !saveSession()) return;
    if (box.clickedButton() != saveButton && box.clickedButton() != discardButton) return;
  }
  clearVirtualPaths();
  clearBoxSelection();
  suppressDirtyTracking_ = true;
  mapManager_->getData()->clear();
  mapManager_->getData()->buildIndex();
  mapManager_->notifyDataChanged();
  suppressDirtyTracking_ = false;
  defaultMapDir_.clear();
  savedMapData_ = std::make_unique<MapData>(*mapManager_->getData());
  hasSavedDocument_ = false;
  markDirty();
}

void EditorModeWidget::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  if (layoutManager_) {
    layoutManager_->relayout();
  }
}

void EditorModeWidget::onExitEdit() {
  emit exitEditRequested();
}

void EditorModeWidget::onSaveMapTriggered() {
  saveSession();
}

bool EditorModeWidget::saveSession() {
  if (saveInProgress_) {
    LOG_WARN("EditorModeWidget::saveSession - 上一次保存尚未结束，忽略本次重复保存");
    return false;
  }
  saveInProgress_ = true;
  const bool saved = saveSessionInternal();
  saveInProgress_ = false;
  return saved;
}

bool EditorModeWidget::saveSessionInternal() {
  // H2 修复：整体旋转预览直接改写了真实 MapData（未点"应用"）。
  // 若此刻落盘会保存"未应用"的旋转结果且不进撤销栈，因此先回滚到基线再保存。
  if (groupRotateActive_) cancelGroupRotate();

  if (defaultMapDir_.isEmpty()) {
    defaultMapDir_ = DialogPresenter::existingDirectory(
        this, QStringLiteral("选择 TXT 地图保存目录"),
        lastMapDirectory_.isEmpty() ? QDir::homePath() : lastMapDirectory_,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (defaultMapDir_.isEmpty()) return false;
    lastMapDirectory_ = defaultMapDir_;
    emit mapDirectoryChanged(defaultMapDir_);
  }

  QDir mapDir(defaultMapDir_);
  if (!mapDir.exists()) {
    LOG_WARN("EditorModeWidget::onSaveMapTriggered - Map directory does not exist: %s",
             defaultMapDir_.toStdString().c_str());
    // 【修复】如果目录不存在，尝试创建
    if (!mapDir.mkpath(defaultMapDir_)) {
      // 【优化】目录创建失败时，弹出系统目录选择对话框
      LOG_WARN("EditorModeWidget::onSaveMapTriggered - Cannot create directory, prompting user to select");
      QString selectedDir = DialogPresenter::existingDirectory(
          this,
          QStringLiteral("选择地图保存目录"),
          QDir::homePath(),
          QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);

      if (selectedDir.isEmpty()) {
        // 用户取消选择
        LOG_INFO("EditorModeWidget::onSaveMapTriggered - User cancelled directory selection");
        return false;
      }

      // 用户选择了新目录，更新 defaultMapDir_ 并继续
      defaultMapDir_ = selectedDir;
      lastMapDirectory_ = selectedDir;
      mapDir.setPath(selectedDir);
      LOG_INFO("EditorModeWidget::onSaveMapTriggered - User selected new directory: %s",
               defaultMapDir_.toStdString().c_str());
    } else {
      LOG_INFO("EditorModeWidget::onSaveMapTriggered - Created map directory: %s",
               defaultMapDir_.toStdString().c_str());
    }
  }

  // 获取备份目录（maps/backups）
  QString backupsDirPath = mapDir.filePath(QStringLiteral("backups"));
  QDir backupsDir(backupsDirPath);
  if (!backupsDir.exists()) {
    if (!mapDir.mkpath(QStringLiteral("backups"))) {
      LOG_ERROR("EditorModeWidget::onSaveMapTriggered - Failed to create backups directory");
      QMessageBox::critical(this, QStringLiteral("保存失败"),
                           QStringLiteral("无法创建备份目录。"));
      return false;
    }
  }

  // 压缩地图目录（先备份现有文件）
  QStringList backupFilters;
  backupFilters << QStringLiteral("*.txt");
  QStringList mapFiles = mapDir.entryList(backupFilters, QDir::Files);

  // 打包 + 写盘期间 GUI 线程被阻塞，显示忙光标给出可视反馈，
  // 降低用户在等待期间继续连按 Ctrl+S 的概率。
  ScopedBusyCursor busyCursor;

  // 【修复】无论目录中是否有现有文件，都进行备份和保存操作
  QString backupInfo;
  if (!mapFiles.isEmpty()) {
    // 生成时间戳文件名：秒级时间戳在同一秒内重复保存会互相覆盖，这里补足到毫秒，
    // 并在极端情况下（同名文件已存在）追加序号，保证每次保存都有独立备份。
    QString timeStamp =
        QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz"));
    QString backupZipName = QStringLiteral("backup_%1.tar.gz").arg(timeStamp);
    for (int suffix = 1; backupsDir.exists(backupZipName); ++suffix) {
      backupZipName = QStringLiteral("backup_%1_%2.tar.gz").arg(timeStamp).arg(suffix);
    }
    QString backupZipPath = backupsDir.filePath(backupZipName);

    // 构建 tar 命令（只打包 txt 文件）
    QStringList tarArgs;
    tarArgs << QStringLiteral("-czvf") << backupZipPath;
    for (const QString& file : mapFiles) {
      tarArgs << file;
    }

    LOG_INFO("EditorModeWidget::onSaveMapTriggered - Running: tar %s in %s",
             tarArgs.join(" ").toStdString().c_str(),
             defaultMapDir_.toStdString().c_str());

    // 执行 tar 压缩（-C 切换到地图目录）
    QProcess tarProcess;
    tarProcess.setWorkingDirectory(defaultMapDir_);
    tarProcess.start(QStringLiteral("tar"), tarArgs);

    // 必须给等待加上限：tar 在慢盘/大地图上可能长时间不返回，阻塞 GUI 线程会让
    // 用户以为程序卡死并继续连按 Ctrl+S。超时按“备份失败但不影响保存”处理。
    constexpr int kBackupTimeoutMs = 10000;
    if (!tarProcess.waitForStarted(kBackupTimeoutMs)) {
      LOG_WARN("EditorModeWidget::onSaveMapTriggered - tar did not start within %d ms",
               kBackupTimeoutMs);
      tarProcess.kill();
      tarProcess.waitForFinished(1000);
    } else if (!tarProcess.waitForFinished(kBackupTimeoutMs)) {
      LOG_WARN("EditorModeWidget::onSaveMapTriggered - tar timed out after %d ms, killed",
               kBackupTimeoutMs);
      tarProcess.kill();
      tarProcess.waitForFinished(1000);
      QFile::remove(backupZipPath);  // 不留下半截备份包
    } else {
      int exitCode = tarProcess.exitCode();
      if (exitCode == 0) {
        LOG_INFO("EditorModeWidget::onSaveMapTriggered - Backup created: %s",
                 backupZipPath.toStdString().c_str());
        backupInfo = backupZipName;

        // 清理旧备份（只保留 maxBackupCount_ 个）
        // 使用 do-while 循环，最多删除 1000 次，防止无限循环
        int maxDeletions = maxBackupCount_ > 0 ? 1000 : 0;
        int deletedCount = 0;
        QStringList backupFiles;  // 声明在循环外
        do {
            // 每次删除前重新获取列表，确保与实际文件系统同步
            backupFiles = backupsDir.entryList(
                QStringList(QStringLiteral("backup_*.tar.gz")), QDir::Files, QDir::Time);

            // 检查是否需要继续删除
            if (backupFiles.size() <= maxBackupCount_ || deletedCount >= maxDeletions) {
                break;
            }

            QString oldestFile = backupFiles.takeLast();
            QString oldestFilePath = backupsDir.filePath(oldestFile);
            if (QFile::remove(oldestFilePath)) {
                deletedCount++;
                LOG_INFO("EditorModeWidget::onSaveMapTriggered - Removed old backup: %s",
                         oldestFilePath.toStdString().c_str());
            } else {
                // 文件删除失败也继续，防止无限循环
                LOG_WARN("EditorModeWidget::onSaveMapTriggered - Failed to remove old backup: %s",
                         oldestFilePath.toStdString().c_str());
                deletedCount++;  // 计数增加，防止无限循环
            }
        } while (deletedCount < maxDeletions);
      } else {
        QString tarStderr = tarProcess.readAllStandardError();
        LOG_WARN("EditorModeWidget::onSaveMapTriggered - tar failed with code %d: %s",
                 exitCode, tarStderr.toStdString().c_str());
        // tar 失败不影响后续保存，继续执行
      }
    }
  } else {
    LOG_INFO("EditorModeWidget::onSaveMapTriggered - No existing map files to backup");
    backupInfo = QStringLiteral("(无现有文件备份)");
  }

  // 保存最新地图（调用现有的 mapManager_->saveToDirectory）
  bool saveSuccess = mapManager_->saveToDirectory(defaultMapDir_.toStdString());

  if (saveSuccess) {
    LOG_INFO("EditorModeWidget::onSaveMapTriggered - Map saved successfully to %s",
             defaultMapDir_.toStdString().c_str());
    // 记录保存日志
    if (logWidget_) {
      logWidget_->logMapSaved(defaultMapDir_);
    }
    // 【修复】无论是否有备份，都显示成功消息（非阻塞，避免在保存里再开嵌套事件循环）
    showSaveNotice(this, QStringLiteral("保存成功"),
                   QStringLiteral("地图已保存到：%1\n\n备份文件：%2\n\n已保留最近 %3 个备份。")
                       .arg(defaultMapDir_)
                       .arg(backupInfo)
                       .arg(maxBackupCount_),
                   QMessageBox::Information);
    dirty_ = false;
    hasSavedDocument_ = true;
    if (mapManager_ && mapManager_->getData()) {
      savedMapData_ = std::make_unique<MapData>(*mapManager_->getData());
    }
    return true;
  } else {
    LOG_ERROR("EditorModeWidget::onSaveMapTriggered - Failed to save map");
    QMessageBox::warning(this->window(), QStringLiteral("保存失败"),
                         QStringLiteral("备份已创建，但保存最新地图文件失败。\n\n备份文件：%1")
                         .arg(backupInfo));
    return false;
  }
}

SaveResult EditorModeWidget::save() {
  return saveSession() ? SaveResult::Success : SaveResult::CancelledOrFailed;
}

SaveResult EditorModeWidget::saveAs() {
  const QString directory = DialogPresenter::existingDirectory(
      this, QStringLiteral("选择 TXT 地图保存目录"),
      lastMapDirectory_.isEmpty() ? QDir::homePath() : lastMapDirectory_,
      QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
  if (directory.isEmpty()) return SaveResult::CancelledOrFailed;
  defaultMapDir_ = directory;
  lastMapDirectory_ = directory;
  emit mapDirectoryChanged(defaultMapDir_);
  return save();
}

void EditorModeWidget::discardChanges() {
  if (!mapManager_) return;
  // 预览态先取消：丢弃基线快照，避免之后的脏标志还原覆盖 discard 的结果
  if (groupRotateActive_) cancelGroupRotate();
  if (savedMapData_) {
    suppressDirtyTracking_ = true;
    *mapManager_->getData() = *savedMapData_;
    mapManager_->getData()->buildIndex();
    mapManager_->notifyDataChanged();
    suppressDirtyTracking_ = false;
  }
  dirty_ = false;
}

void EditorModeWidget::activateSession() {
  setEnabled(true);
  if (actions_) actions_->setActive(true);
  if (rvizWidget_) rvizWidget_->setRenderingActive(true);
  forceRefreshEditorRviz();
}

void EditorModeWidget::deactivateSession() {
  // 离开编辑页时退出整体旋转预览：预览数据已写入 MapData 但被屏蔽标脏，
  // 若直接离开会造成"数据已变但不提示未保存"，因此先回滚到基线。
  if (groupRotateActive_) cancelGroupRotate();
  if (rulerHandler_ && rulerHandler_->isActive()) rulerHandler_->finish();
  manualAddStationMode_ = false;
  if (actions_) actions_->setActive(false);
  clearRvizMarkers();
  if (rvizWidget_) rvizWidget_->setRenderingActive(false);
  // 先收起以本页为父控件的模态框，再禁用页面：禁用父控件会让正在 exec() 的
  // 模态框失效且无法退出，界面会彻底卡死。
  if (DialogPresenter::dismissModalsOwnedBy(this)) {
    LOG_WARN("EditorModeWidget::deactivateSession - 关闭了仍挂在本页上的模态对话框");
  }
  setEnabled(false);
}

void EditorModeWidget::setPointCloudDisplayMode(PointCloudDisplayMode mode,
                                                bool importedDataAvailable) {
  if (rvizWidget_) rvizWidget_->setPointCloudDisplayMode(mode, importedDataAvailable);
}

std::optional<RenderSnapshot> EditorModeWidget::savedSnapshot() const {
  if (!hasSavedDocument_) return std::nullopt;
  RenderSnapshot snapshot;
  snapshot.protocol = QStringLiteral("TXT");
  snapshot.directory = defaultMapDir_;
  const MapData* data = savedMapData_ ? savedMapData_.get() : (mapManager_ ? mapManager_->getData() : nullptr);
  if (!data) return std::nullopt;
  QMap<int, QVector3D> positions;
  for (const Station& station : data->stations) {
    RenderNode node;
    node.key = QString::number(station.id);
    node.label = station.name.empty() ? node.key : QString::fromStdString(station.name);
    node.pose = station.pose;
    node.floor = station.floor;
    snapshot.nodes.push_back(node);
    positions[station.id] = QVector3D(station.pose.position.x, station.pose.position.y, station.pose.position.z);
  }
  int edgeIndex = 0;
  for (const Station& station : data->stations) {
    for (const OutgoingPath& path : station.outgoingPaths) {
      if (!positions.contains(path.toStationId)) continue;
      RenderEdge edge;
      edge.key = QStringLiteral("%1_%2_%3").arg(station.id).arg(path.toStationId).arg(edgeIndex++);
      edge.floor = station.floor;
      edge.points = {positions.value(station.id), positions.value(path.toStationId)};
      snapshot.edges.push_back(edge);
    }
  }
  return snapshot;
}

void EditorModeWidget::onImportPointCloud() {
    pointCloudController_->importPointCloud(window(), currentFloor_, &defaultPointcloudDir_);
}

void EditorModeWidget::onExportPcdImage() {
    pointCloudController_->exportImage(window());
}

void EditorModeWidget::onImportMap() {
  QMenu menu(this);
  menu.setStyleSheet(QStringLiteral(
      "QMenu { background-color: #2b2b2b; color: white; border: 1px solid #444; }"
      "QMenu::item:selected { background-color: #4a90d9; }"));
  QAction* importAction = menu.addAction(QStringLiteral("导入地图..."));
  QAction* exportJsonAction = menu.addAction(QStringLiteral("导出 JSON V2..."));

  QPoint popupPos = importMapBtn_
      ? importMapBtn_->mapToGlobal(QPoint(0, importMapBtn_->height()))
      : QCursor::pos();
  QAction* selectedAction = menu.exec(popupPos);
  if (!selectedAction) {
    return;
  }

  if (selectedAction == exportJsonAction) {
    const QString selectedDir = DialogPresenter::existingDirectory(
        this,
        QStringLiteral("选择 JSON V2 导出父目录"),
        lastMapDirectory_.isEmpty() ? QDir::homePath() : lastMapDirectory_,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (selectedDir.isEmpty()) {
      return;
    }

    TxtJsonExportOptions exportOptions;
    bool hasCarport = false;
    for (const Station& station : mapManager_->getData()->stations)
      hasCarport = hasCarport || static_cast<bool>(station.carport);
    if (hasCarport) {
      QDialog geometryDialog(this);
      geometryDialog.setWindowTitle(QStringLiteral("补录 schema_v2 库位几何"));
      auto* form = new QFormLayout(&geometryDialog);
      auto makeNumber = [&geometryDialog](double value, double minimum) {
        auto* edit = new QDoubleSpinBox(&geometryDialog);
        edit->setRange(minimum, 1000000.0);
        edit->setDecimals(4);
        edit->setValue(value);
        return edit;
      };
      auto* length = makeNumber(1.0, 0.0001);
      auto* width = makeNumber(1.0, 0.0001);
      auto* height = makeNumber(1.0, 0.0001);
      auto* poseX = makeNumber(0.0, -1000000.0);
      auto* poseY = makeNumber(0.0, -1000000.0);
      auto* poseZ = makeNumber(0.0, -1000000.0);
      auto* poseYaw = makeNumber(0.0, -1000000.0);
      form->addRow(QStringLiteral("长度 X (m)"), length);
      form->addRow(QStringLiteral("宽度 Y (m)"), width);
      form->addRow(QStringLiteral("高度 Z (m)"), height);
      form->addRow(QStringLiteral("局部偏移 X (m)"), poseX);
      form->addRow(QStringLiteral("局部偏移 Y (m)"), poseY);
      form->addRow(QStringLiteral("局部偏移 Z (m)"), poseZ);
      form->addRow(QStringLiteral("附加偏航 (rad)"), poseYaw);
      auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                                           &geometryDialog);
      form->addRow(buttons);
      connect(buttons, &QDialogButtonBox::accepted, &geometryDialog, &QDialog::accept);
      connect(buttons, &QDialogButtonBox::rejected, &geometryDialog, &QDialog::reject);
      if (DialogPresenter::exec(&geometryDialog, this) != QDialog::Accepted) return;
      exportOptions.stockLength = length->value();
      exportOptions.stockWidth = width->value();
      exportOptions.stockHeight = height->value();
      exportOptions.stockPoseX = poseX->value();
      exportOptions.stockPoseY = poseY->value();
      exportOptions.stockPoseZ = poseZ->value();
      exportOptions.stockPoseYaw = poseYaw->value();
    }
    TxtToJsonExporter exporter;
    const ExportResult result = exporter.exportMap(*mapManager_->getData(), selectedDir, exportOptions);
    if (result.success) {
      QString detail = QStringLiteral("地图已导出到：%1").arg(result.outputDirectory);
      if (!result.warnings.isEmpty()) detail += QStringLiteral("\n\n警告：\n%1").arg(result.warnings.join('\n'));
      QMessageBox::information(this, QStringLiteral("导出成功"),
                               detail);
    } else {
      const QString details = result.errors.isEmpty()
        ? result.error
        : QStringLiteral("生成的 schema_v2 地图校验失败：\n%1").arg(result.errors.join('\n'));
      QMessageBox::warning(this, QStringLiteral("导出失败"),
                           details);
    }
    return;
  }
  if (selectedAction != importAction) {
    return;
  }

  if (dirty_) {
    QMessageBox box(QMessageBox::Question, QStringLiteral("未保存的修改"),
                    QStringLiteral("当前 TXT 地图存在未保存修改。"),
                    QMessageBox::NoButton, this);
    QPushButton* save = box.addButton(QStringLiteral("保存"), QMessageBox::AcceptRole);
    QPushButton* discard = box.addButton(QStringLiteral("放弃"), QMessageBox::DestructiveRole);
    box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
    box.setDefaultButton(save);
    DialogPresenter::exec(&box, this);
    if (box.clickedButton() == save && !saveSession()) return;
    if (box.clickedButton() != save && box.clickedButton() != discard) return;
  }

  QString defaultPath = lastMapDirectory_;
  if (defaultPath.isEmpty()) {
    defaultPath = QDir::homePath();
  }
  QFileInfo defaultPathInfo(defaultPath);
  if (defaultPathInfo.isFile()) {
    defaultPath = defaultPathInfo.absolutePath();
  }
  if (!QDir(defaultPath).exists()) {
    LOG_WARN("EditorModeWidget::onImportMap - default map_dir does not exist: %s",
             defaultPath.toStdString().c_str());
    defaultPath = QDir::homePath();
  }
  LOG_INFO("EditorModeWidget::onImportMap - opening file dialog at: %s",
           defaultPath.toStdString().c_str());

  QStringList files = DialogPresenter::openFileNames(
      this,
      QStringLiteral("选择 TXT 地图文件"),
      defaultPath,
      QStringLiteral("TXT 地图 (*.txt);;所有文件 (*)"));

  if (!files.isEmpty()) {
    QString dir = QFileInfo(files.first()).absolutePath();
    onImportMapTriggered(dir);
  }
}

void EditorModeWidget::onImportMapTriggered(const QString& dir) {
  defaultMapDir_ = dir;
  lastMapDirectory_ = dir;

  // 清除旧地图相关的 UI 状态
  clearVirtualPaths();
  clearBoxSelection();
  selectedStationId_ = -1;
  hasRealPaths_ = false;
  if (virtualPathHandler_) {
    virtualPathHandler_->clear();
  }

  bool success = mapManager_->loadFromDirectory(dir.toStdString());
  if (success) {
    hasSavedDocument_ = true;
    emit mapDirectoryChanged(dir);
    if (titleLabel_) {
      const MapData* data = mapManager_->getData();
      titleLabel_->setText(QStringLiteral("部署工具 V" FORKLIFT_NAV_DEPLOY_VERSION " · TXT 地图编辑 - %1")
                               .arg(QString::fromStdString(data ? data->mapName : std::string())));
    }
    // 更新楼层选择下拉框
    updateFloorCombo();
  } else {
    QMessageBox::warning(this->window(), QStringLiteral("导入失败"),
                        QStringLiteral("无法加载地图目录：\n%1").arg(dir));
  }
}

void EditorModeWidget::onToolStationToggled(bool checked) {
  LOG_INFO("EditorModeWidget::onToolStationToggled - checked=%d", checked ? 1 : 0);

  if (checked) {
    if (toolRouteBtn_) {
      toolRouteBtn_->setChecked(false);
    }

    // 显示站点添加菜单（包含基于车辆位姿添加和批量添加选项）
    QMenu menu(this);
    menu.setStyleSheet(QStringLiteral(
        "QMenu { background-color: #2b2b2b; color: white; border: 1px solid #444; }"
        "QMenu::item:selected { background-color: #4a90d9; }"));

    QAction* addAtVehiclePoseAction = menu.addAction(QStringLiteral("📍 基于车辆位姿添加站点"));
    addAtVehiclePoseAction->setToolTip(QStringLiteral("在车辆当前位置添加站点（需要订阅 /current_pose）"));

    QAction* batchAddAction = menu.addAction(QStringLiteral("📋 批量添加站点..."));
    batchAddAction->setToolTip(QStringLiteral("根据设置的距离和方向批量添加站点"));

    menu.addSeparator();

    QAction* manualAddAction = menu.addAction(QStringLiteral("✏️ 手动点击添加站点"));
    manualAddAction->setToolTip(QStringLiteral("在地图上点击位置添加站点"));

    // 显示菜单在工具按钮下方
    QPoint popupPos = toolStationBtn_->mapToGlobal(QPoint(0, toolStationBtn_->height()));
    QAction* selectedAction = menu.exec(popupPos);

    if (selectedAction == addAtVehiclePoseAction) {
      manualAddStationMode_ = false;
      toolStationBtn_->setChecked(false);
      onAddStationAtVehiclePose();
    } else if (selectedAction == batchAddAction) {
      manualAddStationMode_ = false;
      toolStationBtn_->setChecked(false);
      onShowBatchAddStationDialog();
    } else if (selectedAction == manualAddAction) {
      manualAddStationMode_ = true;
      toolStationBtn_->setChecked(true);
    } else {
      manualAddStationMode_ = false;
      toolStationBtn_->setChecked(false);
    }
  } else {
    manualAddStationMode_ = false;
  }
}

void EditorModeWidget::onAddStationAtVehiclePose() {
  if (stationModule_) {
    stationModule_->addStationAtVehiclePose(this, currentFloor_);
  }
}

void EditorModeWidget::onShowBatchAddStationDialog() {
  if (stationModule_) {
    QDialog* dialog = stationModule_->getBatchAddDialog(this);
    // 每次显示对话框前刷新站点列表，确保显示最新的站点
    stationModule_->refreshStationList();
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
  }
}

void EditorModeWidget::onAddPathRequested(int fromId, int toId, int direction) {
  // direction: 0=双向, 1=出去(起点->终点), 2=进去(终点->起点)
  std::vector<std::pair<int, int>> paths;

  if (direction == 0) {  // 双向
    paths.push_back({fromId, toId});
    paths.push_back({toId, fromId});
  } else if (direction == 1) {  // 出去
    paths.push_back({fromId, toId});
  } else {  // 进去
    paths.push_back({toId, fromId});
  }

  // 使用 AddPathsCommand 添加路径
  if (operationManager_ && contextMenuHandler_) {
    double defaultSpeedKmh = contextMenuHandler_->getSettings().defaultSpeed;
    auto cmd = std::make_unique<AddPathsCommand>(mapManager_, paths, defaultSpeedKmh);
    operationManager_->execute(std::move(cmd));
  }

  // 记录日志
  if (direction == 0) {
    logWidget_->log(ELogOperation::PATH_ADD,
        QStringLiteral("添加路径 [站点%1→站点%2、站点%3→站点%1]")
        .arg(fromId).arg(toId).arg(toId).arg(fromId),
        QStringLiteral("双向路径已添加"));
  } else if (direction == 1) {
    logWidget_->log(ELogOperation::PATH_ADD,
        QStringLiteral("添加路径 [站点%1→站点%2]")
        .arg(fromId).arg(toId),
        QStringLiteral("路径已添加"));
  } else {
    logWidget_->log(ELogOperation::PATH_ADD,
        QStringLiteral("添加路径 [站点%1→站点%2]")
        .arg(toId).arg(fromId),
        QStringLiteral("路径已添加"));
  }
}

void EditorModeWidget::onToolRouteToggled(bool on) {
  // 路径工具切换处理（预留接口）
  if (on) {
    LOG_INFO("EditorModeWidget: Route tool activated");
  } else {
    LOG_INFO("EditorModeWidget: Route tool deactivated");
  }
}

void EditorModeWidget::onToolCurvePathClicked() {
  // 方案二：使用浮动面板进行曲线路径编辑

  // 1. 确保面板已初始化
  if (!curvePathPanel_) {
    LOG_WARN("EditorModeWidget::onToolCurvePathClicked: curvePathPanel_ is null");
    return;
  }

  // 2. 更新面板数据
  curvePathPanel_->setMapManager(mapManager_);
  curvePathPanel_->setOperationManager(operationManager_);
  curvePathPanel_->setMarkerPublisher(markerPublisher_);
  curvePathPanel_->setCurrentFloor(currentFloor_);

  // 【优化】检查是否已框选了站点
  std::vector<int> selectedStations;
  if (boxSelectionHandler_) {
    selectedStations = boxSelectionHandler_->getSelectedStationIds();
  }

  if (!selectedStations.empty()) {
    // 有框选站点，传递多选站点列表给面板
    curvePathPanel_->setSelectedStationIds(selectedStations);
    LOG_INFO("EditorModeWidget::onToolCurvePathClicked: Pre-initialized with %zu selected stations: %s",
             selectedStations.size(),
             [selectedStations]() {
               QString ids;
               for (int id : selectedStations) {
                 ids += QString::number(id) + " ";
               }
               return ids;
             }().toStdString().c_str());

    const std::vector<int> previewEndpointIds = curvePathPanel_->getPreviewEndpointStationIds();
    if (!previewEndpointIds.empty()) {
      QString endpointIds;
      for (int id : previewEndpointIds) {
        endpointIds += QString::number(id) + " ";
      }
      LOG_INFO("EditorModeWidget::onToolCurvePathClicked: preview endpoints=[%s]",
               endpointIds.toStdString().c_str());
    }

    // 如果只有2个站点，也设置初始站点ID
    if (selectedStations.size() == 2) {
      curvePathPanel_->setInitialStationIds(selectedStations[0], selectedStations[1]);
    }

    // 进入曲线编辑时，隐藏除最终起终点外的基础地图本体显示
    if (markerPublisher_ && selectedStations.size() > 2) {
      std::vector<int> hiddenStationIds;
      for (int id : selectedStations) {
        if (std::find(previewEndpointIds.begin(), previewEndpointIds.end(), id) == previewEndpointIds.end()) {
          hiddenStationIds.push_back(id);
        }
      }
      markerPublisher_->setTemporarilyHiddenStations(hiddenStationIds);
      markerPublisher_->publish(currentFloor_);
    }

    // 清空框选容器和其高亮，避免和曲线预览/中间点高亮重叠
    boxSelectionHandler_->clearSelection();
  } else {
    LOG_WARN("EditorModeWidget::onToolCurvePathClicked: No stations selected, boxSelectionHandler_=%p",
             static_cast<void*>(boxSelectionHandler_));
  }

  // 3. 显示面板（这会初始化控制点）
  curvePathPanel_->showPanel();

  // 【关键修改】在面板显示并初始化控制点之后再激活处理器
  // 否则处理器会在控制点被初始化之前获取到 (0,0) 的默认值
  if (curveControlHandler_) {
    curveControlHandler_->activate();
  }

  // 4. 启用曲线控制模式，禁用框选功能
  if (rvizWidget_) {
    rvizWidget_->setCurveControlModeActive(true);
  }

  // 5. 触发布局重排以更新面板位置
  if (layoutManager_) {
    layoutManager_->relayout();
  }

  LOG_INFO("EditorModeWidget: Curve path panel shown, control handler activated, curve control mode enabled");

  // 保留对话框功能作为备用方案
  // 如果用户想使用对话框而不是浮动面板，可以在这里添加一个选项
  // 暂时禁用对话框
  /*
  // 创建曲线路径对话框
  if (!curvePathDialog_) {
    curvePathDialog_ = new CurvePathDialog(this);
    curvePathDialog_->setMapManager(mapManager_);
    curvePathDialog_->setCurrentFloor(currentFloor_);

    // 连接信号
    connect(curvePathDialog_, &CurvePathDialog::curvePathCreated,
            this, [this](const std::vector<int>& stationIds,
                        const std::vector<std::pair<int, int>>& paths) {
      // 记录日志
      if (logWidget_ && !stationIds.empty()) {
        logWidget_->logStationAdded(stationIds.front(), stationIds.size(), 0, 0);
        logWidget_->log(ELogOperation::PATH_ADD,
            QStringLiteral("添加曲线路径 [站点%1 → 站点%2]")
                .arg(stationIds.front())
                .arg(stationIds.back()),
            QStringLiteral("创建 %1 个站点，%2 条路径")
                .arg(stationIds.size())
                .arg(paths.size()),
            stationIds.front());
      }
    });
  }

  // 更新当前楼层
  curvePathDialog_->setCurrentFloor(currentFloor_);

  // 显示对话框
  curvePathDialog_->show();
  */
}

void EditorModeWidget::onCurvePathPanelShown() {
  LOG_INFO("EditorModeWidget: Curve path panel shown");
}

void EditorModeWidget::onCurvePathPanelHidden() {
  exitCurveEditMode(false);
  LOG_INFO("EditorModeWidget: Curve path panel hidden, curve edit mode reset");
}

void EditorModeWidget::exitCurveEditMode(bool clearSelection) {
  if (clearSelection && boxSelectionHandler_) {
    boxSelectionHandler_->clearSelection();
  }

  if (markerPublisher_) {
    markerPublisher_->clearTemporarilyHiddenStations();
    markerPublisher_->clearCurvePathPreview();
    markerPublisher_->clearMultiSelectPreview();
    markerPublisher_->publish(currentFloor_);
  }

  if (curveControlHandler_) {
    curveControlHandler_->deactivate();
  }

  if (rvizWidget_) {
    rvizWidget_->setCurveControlDragActive(false);
    rvizWidget_->setCurveControlModeActive(false);
  }
}

void EditorModeWidget::onCurvePathCreated(const std::vector<int>& stationIds,
                                         const std::vector<std::pair<int, int>>& paths) {
  LOG_INFO("EditorModeWidget::onCurvePathCreated: %zu stations, %zu paths",
           stationIds.size(), paths.size());

  // 记录日志
  if (logWidget_ && stationIds.size() >= 2) {
    logWidget_->log(ELogOperation::PATH_ADD,
        QStringLiteral("曲线重编辑 [站点%1 → 站点%2]")
            .arg(stationIds.front())
            .arg(stationIds.back()),
        QStringLiteral("更新 %1 条路径")
            .arg(paths.size()),
        stationIds.front());
  }

  exitCurveEditMode(true);
}

void EditorModeWidget::onCurvePathCancelled() {
  LOG_INFO("EditorModeWidget::onCurvePathCancelled");
  exitCurveEditMode(true);
}

void EditorModeWidget::onReeditCurvePathRequested(const std::vector<int>& stationIds) {
  if (!curvePathPanel_ || stationIds.size() < 2) {
    LOG_WARN("EditorModeWidget::onReeditCurvePathRequested: invalid panel or station count=%zu", stationIds.size());
    return;
  }

  curvePathPanel_->setMapManager(mapManager_);
  curvePathPanel_->setOperationManager(operationManager_);
  curvePathPanel_->setMarkerPublisher(markerPublisher_);
  curvePathPanel_->setCurrentFloor(currentFloor_);
  curvePathPanel_->setEditStationSequence(stationIds);

  if (markerPublisher_ && stationIds.size() > 2) {
    std::vector<int> hiddenStationIds = stationIds;
    hiddenStationIds.erase(hiddenStationIds.begin());
    hiddenStationIds.pop_back();
    markerPublisher_->setTemporarilyHiddenStations(hiddenStationIds);
    markerPublisher_->publish(currentFloor_);
  }

  if (boxSelectionHandler_) {
    boxSelectionHandler_->clearSelection();
  }

  curvePathPanel_->showPanel();

  if (curveControlHandler_) {
    curveControlHandler_->activate();
  }

  if (rvizWidget_) {
    rvizWidget_->setCurveControlModeActive(true);
  }

  if (layoutManager_) {
    layoutManager_->relayout();
  }
}

// 【优化】使用静态防抖定时器，避免频繁刷新
void EditorModeWidget::onMapDataChanged() {
  if (!suppressDirtyTracking_) markDirty();
  // 静态定时器用于防抖
  static QTimer* debounceTimer = nullptr;

  if (!debounceTimer) {
    debounceTimer = new QTimer();
    debounceTimer->setSingleShot(true);
    debounceTimer->setInterval(100);  // 100ms 防抖
    QObject::connect(debounceTimer, &QTimer::timeout, this, [this]() {
      updateRvizMarkers();
    });
  }

  if (!debounceTimer->isActive()) {
    debounceTimer->start();
  }
}

// 局部更新：只更新特定站点的显示（包括站点标记、高亮、虚拟路径）
// 【优化】使用静态防抖定时器，避免频繁刷新
void EditorModeWidget::onStationPropertyChanged(int stationId) {
  if (!suppressDirtyTracking_) markDirty();
  // 静态定时器用于防抖
  static QTimer* debounceTimer = nullptr;
  static std::vector<int> pendingStationIds;

  if (!debounceTimer) {
    debounceTimer = new QTimer();
    debounceTimer->setSingleShot(true);
    debounceTimer->setInterval(100);  // 100ms 防抖
    QObject::connect(debounceTimer, &QTimer::timeout, this, [this]() {
      if (!pendingStationIds.empty() && markerPublisher_) {
        markerPublisher_->updateStations(pendingStationIds);
        pendingStationIds.clear();
      }
    });
  }

  pendingStationIds.push_back(stationId);
  if (!debounceTimer->isActive()) {
    debounceTimer->start();
  }

  // 高亮和路径使用现有的局部更新机制，避免全局刷新
  if (boxSelectionHandler_) {
    boxSelectionHandler_->refreshHighlights();
  }
  if (virtualPathHandler_) {
    virtualPathHandler_->refreshPaths();
  }
}

// 路径删除后的局部更新：删除指定路径标记
void EditorModeWidget::onPathsRemoved(const std::vector<std::pair<int, int>>& paths) {
  if (!suppressDirtyTracking_) markDirty();
  if (markerPublisher_) {
    markerPublisher_->deletePaths(paths);
  }
}

// 路径添加后的局部更新：添加指定路径标记
void EditorModeWidget::onPathsAdded(const std::vector<std::pair<int, int>>& paths) {
  if (!suppressDirtyTracking_) markDirty();
  if (markerPublisher_) {
    markerPublisher_->addPaths(paths);
  }
}

// 站点添加后的局部更新：添加指定站点标记
void EditorModeWidget::onStationsAdded(const std::vector<int>& stationIds) {
  if (!suppressDirtyTracking_) markDirty();
  if (markerPublisher_) {
    markerPublisher_->updateStations(stationIds);
  }
}

void EditorModeWidget::onMapLoadSuccess(const QString& mapName) {
  LOG_INFO("EditorModeWidget: onMapLoadSuccess called with mapName=%s", mapName.toStdString().c_str());
  updateFloorCombo();
  updateRvizMarkers();
  if (titleLabel_) {
    titleLabel_->setText(QStringLiteral("部署工具 V" FORKLIFT_NAV_DEPLOY_VERSION " · TXT 地图编辑 - %1").arg(mapName));
  }
  dirty_ = false;
  if (mapManager_ && mapManager_->getData()) {
    savedMapData_ = std::make_unique<MapData>(*mapManager_->getData());
  }
}

void EditorModeWidget::onMapLoadFailed(const QString& error) {
  QMessageBox::warning(this->window(), QStringLiteral("导入失败"), error);
}

void EditorModeWidget::onCarportNameDuplicateError(const QString& carportName) {
  QMessageBox::warning(this->window(), QStringLiteral("库位名称重复"),
      QStringLiteral("库位名称 '%1' 已存在，请使用不同的名称。").arg(carportName));
}

void EditorModeWidget::updateFloorCombo() {
  if (!floorCombo_ || !mapManager_) return;

  const MapData* data = mapManager_->getData();
  if (!data) return;

  floorCombo_->blockSignals(true);
  floorCombo_->clear();

  std::vector<int> floors = data->getAllFloorIds();
  std::sort(floors.begin(), floors.end());

  for (int floor : floors) {
    floorCombo_->addItem(QStringLiteral("%1楼").arg(floor), floor);
  }

  if (floorCombo_->count() > 0) {
    floorCombo_->setCurrentIndex(0);
    currentFloor_ = floorCombo_->currentData().toInt();
    if (boxSelectionHandler_) boxSelectionHandler_->setCurrentFloor(currentFloor_);
  }

  floorCombo_->blockSignals(false);
}

void EditorModeWidget::onFloorSelectionChanged(int index) {
  if (index < 0 || !floorCombo_) return;

  int floor = floorCombo_->itemData(index).toInt();
  currentFloor_ = floor;
  if (boxSelectionHandler_) boxSelectionHandler_->setCurrentFloor(floor);

  // 同步更新站点模块的当前楼层
  if (stationModule_) {
    stationModule_->setCurrentFloor(floor);
  }

  // 同步更新点云管理器，切换楼层后只显示该楼层的点云
  PointCloudManager::instance().setCurrentFloor(floor);

  // 【关键修复】同步更新RViz标记发布器的当前楼层
  // 否则移动站点时，站点标记会因楼层不匹配而被过滤掉，导致站点本身不移动
  if (markerPublisher_) {
    markerPublisher_->setCurrentFloor(floor);
  }

  // 清除选中状态（因为选中的站点可能不在当前楼层）
  clearBoxSelection();
  selectedStationId_ = -1;

  // 根据该楼层所有站点的边界框自动调整视角和缩放
  if (rvizWidget_ && mapManager_) {
    const MapData* data = mapManager_->getData();
    if (data) {
      double minX = std::numeric_limits<double>::max();
      double minY = std::numeric_limits<double>::max();
      double maxX = std::numeric_limits<double>::lowest();
      double maxY = std::numeric_limits<double>::lowest();
      int count = 0;

      for (const auto& station : data->stations) {
        if (station.floor == floor) {
          minX = std::min(minX, station.pose.position.x);
          minY = std::min(minY, station.pose.position.y);
          maxX = std::max(maxX, station.pose.position.x);
          maxY = std::max(maxY, station.pose.position.y);
          count++;
        }
      }

      if (count > 1) {
        rvizWidget_->focusOnRegion(minX, minY, maxX, maxY);
        LOG_INFO("EditorModeWidget: Floor %d switched, focused on region [%.2f, %.2f] to [%.2f, %.2f] with %d stations",
                 floor, minX, minY, maxX, maxY, count);
      } else if (count == 1) {
        geometry_msgs::Point center;
        center.x = minX;
        center.y = minY;
        center.z = 0.0;
        rvizWidget_->focusOnPoint(center);
        LOG_INFO("EditorModeWidget: Floor %d switched, focused on single station at (%.2f, %.2f)",
                 floor, center.x, center.y);
      }
    }
  }

  // 刷新显示
  updateRvizMarkers();
  if (rvizWidget_) {
    rvizWidget_->update();
  }
}

void EditorModeWidget::updateRvizMarkers() {
  if (!markerRefreshTimer_) return;
  markerRefreshTimer_->stop();
  markerRefreshTimer_->start(50);
}

void EditorModeWidget::clearRvizMarkers() {
  if (!rvizWidget_ || !markerPublisher_) return;

  // 清除编辑相关的选择标记和状态
  static ros::NodeHandle* pNh = nullptr;
  if (!pNh) {
    pNh = new ros::NodeHandle();
  }

  // 先清除选择状态，确保内部状态正确
  if (boxSelectionHandler_) {
    boxSelectionHandler_->clearSelection();
  }
  if (virtualPathHandler_) {
    virtualPathHandler_->clear();
  }

  ros::Time now = ros::Time::now();

  // 清除编辑模式的标记
  visualization_msgs::MarkerArray deleteArray;
  visualization_msgs::Marker deleteAll;
  deleteAll.action = visualization_msgs::Marker::DELETEALL;
  deleteAll.header.stamp = now;
  deleteAll.header.frame_id = "map";

  // 清除选择矩形标记
  static ros::Publisher selRectPub = pNh->advertise<visualization_msgs::MarkerArray>("selection_rect_markers", 10, true);
  deleteAll.ns = "selection_rect";
  deleteArray.markers.push_back(deleteAll);
  selRectPub.publish(deleteArray);
  deleteArray.markers.clear();

  // 清除选择高亮标记
  static ros::Publisher selHighPub = pNh->advertise<visualization_msgs::MarkerArray>("selection_highlight_markers", 10, true);
  deleteAll.ns = "selection_highlight";
  deleteArray.markers.push_back(deleteAll);
  selHighPub.publish(deleteArray);
  deleteArray.markers.clear();

  // 清除虚拟路径标记
  static ros::Publisher virtualPathPub = pNh->advertise<visualization_msgs::MarkerArray>("virtual_path_markers", 10, true);
  deleteAll.ns = "virtual_path";
  deleteArray.markers.push_back(deleteAll);
  virtualPathPub.publish(deleteArray);
  deleteArray.markers.clear();

  // 【关键】清除主界面的地图标记，防止切换回来时残留
  static ros::Publisher mapMarkersPub = pNh->advertise<visualization_msgs::MarkerArray>("map_markers", 10, true);
  std::vector<std::string> mainNamespaces = {
      "basic_shapes", "MapMrkrArr", "yaw_arrows", "pitch_arrows",
      "roll_arrows", "pitch_z_lines", "roll_z_lines",
      "station_spheres", "path_arrows", "preview_stations"
  };
  for (const auto& ns : mainNamespaces) {
    deleteAll.ns = ns;
    deleteArray.markers.push_back(deleteAll);
  }
  mapMarkersPub.publish(deleteArray);
  deleteArray.markers.clear();

  // 给 RViz 足够时间处理 DELETEALL，避免marker残留
  // 【优化】使用 QTimer 异步延迟，避免阻塞 UI 线程
  QTimer::singleShot(100, this, [this]() {
      // 刷新 RViz
      rvizWidget_->repaint();
      rvizWidget_->update();
      rvizWidget_->forceRefresh();
  });
}

void EditorModeWidget::flushRvizMarkers() {
  if (!markerPublisher_ || !mapManager_) {
    // 停止定时器，防止持续触发
    if (markerRefreshTimer_) {
      markerRefreshTimer_->stop();
    }
    return;
  }

  const MapData* data = mapManager_->getData();
  if (!data) {
    LOG_WARN("EditorModeWidget: map data is null");
    // 停止定时器，防止持续触发
    if (markerRefreshTimer_) {
      markerRefreshTimer_->stop();
    }
    return;
  }

  markerPublisher_->publish(currentFloor_);

  // 【优化】完成后停止定时器，防止持续触发
  // 只有下次调用 updateRvizMarkers() 时才会重新启动
  if (markerRefreshTimer_) {
    markerRefreshTimer_->stop();
  }

  LOG_DEBUG("EditorModeWidget: flushRvizMarkers completed for floor %d",
           currentFloor_);
}

void EditorModeWidget::keyPressEvent(QKeyEvent* event) {
  QWidget::keyPressEvent(event);
}

void EditorModeWidget::showSearchDialog() {
  QVector<EditorSearchRecord> records;
  if (const MapData* data = mapManager_ ? mapManager_->getData() : nullptr) {
    records.reserve(static_cast<int>(data->stations.size()));
    for (const Station& station : data->stations) {
      EditorSearchRecord record;
      record.id = QString::number(station.id);
      record.name = station.carport
          ? QString::fromStdString(station.carport->name)
          : QString::fromStdString(station.name);
      record.category = station.carport ? QStringLiteral("库位") : QString();
      record.x = station.pose.position.x;
      record.y = station.pose.position.y;
      record.z = station.pose.position.z;
      const auto& q = station.pose.orientation;
      record.yawDegrees = std::atan2(2.0 * (q.w * q.z + q.x * q.y),
                                     1.0 - 2.0 * (q.y * q.y + q.z * q.z)) * 180.0 / M_PI;
      records.push_back(record);
    }
  }
  if (!searchDialog_) {
    searchDialog_ = new EditorSearchDialog(rvizWidget_, records, this);
    connect(searchDialog_, &EditorSearchDialog::recordSelected,
            this, [this](const QString& id, double x, double y, double, double angleDeg) {
              selectedStationId_ = id.toInt();
              if (propXEdit_) {
                propXEdit_->setText(QString::number(x, 'f', 3));
              }
              if (propYEdit_) {
                propYEdit_->setText(QString::number(y, 'f', 3));
              }
              if (propAngleEdit_) {
                propAngleEdit_->setText(QString::number(angleDeg, 'f', 1) + QStringLiteral("°"));
              }
            });
  } else {
    searchDialog_->setRecords(records);
  }

  DialogPresenter::present(searchDialog_, this);
}

void EditorModeWidget::onSearchPoint() {
  showSearchDialog();
}

void EditorModeWidget::onViewChanged(int index) {
  Q_UNUSED(index);
  if (!rvizWidget_ || !viewCombo_) return;

  QString viewType = viewCombo_->currentData().toString();
  rvizWidget_->setViewType(viewType);

  LOG_INFO("EditorModeWidget: Switched to view type: %s", viewType.toStdString().c_str());
}

void EditorModeWidget::installRvizEventHandlers() {
  if (!rvizWidget_) return;

  // 连接 RvizEmbedWidget 的框选信号到 BoxSelectionHandler
  connect(rvizWidget_, &RvizEmbedWidget::boxSelectStarted, boxSelectionHandler_, &BoxSelectionHandler::startSelection);
  connect(rvizWidget_, &RvizEmbedWidget::boxSelectUpdated, boxSelectionHandler_, &BoxSelectionHandler::updateSelection);
  connect(rvizWidget_, &RvizEmbedWidget::boxSelectFinished, boxSelectionHandler_, &BoxSelectionHandler::finishSelection);
  connect(rvizWidget_, &RvizEmbedWidget::boxSelectCanceled, boxSelectionHandler_, &BoxSelectionHandler::cancelSelection);

  // 连接右键和左键点击信号
  connect(rvizWidget_, &RvizEmbedWidget::rightClickSignal, this, &EditorModeWidget::onRvizRightClick);
  connect(rvizWidget_, &RvizEmbedWidget::leftClickSignal, this, &EditorModeWidget::onRvizLeftClick);
  connect(rvizWidget_, &RvizEmbedWidget::ctrlClickSignal, this,
          [this](const QPointF& worldPos, const QPoint&) {
            if (!boxSelectionHandler_) return;
            // 空白处单击：保留当前选区
            const int stationId = findNearestStation(worldPos, 0.5);
            if (stationId < 0) return;

            const bool nowSelected = boxSelectionHandler_->toggleStation(stationId);
            // 与框选保持一致的虚拟路径预览规则
            refreshVirtualPathsForSelection(boxSelectionHandler_->getSelectedStationIds());
            if (nowSelected) {
              selectedStationId_ = stationId;
              updatePropertyPanelForStation(stationId);
              if (stationMoveHandler_) stationMoveHandler_->showInfoLabel();
            } else if (selectedStationId_ == stationId) {
              selectedStationId_ = -1;
            }
            if (!boxSelectionHandler_->hasSelection() && stationMoveHandler_) {
              stationMoveHandler_->hideInfoLabel();
            }
          });
  connect(rvizWidget_, &RvizEmbedWidget::keyPressedSignal, this,
          [this](int key, Qt::KeyboardModifiers) {
            if (!actions_ || !actions_->isActive()) return;
            if (key == Qt::Key_Shift && virtualPathHandler_ && virtualPathHandler_->hasPaths())
              virtualPathHandler_->cycleDirection();
            else if (key == Qt::Key_Tab && virtualPathHandler_ && virtualPathHandler_->hasPaths())
              virtualPathHandler_->convertToReal();
          });

  // 连接鼠标移动信号用于测距模式和曲线控制点拖拽
  connect(rvizWidget_, &RvizEmbedWidget::worldMouseMovedSignal, this, [this](const QPointF& worldPos) {
    if (rvizWidget_) {
      // 测距模式
      if (rulerHandler_ && rulerHandler_->isActive()) {
        rulerHandler_->onMouseMove(worldPos);
      }

      // 【修复】曲线控制点拖拽 - 必须同时检查 isDragging 和 curve_control_drag_active_
      if (curveControlHandler_ && curveControlHandler_->isActive() &&
          curveControlHandler_->isDragging() && rvizWidget_->isCurveControlDragActive()) {
        curveControlHandler_->updateDrag(worldPos);
      }
    }
  });

  // 连接鼠标释放信号用于结束曲线控制点拖拽
  // 【修复】使用 curve_control_drag_active_ 标志来验证是否是真正的拖拽释放
  connect(rvizWidget_, &RvizEmbedWidget::mouseReleasedSignal, this, [this](QMouseEvent* event) {
    if (rvizWidget_ && rvizWidget_->isCurveControlDragActive() && curveControlHandler_ && curveControlHandler_->isDragging()) {
      LOG_INFO("EditorModeWidget: Ending curve control drag on left button release (verified by drag active flag)");
      curveControlHandler_->endDrag();
      rvizWidget_->setCurveControlDragActive(false);
    }
  });

  // 连接曲线控制点点击信号
  connect(rvizWidget_, &RvizEmbedWidget::curveControlPointClicked, this, [this](const QPointF& worldPos, bool hasCtrl) {
    if (!hasCtrl || !curveControlHandler_ || !curveControlHandler_->isActive()) {
      if (rvizWidget_) {
        rvizWidget_->setCurveControlDragActive(false);
      }
      return;
    }

    // 尝试开始拖拽控制点，只有命中控制点时才进入 drag-active
    bool started = curveControlHandler_->startDrag(worldPos);
    if (rvizWidget_) {
      rvizWidget_->setCurveControlDragActive(started);
    }
    if (started) {
      LOG_INFO("EditorModeWidget: Started dragging control point");
    }
  });

  // 连接曲线控制模式下的鼠标移动信号（用于拖拽更新）
  connect(rvizWidget_, &RvizEmbedWidget::curveControlMouseMoved, this, [this](const QPoint& screenPos) {
    if (curveControlHandler_ && curveControlHandler_->isActive() && curveControlHandler_->isDragging()) {
      QPointF worldPos = rvizWidget_->screenToWorld(screenPos);
      curveControlHandler_->updateDrag(worldPos);
    }
  });

  LOG_INFO("EditorModeWidget: Installed RViz event handlers for box selection and context menu");
}

void EditorModeWidget::clearBoxSelection() {
  if (boxSelectionHandler_) {
    boxSelectionHandler_->clearSelection();
  }
  // 清除框选时也隐藏移动信息标签
  if (stationMoveHandler_) {
    stationMoveHandler_->hideInfoLabel();
  }
  // 清除框选时隐藏整体旋转面板
  if (groupRotatePanel_) {
    groupRotatePanel_->hide();
  }
  LOG_DEBUG("EditorModeWidget: Cleared box selection");
}

// ==================== 辅助方法实现 ====================

void EditorModeWidget::clearVirtualPaths() {
  if (virtualPathHandler_) {
    virtualPathHandler_->clear();
  }
  hasRealPaths_ = false;
  LOG_DEBUG("EditorModeWidget: Cleared virtual paths");
}

void EditorModeWidget::refreshVirtualPathsForSelection(const std::vector<int>& stationIds) {
  // 框选与逐点点选共用同一套预览规则：可拟合曲线则生成，否则清除
  if (stationIds.size() > 1 && boxSelectionHandler_ &&
      boxSelectionHandler_->canFitAsCurve(stationIds)) {
    hasRealPaths_ = false;
    if (virtualPathHandler_) {
      virtualPathHandler_->generatePaths(stationIds);
    }
  } else if (virtualPathHandler_) {
    virtualPathHandler_->clear();
  }
}

int EditorModeWidget::findNearestStation(const QPointF& worldPos, double maxDistance) const {
  if (!mapManager_) return -1;

  const MapData* data = mapManager_->getData();
  if (!data) return -1;

  int nearestId = -1;
  double nearestDist = maxDistance;

  for (const auto& station : data->stations) {
    if (station.floor != currentFloor_) continue;
    double dx = station.pose.position.x - worldPos.x();
    double dy = station.pose.position.y - worldPos.y();
    double dist = std::sqrt(dx * dx + dy * dy);

    if (dist < nearestDist) {
      nearestDist = dist;
      nearestId = station.id;
    }
  }

  return nearestId;
}

Station* EditorModeWidget::getStationById(int stationId) const {
  if (!mapManager_) return nullptr;
  return mapManager_->getStation(stationId);
}

// ==================== 鼠标事件处理实现 ====================

void EditorModeWidget::onRvizRightClick(const QPointF& worldPos, const QPoint& screenPos) {
  LOG_INFO("EditorModeWidget::onRvizRightClick at world(%.2f, %.2f)", worldPos.x(), worldPos.y());

  if (!contextMenuHandler_) return;

  // 检查框选容器是否有站点
  if (boxSelectionHandler_ && boxSelectionHandler_->hasSelection()) {
    // 框选容器有站点：显示多点上下文菜单
    std::vector<int> stationIds = boxSelectionHandler_->getSelectedStationIds();
    contextMenuHandler_->showMultiStationMenu(stationIds, screenPos);
  } else {
    // 框选容器为空：查找附近是否有站点
    int nearestId = findNearestStation(worldPos, 0.5);
    if (nearestId >= 0) {
      contextMenuHandler_->showSingleStationMenu(nearestId, screenPos);
    } else {
      LOG_DEBUG("EditorModeWidget: No station found near click position");
    }
  }
}

void EditorModeWidget::onRvizLeftClick(const QPointF& worldPos) {
  LOG_DEBUG("EditorModeWidget::onRvizLeftClick - hasRealPaths_=%d", hasRealPaths_ ? 1 : 0);

  // 测距模式：处理测距点击
  if (rulerHandler_ && rulerHandler_->isActive()) {
    rulerHandler_->onLeftClick(worldPos);
    return;
  }

  if (manualAddStationMode_) {
    auto command = std::make_unique<AddStationCommand>(
        mapManager_, currentFloor_, worldPos.x(), worldPos.y());
    AddStationCommand* executedCommand = command.get();
    operationManager_->execute(std::move(command));
    onStationsAdded({executedCommand->getNewStationId()});
    manualAddStationMode_ = false;
    if (toolStationBtn_) toolStationBtn_->setChecked(false);
    return;
  }

  // 始终清除虚拟路径显示
  if (virtualPathHandler_) {
    virtualPathHandler_->clear();
  }

  // 使用 BoxSelectionHandler 清除框选
  if (boxSelectionHandler_) {
    boxSelectionHandler_->clearSelection();
  }
  selectedStationId_ = -1;
}

void EditorModeWidget::onBoxSelectionCompleted(const std::vector<int>& stationIds) {
  LOG_DEBUG("EditorModeWidget::onBoxSelectionCompleted - %zu stations", stationIds.size());

  // 如果选中了大于2个点，检查是否可以拟合为曲线并生成虚拟路径
  refreshVirtualPathsForSelection(stationIds);

  // 更新属性面板显示第一个选中的站点
  if (!stationIds.empty()) {
    selectedStationId_ = stationIds.front();
    updatePropertyPanelForStation(selectedStationId_);

    // 框选完成后，如果有选中的站点，显示移动信息
    if (stationMoveHandler_) {
      stationMoveHandler_->showInfoLabel();
    }
  }

  // 刷新整体旋转面板：算中心、更新按钮可用性
  refreshGroupRotateUi();
}

// ==================== 框选整体旋转 ====================

void EditorModeWidget::refreshGroupRotateUi() {
  // 析构期护栏：子对象可能已被销毁，成员指针可能悬垂
  if (tearingDown_ || !canvasRoot_ || !groupRotatePanel_) return;

  // 从框选处理器取当前选区
  std::vector<int> stationIds;
  if (boxSelectionHandler_) {
    stationIds = boxSelectionHandler_->getSelectedStationIds();
  }
  groupRotateSelectedIds_ = stationIds;

  if (stationIds.empty()) {
    groupRotatePanel_->hide();
    return;
  }

  // 计算选区包围盒中心（XY 分量），同时检查是否跨楼层
  const MapData* data = mapManager_ ? mapManager_->getData() : nullptr;
  if (!data) {
    groupRotatePanel_->hide();
    return;
  }

  double minX = std::numeric_limits<double>::max();
  double minY = std::numeric_limits<double>::max();
  double maxX = std::numeric_limits<double>::lowest();
  double maxY = std::numeric_limits<double>::lowest();
  int floor = -1;
  bool sameFloor = true;
  bool found = false;
  for (int sid : stationIds) {
    const Station* station = data->getStation(sid);
    if (!station) continue;
    found = true;
    if (floor < 0) floor = station->floor;
    else if (station->floor != floor) sameFloor = false;
    minX = std::min(minX, station->pose.position.x);
    minY = std::min(minY, station->pose.position.y);
    maxX = std::max(maxX, station->pose.position.x);
    maxY = std::max(maxY, station->pose.position.y);
  }

  if (!found) {
    groupRotatePanel_->hide();
    return;
  }

  groupRotateCenter_ = QPointF((minX + maxX) / 2.0, (minY + maxY) / 2.0);

  // 中心坐标文字显示；跨楼层/单站点给出提示
  if (groupRotateCenterLabel_) {
    QString text = QStringLiteral("中心 (%1, %2)")
                       .arg(groupRotateCenter_.x(), 0, 'f', 2)
                       .arg(groupRotateCenter_.y(), 0, 'f', 2);
    if (!sameFloor) text += QStringLiteral("（跨楼层不可旋转）");
    else if (stationIds.size() == 1) text += QStringLiteral("（单站点：等效原地转头）");
    groupRotateCenterLabel_->setText(text);
  }

  // 按钮可用性：跨楼层禁止整体旋转；旋转中锁定"整体旋转"入口
  if (groupRotateBtn_) groupRotateBtn_->setEnabled(sameFloor && !groupRotateActive_);
  if (groupRotateApplyBtn_) groupRotateApplyBtn_->setEnabled(groupRotateActive_);
  if (groupRotateCancelBtn_) groupRotateCancelBtn_->setEnabled(groupRotateActive_);

  // 正上方居中浮层：水平居中、贴顶
  groupRotatePanel_->adjustSize();
  const int margin = 16;
  const int x = std::max(0, (canvasRoot_->width() - groupRotatePanel_->width()) / 2);
  groupRotatePanel_->move(x, margin);
  groupRotatePanel_->show();
  groupRotatePanel_->raise();
}

void EditorModeWidget::restoreGroupRotateBase() {
  // 析构期护栏：mapManager_ 成员可能已先于子控件析构
  if (tearingDown_ || !mapManager_) return;
  MapData* data = mapManager_->getData();
  if (!data) return;

  // 还原是"取消/重置/提交前回滚"路径，不应把地图标记为脏（H1 修复）
  ScopedDirtySuppression dirtyGuard(suppressDirtyTracking_);

  // 按基线快照完整还原（位置 + 朝向），并逐站点局部刷新
  for (const auto& kv : groupRotateBasePoses_) {
    Station* station = data->getStation(kv.first);
    if (!station) continue;
    station->pose.position.x = kv.second.x;
    station->pose.position.y = kv.second.y;
    station->pose.position.z = kv.second.z;
    station->pose.orientation.x = kv.second.qx;
    station->pose.orientation.y = kv.second.qy;
    station->pose.orientation.z = kv.second.qz;
    station->pose.orientation.w = kv.second.qw;
    mapManager_->notifyStationPropertyChanged(kv.first);
  }
}

void EditorModeWidget::beginGroupRotate() {
  // 析构期护栏
  if (tearingDown_ || !mapManager_ || !groupRotatePanel_) return;

  const std::vector<int>& stationIds = groupRotateSelectedIds_;
  if (stationIds.empty()) return;

  MapData* data = mapManager_->getData();
  if (!data) return;

  // 记录基线快照（位置 + 朝向），后续预览都基于它重算
  groupRotateBasePoses_.clear();
  for (int sid : stationIds) {
    const Station* station = data->getStation(sid);
    if (!station) continue;
    groupRotateBasePoses_[sid] = {
        station->pose.position.x,
        station->pose.position.y,
        station->pose.position.z,
        station->pose.orientation.x,
        station->pose.orientation.y,
        station->pose.orientation.z,
        station->pose.orientation.w
    };
  }
  groupRotateActive_ = true;
  // 记录进入预览前的脏状态与版本号：取消/重置后据此还原（H1 修复）
  groupRotateWasDirty_ = dirty_;
  groupRotateDirtyEpoch_ = dirtyEpoch_;
  // 角度增量应用：进入预览时已应用角度归零（角度框表示自此刻起的绝对角度）
  groupRotateLastAngleDeg_ = 0.0;

  // 发布"原位置"幽灵标记（蓝色球体 + 朝向箭头 + 路线），便于对比旋转前后
  if (markerPublisher_) {
    std::vector<GroupRotateOriginMarker> originMarkers;
    originMarkers.reserve(groupRotateBasePoses_.size());
    for (const auto& kv : groupRotateBasePoses_) {
      originMarkers.push_back({
          kv.first,
          kv.second.x, kv.second.y, kv.second.z,
          kv.second.qx, kv.second.qy, kv.second.qz, kv.second.qw
      });
    }

    // 收集"原位置"路线：至少一端在选区内的路径，用基线坐标连线。
    // 选区内站点用基线位置，区外站点用当前位置（区外站点未移动，二者一致）。
    std::vector<GroupRotateOriginPath> originPaths;
    const std::set<int> selectedSet(stationIds.begin(), stationIds.end());
    for (const Station& station : data->stations) {
      if (station.floor != currentFloor_) continue;
      const bool fromSelected = selectedSet.count(station.id) > 0;
      for (const OutgoingPath& path : station.outgoingPaths) {
        const bool toSelected = selectedSet.count(path.toStationId) > 0;
        if (!fromSelected && !toSelected) continue;

        double fx = station.pose.position.x;
        double fy = station.pose.position.y;
        double fz = station.pose.position.z;
        if (fromSelected) {
          auto it = groupRotateBasePoses_.find(station.id);
          if (it != groupRotateBasePoses_.end()) {
            fx = it->second.x; fy = it->second.y; fz = it->second.z;
          }
        }

        const Station* toStation = data->getStation(path.toStationId);
        if (!toStation) continue;
        double tx = toStation->pose.position.x;
        double ty = toStation->pose.position.y;
        double tz = toStation->pose.position.z;
        if (toSelected) {
          auto it = groupRotateBasePoses_.find(path.toStationId);
          if (it != groupRotateBasePoses_.end()) {
            tx = it->second.x; ty = it->second.y; tz = it->second.z;
          }
        }

        originPaths.push_back({fx, fy, fz, tx, ty, tz});
      }
    }

    markerPublisher_->publishGroupRotateOrigin(originMarkers, originPaths);
  }

  // 复位角度输入（默认 0 = 无旋转）
  if (groupRotateAngleSpin_) {
    groupRotateAngleSpin_->blockSignals(true);
    groupRotateAngleSpin_->setValue(0.0);
    groupRotateAngleSpin_->blockSignals(false);
  }

  applyGroupRotatePreview();
  refreshGroupRotateUi();
}

void EditorModeWidget::applyGroupRotatePreview() {
  // 析构期护栏
  if (tearingDown_ || !groupRotateActive_ || !mapManager_) return;
  const std::vector<int>& stationIds = groupRotateSelectedIds_;
  if (stationIds.empty()) return;

  // 角度框表示自点击"整体旋转"起的绝对角度；内部按差值增量应用，
  // 这样预览期间叠加的移动/单点旋转/升降快捷键效果不会被"回到基线"抹掉。
  const double newDeg = groupRotateAngleSpin_ ? groupRotateAngleSpin_->value() : 0.0;
  const double deltaDeg = newDeg - groupRotateLastAngleDeg_;
  if (std::abs(deltaDeg) < 1e-9) return;
  groupRotateLastAngleDeg_ = newDeg;
  const double radians = deltaDeg * M_PI / 180.0;

  MapData* data = mapManager_->getData();
  if (!data) return;

  // 预览写入真实数据，但不代表已提交：屏蔽标脏，避免取消后误报未保存（H1 修复）
  ScopedDirtySuppression dirtyGuard(suppressDirtyTracking_);

  for (int sid : stationIds) {
    Station* station = data->getStation(sid);
    if (!station) continue;

    // 共用数学：XY 平面绕中心旋转 + yaw 叠加（两协议页共用，见 station_transform.h）
    rotatePointAroundXY(station->pose.position.x, station->pose.position.y,
                        groupRotateCenter_.x(), groupRotateCenter_.y(), radians);
    addYawToQuaternion(station->pose.orientation.x, station->pose.orientation.y,
                       station->pose.orientation.z, station->pose.orientation.w,
                       radians);

    mapManager_->notifyStationPropertyChanged(sid);
  }
}

void EditorModeWidget::commitGroupRotate() {
  // 析构期护栏
  if (tearingDown_ || !groupRotateActive_) return;

  const std::vector<int> stationIds = groupRotateSelectedIds_;
  const double totalDeg = groupRotateLastAngleDeg_;
  const double totalRadians = totalDeg * M_PI / 180.0;

  groupRotateActive_ = false;
  if (groupRotatePreviewTimer_) groupRotatePreviewTimer_->stop();
  // 提交后把键盘焦点还给画布，便于继续用快捷键衔接操作
  if (rvizWidget_) rvizWidget_->focusRenderPanel();

  // 采集当前（含整体旋转 + 预览期间吸收的快捷键）位姿为 after，
  // 基线快照为 before，用 ApplyStationsPoseCommand 一次性提交为一条撤销。
  MapData* data = mapManager_->getData();
  std::map<int, ApplyStationsPoseCommand::PoseSnapshot> after;
  std::map<int, ApplyStationsPoseCommand::PoseSnapshot> before;
  if (data) {
    for (int sid : stationIds) {
      const Station* station = data->getStation(sid);
      if (!station) continue;
      after[sid] = {
          station->pose.position.x, station->pose.position.y, station->pose.position.z,
          station->pose.orientation.x, station->pose.orientation.y,
          station->pose.orientation.z, station->pose.orientation.w
      };
    }
    for (const auto& kv : groupRotateBasePoses_) {
      before[kv.first] = {
          kv.second.x, kv.second.y, kv.second.z,
          kv.second.qx, kv.second.qy, kv.second.qz, kv.second.qw
      };
    }
  }
  groupRotateBasePoses_.clear();
  groupRotateLastAngleDeg_ = 0.0;
  // 清除"原位置"幽灵标记
  if (markerPublisher_) markerPublisher_->clearGroupRotateOrigin();

  if (stationIds.empty() || (std::abs(totalDeg) < 1e-9 && before == after)) {
    // 没有任何实际变化：把脏标志还原成进入预览前的状态（H1 修复）
    dirty_ = groupRotateWasDirty_ || (dirtyEpoch_ != groupRotateDirtyEpoch_);
    refreshGroupRotateUi();
    return;
  }

  if (operationManager_ && !after.empty()) {
    // 整体旋转角度为 0 但仍可能吸收了快捷键：deltaYaw 只用于日志幅度
    const double logYaw = totalRadians;
    const QString desc = QStringLiteral("整体旋转站点  ↺ %1°").arg(totalDeg, 0, 'f', 1);
    operationManager_->execute(
        std::make_unique<ApplyStationsPoseCommand>(mapManager_, before, after,
                                                   logYaw, desc));
  }

  refreshGroupRotateUi();
}

void EditorModeWidget::cancelGroupRotate() {
  // 析构期护栏
  if (tearingDown_ || !groupRotateActive_) return;
  groupRotateActive_ = false;
  if (groupRotatePreviewTimer_) groupRotatePreviewTimer_->stop();

  // 还原到旋转前的基线快照
  restoreGroupRotateBase();
  groupRotateBasePoses_.clear();
  groupRotateLastAngleDeg_ = 0.0;
  // 取消后把键盘焦点还给画布，便于继续用快捷键衔接操作
  if (rvizWidget_) rvizWidget_->focusRenderPanel();
  // 清除"原位置"幽灵标记
  if (markerPublisher_) markerPublisher_->clearGroupRotateOrigin();
  // 数据已回到基线：把脏标志还原成进入预览前的值（H1 修复）
  // 若预览期间有其它操作真正改过地图（版本号变化），则必须保持脏
  dirty_ = groupRotateWasDirty_ || (dirtyEpoch_ != groupRotateDirtyEpoch_);
  refreshGroupRotateUi();
}

// ==================== 区域管理辅助方法 ====================

std::vector<RegionInfo> EditorModeWidget::getAllRegions() const {
  std::vector<RegionInfo> allRegions;
  if (!mapManager_) return allRegions;

  const MapData* data = mapManager_->getData();
  if (!data) return allRegions;

  std::set<int> seenIds;
  for (const auto& station : data->stations) {
    for (const auto& region : station.regions) {
      if (seenIds.find(region.regionId) == seenIds.end()) {
        seenIds.insert(region.regionId);
        allRegions.push_back(region);
      }
    }
  }
  return allRegions;
}

std::vector<RegionInfo> EditorModeWidget::getRegionsForStation(int stationId) const {
  Station* station = getStationById(stationId);
  if (!station) return std::vector<RegionInfo>();
  return station->regions;
}

bool EditorModeWidget::isStationInRegion(int stationId, int regionId) const {
  Station* station = getStationById(stationId);
  if (!station) return false;
  for (const auto& region : station->regions) {
    if (region.regionId == regionId) return true;
  }
  return false;
}

void EditorModeWidget::addStationToRegion(int stationId, int regionId) {
  Station* station = getStationById(stationId);
  if (!station) return;

  if (isStationInRegion(stationId, regionId)) return;

  std::string regionName = "Region" + std::to_string(regionId);
  std::vector<RegionInfo> allRegions = getAllRegions();
  for (const auto& r : allRegions) {
    if (r.regionId == regionId) {
      regionName = r.name;
      break;
    }
  }

  station->regions.emplace_back(regionId, regionName, ERegionType::NODE);
  mapManager_->notifyStationPropertyChanged(stationId);
  LOG_INFO("Added station %d to region %d", stationId, regionId);
}

void EditorModeWidget::removeStationFromRegion(int stationId, int regionId) {
  Station* station = getStationById(stationId);
  if (!station) return;

  auto it = std::remove_if(station->regions.begin(), station->regions.end(),
                           [regionId](const RegionInfo& r) { return r.regionId == regionId; });

  if (it != station->regions.end()) {
    station->regions.erase(it, station->regions.end());
    mapManager_->notifyStationPropertyChanged(stationId);
    LOG_INFO("Removed station %d from region %d", stationId, regionId);
  }
}

// ==================== IContextMenuCallback 接口实现 ====================

void EditorModeWidget::onContextMenuDataChanged() {
    mapManager_->notifyDataChanged();
}

void EditorModeWidget::onContextMenuStationDeleted(int stationId) {
    Q_UNUSED(stationId);
    if (boxSelectionHandler_) {
        boxSelectionHandler_->clearSelection();
    }
}

void EditorModeWidget::onContextMenuStationsDeleted(const std::vector<int>& stationIds) {
    // 调用 deleteSelectedStations 来执行批量删除（支持撤销和统一日志）
    deleteSelectedStations(stationIds);
}

void EditorModeWidget::onContextMenuBoxSelectionCleared() {
    if (boxSelectionHandler_) {
        boxSelectionHandler_->clearSelection();
    }
}

void EditorModeWidget::onContextMenuShowPoseEditDialog(int stationId) {
    if (stationDialogs_) {
        stationDialogs_->showPoseEditDialog(this, stationId);
    }
}

void EditorModeWidget::onContextMenuShowFloorEditDialog(int stationId) {
    if (stationDialogs_) {
        stationDialogs_->showFloorEditDialog(this, stationId);
    }
}

void EditorModeWidget::onContextMenuShowMultiFloorEditDialog(const std::vector<int>& stationIds) {
    showMultiFloorEditDialog(stationIds);
}

void EditorModeWidget::onContextMenuShowSelectivePathTypeDialog(const std::vector<std::pair<int, int>>& paths) {
    showSelectivePathTypeDialog(paths);
}

void EditorModeWidget::onContextMenuShowChargeConfigDialog(int stationId) {
    if (stationDialogs_) {
        stationDialogs_->showChargeConfigDialog(this, stationId);
    }
}

void EditorModeWidget::onContextMenuShowDetectConfigDialog(int stationId) {
    if (stationDialogs_) {
        stationDialogs_->showDetectConfigDialog(this, stationId);
    }
}

void EditorModeWidget::onContextMenuShowConnectConfigDialog(int stationId) {
    if (stationDialogs_) {
        stationDialogs_->showConnectConfigDialog(this, stationId);
    }
}

void EditorModeWidget::onContextMenuShowStopConfigDialog(int stationId) {
    if (stationDialogs_) {
        stationDialogs_->showStopConfigDialog(this, stationId);
    }
}

void EditorModeWidget::onContextMenuShowWaitConfigDialog(int stationId) {
    if (stationDialogs_) {
        stationDialogs_->showWaitConfigDialog(this, stationId);
    }
}

void EditorModeWidget::onContextMenuShowCarportConfigDialog(int stationId) {
    if (stationDialogs_) {
        stationDialogs_->showCarportConfigDialog(this, stationId);
    }
}

void EditorModeWidget::onContextMenuShowMultiCarportConfigDialog(const std::vector<int>& stationIds, bool modify) {
    if (stationDialogs_) {
        stationDialogs_->showMultiCarportConfigDialog(this, stationIds, modify);
    }
}

void EditorModeWidget::onContextMenuRemoveMultiCarportAttribute(const std::vector<int>& stationIds) {
    if (stationDialogs_) {
        stationDialogs_->removeMultiCarportAttribute(this, stationIds);
    }
}

void EditorModeWidget::onContextMenuShowNewRegionAndAddDialog(int stationId) {
    if (stationDialogs_) {
        stationDialogs_->showNewRegionAndAddDialog(this, stationId);
    }
}

void EditorModeWidget::onContextMenuShowMultiNewRegionAndAddDialog(const std::vector<int>& stationIds) {
    showMultiNewRegionAndAddMenu(stationIds, nullptr);
}

void EditorModeWidget::onContextMenuShowSelectiveStationDeleteDialog(const std::vector<int>& stationIds) {
    showSelectiveStationDeleteDialog(stationIds);
}

void EditorModeWidget::onContextMenuShowSelectivePathDeleteDialog(const std::vector<std::pair<int, int>>& paths) {
    showSelectivePathDeleteDialog(paths);
}

void EditorModeWidget::onContextMenuReeditCurvePath(const std::vector<int>& stationIds) {
    onReeditCurvePathRequested(stationIds);
}

void EditorModeWidget::onContextMenuLogOperation(const QString& description, int stationId, int relatedId) {
    Q_UNUSED(relatedId);
    if (logWidget_) {
        logWidget_->log(ELogOperation::STATION_MODIFY, description,
            QString(), stationId);
    }
}

// ==================== 辅助对话框实现 ====================

void EditorModeWidget::showMultiFloorEditDialog(const std::vector<int>& stationIds) {
  QDialog dialog(this);
  dialog.setWindowTitle(QStringLiteral("集体修改楼层 - %1 个站点").arg(stationIds.size()));
  dialog.setMinimumSize(300, 120);

  QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

  QLabel* floorLabel = new QLabel(QStringLiteral("新楼层:"), &dialog);
  QSpinBox* floorSpin = new QSpinBox(&dialog);
  floorSpin->setRange(-10, 100);
  floorSpin->setValue(1);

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

  connect(okBtn, &QPushButton::clicked, &dialog, [&]() {
    int newFloor = floorSpin->value();

    // 记录修改前的楼层信息
    std::map<int, int> oldFloors;
    for (int stationId : stationIds) {
      Station* station = getStationById(stationId);
      if (station) {
        oldFloors[stationId] = station->floor;
      }
    }

    // 通过 OperationManager 执行楼层修改命令
    if (operationManager_) {
      auto cmd = std::make_unique<ChangeFloorCommand>(mapManager_, stationIds, newFloor, oldFloors);
      operationManager_->execute(std::move(cmd));
    }

    LOG_INFO("Changed floor to %d for %zu stations", newFloor, stationIds.size());
    dialog.accept();
  });

  connect(cancelBtn, &QPushButton::clicked, &dialog, [&]() {
    dialog.reject();
  });

  DialogPresenter::exec(&dialog, this);
}

// ==================== 属性面板更新 ====================

void EditorModeWidget::updatePropertyPanelForStation(int stationId) {
  forklift_nav::Station* station = getStationById(stationId);
  if (!station) return;

  // 更新X坐标
  if (propXEdit_) {
    propXEdit_->setText(QString::number(station->pose.position.x, 'f', 3));
  }

  // 更新Y坐标
  if (propYEdit_) {
    propYEdit_->setText(QString::number(station->pose.position.y, 'f', 3));
  }

  // 更新角度
  double yaw = atan2(2.0 * (station->pose.orientation.w * station->pose.orientation.z),
                     (1 - 2 * (station->pose.orientation.y * station->pose.orientation.y + station->pose.orientation.z * station->pose.orientation.z)));
  double angleDeg = yaw * 180.0 / M_PI;
  if (propAngleEdit_) {
    propAngleEdit_->setText(QString::number(angleDeg, 'f', 1) + QStringLiteral("°"));
  }

  // TODO: 更新其他属性面板项
}

// ==================== 多站点区域操作 ====================

void EditorModeWidget::showMultiNewRegionAndAddMenu(const std::vector<int>& stationIds, QMenu* parentMenu) {
  Q_UNUSED(parentMenu);

  QDialog dialog(this);
  dialog.setWindowTitle(QStringLiteral("新建关联区域 - %1 个站点").arg(stationIds.size()));
  dialog.setMinimumSize(350, 150);

  QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

  // 区域名称
  QHBoxLayout* nameRow = new QHBoxLayout();
  QLabel* nameLabel = new QLabel(QStringLiteral("区域名称:"), &dialog);
  QLineEdit* nameEdit = new QLineEdit(&dialog);
  nameRow->addWidget(nameLabel);
  nameRow->addWidget(nameEdit);
  mainLayout->addLayout(nameRow);

  // 区域类型
  QHBoxLayout* typeRow = new QHBoxLayout();
  QLabel* typeLabel = new QLabel(QStringLiteral("区域类型:"), &dialog);
  QComboBox* typeCombo = new QComboBox(&dialog);
  typeCombo->addItem(QStringLiteral("关联点"), QVariant::fromValue(static_cast<int>(ERegionType::NODE)));
  typeCombo->addItem(QStringLiteral("关联区域"), QVariant::fromValue(static_cast<int>(ERegionType::ZONE)));
  typeCombo->addItem(QStringLiteral("公共区域"), QVariant::fromValue(static_cast<int>(ERegionType::COMMON)));
  typeRow->addWidget(typeLabel);
  typeRow->addWidget(typeCombo);
  mainLayout->addLayout(typeRow);

  // 按钮
  QHBoxLayout* btnLayout = new QHBoxLayout();
  QPushButton* okBtn = new QPushButton(QStringLiteral("确定"), &dialog);
  QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);
  btnLayout->addStretch();
  btnLayout->addWidget(okBtn);
  btnLayout->addWidget(cancelBtn);
  mainLayout->addLayout(btnLayout);

  connect(okBtn, &QPushButton::clicked, &dialog, [&]() {
    QString name = nameEdit->text().trimmed();
    if (name.isEmpty()) {
      QMessageBox::warning(&dialog, QStringLiteral("输入错误"), QStringLiteral("请输入区域名称"));
      return;
    }

    // 找到最大的regionId，然后+1
    int newRegionId = 0;
    std::vector<forklift_nav::RegionInfo> allRegions = getAllRegions();
    for (const auto& r : allRegions) {
      if (r.regionId > newRegionId) {
        newRegionId = r.regionId;
      }
    }
    newRegionId++;

    forklift_nav::ERegionType type = static_cast<forklift_nav::ERegionType>(typeCombo->currentData().toInt());

    // 【修改】使用 Command 模式支持撤销/恢复
    // 先获取所有站点当前关联的区域（用于日志记录）
    std::map<int, std::vector<forklift_nav::RegionInfo>> originalRegions;
    for (int stationId : stationIds) {
      forklift_nav::Station* station = getStationById(stationId);
      if (station) {
        originalRegions[stationId] = station->regions;
      }
    }

    // 通过 OperationManager 执行操作
    if (operationManager_) {
      auto cmd = std::make_unique<forklift_nav::CreateRegionAndAddStationsCommand>(
          mapManager_,
          stationIds,
          newRegionId,
          name.toStdString(),
          type);
      operationManager_->execute(std::move(cmd));
    } else {
      // 备用方案：如果没有 OperationManager，直接修改
      for (int stationId : stationIds) {
        forklift_nav::Station* station = getStationById(stationId);
        if (station) {
          station->regions.emplace_back(newRegionId, name.toStdString(), type);
        }
      }
      mapManager_->notifyStationPropertyChanged(stationIds.front());
    }

    LOG_INFO("Created new region %d '%s' and added %zu stations", newRegionId, name.toStdString().c_str(), stationIds.size());
    dialog.accept();
  });

  connect(cancelBtn, &QPushButton::clicked, &dialog, [&]() {
    dialog.reject();
  });

  DialogPresenter::exec(&dialog, this);
}

void EditorModeWidget::showMultiRemoveFromRegionMenu(const std::vector<int>& stationIds, QMenu* parentMenu) {
  if (!parentMenu) return;

  // 获取所有涉及到的区域
  std::set<int> regionIds;
  for (int stationId : stationIds) {
    std::vector<forklift_nav::RegionInfo> regions = getRegionsForStation(stationId);
    for (const auto& r : regions) {
      regionIds.insert(r.regionId);
    }
  }

  // 获取区域名称
  std::map<int, std::string> regionNames;
  std::vector<forklift_nav::RegionInfo> allRegions = getAllRegions();
  for (const auto& r : allRegions) {
    regionNames[r.regionId] = r.name;
  }

  for (int regionId : regionIds) {
    std::string name = regionNames.count(regionId) ? regionNames[regionId] : ("Region" + std::to_string(regionId));
    QString regionLabel = QStringLiteral("%1 (ID:%2)").arg(QString::fromStdString(name)).arg(regionId);

    QAction* removeAction = parentMenu->addAction(regionLabel);
    connect(removeAction, &QAction::triggered, this, [this, stationIds, regionId, name]() {
      for (int stationId : stationIds) {
        removeStationFromRegion(stationId, regionId);
      }
      LOG_INFO("Removed %zu stations from region %d '%s'", stationIds.size(), regionId, name.c_str());
    });

    QMenu* previewMenu = parentMenu->addMenu(QStringLiteral("  └ 查看 %1 内站点").arg(regionLabel));
    previewMenu->setStyleSheet(parentMenu->styleSheet());

    auto stationList = mapManager_->getData()->getStationsByRegion(regionId);
    if (stationList.empty()) {
      previewMenu->addAction(QStringLiteral("(无)"))->setEnabled(false);
    } else {
      std::sort(stationList.begin(), stationList.end(),
                [](const Station* a, const Station* b) { return a->id < b->id; });
      for (const auto* s : stationList) {
        previewMenu->addAction(QStringLiteral("站点 %1").arg(s->id))->setEnabled(false);
      }
    }
  }

  if (parentMenu->actions().isEmpty()) {
    parentMenu->addAction(QStringLiteral("(无)"))->setEnabled(false);
  }
}

// ==================== 槽函数实现 ====================

void EditorModeWidget::onStationRightClicked(int stationId, const QPoint& globalPos) {
  if (contextMenuHandler_) {
    contextMenuHandler_->showSingleStationMenu(stationId, globalPos);
  }
}

void EditorModeWidget::onMultiStationRightClicked(const std::vector<int>& stationIds, const QPoint& globalPos) {
  if (contextMenuHandler_) {
    contextMenuHandler_->showMultiStationMenu(stationIds, globalPos);
  }
}

void EditorModeWidget::onStationContextMenuAction(QAction* action) {
  Q_UNUSED(action);
}

void EditorModeWidget::onInitPoseClicked() { showNdtInitPoseDialog(this); }

void EditorModeWidget::onVehicleInfoClicked() {
  if (!stationModule_ || !stationModule_->isVehiclePoseValid()) {
    QMessageBox::information(this, QStringLiteral("车体实时信息"),
                             QStringLiteral("尚未收到 /current_pose 数据。"));
    return;
  }
  const VehiclePoseInfo& pose = stationModule_->getVehiclePose();
  QMessageBox::information(
      this, QStringLiteral("车体实时信息"),
      QStringLiteral("位置: (%1, %2, %3)\n航向: %4 deg\n四元数: (%5, %6, %7, %8)")
          .arg(pose.x, 0, 'f', 3).arg(pose.y, 0, 'f', 3).arg(pose.z, 0, 'f', 3)
          .arg(pose.yaw * 180.0 / M_PI, 0, 'f', 1)
          .arg(pose.qx, 0, 'f', 4).arg(pose.qy, 0, 'f', 4)
          .arg(pose.qz, 0, 'f', 4).arg(pose.qw, 0, 'f', 4));
}

void EditorModeWidget::forceRefreshEditorRviz() {
  // 强制刷新 RViz widget 和浮层控件
  if (rvizWidget_) {
    rvizWidget_->repaint();
    rvizWidget_->forceRefresh();
  }

  // 刷新所有浮层控件
  if (topLeftFrame_) topLeftFrame_->repaint();
  if (toolStationFrame_) toolStationFrame_->repaint();
  if (toolRouteFrame_) toolRouteFrame_->repaint();
  if (topCenterFrame_) topCenterFrame_->repaint();
  if (floatFloorFrame_) floatFloorFrame_->repaint();
  if (vehicleInfoBtn_) vehicleInfoBtn_->repaint();
  if (layoutManager_ && layoutManager_->floatLogFrame()) {
    layoutManager_->floatLogFrame()->repaint();
  }

  // 【修复】刷新地图标记！从主界面切换到编辑模式时需要重新发布站点和路径标记
  updateRvizMarkers();
}

// ==================== 虚拟路径（推荐路径）实现 ====================

// ==================== 删除功能实现 ====================

void EditorModeWidget::onContextMenuDeleteStations(const std::vector<int>& stationIds) {
    deleteSelectedStations(stationIds);
}

void EditorModeWidget::onContextMenuDeletePaths(const std::vector<std::pair<int, int>>& paths) {
    if (!mapManager_ || paths.empty()) return;

    // 使用 OperationManager 执行删除操作（自动记录一条日志）
    if (operationManager_) {
        operationManager_->execute(
            std::make_unique<DeletePathsCommand>(mapManager_, paths));
    }

    // 清除框选
    if (boxSelectionHandler_) {
        boxSelectionHandler_->clearSelection();
    }
}

void EditorModeWidget::onContextMenuRemoveStationsFromRegion(const std::vector<int>& stationIds, int regionId, const std::string& regionName) {
    if (!mapManager_ || stationIds.empty()) return;

    // 使用 OperationManager 执行批量移除操作（支持撤销）
    // 注意：命令内部已经通过 notifyStationPropertyChanged 进行局部更新
    if (operationManager_) {
        operationManager_->execute(
            std::make_unique<RemoveStationsFromRegionCommand>(mapManager_, stationIds, regionId, regionName));
    }
    // 不需要额外调用 notifyDataChanged()，避免全量刷新
}

void EditorModeWidget::onContextMenuAddStationsToRegion(const std::vector<int>& stationIds, int regionId, const std::string& regionName) {
    if (!mapManager_ || stationIds.empty()) return;

    // 使用 OperationManager 执行批量添加操作（支持撤销）
    // 注意：命令内部已经通过 notifyStationPropertyChanged 进行局部更新
    if (operationManager_) {
        operationManager_->execute(
            std::make_unique<AddStationsToRegionCommand>(mapManager_, stationIds, regionId, regionName));
    }
    // 不需要额外调用 notifyDataChanged()，避免全量刷新
}

void EditorModeWidget::deleteSelectedStations(const std::vector<int>& stationIds) {
  if (!mapManager_ || stationIds.empty()) return;

  MapData* data = mapManager_->getData();
  if (!data) return;

  // 收集所有需要删除的站点，并收集所有相关路径信息用于提示
  std::set<std::pair<int, int>> allPathsToRemove;
  for (int sid : stationIds) {
    Station* s = data->getStation(sid);
    if (!s) continue;

    // 出站路径
    for (const auto& path : s->outgoingPaths) {
      allPathsToRemove.insert(std::make_pair(sid, path.toStationId));
    }
    // 入站路径
    for (const auto& other : data->stations) {
      for (const auto& path : other.outgoingPaths) {
        if (path.toStationId == sid) {
          allPathsToRemove.insert(std::make_pair(other.id, sid));
        }
      }
    }
  }

  // 【修复】当站点数量过多时，使用自定义对话框替代QMessageBox，防止超出屏幕
  if (stationIds.size() > 20) {
    // 创建自定义确认对话框，确保在屏幕内显示
    QDialog confirmDialog(this);
    confirmDialog.setWindowTitle(QStringLiteral("确认删除"));
    confirmDialog.setModal(true);
    confirmDialog.setMinimumSize(400, 300);
    confirmDialog.setMaximumSize(600, 500);

    QVBoxLayout* layout = new QVBoxLayout(&confirmDialog);

    // 标题
    QLabel* titleLabel = new QLabel(QStringLiteral("确认删除以下站点及其相关路径？"), &confirmDialog);
    titleLabel->setStyleSheet("font-weight: bold; font-size: 14px;");
    layout->addWidget(titleLabel);

    // 统计信息
    QString summary = QStringLiteral("共 %1 个站点").arg(stationIds.size());
    if (!allPathsToRemove.empty()) {
      summary += QStringLiteral("，将删除 %1 条相关路径").arg(allPathsToRemove.size());
    }
    QLabel* summaryLabel = new QLabel(summary, &confirmDialog);
    summaryLabel->setStyleSheet("color: #ffcc00;");
    layout->addWidget(summaryLabel);

    // 使用滚动区域显示站点列表，防止超出屏幕
    QScrollArea* scrollArea = new QScrollArea(&confirmDialog);
    scrollArea->setWidgetResizable(true);
    scrollArea->setMinimumHeight(150);
    scrollArea->setMaximumHeight(200);
    scrollArea->setFrameShape(QFrame::NoFrame);

    QWidget* listContainer = new QWidget(scrollArea);
    QVBoxLayout* listLayout = new QVBoxLayout(listContainer);
    listLayout->setContentsMargins(5, 5, 5, 5);

    // 显示前20个站点，其余用省略号表示
    int displayCount = std::min(static_cast<int>(stationIds.size()), 20);
    for (int i = 0; i < displayCount; ++i) {
      int sid = stationIds[i];
      Station* s = data->getStation(sid);
      if (s) {
        QLabel* stationLabel = new QLabel(QString("站点 %1 (楼层 %2)").arg(sid).arg(s->floor), listContainer);
        stationLabel->setStyleSheet("color: white; padding: 2px;");
        listLayout->addWidget(stationLabel);
      }
    }
    if (stationIds.size() > 20) {
      QLabel* moreLabel = new QLabel(QStringLiteral("... 还有 %1 个站点").arg(stationIds.size() - 20), listContainer);
      moreLabel->setStyleSheet("color: #888; font-style: italic;");
      listLayout->addWidget(moreLabel);
    }

    listLayout->addStretch();
    scrollArea->setWidget(listContainer);
    layout->addWidget(scrollArea, 1);

    // 按钮区域
    QHBoxLayout* btnLayout = new QHBoxLayout();
    btnLayout->addStretch();

    QPushButton* yesBtn = new QPushButton(QStringLiteral("确认删除"), &confirmDialog);
    yesBtn->setStyleSheet("QPushButton { background: #cc3333; color: white; padding: 8px 20px; border: none; border-radius: 3px; }"
                          "QPushButton:hover { background: #dd4444; }");
    QPushButton* noBtn = new QPushButton(QStringLiteral("取消"), &confirmDialog);
    noBtn->setStyleSheet("QPushButton { background: #555; color: white; padding: 8px 20px; border: none; border-radius: 3px; }"
                        "QPushButton:hover { background: #666; }");

    btnLayout->addWidget(yesBtn);
    btnLayout->addWidget(noBtn);
    layout->addLayout(btnLayout);

    // 连接信号
    connect(yesBtn, &QPushButton::clicked, &confirmDialog, [&confirmDialog, this, stationIds]() {
      confirmDialog.accept();
      // 执行删除
      if (operationManager_) {
        operationManager_->execute(
            std::make_unique<DeleteStationsCommand>(mapManager_, stationIds));
      }
      clearBoxSelection();
      clearVirtualPaths();
      selectedStationId_ = -1;
    });
    connect(noBtn, &QPushButton::clicked, &confirmDialog, &QDialog::reject);

    // 确保对话框在屏幕内居中显示
    confirmDialog.adjustSize();
    QScreen* screen = QApplication::primaryScreen();
    if (screen) {
      QRect screenGeom = screen->availableGeometry();
      // 确保对话框不超出屏幕
      int dialogWidth = confirmDialog.width();
      int dialogHeight = confirmDialog.height();
      int maxWidth = std::min(dialogWidth, screenGeom.width() - 40);
      int maxHeight = std::min(dialogHeight, screenGeom.height() - 40);
      confirmDialog.resize(maxWidth, maxHeight);
      confirmDialog.move(screenGeom.center() - confirmDialog.rect().center());
    }

    if (DialogPresenter::exec(&confirmDialog, this) != QDialog::Accepted) {
      return;
    }
  } else {
    // 站点数量较少时，使用原有的QMessageBox
    QString msg = QStringLiteral("确认删除以下站点及其相关路径？\n\n");
    for (int sid : stationIds) {
      Station* s = data->getStation(sid);
      if (s) {
        msg += QString("站点 %1 (楼层 %2)\n").arg(sid).arg(s->floor);
      }
    }
    if (!allPathsToRemove.empty()) {
      msg += QString("\n将删除 %1 条相关路径").arg(allPathsToRemove.size());
    }

    QMessageBox::StandardButton reply = QMessageBox::question(
        this,
        QStringLiteral("确认删除"),
        msg,
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);

    if (reply != QMessageBox::Yes) {
      return;
    }

    // 使用 OperationManager 执行删除操作（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_) {
      operationManager_->execute(
          std::make_unique<DeleteStationsCommand>(mapManager_, stationIds));
    }

    // 清除框选、选择状态和虚拟路径
    clearBoxSelection();
    clearVirtualPaths();
    selectedStationId_ = -1;
  }
}

void EditorModeWidget::deleteSingleStation(int stationId) {
  deleteSelectedStations({stationId});
}

// 选择性删除某些站点对话框
void EditorModeWidget::showSelectiveStationDeleteDialog(const std::vector<int>& allStationIds) {
    // 【修复】当站点数量过多时，使用更紧凑的布局防止超出屏幕
    bool useCompactMode = allStationIds.size() > 50;

    // 创建对话框（不设为模态阻塞，允许自由移动）
    QDialog dialog(this);
    dialog.setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint | Qt::WindowMinimizeButtonHint | Qt::WindowMaximizeButtonHint);
    dialog.setWindowTitle(QStringLiteral("选择性删除站点 - 共 %1 个选中站点").arg(allStationIds.size()));
    if (useCompactMode) {
        dialog.setMinimumSize(400, 300);
    } else {
        dialog.setMinimumSize(450, 400);
    }
    dialog.setModal(false);  // 非模态，允许同时操作地图
    dialog.setStyleSheet("QDialog { background: #383838; color: white; }");
    dialog.move(100, 100);  // 从左上角偏移位置打开，方便用户调整

    QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

    QLabel* infoLabel = new QLabel(QStringLiteral("请选择要删除的站点（按住Ctrl可多选）："), &dialog);
    mainLayout->addWidget(infoLabel);

    // 使用滚动区域防止对话框超出屏幕
    QScrollArea* scrollArea = new QScrollArea(&dialog);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    // 创建列表控件容器
    QWidget* listContainer = new QWidget(scrollArea);
    QVBoxLayout* listLayout = new QVBoxLayout(listContainer);
    listLayout->setContentsMargins(0, 0, 0, 0);

    QListWidget* stationList = new QListWidget(listContainer);
    stationList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    // 【修复】根据站点数量动态调整列表高度
    int maxHeight = useCompactMode ? 180 : 400;
    stationList->setMaximumHeight(maxHeight);
    stationList->setStyleSheet(
      "QListWidget { background: #404040; color: white; border: 1px solid #666; }"
      "QListWidget::item:selected { background: #0057e7; }"
      "QListWidget::item:hover { background: #505050; }"
    );

    // 填充站点信息
    for (int sid : allStationIds) {
      Station* s = getStationById(sid);
      if (s) {
        QString itemText = QStringLiteral("站点 %1 (楼层: %2)")
                             .arg(sid)
                             .arg(s->floor);
        QListWidgetItem* item = new QListWidgetItem(itemText);
        item->setData(Qt::UserRole, sid);
        stationList->addItem(item);
      }
    }
    // 默认全选
    for (int i = 0; i < stationList->count(); i++) {
      stationList->item(i)->setSelected(true);
    }

    listLayout->addWidget(stationList);
    scrollArea->setWidget(listContainer);
    mainLayout->addWidget(scrollArea, 1);

    // 统计标签
    QLabel* countLabel = new QLabel(&dialog);
    countLabel->setText(QStringLiteral("已选择: %1 个站点").arg(stationList->selectedItems().count()));
    mainLayout->addWidget(countLabel);

    // 按钮区域
    QHBoxLayout* btnLayout = new QHBoxLayout();
    btnLayout->addStretch();

    QPushButton* selectAllBtn = new QPushButton(QStringLiteral("全选"), &dialog);
    QPushButton* clearAllBtn = new QPushButton(QStringLiteral("清空"), &dialog);
    QPushButton* okBtn = new QPushButton(QStringLiteral("删除选中"), &dialog);
    okBtn->setProperty("danger", true);
    QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);

    btnLayout->addWidget(selectAllBtn);
    btnLayout->addWidget(clearAllBtn);
    btnLayout->addWidget(okBtn);
    btnLayout->addWidget(cancelBtn);
    mainLayout->addLayout(btnLayout);

    // 连接信号
    connect(selectAllBtn, &QPushButton::clicked, &dialog, [stationList]() {
      for (int i = 0; i < stationList->count(); i++) {
        stationList->item(i)->setSelected(true);
      }
    });

    connect(clearAllBtn, &QPushButton::clicked, &dialog, [stationList]() {
      stationList->clearSelection();
    });

    connect(stationList, &QListWidget::itemSelectionChanged, &dialog, [countLabel, stationList]() {
      countLabel->setText(QStringLiteral("已选择: %1 个站点").arg(stationList->selectedItems().count()));
    });

    connect(okBtn, &QPushButton::clicked, &dialog, [this, &dialog, stationList]() {
      std::vector<int> selectedIds;
      for (QListWidgetItem* item : stationList->selectedItems()) {
        selectedIds.push_back(item->data(Qt::UserRole).toInt());
      }

      if (selectedIds.empty()) {
        QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("请至少选择一个站点"));
        return;
      }

      // 执行删除
      deleteSelectedStations(selectedIds);
      dialog.accept();
    });

    connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);

    // 显示对话框（非模态，可自由移动位置）
    DialogPresenter::exec(&dialog, this);
}

// 选择性删除某些路径对话框（不删除站点）
void EditorModeWidget::showSelectivePathDeleteDialog(const std::vector<std::pair<int, int>>& allPaths) {
  // 【修复】当路径数量过多时，使用更紧凑的布局防止超出屏幕
  bool useCompactMode = allPaths.size() > 50;

  // 创建对话框（不设为模态阻塞，允许自由移动）
  QDialog dialog(this);
  dialog.setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint | Qt::WindowMinimizeButtonHint | Qt::WindowMaximizeButtonHint);
  dialog.setWindowTitle(QStringLiteral("选择性删除路径 - 共 %1 条路径").arg(allPaths.size()));
  if (useCompactMode) {
      dialog.setMinimumSize(400, 300);
  } else {
      dialog.setMinimumSize(500, 400);
  }
  dialog.setModal(false);  // 非模态，允许同时操作地图
  dialog.setStyleSheet("QDialog { background: #383838; color: white; }");
  dialog.move(100, 100);  // 从左上角偏移位置打开，方便用户调整

  QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

  QLabel* infoLabel = new QLabel(QStringLiteral("请选择要删除的路径（按住Ctrl可多选）："), &dialog);
  mainLayout->addWidget(infoLabel);

  // 使用滚动区域防止对话框超出屏幕
  QScrollArea* scrollArea = new QScrollArea(&dialog);
  scrollArea->setWidgetResizable(true);
  scrollArea->setFrameShape(QFrame::NoFrame);
  scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

  // 创建列表控件容器
  QWidget* listContainer = new QWidget(scrollArea);
  QVBoxLayout* listLayout = new QVBoxLayout(listContainer);
  listLayout->setContentsMargins(0, 0, 0, 0);

  QListWidget* pathList = new QListWidget(listContainer);
  pathList->setSelectionMode(QAbstractItemView::ExtendedSelection);
  // 【修复】根据路径数量动态调整列表高度
  int maxHeight = useCompactMode ? 150 : 350;
  pathList->setMaximumHeight(maxHeight);
  pathList->setStyleSheet(
    "QListWidget { background: #404040; color: white; border: 1px solid #666; }"
    "QListWidget::item:selected { background: #0057e7; }"
    "QListWidget::item:hover { background: #505050; }"
  );

  // 填充路径信息
  MapData* data = mapManager_->getData();
  for (const auto& p : allPaths) {
    int fromId = p.first;
    int toId = p.second;
    Station* fromStation = getStationById(fromId);
    Station* toStation = getStationById(toId);

    if (fromStation && toStation) {
      // 查找路径类型
      std::string pathTypeStr = "未知";
      for (const auto& path : fromStation->outgoingPaths) {
        if (path.toStationId == toId) {
          pathTypeStr = EnumHelper::pathTypeToString(path.type);
          break;
        }
      }

      QString itemText = QStringLiteral("站点 %1 → 站点 %2 (%3)")
                           .arg(fromId)
                           .arg(toId)
                           .arg(QString::fromStdString(pathTypeStr));
      QListWidgetItem* item = new QListWidgetItem(itemText);
      item->setData(Qt::UserRole, QVariant::fromValue<std::pair<int, int>>(p));
      pathList->addItem(item);
    }
  }
  // 默认全选
  for (int i = 0; i < pathList->count(); i++) {
    pathList->item(i)->setSelected(true);
  }

  listLayout->addWidget(pathList);
  scrollArea->setWidget(listContainer);
  mainLayout->addWidget(scrollArea, 1);

  // 统计标签
  QLabel* countLabel = new QLabel(&dialog);
  countLabel->setText(QStringLiteral("已选择: %1 条路径").arg(pathList->selectedItems().count()));
  mainLayout->addWidget(countLabel);

  // 按钮区域
  QHBoxLayout* btnLayout = new QHBoxLayout();
  btnLayout->addStretch();

  QPushButton* selectAllBtn = new QPushButton(QStringLiteral("全选"), &dialog);
  QPushButton* clearAllBtn = new QPushButton(QStringLiteral("清空"), &dialog);
  QPushButton* okBtn = new QPushButton(QStringLiteral("删除选中路径"), &dialog);
  okBtn->setProperty("danger", true);
  QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);

  btnLayout->addWidget(selectAllBtn);
  btnLayout->addWidget(clearAllBtn);
  btnLayout->addWidget(okBtn);
  btnLayout->addWidget(cancelBtn);
  mainLayout->addLayout(btnLayout);

  // 连接信号
  connect(selectAllBtn, &QPushButton::clicked, &dialog, [pathList]() {
    for (int i = 0; i < pathList->count(); i++) {
      pathList->item(i)->setSelected(true);
    }
  });

  connect(clearAllBtn, &QPushButton::clicked, &dialog, [pathList]() {
    pathList->clearSelection();
  });

  connect(pathList, &QListWidget::itemSelectionChanged, &dialog, [countLabel, pathList]() {
    countLabel->setText(QStringLiteral("已选择: %1 条路径").arg(pathList->selectedItems().count()));
  });

  connect(okBtn, &QPushButton::clicked, &dialog, [this, &dialog, pathList, allPaths]() {
    std::vector<std::pair<int, int>> selectedPaths;
    for (QListWidgetItem* item : pathList->selectedItems()) {
      selectedPaths.push_back(item->data(Qt::UserRole).value<std::pair<int, int>>());
    }

    if (selectedPaths.empty()) {
      QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("请至少选择一条路径"));
      return;
    }

    // 使用 OperationManager 执行删除操作（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_) {
      operationManager_->execute(
          std::make_unique<DeletePathsCommand>(mapManager_, selectedPaths));
    }

    LOG_INFO("Deleted %zu selective paths", selectedPaths.size());
    dialog.accept();
  });

  connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);

  DialogPresenter::exec(&dialog, this);
}

// 选择性修改路径属性对话框
void EditorModeWidget::showSelectivePathTypeDialog(const std::vector<std::pair<int, int>>& allPaths) {
  if (allPaths.empty()) return;

  // 【修复】当路径数量过多时，使用更紧凑的布局防止超出屏幕
  bool useCompactMode = allPaths.size() > 50;

  // 创建对话框（不设为模态阻塞，允许自由移动）
  QDialog dialog(this);
  dialog.setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowCloseButtonHint | Qt::WindowMinimizeButtonHint | Qt::WindowMaximizeButtonHint);
  dialog.setWindowTitle(QStringLiteral("选择性修改路径属性 - 共 %1 条路径").arg(allPaths.size()));
  if (useCompactMode) {
      dialog.setMinimumSize(400, 400);
      // 不设置 maximumSize，允许用户自由调整大小
  } else {
      dialog.setMinimumSize(700, 500);
  }
  dialog.setModal(false);  // 非模态，允许同时操作地图
  dialog.setStyleSheet("QDialog { background: #383838; color: white; }");
  dialog.move(100, 100);  // 从左上角偏移位置打开，方便用户调整

  QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

  // 第一步：选择要修改的路径
  QLabel* step1Label = new QLabel(QStringLiteral("第一步：选择要修改属性的路径（按住Ctrl可多选）："), &dialog);
  step1Label->setStyleSheet("font-weight: bold; color: #ffcc00; background: #383838;");
  mainLayout->addWidget(step1Label);

  // 创建路径列表控件
  QListWidget* pathList = new QListWidget(&dialog);
  pathList->setSelectionMode(QAbstractItemView::ExtendedSelection);
  // 【修复】根据路径数量动态调整列表高度
  int maxHeight = useCompactMode ? 150 : 350;
  pathList->setMaximumHeight(maxHeight);
  pathList->setStyleSheet(
    "QListWidget { background: #404040; color: white; border: 1px solid #666; }"
    "QListWidget::item:selected { background: #0057e7; color: white; }"
    "QListWidget::item:hover { background: #505050; }"
  );

  // 填充路径信息（包含类型和速度）
  for (const auto& p : allPaths) {
    int fromId = p.first;
    int toId = p.second;
    Station* fromStation = getStationById(fromId);
    Station* toStation = getStationById(toId);

    if (fromStation && toStation) {
      forklift_nav::EPathType pathType = forklift_nav::EPathType::NORMAL;
      double pathSpeed = 20.0;
      for (const auto& path : fromStation->outgoingPaths) {
        if (path.toStationId == toId) {
          pathType = path.type;
          pathSpeed = path.speed;  // initpaths.txt 中存储的已经是 km/h
          break;
        }
      }

      QString typeStr = QString::fromStdString(EnumHelper::pathTypeToString(pathType));
      QString itemText = QStringLiteral("站点 %1 → 站点 %2 (类型:%3, 速度:%4 km/h)")
                           .arg(fromId).arg(toId).arg(typeStr).arg(pathSpeed, 0, 'f', 1);
      QListWidgetItem* item = new QListWidgetItem(itemText);
      item->setData(Qt::UserRole, QVariant::fromValue<std::pair<int, int>>(p));
      item->setData(Qt::UserRole + 1, static_cast<int>(pathType));  // 存储当前类型
      item->setData(Qt::UserRole + 2, pathSpeed);                    // 存储当前速度
      pathList->addItem(item);
    }
  }

  mainLayout->addWidget(pathList);

  // 统计标签
  QLabel* countLabel = new QLabel(&dialog);
  countLabel->setText(QStringLiteral("已选择: %1 条路径").arg(pathList->selectedItems().count()));
  countLabel->setStyleSheet("color: white; background: #383838;");
  mainLayout->addWidget(countLabel);

  // 第二步：选择新的属性类型
  QLabel* step2Label = new QLabel(QStringLiteral("第二步：选择新的路径属性："), &dialog);
  step2Label->setStyleSheet("font-weight: bold; color: #ffcc00; background: #383838;");
  mainLayout->addWidget(step2Label);

  // 类型说明提示
  QLabel* typeHintLabel = new QLabel(QStringLiteral("线路类型：0正常，1不避让，2倒车，4坡道"), &dialog);
  typeHintLabel->setStyleSheet("color: #cccccc; font-size: 11px; font-style: italic; background: #383838;");
  mainLayout->addWidget(typeHintLabel);

  // 路径类型选择组
  QButtonGroup* typeGroup = new QButtonGroup(&dialog);
  QHBoxLayout* typeLayout = new QHBoxLayout();

  QRadioButton* normalRadio = new QRadioButton(QStringLiteral("正常路径（绿色）0"), &dialog);
  normalRadio->setStyleSheet(
    "QRadioButton { color: white; spacing: 8px; }"
    "QRadioButton::indicator { width: 16px; height: 16px; border-radius: 8px; border: 2px solid #888; background: #303030; }"
    "QRadioButton::indicator:checked { background: #007acc; border: 2px solid #007acc; }"
    "QRadioButton::indicator:checked:hover { background: #0088ff; border: 2px solid #0088ff; }"
  );
  QRadioButton* noAvoidRadio = new QRadioButton(QStringLiteral("不避让（红色）1"), &dialog);
  noAvoidRadio->setStyleSheet(
    "QRadioButton { color: white; spacing: 8px; }"
    "QRadioButton::indicator { width: 16px; height: 16px; border-radius: 8px; border: 2px solid #888; background: #303030; }"
    "QRadioButton::indicator:checked { background: #cc3333; border: 2px solid #cc3333; }"
    "QRadioButton::indicator:checked:hover { background: #dd4444; border: 2px solid #dd4444; }"
  );
  QRadioButton* reverseRadio = new QRadioButton(QStringLiteral("倒车（橙色）2"), &dialog);
  reverseRadio->setStyleSheet(
    "QRadioButton { color: white; spacing: 8px; }"
    "QRadioButton::indicator { width: 16px; height: 16px; border-radius: 8px; border: 2px solid #888; background: #303030; }"
    "QRadioButton::indicator:checked { background: #ff8800; border: 2px solid #ff8800; }"
    "QRadioButton::indicator:checked:hover { background: #ff9922; border: 2px solid #ff9922; }"
  );
  QRadioButton* rampRadio = new QRadioButton(QStringLiteral("坡道（紫色）4"), &dialog);
  rampRadio->setStyleSheet(
    "QRadioButton { color: white; spacing: 8px; }"
    "QRadioButton::indicator { width: 16px; height: 16px; border-radius: 8px; border: 2px solid #888; background: #303030; }"
    "QRadioButton::indicator:checked { background: #9933cc; border: 2px solid #9933cc; }"
    "QRadioButton::indicator:checked:hover { background: #aa44dd; border: 2px solid #aa44dd; }"
  );

  normalRadio->setChecked(true);  // 默认选中

  typeGroup->addButton(normalRadio, 0);
  typeGroup->addButton(noAvoidRadio, 1);
  typeGroup->addButton(reverseRadio, 2);
  typeGroup->addButton(rampRadio, 3);

  typeLayout->addWidget(normalRadio);
  typeLayout->addWidget(noAvoidRadio);
  typeLayout->addWidget(reverseRadio);
  typeLayout->addWidget(rampRadio);
  typeLayout->addStretch();

  mainLayout->addLayout(typeLayout);

  // 速度设置
  QHBoxLayout* speedLayout = new QHBoxLayout();
  QLabel* speedLabel = new QLabel(QStringLiteral("限速 (km/h):"), &dialog);
  QDoubleSpinBox* speedSpin = new QDoubleSpinBox(&dialog);
  speedSpin->setRange(1.0, 100.0);
  speedSpin->setSingleStep(1.0);
  speedSpin->setValue(20.0);
  speedSpin->setSuffix(QStringLiteral(" km/h"));
  speedSpin->setStyleSheet(
    "QDoubleSpinBox { color: white; background: #383838; border: 1px solid #555; padding: 3px; }"
    "QDoubleSpinBox::up-button, QDoubleSpinBox::down-button { width: 16px; }"
  );

  speedLayout->addWidget(speedLabel);
  speedLayout->addWidget(speedSpin);
  speedLayout->addStretch();

  mainLayout->addLayout(speedLayout);

  // 按钮区域
  QHBoxLayout* btnLayout = new QHBoxLayout();
  btnLayout->addStretch();

  QPushButton* selectAllBtn = new QPushButton(QStringLiteral("全选"), &dialog);
  selectAllBtn->setStyleSheet("QPushButton { color: white; background: #555; border: 1px solid #666; padding: 5px 15px; }"
                              "QPushButton:hover { background: #666; }");
  QPushButton* clearAllBtn = new QPushButton(QStringLiteral("清空"), &dialog);
  clearAllBtn->setStyleSheet("QPushButton { color: white; background: #555; border: 1px solid #666; padding: 5px 15px; }"
                             "QPushButton:hover { background: #666; }");
  QPushButton* okBtn = new QPushButton(QStringLiteral("应用属性"), &dialog);
  okBtn->setStyleSheet("QPushButton { color: white; background: #007acc; border: 1px solid #0088ff; padding: 5px 15px; }"
                       "QPushButton:hover { background: #0088ff; }");
  QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);
  cancelBtn->setStyleSheet("QPushButton { color: white; background: #555; border: 1px solid #666; padding: 5px 15px; }"
                           "QPushButton:hover { background: #666; }");

  btnLayout->addWidget(selectAllBtn);
  btnLayout->addWidget(clearAllBtn);
  btnLayout->addWidget(okBtn);
  btnLayout->addWidget(cancelBtn);
  mainLayout->addLayout(btnLayout);

  // 连接信号
  connect(selectAllBtn, &QPushButton::clicked, &dialog, [pathList]() {
    for (int i = 0; i < pathList->count(); i++) {
      pathList->item(i)->setSelected(true);
    }
  });

  connect(clearAllBtn, &QPushButton::clicked, &dialog, [pathList]() {
    pathList->clearSelection();
  });

  connect(pathList, &QListWidget::itemSelectionChanged, &dialog, [countLabel, pathList]() {
    countLabel->setText(QStringLiteral("已选择: %1 条路径").arg(pathList->selectedItems().count()));
  });

  // 当选中路径变化时，更新类型和速度显示
  QLabel* currentAttrLabel = new QLabel(&dialog);
  currentAttrLabel->setStyleSheet("color: #aaa; font-size: 11px; background: #383838;");
  mainLayout->addWidget(currentAttrLabel);

  connect(pathList, &QListWidget::itemSelectionChanged, &dialog, [pathList, typeGroup, speedSpin, currentAttrLabel]() {
    QList<QListWidgetItem*> selected = pathList->selectedItems();
    if (selected.isEmpty()) {
      currentAttrLabel->setText(QStringLiteral(""));
      return;
    }

    // 使用第一个选中项显示当前属性
    QListWidgetItem* firstItem = selected.first();
    int currentType = firstItem->data(Qt::UserRole + 1).toInt();
    double currentSpeed = firstItem->data(Qt::UserRole + 2).toDouble();

    QString typeName;
    switch (currentType) {
      case 0: typeName = QStringLiteral("正常"); break;
      case 1: typeName = QStringLiteral("不避让"); break;
      case 2: typeName = QStringLiteral("倒车"); break;
      case 3: typeName = QStringLiteral("坡道"); break;
      default: typeName = QStringLiteral("未知"); break;
    }

    currentAttrLabel->setText(QStringLiteral("当前选中路径属性: 类型=%1, 速度=%2 km/h").arg(typeName).arg(currentSpeed, 0, 'f', 1));

    // 设置类型
    QAbstractButton* btn = typeGroup->button(currentType);
    if (btn) btn->setChecked(true);

    // 设置速度
    speedSpin->setValue(currentSpeed);
  });

  connect(okBtn, &QPushButton::clicked, &dialog, [this, &dialog, pathList, typeGroup, speedSpin, allPaths]() {
    std::vector<std::pair<int, int>> selectedPaths;
    for (QListWidgetItem* item : pathList->selectedItems()) {
      selectedPaths.push_back(item->data(Qt::UserRole).value<std::pair<int, int>>());
    }

    if (selectedPaths.empty()) {
      QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("请至少选择一条路径"));
      return;
    }

    int typeId = typeGroup->checkedId();
    forklift_nav::EPathType newType;
    switch (typeId) {
      case 0: newType = forklift_nav::EPathType::NORMAL; break;
      case 1: newType = forklift_nav::EPathType::NO_AVOID; break;
      case 2: newType = forklift_nav::EPathType::REVERSE; break;
      case 3: newType = forklift_nav::EPathType::RAMP; break;
      default: newType = forklift_nav::EPathType::NORMAL; break;
    }

    double newSpeed = speedSpin->value();

    // 使用 OperationManager 执行修改操作（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_) {
      operationManager_->execute(
          std::make_unique<ModifyPathCommand>(mapManager_, selectedPaths, typeId, newSpeed));
    }

    LOG_INFO("Changed %zu paths: type=%d, speed=%.1f", selectedPaths.size(),
             static_cast<int>(newType), newSpeed);
    dialog.accept();
  });

  connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);

  // 显示对话框（非模态，可自由移动位置）
  DialogPresenter::execDetachedAt(
      &dialog, this, pathEditDialogPosition(this, &dialog));
}

// 修改路径属性对话框（可同时修改类型和速度）
void EditorModeWidget::showPathPropertiesDialog(const std::vector<std::pair<int, int>>& paths, const QString& title) {
  if (paths.empty()) return;

  QDialog dialog(this);
  dialog.setWindowTitle(title.isEmpty() ? QStringLiteral("修改路径属性") : title);
  dialog.setMinimumSize(550, 400);
  dialog.setModal(true);

  QVBoxLayout* mainLayout = new QVBoxLayout(&dialog);

  // 路径列表
  QLabel* pathListLabel = new QLabel(QStringLiteral("以下路径将被修改："), &dialog);
  pathListLabel->setStyleSheet("font-weight: bold; color: #ffcc00;");
  mainLayout->addWidget(pathListLabel);

  QListWidget* pathList = new QListWidget(&dialog);
  pathList->setStyleSheet(
    "QListWidget { background: #404040; color: white; border: 1px solid #666; }"
    "QListWidget::item { padding: 3px; }"
  );
  pathList->setMaximumHeight(120);

  for (const auto& p : paths) {
    Station* fromStation = getStationById(p.first);
    Station* toStation = getStationById(p.second);
    QString fromName = fromStation ? (fromStation->name.empty() ? QStringLiteral("站点 %1").arg(p.first) : QString::fromStdString(fromStation->name))
                                   : QStringLiteral("站点 %1").arg(p.first);
    QString toName = toStation ? (toStation->name.empty() ? QStringLiteral("站点 %1").arg(p.second) : QString::fromStdString(toStation->name))
                               : QStringLiteral("站点 %1").arg(p.second);

    QString itemText = QStringLiteral("%1 → %2").arg(fromName).arg(toName);
    QListWidgetItem* item = new QListWidgetItem(itemText);
    pathList->addItem(item);
  }
  mainLayout->addWidget(pathList);

  // 类型选择
  QLabel* typeLabel = new QLabel(QStringLiteral("路径类型:"), &dialog);
  typeLabel->setStyleSheet("color: white; font-weight: bold;");
  mainLayout->addWidget(typeLabel);

  // 类型说明提示
  QLabel* typeHintLabel = new QLabel(QStringLiteral("线路类型：0正常，1不避让，2倒车，4坡道"), &dialog);
  typeHintLabel->setStyleSheet("color: #cccccc; font-size: 11px; font-style: italic;");
  mainLayout->addWidget(typeHintLabel);

  QButtonGroup* typeGroup = new QButtonGroup(&dialog);
  QHBoxLayout* typeLayout = new QHBoxLayout();

  QRadioButton* normalRadio = new QRadioButton(QStringLiteral("正常（绿色）"), &dialog);
  normalRadio->setStyleSheet("color: white;");
  QRadioButton* noAvoidRadio = new QRadioButton(QStringLiteral("不避让（红色）"), &dialog);
  noAvoidRadio->setStyleSheet("color: white;");
  QRadioButton* reverseRadio = new QRadioButton(QStringLiteral("倒车（橙色）"), &dialog);
  reverseRadio->setStyleSheet("color: white;");
  QRadioButton* rampRadio = new QRadioButton(QStringLiteral("坡道（紫色）"), &dialog);
  rampRadio->setStyleSheet("color: white;");

  // 读取当前第一条路径的类型作为默认值
  Station* firstStation = getStationById(paths[0].first);
  if (firstStation) {
    for (const auto& path : firstStation->outgoingPaths) {
      if (path.toStationId == paths[0].second) {
        switch (path.type) {
          case forklift_nav::EPathType::NORMAL: normalRadio->setChecked(true); break;
          case forklift_nav::EPathType::NO_AVOID: noAvoidRadio->setChecked(true); break;
          case forklift_nav::EPathType::REVERSE: reverseRadio->setChecked(true); break;
          case forklift_nav::EPathType::RAMP: rampRadio->setChecked(true); break;
          default: normalRadio->setChecked(true);
        }
        break;
      }
    }
  } else {
    normalRadio->setChecked(true);
  }

  typeGroup->addButton(normalRadio, 0);
  typeGroup->addButton(noAvoidRadio, 1);
  typeGroup->addButton(reverseRadio, 2);
  typeGroup->addButton(rampRadio, 3);

  typeLayout->addWidget(normalRadio);
  typeLayout->addWidget(noAvoidRadio);
  typeLayout->addWidget(reverseRadio);
  typeLayout->addWidget(rampRadio);
  typeLayout->addStretch();

  mainLayout->addLayout(typeLayout);

  // 速度设置
  QHBoxLayout* speedLayout = new QHBoxLayout();
  QLabel* speedLabel = new QLabel(QStringLiteral("限速:"), &dialog);
  speedLabel->setStyleSheet("color: white;");
  QDoubleSpinBox* speedSpin = new QDoubleSpinBox(&dialog);
  speedSpin->setRange(1.0, 100.0);
  speedSpin->setSingleStep(1.0);
  speedSpin->setSuffix(QStringLiteral(" km/h"));
  speedSpin->setStyleSheet(
    "QDoubleSpinBox { color: white; background: #383838; border: 1px solid #555; padding: 3px; }"
  );

  // 读取当前第一条路径的速度作为默认值
  if (firstStation) {
    for (const auto& path : firstStation->outgoingPaths) {
      if (path.toStationId == paths[0].second) {
        speedSpin->setValue(path.speed);
        break;
      }
    }
  }

  speedLayout->addWidget(speedLabel);
  speedLayout->addWidget(speedSpin);
  speedLayout->addStretch();

  mainLayout->addLayout(speedLayout);

  // 按钮
  QHBoxLayout* btnLayout = new QHBoxLayout();
  btnLayout->addStretch();

  QPushButton* okBtn = new QPushButton(QStringLiteral("应用"), &dialog);
  QPushButton* cancelBtn = new QPushButton(QStringLiteral("取消"), &dialog);

  btnLayout->addWidget(okBtn);
  btnLayout->addWidget(cancelBtn);
  mainLayout->addLayout(btnLayout);

  connect(okBtn, &QPushButton::clicked, &dialog, [this, &dialog, paths, typeGroup, speedSpin]() {
    int typeId = typeGroup->checkedId();
    forklift_nav::EPathType newType;
    switch (typeId) {
      case 0: newType = forklift_nav::EPathType::NORMAL; break;
      case 1: newType = forklift_nav::EPathType::NO_AVOID; break;
      case 2: newType = forklift_nav::EPathType::REVERSE; break;
      case 3: newType = forklift_nav::EPathType::RAMP; break;
      default: newType = forklift_nav::EPathType::NORMAL; break;
    }

    double newSpeed = speedSpin->value();

    for (const auto& p : paths) {
      Station* fromStation = getStationById(p.first);
      if (fromStation) {
        for (auto& path : fromStation->outgoingPaths) {
          if (path.toStationId == p.second) {
            path.type = newType;
            path.speed = newSpeed;
            break;
          }
        }
      }
    }

    mapManager_->notifyDataChanged();
    LOG_INFO("Changed %zu paths: type=%d, speed=%.1f", paths.size(), typeId, newSpeed);
    dialog.accept();
  });

  connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);

  DialogPresenter::execDetachedAt(
      &dialog, this, pathEditDialogPosition(this, &dialog));
}

void EditorModeWidget::onStationsMoved(const std::vector<int>& stationIds) {
    // 增量刷新：只更新移动的站点，不触发全局刷新
    if (markerPublisher_ && !stationIds.empty()) {
        markerPublisher_->updateStations(stationIds);
    }
    // 可选：触发属性面板更新
    if (!stationIds.empty()) {
        updatePropertyPanelForStation(stationIds.front());
    }
    // 【重要】一次操作只记录一次日志 - 这里不记录，StationMoveHandler 会统一记录
}

void EditorModeWidget::onVirtualPathsConverted(const std::vector<std::pair<int, int>>& addedPaths) {
    // 【重要】一次操作只记录一次日志 - 虚拟路径转换只记录一次
    LOG_INFO("EditorModeWidget::onVirtualPathsConverted called with %zu paths", addedPaths.size());
    if (!logWidget_ || addedPaths.empty()) {
        LOG_WARN("EditorModeWidget::onVirtualPathsConverted: early return - logWidget_=%p, addedPaths.empty()=%d",
                 static_cast<void*>(logWidget_), addedPaths.empty());
        return;
    }

    // 通过 OperationManager 执行添加路径命令
    // 通过 OperationManager 执行添加路径命令
    // settings_.defaultSpeed 现在直接存储 km/h（与 initpaths.txt 一致）
    LOG_INFO("EditorModeWidget::onVirtualPathsConverted: operationManager_=%p",
             static_cast<void*>(operationManager_));
    if (operationManager_) {
        double defaultSpeedKmh = contextMenuHandler_->getSettings().defaultSpeed;
        auto cmd = std::make_unique<AddPathsCommand>(mapManager_, addedPaths, defaultSpeedKmh);
        operationManager_->execute(std::move(cmd));
        LOG_INFO("EditorModeWidget: AddPathsCommand executed with default speed %.2f km/h", defaultSpeedKmh);
    }

    LOG_INFO("EditorModeWidget: Converted virtual paths to real, added %zu paths", addedPaths.size());
}

}  // namespace forklift_nav
