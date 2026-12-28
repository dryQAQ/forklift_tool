/**
 * @file rviz_embed_widget.h
 * @brief 工具 RvizEmbedWidget 的单进程替身（兼容层，非工具源码）
 *
 * 为什么需要它：工具的编辑器（JsonEditorWidget）、6 个交互 handler、曲线面板、
 * 搜索框、Marker 发布器都 `#include "forklift_nav_deploy/ui/rviz_embed_widget.h"`
 * 并调用其中的方法/连接其信号。为了**不改工具源码**，这里提供同名同命名空间的
 * 适配类，内部托管 ant_ui 的 `GlMapView`（Qt+OpenGL），把方法转发过去、
 * 把视图信号原样转发回来。
 *
 * 和 rviz 版本的区别（刻意的）：没有 rviz::VisualizationManager、没有 Display
 * 属性树、没有 TF；视角/缩放/拾取全部由 GlMapView 的 Camera 完成；
 * 车体模型只保存路径与调整量（STL 渲染下一轮）。
 */
#ifndef FORKLIFT_NAV_DEPLOY_RVIZ_EMBED_WIDGET_H
#define FORKLIFT_NAV_DEPLOY_RVIZ_EMBED_WIDGET_H

#include <QColor>
#include <QMap>
#include <QPoint>
#include <QPointF>
#include <QPolygonF>
#include <QString>
#include <QVector>
#include <QWidget>

#include <memory>
#include <cstddef>
#include <vector>

#include <geometry_msgs/Point.h>

#include "forklift_nav_deploy/point_cloud/point_cloud_manager.h"
#include "forklift_nav_deploy/point_cloud/point_cloud_manager.h"
#include "forklift_nav_deploy/ui/point_cloud_display_mode.h"
#include "forklift_nav_deploy/ui/tf_display_mode.h"

// 点云按楼层存的是**完整对象**（QMap<int, PointCloud>），必须拿到完整类型。
// point_cloud.h 只依赖 QtCore，不会把 Widgets/QtOpenGL 依赖带给工具源码。
#include "ant_ui/view/map_image_layer.h"
#include "ant_ui/view/point_cloud.h"

class QMouseEvent;

namespace ant_ui
{
namespace view
{
class IMapView;
}  // namespace view
}  // namespace ant_ui

namespace forklift_nav
{

struct VehicleModelTransform;

class RvizEmbedWidget : public QWidget
{
  Q_OBJECT

public:
  /** @param package_relative_config 单进程形态下不使用（保留参数以兼容调用点） */
  explicit RvizEmbedWidget(
      QWidget* parent = nullptr,
      const QString& package_relative_config = QStringLiteral("config/deploy_view.rviz"),
      const QString& marker_topic = QStringLiteral("map_markers"),
      TfDisplayMode tf_display_mode = TfDisplayMode::FullTree);
  ~RvizEmbedWidget() override;

  /** @brief 实际视图（GlMapView）。宿主页用它做位姿、模型等直接操作。 */
  ant_ui::view::IMapView* mapView() const { return view_; }
  /** @brief 兼容旧调用点：绑定视图（构造后已自动创建，一般不需要调用）。 */
  void setMapView(ant_ui::view::IMapView* view);

  // ---- 显示与交互开关 ----
  void setDisplayOnly(bool display_only);
  void setEditModeActive(bool active);
  bool isEditModeActive() const;
  void setCurveControlModeActive(bool active);
  bool isCurveControlModeActive() const;
  void setCurveControlDragActive(bool active);
  bool isCurveControlDragActive() const;
  void setMeasureModeActive(bool active);
  bool isMeasureModeActive() const;
  void setRenderingActive(bool active);
  void resetInteractionState();
  void cancelBoxSelection();

  // ---- 坐标与取景 ----
  QPointF screenToWorld(const QPoint& screenPos);
  QPolygonF screenRectToMap(const QPoint& start, const QPoint& end) const;
  void focusOnPoint(const geometry_msgs::Point& point);
  void focusOnPointAtScale(const geometry_msgs::Point& point, double pixelsPerMeter);
  void focusOnRegion(double minX, double minY, double maxX, double maxY);
  geometry_msgs::Point getViewCenter() const;
  void focusRenderPanel();
  void forceRefresh();

  // ---- 视角 ----
  void setViewType(const QString& viewType);
  QString getCurrentViewType() const;
  void toggleView();
  void resetViewOrientation();

  // ---- 点云 ----
  void setPointCloudDisplayMode(PointCloudDisplayMode mode, bool importedDataAvailable);
  PointCloudDisplayMode pointCloudDisplayMode() const { return pointcloud_display_mode_; }
  bool externalPointCloudDisplayEnabled() const;
  bool importedPointCloudDisplayEnabled() const;
  /**
   * @brief 是否已经有“导入”点云数据（**任意楼层**）。
   *
   * ant_ui 的点云来源下拉框要按真实可用性下发模式：`Auto` 在导入数据存在时
   * 选导入、否则选外部。此前调用方恒传 false，导入后再动下拉框就会丢掉点云。
   * 这是替身的附加查询接口，工具源码不引用它。
   */
  bool importedPointCloudAvailable() const { return !imported_by_floor_.isEmpty(); }
  /** @brief 指定楼层是否有导入点云（kAllFloors 那一份也算）。 */
  bool importedPointCloudAvailableForFloor(int floor) const;
  /**
   * @brief 是否已经有“导入”来源可显示的内容：点云数据**或**栅格点图。
   *
   * PNG+JSON 导入只产生栅格点图、没有点云点数据；来源下拉框的 `Auto`
   * 也必须把这种情况当成“导入可用”，否则会切到外部并隐藏图片。
   */
  bool importedVisualAvailable() const
  {
    return !imported_by_floor_.isEmpty() || !imported_images_by_floor_.isEmpty();
  }
  /** @brief 指定楼层是否有导入点云或栅格点图（kAllFloors 回退）。 */
  bool importedVisualAvailableForFloor(int floor) const;
  /** @brief 有导入点云的楼层号（升序；调试与测试用）。 */
  QList<int> importedPointCloudFloors() const;
  /**
   * @brief "导入"来源在当前楼层可显示的点数（抽稀系数生效后）。
   *
   * 只按楼层过滤，不看显示模式：`隐藏` 时这里仍返回点数（数据没丢）。
   */
  std::size_t importedPointCloudDisplayCount() const;
  /** @brief 当前**真正推给画布**的点云点数（导入+外部按楼层与模式合并后）。 */
  std::size_t displayedPointCloudPointCount() const;
  /**
   * @brief 当前真正显示的点云包围盒（xy）。
   *
   * 切楼层后的自动取景用它把点云并入可视区；空点云返回 false。
   */
  bool displayedPointCloudBounds(QPointF* minCorner, QPointF* maxCorner) const;
  /**
   * @brief 当前真正显示的内容包围盒（点云 ∪ 全部栅格图世界矩形）。
   *
   * 有图片时点云可能不再绘制，切楼层的自动取景要用这个接口，否则
   * `displayedPointCloudBounds()` 会返回 false、图片落到视野外。
   */
  bool displayedLayerBounds(QPointF* minCorner, QPointF* maxCorner) const;
  /**
   * @brief 指定楼层**可见的“导入”点云**在画布上的显示 xy 包围盒（含 kAllFloors 回退）。
   *
   * 与 `displayedPointCloudBounds` 的区别：这里只看“导入”这一路来源，
   * 不受 `点云来源`（自动/外部/隐藏）影响。
   *
   * 返回值是**显示范围**（已应用显示变换）；原始 PCD 范围用
   * `importedPointCloudRawBounds()`。抽稀不改变范围。
   */
  bool importedPointCloudBounds(int floor, QPointF* minCorner, QPointF* maxCorner) const;
  /**
   * @brief 指定楼层导入点云的**原始（未变换）**xy 包围盒。
   *
   * “点云对齐”对画框用它算平移量；没有数据返回 false。
   */
  bool importedPointCloudRawBounds(int floor, QPointF* minCorner, QPointF* maxCorner) const;
  /** @brief 指定楼层导入点云当前的显示变换；没有数据/未变换返回 disabled。 */
  ant_ui::view::PointCloudDisplayTransform importedPointCloudTransform(int floor) const;
  /** @brief 把相机对准指定楼层当前显示（已变换）的导入点云；无数据时无操作。 */
  void focusOnImportedPointCloud(int floor);
  /**
   * @brief 设置/更新某楼层导入点云的显示变换。
   *
   * 只重建内存中的显示点云与包围盒，不移动相机、不写任何文件；
   * 原始点云仍保留，传 `PointCloudDisplayTransform{}` 即恢复原始坐标。
   * 楼层按“本层优先、kAllFloors 回退”解析；没有该层点云时无操作。
   */
  void setImportedPointCloudTransform(
      int floor, const ant_ui::view::PointCloudDisplayTransform& transform);
  /**
   * @brief 导出点云图用的快照：优先当前楼层“导入”点云（未抽稀、已应用显示变换），
   * 没有导入数据时回退“外部”点云。
   *
   * @param floor       当前楼层
   * @param cloud       成功时填充点云副本（不修改画布数据）
   * @param sourceLabel 成功时填充来源说明（“导入点云（F1）”/“外部点云”）
   * @return 是否有可导出的点云
   */
  bool pointCloudForExport(int floor, ant_ui::view::PointCloud* cloud,
                           QString* sourceLabel) const;
  /** @brief “外部”点云 xy 包围盒；没有数据返回 false。 */
  bool externalPointCloudBounds(QPointF* minCorner, QPointF* maxCorner) const;
  /** @brief “外部”点云点数（协议原始帧，未做显示抽稀）。 */
  std::size_t externalPointCloudPointCount() const;
  /** @brief 是否已经有“外部”点云数据（协议 v1.3 `op:"pointcloud"` 下发）。 */
  bool externalPointCloudAvailable() const { return external_available_; }
  /**
   * @brief 用协议下发的点云替换“外部”来源。
   *
   * 外部实时点云不分楼层，任何楼层都可见（与工具 rviz 的独立 Display 等价）。
   * 与 `setImportedPointCloud` 分开存：`同时` 模式下两者要叠加显示，
   * 而 `外部` 模式只显示这一份。空点云表示清空外部来源。
   */
  void setExternalPointCloud(const ant_ui::view::PointCloud& cloud);
  /** @brief 最近一次外部点云的来源描述（"vehicle:5万点"，空表示无）。 */
  QString externalPointCloudSummary() const { return external_summary_; }
  QString externalPointCloudTopic() const { return external_pointcloud_topic_; }
  QString importedPointCloudTopic() const { return imported_pointcloud_topic_; }
  /**
   * @brief 存一份"导入"点云到指定楼层（同楼层重复导入 = 替换该层）。
   *
   * @param floor 楼层号；默认 `kAllFloors`（任何楼层都可见），供旧调用方使用。
   * @param transform 显示变换（平移/旋转，只改内存显示坐标；默认不变换）。
   *
   * 按楼层分开存是"切楼层不丢数据"的关键：F1/F2 各导一份，来回切换互不覆盖。
   */
  void setImportedPointCloud(const ant_ui::view::PointCloud& cloud,
                             int floor = PointCloudManager::kAllFloors,
                             const ant_ui::view::PointCloudDisplayTransform& transform = {});
  /** @brief 同上，但直接接管传入的点云：百万级点云可以省掉一次整份拷贝。 */
  void setImportedPointCloud(ant_ui::view::PointCloud&& cloud,
                             int floor = PointCloudManager::kAllFloors,
                             ant_ui::view::PointCloudDisplayTransform transform = {});
  /** @brief 清掉某楼层（或全部楼层）的导入点云。 */
  void clearImportedPointCloud(int floor = PointCloudManager::kAllFloors);

  // ---- 导入点云生成的栅格图层（可整体放置，后续可擦除/复制/另存） ----
  /**
   * @brief 替换某楼层的全部栅格图层（向量顺序=绘制顺序，后者在上）。
   *
   * 图层按 `worldRect` 贴地显示；有图时不再把该楼层“导入”点云推给画布，
   * 但点云数据仍保留（统计/对齐/隐藏的导出）。本次出图只放一张，
   * 后续“整体复制”可追加多张。
   */
  void setImportedPointCloudImages(int floor,
                                   const QVector<ant_ui::view::MapImageLayer>& layers);
  /** @brief 单图层版本（本次自动出图使用）：等价于只传一张。 */
  void setImportedPointCloudImage(int floor,
                                  const ant_ui::view::MapImageLayer& layer);
  /**
   * @brief 按 id upsert 一张图层（后续整体移动/擦除后刷新用）。
   *
   * 只改 `worldRect` 时直接调用即可；像素修改必须递增 `revision` 再调用，
   * 画布才会重新上传纹理。不触发 pcd2grid 重生成。
   */
  void updateImportedPointCloudImage(int floor,
                                     const ant_ui::view::MapImageLayer& layer);
  /** @brief 按 id 删除一张图层（后续撤销/删除用）；删空后恢复显示导入点云。 */
  void removeImportedPointCloudImage(int floor, quint64 id);
  /** @brief 清掉某楼层（或全部楼层）的栅格图；点云数据不受影响。 */
  void clearImportedPointCloudImage(int floor = PointCloudManager::kAllFloors);
  /** @brief 指定楼层当前是否有栅格图（本层优先，回退 kAllFloors）。 */
  bool hasImportedPointCloudImage(int floor) const;
  /** @brief 指定楼层的栅格图层副本（QImage 隐式共享）；只读用途。 */
  QVector<ant_ui::view::MapImageLayer> importedPointCloudImages(int floor) const;
  /**
   * @brief 指定楼层是否有被用户改过（擦除/移动/复制）的图层。
   *
   * 页面据此在点云显示变换变化时跳过自动重生成，避免覆盖用户编辑。
   */
  bool importedPointCloudImagesUserModified(int floor) const;

  // ---- 车体模型 ----
  void setVehicleModelFile(const QString& path);
  QString vehicleModelFile() const { return vehicle_model_file_; }
  void setVehicleModelTransform(double offsetX, double offsetY, double offsetZ, double roll,
                                double pitch, double yaw, double scaleFactor,
                                const QColor& color, double baseLinkScale);
  void vehicleModelTransform(double& offsetX, double& offsetY, double& offsetZ, double& roll,
                             double& pitch, double& yaw, double& scaleFactor, QColor& color,
                             double& baseLinkScale) const;
  void setBaseLinkDisplayScale(double multiplier);
  double baseLinkDisplayScale() const { return vehicle_base_link_scale_; }
  TfDisplayMode tfDisplayMode() const { return tf_display_mode_; }

signals:
  void mousePressedSignal(QMouseEvent* event);
  void mouseReleasedSignal(QMouseEvent* event);
  void mouseMovedSignal(QMouseEvent* event);
  void worldMouseMovedSignal(const QPointF& worldPos);
  void keyPressedSignal(int key, Qt::KeyboardModifiers modifiers);
  void keyReleasedSignal(int key, Qt::KeyboardModifiers modifiers);

  void curveControlPointClicked(const QPointF& worldPos, bool hasCtrl);
  void curveControlMouseMoved(const QPoint& screenPos);
  void curveControlDragEnded();

  void boxSelectStarted(const QPoint& screenPos);
  void boxSelectUpdated(const QPoint& screenPos);
  void boxSelectFinished(const std::vector<int>& selectedIds);
  void boxSelectCanceled();

  void ctrlClickSignal(const QPointF& worldPos, const QPoint& screenPos);
  void rightClickSignal(const QPointF& worldPos, const QPoint& screenPos);
  void leftClickSignal(const QPointF& worldPos);
  void cameraChanged();
  /** @brief 点云显示变换变化；页面据此（无用户编辑时）重新生成栅格图。 */
  void importedPointCloudTransformChanged(int floor);
  /**
   * @brief 某楼层的点图集合发生增删/整层替换（生成完成、擦除提交、清空等）。
   *
   * 只表示栅格图层数据变化，不表示点云显示来源切换；页面据此刷新橡皮擦
   * action 的可用状态与撤销菜单。floor 可能是 kAllFloors。
   */
  void importedPointCloudImagesChanged(int floor);

protected:
  /** @brief 拦截 Tab（Qt 在 keyPressEvent 之前就把它用于焦点切换）。 */
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  void connectView();
  /** @brief 按“当前模式 + 两种来源的可用性”把点云推给画布。 */
  void applyPointCloudSelection();
  /** @brief 楼层 → 实际存储键：本层优先，本层没有时回退 kAllFloors。 */
  int importedPointCloudStoredFloor(int floor) const;
  /** @brief 栅格图的楼层键解析：本层优先，回退 kAllFloors。 */
  int importedImageStoredFloor(int floor) const;
  /** @brief 用 raw + 显示变换重建某层的显示点云与两种包围盒（不刷新画布）。 */
  void rebuildImportedPointCloudDisplay(int storedFloor);

  ant_ui::view::IMapView* view_{nullptr};
  QString marker_topic_;
  TfDisplayMode tf_display_mode_{TfDisplayMode::FullTree};

  bool display_only_{false};
  bool edit_mode_active_{false};
  bool curve_control_mode_active_{false};
  bool curve_control_drag_active_{false};
  bool measure_mode_active_{false};

  PointCloudDisplayMode pointcloud_display_mode_{PointCloudDisplayMode::Auto};
  /**
   * @brief 每楼层一份"导入"点云（楼层号 → 已抽稀、已应用显示变换的点云）。
   *
   * 只保留一份会出现在 F2 导入后把 F1 的点云顶掉、切回 F1 就没有点云的问题；
   * 因此按楼层分开存，切楼层只改"显示哪一份"，不删数据。
   * `PointCloudManager::kAllFloors` 那一份对**所有**楼层可见（旧接口的默认行为）。
   */
  QMap<int, ant_ui::view::PointCloud> imported_by_floor_;
  /**
   * @brief 每楼层导入点云的**抽稀前**完整副本，只给“导出点云图”用。
   *
   * 画布显示仍用 imported_by_floor_（抽稀后）；没有这份完整副本时导出回退
   * imported_raw_by_floor_。抽稀系数为 1 时不额外存，直接与 raw 共用。
   */
  QMap<int, ant_ui::view::PointCloud> imported_full_by_floor_;
  /** @brief 每楼层导入点云的**原始**（未变换）抽稀点云；恢复原始坐标/手动对齐用。 */
  QMap<int, ant_ui::view::PointCloud> imported_raw_by_floor_;
  /**
   * @brief 每楼层导入点云生成的栅格图层（向量顺序=绘制顺序）。
   *
   * 本次每个楼层只有一张；后续整体复制可追加。`kAllFloors` 那一份对全部
   * 楼层可见（与导入点云的旧接口语义一致）。清空点云/重新导入会一并清图。
   */
  QMap<int, QVector<ant_ui::view::MapImageLayer>> imported_images_by_floor_;
  /** @brief 每楼层导入点云的显示变换（只改内存显示坐标，不写文件）。 */
  QMap<int, ant_ui::view::PointCloudDisplayTransform> imported_transform_by_floor_;
  /** @brief 每楼层导入点云的**显示** xy 范围缓存（抽稀前后一致，避免刷新时重扫百万点）。 */
  QMap<int, ant_ui::view::XyBounds> imported_bounds_by_floor_;
  /** @brief 每楼层导入点云的**原始** xy 范围缓存（对画框算平移量用）。 */
  QMap<int, ant_ui::view::XyBounds> imported_raw_bounds_by_floor_;
  std::unique_ptr<ant_ui::view::PointCloud> external_cloud_;
  /** @brief 最近一帧外部点云的 xy 范围（每帧更新一次，供属性页 O(1) 读取）。 */
  ant_ui::view::XyBounds external_bounds_;
  bool external_available_{false};
  QString external_summary_;
  QString external_pointcloud_topic_;
  QString imported_pointcloud_topic_;
  QString current_view_type_;

  QString vehicle_model_file_;
  double vehicle_offset_x_{0.0};
  double vehicle_offset_y_{0.0};
  double vehicle_offset_z_{0.0};
  double vehicle_roll_deg_{0.0};
  double vehicle_pitch_deg_{0.0};
  double vehicle_yaw_deg_{0.0};
  double vehicle_scale_{1.0};
  double vehicle_base_link_scale_{1.0};
  QColor vehicle_color_{255, 0, 0};
};

/** @brief 把“调整模型位置”对话框的结果应用到显示模型。 */
void applyVehicleModelTransform(RvizEmbedWidget& widget,
                                const VehicleModelTransform& transform);

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_RVIZ_EMBED_WIDGET_H
