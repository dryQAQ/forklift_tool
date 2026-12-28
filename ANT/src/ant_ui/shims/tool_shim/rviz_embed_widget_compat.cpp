/**
 * @file rviz_embed_widget_compat.cpp
 * @brief 工具画布替身的实现：内部托管 ant_ui 的 GlMapView
 *
 * 方法全部转发；视图信号原样转发回工具侧（签名与 rviz 版本一致）。
 */
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QVBoxLayout>
#include <QVector3D>

#include <algorithm>
#include <cmath>
#include <utility>

#include "ant_ui/storage/config_store.h"
#include "ant_ui/view/gl_map_view.h"
#include "ant_ui/view/map_view.h"
#include "ant_ui/view/point_cloud.h"

#include "forklift_nav_deploy/ui/vehicle_model_selector.h"

namespace forklift_nav
{
namespace
{

/**
 * @brief 读抽稀系数：display.json → ConfigStore（QSettings 可覆盖），默认 5。
 *
 * 只用于“导入”来源；外部点云帧有单帧上限，逐帧再抽稀会让画面抖动。
 */
int pointCloudDecimationFactor()
{
  bool ok = false;
  const int value =
      ant_ui::view::ConfigStore::value(QStringLiteral("pointcloud_decimation"),
                                       QStringLiteral("5"))
          .toInt(&ok);
  if (!ok)
  {
    return 5;
  }
  return std::clamp(value, 1, 64);
}

/** @brief 把相机对准点云包围盒：四周留 5%，且每轴至少 2 m。 */
void focusOnCloud(ant_ui::view::IMapView* view, const ant_ui::view::PointCloud& cloud)
{
  if (view == nullptr || cloud.isEmpty())
  {
    return;
  }
  QVector3D low;
  QVector3D high;
  cloud.bounds(&low, &high);
  if (!std::isfinite(low.x()) || !std::isfinite(high.x()))
  {
    return;
  }

  double minX = low.x();
  double maxX = high.x();
  double minY = low.y();
  double maxY = high.y();

  const double padX = (maxX - minX) * 0.05;
  const double padY = (maxY - minY) * 0.05;
  minX -= padX;
  maxX += padX;
  minY -= padY;
  maxY += padY;

  // 单点/一面墙这类退化包围盒：撑到 2 m，避免 focusOnRegion 把比例放到极端。
  if (maxX - minX < 2.0)
  {
    const double center = (minX + maxX) * 0.5;
    minX = center - 1.0;
    maxX = center + 1.0;
  }
  if (maxY - minY < 2.0)
  {
    const double center = (minY + maxY) * 0.5;
    minY = center - 1.0;
    maxY = center + 1.0;
  }

  view->focusOnRegion(minX, minY, maxX, maxY);
}

}  // namespace

RvizEmbedWidget::RvizEmbedWidget(QWidget* parent, const QString& package_relative_config,
                                 const QString& marker_topic, TfDisplayMode tf_display_mode)
    : QWidget(parent), marker_topic_(marker_topic), tf_display_mode_(tf_display_mode)
{
  Q_UNUSED(package_relative_config);
  setObjectName(QStringLiteral("RvizEmbedWidget"));

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  auto* glView = new ant_ui::view::GlMapView(this);
  // 工具编辑器自己负责框选/拖动/标尺，因此视图层的内建编辑模式保持关闭，
  // 避免两套框选同时生效。
  glView->setEditModeActive(false);
  view_ = glView;
  layout->addWidget(glView);

  current_view_type_ = QStringLiteral("rviz/TopDownOrtho");
  connectView();

  // 楼层变化 → 重新挑选该楼层的导入点云并推给画布。
  // 工具切楼层时会调 PointCloudManager::setCurrentFloor()，替身此前只记数值、
  // 没有任何消费者，于是"切了楼层但点云还是原来那份"。
  connect(&PointCloudManager::instance(), &PointCloudManager::currentFloorChanged, this,
          [this](int) { applyPointCloudSelection(); });

  // Tab 必须在这里拦：Qt 的 QWidget::event() 会先把它用于焦点切换，
  // GlMapView::keyPressEvent 永远收不到。工具的 eventFilter（rviz 版）也是
  // 在渲染面板上截获并直接 emit keyPressedSignal，这里保持同一语义。
  glView->installEventFilter(this);
}

bool RvizEmbedWidget::eventFilter(QObject* watched, QEvent* event)
{
  if (event->type() == QEvent::KeyPress)
  {
    auto* keyEvent = static_cast<QKeyEvent*>(event);
    if (keyEvent->key() == Qt::Key_Tab || keyEvent->key() == Qt::Key_Backtab)
    {
      // 转发给工具（选中 ≥2 个站点时 Tab = 快速建立直线路径），
      // 并吃掉事件，避免焦点跳到别的控件。
      emit keyPressedSignal(keyEvent->key(), keyEvent->modifiers());
      keyEvent->accept();
      return true;
    }
  }
  return QWidget::eventFilter(watched, event);
}

RvizEmbedWidget::~RvizEmbedWidget() = default;

void RvizEmbedWidget::setMapView(ant_ui::view::IMapView* view)
{
  if (view_ == view)
  {
    return;
  }
  view_ = view;
  connectView();
}

void RvizEmbedWidget::connectView()
{
  auto* glView = qobject_cast<ant_ui::view::GlMapView*>(view_);
  if (glView == nullptr)
  {
    return;
  }

  connect(glView, &ant_ui::view::IMapView::mousePressedSignal, this,
          [this](QMouseEvent* event) { emit mousePressedSignal(event); });
  connect(glView, &ant_ui::view::IMapView::mouseReleasedSignal, this,
          [this](QMouseEvent* event) { emit mouseReleasedSignal(event); });
  connect(glView, &ant_ui::view::IMapView::mouseMovedSignal, this,
          [this](QMouseEvent* event) { emit mouseMovedSignal(event); });
  connect(glView, &ant_ui::view::IMapView::worldMouseMovedSignal, this,
          [this](const QPointF& world) { emit worldMouseMovedSignal(world); });
  connect(glView, &ant_ui::view::IMapView::keyPressedSignal, this,
          [this](int key, Qt::KeyboardModifiers modifiers) {
            emit keyPressedSignal(key, modifiers);
          });
  connect(glView, &ant_ui::view::IMapView::keyReleasedSignal, this,
          [this](int key, Qt::KeyboardModifiers modifiers) {
            emit keyReleasedSignal(key, modifiers);
          });
  connect(glView, &ant_ui::view::IMapView::leftClickSignal, this,
          [this](const QPointF& world) { emit leftClickSignal(world); });
  connect(glView, &ant_ui::view::IMapView::ctrlClickSignal, this,
          [this](const QPointF& world, const QPoint& screen) {
            emit ctrlClickSignal(world, screen);
          });
  // 工具约定：第二个参数是**全局**坐标（它自己直接用 menu.exec(globalPos)）。
  // GlMapView 通过 contextMenuEvent 给出 Qt 的 globalPos，是唯一无误差来源；
  // 不用 IMapView::rightClickSignal（那里是控件局部坐标，语义不同）。
  connect(glView, &ant_ui::view::IMapView::contextMenuRequested, this,
          [this](const QPointF& world, const QPoint& globalPos) {
            if (!edit_mode_active_ || display_only_)
            {
              return;
            }
            emit rightClickSignal(world, globalPos);
          });
  connect(glView, &ant_ui::view::IMapView::boxSelectStarted, this,
          [this](const QPoint& screen) { emit boxSelectStarted(screen); });
  connect(glView, &ant_ui::view::IMapView::boxSelectUpdated, this,
          [this](const QPoint& screen) { emit boxSelectUpdated(screen); });
  connect(glView, &ant_ui::view::IMapView::boxSelectFinished, this,
          [this](const std::vector<int>& ids) { emit boxSelectFinished(ids); });
  connect(glView, &ant_ui::view::IMapView::boxSelectCanceled, this,
          [this]() { emit boxSelectCanceled(); });
  connect(glView, &ant_ui::view::IMapView::curveControlPointClicked, this,
          [this](const QPointF& world, bool withCtrl) {
            emit curveControlPointClicked(world, withCtrl);
          });
  connect(glView, &ant_ui::view::IMapView::curveControlMouseMoved, this,
          [this](const QPoint& screen) { emit curveControlMouseMoved(screen); });
  connect(glView, &ant_ui::view::IMapView::curveControlDragEnded, this,
          [this]() { emit curveControlDragEnded(); });
  connect(glView, &ant_ui::view::IMapView::cameraChanged, this,
          [this]() { emit cameraChanged(); });
}

void RvizEmbedWidget::setDisplayOnly(bool display_only)
{
  display_only_ = display_only;
  if (view_ != nullptr)
  {
    view_->setDisplayOnly(display_only);
  }
}

void RvizEmbedWidget::setEditModeActive(bool active)
{
  edit_mode_active_ = active;
  if (view_ != nullptr)
  {
    view_->setEditModeActive(active);
  }
}

bool RvizEmbedWidget::isEditModeActive() const
{
  return view_ != nullptr ? view_->isEditModeActive() : edit_mode_active_;
}

void RvizEmbedWidget::setCurveControlModeActive(bool active)
{
  curve_control_mode_active_ = active;
  if (view_ != nullptr)
  {
    view_->setCurveControlModeActive(active);
  }
}

bool RvizEmbedWidget::isCurveControlModeActive() const
{
  return view_ != nullptr ? view_->isCurveControlModeActive() : curve_control_mode_active_;
}

void RvizEmbedWidget::setCurveControlDragActive(bool active)
{
  curve_control_drag_active_ = active;
  if (view_ != nullptr)
  {
    view_->setCurveControlDragActive(active);
  }
}

bool RvizEmbedWidget::isCurveControlDragActive() const
{
  return view_ != nullptr ? view_->isCurveControlDragActive() : curve_control_drag_active_;
}

void RvizEmbedWidget::setMeasureModeActive(bool active)
{
  measure_mode_active_ = active;
  if (view_ != nullptr)
  {
    view_->setMeasureModeActive(active);
  }
}

bool RvizEmbedWidget::isMeasureModeActive() const
{
  return view_ != nullptr ? view_->isMeasureModeActive() : measure_mode_active_;
}

void RvizEmbedWidget::setRenderingActive(bool active)
{
  if (view_ != nullptr)
  {
    view_->setRenderingActive(active);
  }
}

void RvizEmbedWidget::resetInteractionState()
{
  if (view_ != nullptr)
  {
    view_->resetInteractionState();
  }
}

void RvizEmbedWidget::cancelBoxSelection()
{
  if (view_ != nullptr)
  {
    view_->cancelBoxSelection();
  }
}

QPointF RvizEmbedWidget::screenToWorld(const QPoint& screenPos)
{
  return view_ != nullptr ? view_->screenToWorld(screenPos) : QPointF();
}

QPolygonF RvizEmbedWidget::screenRectToMap(const QPoint& start, const QPoint& end) const
{
  return view_ != nullptr ? view_->screenRectToMap(start, end) : QPolygonF();
}

void RvizEmbedWidget::focusOnPoint(const geometry_msgs::Point& point)
{
  if (view_ != nullptr)
  {
    view_->focusOnPoint(point.x, point.y);
  }
}

void RvizEmbedWidget::focusOnPointAtScale(const geometry_msgs::Point& point,
                                          double pixelsPerMeter)
{
  if (view_ != nullptr)
  {
    view_->focusOnPointAtScale(point.x, point.y, pixelsPerMeter);
  }
}

void RvizEmbedWidget::focusOnRegion(double minX, double minY, double maxX, double maxY)
{
  if (view_ != nullptr)
  {
    view_->focusOnRegion(minX, minY, maxX, maxY);
  }
}

geometry_msgs::Point RvizEmbedWidget::getViewCenter() const
{
  geometry_msgs::Point point;
  if (view_ != nullptr)
  {
    const QPointF center = view_->viewCenter();
    point.x = center.x();
    point.y = center.y();
    point.z = 0.0;
  }
  return point;
}

void RvizEmbedWidget::resetViewOrientation()
{
  if (view_ != nullptr)
  {
    view_->resetViewOrientation();
  }
}

void RvizEmbedWidget::focusRenderPanel()
{
  if (view_ != nullptr)
  {
    view_->focusRenderPanel();
  }
}

void RvizEmbedWidget::forceRefresh()
{
  if (view_ != nullptr)
  {
    view_->forceRefresh();
  }
}

void RvizEmbedWidget::setViewType(const QString& viewType)
{
  current_view_type_ = viewType;
  if (view_ != nullptr)
  {
    view_->setViewType(viewType);
  }
}

QString RvizEmbedWidget::getCurrentViewType() const
{
  return view_ != nullptr ? view_->viewType() : current_view_type_;
}

void RvizEmbedWidget::toggleView()
{
  if (view_ != nullptr)
  {
    view_->toggleView();
    current_view_type_ = view_->viewType();
  }
}

void RvizEmbedWidget::setPointCloudDisplayMode(PointCloudDisplayMode mode,
                                               bool importedDataAvailable)
{
  pointcloud_display_mode_ = mode;
  // importedDataAvailable 是旧接口的入参：现在"导入来源是否可见"由**当前楼层**
  // 是否真有数据决定（替身内部按楼层存），这里不再用它覆盖，否则切楼层后会
  // 按"任意楼层有数据"误判。保留参数只为兼容调用点。
  Q_UNUSED(importedDataAvailable);
  applyPointCloudSelection();
}

void RvizEmbedWidget::applyPointCloudSelection()
{
  if (view_ == nullptr)
  {
    return;
  }
  // 先按当前楼层挑出导入点云与当前楼层栅格图。PNG+JSON 导入只有图片、没有
  // 点云点数据，图片本身也必须算“导入来源可用”，否则 Auto 会切到外部并把图藏掉。
  const int floor = PointCloudManager::instance().currentFloor();
  const ant_ui::view::PointCloudFloorSelection available =
      ant_ui::view::selectPointCloudsForFloor(imported_by_floor_, external_cloud_.get(), floor);

  QVector<ant_ui::view::MapImageLayer> images;
  const auto imageIt =
      imported_images_by_floor_.constFind(importedImageStoredFloor(floor));
  if (imageIt != imported_images_by_floor_.constEnd())
  {
    for (const ant_ui::view::MapImageLayer& layer : imageIt.value())
    {
      if (layer.isValid())
      {
        images.push_back(layer);
      }
    }
  }

  // Auto 用“本层是否有导入点云或图片”来判断：本层没有、别的楼层有时，
  // 不该让该层变成"什么都不显示"。
  const bool importedAvailable = available.imported != nullptr || !images.isEmpty();
  const PointCloudDisplaySelection selection =
      resolvePointCloudDisplayMode(pointcloud_display_mode_, importedAvailable);

  const bool hasExternal = selection.external && available.external != nullptr;
  const bool hasImported = selection.imported && importedAvailable;
  if (!hasImported)
  {
    images.clear();
  }
  const bool useImage = !images.isEmpty();
  if (useImage)
  {
    view_->setImageLayers(images);
  }
  else
  {
    view_->clearImageLayers();
  }

  // 只有一个来源时直接交给视图，不拼 merged：百万级点云能省掉一次整份拷贝。
  if (hasExternal && !hasImported)
  {
    view_->setPointCloud(*available.external);
    return;
  }
  if (hasImported && !hasExternal)
  {
    // 有栅格图时不再画导入点云；图片就是这一路的显示结果。
    view_->setPointCloud(useImage ? ant_ui::view::PointCloud{}
                                  : (available.imported != nullptr
                                         ? *available.imported
                                         : ant_ui::view::PointCloud{}));
    return;
  }
  if (!hasExternal && !hasImported)
  {
    // 该楼层没有可见点云/图片：清空点云与图片图层。**只清这两个**，
    // Marker 图层不受影响——地图与点云是两个独立图层。
    view_->setPointCloud(ant_ui::view::PointCloud{});
    return;
  }

  if (useImage)
  {
    // 「同时」模式：栅格图 + 外部实时点云。
    view_->setPointCloud(*available.external);
  }
  else
  {
    view_->setPointCloud(
        ant_ui::view::mergePointClouds(*available.external, *available.imported));
  }
}

void RvizEmbedWidget::setExternalPointCloud(const ant_ui::view::PointCloud& cloud)
{
  external_cloud_.reset(new ant_ui::view::PointCloud(cloud));
  external_available_ = !cloud.isEmpty();
  external_bounds_ = external_available_ ? ant_ui::view::pointCloudXyBounds(cloud)
                                         : ant_ui::view::XyBounds();
  external_summary_ = external_available_
                          ? QStringLiteral("vehicle:%1 点").arg(cloud.size())
                          : QString();
  applyPointCloudSelection();
}

bool RvizEmbedWidget::externalPointCloudDisplayEnabled() const
{
  // 与 applyPointCloudSelection 同一口径：Auto 只有在"本层没有导入点云/图片"时才选外部。
  const int floor = PointCloudManager::instance().currentFloor();
  return resolvePointCloudDisplayMode(pointcloud_display_mode_,
                                      importedVisualAvailableForFloor(floor))
      .external;
}

bool RvizEmbedWidget::importedPointCloudDisplayEnabled() const
{
  // 与 applyPointCloudSelection 同一口径：用**当前楼层**是否存在导入点云/图片判断，
  // 否则「自动」在"别的楼层有数据"时会选中导入、当前楼层却空着。
  const int floor = PointCloudManager::instance().currentFloor();
  return resolvePointCloudDisplayMode(pointcloud_display_mode_,
                                      importedVisualAvailableForFloor(floor))
      .imported;
}

bool RvizEmbedWidget::importedPointCloudAvailableForFloor(int floor) const
{
  const ant_ui::view::PointCloudFloorSelection available =
      ant_ui::view::selectPointCloudsForFloor(imported_by_floor_, nullptr, floor);
  return available.imported != nullptr;
}

bool RvizEmbedWidget::importedVisualAvailableForFloor(int floor) const
{
  return importedPointCloudAvailableForFloor(floor) || hasImportedPointCloudImage(floor);
}

QList<int> RvizEmbedWidget::importedPointCloudFloors() const
{
  return imported_by_floor_.keys();
}

void RvizEmbedWidget::setImportedPointCloud(
    const ant_ui::view::PointCloud& cloud, int floor,
    const ant_ui::view::PointCloudDisplayTransform& transform)
{
  ant_ui::view::PointCloud copy = cloud;
  setImportedPointCloud(std::move(copy), floor, transform);
}

void RvizEmbedWidget::setImportedPointCloud(
    ant_ui::view::PointCloud&& cloud, int floor,
    ant_ui::view::PointCloudDisplayTransform transform)
{
  const int factor = pointCloudDecimationFactor();
  // 边界必须用抽稀前的完整点云计算：按固定步长抽稀可能正好跳过极值点，
  // 用抽稀后的点云求 min/max 会把整幅导出边界缩小（现场“效果太差”的根因）。
  const ant_ui::view::XyBounds fullBounds = ant_ui::view::pointCloudXyBounds(cloud);
  ant_ui::view::PointCloud raw;
  if (factor > 1)
  {
    // 显示仍按 pointcloud_decimation 抽稀；导出必须用抽稀前完整点云，
    // 否则 0.05 m/px 的栅格会出现大量空洞。多留一份只在导入时发生。
    imported_full_by_floor_.insert(floor, cloud);
    raw = ant_ui::view::decimate(cloud, factor);
  }
  else
  {
    imported_full_by_floor_.remove(floor);
    raw = std::move(cloud);
  }

  // 同楼层重复导入 = 替换该层；**不动其他楼层**。这是"F1/F2 各导一份、
  // 来回切换都不丢"的关键。空点云 = 清掉该层。
  if (raw.isEmpty())
  {
    clearImportedPointCloud(floor);
    return;
  }

  // 新数据 = 新栅格：旧图立即失效（页面随后重新生成），生成完成前回退显示点云。
  imported_images_by_floor_.remove(floor);
  emit importedPointCloudImagesChanged(floor);

  // 原始点云与它的范围只在这里算一次；之后手动平移/旋转只重建显示云。
  imported_raw_bounds_by_floor_.insert(floor, fullBounds);
  imported_raw_by_floor_.insert(floor, std::move(raw));
  imported_transform_by_floor_.insert(floor, transform);
  rebuildImportedPointCloudDisplay(floor);

  // 导入后按当前模式与当前楼层刷新一次显示（Auto 会切到"导入"）。
  applyPointCloudSelection();

  // 只有"这份数据就是当前显示的导入点云"时才移动相机：
  // 导入其他楼层的数据不应该把视角拉走。相机对准的是**显示云**（已变换）。
  const ant_ui::view::PointCloudFloorSelection selected =
      ant_ui::view::selectPointCloudsForFloor(imported_by_floor_, nullptr,
                                              PointCloudManager::instance().currentFloor());
  if (selected.imported != nullptr)
  {
    focusOnCloud(view_, *selected.imported);
  }
}

int RvizEmbedWidget::importedPointCloudStoredFloor(int floor) const
{
  const auto exact = imported_by_floor_.constFind(floor);
  if (exact != imported_by_floor_.constEnd() && !exact.value().isEmpty())
  {
    return floor;
  }
  if (floor != PointCloudManager::kAllFloors)
  {
    const auto all = imported_by_floor_.constFind(PointCloudManager::kAllFloors);
    if (all != imported_by_floor_.constEnd() && !all.value().isEmpty())
    {
      return PointCloudManager::kAllFloors;
    }
  }
  return floor;
}

int RvizEmbedWidget::importedImageStoredFloor(int floor) const
{
  const auto exact = imported_images_by_floor_.constFind(floor);
  if (exact != imported_images_by_floor_.constEnd() && !exact.value().isEmpty())
  {
    return floor;
  }
  if (floor != PointCloudManager::kAllFloors)
  {
    const auto all = imported_images_by_floor_.constFind(PointCloudManager::kAllFloors);
    if (all != imported_images_by_floor_.constEnd() && !all.value().isEmpty())
    {
      return PointCloudManager::kAllFloors;
    }
  }
  return floor;
}

void RvizEmbedWidget::rebuildImportedPointCloudDisplay(int storedFloor)
{
  const auto rawIt = imported_raw_by_floor_.constFind(storedFloor);
  if (rawIt == imported_raw_by_floor_.constEnd() || rawIt.value().isEmpty())
  {
    imported_by_floor_.remove(storedFloor);
    imported_full_by_floor_.remove(storedFloor);
    imported_bounds_by_floor_.remove(storedFloor);
    imported_raw_bounds_by_floor_.remove(storedFloor);
    imported_images_by_floor_.remove(storedFloor);
    return;
  }

  const ant_ui::view::PointCloudDisplayTransform transform =
      imported_transform_by_floor_.value(storedFloor);
  ant_ui::view::PointCloud display =
      ant_ui::view::applyPointCloudDisplayTransform(rawIt.value(), transform);

  // 显示范围也按完整点云的包围盒做变换：抽稀后的显示云可能缺极值点，
  // 不能拿它求 min/max（导入时已把完整边界缓存到 imported_raw_bounds_by_floor_）。
  const ant_ui::view::XyBounds rawBounds =
      imported_raw_bounds_by_floor_.value(storedFloor);
  const ant_ui::view::XyBounds displayBounds =
      ant_ui::view::transformPointCloudBounds(rawBounds, transform);
  imported_bounds_by_floor_.insert(storedFloor,
                                   displayBounds.valid
                                       ? displayBounds
                                       : ant_ui::view::pointCloudXyBounds(display));
  if (!imported_raw_bounds_by_floor_.contains(storedFloor))
  {
    imported_raw_bounds_by_floor_.insert(storedFloor,
                                         ant_ui::view::pointCloudXyBounds(rawIt.value()));
  }
  imported_by_floor_.insert(storedFloor, std::move(display));
}

void RvizEmbedWidget::setImportedPointCloudTransform(
    int floor, const ant_ui::view::PointCloudDisplayTransform& transform)
{
  const int storedFloor = importedPointCloudStoredFloor(floor);
  if (!imported_raw_by_floor_.contains(storedFloor))
  {
    return;
  }

  // 零平移零旋转归一成 disabled：属性页/日志据此显示"未平移"。
  ant_ui::view::PointCloudDisplayTransform normalized = transform;
  if (std::abs(normalized.dx) < 5e-3 && std::abs(normalized.dy) < 5e-3 &&
      std::abs(normalized.dz) < 5e-3 && std::abs(normalized.yawRad) < 1e-6)
  {
    normalized = ant_ui::view::PointCloudDisplayTransform();
  }

  const ant_ui::view::PointCloudDisplayTransform previous =
      imported_transform_by_floor_.value(storedFloor);
  if (previous.enabled == normalized.enabled && previous.dx == normalized.dx &&
      previous.dy == normalized.dy && previous.dz == normalized.dz &&
      previous.yawRad == normalized.yawRad)
  {
    return;  // 同一个变换：不重建显示、不丢已生成/已编辑的栅格图。
  }

  // 被擦除/移动/复制过的图层不跟着点云变换走：保留用户编辑，页面也不会
  // 收到重生成信号；未编辑过的图层则作废旧图，让页面按新变换重新出图。
  bool userModified = false;
  const auto imageIt = imported_images_by_floor_.constFind(storedFloor);
  if (imageIt != imported_images_by_floor_.constEnd())
  {
    for (const ant_ui::view::MapImageLayer& layer : imageIt.value())
    {
      if (layer.userModified)
      {
        userModified = true;
        break;
      }
    }
  }
  if (!userModified)
  {
    imported_images_by_floor_.remove(storedFloor);
    emit importedPointCloudImagesChanged(storedFloor);
  }

  imported_transform_by_floor_.insert(storedFloor, normalized);
  rebuildImportedPointCloudDisplay(storedFloor);
  // 手动微调只刷新显示，不移动相机（用户正在对着画布调）。
  applyPointCloudSelection();
  if (!userModified)
  {
    emit importedPointCloudTransformChanged(storedFloor);
  }
}

ant_ui::view::PointCloudDisplayTransform RvizEmbedWidget::importedPointCloudTransform(
    int floor) const
{
  const int storedFloor = importedPointCloudStoredFloor(floor);
  return imported_transform_by_floor_.value(storedFloor);
}

void RvizEmbedWidget::focusOnImportedPointCloud(int floor)
{
  const ant_ui::view::PointCloudFloorSelection selected =
      ant_ui::view::selectPointCloudsForFloor(imported_by_floor_, nullptr, floor);
  if (selected.imported != nullptr)
  {
    // 用显示（已变换）点云取景：导入自动对齐/手动微调后相机都要跟着走。
    focusOnCloud(view_, *selected.imported);
  }
}

void RvizEmbedWidget::clearImportedPointCloud(int floor)
{
  if (floor == PointCloudManager::kAllFloors)
  {
    imported_by_floor_.clear();
    imported_full_by_floor_.clear();
    imported_raw_by_floor_.clear();
    imported_transform_by_floor_.clear();
    imported_bounds_by_floor_.clear();
    imported_raw_bounds_by_floor_.clear();
    imported_images_by_floor_.clear();
  }
  else
  {
    imported_by_floor_.remove(floor);
    imported_full_by_floor_.remove(floor);
    imported_raw_by_floor_.remove(floor);
    imported_transform_by_floor_.remove(floor);
    imported_bounds_by_floor_.remove(floor);
    imported_raw_bounds_by_floor_.remove(floor);
    imported_images_by_floor_.remove(floor);
  }
  applyPointCloudSelection();
  emit importedPointCloudImagesChanged(floor);
}

void RvizEmbedWidget::setImportedPointCloudImages(
    int floor, const QVector<ant_ui::view::MapImageLayer>& layers)
{
  QVector<ant_ui::view::MapImageLayer> valid;
  valid.reserve(layers.size());
  for (const ant_ui::view::MapImageLayer& layer : layers)
  {
    if (layer.isValid())
    {
      valid.push_back(layer);
    }
  }

  // 空 = 清掉该层栅格图；点云数据仍在，applyPointCloudSelection 会回退显示点云。
  if (valid.isEmpty())
  {
    imported_images_by_floor_.remove(floor);
  }
  else
  {
    imported_images_by_floor_.insert(floor, valid);
  }
  applyPointCloudSelection();
  emit importedPointCloudImagesChanged(floor);
}

void RvizEmbedWidget::setImportedPointCloudImage(
    int floor, const ant_ui::view::MapImageLayer& layer)
{
  QVector<ant_ui::view::MapImageLayer> layers;
  layers.append(layer);
  setImportedPointCloudImages(floor, layers);
}

void RvizEmbedWidget::updateImportedPointCloudImage(
    int floor, const ant_ui::view::MapImageLayer& layer)
{
  if (!layer.isValid())
  {
    removeImportedPointCloudImage(floor, layer.id);
    return;
  }

  const int storedFloor = importedImageStoredFloor(floor);
  auto imageIt = imported_images_by_floor_.find(storedFloor);
  if (imageIt == imported_images_by_floor_.end())
  {
    QVector<ant_ui::view::MapImageLayer> layers;
    layers.append(layer);
    imported_images_by_floor_.insert(floor, layers);
    applyPointCloudSelection();
    emit importedPointCloudImagesChanged(floor);
    return;
  }

  bool replaced = false;
  for (ant_ui::view::MapImageLayer& existing : imageIt.value())
  {
    if (existing.id == layer.id)
    {
      existing = layer;
      replaced = true;
      break;
    }
  }
  if (!replaced)
  {
    imageIt.value().append(layer);
  }
  applyPointCloudSelection();
  emit importedPointCloudImagesChanged(storedFloor);
}

void RvizEmbedWidget::removeImportedPointCloudImage(int floor, quint64 id)
{
  const int storedFloor = importedImageStoredFloor(floor);
  auto imageIt = imported_images_by_floor_.find(storedFloor);
  if (imageIt == imported_images_by_floor_.end())
  {
    return;
  }

  QVector<ant_ui::view::MapImageLayer>& layers = imageIt.value();
  for (int i = 0; i < layers.size(); ++i)
  {
    if (layers.at(i).id == id)
    {
      layers.removeAt(i);
      break;
    }
  }
  if (layers.isEmpty())
  {
    imported_images_by_floor_.remove(storedFloor);
  }
  applyPointCloudSelection();
  emit importedPointCloudImagesChanged(storedFloor);
}

void RvizEmbedWidget::clearImportedPointCloudImage(int floor)
{
  if (floor == PointCloudManager::kAllFloors)
  {
    imported_images_by_floor_.clear();
  }
  else
  {
    imported_images_by_floor_.remove(floor);
  }
  applyPointCloudSelection();
  emit importedPointCloudImagesChanged(floor);
}

bool RvizEmbedWidget::hasImportedPointCloudImage(int floor) const
{
  const auto imageIt =
      imported_images_by_floor_.constFind(importedImageStoredFloor(floor));
  return imageIt != imported_images_by_floor_.constEnd() && !imageIt.value().isEmpty();
}

QVector<ant_ui::view::MapImageLayer> RvizEmbedWidget::importedPointCloudImages(int floor) const
{
  const auto imageIt =
      imported_images_by_floor_.constFind(importedImageStoredFloor(floor));
  return imageIt != imported_images_by_floor_.constEnd()
             ? imageIt.value()
             : QVector<ant_ui::view::MapImageLayer>();
}

bool RvizEmbedWidget::importedPointCloudImagesUserModified(int floor) const
{
  const auto imageIt =
      imported_images_by_floor_.constFind(importedImageStoredFloor(floor));
  if (imageIt == imported_images_by_floor_.constEnd())
  {
    return false;
  }
  for (const ant_ui::view::MapImageLayer& layer : imageIt.value())
  {
    if (layer.userModified)
    {
      return true;
    }
  }
  return false;
}

std::size_t RvizEmbedWidget::importedPointCloudDisplayCount() const
{
  // 只按楼层过滤，不看显示模式：`隐藏` 时数据仍在，点数照返回。
  const ant_ui::view::PointCloudFloorSelection available =
      ant_ui::view::selectPointCloudsForFloor(imported_by_floor_, nullptr,
                                              PointCloudManager::instance().currentFloor());
  return available.imported != nullptr ? available.imported->size() : 0;
}

std::size_t RvizEmbedWidget::displayedPointCloudPointCount() const
{
  return view_ != nullptr ? view_->pointCloudPointCount() : 0;
}

bool RvizEmbedWidget::displayedPointCloudBounds(QPointF* minCorner, QPointF* maxCorner) const
{
  if (view_ == nullptr)
  {
    return false;
  }
  QVector3D low;
  QVector3D high;
  if (!view_->pointCloudBounds(&low, &high))
  {
    return false;
  }
  if (minCorner != nullptr)
  {
    *minCorner = QPointF(low.x(), low.y());
  }
  if (maxCorner != nullptr)
  {
    *maxCorner = QPointF(high.x(), high.y());
  }
  return true;
}

bool RvizEmbedWidget::displayedLayerBounds(QPointF* minCorner, QPointF* maxCorner) const
{
  bool has = false;
  double minX = 0.0;
  double minY = 0.0;
  double maxX = 0.0;
  double maxY = 0.0;
  const auto include = [&has, &minX, &minY, &maxX, &maxY](double x, double y) {
    if (!has)
    {
      minX = maxX = x;
      minY = maxY = y;
      has = true;
      return;
    }
    minX = std::min(minX, x);
    minY = std::min(minY, y);
    maxX = std::max(maxX, x);
    maxY = std::max(maxY, y);
  };

  QPointF cloudLow;
  QPointF cloudHigh;
  if (displayedPointCloudBounds(&cloudLow, &cloudHigh))
  {
    include(cloudLow.x(), cloudLow.y());
    include(cloudHigh.x(), cloudHigh.y());
  }

  if (view_ != nullptr)
  {
    const QVector<ant_ui::view::MapImageLayer> layers = view_->imageLayers();
    for (const ant_ui::view::MapImageLayer& layer : layers)
    {
      if (!layer.isValid())
      {
        continue;
      }
      include(layer.worldRect.left(), layer.worldRect.bottom());
      include(layer.worldRect.right(), layer.worldRect.top());
    }
  }

  if (!has)
  {
    return false;
  }
  if (minCorner != nullptr)
  {
    *minCorner = QPointF(minX, minY);
  }
  if (maxCorner != nullptr)
  {
    *maxCorner = QPointF(maxX, maxY);
  }
  return true;
}

bool RvizEmbedWidget::importedPointCloudBounds(int floor, QPointF* minCorner,
                                               QPointF* maxCorner) const
{
  // 与显示选择同一口径：本层优先，本层没有时回退 kAllFloors。
  const ant_ui::view::PointCloudFloorSelection selection =
      ant_ui::view::selectPointCloudsForFloor(imported_by_floor_, nullptr, floor);
  if (selection.imported == nullptr)
  {
    return false;
  }

  // 显示范围在变换时缓存过；缓存缺失时按当前显示数据兜底现算一次。
  ant_ui::view::XyBounds bounds;
  const auto cached =
      imported_bounds_by_floor_.constFind(importedPointCloudStoredFloor(floor));
  if (cached != imported_bounds_by_floor_.constEnd())
  {
    bounds = cached.value();
  }
  else
  {
    bounds = ant_ui::view::pointCloudXyBounds(*selection.imported);
  }
  if (!bounds.valid)
  {
    return false;
  }
  if (minCorner != nullptr)
  {
    *minCorner = QPointF(bounds.minX, bounds.minY);
  }
  if (maxCorner != nullptr)
  {
    *maxCorner = QPointF(bounds.maxX, bounds.maxY);
  }
  return true;
}

bool RvizEmbedWidget::importedPointCloudRawBounds(int floor, QPointF* minCorner,
                                                  QPointF* maxCorner) const
{
  const auto it =
      imported_raw_bounds_by_floor_.constFind(importedPointCloudStoredFloor(floor));
  if (it == imported_raw_bounds_by_floor_.constEnd() || !it.value().valid)
  {
    return false;
  }
  if (minCorner != nullptr)
  {
    *minCorner = QPointF(it.value().minX, it.value().minY);
  }
  if (maxCorner != nullptr)
  {
    *maxCorner = QPointF(it.value().maxX, it.value().maxY);
  }
  return true;
}

bool RvizEmbedWidget::pointCloudForExport(int floor, ant_ui::view::PointCloud* cloud,
                                          QString* sourceLabel) const
{
  if (cloud == nullptr)
  {
    return false;
  }
  cloud->clear();
  if (sourceLabel != nullptr)
  {
    sourceLabel->clear();
  }

  const int storedFloor = importedPointCloudStoredFloor(floor);
  const auto fullIt = imported_full_by_floor_.constFind(storedFloor);
  const auto rawIt = imported_raw_by_floor_.constFind(storedFloor);
  const ant_ui::view::PointCloud* source = nullptr;
  if (fullIt != imported_full_by_floor_.constEnd() && !fullIt.value().isEmpty())
  {
    source = &fullIt.value();
  }
  else if (rawIt != imported_raw_by_floor_.constEnd() && !rawIt.value().isEmpty())
  {
    source = &rawIt.value();
  }

  if (source != nullptr)
  {
    // 导出坐标必须与画布一致：应用 map_transforms.yaml 的仅显示平移/旋转。
    *cloud = ant_ui::view::applyPointCloudDisplayTransform(
        *source, imported_transform_by_floor_.value(storedFloor));
    if (sourceLabel != nullptr)
    {
      *sourceLabel =
          storedFloor == PointCloudManager::kAllFloors
              ? QStringLiteral("导入点云（全部楼层）")
              : QStringLiteral("导入点云");
    }
    return !cloud->isEmpty();
  }

  if (external_cloud_ != nullptr && !external_cloud_->isEmpty())
  {
    *cloud = *external_cloud_;
    if (sourceLabel != nullptr)
    {
      *sourceLabel = QStringLiteral("外部点云");
    }
    return true;
  }
  return false;
}

bool RvizEmbedWidget::externalPointCloudBounds(QPointF* minCorner, QPointF* maxCorner) const
{
  if (!external_available_ || !external_bounds_.valid)
  {
    return false;
  }
  if (minCorner != nullptr)
  {
    *minCorner = QPointF(external_bounds_.minX, external_bounds_.minY);
  }
  if (maxCorner != nullptr)
  {
    *maxCorner = QPointF(external_bounds_.maxX, external_bounds_.maxY);
  }
  return true;
}

std::size_t RvizEmbedWidget::externalPointCloudPointCount() const
{
  return external_available_ && external_cloud_ != nullptr ? external_cloud_->size() : 0;
}

void RvizEmbedWidget::setVehicleModelFile(const QString& path)
{
  vehicle_model_file_ = path;
  if (view_ != nullptr)
  {
    view_->setVehicleModelFile(path);
  }
}

void RvizEmbedWidget::setVehicleModelTransform(double offsetX, double offsetY, double offsetZ,
                                               double roll, double pitch, double yaw,
                                               double scaleFactor, const QColor& color,
                                               double baseLinkScale)
{
  vehicle_offset_x_ = offsetX;
  vehicle_offset_y_ = offsetY;
  vehicle_offset_z_ = offsetZ;
  vehicle_roll_deg_ = roll;
  vehicle_pitch_deg_ = pitch;
  vehicle_yaw_deg_ = yaw;
  vehicle_scale_ = scaleFactor;
  vehicle_color_ = color;
  vehicle_base_link_scale_ = baseLinkScale;

  if (view_ == nullptr)
  {
    return;
  }
  ant_ui::view::VehicleModelAdjust adjust;
  adjust.offsetX = offsetX;
  adjust.offsetY = offsetY;
  adjust.offsetZ = offsetZ;
  adjust.roll = roll;
  adjust.pitch = pitch;
  adjust.yaw = yaw;
  adjust.scale = scaleFactor;
  adjust.color = color;
  adjust.baseLinkScale = baseLinkScale;
  view_->setVehicleModelTransform(adjust);
}

void RvizEmbedWidget::vehicleModelTransform(double& offsetX, double& offsetY, double& offsetZ,
                                            double& roll, double& pitch, double& yaw,
                                            double& scaleFactor, QColor& color,
                                            double& baseLinkScale) const
{
  offsetX = vehicle_offset_x_;
  offsetY = vehicle_offset_y_;
  offsetZ = vehicle_offset_z_;
  roll = vehicle_roll_deg_;
  pitch = vehicle_pitch_deg_;
  yaw = vehicle_yaw_deg_;
  scaleFactor = vehicle_scale_;
  color = vehicle_color_;
  baseLinkScale = vehicle_base_link_scale_;
}

void RvizEmbedWidget::setBaseLinkDisplayScale(double multiplier)
{
  vehicle_base_link_scale_ = multiplier;
  if (view_ != nullptr)
  {
    ant_ui::view::VehicleModelAdjust adjust;
    adjust.offsetX = vehicle_offset_x_;
    adjust.offsetY = vehicle_offset_y_;
    adjust.offsetZ = vehicle_offset_z_;
    adjust.roll = vehicle_roll_deg_;
    adjust.pitch = vehicle_pitch_deg_;
    adjust.yaw = vehicle_yaw_deg_;
    adjust.scale = vehicle_scale_;
    adjust.color = vehicle_color_;
    adjust.baseLinkScale = multiplier;
    view_->setVehicleModelTransform(adjust);
  }
}

void applyVehicleModelTransform(RvizEmbedWidget& widget,
                                const VehicleModelTransform& transform)
{
  widget.setVehicleModelTransform(transform.offsetX, transform.offsetY, transform.offsetZ,
                                  transform.roll, transform.pitch, transform.yaw,
                                  transform.scale, transform.color, transform.baseLinkScale);
}

}  // namespace forklift_nav
