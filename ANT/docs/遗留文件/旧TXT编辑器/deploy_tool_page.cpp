#include "ant_ui/tool/deploy_tool_page.h"

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QCryptographicHash>
#include <QSettings>
#include <QStandardPaths>
#include <QSplitter>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

#include "ant_ui/tool/map_data_markers.h"
#include "ant_ui/view/gl_map_view.h"

#include <cmath>
#include "ant_ui/view/marker_sink.h"
#include "ant_ui/view/remote_vehicle_fs.h"

// 工具侧（全部通过 compat / tool_shim 适配，未修改工具源码）
#include "forklift_nav_deploy/core/map_data.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/ui/curve_path_panel.h"
#include "forklift_nav_deploy/ui/dialogs/station_dialogs.h"
#include "forklift_nav_deploy/ui/editor_action_set.h"
#include "forklift_nav_deploy/ui/editor_log_widget.h"
#include "forklift_nav_deploy/ui/handlers/box_selection_handler.h"
#include "forklift_nav_deploy/ui/handlers/context_menu_handler.h"
#include "forklift_nav_deploy/ui/handlers/curve_control_handler.h"
#include "forklift_nav_deploy/ui/handlers/ruler_measure_handler.h"
#include "forklift_nav_deploy/ui/handlers/station_move_handler.h"
#include "forklift_nav_deploy/ui/handlers/virtual_path_handler.h"
#include "forklift_nav_deploy/ui/operation_command.h"
#include "forklift_nav_deploy/ui/path_list_widget.h"
#include "forklift_nav_deploy/ui/property_panel.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"
#include "forklift_nav_deploy/ui/station_list_widget.h"
#include "forklift_nav_deploy/ui/undo_redo/undo_redo_manager.h"

namespace ant_ui
{
namespace tool
{
namespace
{

/** 支持的两种地图协议。 */
enum class Protocol
{
  None,
  Txt,
  JsonV2,
};

QString protocolLabel(Protocol protocol)
{
  switch (protocol)
  {
    case Protocol::Txt: return QStringLiteral("TXT");
    case Protocol::JsonV2: return QStringLiteral("JSON v2");
    case Protocol::None: break;
  }
  return QStringLiteral("未打开");
}

/** @brief 目录像不像 TXT 地图（有 initpoints.txt）。 */
bool looksLikeTxtMap(const QString& directory)
{
  return QFileInfo::exists(QDir(directory).filePath(QStringLiteral("initpoints.txt")));
}

/** @brief 目录像不像 JSON v2 地图（有 nodes.json 与 meta.json）。 */
bool looksLikeJsonMap(const QString& directory)
{
  const QDir dir(directory);
  return QFileInfo::exists(dir.filePath(QStringLiteral("nodes.json"))) &&
         QFileInfo::exists(dir.filePath(QStringLiteral("meta.json")));
}

}  // namespace

DeployToolPage::DeployToolPage(QWidget* parent) : QWidget(parent)
{
  mapManager_ = &forklift_nav::MapManager::instance();

  setupUi();
  setupHandlers();
  connectMapManager();

  // 工具 handler 发布的 Marker（高亮/预览/测距/控制点）走叠加层。
  view::MarkerSink::install([this](const QString& topic, const QVector<view::MapMarker>& markers) {
    Q_UNUSED(topic);
    if (view_ != nullptr)
    {
      view_->setMarkers(view::MarkerLayer::Overlay, markers);
    }
  });

  updateStatusbarText();
}

DeployToolPage::~DeployToolPage()
{
  view::MarkerSink::uninstall();
}

// ---------------------------------------------------------------- 布局 --

void DeployToolPage::setupUi()
{
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  // ---- 顶部工具条 ----
  auto* bar = new QWidget(this);
  auto* barLayout = new QHBoxLayout(bar);
  barLayout->setContentsMargins(8, 4, 8, 4);
  barLayout->setSpacing(6);

  auto* openBtn = new QPushButton(QStringLiteral("打开地图…"), bar);
  connect(openBtn, &QPushButton::clicked, this, &DeployToolPage::chooseDirectory);
  barLayout->addWidget(openBtn);

  auto* saveBtn = new QPushButton(QStringLiteral("保存"), bar);
  connect(saveBtn, &QPushButton::clicked, this, [this]() {
    QString error;
    if (!save(&error))
    {
      QMessageBox::warning(this, QStringLiteral("保存失败"), error);
    }
  });
  barLayout->addWidget(saveBtn);

  auto* saveAsBtn = new QPushButton(QStringLiteral("另存为…"), bar);
  connect(saveAsBtn, &QPushButton::clicked, this, &DeployToolPage::saveAsDialog);
  barLayout->addWidget(saveAsBtn);

  barLayout->addSpacing(10);
  undoBtn_ = new QPushButton(QStringLiteral("撤销"), bar);
  connect(undoBtn_, &QPushButton::clicked, this, &DeployToolPage::onUndo);
  barLayout->addWidget(undoBtn_);
  redoBtn_ = new QPushButton(QStringLiteral("重做"), bar);
  connect(redoBtn_, &QPushButton::clicked, this, &DeployToolPage::onRedo);
  barLayout->addWidget(redoBtn_);

  barLayout->addSpacing(10);
  barLayout->addWidget(new QLabel(QStringLiteral("楼层"), bar));
  floorCombo_ = new QComboBox(bar);
  floorCombo_->setMinimumWidth(64);
  connect(floorCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          &DeployToolPage::onFloorChanged);
  barLayout->addWidget(floorCombo_);

  barLayout->addWidget(new QLabel(QStringLiteral("视角"), bar));
  viewCombo_ = new QComboBox(bar);
  viewCombo_->addItem(QStringLiteral("俯视（编辑）"), QStringLiteral("rviz/TopDownOrtho"));
  viewCombo_->addItem(QStringLiteral("透视（观察）"), QStringLiteral("rviz/XYOrbit"));
  connect(viewCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          &DeployToolPage::onViewTypeChanged);
  barLayout->addWidget(viewCombo_);

  barLayout->addSpacing(10);
  auto makeTool = [&](const QString& text, const QString& tip) {
    auto* button = new QToolButton(bar);
    button->setText(text);
    button->setToolTip(tip);
    button->setCheckable(true);
    button->setAutoRaise(true);
    barLayout->addWidget(button);
    return button;
  };
  stationToolBtn_ = makeTool(QStringLiteral("站点"), QStringLiteral("点击画布添加站点"));
  connect(stationToolBtn_, &QToolButton::toggled, this, &DeployToolPage::onStationToolToggled);
  pathToolBtn_ = makeTool(QStringLiteral("路径"), QStringLiteral("依次点击两个站点创建路径"));
  connect(pathToolBtn_, &QToolButton::toggled, this, &DeployToolPage::onPathToolToggled);
  curveToolBtn_ = makeTool(QStringLiteral("曲线"), QStringLiteral("曲线路径（控制点+预览）"));
  connect(curveToolBtn_, &QToolButton::toggled, this, &DeployToolPage::onCurveToolToggled);
  measureToolBtn_ = makeTool(QStringLiteral("测距"), QStringLiteral("两点测距"));
  connect(measureToolBtn_, &QToolButton::toggled, this, &DeployToolPage::onMeasureToggled);

  barLayout->addStretch(1);
  titleLabel_ = new QLabel(bar);
  barLayout->addWidget(titleLabel_);
  root->addWidget(bar);

  // ---- 主体：列表 | 画布 | 属性 ----
  auto* body = new QSplitter(Qt::Horizontal, this);

  listTabs_ = new QTabWidget(body);
  listTabs_->setMinimumWidth(220);
  stationList_ = new forklift_nav::StationListWidget(listTabs_);
  pathList_ = new forklift_nav::PathListWidget(listTabs_);
  listTabs_->addTab(stationList_, QStringLiteral("站点"));
  listTabs_->addTab(pathList_, QStringLiteral("路径"));
  body->addWidget(listTabs_);

  auto* canvasHost = new QWidget(body);
  auto* canvasLayout = new QVBoxLayout(canvasHost);
  canvasLayout->setContentsMargins(0, 0, 0, 0);
  canvasLayout->setSpacing(0);

  view_ = new view::GlMapView(canvasHost);
  viewShim_ = new forklift_nav::RvizEmbedWidget(canvasHost);
  viewShim_->setMapView(view_);
  viewShim_->hide();  // 只作为 handler 的转发入口，不占布局
  canvasLayout->addWidget(view_, 1);

  curvePanel_ = new forklift_nav::CurvePathPanel(canvasHost);
  curvePanel_->hide();
  canvasLayout->addWidget(curvePanel_);
  body->addWidget(canvasHost);

  propertyPanel_ = new forklift_nav::PropertyPanel(body);
  propertyPanel_->setMinimumWidth(260);
  body->addWidget(propertyPanel_);

  body->setStretchFactor(0, 0);
  body->setStretchFactor(1, 1);
  body->setStretchFactor(2, 0);
  root->addWidget(body, 1);

  // ---- 底部日志 ----
  logWidget_ = new forklift_nav::EditorLogWidget(this);
  logWidget_->setMaximumHeight(160);
  root->addWidget(logWidget_);

  // 画布交互：单击选中、Ctrl 单击多选、右键菜单
  connect(view_, &view::IMapView::leftClickSignal, this, [this](const QPointF& world) {
    if (manualAddStationMode_)
    {
      if (mapManager_ == nullptr)
      {
        return;
      }
      const int id = mapManager_->addStation(currentFloor_, world.x(), world.y());
      if (id >= 0)
      {
        selectedStationId_ = id;
        log(QStringLiteral("INFO"), QStringLiteral("新增站点 #%1").arg(id));
        mapManager_->notifyDataChanged();
        refreshSelectionUi();
        rebuildBaseMarkers();
      }
      return;
    }

    // 命中测试：取最近的站点（世界半径 0.8 m）
    const forklift_nav::MapData* data = mapManager_ != nullptr ? mapManager_->getData() : nullptr;
    if (data == nullptr)
    {
      return;
    }
    int bestId = -1;
    double bestDistance = 0.8;
    for (const auto& station : data->stations)
    {
      if (station.floor != currentFloor_)
      {
        continue;
      }
      const double dx = station.pose.position.x - world.x();
      const double dy = station.pose.position.y - world.y();
      const double distance = std::sqrt(dx * dx + dy * dy);
      if (distance < bestDistance)
      {
        bestDistance = distance;
        bestId = station.id;
      }
    }
    selectedStationId_ = bestId;
    refreshSelectionUi();
    rebuildBaseMarkers();
  });

  connect(view_, &view::IMapView::rightClickSignal, this,
          [this](const QPointF& world, const QPoint& screen) {
            Q_UNUSED(world);
            if (contextMenu_ == nullptr || selectedStationId_ < 0)
            {
              return;
            }
            contextMenu_->showSingleStationMenu(selectedStationId_, view_->mapToGlobal(screen));
          });

  // 框选：画布发起 → handler 计算
  connect(view_, &view::IMapView::boxSelectStarted, this, [this](const QPoint& pos) {
    if (boxSelection_ != nullptr)
    {
      boxSelection_->startSelection(pos);
    }
  });
  connect(view_, &view::IMapView::boxSelectUpdated, this, [this](const QPoint& pos) {
    if (boxSelection_ != nullptr)
    {
      boxSelection_->updateSelection(pos);
    }
  });
  connect(view_, &view::IMapView::boxSelectFinished, this, [this](const std::vector<int>& ids) {
    if (boxSelection_ != nullptr)
    {
      boxSelection_->finishSelection();
    }
    log(QStringLiteral("INFO"), QStringLiteral("框选 %1 个站点").arg(ids.size()));
  });

  // 列表与属性面板联动
  connect(stationList_, &forklift_nav::StationListWidget::stationSelected, this,
          &DeployToolPage::onStationSelected);
  connect(pathList_, &forklift_nav::PathListWidget::pathSelected, this, [this](int fromId, int toId) {
    if (view_ != nullptr)
    {
      const forklift_nav::MapData* data = mapManager_->getData();
      const forklift_nav::Station* station = data != nullptr ? data->getStation(fromId) : nullptr;
      if (station != nullptr)
      {
        view_->focusOnPoint(station->pose.position.x, station->pose.position.y);
      }
    }
    log(QStringLiteral("INFO"), QStringLiteral("路径 %1 → %2").arg(fromId).arg(toId));
  });

  // 曲线面板信号
  connect(curvePanel_, &forklift_nav::CurvePathPanel::previewUpdateRequested, this, [this]() {
    if (curveControl_ != nullptr)
    {
      curveControl_->updateDrag(QPointF(0, 0));
    }
  });
  connect(curvePanel_, &forklift_nav::CurvePathPanel::curvePathCreated, this,
          [this](const std::vector<int>& ids,
                 const std::vector<std::pair<int, int>>& paths) {
            log(QStringLiteral("INFO"),
                QStringLiteral("曲线路径生成：%1 个站点 / %2 条路径")
                    .arg(ids.size())
                    .arg(paths.size()));
            rebuildBaseMarkers();
            refreshSelectionUi();
            if (curveToolBtn_ != nullptr)
            {
              curveToolBtn_->setChecked(false);
            }
          });
  connect(curvePanel_, &forklift_nav::CurvePathPanel::curvePathCancelled, this, [this]() {
    if (curveToolBtn_ != nullptr)
    {
      curveToolBtn_->setChecked(false);
    }
    curvePanel_->hidePanel();
  });

  // 快捷键（工具自带 EditorActionSet：Ctrl+S/Z/Y、方向键微调等）
  actions_ = new forklift_nav::EditorActionSet(this, view_, this);
  actions_->bind(forklift_nav::EditorActionId::OpenDocument,
                 [this]() { chooseDirectory(); });
  actions_->bind(forklift_nav::EditorActionId::Save, [this]() {
    QString error;
    if (!save(&error))
    {
      QMessageBox::warning(this, QStringLiteral("保存失败"), error);
    }
  });
  actions_->bind(forklift_nav::EditorActionId::SaveAs, [this]() { saveAsDialog(); });
  actions_->bind(forklift_nav::EditorActionId::Search, [this]() { onSearchRequested(); });
  actions_->bind(forklift_nav::EditorActionId::Measure, [this]() {
    if (measureToolBtn_ != nullptr)
    {
      measureToolBtn_->setChecked(!measureToolBtn_->isChecked());
    }
  });
  actions_->bind(forklift_nav::EditorActionId::Undo, [this]() { onUndo(); });
  actions_->bind(forklift_nav::EditorActionId::Redo, [this]() { onRedo(); });
  actions_->bind(forklift_nav::EditorActionId::DeleteSelection,
                 [this]() { onDeleteSelection(); });
  actions_->bind(forklift_nav::EditorActionId::Cancel, [this]() { onCancelCurrentTool(); });
  auto move = [this](int key, bool ctrl) {
    if (stationMove_ != nullptr)
    {
      stationMove_->handleKeyPress(key, ctrl, false);
    }
  };
  actions_->bind(forklift_nav::EditorActionId::MoveLeft,
                 [move]() { move(Qt::Key_Left, false); });
  actions_->bind(forklift_nav::EditorActionId::MoveRight,
                 [move]() { move(Qt::Key_Right, false); });
  actions_->bind(forklift_nav::EditorActionId::MoveUp, [move]() { move(Qt::Key_Up, false); });
  actions_->bind(forklift_nav::EditorActionId::MoveDown,
                 [move]() { move(Qt::Key_Down, false); });
  actions_->setActive(true);
}

// ---------------------------------------------------------------- 接线 --

void DeployToolPage::setupHandlers()
{
  operationManager_.reset(new forklift_nav::OperationManager(this));
  operationManager_->setLogWidget(logWidget_);

  undoRedo_.reset(new forklift_nav::UndoRedoManager(this));
  undoRedo_->initialize(operationManager_.get(), logWidget_, this);

  dialogs_ = new forklift_nav::StationDialogs(this);

  stationList_->setMapManager(mapManager_);
  stationList_->setOperationManager(operationManager_.get());
  pathList_->setMapManager(mapManager_);
  pathList_->setOperationManager(operationManager_.get());
  propertyPanel_->setMapManager(mapManager_);
  propertyPanel_->setOperationManager(operationManager_.get());

  boxSelection_ = new forklift_nav::BoxSelectionHandler(this);
  boxSelection_->setMapManager(mapManager_);
  boxSelection_->setRvizWidget(viewShim_);
  connect(boxSelection_, &forklift_nav::BoxSelectionHandler::selectionChanged, this,
          [this]() { rebuildBaseMarkers(); });

  virtualPath_ = new forklift_nav::VirtualPathHandler(this);
  virtualPath_->setMapManager(mapManager_);

  stationMove_ = new forklift_nav::StationMoveHandler(this);
  stationMove_->setMapManager(mapManager_);
  stationMove_->setBoxSelectionHandler(boxSelection_);
  stationMove_->setVirtualPathHandler(virtualPath_);
  stationMove_->setLogWidget(logWidget_);
  stationMove_->setOperationManager(operationManager_.get());

  ruler_ = new forklift_nav::RulerMeasureHandler(this);
  ruler_->setRvizWidget(viewShim_);

  curveControl_ = new forklift_nav::CurveControlHandler(this);
  curveControl_->setRvizWidget(viewShim_);
  curveControl_->setCurvePathPanel(curvePanel_);
  curvePanel_->setMapManager(mapManager_);
  curvePanel_->setOperationManager(operationManager_.get());

  contextMenu_ = new forklift_nav::ContextMenuHandler(this, this);
  contextMenu_->setMapManager(mapManager_);
  contextMenu_->setStationDialogs(dialogs_);
  contextMenu_->setBoxSelectionHandler(boxSelection_);
  contextMenu_->setVirtualPathHandler(virtualPath_);

  connect(operationManager_.get(), &forklift_nav::OperationManager::stackChanged, this,
          [this](int undoSize, int redoSize) {
            if (undoBtn_ != nullptr)
            {
              undoBtn_->setEnabled(undoSize > 0);
            }
            if (redoBtn_ != nullptr)
            {
              redoBtn_->setEnabled(redoSize > 0);
            }
            updateDirty(true);
          });

  connect(mapManager_, &forklift_nav::MapManager::loadSuccess, this, [this](const QString& name) {
    log(QStringLiteral("INFO"), QStringLiteral("已加载地图：%1").arg(name));
    updateFloorCombo();
    rebuildBaseMarkers();
    updateDirty(false);
    updateStatusbarText();
  });
  connect(mapManager_, &forklift_nav::MapManager::loadFailed, this, [this](const QString& error) {
    log(QStringLiteral("ERR"), QStringLiteral("加载失败：%1").arg(error));
  });
  connect(mapManager_, &forklift_nav::MapManager::saveSuccess, this, [this](const QString& path) {
    log(QStringLiteral("INFO"), QStringLiteral("已保存：%1").arg(path));
    updateDirty(false);
  });
}

void DeployToolPage::connectMapManager()
{
  // 局部刷新优先：工具的编辑操作会发特定信号，避免整图重建。
  connect(mapManager_, &forklift_nav::MapManager::dataChanged, this, [this]() {
    rebuildBaseMarkers();
    updateFloorCombo();
  });
  connect(mapManager_, &forklift_nav::MapManager::stationPropertyChanged, this,
          [this](int) { rebuildBaseMarkers(); });
  connect(mapManager_, &forklift_nav::MapManager::pathsRemoved, this,
          [this](const std::vector<std::pair<int, int>>&) { rebuildBaseMarkers(); });
  connect(mapManager_, &forklift_nav::MapManager::pathsAdded, this,
          [this](const std::vector<std::pair<int, int>>&) { rebuildBaseMarkers(); });
  connect(mapManager_, &forklift_nav::MapManager::stationsAdded, this,
          [this](const std::vector<int>&) { rebuildBaseMarkers(); });
  connect(mapManager_, &forklift_nav::MapManager::stationMoved, this,
          [this](int id) {
            rebuildBaseMarkers();
            if (propertyPanel_ != nullptr && id == selectedStationId_)
            {
              propertyPanel_->setStation(id);
            }
          });
}

// ---------------------------------------------------------------- 渲染 --

void DeployToolPage::rebuildBaseMarkers()
{
  if (view_ == nullptr || mapManager_ == nullptr)
  {
    return;
  }
  const forklift_nav::MapData* data = mapManager_->getData();
  if (data == nullptr || data->stations.empty())
  {
    view_->setMarkers(buildClearAllMarker());
    return;
  }

  QVector<int> highlighted;
  if (boxSelection_ != nullptr)
  {
    // 框选高亮由 handler 自己发布，这里不重复
  }
  view_->setMarkers(view::MarkerLayer::Base,
                    buildMapDataMarkers(*data, currentFloor_, false, selectedStationId_,
                                        highlighted));
}

void DeployToolPage::refreshSelectionUi()
{
  if (propertyPanel_ != nullptr)
  {
    if (selectedStationId_ >= 0)
    {
      propertyPanel_->setStation(selectedStationId_);
    }
    else
    {
      propertyPanel_->clear();
    }
  }
  if (stationList_ != nullptr)
  {
    stationList_->refresh();
  }
  if (pathList_ != nullptr)
  {
    pathList_->refresh();
  }
}

void DeployToolPage::updateFloorCombo()
{
  if (floorCombo_ == nullptr || mapManager_ == nullptr)
  {
    return;
  }
  const forklift_nav::MapData* data = mapManager_->getData();
  QList<int> floors;
  if (data != nullptr)
  {
    for (const auto& station : data->stations)
    {
      if (!floors.contains(station.floor))
      {
        floors.append(station.floor);
      }
    }
  }
  std::sort(floors.begin(), floors.end());
  if (floors.isEmpty())
  {
    floors.append(1);
  }

  const QSignalBlocker blocker(floorCombo_);
  floorCombo_->clear();
  for (int floor : floors)
  {
    floorCombo_->addItem(QStringLiteral("F%1").arg(floor), floor);
  }
  const int index = floors.indexOf(currentFloor_);
  floorCombo_->setCurrentIndex(index >= 0 ? index : 0);
  if (index < 0)
  {
    currentFloor_ = floors.first();
  }
}

void DeployToolPage::updateDirty(bool dirty)
{
  if (dirty_ == dirty)
  {
    return;
  }
  dirty_ = dirty;
  emit dirtyChanged(dirty_);
  updateStatusbarText();
}

void DeployToolPage::updateStatusbarText()
{
  if (titleLabel_ == nullptr)
  {
    return;
  }
  const QFileInfo info(currentDirectory_);
  const QString name = currentDirectory_.isEmpty() ? QStringLiteral("未打开地图")
                                                  : info.fileName();
  const QString source = isRemoteSource() ? QStringLiteral("车体：%1").arg(remoteDirectory_)
                                          : QStringLiteral("本地");
  titleLabel_->setText(QStringLiteral("%1 · %2 · %3%4")
                           .arg(name, protocolName(), source,
                                dirty_ ? QStringLiteral(" · 未保存") : QString()));
}

void DeployToolPage::log(const QString& level, const QString& text)
{
  emit statusMessage(text);
  if (logWidget_ != nullptr)
  {
    // ELogOperation 的取值对用户不可见，这里统一用 INFO 级别的展示通道。
    logWidget_->log(forklift_nav::ELogOperation::OTHER, level + QStringLiteral(" ") + text);
  }
}

// ---------------------------------------------------------------- 文件 --

void DeployToolPage::chooseDirectory()
{
  QSettings settings;
  const QString last =
      settings.value(QStringLiteral("deployTool/lastDirectory"), QDir::homePath()).toString();
  const QString directory = QFileDialog::getExistingDirectory(
      this, QStringLiteral("打开地图目录（TXT 或 JSON v2）"), last);
  if (directory.isEmpty())
  {
    return;
  }

  QString error;
  if (!openDirectory(directory, &error))
  {
    QMessageBox::warning(this, QStringLiteral("打开失败"), error);
    return;
  }
  settings.setValue(QStringLiteral("deployTool/lastDirectory"), directory);
}

bool DeployToolPage::openDirectory(const QString& directory, QString* error)
{
  if (mapManager_ == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("地图管理器未初始化");
    }
    return false;
  }
  if (!looksLikeTxtMap(directory) && !looksLikeJsonMap(directory))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral(
          "该目录既不像 TXT 地图（缺 initpoints.txt），也不像 JSON v2 地图"
          "（缺 nodes.json / meta.json）");
    }
    return false;
  }
  if (looksLikeJsonMap(directory))
  {
    // JSON v2 的编辑路径在后续版本接入；本轮明确告知而不是"打开成空图"。
    if (error != nullptr)
    {
      *error = QStringLiteral(
          "JSON v2 地图的编辑将在下一步接入；当前请打开 TXT 地图目录"
          "（JSON v2 可先用工具的 TXT→JSON 导出反向准备）");
    }
    return false;
  }

  if (!mapManager_->loadFromDirectory(directory.toStdString()))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("加载失败：%1").arg(directory);
    }
    return false;
  }

  currentDirectory_ = directory;
  selectedStationId_ = -1;
  updateFloorCombo();
  rebuildBaseMarkers();
  refreshSelectionUi();
  updateDirty(false);
  updateStatusbarText();
  return true;
}

bool DeployToolPage::openFromVehicle(view::RemoteVehicleFs* fs, const QString& remoteDir,
                                     QString* error)
{
  if (fs == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("未连接车体");
    }
    return false;
  }

  const QStringList names = fs->list(remoteDir);
  if (names.isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("车体目录为空或不存在：%1").arg(remoteDir);
    }
    return false;
  }

  // 镜像到本地缓存目录：编辑与保存都沿用本地流程，避免两套代码路径。
  const QString cacheRoot = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                            QStringLiteral("/cache/maps");
  const QString localDir = QDir(cacheRoot).filePath(
      QStringLiteral("remote-%1").arg(qHash(remoteDir)));
  QDir().mkpath(localDir);

  remoteHashes_.clear();
  for (const QString& name : names)
  {
    const QString remotePath = remoteDir + QLatin1Char('/') + name;
    QString readError;
    const QByteArray content = fs->read(remotePath, &readError);
    if (!readError.isEmpty())
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("读取 %1 失败：%2").arg(remotePath, readError);
      }
      return false;
    }

    const QString localPath = QDir(localDir).filePath(name);
    QFile local(localPath);
    if (!local.open(QIODevice::WriteOnly))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("写入本地缓存失败：%1").arg(localPath);
      }
      return false;
    }
    local.write(content);
    local.close();
    remoteHashes_.insert(name, QCryptographicHash::hash(content, QCryptographicHash::Sha256));
  }

  remoteDirectory_ = remoteDir;
  remoteFs_ = fs;

  QString openError;
  if (!openDirectory(localDir, &openError))
  {
    // 本地缓存打不开时不要谎报成功
    remoteDirectory_.clear();
    remoteFs_ = nullptr;
    if (error != nullptr)
    {
      *error = QStringLiteral("车体地图下载后无法打开：%1").arg(openError);
    }
    return false;
  }

  log(QStringLiteral("INFO"),
      QStringLiteral("已从车体加载 %1（%2 个文件）").arg(remoteDir).arg(names.size()));
  updateStatusbarText();
  return true;
}

bool DeployToolPage::save(QString* error)
{
  if (mapManager_ == nullptr || currentDirectory_.isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("没有打开的地图目录");
    }
    return false;
  }
  if (!mapManager_->saveToDirectory(currentDirectory_.toStdString()))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("写入失败：%1").arg(currentDirectory_);
    }
    return false;
  }

  // 来自车体的地图：保存后同步写回（带冲突检测）
  if (!remoteDirectory_.isEmpty() && remoteFs_ != nullptr)
  {
    QString pushError;
    if (!pushToVehicle(&pushError))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("本地已保存，但写回车体失败：%1").arg(pushError);
      }
      return false;
    }
  }

  updateDirty(false);
  return true;
}

bool DeployToolPage::pushToVehicle(QString* error)
{
  if (remoteFs_ == nullptr || remoteDirectory_.isEmpty())
  {
    return true;
  }

  const QDir local(currentDirectory_);
  for (const QString& name : local.entryList(QDir::Files))
  {
    QFile file(local.filePath(name));
    if (!file.open(QIODevice::ReadOnly))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("读取本地文件失败：%1").arg(name);
      }
      return false;
    }
    const QByteArray content = file.readAll();
    const QByteArray localHash = QCryptographicHash::hash(content, QCryptographicHash::Sha256);
    const QByteArray knownHash = remoteHashes_.value(name);

    // 内容没变就不上传，省带宽也避免无谓备份
    if (!knownHash.isEmpty() && knownHash == localHash)
    {
      continue;
    }

    const QString remotePath = remoteDirectory_ + QLatin1Char('/') + name;
    QString writeError;
    if (!remoteFs_->writeAtomically(remotePath, content, knownHash, &writeError))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("%1：%2").arg(name, writeError);
      }
      return false;
    }
    remoteHashes_.insert(name, localHash);
  }
  return true;
}

bool DeployToolPage::saveAs(const QString& directory, QString* error)
{
  if (mapManager_ == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("地图管理器未初始化");
    }
    return false;
  }
  if (!mapManager_->saveToDirectory(directory.toStdString()))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("写入失败：%1").arg(directory);
    }
    return false;
  }
  currentDirectory_ = directory;
  updateDirty(false);
  updateStatusbarText();
  return true;
}

void DeployToolPage::saveAsDialog()
{
  QSettings settings;
  const QString last = settings.value(QStringLiteral("deployTool/lastSaveDirectory"),
                                      currentDirectory_.isEmpty() ? QDir::homePath()
                                                                  : currentDirectory_)
                           .toString();
  const QString directory =
      QFileDialog::getExistingDirectory(this, QStringLiteral("另存为地图目录"), last);
  if (directory.isEmpty())
  {
    return;
  }
  QString error;
  if (!saveAs(directory, &error))
  {
    QMessageBox::warning(this, QStringLiteral("另存为失败"), error);
    return;
  }
  settings.setValue(QStringLiteral("deployTool/lastSaveDirectory"), directory);
}

bool DeployToolPage::isDirty() const
{
  return dirty_;
}

QString DeployToolPage::protocolName() const
{
  if (currentDirectory_.isEmpty())
  {
    return protocolLabel(Protocol::None);
  }
  return protocolLabel(looksLikeJsonMap(currentDirectory_) ? Protocol::JsonV2 : Protocol::Txt);
}

// ---------------------------------------------------------------- 交互 --

void DeployToolPage::onStationSelected(int stationId)
{
  selectedStationId_ = stationId;
  refreshSelectionUi();
  rebuildBaseMarkers();
  if (view_ != nullptr && mapManager_ != nullptr)
  {
    const forklift_nav::Station* station =
        mapManager_->getData() != nullptr ? mapManager_->getData()->getStation(stationId) : nullptr;
    if (station != nullptr)
    {
      view_->focusOnPoint(station->pose.position.x, station->pose.position.y);
    }
  }
}

void DeployToolPage::onFloorChanged(int index)
{
  if (floorCombo_ == nullptr || index < 0)
  {
    return;
  }
  currentFloor_ = floorCombo_->itemData(index).toInt();
  if (boxSelection_ != nullptr)
  {
    boxSelection_->setCurrentFloor(currentFloor_);
  }
  if (curvePanel_ != nullptr)
  {
    curvePanel_->setCurrentFloor(currentFloor_);
  }
  rebuildBaseMarkers();
}

void DeployToolPage::onViewTypeChanged(int index)
{
  if (view_ == nullptr || viewCombo_ == nullptr || index < 0)
  {
    return;
  }
  view_->setViewType(viewCombo_->itemData(index).toString());
}

void DeployToolPage::onStationToolToggled(bool on)
{
  manualAddStationMode_ = on;
  if (on)
  {
    for (QToolButton* other : {pathToolBtn_, curveToolBtn_, measureToolBtn_})
    {
      if (other != nullptr && other->isChecked())
      {
        other->setChecked(false);
      }
    }
    log(QStringLiteral("INFO"), QStringLiteral("点击画布放置站点（Esc 取消）"));
  }
}

void DeployToolPage::onPathToolToggled(bool on)
{
  if (on)
  {
    for (QToolButton* other : {stationToolBtn_, curveToolBtn_, measureToolBtn_})
    {
      if (other != nullptr && other->isChecked())
      {
        other->setChecked(false);
      }
    }
    log(QStringLiteral("INFO"), QStringLiteral("路径模式：先选起点站点，再选终点"));
  }
}

void DeployToolPage::onCurveToolToggled(bool on)
{
  if (on)
  {
    for (QToolButton* other : {stationToolBtn_, pathToolBtn_, measureToolBtn_})
    {
      if (other != nullptr && other->isChecked())
      {
        other->setChecked(false);
      }
    }
    if (curvePanel_ != nullptr)
    {
      curvePanel_->setCurrentFloor(currentFloor_);
      curvePanel_->showPanel();
    }
    if (curveControl_ != nullptr)
    {
      curveControl_->activate();
    }
    if (view_ != nullptr)
    {
      view_->setCurveControlModeActive(true);
    }
  }
  else
  {
    if (curveControl_ != nullptr)
    {
      curveControl_->deactivate();
    }
    if (curvePanel_ != nullptr)
    {
      curvePanel_->hidePanel();
    }
    if (view_ != nullptr)
    {
      view_->setCurveControlModeActive(false);
    }
  }
}

void DeployToolPage::onMeasureToggled(bool on)
{
  if (ruler_ == nullptr)
  {
    return;
  }
  if (on)
  {
    for (QToolButton* other : {stationToolBtn_, pathToolBtn_, curveToolBtn_})
    {
      if (other != nullptr && other->isChecked())
      {
        other->setChecked(false);
      }
    }
    ruler_->start();
    if (view_ != nullptr)
    {
      view_->setMeasureModeActive(true);
    }
  }
  else
  {
    ruler_->finish();
    if (view_ != nullptr)
    {
      view_->setMeasureModeActive(false);
    }
  }
}

void DeployToolPage::onSearchRequested()
{
  if (mapManager_ == nullptr)
  {
    return;
  }
  bool ok = false;
  const QString keyword = QInputDialog::getText(this, QStringLiteral("搜索站点"),
                                                QStringLiteral("站点名或 ID"), QLineEdit::Normal,
                                                QString(), &ok);
  if (!ok || keyword.trimmed().isEmpty())
  {
    return;
  }

  const forklift_nav::MapData* data = mapManager_->getData();
  if (data == nullptr)
  {
    return;
  }
  bool numeric = false;
  const int wantedId = keyword.trimmed().toInt(&numeric);
  for (const auto& station : data->stations)
  {
    const bool idMatch = numeric && station.id == wantedId;
    const bool nameMatch =
        !station.name.empty() &&
        QString::fromStdString(station.name).contains(keyword.trimmed(), Qt::CaseInsensitive);
    if (idMatch || nameMatch)
    {
      onStationSelected(station.id);
      log(QStringLiteral("INFO"), QStringLiteral("找到站点 #%1").arg(station.id));
      return;
    }
  }
  log(QStringLiteral("WARN"), QStringLiteral("未找到匹配的站点：%1").arg(keyword));
}

void DeployToolPage::onUndo()
{
  if (undoRedo_ != nullptr)
  {
    undoRedo_->onUndoTriggered();
  }
  else if (operationManager_ != nullptr)
  {
    operationManager_->undo();
  }
  rebuildBaseMarkers();
  refreshSelectionUi();
}

void DeployToolPage::onRedo()
{
  if (undoRedo_ != nullptr)
  {
    undoRedo_->onRedoTriggered();
  }
  else if (operationManager_ != nullptr)
  {
    operationManager_->redo();
  }
  rebuildBaseMarkers();
  refreshSelectionUi();
}

void DeployToolPage::onDeleteSelection()
{
  if (boxSelection_ == nullptr || mapManager_ == nullptr)
  {
    return;
  }
  const auto ids = boxSelection_->getSelectedStationIds();
  if (ids.empty())
  {
    return;
  }
  for (int id : ids)
  {
    mapManager_->deleteStation(id);
  }
  mapManager_->notifyDataChanged();
  boxSelection_->clearSelection();
  selectedStationId_ = -1;
  rebuildBaseMarkers();
  refreshSelectionUi();
  log(QStringLiteral("INFO"), QStringLiteral("删除 %1 个站点").arg(ids.size()));
}

void DeployToolPage::onCancelCurrentTool()
{
  manualAddStationMode_ = false;
  for (QToolButton* button : {stationToolBtn_, pathToolBtn_, curveToolBtn_, measureToolBtn_})
  {
    if (button != nullptr && button->isChecked())
    {
      button->setChecked(false);
    }
  }
  if (boxSelection_ != nullptr)
  {
    boxSelection_->clearSelection();
  }
  if (view_ != nullptr)
  {
    view_->cancelBoxSelection();
  }
  rebuildBaseMarkers();
}

void DeployToolPage::setVehiclePose(double x, double y, double yawRadians)
{
  vehicleX_ = x;
  vehicleY_ = y;
  vehicleYaw_ = yawRadians;
  vehiclePoseVisible_ = true;

  if (view_ == nullptr)
  {
    return;
  }

  // 车体图标放在叠加层：与底图/临时图元互不干扰。
  QVector<view::MapMarker> markers;
  const view::Rgba color{0.2f, 0.75f, 1.0f, 1.0f};

  view::MapMarker body;
  body.ns = QStringLiteral("ant_ui_vehicle");
  body.id = 1;
  body.shape = view::MarkerShape::Sphere;
  body.action = view::MarkerAction::Add;
  body.position = QVector3D(static_cast<float>(x), static_cast<float>(y), 0.25f);
  body.scale = QVector3D(1.0f, 1.0f, 0.6f);
  body.color = color;
  markers.append(body);

  view::MapMarker heading;
  heading.ns = QStringLiteral("ant_ui_vehicle");
  heading.id = 2;
  heading.shape = view::MarkerShape::Arrow;
  heading.action = view::MarkerAction::Add;
  heading.points = {QVector3D(static_cast<float>(x), static_cast<float>(y), 0.3f),
                    QVector3D(static_cast<float>(x + 1.5 * std::cos(yawRadians)),
                              static_cast<float>(y + 1.5 * std::sin(yawRadians)), 0.3f)};
  heading.scale = QVector3D(0.12f, 0.25f, 0.35f);
  heading.color = color;
  markers.append(heading);

  view_->setMarkers(view::MarkerLayer::Overlay, markers);
  view_->update();
}

// ------------------------------------------------- IContextMenuCallback --

void DeployToolPage::onContextMenuDataChanged()
{
  rebuildBaseMarkers();
  refreshSelectionUi();
  updateDirty(true);
}

void DeployToolPage::onContextMenuStationDeleted(int stationId)
{
  if (selectedStationId_ == stationId)
  {
    selectedStationId_ = -1;
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuStationsDeleted(const std::vector<int>& stationIds)
{
  for (int id : stationIds)
  {
    if (selectedStationId_ == id)
    {
      selectedStationId_ = -1;
    }
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuBoxSelectionCleared()
{
  if (boxSelection_ != nullptr)
  {
    boxSelection_->clearSelection();
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuShowPoseEditDialog(int stationId)
{
  if (dialogs_ != nullptr)
  {
    dialogs_->showPoseEditDialog(this, stationId);
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuShowFloorEditDialog(int stationId)
{
  if (dialogs_ != nullptr)
  {
    dialogs_->showFloorEditDialog(this, stationId);
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuShowMultiFloorEditDialog(const std::vector<int>& stationIds)
{
  Q_UNUSED(stationIds);
  log(QStringLiteral("INFO"), QStringLiteral("多选改楼层：请逐个编辑（批量对话框待接入）"));
}

void DeployToolPage::onContextMenuShowSelectivePathTypeDialog(
    const std::vector<std::pair<int, int>>& paths)
{
  Q_UNUSED(paths);
  log(QStringLiteral("INFO"), QStringLiteral("批量改路径属性：待接入"));
}

void DeployToolPage::onContextMenuShowChargeConfigDialog(int stationId)
{
  if (dialogs_ != nullptr)
  {
    dialogs_->showChargeConfigDialog(this, stationId);
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuShowDetectConfigDialog(int stationId)
{
  if (dialogs_ != nullptr)
  {
    dialogs_->showDetectConfigDialog(this, stationId);
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuShowConnectConfigDialog(int stationId)
{
  if (dialogs_ != nullptr)
  {
    dialogs_->showConnectConfigDialog(this, stationId);
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuShowStopConfigDialog(int stationId)
{
  if (dialogs_ != nullptr)
  {
    dialogs_->showStopConfigDialog(this, stationId);
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuShowWaitConfigDialog(int stationId)
{
  if (dialogs_ != nullptr)
  {
    dialogs_->showWaitConfigDialog(this, stationId);
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuShowCarportConfigDialog(int stationId)
{
  if (dialogs_ != nullptr)
  {
    dialogs_->showCarportConfigDialog(this, stationId);
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuShowMultiCarportConfigDialog(
    const std::vector<int>& stationIds, bool modify)
{
  if (dialogs_ != nullptr)
  {
    dialogs_->showMultiCarportConfigDialog(this, stationIds, modify);
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuRemoveMultiCarportAttribute(
    const std::vector<int>& stationIds)
{
  if (mapManager_ == nullptr)
  {
    return;
  }
  for (int id : stationIds)
  {
    mapManager_->removeCarport(id);
  }
  mapManager_->notifyDataChanged();
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuShowNewRegionAndAddDialog(int stationId)
{
  if (dialogs_ != nullptr)
  {
    dialogs_->showNewRegionAndAddDialog(this, stationId);
  }
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuShowMultiNewRegionAndAddDialog(
    const std::vector<int>& stationIds)
{
  Q_UNUSED(stationIds);
  log(QStringLiteral("INFO"), QStringLiteral("批量新建区域：待接入"));
}

void DeployToolPage::onContextMenuShowSelectiveStationDeleteDialog(
    const std::vector<int>& stationIds)
{
  if (mapManager_ == nullptr)
  {
    return;
  }
  for (int id : stationIds)
  {
    mapManager_->deleteStation(id);
  }
  mapManager_->notifyDataChanged();
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuShowSelectivePathDeleteDialog(
    const std::vector<std::pair<int, int>>& paths)
{
  onContextMenuDeletePaths(paths);
}

void DeployToolPage::onContextMenuReeditCurvePath(const std::vector<int>& stationIds)
{
  if (curvePanel_ == nullptr)
  {
    return;
  }
  curvePanel_->setEditStationSequence(stationIds);
  if (curveToolBtn_ != nullptr)
  {
    curveToolBtn_->setChecked(true);
  }
}

void DeployToolPage::onContextMenuLogOperation(const QString& description, int stationId,
                                               int relatedId)
{
  Q_UNUSED(stationId);
  Q_UNUSED(relatedId);
  log(QStringLiteral("INFO"), description);
}

void DeployToolPage::onContextMenuDeleteStations(const std::vector<int>& stationIds)
{
  onContextMenuShowSelectiveStationDeleteDialog(stationIds);
}

void DeployToolPage::onContextMenuDeletePaths(
    const std::vector<std::pair<int, int>>& paths)
{
  if (mapManager_ == nullptr)
  {
    return;
  }
  for (const auto& path : paths)
  {
    mapManager_->removePath(path.first, path.second);
  }
  mapManager_->notifyDataChanged();
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuRemoveStationsFromRegion(
    const std::vector<int>& stationIds, int regionId, const std::string& regionName)
{
  if (mapManager_ == nullptr)
  {
    return;
  }
  for (int id : stationIds)
  {
    mapManager_->removeRegion(id, regionId);
  }
  mapManager_->notifyDataChanged();
  log(QStringLiteral("INFO"),
      QStringLiteral("从区域 %1 移除 %2 个站点")
          .arg(QString::fromStdString(regionName))
          .arg(stationIds.size()));
  onContextMenuDataChanged();
}

void DeployToolPage::onContextMenuAddStationsToRegion(const std::vector<int>& stationIds,
                                                      int regionId,
                                                      const std::string& regionName)
{
  if (mapManager_ == nullptr)
  {
    return;
  }
  for (int id : stationIds)
  {
    mapManager_->addRegion(id, regionId, regionName, forklift_nav::ERegionType::NODE);
  }
  mapManager_->notifyDataChanged();
  log(QStringLiteral("INFO"),
      QStringLiteral("加入区域 %1 的站点数 %2")
          .arg(QString::fromStdString(regionName))
          .arg(stationIds.size()));
  onContextMenuDataChanged();
}

}  // namespace tool
}  // namespace ant_ui
