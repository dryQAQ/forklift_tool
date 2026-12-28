/**
 * @file rviz_embed_widget.cpp
 */
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"
#include "forklift_nav_deploy/ui/vehicle_model_selector.h"
#include "forklift_nav_deploy/utils/logger.h"

#include <QVBoxLayout>
#include <QApplication>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <ros/ros.h>
#include <ros/package.h>

#include <rviz/render_panel.h>
#include <rviz/visualization_manager.h>
#include <rviz/yaml_config_reader.h>
#include <rviz/display.h>
#include <rviz/display_group.h>
#include <rviz/properties/property.h>
#include <rviz/view_controller.h>
#include <rviz/view_manager.h>
#include <rviz/tool_manager.h>
#include <rviz/tool.h>
#include <rviz/mesh_loader.h>
#include <rviz/frame_manager.h>
#include <OgreVector3.h>
#include <OgreRay.h>
#include <OgreManualObject.h>
#include <OgreMaterialManager.h>
#include <OgreMaterial.h>
#include <OgreTechnique.h>
#include <OgrePass.h>
#include <OgreSceneManager.h>
#include <OgreSceneNode.h>
#include <OgreEntity.h>
#include <OgreMesh.h>
#include <OgreMeshManager.h>
#include <OgreSubEntity.h>
#include <OgreQuaternion.h>
#include <OgreMatrix3.h>
#include <OgreResourceGroupManager.h>

// 小车（TF 坐标轴）显示倍率：改这里的数值即可，无需改其它代码。
// 1.0 = RViz 默认大小；调大即整体放大坐标轴、箭头与文字。
// 该值仅影响显示，不改变任何地图/站点数据。
#ifndef FORKLIFT_TF_MARKER_SCALE_BASE_LINK
#define FORKLIFT_TF_MARKER_SCALE_BASE_LINK 4.0  // JSON 编辑页：仅显示 base_link
#endif
#ifndef FORKLIFT_TF_MARKER_SCALE_FULL_TREE
#define FORKLIFT_TF_MARKER_SCALE_FULL_TREE 2.0  // TXT 编辑页 + 部署主界面：全树 TF（所有 frame 一起放大）
#endif

namespace forklift_nav {

namespace {

rviz::Property* findDirectProperty(rviz::Property* parent, const QString& name) {
  if (!parent) return nullptr;
  for (int i = 0; i < parent->numChildren(); ++i) {
    rviz::Property* property = parent->childAt(i);
    if (property && property->getName() == name) return property;
  }
  return nullptr;
}

void configurePointCloudDisplay(rviz::Display* display, const QString& topic) {
  if (!display) return;
  if (rviz::Property* property = display->subProp("Topic")) property->setValue(topic);
  if (rviz::Property* property = display->subProp("Style")) property->setValue("Points");
  if (rviz::Property* property = display->subProp("Size (Pixels)")) property->setValue(2);
  if (rviz::Property* property = display->subProp("Alpha")) property->setValue(0.2);
  if (rviz::Property* property = display->subProp("Color Transformer")) {
    property->setValue("AxisColor");
  }
  if (rviz::Property* property = display->subProp("Queue Size")) property->setValue(1);
  if (rviz::Property* property = display->subProp("Decay Time")) property->setValue(0.0);
}

struct MeshInfo {
  bool valid{false};
  double min[3]{0.0, 0.0, 0.0};
  double max[3]{0.0, 0.0, 0.0};
  /** 两半（按 Y 或 X 中线划分）的竖直跨度，跨越更大的一半通常是门架/车头端 */
  double extentZLeftHalf{0.0};
  double extentZRightHalf{0.0};
};

template <typename Visitor>
bool forEachStlVertex(const QByteArray& data, Visitor&& visit) {
  if (data.size() >= 84) {
    quint32 triangles = 0;
    std::memcpy(&triangles, data.constData() + 80, sizeof(triangles));
    const qint64 expected = 84 + static_cast<qint64>(triangles) * 50;
    if (triangles > 0 && expected == data.size()) {
      for (quint32 i = 0; i < triangles; ++i) {
        const char* triangle = data.constData() + 84 + static_cast<qint64>(i) * 50;
        for (int vertex = 0; vertex < 3; ++vertex) {
          float xyz[3] = {0.0f, 0.0f, 0.0f};
          std::memcpy(xyz, triangle + 12 + vertex * 12, sizeof(xyz));
          visit(static_cast<double>(xyz[0]), static_cast<double>(xyz[1]),
                static_cast<double>(xyz[2]));
        }
      }
      return true;
    }
  }

  const QString text = QString::fromLatin1(data);
  const QRegularExpression pattern(
      QStringLiteral("vertex\\s+([-+0-9.eE]+)\\s+([-+0-9.eE]+)\\s+([-+0-9.eE]+)"));
  bool found = false;
  auto matches = pattern.globalMatch(text);
  while (matches.hasNext()) {
    const QRegularExpressionMatch match = matches.next();
    bool okX = false, okY = false, okZ = false;
    const double x = match.captured(1).toDouble(&okX);
    const double y = match.captured(2).toDouble(&okY);
    const double z = match.captured(3).toDouble(&okZ);
    if (okX && okY && okZ) {
      found = true;
      visit(x, y, z);
    }
  }
  return found;
}

/** 读取 STL 包围盒与两半竖直跨度（二进制或 ASCII）；不支持其他格式。 */
MeshInfo readStlInfo(const QString& path) {
  MeshInfo info;
  info.min[0] = info.min[1] = info.min[2] = std::numeric_limits<double>::max();
  info.max[0] = info.max[1] = info.max[2] = std::numeric_limits<double>::lowest();

  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return info;
  const QByteArray data = file.readAll();

  int spanAxis = 1;
  const bool parsed = forEachStlVertex(data, [&](double x, double y, double z) {
    const double values[3] = {x, y, z};
    for (int axis = 0; axis < 3; ++axis) {
      info.min[axis] = std::min(info.min[axis], values[axis]);
      info.max[axis] = std::max(info.max[axis], values[axis]);
    }
    info.valid = true;
  });
  if (!parsed) return info;

  // 水平长轴承载车体长度；另一水平轴为宽度。
  spanAxis = (info.max[1] - info.min[1]) > (info.max[0] - info.min[0]) ? 1 : 0;
  const double spanCenter = (info.min[spanAxis] + info.max[spanAxis]) / 2.0;
  double lowMinZ = std::numeric_limits<double>::max();
  double lowMaxZ = std::numeric_limits<double>::lowest();
  double highMinZ = std::numeric_limits<double>::max();
  double highMaxZ = std::numeric_limits<double>::lowest();
  forEachStlVertex(data, [&](double x, double y, double z) {
    const double value = spanAxis == 1 ? y : x;
    const double height = z;
    if (value < spanCenter) {
      lowMinZ = std::min(lowMinZ, height);
      lowMaxZ = std::max(lowMaxZ, height);
    } else {
      highMinZ = std::min(highMinZ, height);
      highMaxZ = std::max(highMaxZ, height);
    }
  });
  info.extentZLeftHalf = lowMaxZ > lowMinZ ? lowMaxZ - lowMinZ : 0.0;
  info.extentZRightHalf = highMaxZ > highMinZ ? highMaxZ - highMinZ : 0.0;
  return info;
}

}  // namespace

void removeDisplayByName(rviz::VisualizationManager* manager, const QString& name) {
  rviz::DisplayGroup* group = manager->getRootDisplayGroup();
  for (size_t i = 0; i < group->numDisplays(); ++i) {
    rviz::Display* display = group->getDisplayAt(i);
    if (display && display->getName() == name) {
      display->setEnabled(false);
      group->takeChild(display);
      delete display;
      LOG_INFO("RvizEmbedWidget: Removed existing display '%s'", name.toStdString().c_str());
      return;
    }
  }
  
}

RvizEmbedWidget::RvizEmbedWidget(QWidget* parent, const QString& package_relative_config,
                                 const QString& marker_topic,
                                 TfDisplayMode tf_display_mode)
    : QWidget(parent),
      render_panel_(nullptr),
      manager_(nullptr),
      rendering_active_(true),
      rviz_updates_running_(false),
      rviz_idle_timeout_ms_(250),
      rviz_idle_timer_(new QTimer(this)),
      ctrl_interact_enabled_(false),
      editModeActive_(false),
      box_select_drag_active_(false),
      ctrl_click_pending_(false),
      selection_outline_(nullptr),
      pointer_drag_active_(false),
      curve_control_mode_active_(false),
      curve_control_drag_active_(false),
      measure_mode_active_(false),
      currentViewType_("rviz/TopDownOrtho"),
      external_pointcloud_display_(nullptr),
      imported_pointcloud_display_(nullptr),
      base_link_tf_display_(nullptr),
      full_tree_tf_display_(nullptr),
      full_tree_tf_static_display_(nullptr),
      full_tree_base_link_display_(nullptr),
      base_link_frames_property_(nullptr),
      vehicle_model_entity_(nullptr),
      vehicle_model_frame_node_(nullptr),
      vehicle_model_node_(nullptr),
      vehicle_model_pose_timer_(nullptr),
      vehicle_model_watcher_(nullptr),
      pointcloud_display_mode_(PointCloudDisplayMode::Imported),
      imported_data_available_(true),
      tf_display_mode_(tf_display_mode) {

  Q_UNUSED(package_relative_config);

  ros::NodeHandle privateNh("~");
  std::string rvizRenderMode("adaptive");
  privateNh.param("rviz_render_mode", rvizRenderMode, rvizRenderMode);
  privateNh.param("rviz_idle_timeout_ms", rviz_idle_timeout_ms_, rviz_idle_timeout_ms_);
  rviz_idle_timeout_ms_ = std::max(1, rviz_idle_timeout_ms_);
  if (QString::fromStdString(rvizRenderMode).trimmed().toLower() ==
      QStringLiteral("continuous")) {
    render_activity_.setMode(RvizRenderMode::Continuous);
  }
  rviz_idle_timer_->setSingleShot(true);
  connect(rviz_idle_timer_, &QTimer::timeout, this, [this]() {
    render_activity_.idle();
    applyRenderingState();
  });

  LOG_INFO("RvizEmbedWidget: Constructor START");  // 确认构造函数被调用

  auto* lay = new QVBoxLayout(this);
  lay->setContentsMargins(0, 0, 0, 0);
  lay->setSpacing(0);

  render_panel_ = new rviz::RenderPanel(this);
  manager_ = new rviz::VisualizationManager(render_panel_, nullptr);
  render_panel_->initialize(manager_->getSceneManager(), manager_);
  manager_->initialize();
  manager_->startUpdate();
  rviz_updates_running_ = true;

  // 关键1：在 render_panel_ 上安装事件过滤器
  render_panel_->installEventFilter(this);
  LOG_INFO("RvizEmbedWidget: Installed event filter on render_panel_");

  // 移除默认工具，但不删除 MoveCamera（用于地图缩放/平移）
  rviz::ToolManager* tool_manager = manager_->getToolManager();
  if (tool_manager) {
    int numTools = tool_manager->numTools();
    for (int i = numTools - 1; i >= 0; --i) {
      rviz::Tool* tool = tool_manager->getTool(i);
      if (tool && tool->getClassId() != "rviz/MoveCamera") {
        tool_manager->removeTool(i);
      }
    }
    LOG_INFO("RvizEmbedWidget: Kept MoveCamera tool for pan/zoom");
  }

  lay->addWidget(render_panel_);

  // 设置 Fixed Frame 为 map
  manager_->setFixedFrame("map");
  const bool jsonEditorProfile = tf_display_mode_ == TfDisplayMode::BaseLinkOnly;

  // 程序化创建 Grid Display
  rviz::Display* grid = manager_->createDisplay("rviz/Grid", "Grid", true);
  if (grid) {
    grid->subProp("Reference Frame")->setValue("<Fixed Frame>");
    grid->subProp("Plane Cell Count")->setValue(100);
    grid->subProp("Cell Size")->setValue(1);
  }

  recreateTfDisplays();

  // 程序化创建 MarkerArray Display
  rviz::Display* marker_display = manager_->createDisplay("rviz/MarkerArray", "Map Markers", true);
  if (marker_display) {
    rviz::Property* topic_prop = marker_display->subProp("Marker Topic");
    if (topic_prop) {
      topic_prop->setValue(marker_topic);
    } else {
      topic_prop = marker_display->subProp("Topic");
      if (topic_prop) {
        topic_prop->setValue(marker_topic);
      }
    }
    if (rviz::Property* queue_prop = marker_display->subProp("Queue Size")) {
      queue_prop->setValue(1);
    }
    marker_display->setEnabled(true);
  }

  if (jsonEditorProfile) {
    rviz::Display* overlay_display = manager_->createDisplay(
        "rviz/MarkerArray", "JSON Editor Overlay", true);
    if (overlay_display) {
      rviz::Property* topic_prop = overlay_display->subProp("Marker Topic");
      if (!topic_prop) topic_prop = overlay_display->subProp("Topic");
      if (topic_prop) {
        topic_prop->setValue("/forklift_nav_editor/json/overlay_markers");
      }
      if (rviz::Property* queue_prop = overlay_display->subProp("Queue Size")) {
        queue_prop->setValue(1);
      }
      overlay_display->setEnabled(true);
    }
  }

  // 创建 Selection Rect Display（用于框选矩形）
  rviz::Display* selection_rect_display = jsonEditorProfile
      ? nullptr : manager_->createDisplay("rviz/MarkerArray", "Selection Rect", true);
  if (selection_rect_display) {
    rviz::Property* topic_prop = selection_rect_display->subProp("Marker Topic");
    if (topic_prop) {
      topic_prop->setValue("selection_rect_markers");
    } else {
      topic_prop = selection_rect_display->subProp("Topic");
      if (topic_prop) {
        topic_prop->setValue("selection_rect_markers");
      }
    }
    selection_rect_display->setEnabled(true);
  }

  // 创建 Selection Highlight Display（用于高亮选中站点）
  rviz::Display* selection_highlight_display = jsonEditorProfile
      ? nullptr : manager_->createDisplay("rviz/MarkerArray", "Selection Highlight", true);
  if (selection_highlight_display) {
    rviz::Property* topic_prop = selection_highlight_display->subProp("Marker Topic");
    if (topic_prop) {
      topic_prop->setValue("selection_highlight_markers");
    } else {
      topic_prop = selection_highlight_display->subProp("Topic");
      if (topic_prop) {
        topic_prop->setValue("selection_highlight_markers");
      }
    }
    selection_highlight_display->setEnabled(true);
  }

  // 创建 Virtual Path Display（用于虚拟推荐路径）
  rviz::Display* virtual_path_display = jsonEditorProfile
      ? nullptr : manager_->createDisplay("rviz/MarkerArray", "Virtual Path", true);
  if (virtual_path_display) {
    rviz::Property* topic_prop = virtual_path_display->subProp("Marker Topic");
    if (topic_prop) {
      topic_prop->setValue("virtual_path_markers");
    } else {
      topic_prop = virtual_path_display->subProp("Topic");
      if (topic_prop) {
        topic_prop->setValue("virtual_path_markers");
      }
    }
    virtual_path_display->setEnabled(true);
  }

  // 创建 Ruler Measure Display（用于测距线段显示）
  rviz::Display* ruler_display = manager_->createDisplay("rviz/MarkerArray", "Ruler Measure Markers", true);
  if (ruler_display) {
    rviz::Property* topic_prop = ruler_display->subProp("Marker Topic");
    if (topic_prop) {
      topic_prop->setValue("ruler_measure_markers");
    } else {
      topic_prop = ruler_display->subProp("Topic");
      if (topic_prop) {
        topic_prop->setValue("ruler_measure_markers");
      }
    }
    ruler_display->setEnabled(true);
    LOG_INFO("RvizEmbedWidget: Created Ruler Measure Markers display");
  }

  // 创建 Preview Station Display（用于批量添加站点时的虚拟站点预览）
  rviz::Display* preview_station_display = jsonEditorProfile
      ? nullptr : manager_->createDisplay("rviz/MarkerArray", "Preview Station Markers", true);
  if (preview_station_display) {
    rviz::Property* topic_prop = preview_station_display->subProp("Marker Topic");
    if (topic_prop) {
      topic_prop->setValue("/station_module/preview_markers");
    } else {
      topic_prop = preview_station_display->subProp("Topic");
      if (topic_prop) {
        topic_prop->setValue("/station_module/preview_markers");
      }
    }
    preview_station_display->setEnabled(true);
    LOG_INFO("RvizEmbedWidget: Created Preview Station Markers display for /station_module/preview_markers");
  }

  // 创建 Curve Preview Display（用于曲线工具的预览标记，使用独立topic）
  rviz::Display* curve_preview_display = manager_->createDisplay("rviz/MarkerArray", "Curve Preview Markers", true);
  if (curve_preview_display) {
    rviz::Property* topic_prop = curve_preview_display->subProp("Marker Topic");
    if (topic_prop) {
      topic_prop->setValue("/curve_preview_markers");
    } else {
      topic_prop = curve_preview_display->subProp("Topic");
      if (topic_prop) {
        topic_prop->setValue("/curve_preview_markers");
      }
    }
    curve_preview_display->setEnabled(true);
    LOG_INFO("RvizEmbedWidget: Created Curve Preview Markers display for /curve_preview_markers");
  }

  // 创建 Group Rotate Origin Display（用于框选整体旋转时显示原位置幽灵标记）
  rviz::Display* group_rotate_origin_display = jsonEditorProfile
      ? nullptr : manager_->createDisplay("rviz/MarkerArray", "Group Rotate Origin", true);
  if (group_rotate_origin_display) {
    rviz::Property* topic_prop = group_rotate_origin_display->subProp("Marker Topic");
    if (topic_prop) {
      topic_prop->setValue("/group_rotate_origin_markers");
    } else {
      topic_prop = group_rotate_origin_display->subProp("Topic");
      if (topic_prop) {
        topic_prop->setValue("/group_rotate_origin_markers");
      }
    }
    group_rotate_origin_display->setEnabled(true);
    LOG_INFO("RvizEmbedWidget: Created Group Rotate Origin display for /group_rotate_origin_markers");
  }

  std::string externalTopic("/points_map");
  std::string importedTopic("/points_map_deploy_downsampled");
  privateNh.param("external_pointcloud_topic", externalTopic, externalTopic);
  privateNh.param("imported_pointcloud_topic", importedTopic, importedTopic);
  external_pointcloud_topic_ = QString::fromStdString(externalTopic);
  imported_pointcloud_topic_ = QString::fromStdString(importedTopic);

  // Preserve the legacy behavior for non-editor users of this widget. The shared
  // editor host applies Auto or the user's explicit selection immediately.
  recreatePointCloudDisplays();
  LOG_INFO("RvizEmbedWidget: point cloud displays created: external=%s imported=%s",
           externalTopic.c_str(), importedTopic.c_str());


  // 设置为 TopDownOrtho 视角
  rviz::ViewManager* vm = manager_->getViewManager();
  if (vm) {
    vm->setRenderPanel(render_panel_);
    vm->setCurrentViewControllerType("rviz/TopDownOrtho");
    rviz::ViewController* vc = vm->getCurrent();
    if (vc) {
      vc->subProp("Target Frame")->setValue("map");
    }
  }

  // 确保 MoveCamera 工具处于激活状态用于缩放/平移
  rviz::ToolManager* tool_mgr = manager_->getToolManager();
  if (tool_mgr) {
    int numTools = tool_mgr->numTools();
    for (int i = 0; i < numTools; ++i) {
      rviz::Tool* tool = tool_mgr->getTool(i);
      if (tool && tool->getClassId() == "rviz/MoveCamera") {
        tool_mgr->setCurrentTool(tool);
        LOG_INFO("RvizEmbedWidget: Set MoveCamera as current tool");
        break;
      }
    }
  }

  wakeRendering();
  LOG_INFO("RvizEmbedWidget: Initialization complete");
}

void RvizEmbedWidget::setEditModeActive(bool active) {
  editModeActive_ = active;
  if (!active) {
    cancelBoxSelection();
    curve_control_mode_active_ = false;
  }
  updateContinuousRenderingRequirement();
}

void RvizEmbedWidget::setCurveControlModeActive(bool active) {
  curve_control_mode_active_ = active;
  // 【新增】关闭曲线控制模式时也要清除拖拽标志，防止残留状态
  if (!active) {
    curve_control_drag_active_ = false;
  }
  updateContinuousRenderingRequirement();
  LOG_INFO("RvizEmbedWidget: curve_control_mode_active_ = %d", active ? 1 : 0);
}

void RvizEmbedWidget::setMeasureModeActive(bool active) {
  measure_mode_active_ = active;
  if (active) {
    cancelBoxSelection();
    curve_control_drag_active_ = false;
  }
  updateContinuousRenderingRequirement();
}

void RvizEmbedWidget::setCurveControlDragActive(bool active) {
  curve_control_drag_active_ = active;
  updateContinuousRenderingRequirement();
}

void RvizEmbedWidget::resetInteractionState() {
  cancelBoxSelection();
  pointer_drag_active_ = false;
  curve_control_drag_active_ = false;
  updateContinuousRenderingRequirement();
}

RvizEmbedWidget::~RvizEmbedWidget() {
  if (render_panel_) {
    render_panel_->removeEventFilter(this);
  }
  destroyVehicleModelNode();
  if (manager_) {
    manager_->stopUpdate();
    if (selection_outline_) {
      selection_outline_->detachFromParent();
      manager_->getSceneManager()->destroyManualObject(selection_outline_);
      selection_outline_ = nullptr;
      Ogre::MaterialManager::getSingleton().remove(selection_material_name_.toStdString());
    }
    delete manager_;
    manager_ = nullptr;
  }
  if (render_panel_) {
    delete render_panel_;
    render_panel_ = nullptr;
  }
}

void RvizEmbedWidget::loadVisualizationConfig(const QString& path) {
  rviz::YamlConfigReader reader;
  rviz::Config config;
  reader.readFile(config, path);
  if (reader.error()) {
    LOG_WARN("forklift_nav_deploy: failed to read rviz config %s: %s", path.toStdString().c_str(),
             reader.errorMessage().toStdString().c_str());
    return;
  }
  rviz::Config vm = config.mapGetChild("Visualization Manager");
  if (!vm.isValid()) {
    LOG_WARN("forklift_nav_deploy: no 'Visualization Manager' in %s", path.toStdString().c_str());
    return;
  }
  manager_->load(vm);

  recreateTfDisplays();
  recreatePointCloudDisplays();
  wakeRendering();
}

void RvizEmbedWidget::recreatePointCloudDisplays() {
  removeDisplayByName(manager_, QStringLiteral("External PointCloud Map"));
  removeDisplayByName(manager_, QStringLiteral("Imported PointCloud Map"));
  external_pointcloud_display_ = manager_->createDisplay(
      "rviz/PointCloud2", "External PointCloud Map", false);
  imported_pointcloud_display_ = manager_->createDisplay(
      "rviz/PointCloud2", "Imported PointCloud Map", false);
  configurePointCloudDisplay(external_pointcloud_display_, external_pointcloud_topic_);
  configurePointCloudDisplay(imported_pointcloud_display_, imported_pointcloud_topic_);
  setPointCloudDisplayMode(pointcloud_display_mode_, imported_data_available_);
}

void RvizEmbedWidget::recreateTfDisplays() {
  base_link_frames_property_ = nullptr;
  base_link_tf_display_ = nullptr;
  full_tree_tf_display_ = nullptr;
  full_tree_tf_static_display_ = nullptr;
  full_tree_base_link_display_ = nullptr;
  removeDisplayByName(manager_, "TF");
  removeDisplayByName(manager_, "TF Static");
  removeDisplayByName(manager_, "Base Link TF");
  removeDisplayByName(manager_, "Base Link TF (scaled)");

  if (tf_display_mode_ == TfDisplayMode::BaseLinkOnly) {
    createBaseLinkTfDisplay();
  } else {
    createFullTreeTfDisplays();
  }
  updateContinuousRenderingRequirement();
}

void RvizEmbedWidget::createFullTreeTfDisplays() {
  rviz::Display* tf_display = manager_->createDisplay("rviz/TF", "TF", true);
  full_tree_tf_display_ = tf_display;
  if (tf_display) {
    if (rviz::Property* timeout_prop = tf_display->subProp("Frame Timeout")) {
      timeout_prop->setValue(0.15);
    }
    if (rviz::Property* arrows_prop = tf_display->subProp("Show Arrows")) {
      arrows_prop->setValue(true);
    }
    if (rviz::Property* axes_prop = tf_display->subProp("Show Axes")) {
      axes_prop->setValue(true);
    }
    if (rviz::Property* names_prop = tf_display->subProp("Show Names")) {
      names_prop->setValue(true);
    }
    if (rviz::Property* scale_prop = tf_display->subProp("Marker Scale")) {
      scale_prop->setValue(FORKLIFT_TF_MARKER_SCALE_FULL_TREE);
    }
    tf_display->setEnabled(true);
    LOG_INFO("RvizEmbedWidget: Recreated TF display");
  }

  rviz::Display* tf_static_display = manager_->createDisplay("rviz/TF", "TF Static", true);
  full_tree_tf_static_display_ = tf_static_display;
  if (tf_static_display) {
    if (rviz::Property* timeout_prop = tf_static_display->subProp("Frame Timeout")) {
      timeout_prop->setValue(0.15);
    }
    if (rviz::Property* arrows_prop = tf_static_display->subProp("Show Arrows")) {
      arrows_prop->setValue(true);
    }
    if (rviz::Property* axes_prop = tf_static_display->subProp("Show Axes")) {
      axes_prop->setValue(true);
    }
    if (rviz::Property* names_prop = tf_static_display->subProp("Show Names")) {
      names_prop->setValue(true);
    }
    if (rviz::Property* scale_prop = tf_static_display->subProp("Marker Scale")) {
      scale_prop->setValue(FORKLIFT_TF_MARKER_SCALE_FULL_TREE);
    }
    tf_static_display->setEnabled(true);
    LOG_INFO("RvizEmbedWidget: Recreated TF Static display");
  }

  // 全树模式无法只缩放单个 frame，因此额外建一个只含 base_link 的显示承载倍率，
  // 并在整树显示中隐藏 base_link，避免重复绘制。
  createFullTreeBaseLinkDisplay();
  setBaseLinkDisplayScale(vehicle_base_link_scale_);
}

void RvizEmbedWidget::createFullTreeBaseLinkDisplay() {
  full_tree_base_link_display_ =
      manager_->createDisplay("rviz/TF", "Base Link TF (scaled)", true);
  if (!full_tree_base_link_display_) {
    LOG_WARN("RvizEmbedWidget: Failed to create scaled base_link TF display");
    return;
  }
  if (rviz::Property* property = full_tree_base_link_display_->subProp("Frame Timeout")) {
    property->setValue(1.0);
  }
  if (rviz::Property* property = full_tree_base_link_display_->subProp("Show Arrows")) {
    property->setValue(false);
  }
  if (rviz::Property* property = full_tree_base_link_display_->subProp("Show Axes")) {
    property->setValue(true);
  }
  if (rviz::Property* property = full_tree_base_link_display_->subProp("Show Names")) {
    property->setValue(true);
  }
  if (rviz::Property* property = full_tree_base_link_display_->subProp("Marker Scale")) {
    property->setValue(FORKLIFT_TF_MARKER_SCALE_FULL_TREE * vehicle_base_link_scale_);
  }
  // Noetic 用白名单；Melodic 无该属性时退回 Frames 过滤（与 createBaseLinkTfDisplay 一致）。
  bool whitelistApplied = false;
  if (rviz::Property* whitelist =
          findDirectProperty(full_tree_base_link_display_, QStringLiteral("Filter (whitelist)"))) {
    whitelist->setValue(QStringLiteral("^base_link$"));
    whitelistApplied = true;
  }
  rviz::Property* frames =
      findDirectProperty(full_tree_base_link_display_, QStringLiteral("Frames"));
  if (frames) {
    if (rviz::Property* all_enabled =
            findDirectProperty(frames, QStringLiteral("All Enabled"))) {
      all_enabled->setValue(false);
    }
    auto filterFrames = [frames]() {
      for (int i = 0; i < frames->numChildren(); ++i) {
        rviz::Property* frame = frames->childAt(i);
        if (!frame || frame->getName() == QStringLiteral("All Enabled")) continue;
        frame->setValue(frame->getName() == QStringLiteral("base_link"));
      }
    };
    filterFrames();
    connect(frames, &rviz::Property::childListChanged, full_tree_base_link_display_,
            [filterFrames](rviz::Property*) { filterFrames(); });
  }
  if (!whitelistApplied && !frames) {
    LOG_WARN("RvizEmbedWidget: 该 RViz 版本的 TF 显示无可过滤属性，base_link 独立显示可能重复绘制");
  }
  full_tree_base_link_display_->setEnabled(true);

  suppressBaseLinkInTreeDisplay(full_tree_tf_display_);
  suppressBaseLinkInTreeDisplay(full_tree_tf_static_display_);
}

void RvizEmbedWidget::suppressBaseLinkInTreeDisplay(rviz::Display* display) {
  if (!display) return;
  rviz::Property* frames = findDirectProperty(display, QStringLiteral("Frames"));
  if (!frames) return;
  auto disableBaseLink = [frames]() {
    for (int i = 0; i < frames->numChildren(); ++i) {
      rviz::Property* frame = frames->childAt(i);
      if (!frame || frame->getName() == QStringLiteral("All Enabled")) continue;
      if (frame->getName() == QStringLiteral("base_link")) frame->setValue(false);
    }
  };
  disableBaseLink();
  // 帧列表是动态到达的，后续新增时也要保证 base_link 不在整树中重复显示。
  connect(frames, &rviz::Property::childListChanged, display,
          [disableBaseLink](rviz::Property*) { disableBaseLink(); });
}

void RvizEmbedWidget::createBaseLinkTfDisplay() {
  base_link_tf_display_ = manager_->createDisplay(
      "rviz/TF", "Base Link TF", true);
  if (!base_link_tf_display_) {
    LOG_WARN("RvizEmbedWidget: Failed to create Base Link TF display");
    return;
  }

  if (rviz::Property* property = base_link_tf_display_->subProp("Frame Timeout")) {
    property->setValue(1.0);
  }
  if (rviz::Property* property = base_link_tf_display_->subProp("Show Arrows")) {
    property->setValue(false);
  }
  if (rviz::Property* property = base_link_tf_display_->subProp("Show Axes")) {
    property->setValue(true);
  }
  if (rviz::Property* property = base_link_tf_display_->subProp("Show Names")) {
    property->setValue(true);
  }
  if (rviz::Property* property = base_link_tf_display_->subProp("Marker Scale")) {
    property->setValue(FORKLIFT_TF_MARKER_SCALE_BASE_LINK);
  }

  // Noetic supports a regex whitelist; Melodic is enforced through the
  // dynamic Frames property below, so the behavior is identical on both.
  rviz::Property* whitelist = findDirectProperty(
      base_link_tf_display_, QStringLiteral("Filter (whitelist)"));
  if (whitelist) {
    whitelist->setValue(QStringLiteral("^base_link$"));
  }

  base_link_frames_property_ = findDirectProperty(
      base_link_tf_display_, QStringLiteral("Frames"));
  if (base_link_frames_property_) {
    if (rviz::Property* all_enabled = findDirectProperty(
            base_link_frames_property_, QStringLiteral("All Enabled"))) {
      all_enabled->setValue(false);
    }
    connect(base_link_frames_property_, &rviz::Property::childListChanged,
            this, [this](rviz::Property*) { enforceBaseLinkFrameFilter(); });
  }
  base_link_tf_display_->setEnabled(true);
  enforceBaseLinkFrameFilter();
  setBaseLinkDisplayScale(vehicle_base_link_scale_);
  LOG_INFO("RvizEmbedWidget: Created TF display filtered to base_link");
}

void RvizEmbedWidget::enforceBaseLinkFrameFilter() {
  if (!base_link_frames_property_) return;
  for (int i = 0; i < base_link_frames_property_->numChildren(); ++i) {
    rviz::Property* frame = base_link_frames_property_->childAt(i);
    if (!frame || frame->getName() == QStringLiteral("All Enabled")) continue;
    frame->setValue(tfFrameVisible(tf_display_mode_, frame->getNameStd()));
  }
}

void RvizEmbedWidget::setDisplayOnly(bool display_only) {
  if (!render_panel_) return;
  render_panel_->setContextMenuPolicy(display_only ? Qt::NoContextMenu : Qt::DefaultContextMenu);
}

void RvizEmbedWidget::focusOnPoint(const geometry_msgs::Point& point) {
  if (!manager_) return;

  rviz::ViewManager* vm = manager_->getViewManager();
  if (!vm) return;

  rviz::ViewController* controller = vm->getCurrent();
  if (!controller) return;

  Ogre::Vector3 target(point.x, point.y, point.z);
  controller->lookAt(target);
  wakeRendering();
  LOG_DEBUG("RvizEmbedWidget: Focused on point (%.2f, %.2f, %.2f)", point.x, point.y, point.z);
}

void RvizEmbedWidget::focusOnPointAtScale(const geometry_msgs::Point& point,
                                          double pixelsPerMeter) {
  focusOnPoint(point);
  if (!manager_ || !(pixelsPerMeter > 0.0) || !std::isfinite(pixelsPerMeter)) return;
  rviz::ViewManager* vm = manager_->getViewManager();
  if (!vm) return;
  rviz::ViewController* vc = vm->getCurrent();
  if (!vc) return;
  if (currentViewType_ == QStringLiteral("rviz/TopDownOrtho")) {
    rviz::Property* scale = vc->subProp("Scale");
    if (scale) scale->setValue(static_cast<float>(pixelsPerMeter));
  }
  wakeRendering();
}

void RvizEmbedWidget::resetViewOrientation() {
  if (!manager_) return;
  rviz::ViewManager* vm = manager_->getViewManager();
  if (!vm) return;
  rviz::ViewController* vc = vm->getCurrent();
  if (!vc) return;
  rviz::Property* angle = vc->subProp("Angle");
  if (angle) angle->setValue(0.0f);
  wakeRendering();
}

QPointF RvizEmbedWidget::screenToWorld(const QPoint& screenPos) {
  if (!manager_ || !render_panel_) {
    return QPointF();
  }

  rviz::ViewManager* vm = manager_->getViewManager();
  if (!vm) return QPointF();

  rviz::ViewController* vc = vm->getCurrent();
  if (!vc) return QPointF();

  Ogre::Camera* camera = vc->getCamera();
  if (!camera) return QPointF();

  int width = render_panel_->width();
  int height = render_panel_->height();
  if (width <= 0 || height <= 0) return QPointF();

  float nx = static_cast<float>(screenPos.x()) / width;
  float ny = static_cast<float>(screenPos.y()) / height;

  Ogre::Ray mouseRay = camera->getCameraToViewportRay(nx, ny);
  const Ogre::Vector3 origin = mouseRay.getOrigin();
  const Ogre::Vector3 direction = mouseRay.getDirection();
  Ogre::Vector3 intersectionPoint;
  if (std::abs(direction.z) > 1e-6f) {
    const float distance = -origin.z / direction.z;
    intersectionPoint = distance >= 0.0f ? mouseRay.getPoint(distance)
                                         : mouseRay.getPoint(10.0f);
  } else {
    intersectionPoint = mouseRay.getPoint(10.0f);
  }

  return QPointF(intersectionPoint.x, intersectionPoint.y);
}

QPolygonF RvizEmbedWidget::screenRectToMap(const QPoint& start, const QPoint& end) const {
  if (!manager_ || !render_panel_) return {};
  const QRectF rect = QRectF(QPointF(start), QPointF(end)).normalized();
  if (rect.isEmpty()) return {};
  rviz::ViewManager* vm = manager_->getViewManager();
  rviz::ViewController* vc = vm ? vm->getCurrent() : nullptr;
  Ogre::Camera* camera = vc ? vc->getCamera() : nullptr;
  const int width = render_panel_->width();
  const int height = render_panel_->height();
  if (!camera || width <= 0 || height <= 0) return {};

  QPolygonF polygon;
  for (const QPointF& corner : {rect.topLeft(), rect.topRight(),
                                rect.bottomRight(), rect.bottomLeft()}) {
    const Ogre::Ray ray = camera->getCameraToViewportRay(corner.x() / width,
                                                       corner.y() / height);
    const Ogre::Vector3 origin = ray.getOrigin();
    const Ogre::Vector3 direction = ray.getDirection();
    // A ray above the horizon must not manufacture a selection near the origin.
    if (std::abs(direction.z) <= 1e-6f) return {};
    const double distance = -static_cast<double>(origin.z) / direction.z;
    if (!std::isfinite(distance) || distance < 0.0) return {};
    const Ogre::Vector3 point = ray.getPoint(distance);
    if (!std::isfinite(point.x) || !std::isfinite(point.y)) return {};
    polygon << QPointF(point.x, point.y);
  }
  return polygon;
}

void RvizEmbedWidget::updateSelectionOutline(const QPoint& end) {
  const QRectF rect = QRectF(QPointF(box_select_start_), QPointF(end)).normalized();
  if (rect.isEmpty() || render_panel_->width() <= 0 || render_panel_->height() <= 0) {
    hideSelectionOutline();
    return;
  }

  if (!selection_outline_) {
    selection_material_name_ = QStringLiteral("forklift_nav/screen_selection_%1")
                                   .arg(reinterpret_cast<quintptr>(this), 0, 16);
    const auto material = Ogre::MaterialManager::getSingleton().create(
        selection_material_name_.toStdString(), Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
    material->setLightingEnabled(false);
    material->setDepthCheckEnabled(false);
    material->setDepthWriteEnabled(false);
    material->setCullingMode(Ogre::CULL_NONE);
    material->getTechnique(0)->getPass(0)->setVertexColourTracking(Ogre::TVC_DIFFUSE);

    selection_outline_ = manager_->getSceneManager()->createManualObject();
    selection_outline_->setDynamic(true);
    selection_outline_->setUseIdentityView(true);
    selection_outline_->setUseIdentityProjection(true);
    selection_outline_->setRenderQueueGroup(Ogre::RENDER_QUEUE_OVERLAY);
    selection_outline_->setQueryFlags(0);
    selection_outline_->estimateVertexCount(16);
    selection_outline_->estimateIndexCount(24);
    manager_->getSceneManager()->getRootSceneNode()->attachObject(selection_outline_);
  }

  // Draw only four screen-space strips in Ogre; Qt transparency over the native GL window is unreliable.
  const qreal thickness = std::min({qreal(2), rect.width(), rect.height()});
  const QRectF edges[] = {
      QRectF(rect.left(), rect.top(), rect.width(), thickness),
      QRectF(rect.left(), rect.bottom() - thickness, rect.width(), thickness),
      QRectF(rect.left(), rect.top(), thickness, rect.height()),
      QRectF(rect.right() - thickness, rect.top(), thickness, rect.height())};
  if (selection_outline_->getNumSections() == 0) {
    selection_outline_->begin(selection_material_name_.toStdString(), Ogre::RenderOperation::OT_TRIANGLE_LIST);
  } else {
    selection_outline_->beginUpdate(0);
  }
  unsigned int vertex = 0;
  for (const QRectF& edge : edges) {
    for (const QPointF& corner : {edge.topLeft(), edge.topRight(), edge.bottomRight(), edge.bottomLeft()}) {
      selection_outline_->position(2.0 * corner.x() / render_panel_->width() - 1.0,
                                   1.0 - 2.0 * corner.y() / render_panel_->height(), 0.0);
      selection_outline_->colour(0.1f, 0.65f, 1.0f, 1.0f);
    }
    selection_outline_->quad(vertex, vertex + 1, vertex + 2, vertex + 3);
    vertex += 4;
  }
  selection_outline_->end();
  selection_outline_->setBoundingBox(Ogre::AxisAlignedBox::BOX_INFINITE);
  selection_outline_->setVisible(true);
  manager_->queueRender();
}

void RvizEmbedWidget::hideSelectionOutline() {
  if (!selection_outline_ || !selection_outline_->isVisible()) return;
  selection_outline_->setVisible(false);
  manager_->queueRender();
}

void RvizEmbedWidget::cancelBoxSelection() {
  hideSelectionOutline();
  ctrl_click_pending_ = false;
  if (!box_select_drag_active_) return;
  box_select_drag_active_ = false;
  pointer_drag_active_ = false;
  updateContinuousRenderingRequirement();
  emit boxSelectCanceled();
}

// 参考 QRviz 的 eventFilter 实现方式 - 直接在 render_panel_ 上拦截
bool RvizEmbedWidget::eventFilter(QObject* obj, QEvent* event) {
  // 只处理 render_panel_ 的事件
  if (obj != render_panel_) {
    return QWidget::eventFilter(obj, event);
  }

  QEvent::Type type = event->type();
  if (type == QEvent::Hide || type == QEvent::FocusOut ||
      type == QEvent::WindowDeactivate || type == QEvent::Resize) {
    cancelBoxSelection();
  }
  if (box_select_drag_active_ && type == QEvent::Wheel) {
    event->accept();
    return true;
  }
  if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease ||
      type == QEvent::MouseMove || type == QEvent::Wheel ||
      type == QEvent::FocusIn || type == QEvent::Resize) {
    wakeRendering();
  }

  // 处理鼠标按下事件 - 关键拦截点
  if (type == QEvent::MouseButtonPress) {
    QMouseEvent* mouseEvent = static_cast<QMouseEvent*>(event);
    pointer_drag_active_ = true;
    updateContinuousRenderingRequirement();
    bool hasCtrl = (mouseEvent->modifiers() & Qt::ControlModifier);
    bool isLeftBtn = (mouseEvent->button() == Qt::LeftButton);
    bool isRightBtn = (mouseEvent->button() == Qt::RightButton);

    if (measure_mode_active_ && (isLeftBtn || isRightBtn)) {
      event->accept();
      if (isLeftBtn) emit leftClickSignal(screenToWorld(mouseEvent->pos()));
      return true;
    }

    LOG_DEBUG("RvizEmbedWidget::eventFilter: MouseButtonPress ctrl=%d left=%d right=%d editMode=%d",
             hasCtrl ? 1 : 0, isLeftBtn ? 1 : 0, isRightBtn ? 1 : 0, editModeActive_ ? 1 : 0);

    // Ctrl+左键：优先尝试曲线控制点拖拽，若未命中则等移动超过阈值才升级为框选，
    // 否则松手时按「Ctrl+单击」切换站点选中状态。
    if (hasCtrl && isLeftBtn && editModeActive_) {
      QPointF worldPos = screenToWorld(mouseEvent->pos());

      emit curveControlPointClicked(worldPos, true);
      LOG_INFO("RvizEmbedWidget::eventFilter: Ctrl+Left intercepted, emitting curveControlPointClicked");

      // 仅当上层确认已进入控制点拖拽时，才阻止框选/点选
      if (curve_control_drag_active_) {
        LOG_INFO("RvizEmbedWidget::eventFilter: Curve control drag confirmed, skipping box selection");
        event->accept();
        return true;
      }

      ctrl_click_pending_ = true;
      ctrl_click_press_pos_ = mouseEvent->pos();
      updateContinuousRenderingRequirement();
      LOG_DEBUG("RvizEmbedWidget::eventFilter: Ctrl+Left pending click at (%d, %d)",
                ctrl_click_press_pos_.x(), ctrl_click_press_pos_.y());

      event->accept();
      return true;  // 关键：返回 true 阻止事件继续传递
    }

    // 编辑模式下：普通左键（不按Ctrl）- 发送信号用于取消高亮
    if (!hasCtrl && isLeftBtn && editModeActive_) {
      LOG_DEBUG("RvizEmbedWidget::eventFilter: Left click without Ctrl in edit mode.");
      QPointF worldPos = screenToWorld(mouseEvent->pos());
      if (curve_control_mode_active_) {
        emit curveControlPointClicked(worldPos, false);
        if (curve_control_drag_active_) {
          event->accept();
          return true;
        }
      }
      emit leftClickSignal(worldPos);
      // 不拦截事件，让RViz正常处理
    }

    // 编辑模式下：右键 - 发送信号用于显示上下文菜单
    if (isRightBtn && editModeActive_) {
      LOG_DEBUG("RvizEmbedWidget::eventFilter: Right click in edit mode.");
      event->accept();
      QPointF worldPos = screenToWorld(mouseEvent->pos());
      emit rightClickSignal(worldPos, mouseEvent->globalPos());
      return true;  // 拦截右键，防止显示RViz默认菜单
    }
  }

  // 处理鼠标释放事件
  if (type == QEvent::MouseButtonRelease) {
    QMouseEvent* mouseEvent = static_cast<QMouseEvent*>(event);
    pointer_drag_active_ = false;
    updateContinuousRenderingRequirement();
    bool isLeftBtn = (mouseEvent->button() == Qt::LeftButton);
    bool hasCtrl = (mouseEvent->modifiers() & Qt::ControlModifier);

    LOG_INFO("RvizEmbedWidget::eventFilter: MouseRelease left=%d ctrl=%d editMode=%d boxDrag=%d curveDrag=%d",
             isLeftBtn ? 1 : 0, hasCtrl ? 1 : 0, editModeActive_ ? 1 : 0, box_select_drag_active_ ? 1 : 0,
             curve_control_drag_active_ ? 1 : 0);

    // 【新增】曲线控制拖拽结束：左键松开时清除标志
    if (isLeftBtn && curve_control_drag_active_) {
      LOG_INFO("RvizEmbedWidget::eventFilter: Clearing curve control drag flag on left button release");
      curve_control_drag_active_ = false;
      updateContinuousRenderingRequirement();
      emit curveControlDragEnded();
    }

    // 框选结束：仅要求左键松开且此前已发起框选
    if (isLeftBtn && editModeActive_ && box_select_drag_active_) {
      LOG_INFO("RvizEmbedWidget::eventFilter: === BOX SELECT FINISH === emitting boxSelectFinished");
      emit boxSelectUpdated(mouseEvent->pos());
      hideSelectionOutline();
      box_select_drag_active_ = false;
      updateContinuousRenderingRequirement();
      event->accept();
      emit boxSelectFinished(std::vector<int>());
      return true;
    }

    // Ctrl+左键单击（未超过拖拽阈值）：切换该站点选中状态
    if (isLeftBtn && editModeActive_ && ctrl_click_pending_) {
      ctrl_click_pending_ = false;
      updateContinuousRenderingRequirement();
      LOG_INFO("RvizEmbedWidget::eventFilter: === CTRL CLICK === emitting ctrlClickSignal");
      event->accept();
      emit ctrlClickSignal(screenToWorld(mouseEvent->pos()), mouseEvent->pos());
      return true;
    }

    if (isLeftBtn) {
      LOG_WARN("RvizEmbedWidget::eventFilter: skip finish - left=%d editMode=%d boxDrag=%d",
               isLeftBtn ? 1 : 0, editModeActive_ ? 1 : 0, box_select_drag_active_ ? 1 : 0);
    }
  }

  // 处理鼠标移动事件
  if (type == QEvent::MouseMove) {
    QMouseEvent* mouseEvent = static_cast<QMouseEvent*>(event);
    const QPointF worldPos = screenToWorld(mouseEvent->pos());
    emit worldMouseMovedSignal(worldPos);

    if (measure_mode_active_) {
      event->accept();
      return true;
    }

    // Ctrl+单击候选：移动超过系统拖拽阈值才升级为框选
    if (editModeActive_ && ctrl_click_pending_ &&
        (mouseEvent->buttons() & Qt::LeftButton)) {
      const int dragDistance =
          (mouseEvent->pos() - ctrl_click_press_pos_).manhattanLength();
      if (dragDistance >= QApplication::startDragDistance()) {
        ctrl_click_pending_ = false;
        box_select_drag_active_ = true;
        box_select_start_ = ctrl_click_press_pos_;
        hideSelectionOutline();
        updateContinuousRenderingRequirement();
        emit boxSelectStarted(box_select_start_);
        LOG_INFO("RvizEmbedWidget::eventFilter: Ctrl+Left promoted to box selection");
      }
    }

    // 仅在「框选拖拽中且左键仍按下」时更新矩形；不依赖 Ctrl 仍按住，避免松 Ctrl 后仍误发
    if (editModeActive_ && box_select_drag_active_ &&
        (mouseEvent->buttons() & Qt::LeftButton)) {
      updateSelectionOutline(mouseEvent->pos());
      emit boxSelectUpdated(mouseEvent->pos());
      return true;
    }
    if (box_select_drag_active_) cancelBoxSelection();

    // 【修改】曲线控制模式下的鼠标移动 - 只有在拖拽标志为true时才发送
    if (editModeActive_ && curve_control_mode_active_ && curve_control_drag_active_) {
      emit curveControlMouseMoved(mouseEvent->pos());
    }
  }

  // 处理键盘事件
  if (type == QEvent::KeyPress) {
    QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
    if (keyEvent->key() == Qt::Key_Escape) cancelBoxSelection();
    emit keyPressedSignal(keyEvent->key(), keyEvent->modifiers());
    if (keyEvent->key() == Qt::Key_Control) {
      ctrl_interact_enabled_ = true;
      LOG_INFO("RvizEmbedWidget::eventFilter: Ctrl pressed");
    } else if (keyEvent->key() == Qt::Key_Shift) {
      // 转发 Shift 键到 EditorModeWidget
      LOG_INFO("RvizEmbedWidget::eventFilter: Shift pressed, forwarding");
    } else if (keyEvent->key() == Qt::Key_Tab) {
      // 转发 Tab 键到 EditorModeWidget
      LOG_INFO("RvizEmbedWidget::eventFilter: Tab pressed, forwarding");
    }
  } else if (type == QEvent::KeyRelease) {
    QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
    emit keyReleasedSignal(keyEvent->key(), keyEvent->modifiers());
    if (keyEvent->key() == Qt::Key_Control) {
      ctrl_interact_enabled_ = false;
      LOG_INFO("RvizEmbedWidget::eventFilter: Ctrl released");
    } else if (keyEvent->key() == Qt::Key_Shift) {
      LOG_INFO("RvizEmbedWidget::eventFilter: Shift released");
    }
  }

  // 其他事件正常传递给父类
  return QWidget::eventFilter(obj, event);
}

void RvizEmbedWidget::mousePressEvent(QMouseEvent* event) {
  LOG_INFO("RvizEmbedWidget::mousePressEvent: ctrl=%d left=%d",
           (event->modifiers() & Qt::ControlModifier) ? 1 : 0,
           (event->button() == Qt::LeftButton) ? 1 : 0);

  // Ctrl+左键：只发送信号，不传递给 RViz
  if ((event->modifiers() & Qt::ControlModifier) && event->button() == Qt::LeftButton) {
    event->accept();
    emit mousePressedSignal(event);
    return;
  }

  QWidget::mousePressEvent(event);
}

void RvizEmbedWidget::mouseReleaseEvent(QMouseEvent* event) {
  if ((event->modifiers() & Qt::ControlModifier) && event->button() == Qt::LeftButton) {
    event->accept();
    emit mouseReleasedSignal(event);
    return;
  }

  QWidget::mouseReleaseEvent(event);
}

void RvizEmbedWidget::mouseMoveEvent(QMouseEvent* event) {
  // 编辑模式或测距模式下，始终发送鼠标移动信号
  if (editModeActive_) {
    event->accept();
    emit mouseMovedSignal(event);
    return;
  }

  if ((event->modifiers() & Qt::ControlModifier)) {
    event->accept();
    emit mouseMovedSignal(event);
    return;
  }

  QWidget::mouseMoveEvent(event);
}

void RvizEmbedWidget::forceRefresh() {
  if (render_panel_ && manager_) {
    wakeRendering();
    // 强制立即重绘
    render_panel_->repaint();
  }
}

void RvizEmbedWidget::focusRenderPanel() {
  if (render_panel_) {
    render_panel_->setFocus();
  }
}

void RvizEmbedWidget::setRenderingActive(bool active) {
  if (!active) cancelBoxSelection();
  if (!manager_ || rendering_active_ == active) return;
  rendering_active_ = active;
  render_activity_.setVisible(active);
  if (active) {
    wakeRendering();
    if (render_panel_) render_panel_->update();
  } else {
    rviz_idle_timer_->stop();
    applyRenderingState();
  }
}

void RvizEmbedWidget::setPointCloudDisplayMode(PointCloudDisplayMode mode,
                                               bool importedDataAvailable) {
  pointcloud_display_mode_ = mode;
  imported_data_available_ = importedDataAvailable;
  const PointCloudDisplaySelection selection =
      resolvePointCloudDisplayMode(mode, importedDataAvailable);
  if (external_pointcloud_display_) {
    external_pointcloud_display_->setEnabled(selection.external);
  }
  if (imported_pointcloud_display_) {
    imported_pointcloud_display_->setEnabled(selection.imported);
  }
  updateContinuousRenderingRequirement();
  wakeRendering();
}

bool RvizEmbedWidget::externalPointCloudDisplayEnabled() const {
  return external_pointcloud_display_ && external_pointcloud_display_->isEnabled();
}

bool RvizEmbedWidget::importedPointCloudDisplayEnabled() const {
  return imported_pointcloud_display_ && imported_pointcloud_display_->isEnabled();
}

void RvizEmbedWidget::toggleView() {
  if (!manager_) return;
  cancelBoxSelection();

  rviz::ViewManager* vm = manager_->getViewManager();
  if (!vm) return;

  // 在 TopDownOrtho 和 XYOrbit 之间切换
  if (currentViewType_ == "rviz/TopDownOrtho") {
    currentViewType_ = "rviz/XYOrbit";
  } else {
    currentViewType_ = "rviz/TopDownOrtho";
  }

  vm->setCurrentViewControllerType(currentViewType_);
  rviz::ViewController* vc = vm->getCurrent();
  if (vc) {
    vc->subProp("Target Frame")->setValue("map");
  }

  wakeRendering();
  LOG_INFO("RvizEmbedWidget: Switched to view type: %s", currentViewType_.toStdString().c_str());
}

void RvizEmbedWidget::setViewType(const QString& viewType) {
  if (!manager_ || viewType.isEmpty()) return;
  cancelBoxSelection();

  rviz::ViewManager* vm = manager_->getViewManager();
  if (!vm) return;

  // 保存当前视角中心
  geometry_msgs::Point oldCenter = getViewCenter();

  currentViewType_ = viewType;
  vm->setCurrentViewControllerType(currentViewType_);
  rviz::ViewController* vc = vm->getCurrent();
  if (vc) {
    vc->subProp("Target Frame")->setValue("map");

    // 恢复视角中心
    if (oldCenter.x != 0.0 || oldCenter.y != 0.0 || oldCenter.z != 0.0) {
      Ogre::Vector3 target(oldCenter.x, oldCenter.y, oldCenter.z);
      vc->lookAt(target);
    }
  }

  wakeRendering();
  LOG_INFO("RvizEmbedWidget: Set view type to: %s", currentViewType_.toStdString().c_str());
}

geometry_msgs::Point RvizEmbedWidget::getViewCenter() const {
  geometry_msgs::Point point;
  if (!manager_) return point;

  rviz::ViewManager* vm = manager_->getViewManager();
  if (!vm) return point;

  rviz::ViewController* vc = vm->getCurrent();
  if (!vc) return point;

  Ogre::Vector3 position = vc->getCamera()->getPosition();
  Ogre::Quaternion orientation = vc->getCamera()->getOrientation();

  point.x = position.x;
  point.y = position.y;
  point.z = position.z;
  return point;
}

void RvizEmbedWidget::focusOnRegion(double minX, double minY, double maxX, double maxY) {
  if (!manager_) return;

  rviz::ViewManager* vm = manager_->getViewManager();
  if (!vm) return;

  rviz::ViewController* vc = vm->getCurrent();
  if (!vc) return;

  // 计算区域中心和尺寸
  double centerX = (minX + maxX) / 2.0;
  double centerY = (minY + maxY) / 2.0;
  double width = maxX - minX;
  double height = maxY - minY;

  // 聚焦到中心点
  Ogre::Vector3 target(centerX, centerY, 0.0);
  vc->lookAt(target);

  // 计算缩放比例
  double scale = 1.0;  // 默认值

  // 调整缩放（对于 TopDownOrtho，调整 scale 属性）
  if (currentViewType_ == "rviz/TopDownOrtho") {
    // 获取视口尺寸
    int viewportWidth = render_panel_->width();
    int viewportHeight = render_panel_->height();
    if (viewportWidth <= 0 || viewportHeight <= 0) {
      viewportWidth = 800;
      viewportHeight = 600;
    }

    // TopDownOrtho 的 scale 含义：scale = 像素/世界单位
    // 即 1 个世界单位在屏幕上占据 scale 个像素
    // scale 越大，内容显示越大（视野越小）
    //
    // 目标：让内容的宽度和高度都能尽量铺满屏幕的 90%
    // scale = viewportPixels / contentSize
    // 对于横向区域：scale = (viewportWidth * 0.9) / width
    // 对于纵向区域：scale = (viewportHeight * 0.9) / height
    // 取较大值，确保两个方向都能达到 90%
    double scaleW = (viewportWidth * 0.9) / width;
    double scaleH = (viewportHeight * 0.9) / height;
    scale = std::min(scaleW, scaleH);  // 取较小的 scale，确保内容不会超出边界

    // 限制 scale 范围，防止过大或过小
    scale = std::max(0.5, std::min(scale, 500.0));
    vc->subProp("Scale")->setValue(scale);
  }

  wakeRendering();
  LOG_DEBUG("RvizEmbedWidget: Focused on region (%.2f, %.2f) size w=%.2f h=%.2f, scale %.2f",
            centerX, centerY, width, height, scale);
}


void applyVehicleModelTransform(RvizEmbedWidget& widget,
                                const VehicleModelTransform& transform) {
  widget.setVehicleModelTransform(transform.offsetX, transform.offsetY, transform.offsetZ,
                                  transform.roll, transform.pitch, transform.yaw,
                                  transform.scale, transform.color, transform.baseLinkScale);
}

void RvizEmbedWidget::setVehicleModelFile(const QString& path) {
  const QString trimmed = path.trimmed();
  const bool readable = !trimmed.isEmpty() && QFileInfo(trimmed).isReadable();
  const QString resolved = readable ? QFileInfo(trimmed).absoluteFilePath() : QString();
  if (vehicle_model_file_ == resolved) {
    if (!resolved.isEmpty()) {
      refreshVehicleModelNode();
      updateVehicleModelPose();
      if (manager_) manager_->queueRender();
    }
    return;
  }
  destroyVehicleModelNode();
  vehicle_model_file_ = resolved;
  createVehicleModelNode();
  if (manager_) manager_->queueRender();
}

void RvizEmbedWidget::setBaseLinkDisplayScale(double multiplier) {
  // 只缩放坐标轴标记，不改变任何 TF 数据。
  // 与对话框范围（0.1~20）保持一致，避免配置被手工改成极端值时坐标系淹没视野。
  double clamped = std::isfinite(multiplier) ? multiplier : 1.0;
  clamped = std::max(0.1, std::min(clamped, 20.0));
  if (std::fabs(clamped - multiplier) > 1e-9) {
    LOG_WARN("RvizEmbedWidget: base_link 显示倍率 %.3f 超出范围，已收敛为 %.3f", multiplier,
             clamped);
  }
  vehicle_base_link_scale_ = clamped;
  auto applyScale = [clamped](rviz::Display* display, double baseScale) {
    if (!display) return;
    if (rviz::Property* property = display->subProp("Marker Scale")) {
      property->setValue(baseScale * clamped);
    }
  };
  // BaseLinkOnly：直接缩放唯一的 base_link 显示。
  applyScale(base_link_tf_display_, FORKLIFT_TF_MARKER_SCALE_BASE_LINK);
  // FullTree：只缩放专门承载 base_link 的独立显示，整树保持原始大小。
  applyScale(full_tree_base_link_display_, FORKLIFT_TF_MARKER_SCALE_FULL_TREE);
  if (manager_) manager_->queueRender();
}

void RvizEmbedWidget::setVehicleModelTransform(double offsetX, double offsetY, double offsetZ,
                                               double roll, double pitch, double yaw,
                                               double scaleFactor, const QColor& color,
                                               double baseLinkScale) {
  setBaseLinkDisplayScale(baseLinkScale);
  vehicle_model_offset_x_ = offsetX;
  vehicle_model_offset_y_ = offsetY;
  vehicle_model_offset_z_ = offsetZ;
  vehicle_model_roll_deg_ = roll;
  vehicle_model_pitch_deg_ = pitch;
  vehicle_model_yaw_deg_ = yaw;
  vehicle_model_scale_ = scaleFactor;
  const bool colorChanged = vehicle_model_color_ != color;
  vehicle_model_color_ = color.isValid() ? color : QColor(255, 0, 0);
  if (colorChanged) {
    // 只更新已有材质，避免重建实体。
    applyVehicleModelColourToMaterial();
  }
  createVehicleModelNode();
  refreshVehicleModelNode();
  updateVehicleModelPose();
  if (manager_) manager_->queueRender();
}

void RvizEmbedWidget::vehicleModelTransform(double& offsetX, double& offsetY, double& offsetZ,
                                            double& roll, double& pitch, double& yaw,
                                            double& scaleFactor, QColor& color,
                                            double& baseLinkScale) const {
  offsetX = vehicle_model_offset_x_;
  offsetY = vehicle_model_offset_y_;
  offsetZ = vehicle_model_offset_z_;
  roll = vehicle_model_roll_deg_;
  pitch = vehicle_model_pitch_deg_;
  yaw = vehicle_model_yaw_deg_;
  scaleFactor = vehicle_model_scale_;
  color = vehicle_model_color_;
  baseLinkScale = vehicle_base_link_scale_;
}

void RvizEmbedWidget::applyVehicleModelColourToMaterial() {
  if (vehicle_model_material_name_.isEmpty()) return;
  Ogre::MaterialPtr material = Ogre::MaterialManager::getSingleton().getByName(
      vehicle_model_material_name_.toStdString());
  if (material.isNull()) return;

  // MaterialManager::create() 产出的材质不含 technique/pass，必须显式创建，
  // 否则 getTechnique(0) 会触发 Ogre 断言。
  if (material->getNumTechniques() == 0) material->createTechnique();
  Ogre::Technique* technique = material->getTechnique(0);
  if (technique->getNumPasses() == 0) technique->createPass();
  Ogre::Pass* pass = technique->getPass(0);

  const Ogre::ColourValue color = vehicleModelColour();
  material->setLightingEnabled(true);
  material->setCullingMode(Ogre::CULL_NONE);
  material->setReceiveShadows(false);
  material->setDepthCheckEnabled(true);
  material->setDepthWriteEnabled(true);
  // 光照开启时用 ambient/diffuse 着色；ambient 与自发光都设为该颜色，
  // 因此即使场景灯光很暗，模型仍是纯色。
  // Pass 级也显式设置一遍，避免 Material 级 setter 只在“已存在”的 pass 上生效的差异。
  pass->setLightingEnabled(true);
  pass->setCullingMode(Ogre::CULL_NONE);
  pass->setDepthCheckEnabled(true);
  pass->setDepthWriteEnabled(true);
  pass->setAmbient(color);
  pass->setDiffuse(color);
  pass->setSpecular(Ogre::ColourValue::Black);
  pass->setSelfIllumination(color);
  pass->setVertexColourTracking(Ogre::TVC_NONE);
  // 关闭纹理，避免模型自带贴图把纯色盖掉（空白/背面同样显示该颜色）。
  pass->removeAllTextureUnitStates();
  // 只需编译；不调用 load()，避免在无可用渲染系统时抛错。
  material->compile();
}

Ogre::ColourValue RvizEmbedWidget::vehicleModelColour() const {
  const QColor color = vehicle_model_color_.isValid() ? vehicle_model_color_
                                                       : QColor(255, 0, 0);
  return Ogre::ColourValue(static_cast<Ogre::Real>(color.redF()),
                           static_cast<Ogre::Real>(color.greenF()),
                           static_cast<Ogre::Real>(color.blueF()), 1.0f);
}


void RvizEmbedWidget::createVehicleModelNode() {
  if (vehicle_model_entity_ || vehicle_model_file_.isEmpty() || !manager_) return;
  Ogre::SceneManager* scene = manager_->getSceneManager();
  if (!scene) return;

  Ogre::MeshPtr mesh;
  try {
    // STL/DAE/OBJ 走与 RViz 相同的加载器，支持本地 file:// 路径。
    mesh = rviz::loadMeshFromResource(
        QUrl::fromLocalFile(vehicle_model_file_).toString().toStdString());
  } catch (const std::exception& error) {
    LOG_ERROR("RvizEmbedWidget: 车体模型加载失败 %s：%s",
              vehicle_model_file_.toStdString().c_str(), error.what());
    return;
  }
  if (mesh.isNull()) {
    LOG_ERROR("RvizEmbedWidget: 车体模型加载失败 %s",
              vehicle_model_file_.toStdString().c_str());
    return;
  }

  // 双面纯色材质：颜色由“调整模型位置”对话框选择（默认红色）。
  // 光照保持开启（与 RViz 自带 Marker 一致），ambient/diffuse/自发光都设为所选颜色，
  // 因此不依赖场景灯光；CULL_NONE 让背面、内部以及网格上的空白/透空区域
  // 同样填充该颜色，不会露出背景。
  vehicle_model_material_name_ = QStringLiteral("forklift_nav/vehicle_model_%1")
                                     .arg(reinterpret_cast<quintptr>(this), 0, 16);
  Ogre::MaterialManager::getSingleton().remove(vehicle_model_material_name_.toStdString());
  Ogre::MaterialPtr material = Ogre::MaterialManager::getSingleton().create(
      vehicle_model_material_name_.toStdString(),
      Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
  applyVehicleModelColourToMaterial();
  {
    Ogre::Technique* technique = material->getTechnique(0);
    Ogre::Pass* check = technique->getPass(0);
    LOG_INFO("RvizEmbedWidget: 车体材质 光照=%d 环境色=(%.2f,%.2f,%.2f) "
             "自发光=(%.2f,%.2f,%.2f) 贴图单元=%u",
             check->getLightingEnabled() ? 1 : 0, check->getAmbient().r,
             check->getAmbient().g, check->getAmbient().b,
             check->getSelfIllumination().r, check->getSelfIllumination().g,
             check->getSelfIllumination().b, check->getNumTextureUnitStates());
  }

  const std::string entity_name =
      "forklift_nav/vehicle_model_entity_" +
      std::to_string(reinterpret_cast<quintptr>(this));
  vehicle_model_entity_ = scene->createEntity(entity_name, mesh);
  if (!vehicle_model_entity_) return;
  vehicle_model_entity_->setCastShadows(false);
  vehicle_model_entity_->setMaterialName(vehicle_model_material_name_.toStdString());
  for (unsigned int index = 0; index < vehicle_model_entity_->getNumSubEntities(); ++index) {
    Ogre::SubEntity* sub = vehicle_model_entity_->getSubEntity(index);
    sub->setMaterialName(vehicle_model_material_name_.toStdString());
    sub->setMaterial(material);
    LOG_INFO("RvizEmbedWidget: 子实体 %u 材质=%s", index, sub->getMaterialName().c_str());
  }
  LOG_INFO("RvizEmbedWidget: 车体模型材质已应用 %s（%u 个子实体，颜色 #%06x）",
           vehicle_model_material_name_.toStdString().c_str(),
           vehicle_model_entity_->getNumSubEntities(),
           vehicle_model_color_.rgb() & 0xffffff);

  vehicle_model_frame_node_ = scene->getRootSceneNode()->createChildSceneNode();
  vehicle_model_node_ = vehicle_model_frame_node_->createChildSceneNode();
  vehicle_model_node_->attachObject(vehicle_model_entity_);

  if (!vehicle_model_watcher_) {
    vehicle_model_watcher_ = new QFileSystemWatcher(this);
    connect(vehicle_model_watcher_, &QFileSystemWatcher::fileChanged, this,
            [this](const QString&) { reloadVehicleModelFromDisk(); });
  }
  if (!vehicle_model_watcher_->files().contains(vehicle_model_file_)) {
    vehicle_model_watcher_->addPath(vehicle_model_file_);
  }

  if (!vehicle_model_pose_timer_) {
    vehicle_model_pose_timer_ = new QTimer(this);
    vehicle_model_pose_timer_->setInterval(50);
    connect(vehicle_model_pose_timer_, &QTimer::timeout, this,
            [this]() { updateVehicleModelPose(); });
  }
  vehicle_model_pose_timer_->start();

  refreshVehicleModelNode();
  updateVehicleModelPose();
  LOG_INFO("RvizEmbedWidget: 车体模型已加载 %s",
           vehicle_model_file_.toStdString().c_str());
}

void RvizEmbedWidget::reloadVehicleModelFromDisk() {
  if (vehicle_model_file_.isEmpty()) return;
  // 编辑器/拷贝工具常以“删除 + 重命名”方式替换文件，此刻可能短暂不存在。
  if (!QFileInfo::exists(vehicle_model_file_)) {
    QTimer::singleShot(200, this, [this]() {
      if (!vehicle_model_file_.isEmpty() && QFileInfo::exists(vehicle_model_file_)) {
        reloadVehicleModelFromDisk();
      }
    });
    return;
  }
  // 释放旧实体与 Ogre 缓存的网格，避免继续显示旧内容。
  destroyVehicleModelNode();
  Ogre::MeshManager::getSingleton().remove(
      QUrl::fromLocalFile(vehicle_model_file_).toString().toStdString());
  createVehicleModelNode();
  // Qt 在文件被替换后会移除监视路径，需要重新登记。
  if (vehicle_model_watcher_ &&
      !vehicle_model_watcher_->files().contains(vehicle_model_file_)) {
    vehicle_model_watcher_->addPath(vehicle_model_file_);
  }
  if (manager_) manager_->queueRender();
  LOG_INFO("RvizEmbedWidget: 检测到模型文件变化，已重新加载 %s",
           vehicle_model_file_.toStdString().c_str());
}

void RvizEmbedWidget::destroyVehicleModelNode() {
  if (vehicle_model_pose_timer_) vehicle_model_pose_timer_->stop();
  if (!manager_) return;
  Ogre::SceneManager* scene = manager_->getSceneManager();
  if (!scene) return;
  if (vehicle_model_entity_) {
    if (vehicle_model_node_) vehicle_model_node_->detachObject(vehicle_model_entity_);
    scene->destroyEntity(vehicle_model_entity_);
    vehicle_model_entity_ = nullptr;
  }
  if (vehicle_model_node_) {
    scene->destroySceneNode(vehicle_model_node_);
    vehicle_model_node_ = nullptr;
  }
  if (vehicle_model_frame_node_) {
    scene->destroySceneNode(vehicle_model_frame_node_);
    vehicle_model_frame_node_ = nullptr;
  }
  if (!vehicle_model_material_name_.isEmpty()) {
    Ogre::MaterialManager::getSingleton().remove(vehicle_model_material_name_.toStdString());
    vehicle_model_material_name_.clear();
  }
}

/** 依据包围盒与手动调整量计算模型的本地位姿（相对 base_link）。 */
void RvizEmbedWidget::refreshVehicleModelNode() {
  if (!vehicle_model_node_ || vehicle_model_file_.isEmpty()) return;

  const MeshInfo info = readStlInfo(vehicle_model_file_);
  // 界面输入倍数 x 统一按 x*0.001 作用于模型数据（毫米模型转米）。
  double uniformScale = vehicle_model_scale_ * 0.001;
  if (uniformScale <= 0.0) uniformScale = 0.001;

  // 竖直跨度更大的那一半视为车头（通常是门架），使其朝 base_link 的 +X。
  double autoYaw = 0.0;
  if (info.valid && (info.max[1] - info.min[1]) > (info.max[0] - info.min[0])) {
    const bool frontAtLowY = info.extentZLeftHalf >= info.extentZRightHalf;
    autoYaw = frontAtLowY ? M_PI_2 : -M_PI_2;
  }
  const double yaw = autoYaw + vehicle_model_yaw_deg_ * M_PI / 180.0;
  const double pitch = vehicle_model_pitch_deg_ * M_PI / 180.0;
  const double roll = vehicle_model_roll_deg_ * M_PI / 180.0;

  double offsetX = vehicle_model_offset_x_;
  double offsetY = vehicle_model_offset_y_;
  double offsetZ = vehicle_model_offset_z_;

  const double cr = std::cos(roll), sr = std::sin(roll);
  const double cp = std::cos(pitch), sp = std::sin(pitch);
  const double cy = std::cos(yaw), sy = std::sin(yaw);
  const double r00 = cy * cp;
  const double r01 = cy * sp * sr - sy * cr;
  const double r02 = cy * sp * cr + sy * sr;
  const double r10 = sy * cp;
  const double r11 = sy * sp * sr + cy * cr;
  const double r12 = sy * sp * cr - cy * sr;
  const double r20 = -sp;
  const double r21 = cp * sr;
  const double r22 = cp * cr;

  if (info.valid) {
    double minX = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    double minY = std::numeric_limits<double>::max();
    double maxY = std::numeric_limits<double>::lowest();
    double minZ = std::numeric_limits<double>::max();
    for (double x : {info.min[0], info.max[0]}) {
      for (double y : {info.min[1], info.max[1]}) {
        for (double z : {info.min[2], info.max[2]}) {
          const double sx = x * uniformScale;
          const double sv = y * uniformScale;
          const double sz = z * uniformScale;
          const double tx = r00 * sx + r01 * sv + r02 * sz;
          const double ty = r10 * sx + r11 * sv + r12 * sz;
          const double tz = r20 * sx + r21 * sv + r22 * sz;
          minX = std::min(minX, tx);
          maxX = std::max(maxX, tx);
          minY = std::min(minY, ty);
          maxY = std::max(maxY, ty);
          minZ = std::min(minZ, tz);
        }
      }
    }
    // 默认让包围盒中心与底面归到 base_link 原点，再叠加手动偏移。
    offsetX -= (minX + maxX) / 2.0;
    offsetY -= (minY + maxY) / 2.0;
    offsetZ -= minZ;
  }

  const Ogre::Matrix3 rotation(
      static_cast<Ogre::Real>(r00), static_cast<Ogre::Real>(r01),
      static_cast<Ogre::Real>(r02),
      static_cast<Ogre::Real>(r10), static_cast<Ogre::Real>(r11),
      static_cast<Ogre::Real>(r12),
      static_cast<Ogre::Real>(r20), static_cast<Ogre::Real>(r21),
      static_cast<Ogre::Real>(r22));
  vehicle_model_node_->setScale(static_cast<Ogre::Real>(uniformScale),
                                static_cast<Ogre::Real>(uniformScale),
                                static_cast<Ogre::Real>(uniformScale));
  vehicle_model_node_->setOrientation(Ogre::Quaternion(rotation));
  vehicle_model_node_->setPosition(static_cast<Ogre::Real>(offsetX),
                                   static_cast<Ogre::Real>(offsetY),
                                   static_cast<Ogre::Real>(offsetZ));
  if (manager_) manager_->queueRender();
}

void RvizEmbedWidget::updateVehicleModelPose() {
  if (!vehicle_model_frame_node_ || !manager_) return;
  Ogre::Vector3 position;
  Ogre::Quaternion orientation;
  if (!manager_->getFrameManager()->getTransform("base_link", ros::Time(0), position,
                                                 orientation)) {
    vehicle_model_frame_node_->setVisible(false);
    return;
  }
  vehicle_model_frame_node_->setVisible(true);
  const bool moved =
      (vehicle_model_frame_node_->getPosition() - position).squaredLength() > 1e-9;
  const bool rotated = vehicle_model_frame_node_->getOrientation().Dot(orientation) < 0.9999999;
  if (!moved && !rotated) return;
  vehicle_model_frame_node_->setPosition(position);
  vehicle_model_frame_node_->setOrientation(orientation);
  manager_->queueRender();
}

void RvizEmbedWidget::wakeRendering() {
  if (!manager_ || !rendering_active_) return;
  render_activity_.wake();
  applyRenderingState();
  scheduleIdleStop();
}

void RvizEmbedWidget::updateContinuousRenderingRequirement() {
  const bool interactionActive = pointer_drag_active_ || box_select_drag_active_ ||
      curve_control_mode_active_ || curve_control_drag_active_ || measure_mode_active_;
  const bool dynamicPointCloud = externalPointCloudDisplayEnabled();
  const bool dynamicTf = tfDisplayRequiresContinuousRendering(tf_display_mode_) &&
      base_link_tf_display_ && base_link_tf_display_->isEnabled();
  render_activity_.setContinuousActivity(interactionActive || dynamicPointCloud || dynamicTf);
  applyRenderingState();
  scheduleIdleStop();
}

void RvizEmbedWidget::applyRenderingState() {
  if (!manager_) return;
  const bool shouldRun = render_activity_.shouldRender();
  if (shouldRun == rviz_updates_running_) return;
  if (shouldRun) manager_->startUpdate();
  else manager_->stopUpdate();
  rviz_updates_running_ = shouldRun;
}

void RvizEmbedWidget::scheduleIdleStop() {
  if (!rendering_active_ || !render_activity_.isAdaptive() ||
      render_activity_.hasContinuousActivity()) {
    rviz_idle_timer_->stop();
    return;
  }
  rviz_idle_timer_->start(rviz_idle_timeout_ms_);
}

}  // namespace forklift_nav
