#include "ant_ui/view/map_view_window.h"

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>
#include <QVector3D>

#include <iterator>
#include <QDebug>
#include <QFileInfo>

#include <algorithm>
#include <limits>

#include "ant_ui/view/gl_map_view.h"
#include "ant_ui/view/point_cloud.h"

#include <QDirIterator>
#include <QElapsedTimer>

#ifdef ANT_UI_HAVE_TOOL
#include "ant_ui/view/marker_conversion.h"
#include "forklift_nav_deploy/json/json_map_document.h"
#include "forklift_nav_deploy/json/json_map_workspace.h"
#include "forklift_nav_deploy/json/json_rviz_marker_builder.h"
#endif

namespace ant_ui
{
namespace view
{

struct MapViewWindow::DocumentState
{
  int markerCount{0};
  int pointCount{0};
#ifdef ANT_UI_HAVE_TOOL
  forklift_nav::jsonv2::JsonMapWorkspace workspace;
#endif
  QString directory;
};

MapViewWindow::MapViewWindow(QWidget* parent) : ui::AntDialog(parent)
{
  document_ = new DocumentState();
  setObjectName(QStringLiteral("mapViewWindow"));
  setDialogTitle(QStringLiteral("地图视图"));
  // 地图视图是独立查看器，仅使用卡片外壳，不铺满主窗口遮罩：
  // 避免全窗口半透明层与 QOpenGLWidget 合成带来的黑屏/闪烁风险。
  setOverlayEnabled(false);
  setMinimumCardSize(QSize(900, 640));
  setResizable(true);
  setCloseOnMaskClick(false);
  setAnimationEnabled(false);
  setupUi();

  // 记住上次的目录，便于反复打开同一份地图。
  QSettings settings;
  const QString last = settings.value(QStringLiteral("view/lastMapDirectory")).toString();
  if (!last.isEmpty() && QDir(last).exists())
  {
    statusLabel_->setText(QStringLiteral("上次目录：%1").arg(last));
  }
}

MapViewWindow::~MapViewWindow()
{
  delete document_;
}

void MapViewWindow::setupUi()
{
  QWidget* const body = bodyWidget();
  auto* root = contentLayout();
  root->setContentsMargins(12, 10, 12, 10);
  root->setSpacing(6);

  auto* bar = new QHBoxLayout();
  bar->setSpacing(6);

  openButton_ = new QPushButton(QStringLiteral("打开地图目录…"), body);
  connect(openButton_, &QPushButton::clicked, this, &MapViewWindow::chooseDirectory);
  bar->addWidget(openButton_);

  bar->addWidget(new QLabel(QStringLiteral("楼层："), body));
  floorCombo_ = new QComboBox(body);
  floorCombo_->setMinimumWidth(70);
  connect(floorCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
    if (floorCombo_->count() == 0)
    {
      return;
    }
    currentFloor_ = floorCombo_->currentData().toInt();
    reloadMarkers();
  });
  bar->addWidget(floorCombo_);

  bar->addWidget(new QLabel(QStringLiteral("视角："), body));
  viewCombo_ = new QComboBox(body);
  viewCombo_->addItem(QStringLiteral("俯视（编辑）"), QStringLiteral("rviz/TopDownOrtho"));
  viewCombo_->addItem(QStringLiteral("透视（观察）"), QStringLiteral("rviz/XYOrbit"));
  connect(viewCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
    view_->setViewType(viewCombo_->currentData().toString());
  });
  bar->addWidget(viewCombo_);

  fitButton_ = new QPushButton(QStringLiteral("适应视图"), body);
  connect(fitButton_, &QPushButton::clicked, this, &MapViewWindow::fitToMap);
  bar->addWidget(fitButton_);

  bar->addStretch(1);
  root->addLayout(bar);

  view_ = new GlMapView(body);
  connect(view_, &IMapView::rendererUnavailable, this, [this](const QString& reason) {
    statusLabel_->setText(QStringLiteral("渲染不可用：%1").arg(reason));
  });
  root->addWidget(view_, 1);

  statusLabel_ = new QLabel(body);
  statusLabel_->setWordWrap(true);
#ifdef ANT_UI_HAVE_TOOL
  statusLabel_->setText(QStringLiteral("请选择一个包含 JSON v2 地图文件的目录。"));
#else
  statusLabel_->setText(
      QStringLiteral("本次构建未包含部署工具源码（-DANT_UI_WITH_TOOL=OFF），无法加载地图。"));
  openButton_->setEnabled(false);
#endif
  root->addWidget(statusLabel_);

  auto* closeButton = addActionButton(QStringLiteral("关闭"),
                                      QStringLiteral("mapViewCloseButton"),
                                      ui::AntDialog::ActionRole::Secondary);
  connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
  actionLayout()->insertStretch(0, 1);
}

void MapViewWindow::chooseDirectory()
{
  QSettings settings;
  const QString last = settings.value(QStringLiteral("view/lastMapDirectory")).toString();
  const QString directory = QFileDialog::getExistingDirectory(
      this, QStringLiteral("选择地图目录"), last.isEmpty() ? QDir::homePath() : last);
  if (directory.isEmpty())
  {
    return;
  }

  QString error;
  if (!openDirectory(directory, &error))
  {
    QMessageBox::warning(this, QStringLiteral("打开地图失败"), error);
    return;
  }
  settings.setValue(QStringLiteral("view/lastMapDirectory"), directory);
}

bool MapViewWindow::openDirectory(const QString& directory, QString* error)
{
#ifdef ANT_UI_HAVE_TOOL
  QString message;
  if (!document_->workspace.loadDirectory(directory, &message))
  {
    if (error != nullptr)
    {
      *error = message;
    }
    return false;
  }
  document_->directory = directory;
  updateFloors();
  reloadMarkers();
  loadSiblingPointCloud(directory);
  statusLabel_->setText(QStringLiteral("%1 · %2 个站点")
                            .arg(directory)
                            .arg(document_->workspace.document().nodes.size()));
  return true;
#else
  Q_UNUSED(directory);
  if (error != nullptr)
  {
    *error = QStringLiteral("未包含部署工具源码，无法加载地图");
  }
  return false;
#endif
}

void MapViewWindow::updateFloors()
{
#ifdef ANT_UI_HAVE_TOOL
  QList<int> floors;
  for (const auto& node : document_->workspace.document().nodes)
  {
    if (!floors.contains(node.floor))
    {
      floors.append(node.floor);
    }
  }
  std::sort(floors.begin(), floors.end());

  const QSignalBlocker blocker(floorCombo_);
  floorCombo_->clear();
  for (int floor : floors)
  {
    floorCombo_->addItem(QStringLiteral("F%1").arg(floor), floor);
  }
  if (floors.isEmpty())
  {
    currentFloor_ = 1;
    floorCombo_->addItem(QStringLiteral("F1"), 1);
  }
  else
  {
    currentFloor_ = floors.first();
    floorCombo_->setCurrentIndex(0);
  }
#endif
}

void MapViewWindow::reloadMarkers()
{
#ifdef ANT_UI_HAVE_TOOL
  if (!document_->workspace.hasDocument())
  {
    return;
  }

  // 先清空，再喂新楼层的增量，避免上一次的图元残留。
  MapMarker clearMarkers;
  clearMarkers.action = MarkerAction::DeleteAll;
  clearMarkers.shape = MarkerShape::Sphere;
  view_->setMarkers({clearMarkers});

  // 时间戳只用作 Marker header 的占位，不参与逻辑；
  // 这里用默认值，避免依赖 ROS 运行时（兼容窗 isZero/== 比较）。
  const ros::Time stamp;
  // 设置窗口保存后只更新了 ConfigStore 参数，静态样式要重读一次；
  // 打开地图/切楼层都会走到这里，因此独立地图窗口也能拿到最新站点名颜色。
  forklift_nav::jsonv2::reloadMarkerStyle();
  const auto rosMarkers = forklift_nav::jsonv2::buildEditorMarkers(
      document_->workspace.document(), currentFloor_, stamp);
  view_->setMarkers(fromRosMarkerArray(rosMarkers));
  document_->markerCount = static_cast<int>(rosMarkers.markers.size());

  statusLabel_->setText(QStringLiteral("楼层 F%1 · %2 个图元")
                            .arg(currentFloor_)
                            .arg(rosMarkers.markers.size()));
#else
  Q_UNUSED(currentFloor_);
#endif
}

void MapViewWindow::loadSiblingPointCloud(const QString& directory)
{
  // 地图目录里若有点云（<dir>/pointcloud/*.pcd|ply 或 <dir>/*.pcd|ply），
  // 一并加载：这是单机模式下的典型用法（本地地图 + 本地点云）。
  QStringList candidates;
  QDirIterator it(directory, {QStringLiteral("*.pcd"), QStringLiteral("*.ply")}, QDir::Files,
                  QDirIterator::Subdirectories);
  while (it.hasNext() && candidates.size() < 8)
  {
    candidates.append(it.next());
  }
  if (candidates.isEmpty())
  {
    view_->setPointCloud(PointCloud());
    return;
  }

  PointCloud combined;
  QStringList failures;
  QElapsedTimer timer;
  timer.start();

  for (const QString& path : candidates)
  {
    auto loaded = loadPointCloudFile(path);
    if (!loaded.ok)
    {
      failures.append(QFileInfo(path).fileName() + QStringLiteral(": ") + loaded.error);
      continue;
    }
    // 不抽稀：原样合并。用移动迭代器避免大点云整份拷贝。
    combined.points.insert(combined.points.end(),
                           std::make_move_iterator(loaded.cloud.points.begin()),
                           std::make_move_iterator(loaded.cloud.points.end()));
  }

  // 不抽稀：地图目录里的点云按原始点数显示（几百万点也照原样看）。
  // 交互流畅性靠渲染端保证——点云顶点只在变化时上传一次，不每帧重传。
  view_->setPointCloud(combined);
  document_->pointCount = static_cast<int>(combined.size());

  QString status = QStringLiteral("点云 %1 点").arg(combined.size());
  status += QStringLiteral("，用时 %1 ms").arg(timer.elapsed());
  if (!failures.isEmpty())
  {
    status += QStringLiteral("；%1 个文件失败").arg(failures.size());
  }
  statusLabel_->setText(status + QStringLiteral(" · ") + statusLabel_->text());
  if (!failures.isEmpty())
  {
    qWarning().noquote()
        << QStringLiteral("点云加载失败：%1").arg(failures.join(QStringLiteral(" | ")));
  }
}

int MapViewWindow::renderedNodeCount() const
{
#ifdef ANT_UI_HAVE_TOOL
  return static_cast<int>(document_->workspace.document().nodes.size());
#else
  return 0;
#endif
}

int MapViewWindow::renderedMarkerCount() const
{
  return document_->markerCount;
}

int MapViewWindow::renderedPointCount() const
{
  return document_->pointCount;
}

void MapViewWindow::fitToMap()
{
#ifdef ANT_UI_HAVE_TOOL
  const auto& document = document_->workspace.document();
  if (document.nodes.isEmpty())
  {
    return;
  }

  double minX = std::numeric_limits<double>::max();
  double minY = std::numeric_limits<double>::max();
  double maxX = std::numeric_limits<double>::lowest();
  double maxY = std::numeric_limits<double>::lowest();
  bool any = false;
  for (const auto& node : document.nodes)
  {
    if (node.floor != currentFloor_)
    {
      continue;
    }
    any = true;
    minX = std::min(minX, node.position.x);
    minY = std::min(minY, node.position.y);
    maxX = std::max(maxX, node.position.x);
    maxY = std::max(maxY, node.position.y);
  }
  if (!any)
  {
    return;
  }

  // 单点地图给一个最小尺寸，否则 focusOnRegion 会算出极端缩放。
  const double width = std::max(1.0, maxX - minX);
  const double height = std::max(1.0, maxY - minY);
  view_->focusOnRegion(minX, minY, minX + width, minY + height);
#endif
}

}  // namespace view
}  // namespace ant_ui
