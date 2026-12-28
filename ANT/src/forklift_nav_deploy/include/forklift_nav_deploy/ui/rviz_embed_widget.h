/**
 * @file rviz_embed_widget.h
 * @brief 将 RViz 渲染面板嵌入 Qt 窗口（全画布 3D 视图）
 */
#ifndef FORKLIFT_NAV_DEPLOY_RVIZ_EMBED_WIDGET_H
#define FORKLIFT_NAV_DEPLOY_RVIZ_EMBED_WIDGET_H

#include <QColor>
#include <QWidget>
#include <QString>
#include <QPoint>
#include <QPointF>
#include <QPolygonF>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QEvent>
#include <QFileSystemWatcher>
#include <QTimer>
#include <vector>
#include <geometry_msgs/Point.h>

#include "forklift_nav_deploy/ui/point_cloud_display_mode.h"
#include "forklift_nav_deploy/ui/rviz_render_activity.h"
#include "forklift_nav_deploy/ui/tf_display_mode.h"

namespace Ogre {
class ColourValue;
class Entity;
class ManualObject;
class SceneNode;
}

namespace rviz {
class Display;
class Property;
class RenderPanel;
class VisualizationManager;
class ViewController;
class ViewManager;
}

namespace forklift_nav {

struct VehicleModelTransform;

class RvizEmbedWidget : public QWidget {
  Q_OBJECT
public:
  /** @param package_relative_config 相对功能包根目录的配置路径，如 config/deploy_view.rviz */
  explicit RvizEmbedWidget(QWidget* parent = nullptr,
                            const QString& package_relative_config = QStringLiteral("config/deploy_view.rviz"),
                            const QString& marker_topic = QStringLiteral("map_markers"),
                            TfDisplayMode tf_display_mode = TfDisplayMode::FullTree);
  ~RvizEmbedWidget() override;

  rviz::VisualizationManager* manager() const { return manager_; }

  /** 加载 ROS1 格式 *.rviz 中的 Visualization Manager 段 */
  void loadVisualizationConfig(const QString& path);

  /** 主界面仅展示：关闭渲染区右键菜单等易触发编辑感的交互（��保留 MoveCamera 等视图操作） */
  void setDisplayOnly(bool display_only);

  /** 将视角聚焦到指定点位置（类似居中显示） */
  void focusOnPoint(const geometry_msgs::Point& point);
  /** 居中到指定点并设置俯视正交比例（逻辑像素/米）。 */
  void focusOnPointAtScale(const geometry_msgs::Point& point, double pixelsPerMeter);

  /**
   * @brief 将屏幕像素坐标转换为地图世界坐标
   * @param screenPos 屏幕像素坐标
   * @return QPointF 地图坐标系中的位置
   */
  QPointF screenToWorld(const QPoint& screenPos);

  /** Render-panel logical pixels to a four-corner selection on the map z=0 plane. */
  QPolygonF screenRectToMap(const QPoint& start, const QPoint& end) const;
  void cancelBoxSelection();

  /**
   * @brief 设置/获取当前编辑模式（用于控制框选功能是否启用）
   */
  void setEditModeActive(bool active);
  bool isEditModeActive() const { return editModeActive_; }

  /**
   * @brief 设置曲线控制模式（当曲线面板激活时启用，此时优先处理控制点拖拽而非框选）
   */
  void setCurveControlModeActive(bool active);
  bool isCurveControlModeActive() const { return curve_control_mode_active_; }

  void setMeasureModeActive(bool active);
  bool isMeasureModeActive() const { return measure_mode_active_; }

  /**
   * @brief 设置曲线控制拖拽激活状态
   */
  void setCurveControlDragActive(bool active);
  bool isCurveControlDragActive() const { return curve_control_drag_active_; }

  /**
   * @brief 强制结束所有临时交互拖拽状态
   */
  void resetInteractionState();

  /**
   * @brief 把键盘焦点交还给 RViz 渲染面板
   *
   * 编辑面板上的输入框（如整体旋转角度）编辑完成后，焦点仍留在输入框上，
   * 导致方向键/旋转键等快捷键无法触发。调用本方法把焦点还给渲染面板，
   * 使画布快捷键恢复生效。
   */
  void focusRenderPanel();

  /**
   * @brief 强制刷新 OpenGL 渲染，清除帧缓冲区（用于页面切换时消除残影）
   */
  void forceRefresh();

  /** 暂停或恢复 RViz 更新循环，协议页隐藏时避免继续占用 CPU。 */
  void setRenderingActive(bool active);

  /** 直接启用/禁用外部与导入点云的 RViz Display，不在应用层复制点云。 */
  void setPointCloudDisplayMode(PointCloudDisplayMode mode, bool importedDataAvailable);

  /**
   * @brief 设置车体显示模型文件（STL/DAE/OBJ），空路径表示不显示。
   *
   * 模型以 base_link 为坐标挂载：自动按包围盒判断毫米/米单位，
   * 将水平长轴对齐 base_link 的 +X，并把车宽中心与车底对齐到原点。
   */
  void setVehicleModelFile(const QString& path);
  QString vehicleModelFile() const { return vehicle_model_file_; }

  /**
   * @brief 设置车体显示模型的手动调整量（模型只是显示物，不影响 base_link 或地图数据）
   * @param offsetX/offsetY/offsetZ 相对默认居中位置的平移，单位米
   * @param roll/pitch/yaw 额外旋转，单位度
   * @param scaleFactor 界面输入的缩放倍数 x，内部按 x*0.001 作用于模型数据
   * @param color 模型显示颜色；双面渲染，背面与网格空白区域同样使用该颜色
   * @param baseLinkScale base_link 坐标轴显示大小倍率（1.0 = 默认）
   */
  void setVehicleModelTransform(double offsetX, double offsetY, double offsetZ,
                                double roll, double pitch, double yaw,
                                double scaleFactor, const QColor& color,
                                double baseLinkScale);
  /** @brief 当前手动调整量；顺序为 offset xyz、rpy（度）、scale、color、baseLinkScale */
  void vehicleModelTransform(double& offsetX, double& offsetY, double& offsetZ,
                             double& roll, double& pitch, double& yaw,
                             double& scaleFactor, QColor& color,
                             double& baseLinkScale) const;

  /**
   * @brief 设置 base_link 坐标轴的显示大小倍率（只影响显示，不改变 TF 数据）。
   * @param multiplier 1.0 = 默认大小
   */
  void setBaseLinkDisplayScale(double multiplier);
  double baseLinkDisplayScale() const { return vehicle_base_link_scale_; }
  PointCloudDisplayMode pointCloudDisplayMode() const { return pointcloud_display_mode_; }
  bool externalPointCloudDisplayEnabled() const;
  bool importedPointCloudDisplayEnabled() const;
  QString externalPointCloudTopic() const { return external_pointcloud_topic_; }
  QString importedPointCloudTopic() const { return imported_pointcloud_topic_; }
  TfDisplayMode tfDisplayMode() const { return tf_display_mode_; }

  /**
   * @brief 切换视角：TopDownOrtho <-> XYOrbit
   */
  void toggleView();
  /** 清除俯视正交的平面旋转角。 */
  void resetViewOrientation();

  /**
   * @brief 设置视角类型
   */
  void setViewType(const QString& viewType);

  /**
   * @brief 获取当前视角类型
   */
  QString getCurrentViewType() const { return currentViewType_; }

  /**
   * @brief 获取当前视角中心点的世界坐标
   * @return geometry_msgs::Point 视角中心的坐标
   */
  geometry_msgs::Point getViewCenter() const;

  /**
   * @brief 根据站点边界框自动调整视角和缩放，使所有点都能显示在视野中
   * @param minX 站点区域最小X坐标
   * @param minY 站点区域最小Y坐标
   * @param maxX 站点区域最大X坐标
   * @param maxY 站点区域最大Y坐标
   */
  void focusOnRegion(double minX, double minY, double maxX, double maxY);

signals:
  /** 转发鼠标按下事件（带Ctrl修饰符检测） */
  void mousePressedSignal(QMouseEvent* event);
  /** 转发鼠标释放事件 */
  void mouseReleasedSignal(QMouseEvent* event);
  /** 转发鼠标移动事件 */
  void mouseMovedSignal(QMouseEvent* event);
  void worldMouseMovedSignal(const QPointF& worldPos);
  void keyPressedSignal(int key, Qt::KeyboardModifiers modifiers);
  void keyReleasedSignal(int key, Qt::KeyboardModifiers modifiers);

  /**
   * @brief 曲线控制点点击信号 - 当用户点击时触发，用于检测是否点击了控制点
   * @param worldPos 世界坐标中的点击位置
   * @param hasCtrl 是否按下了Ctrl键
   */
  void curveControlPointClicked(const QPointF& worldPos, bool hasCtrl);

  /**
   * @brief 曲线控制模式下的鼠标移动信号
   * @param screenPos 屏幕像素坐标
   */
  void curveControlMouseMoved(const QPoint& screenPos);
  void curveControlDragEnded();

  /**
   * @brief 框选开始信号 - 返回渲染面板局部像素坐标
   * @param screenPos 屏幕矩形的起点位置
   */
  void boxSelectStarted(const QPoint& screenPos);

  /**
   * @brief 框选进行中信号 - 返回当前终点（用于更新矩形框）
   * @param screenPos 渲染面板局部像素坐标中的当前终点位置
   */
  void boxSelectUpdated(const QPoint& screenPos);

  /**
   * @brief 框选完成信号 - 返回选中的站点ID列表
   * @param selectedIds 被矩形框包围的站点ID列表
   */
  void boxSelectFinished(const std::vector<int>& selectedIds);
  void boxSelectCanceled();

  /**
   * @brief Ctrl+左键单击信号（按下与松开未超过拖拽阈值） - 用于逐个切换站点选中状态
   * @param worldPos 地图坐标系中的点击位置
   * @param screenPos 渲染面板局部像素坐标
   */
  void ctrlClickSignal(const QPointF& worldPos, const QPoint& screenPos);

  /**
   * @brief 右键点击信号 - 返回世界坐标和屏幕位置
   * @param worldPos 地图坐标系中的点击位置
   * @param screenPos 屏幕像素坐标
   */
  void rightClickSignal(const QPointF& worldPos, const QPoint& screenPos);

  /**
   * @brief 左键点击信号（不按Ctrl） - 用于取消高亮
   * @param worldPos 地图坐标系中的点击位置
   */
  void leftClickSignal(const QPointF& worldPos);

private slots:
  void enforceBaseLinkFrameFilter();

protected:
  /** 重写事件过滤器，拦截 Ctrl+左键（参考 QRviz 的方式） */
  bool eventFilter(QObject* obj, QEvent* event) override;

  /** 重写鼠标事件以转发给父组件 */
  void mousePressEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;

private:
  void createFullTreeTfDisplays();
  /** 全树模式：创建只显示 base_link 的独立 TF 显示，并让整树显示隐藏 base_link。 */
  void createFullTreeBaseLinkDisplay();
  /** 在全树 TF 显示中禁用 base_link 帧，避免与独立显示重复绘制。 */
  void suppressBaseLinkInTreeDisplay(rviz::Display* display);
  void createBaseLinkTfDisplay();
  void recreatePointCloudDisplays();
  void recreateTfDisplays();
  void wakeRendering();
  void updateContinuousRenderingRequirement();
  void applyRenderingState();
  void scheduleIdleStop();
  void updateSelectionOutline(const QPoint& end);
  void hideSelectionOutline();
  void createVehicleModelNode();
  void destroyVehicleModelNode();
  /** 模型文件在磁盘上变化后重新加载（本地修改模型即时生效）。 */
  void reloadVehicleModelFromDisk();
  void refreshVehicleModelNode();
  void updateVehicleModelPose();
  Ogre::ColourValue vehicleModelColour() const;
  /** 把当前颜色写入已有材质（ambient/diffuse/自发光），并关闭纹理以保证纯色填充。 */
  void applyVehicleModelColourToMaterial();

  rviz::RenderPanel* render_panel_;
  rviz::VisualizationManager* manager_;
  bool rendering_active_;
  bool rviz_updates_running_;
  int rviz_idle_timeout_ms_;
  QTimer* rviz_idle_timer_;
  RvizRenderActivityState render_activity_;
  bool ctrl_interact_enabled_;
  bool editModeActive_;
  /** true between Ctrl+左键按下与左键松开，用于松手时即使已松开 Ctrl 仍能结束框选 */
  bool box_select_drag_active_;
  /** Ctrl+左键按下后尚未超过拖拽阈值：松手时作为单击切换选中状态 */
  bool ctrl_click_pending_;
  QPoint ctrl_click_press_pos_;
  Ogre::ManualObject* selection_outline_;
  QString selection_material_name_;
  QPoint box_select_start_;
  bool pointer_drag_active_;
  /** 曲线控制模式激活标志：当曲线面板显示且需要拖拽控制点时为 true */
  bool curve_control_mode_active_;
  /** 曲线控制拖拽激活标志：在Ctrl+左键按下时设为true，左键松开时设为false */
  bool curve_control_drag_active_;
  bool measure_mode_active_;
  QString currentViewType_;
  rviz::Display* external_pointcloud_display_;
  rviz::Display* imported_pointcloud_display_;
  rviz::Display* base_link_tf_display_;
  rviz::Display* full_tree_tf_display_;
  rviz::Display* full_tree_tf_static_display_;
  /** 全树模式下单独承载 base_link 的显示，用于“base_link 显示大小”只缩放该坐标系 */
  rviz::Display* full_tree_base_link_display_;
  rviz::Property* base_link_frames_property_;
  QString external_pointcloud_topic_;
  QString imported_pointcloud_topic_;
  Ogre::Entity* vehicle_model_entity_;
  Ogre::SceneNode* vehicle_model_frame_node_;
  Ogre::SceneNode* vehicle_model_node_;
  QTimer* vehicle_model_pose_timer_;
  QFileSystemWatcher* vehicle_model_watcher_;
  QString vehicle_model_material_name_;
  QString vehicle_model_file_;
  double vehicle_model_offset_x_{0.0};
  double vehicle_model_offset_y_{0.0};
  double vehicle_model_offset_z_{0.0};
  double vehicle_model_roll_deg_{0.0};
  double vehicle_model_pitch_deg_{0.0};
  double vehicle_model_yaw_deg_{0.0};
  /** 界面输入的缩放倍数 x；内部按 x*0.001 作用于网格数据 */
  double vehicle_model_scale_{1.0};
  /** base_link 坐标轴显示大小倍率；1.0 = 默认 */
  double vehicle_base_link_scale_{1.0};
  QColor vehicle_model_color_{255, 0, 0};
  PointCloudDisplayMode pointcloud_display_mode_;
  bool imported_data_available_;
  TfDisplayMode tf_display_mode_;
};

/** 把“调整模型位置”对话框的结果应用到 RViz 显示模型。 */
void applyVehicleModelTransform(RvizEmbedWidget& widget,
                                const VehicleModelTransform& transform);

}  // namespace forklift_nav

#endif
