/**
 * @file deploy_main_window.cpp
 * @brief 主界面
 */
#include "forklift_nav_deploy/ui/deploy_main_window.h"
#include "forklift_nav_deploy/ui/editor_protocol_host.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"
#include "forklift_nav_deploy/ui/pose_render_axes.h"
#include "forklift_nav_deploy/ui/dialogs/ndt_init_pose_dialog.h"
#include "forklift_nav_deploy/ui/dialogs/signal_config_dialog.h"
#include "forklift_nav_deploy/ui/vehicle_error_monitor.h"
#include "forklift_nav_deploy/ui/vehicle_error_widget.h"
#include "forklift_nav_deploy/ui/vehicle_model_selector.h"
#include "forklift_nav_deploy/ui/ndt_init_pose_writer.h"

#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/core/map_data.h"
#include "forklift_nav_deploy/point_cloud/point_cloud_manager.h"
#include "forklift_nav_deploy/utils/logger.h"
#include "forklift_nav_deploy/version.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QThread>
#include <limits>
#include <QComboBox>
#include <QTimer>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <ros/ros.h>
#include <visualization_msgs/MarkerArray.h>
#include <algorithm>
#include <cmath>



namespace forklift_nav {

namespace {

QString floatPanelStyle() {
  return QStringLiteral(
      "QFrame#floatPanel {"
      "  background: rgba(48, 48, 48, 0.94);"
      "  border: 1px solid #666666;"
      "  border-radius: 4px;"
      "}"
      "QLabel { color: #f0f0f0; font-size: 12px; }"
      "QPushButton#topNavBtn {"
      "  color: white; background: #303030; border: 1px solid #707070; border-radius: 3px;"
      "  padding: 5px 10px; font-size: 12px; min-height: 26px;"
      "}"
      "QPushButton#topNavBtn:hover { background: #404040; }"
      "QPushButton#topNavBtn:pressed { background: #202020; }");
}

geometry_msgs::Point snapshotPoint(const QVector3D& point, double zOffset = 0.0) {
  geometry_msgs::Point result;
  result.x = point.x();
  result.y = point.y();
  result.z = point.z() + zOffset;
  return result;
}

QVector3D pointAlongSnapshotEdge(const QVector<QVector3D>& points, double ratio) {
  if (points.isEmpty()) return QVector3D();
  if (points.size() == 1 || ratio <= 0.0) return points.front();
  if (ratio >= 1.0) return points.back();
  double totalLength = 0.0;
  for (int index = 0; index + 1 < points.size(); ++index) {
    totalLength += (points.at(index + 1) - points.at(index)).length();
  }
  if (totalLength < 1e-9) return points.front();
  const double targetLength = totalLength * ratio;
  double traversed = 0.0;
  for (int index = 0; index + 1 < points.size(); ++index) {
    const QVector3D segment = points.at(index + 1) - points.at(index);
    const double segmentLength = segment.length();
    if (segmentLength < 1e-9) continue;
    if (traversed + segmentLength >= targetLength) {
      const float local = static_cast<float>((targetLength - traversed) / segmentLength);
      return points.at(index) + segment * local;
    }
    traversed += segmentLength;
  }
  return points.back();
}

std_msgs::ColorRGBA snapshotGeometryColor(RenderGeometryKind kind, float alpha) {
  std_msgs::ColorRGBA color;
  if (kind == RenderGeometryKind::Stock) {
    color.r = 0.08f; color.g = 0.42f; color.b = 1.0f;
  } else {
    color.r = 1.0f; color.g = 0.42f; color.b = 0.04f;
  }
  color.a = alpha;
  return color;
}

QVector3D rotateSnapshotVector(const geometry_msgs::Quaternion& value,
                               const QVector3D& point) {
  const double norm = std::sqrt(value.x * value.x + value.y * value.y +
                                value.z * value.z + value.w * value.w);
  const double qx = std::isfinite(norm) && norm >= 1e-9 ? value.x / norm : 0.0;
  const double qy = std::isfinite(norm) && norm >= 1e-9 ? value.y / norm : 0.0;
  const double qz = std::isfinite(norm) && norm >= 1e-9 ? value.z / norm : 0.0;
  const double qw = std::isfinite(norm) && norm >= 1e-9 ? value.w / norm : 1.0;
  return QVector3D(
      (1.0 - 2.0 * (qy*qy + qz*qz)) * point.x() +
          2.0 * (qx*qy - qz*qw) * point.y() +
          2.0 * (qx*qz + qy*qw) * point.z(),
      2.0 * (qx*qy + qz*qw) * point.x() +
          (1.0 - 2.0 * (qx*qx + qz*qz)) * point.y() +
          2.0 * (qy*qz - qx*qw) * point.z(),
      2.0 * (qx*qz - qy*qw) * point.x() +
          2.0 * (qy*qz + qx*qw) * point.y() +
          (1.0 - 2.0 * (qx*qx + qy*qy)) * point.z());
}

void appendSnapshotGeometryMarkers(visualization_msgs::MarkerArray* array,
                                   const RenderGeometry& geometry, int markerId,
                                   const ros::Time& stamp) {
  const bool stock = geometry.kind == RenderGeometryKind::Stock;
  const std::string prefix = stock
      ? "deploy_snapshot_stock_geometry" : "deploy_snapshot_charge_geometry";
  visualization_msgs::Marker fill;
  fill.header.frame_id = "map";
  fill.header.stamp = stamp;
  fill.ns = prefix;
  fill.id = markerId;
  fill.type = visualization_msgs::Marker::CUBE;
  fill.action = visualization_msgs::Marker::ADD;
  fill.pose = geometry.pose;
  fill.scale.x = geometry.size.x();
  fill.scale.y = geometry.size.y();
  fill.scale.z = geometry.size.z();
  fill.color = snapshotGeometryColor(geometry.kind, 0.28f);
  array->markers.push_back(fill);

  visualization_msgs::Marker outline = fill;
  outline.ns = prefix + "_outline";
  outline.type = visualization_msgs::Marker::LINE_LIST;
  outline.scale.x = 0.035;
  outline.scale.y = outline.scale.z = 0.0;
  outline.color = snapshotGeometryColor(geometry.kind, 1.0f);
  const double hx = geometry.size.x() * 0.5;
  const double hy = geometry.size.y() * 0.5;
  const double hz = geometry.size.z() * 0.5;
  auto corner = [](double x, double y, double z) {
    geometry_msgs::Point point; point.x = x; point.y = y; point.z = z; return point;
  };
  const geometry_msgs::Point corners[8] = {
      corner(-hx, -hy, -hz), corner(hx, -hy, -hz),
      corner(hx, hy, -hz), corner(-hx, hy, -hz),
      corner(-hx, -hy, hz), corner(hx, -hy, hz),
      corner(hx, hy, hz), corner(-hx, hy, hz)};
  const int edges[12][2] = {
      {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
      {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
  for (const auto& edge : edges) {
    outline.points.push_back(corners[edge[0]]);
    outline.points.push_back(corners[edge[1]]);
  }
  array->markers.push_back(outline);

  visualization_msgs::Marker label = fill;
  label.ns = prefix + "_label";
  label.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
  const QVector3D top = rotateSnapshotVector(
      geometry.pose.orientation, QVector3D(0.0f, 0.0f, geometry.size.z() * 0.5f));
  label.pose.position.x += top.x();
  label.pose.position.y += top.y();
  label.pose.position.z += top.z() + 0.25;
  label.pose.orientation.x = label.pose.orientation.y = label.pose.orientation.z = 0.0;
  label.pose.orientation.w = 1.0;
  label.scale.x = label.scale.y = 0.0;
  label.scale.z = 0.28;
  label.color = snapshotGeometryColor(geometry.kind, 1.0f);
  label.text = geometry.label.toStdString();
  array->markers.push_back(label);
}

}  // namespace

DeployMainWindow::DeployMainWindow(const QString& mapDir, QWidget* parent)
    : QMainWindow(parent),
      stack_(nullptr),
      deployPage_(nullptr),
      editorPage_(nullptr),  // 延迟创建
      canvasRoot_(nullptr),
      rvizWidget_(nullptr),
      topBarFrame_(nullptr),
      mapEditBtn_(nullptr),
      vehicleParamsBtn_(nullptr),
      vehicleTaskBtn_(nullptr),
      vehicleConfigBtn_(nullptr),
      floatFloorFrame_(nullptr),
      floorTitleLabel_(nullptr),
      floorCombo_(nullptr),
      viewTitleLabel_(nullptr),
      viewCombo_(nullptr),
      modelTitleLabel_(nullptr),
      vehicleModelSelector_(nullptr),
      adjustModelBtn_(nullptr),
      vehicleInfoBtn_(nullptr),
      initPoseBtn_(nullptr),
      vehicleErrorMonitor_(new VehicleErrorMonitor(QString(), this)),
      vehicleErrorWidget_(nullptr),
      ndtInitPoseWriter_(nullptr),
      mapDir_(mapDir) {
  setupUi();
  ndtInitPoseWriter_ = new NdtInitPoseWriter(this);

  // 使用延迟初始化确保 canvasRoot_ 有正确的几何大小
  // QTimer::singleShot(0, ...) 会在事件循环启动后第一个空闲时刻执行
  QTimer::singleShot(0, this, [this]() {
    showDeployView();
  });
}

DeployMainWindow::~DeployMainWindow() = default;

void DeployMainWindow::setupUi() {
  setWindowTitle(QStringLiteral("部署工具 V" FORKLIFT_NAV_DEPLOY_VERSION));
  resize(1280, 800);
  setMenuBar(nullptr);
  setStatusBar(nullptr);

  stack_ = new QStackedWidget(this);
  setCentralWidget(stack_);

  deployPage_ = new QWidget(stack_);
  auto* deployLay = new QVBoxLayout(deployPage_);
  deployLay->setContentsMargins(0, 0, 0, 0);

  canvasRoot_ = new QWidget(deployPage_);
  deployLay->addWidget(canvasRoot_, 1);

  // 不使用布局，rviz 和浮层控件都使用手动 setGeometry() 定位

  // 编辑器页面延迟创建（进入编辑模式时创建，退出时释放）
  // editorPage_ = new EditorModeWidget(mapDir_, stack_);
  // connect(editorPage_, &EditorModeWidget::exitEditRequested, this, &DeployMainWindow::showDeployView);

  stack_->addWidget(deployPage_);
  // stack_->addWidget(editorPage_);  // 延迟添加

  // 主界面 rviz 延迟创建（首次显示主界面时创建，进入编辑模式时释放）
  // rvizWidget_ = new RvizEmbedWidget(canvasRoot_);
  // rvizWidget_->setDisplayOnly(true);

  topBarFrame_ = new QFrame(canvasRoot_);
  topBarFrame_->setObjectName(QStringLiteral("floatPanel"));
  topBarFrame_->setStyleSheet(floatPanelStyle());
  mapEditBtn_ = new QPushButton(QStringLiteral("地图编辑"), topBarFrame_);
  mapEditBtn_->setObjectName(QStringLiteral("topNavBtn"));
  vehicleParamsBtn_ = new QPushButton(QStringLiteral("车体参数设置"), topBarFrame_);
  vehicleParamsBtn_->setObjectName(QStringLiteral("topNavBtn"));
  vehicleTaskBtn_ = new QPushButton(QStringLiteral("车体任务信息"), topBarFrame_);
  vehicleTaskBtn_->setObjectName(QStringLiteral("topNavBtn"));
  vehicleConfigBtn_ = new QPushButton(QStringLiteral("车体配置"), topBarFrame_);
  vehicleConfigBtn_->setObjectName(QStringLiteral("topNavBtn"));
  connect(mapEditBtn_, &QPushButton::clicked, this, &DeployMainWindow::onMapEditClicked);
  connect(vehicleParamsBtn_, &QPushButton::clicked, this, &DeployMainWindow::onVehicleParamsClicked);
  connect(vehicleTaskBtn_, &QPushButton::clicked, this, &DeployMainWindow::onVehicleTaskClicked);
  connect(vehicleConfigBtn_, &QPushButton::clicked, this, &DeployMainWindow::onVehicleConfigClicked);
  auto* topLay = new QHBoxLayout(topBarFrame_);
  topLay->setContentsMargins(10, 6, 10, 6);
  topLay->setSpacing(8);
  topLay->addWidget(mapEditBtn_);
  topLay->addWidget(vehicleParamsBtn_);
  topLay->addWidget(vehicleConfigBtn_);
  topLay->addWidget(vehicleTaskBtn_);

  floatFloorFrame_ = new QFrame(canvasRoot_);
  floatFloorFrame_->setObjectName(QStringLiteral("floatPanel"));
  floatFloorFrame_->setStyleSheet(floatPanelStyle());
  floorTitleLabel_ = new QLabel(QStringLiteral("楼层："), floatFloorFrame_);
  floorCombo_ = new QComboBox(floatFloorFrame_);
  floorCombo_->setFixedWidth(80);

  connect(floorCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          &DeployMainWindow::onFloorChanged);

  modelTitleLabel_ = new QLabel(QStringLiteral("模型："), floatFloorFrame_);
  vehicleModelSelector_ = new VehicleModelSelector(floatFloorFrame_);
  connect(vehicleModelSelector_, &VehicleModelSelector::modelFileChanged, this,
          [this](const QString& path) {
            if (rvizWidget_) rvizWidget_->setVehicleModelFile(path);
          });
  connect(vehicleModelSelector_, &VehicleModelSelector::modelTransformChanged, this,
          [this](const VehicleModelTransform& transform) {
            if (rvizWidget_) applyVehicleModelTransform(*rvizWidget_, transform);
          });
  // 导入右侧：打开“调整模型位置”对话框，微调显示模型的位置与整体旋转。
  // 按需求暂时隐藏该编辑入口（保留控件与逻辑，便于后续恢复）。
  adjustModelBtn_ = new QPushButton(QStringLiteral("调整模型位置"), floatFloorFrame_);
  adjustModelBtn_->setToolTip(QStringLiteral("调整车体显示模型的位置和整体旋转（仅影响显示）"));
  connect(adjustModelBtn_, &QPushButton::clicked, vehicleModelSelector_,
          &VehicleModelSelector::openAdjustDialog);
  // 模型相关控件（标题、下拉框、调整按钮）暂时整体隐藏：默认模型仍按
  // ~/work/PARAM 下的 STL 自动渲染，控件与逻辑保留，后续需要时去掉 hide() 即可。
  modelTitleLabel_->hide();
  vehicleModelSelector_->hide();
  adjustModelBtn_->hide();

  viewTitleLabel_ = new QLabel(QStringLiteral("视角："), floatFloorFrame_);
  viewCombo_ = new QComboBox(floatFloorFrame_);
  viewCombo_->addItem(QStringLiteral("TopDownOrtho"), "rviz/TopDownOrtho");
  viewCombo_->addItem(QStringLiteral("XYOrbit"), "rviz/XYOrbit");
  viewCombo_->setCurrentIndex(0);
  // viewCombo_ 连接延迟到 createDeployRvizIfNeeded() 中（当 rviz 存在时才需要）

  // 楼层、模型与视角放在右上角，模型选择在楼层左侧。
  auto* flLay = new QHBoxLayout(floatFloorFrame_);
  flLay->setContentsMargins(10, 6, 10, 6);
  flLay->setSpacing(8);
  flLay->addWidget(modelTitleLabel_);
  flLay->addWidget(vehicleModelSelector_);
  flLay->addWidget(adjustModelBtn_);
  flLay->addSpacing(10);
  flLay->addWidget(floorTitleLabel_);
  flLay->addWidget(floorCombo_);
  flLay->addSpacing(10);
  flLay->addWidget(viewTitleLabel_);
  flLay->addWidget(viewCombo_);
  flLay->addStretch();

  vehicleInfoBtn_ = new QPushButton(QStringLiteral("车体\n实时\n信息"), canvasRoot_);
  vehicleInfoBtn_->setFixedSize(72, 72);
  vehicleInfoBtn_->setStyleSheet(
      "QPushButton { border-radius: 36px; background: #303030; color: white; font-weight: bold; "
      "border: 2px solid #707070; }"
      "QPushButton:hover { background: #404040; }");
  connect(vehicleInfoBtn_, &QPushButton::clicked, this, &DeployMainWindow::onVehicleInfoClicked);

  // 位于“车体实时信息”按钮上方：打开对话框手动设置位姿并写入 NDT 初始定位文件
  initPoseBtn_ = new QPushButton(QStringLiteral("初始化位置"), canvasRoot_);
  initPoseBtn_->setObjectName(QStringLiteral("topNavBtn"));
  initPoseBtn_->setStyleSheet(floatPanelStyle());
  initPoseBtn_->setFixedSize(96, 32);
  initPoseBtn_->setToolTip(
      QStringLiteral("手动设置位姿并写入 NDT 初始定位文件（启动时已自动写入一次）"));
  connect(initPoseBtn_, &QPushButton::clicked, this, &DeployMainWindow::onInitPoseClicked);

  vehicleErrorWidget_ = new VehicleErrorWidget(vehicleErrorMonitor_, canvasRoot_);

  layoutOverlays();
}

void DeployMainWindow::resizeEvent(QResizeEvent* event) {
  QMainWindow::resizeEvent(event);
  if (stack_ && stack_->currentWidget() == deployPage_) layoutOverlays();
}

void DeployMainWindow::closeEvent(QCloseEvent* event) {
  if (editorPage_ && !editorPage_->requestExit()) {
    event->ignore();
    return;
  }

  if (editorPage_) editorPage_->clearRvizMarkers();
  if (rvizWidget_) rvizWidget_->setRenderingActive(false);
  QMainWindow::closeEvent(event);
  if (event->isAccepted()) QApplication::quit();
}

void DeployMainWindow::showDeployView() {
  if (stack_) {
    // 第一步：确保主页面是当前页面
    if (stack_->currentWidget() != deployPage_) {
      stack_->setCurrentWidget(deployPage_);
    }

    // 第二步：保留两个协议会话，仅清理编辑器标记和交互资源
    if (editorPage_) editorPage_->clearRvizMarkers();

    // 第三步：延迟创建主界面 rviz（如果尚未创建）
    createDeployRvizIfNeeded();

    // 第四步：刷新主界面的 canvasRoot_
    if (canvasRoot_) {
      canvasRoot_->repaint();
    }

    // 第五步：强制刷新 RViz widget
    if (rvizWidget_) {
      rvizWidget_->repaint();
      rvizWidget_->update();
      rvizWidget_->forceRefresh();
    }

    // 第六步：显示主界面浮层
    showDeployOverlays();

    // 第七步：重新布局浮层位置
    layoutOverlays();

    // 第八步：再次刷新所有浮层
    if (topBarFrame_) topBarFrame_->repaint();
    if (floatFloorFrame_) floatFloorFrame_->repaint();
    if (vehicleInfoBtn_) vehicleInfoBtn_->repaint();

    // 第九步：延迟后最终刷新并显示地图
    QTimer::singleShot(10, this, [this]() {
      if (rvizWidget_) rvizWidget_->repaint();
      if (topBarFrame_) topBarFrame_->repaint();
      if (floatFloorFrame_) floatFloorFrame_->repaint();
      if (vehicleInfoBtn_) vehicleInfoBtn_->repaint();

      // 显示地图标记
      refreshDeployMapMarkers();

      // 更新楼层选择器
      updateFloorCombo();
    });
  }
}

void DeployMainWindow::refreshDeployMapMarkers() {
  if (!rvizWidget_) return;

  // 获取地图数据
  MapManager& mapManager = MapManager::instance();
  const MapData* data = mapManager.getData();
  if (!hasRenderSnapshot_ && !data) return;

  // 使用动态 NodeHandle 确保正确连接到 ROS
  static ros::NodeHandle* pNh = nullptr;
  if (!pNh) {
    pNh = new ros::NodeHandle();
  }
  static ros::Publisher markerPub = pNh->advertise<visualization_msgs::MarkerArray>("map_markers", 10, true);

  visualization_msgs::MarkerArray markerArray;

  // 发布 DELETEALL 清空之前的 markers
  visualization_msgs::Marker deleteAll;
  deleteAll.action = visualization_msgs::Marker::DELETEALL;
  deleteAll.header.stamp = ros::Time::now();
  deleteAll.header.frame_id = "map";
  deleteAll.ns = "basic_shapes";
  markerArray.markers.push_back(deleteAll);
  deleteAll.ns = "MapMrkrArr";
  markerArray.markers.push_back(deleteAll);
  deleteAll.ns = "path_arrows";
  markerArray.markers.push_back(deleteAll);
  deleteAll.ns = "station_spheres";
  markerArray.markers.push_back(deleteAll);
  deleteAll.ns = "yaw_arrows";
  markerArray.markers.push_back(deleteAll);
  deleteAll.ns = "pitch_arrows";
  markerArray.markers.push_back(deleteAll);
  deleteAll.ns = "roll_arrows";
  markerArray.markers.push_back(deleteAll);
  deleteAll.ns = "pitch_z_lines";
  markerArray.markers.push_back(deleteAll);
  deleteAll.ns = "roll_z_lines";
  markerArray.markers.push_back(deleteAll);
  deleteAll.ns = "preview_stations";
  markerArray.markers.push_back(deleteAll);
  markerPub.publish(markerArray);
  rvizWidget_->forceRefresh();
  markerArray.markers.clear();

  // 获取当前选择的楼层
  int currentFloor = floorCombo_->currentData().toInt();

  if (hasRenderSnapshot_) {
    int markerId = 0;
    for (const RenderEdge& edge : renderSnapshot_.edges) {
      if (edge.floor != currentFloor || edge.points.size() < 2) continue;
      visualization_msgs::Marker line;
      line.header.frame_id = "map";
      line.header.stamp = ros::Time::now();
      line.ns = "deploy_snapshot_edges";
      line.id = markerId++;
      line.type = visualization_msgs::Marker::LINE_STRIP;
      line.action = visualization_msgs::Marker::ADD;
      line.pose.orientation.w = 1.0;
      line.scale.x = 0.05;
      line.color.r = 0.0f;
      line.color.g = 1.0f;
      line.color.b = 0.0f;
      line.color.a = 1.0f;
      for (const QVector3D& point : edge.points) {
        line.points.push_back(snapshotPoint(point, 0.05));
      }
      markerArray.markers.push_back(line);

      auto addDirectionArrow = [&](double startRatio, double endRatio) {
        visualization_msgs::Marker arrow;
        arrow.header = line.header;
        arrow.ns = "deploy_snapshot_edge_directions";
        arrow.id = markerId++;
        arrow.type = visualization_msgs::Marker::ARROW;
        arrow.action = visualization_msgs::Marker::ADD;
        arrow.pose.orientation.w = 1.0;
        arrow.points.push_back(snapshotPoint(
            pointAlongSnapshotEdge(edge.points, startRatio), 0.07));
        arrow.points.push_back(snapshotPoint(
            pointAlongSnapshotEdge(edge.points, endRatio), 0.07));
        arrow.scale.x = 0.05;
        arrow.scale.y = arrow.scale.z = 0.275;
        arrow.color = line.color;
        markerArray.markers.push_back(arrow);
      };
      if (edge.bidirectional) {
        addDirectionArrow(0.52, 0.68);
        addDirectionArrow(0.48, 0.32);
      } else {
        addDirectionArrow(0.42, 0.58);
      }
    }
    for (const RenderNode& node : renderSnapshot_.nodes) {
      if (node.floor != currentFloor) continue;
      const PoseRenderAxes axes = poseRenderAxes(
          node.pose.orientation.x, node.pose.orientation.y,
          node.pose.orientation.z, node.pose.orientation.w);

      visualization_msgs::Marker sphere;
      sphere.header.frame_id = "map";
      sphere.header.stamp = ros::Time::now();
      sphere.ns = "deploy_snapshot_nodes";
      sphere.id = markerId++;
      sphere.type = visualization_msgs::Marker::SPHERE;
      sphere.action = visualization_msgs::Marker::ADD;
      sphere.pose = node.pose;
      sphere.pose.orientation.x = axes.qx;
      sphere.pose.orientation.y = axes.qy;
      sphere.pose.orientation.z = axes.qz;
      sphere.pose.orientation.w = axes.qw;
      sphere.scale.x = sphere.scale.y = sphere.scale.z = 0.12;
      sphere.color.r = 0.95f; sphere.color.g = 0.72f; sphere.color.b = 0.2f; sphere.color.a = 1.0f;
      markerArray.markers.push_back(sphere);

      visualization_msgs::Marker label = sphere;
      label.ns = "deploy_snapshot_labels";
      label.id = markerId++;
      label.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
      label.pose.position.x -= axes.r01 * 0.3;
      label.pose.position.y -= axes.r11 * 0.3;
      label.pose.position.z += 0.5;
      label.scale.x = label.scale.y = label.scale.z = 0.35;
      label.color.r = label.color.g = label.color.b = 1.0f;
      label.text = node.label.toStdString();
      markerArray.markers.push_back(label);

      auto addPoseArrow = [&](const std::string& markerNamespace,
                              const geometry_msgs::Point& end,
                              float red, float green, float blue) {
        visualization_msgs::Marker arrow;
        arrow.header = sphere.header;
        arrow.ns = markerNamespace;
        arrow.id = markerId++;
        arrow.type = visualization_msgs::Marker::ARROW;
        arrow.action = visualization_msgs::Marker::ADD;
        arrow.pose.orientation.w = 1.0;
        arrow.points.push_back(node.pose.position);
        arrow.points.back().z += 0.05;
        arrow.points.push_back(end);
        arrow.scale.x = 0.05;
        arrow.scale.y = arrow.scale.z = 0.275;
        arrow.color.r = red;
        arrow.color.g = green;
        arrow.color.b = blue;
        arrow.color.a = 1.0f;
        markerArray.markers.push_back(arrow);
      };
      geometry_msgs::Point yawEnd = node.pose.position;
      yawEnd.z += 0.05;
      yawEnd.x += axes.r00 * 0.5;
      yawEnd.y -= axes.r10 * 0.5;
      addPoseArrow("deploy_snapshot_yaw", yawEnd, 1.0f, 0.85f, 0.0f);

      geometry_msgs::Point pitchEnd = node.pose.position;
      pitchEnd.z += 0.05;
      pitchEnd.x -= axes.r01 * 0.4;
      pitchEnd.y += axes.r11 * 0.4;
      addPoseArrow("deploy_snapshot_pitch", pitchEnd, 0.0f, 0.5f, 1.0f);

      geometry_msgs::Point rollEnd = node.pose.position;
      rollEnd.z += 0.05 + axes.r22 * 0.35;
      rollEnd.x += axes.r02 * 0.35;
      rollEnd.y += axes.r12 * 0.35;
      addPoseArrow("deploy_snapshot_roll", rollEnd, 0.0f, 1.0f, 0.0f);
    }
    for (const RenderGeometry& geometry : renderSnapshot_.geometries) {
      if (geometry.floor != currentFloor || geometry.size.x() <= 0.0f ||
          geometry.size.y() <= 0.0f || geometry.size.z() <= 0.0f) continue;
      appendSnapshotGeometryMarkers(
          &markerArray, geometry, markerId++, ros::Time::now());
    }
    markerPub.publish(markerArray);
    rvizWidget_->forceRefresh();
    return;
  }

  // 站点文字标签
  visualization_msgs::Marker textMarker;
  textMarker.header.frame_id = "map";
  textMarker.header.stamp = ros::Time::now();
  textMarker.ns = "basic_shapes";
  textMarker.action = visualization_msgs::Marker::ADD;
  textMarker.pose.orientation.w = 1.0;
  textMarker.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
  textMarker.scale.x = 0.35;
  textMarker.scale.y = 0.35;
  textMarker.scale.z = 0.35;
  textMarker.color.r = 1.0;
  textMarker.color.g = 1.0;
  textMarker.color.b = 1.0;
  textMarker.color.a = 1.0;

  // 站点箭头标记 - Yaw（黄色，表示朝向）
  visualization_msgs::Marker yawArrowMarker;
  yawArrowMarker.header.frame_id = "map";
  yawArrowMarker.header.stamp = ros::Time::now();
  yawArrowMarker.ns = "yaw_arrows";
  yawArrowMarker.action = visualization_msgs::Marker::ADD;
  yawArrowMarker.pose.orientation.w = 1.0;
  yawArrowMarker.type = visualization_msgs::Marker::ARROW;
  yawArrowMarker.scale.x = 0.05;   // 箭头长度（与路径一致）
  yawArrowMarker.scale.y = 0.275;  // 箭头宽度（与路径一致）
  yawArrowMarker.scale.z = 0.275;  // 箭头厚度（与路径一致）
  yawArrowMarker.color.r = 1.0;
  yawArrowMarker.color.g = 0.85;
  yawArrowMarker.color.b = 0.0;     // 金黄色
  yawArrowMarker.color.a = 1.0;

  // Pitch 箭头（蓝色，表示俯仰角）
  visualization_msgs::Marker pitchArrowMarker;
  pitchArrowMarker.header.frame_id = "map";
  pitchArrowMarker.header.stamp = ros::Time::now();
  pitchArrowMarker.ns = "pitch_arrows";
  pitchArrowMarker.action = visualization_msgs::Marker::ADD;
  pitchArrowMarker.type = visualization_msgs::Marker::ARROW;
  pitchArrowMarker.scale.x = 0.05;   // 箭头长度（与路径一致）
  pitchArrowMarker.scale.y = 0.275;  // 箭头宽度（与路径一致）
  pitchArrowMarker.scale.z = 0.275;  // 箭头厚度（与路径一致）
  pitchArrowMarker.color.r = 0.0;
  pitchArrowMarker.color.g = 0.5;
  pitchArrowMarker.color.b = 1.0;  // 蓝色
  pitchArrowMarker.color.a = 1.0;

  // Roll 箭头（绿色，表示翻滚角）
  visualization_msgs::Marker rollArrowMarker;
  rollArrowMarker.header.frame_id = "map";
  rollArrowMarker.header.stamp = ros::Time::now();
  rollArrowMarker.ns = "roll_arrows";
  rollArrowMarker.action = visualization_msgs::Marker::ADD;
  rollArrowMarker.type = visualization_msgs::Marker::ARROW;
  rollArrowMarker.scale.x = 0.05;   // 箭头长度（与路径一致）
  rollArrowMarker.scale.y = 0.275;  // 箭头宽度（与路径一致）
  rollArrowMarker.scale.z = 0.275;  // 箭头厚度（与路径一致）
  rollArrowMarker.color.r = 0.0;
  rollArrowMarker.color.g = 1.0;
  rollArrowMarker.color.b = 0.0;   // 绿色
  rollArrowMarker.color.a = 1.0;

  // 站点黄色小圆点（用于标识站点位置）
  visualization_msgs::Marker sphereMarker;
  sphereMarker.header.frame_id = "map";
  sphereMarker.header.stamp = ros::Time::now();
  sphereMarker.ns = "station_spheres";
  sphereMarker.action = visualization_msgs::Marker::ADD;
  sphereMarker.type = visualization_msgs::Marker::SPHERE;
  sphereMarker.scale.x = 0.12;
  sphereMarker.scale.y = 0.12;
  sphereMarker.scale.z = 0.12;
  sphereMarker.color.r = 1.0;
  sphereMarker.color.g = 1.0;
  sphereMarker.color.b = 0.0;
  sphereMarker.color.a = 1.0;

  // 路径方向箭头（用于显示路径方向）- 使用编辑模式样式
  visualization_msgs::Marker pathArrowMarker;
  pathArrowMarker.header.frame_id = "map";
  pathArrowMarker.header.stamp = ros::Time::now();
  pathArrowMarker.ns = "path_arrows";
  pathArrowMarker.action = visualization_msgs::Marker::ADD;
  pathArrowMarker.type = visualization_msgs::Marker::ARROW;
  pathArrowMarker.scale.x = 0.05;  // 箭头长度（与编辑模式一致）
  pathArrowMarker.scale.y = 0.275; // 箭头宽度（与编辑模式一致）
  pathArrowMarker.scale.z = 0.275; // 箭头厚度（与编辑模式一致）
  pathArrowMarker.color.r = 1.0;
  pathArrowMarker.color.g = 1.0;
  pathArrowMarker.color.b = 0.0;
  pathArrowMarker.color.a = 0.9;

  int stationId = 0;
  int pathArrowId = 0;
  for (const auto& station : data->stations) {
    // 楼层过滤
    if (station.floor != currentFloor) {
      continue;
    }

    // 计算站点朝向角度 (Yaw, Pitch, Roll)
    double qx = station.pose.orientation.x;
    double qy = station.pose.orientation.y;
    double qz = station.pose.orientation.z;
    double qw = station.pose.orientation.w;

    // 从四元数构建旋转矩阵，提取三个基向量
    // X' = R * (1,0,0) = (r00, r10, r20)  // 原始X轴（车头方向）旋转后
    // Y' = R * (0,1,0) = (r01, r11, r21)  // 原始Y轴（左侧方向）旋转后
    // Z' = R * (0,0,1) = (r02, r12, r22)  // 原始Z轴（上方）旋转后
    double r00 = 1 - 2*(qy*qy + qz*qz);
    double r01 = 2*(qx*qy + qz*qw);
    double r02 = 2*(qx*qz - qy*qw);
    double r10 = 2*(qx*qy - qz*qw);
    double r11 = 1 - 2*(qx*qx + qz*qz);
    double r12 = 2*(qy*qz + qx*qw);
    double r20 = 2*(qx*qz + qy*qw);
    double r21 = 2*(qy*qz - qx*qw);
    double r22 = 1 - 2*(qx*qx + qy*qy);

    // 站点文字标签（显示名称，放在站点左侧）
    geometry_msgs::Point textPos;
    // 文本位置在站点左侧（Y'方向偏移）
    textPos.x = station.pose.position.x - r01 * 0.3;
    textPos.y = station.pose.position.y - r11 * 0.3;
    textPos.z = station.pose.position.z + 0.5;

    textMarker.id = stationId;
    textMarker.pose.position = textPos;
    // 显示站点名称或库位信息
    QString stationLabel;
    if (station.carport && !station.carport->name.empty()) {
        // 库位站点显示格式: "站点ID(库位名称)"
        stationLabel = QString("%1(%2)").arg(station.id).arg(QString::fromStdString(station.carport->name));
    } else if (!station.name.empty()) {
        stationLabel = QString::fromStdString(station.name);
    } else {
        stationLabel = QString("%1").arg(station.id);
    }
    textMarker.text = stationLabel.toStdString();
    markerArray.markers.push_back(textMarker);

    // ========== Yaw 箭头（黄色，表示车头朝向）==========
    // 车头方向 = 旋转后的 X 轴在水平面的投影 = (-r10, r00)
    yawArrowMarker.id = stationId;
    yawArrowMarker.pose.position.x = 0;
    yawArrowMarker.pose.position.y = 0;
    yawArrowMarker.pose.position.z = 0;
    yawArrowMarker.pose.orientation.w = 1.0;
    yawArrowMarker.points.clear();
    geometry_msgs::Point yawStart, yawEnd;
    yawStart.x = station.pose.position.x;
    yawStart.y = station.pose.position.y;
    yawStart.z = station.pose.position.z + 0.05;
    // Yaw 箭头：沿车头方向水平延伸（逆时针180度后）
    yawEnd.x = station.pose.position.x + r00 * 0.5;
    yawEnd.y = station.pose.position.y - r10 * 0.5;
    yawEnd.z = station.pose.position.z + 0.05;
    yawArrowMarker.points.push_back(yawStart);
    yawArrowMarker.points.push_back(yawEnd);
    markerArray.markers.push_back(yawArrowMarker);

    // ========== Pitch 箭头（蓝色，表示俯仰角/左右倾斜）==========
    // 左侧方向 = 旋转后的 Y 轴在水平面的投影 = (-r11, r01)
    pitchArrowMarker.id = stationId + 10000;
    pitchArrowMarker.pose.position.x = 0;
    pitchArrowMarker.pose.position.y = 0;
    pitchArrowMarker.pose.position.z = 0;
    pitchArrowMarker.pose.orientation.w = 1.0;
    pitchArrowMarker.points.clear();
    geometry_msgs::Point pitchStart, pitchEnd;
    // 起点：站点位置
    pitchStart.x = station.pose.position.x;
    pitchStart.y = station.pose.position.y;
    pitchStart.z = station.pose.position.z + 0.05;
    // Pitch 箭头：沿左侧方向水平延伸（逆时针90度后）
    double pitchLength = 0.4;
    pitchEnd.x = pitchStart.x - r01 * pitchLength;
    pitchEnd.y = pitchStart.y + r11 * pitchLength;
    pitchEnd.z = station.pose.position.z + 0.05;
    pitchArrowMarker.points.push_back(pitchStart);
    pitchArrowMarker.points.push_back(pitchEnd);
    markerArray.markers.push_back(pitchArrowMarker);

    // 如果有 Pitch 角，添加虚线表示z分量
    if (fabs(r12) > 0.05) {
      visualization_msgs::Marker pitchZLine;
      pitchZLine.header.frame_id = "map";
      pitchZLine.header.stamp = ros::Time::now();
      pitchZLine.ns = "pitch_z_lines";
      pitchZLine.action = visualization_msgs::Marker::ADD;
      pitchZLine.type = visualization_msgs::Marker::LINE_LIST;
      pitchZLine.id = stationId;
      pitchZLine.scale.x = 0.02;
      pitchZLine.color.r = 0.0;
      pitchZLine.color.g = 0.5;
      pitchZLine.color.b = 1.0;
      pitchZLine.color.a = 0.6;
      geometry_msgs::Point pz1, pz2;
      pz1.x = pitchStart.x;
      pz1.y = pitchStart.y;
      pz1.z = pitchStart.z;
      pz2.x = pitchStart.x - r01 * pitchLength * 0.3;
      pz2.y = pitchStart.y + r11 * pitchLength * 0.3;
      pz2.z = pitchStart.z + r12 * 0.5;
      pitchZLine.points.push_back(pz1);
      pitchZLine.points.push_back(pz2);
      markerArray.markers.push_back(pitchZLine);
    }

    // ========== Roll 箭头（绿色，表示翻滚角）==========
    // 翻滚方向 = 旋转后的 Z 轴 = (r02, r12, r22)
    rollArrowMarker.id = stationId + 20000;
    rollArrowMarker.pose.position.x = 0;
    rollArrowMarker.pose.position.y = 0;
    rollArrowMarker.pose.position.z = 0;
    rollArrowMarker.pose.orientation.w = 1.0;
    rollArrowMarker.points.clear();
    geometry_msgs::Point rollStart, rollEnd;
    // 起点：站点位置
    rollStart.x = station.pose.position.x;
    rollStart.y = station.pose.position.y;
    rollStart.z = station.pose.position.z + 0.05;
    // Roll 箭头：沿竖直方向延伸
    double rollLength = 0.35;
    rollEnd.x = rollStart.x + r02 * rollLength;
    rollEnd.y = rollStart.y + r12 * rollLength;
    rollEnd.z = rollStart.z + r22 * rollLength;
    rollArrowMarker.points.push_back(rollStart);
    rollArrowMarker.points.push_back(rollEnd);
    markerArray.markers.push_back(rollArrowMarker);

    // 如果有 Roll 角，添加虚线表示水平分量
    if (fabs(r02) > 0.05 || fabs(r12) > 0.05) {
      visualization_msgs::Marker rollZLine;
      rollZLine.header.frame_id = "map";
      rollZLine.header.stamp = ros::Time::now();
      rollZLine.ns = "roll_z_lines";
      rollZLine.action = visualization_msgs::Marker::ADD;
      rollZLine.type = visualization_msgs::Marker::LINE_LIST;
      rollZLine.id = stationId;
      rollZLine.scale.x = 0.02;
      rollZLine.color.r = 0.0;
      rollZLine.color.g = 1.0;
      rollZLine.color.b = 0.0;
      rollZLine.color.a = 0.6;
      geometry_msgs::Point rz1, rz2;
      rz1.x = rollStart.x;
      rz1.y = rollStart.y;
      rz1.z = rollStart.z;
      rz2.x = rollStart.x + r02 * rollLength;
      rz2.y = rollStart.y + r12 * rollLength;
      rz2.z = rollStart.z;
      rollZLine.points.push_back(rz1);
      rollZLine.points.push_back(rz2);
      markerArray.markers.push_back(rollZLine);
    }

    // 黄色小圆点（站点位置标识）
    sphereMarker.id = stationId;
    sphereMarker.pose.position = station.pose.position;
    sphereMarker.pose.orientation.w = 1.0;
    markerArray.markers.push_back(sphereMarker);

    ++stationId;
  }

  // 发布路径标记及方向箭头
  for (const auto& station : data->stations) {
    if (station.floor != currentFloor) continue;

    for (const auto& path : station.outgoingPaths) {
      // 检查目标站点是否存在
      const Station* targetStation = data->getStation(path.toStationId);
      if (!targetStation) continue;

      // 判断是否为跨楼层路径
      bool isCrossFloor = (targetStation->floor != currentFloor);

      // ========== 路径方向箭头（与编辑模式一致，使用ARROW类型从起点到终点）==========
      visualization_msgs::Marker pathArrow;
      pathArrow.header.frame_id = "map";
      pathArrow.header.stamp = ros::Time::now();
      pathArrow.ns = "MapMrkrArr";  // 统一 namespace
      pathArrow.action = visualization_msgs::Marker::ADD;
      pathArrow.type = visualization_msgs::Marker::ARROW;
      pathArrow.id = 2000 + pathArrowId;  // 与编辑模式一致的ID偏移

      // 设置箭头起点和终点（ARROW 类型必须设置 points）
      geometry_msgs::Point arrowStart, arrowEnd;
      arrowStart.x = station.pose.position.x;
      arrowStart.y = station.pose.position.y;
      arrowStart.z = station.pose.position.z + 0.05;
      arrowEnd.x = targetStation->pose.position.x;
      arrowEnd.y = targetStation->pose.position.y;
      arrowEnd.z = targetStation->pose.position.z + 0.05;
      pathArrow.points.push_back(arrowStart);
      pathArrow.points.push_back(arrowEnd);

      // 箭头尺寸（与编辑模式一致）
      pathArrow.scale.x = 0.05;  // 长度
      pathArrow.scale.y = 0.05 * 5.5;  // 箭头头部宽度
      pathArrow.scale.z = 0.05 * 5.5;  // 高度

      // 根据路径类型和是否跨楼层设置颜色（与编辑模式一致）
      if (isCrossFloor) {
        pathArrow.color.r = 0.0;
        pathArrow.color.g = 0.8;
        pathArrow.color.b = 0.8;
        pathArrow.color.a = 0.7;
      } else {
        switch (path.type) {
          case EPathType::NORMAL:
            pathArrow.color.r = 0.0; pathArrow.color.g = 1.0; pathArrow.color.b = 0.0; break;
          case EPathType::NO_AVOID:
            pathArrow.color.r = 1.0; pathArrow.color.g = 0.0; pathArrow.color.b = 0.0; break;
          case EPathType::REVERSE:
            pathArrow.color.r = 1.0; pathArrow.color.g = 0.5; pathArrow.color.b = 0.0; break;
          case EPathType::RAMP:
            pathArrow.color.r = 0.5; pathArrow.color.g = 0.0; pathArrow.color.b = 1.0; break;
          default:
            pathArrow.color.r = 0.5; pathArrow.color.g = 0.5; pathArrow.color.b = 0.5; break;
        }
        pathArrow.color.a = 1.0;
      }

      markerArray.markers.push_back(pathArrow);

      ++pathArrowId;
    }
  }

  if (!markerArray.markers.empty()) {
    markerPub.publish(markerArray);
    rvizWidget_->forceRefresh();
    LOG_INFO("DeployMainWindow: Published %zu map markers for floor %d", markerArray.markers.size(), currentFloor);
  }
}

void DeployMainWindow::updateFloorCombo() {
  if (!floorCombo_) return;

  MapManager& mapManager = MapManager::instance();
  const MapData* data = mapManager.getData();

  // 保存当前选中的楼层
  int currentFloor = floorCombo_->currentData().toInt();

  // 清空并重新填充
  floorCombo_->clear();

  std::vector<int> floors;
  if (hasRenderSnapshot_) {
    for (const RenderNode& node : renderSnapshot_.nodes) {
      if (std::find(floors.begin(), floors.end(), node.floor) == floors.end()) floors.push_back(node.floor);
    }
    std::sort(floors.begin(), floors.end());
  } else if (data) {
    floors = data->getAllFloorIds();
    std::sort(floors.begin(), floors.end());
  }

  if (floors.empty()) {
    // 没有楼层数据时添加默认楼层
    // floorCombo_->addItem(QString::fromUtf8("1楼"), 1);
    // floorCombo_->addItem(QString::fromUtf8("2楼"), 2);
    // floorCombo_->addItem(QString::fromUtf8("3楼"), 3);
  } else {
    for (int floor : floors) {
      floorCombo_->addItem(QString("%1楼").arg(floor), floor);
    }
  }

  // 恢复之前选中的楼层，如果不存在则选择第一个
  int index = floorCombo_->findData(currentFloor);
  if (index >= 0) {
    floorCombo_->setCurrentIndex(index);
  } else if (floorCombo_->count() > 0) {
    floorCombo_->setCurrentIndex(0);
  }
}

void DeployMainWindow::layoutOverlays() {
  if (!canvasRoot_) return;

  const QRect cr = canvasRoot_->rect();

  // 设置 rviz widget 填充整个 canvasRoot_
  if (rvizWidget_) {
    rvizWidget_->setGeometry(cr);
    rvizWidget_->raise();  // 确保在最底层
  }

  const int m = 12;
  if (topBarFrame_) {
    topBarFrame_->adjustSize();
    topBarFrame_->move(m, m);
    topBarFrame_->raise();  // 确保在最上层
  }
  // 楼层和视角选择器放在右上角
  if (floatFloorFrame_) {
    floatFloorFrame_->adjustSize();
    floatFloorFrame_->move(cr.width() - floatFloorFrame_->width() - m, m);
    floatFloorFrame_->raise();  // 确保在最上层
  }
  if (vehicleInfoBtn_) {
    vehicleInfoBtn_->move(m, cr.height() - vehicleInfoBtn_->height() - m);
    vehicleInfoBtn_->raise();  // 确保在最上层
  }
  if (initPoseBtn_) {
    // 叠在“车体实时信息”按钮正上方，保持同一左侧对齐
    const int infoTop =
        cr.height() - (vehicleInfoBtn_ ? vehicleInfoBtn_->height() : 0) - m;
    initPoseBtn_->move(m, std::max(m, infoTop - initPoseBtn_->height() - 8));
    initPoseBtn_->raise();
  }
  if (vehicleErrorWidget_) {
    const int x = m + (vehicleInfoBtn_ ? vehicleInfoBtn_->width() : 0) + 10;
    const int availableWidth = std::max(180, cr.width() - x - m);
    vehicleErrorWidget_->setFixedWidth(std::min(360, availableWidth));
    vehicleErrorWidget_->move(x, cr.height() - vehicleErrorWidget_->height() - m);
    vehicleErrorWidget_->raise();
  }
}

void DeployMainWindow::createDeployRvizIfNeeded() {
  if (rvizWidget_) return;  // 已存在，无需创建

  LOG_INFO("DeployMainWindow: Creating deploy rviz (lazy creation)");
  rvizWidget_ = new RvizEmbedWidget(canvasRoot_);
  rvizWidget_->setDisplayOnly(true);
  if (vehicleModelSelector_) {
    // 编辑页可能已修改模型选择或调整量；创建主界面 rviz 时同步最新值。
    vehicleModelSelector_->reloadFromSettings();
    applyVehicleModelTransform(*rvizWidget_, vehicleModelSelector_->modelTransform());
    rvizWidget_->setVehicleModelFile(vehicleModelSelector_->currentModelFile());
  }

  // 延迟到 showDeployView 中的 layoutOverlays() 统一设置几何位置
  // 因为 createDeployRvizIfNeeded 调用时 canvasRoot_ 可能还没有正确大小

  // 【关键】显示 rviz widget
  rvizWidget_->show();

  // 连接视角切换信号
  connect(viewCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          &DeployMainWindow::onViewChanged);
}

void DeployMainWindow::releaseDeployRviz() {
  if (!rvizWidget_) return;  // 不存在，无需释放

  LOG_INFO("DeployMainWindow: Releasing deploy rviz resources");

  // 断开信号连接
  disconnect(viewCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
             &DeployMainWindow::onViewChanged);

  // 保存指针
  RvizEmbedWidget* widgetToDelete = rvizWidget_;
  rvizWidget_ = nullptr;

  // 使用 deleteLater() 安全删除
  widgetToDelete->deleteLater();

  // 【优化】使用 QTimer 异步等待，避免阻塞 UI 线程
  // 分多次处理事件循环，每次之间让出控制权给 Qt 事件处理
  QTimer* cleanupTimer = new QTimer();
  cleanupTimer->setSingleShot(true);
  QObject::connect(cleanupTimer, &QTimer::timeout, this, [this, cleanupTimer]() {
      // 第一次处理事件，deleteLater 开始执行
      QCoreApplication::processEvents();

      // 延迟处理后续清理
      QTimer::singleShot(20, this, [this, cleanupTimer]() {
          // 第二次处理事件
          QCoreApplication::processEvents();

          // 第三次处理事件
          QTimer::singleShot(20, this, [this, cleanupTimer]() {
              QCoreApplication::processEvents();
              cleanupTimer->deleteLater();
              LOG_INFO("DeployMainWindow: Deploy rviz resources released");
          });
      });
  });
  cleanupTimer->start(0);
}

void DeployMainWindow::createEditorPageIfNeeded() {
  if (editorPage_) return;  // 已存在，无需创建

  LOG_INFO("DeployMainWindow: Creating editor page (lazy creation)");
  editorPage_ = new EditorProtocolHost(mapDir_, stack_);
  connect(editorPage_, &EditorProtocolHost::exitEditRequested, this, &DeployMainWindow::showDeployView);
  connect(editorPage_, &EditorProtocolHost::renderSnapshotChanged, this,
          [this](const RenderSnapshot& snapshot) {
            renderSnapshot_ = snapshot;
            hasRenderSnapshot_ = true;
            mapDir_ = snapshot.directory;
          });
  stack_->addWidget(editorPage_);
}

void DeployMainWindow::releaseEditorPage() {
  if (!editorPage_) return;  // 不存在，无需释放

  LOG_INFO("DeployMainWindow: Releasing editor page resources");

  // 断开信号连接
  disconnect(editorPage_, &EditorProtocolHost::exitEditRequested, this, &DeployMainWindow::showDeployView);

  // 保存指针
  EditorProtocolHost* pageToDelete = editorPage_;
  editorPage_ = nullptr;

  // 从 stack 中移除
  int index = stack_->indexOf(pageToDelete);
  if (index >= 0) {
    stack_->removeWidget(pageToDelete);
  }

  // 【关键】使用 deleteLater() 让 Qt 在事件循环中安全删除对象
  // 这确保所有待处理的鼠标/键盘事件都被处理后才删除对象
  pageToDelete->deleteLater();

  // 【优化】使用 QTimer 异步等待，避免阻塞 UI 线程
  // 分多次处理事件循环，每次之间让出控制权给 Qt 事件处理
  QTimer* cleanupTimer = new QTimer();
  cleanupTimer->setSingleShot(true);
  QObject::connect(cleanupTimer, &QTimer::timeout, this, [this, cleanupTimer]() {
      // 第一次处理事件，deleteLater 开始执行
      QCoreApplication::processEvents();

      // 延迟处理后续清理
      QTimer::singleShot(20, this, [this, cleanupTimer]() {
          // 第二次处理事件
          QCoreApplication::processEvents();

          // 第三次处理事件
          QTimer::singleShot(20, this, [this, cleanupTimer]() {
              QCoreApplication::processEvents();
              cleanupTimer->deleteLater();
              LOG_INFO("DeployMainWindow: Editor page resources released");
          });
      });
  });
  cleanupTimer->start(0);
}

void DeployMainWindow::showDeployOverlays() {
  if (topBarFrame_) topBarFrame_->show();
  if (floatFloorFrame_) floatFloorFrame_->show();
  if (vehicleInfoBtn_) vehicleInfoBtn_->show();
  if (initPoseBtn_) initPoseBtn_->show();
  if (vehicleErrorWidget_) vehicleErrorWidget_->show();
}

void DeployMainWindow::hideDeployOverlays() {
  if (topBarFrame_) topBarFrame_->hide();
  if (floatFloorFrame_) floatFloorFrame_->hide();
  if (vehicleInfoBtn_) vehicleInfoBtn_->hide();
  if (initPoseBtn_) initPoseBtn_->hide();
  if (vehicleErrorWidget_) vehicleErrorWidget_->hide();
}

void DeployMainWindow::onMapEditClicked() {
  if (stack_) {
    // 【关键】第一步：先清除主界面的地图标记，防止切换后残留
    static ros::NodeHandle* pNh = nullptr;
    if (!pNh) {
      pNh = new ros::NodeHandle();
    }
    static ros::Publisher mapMarkersPub = pNh->advertise<visualization_msgs::MarkerArray>("map_markers", 10, true);

    visualization_msgs::MarkerArray deleteArray;
    visualization_msgs::Marker deleteAll;
    deleteAll.action = visualization_msgs::Marker::DELETEALL;
    deleteAll.header.stamp = ros::Time::now();
    deleteAll.header.frame_id = "map";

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

    // 【优化】异步延迟，避免阻塞 UI 线程
    // 使用 QTimer::singleShot 替代 ros::Duration(0.05).sleep()
    QTimer::singleShot(50, this, [this]() {
        // 第二步：隐藏主界面浮层
        hideDeployOverlays();

        // 第三步：释放主界面 rviz（释放 ~100-200MB 内存）
        releaseDeployRviz();

        // 第四步：延迟创建编辑器页面（如果尚未创建）
        createEditorPageIfNeeded();

        // 第五步：切换到编辑模式页面（使用 widget 指针更安全）
        if (editorPage_) {
          stack_->setCurrentWidget(editorPage_);
        }

        // 第六步：强制刷新
        stack_->repaint();

        // 第七步：刷新编辑模式的 RViz 控件
        if (editorPage_) {
          editorPage_->forceRefreshEditorRviz();
        }

        // 第八步：延迟后再次强制刷新
        QTimer::singleShot(10, this, [this]() {
          stack_->repaint();
          if (editorPage_) editorPage_->repaint();
        });
    });
  }
}

void DeployMainWindow::onVehicleParamsClicked() {
  QMessageBox::information(this, QStringLiteral("车体参数设置"),
                           QStringLiteral("主界面为只读展示；车体参数设置功能开发中。"));
}

void DeployMainWindow::onVehicleTaskClicked() {
  QMessageBox::information(this, QStringLiteral("车体任务信息"),
                           QStringLiteral("主界面为只读展示；任务详情功能开发中。"));
}

void DeployMainWindow::onVehicleConfigClicked() {
  const QString yamlPath = vehicleErrorMonitor_ ? vehicleErrorMonitor_->configPath()
                                               : SignalConfigDocument::resolveSignalPath();
  const QString constraintsPath = stateConstraintsPath_.isEmpty()
      ? SignalConfigDocument::resolveConstraintsPath() : stateConstraintsPath_;
  forklift_nav::SignalConfigDialog dlg(yamlPath, constraintsPath, this);
  DialogPresenter::execDetachedAt(
      &dlg, this, frameGeometry().center() - QPoint(dlg.width() / 2, dlg.height() / 2));
  if (!dlg.constraintsPath().isEmpty()) stateConstraintsPath_ = dlg.constraintsPath();
  if (vehicleErrorMonitor_) {
    if (!dlg.signalPath().isEmpty()) vehicleErrorMonitor_->setConfigPaths(dlg.signalPath(), stateConstraintsPath_);
    vehicleErrorMonitor_->reloadConfig();
  }
}

void DeployMainWindow::onVehicleInfoClicked() {
  if (vehicleErrorWidget_) vehicleErrorWidget_->showDetailsDialog(this);
}

void DeployMainWindow::onInitPoseClicked() { showNdtInitPoseDialog(this); }

void DeployMainWindow::onFloorChanged(int index) {
  Q_UNUSED(index);
  // 切换楼层后同步更新点云管理器
  int targetFloor = floorCombo_->currentData().toInt();
  forklift_nav::PointCloudManager::instance().setCurrentFloor(targetFloor);

  // 刷新地图显示
  refreshDeployMapMarkers();

  // 根据该楼层所有站点的边界框自动调整视角和缩放
  if (!rvizWidget_) return;

  MapManager& mapManager = MapManager::instance();
  const MapData* data = mapManager.getData();
  if (!data) return;

  double minX = std::numeric_limits<double>::max();
  double minY = std::numeric_limits<double>::max();
  double maxX = std::numeric_limits<double>::lowest();
  double maxY = std::numeric_limits<double>::lowest();
  int count = 0;

  for (const auto& station : data->stations) {
    if (station.floor == targetFloor) {
      minX = std::min(minX, station.pose.position.x);
      minY = std::min(minY, station.pose.position.y);
      maxX = std::max(maxX, station.pose.position.x);
      maxY = std::max(maxY, station.pose.position.y);
      count++;
    }
  }

  if (count > 1) {
    // 使用边界框自动调整视角和缩放
    rvizWidget_->focusOnRegion(minX, minY, maxX, maxY);
    LOG_INFO("DeployMainWindow: Floor %d switched, focused on region [%.2f, %.2f] to [%.2f, %.2f] with %d stations",
             targetFloor, minX, minY, maxX, maxY, count);
  } else if (count == 1) {
    // 只有一个点，只聚焦到该点
    geometry_msgs::Point center;
    center.x = minX;
    center.y = minY;
    center.z = 0.0;
    rvizWidget_->focusOnPoint(center);
    LOG_INFO("DeployMainWindow: Floor %d switched, focused on single station at (%.2f, %.2f)",
             targetFloor, center.x, center.y);
  }
}

void DeployMainWindow::onViewChanged(int index) {
  Q_UNUSED(index);
  if (!rvizWidget_) return;

  QString viewType = viewCombo_->currentData().toString();
  rvizWidget_->setViewType(viewType);

  LOG_INFO("DeployMainWindow: Switched to view type: %s", viewType.toStdString().c_str());
}

void DeployMainWindow::onEditorPageShown() {
  if (rvizWidget_) {
    rvizWidget_->setFocus();
  }
}

}  // namespace forklift_nav
