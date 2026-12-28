/**
 * @file gl_map_view.h
 * @brief Qt + OpenGL 3.3 地图视图（rviz 渲染面板的替代实现）
 *
 * 能力对应工具在 rviz 上实际使用的部分：
 *   - 网格（Grid）
 *   - 9 类 Marker 图元（ADD/MODIFY/DELETE/DELETEALL）
 *   - 文字标签（QPainter 叠加）
 *   - 正交俯视 / 透视两种视角
 *   - Alt+左键拖动：正交俯视绕视图中心平面旋转画布（透视只转 yaw）
 *   - 屏幕↔世界换算、框选矩形、CPU 射线拾取基础
 *
 * 不使用 Qt3D / OSG / Ogre，也不依赖 ROS。
 */
#ifndef ANT_UI_VIEW_GL_MAP_VIEW_H
#define ANT_UI_VIEW_GL_MAP_VIEW_H

#include <QElapsedTimer>
#include <QColor>
#include <QHash>
#include <QTimer>
#include <QOpenGLBuffer>
#include <QOpenGLVertexArrayObject>
#include <QPoint>
#include <QVector>

#include <functional>
#include <memory>

#include "ant_ui/view/map_view.h"
#include "ant_ui/view/marker_store.h"
#include "ant_ui/view/stl_mesh.h"
#include "ant_ui/view/vehicle_image.h"

class QOpenGLFunctions_3_3_Core;
class QOpenGLPaintDevice;
class QOpenGLShaderProgram;

namespace ant_ui
{
namespace view
{

class GlMapView : public IMapView
{
  Q_OBJECT

public:
  explicit GlMapView(QWidget* parent = nullptr);
  ~GlMapView() override;

  // ---- 内容 ----
  void setMarkers(const QVector<MapMarker>& markers) override;
  void setMarkers(MarkerLayer layer, const QVector<MapMarker>& markers) override;
  void setPointCloud(const PointCloud& cloud) override;
  void setPointSize(float pixels) override;
  bool pointCloudBounds(QVector3D* minCorner, QVector3D* maxCorner) const override;
  std::size_t pointCloudPointCount() const override { return pointCloud_.size(); }
  /** @brief 当前点云绘制颜色（测试/调试用；默认单色 #55aaff）。 */
  PointCloudDisplayColors pointCloudDisplayColors() const
  {
    return {palette_.pointLow, palette_.pointHigh, palette_.imageObstacle};
  }
  /** @brief 当前画布底色（测试/调试用）。 */
  QColor canvasBackground() const { return palette_.background; }
  /** @brief 站点名标签是否加粗（测试/调试用；display.station_label_bold，需求 8）。 */
  bool canvasStationLabelBold() const { return palette_.stationLabelBold; }
  /**
   * @brief 按点云图原生分辨率推荐导出像素尺寸（画面比例与画布完全一致）。
   *
   * 以“画布逻辑尺寸 × 2 倍物理像素”为清晰度下限；当前楼层有点云图时，
   * 再保证导出图里 1 个点云图像素至少对应 1 个输出像素（即不把点云图放大）。
   * **不设像素总量上限**，尺寸只由画面比例、点云图分辨率和屏幕 DPI 决定。
   */
  QSize recommendedSnapshotSize() const override;
  /** @brief 透视回退/旧接口的目标尺寸（DPR/4K/点云图原生分辨率）。 */
  QSize recommendedViewportSnapshotSize() const override;
  /** @brief 冻结当前视野范围；俯视按 1 m=80 px，透视保留当前投影。 */
  bool capturePointCloudExport(PointCloudExportSpec* spec,
                               QString* error = nullptr) const override;
  /** @brief 按冻结规格开始分块导出（不读取实时相机/控件尺寸）。 */
  bool beginPointCloudExportSnapshot(const PointCloudExportSpec& spec,
                                     QString* error = nullptr) override;
  /** @brief 开始按当前视野逐瓦片导出：固定相机与场景，后续内容更新排队。 */
  bool beginViewportSnapshot(const QSize& pixelSize, QString* error = nullptr) override;
  /** @brief 渲染最终成图中的一个瓦片区域（输出像素坐标，左上原点）。 */
  QImage renderViewportSnapshotTile(const QRect& pixelRect,
                                    QString* error = nullptr) override;
  /** @brief 在拼好的成图上统一绘制文字、站点标签和车体叠加层。 */
  bool composeViewportSnapshot(QImage* target, QString* error = nullptr) override;
  /** @brief 结束/取消视野导出并补放排队的场景更新。 */
  void endViewportSnapshot() override;
  bool isViewportSnapshotActive() const override { return viewportSnapshotActive_; }
  double viewportSnapshotPointCloudPixelsPerMeter() const override;
  /**
   * @brief 离屏 FBO 按目标像素重绘一帧（旧视口快照能力）。
   *
   * 严格复用 paintGL 的同一条绘制路径：相机仍使用控件逻辑视口，导出时只把
   * glViewport 放大到 pixelSize，并用 dpr=输出/逻辑 的 QOpenGLPaintDevice
   * 承载 QPainter，因此站点/路线/标签/点云/车体与屏幕所见完全同源、同比例。
   * 大图按 2048×2048 分块渲染后拼接，不缓存整幅 GL 画面；GL 不可用时退化为
   * 截屏缩放。
   */
  QImage renderSnapshot(const QSize& pixelSize, QString* error = nullptr) override;
  /**
   * @brief 重新读取 ConfigStore 的画布/点云颜色并立即重绘。
   *
   * 设置窗口「主题」保存后调用：启动时只在构造里载入一次调色板，运行期改
   * 配置必须走这里，否则已有地图视图要重启才变色。
   */
  void reloadCanvasPalette();
  void setImageLayers(const QVector<MapImageLayer>& layers) override;
  void clearImageLayers() override;
  bool hasImageLayers() const override { return !imageLayers_.isEmpty(); }
  QVector<MapImageLayer> imageLayers() const override { return imageLayers_; }
  void updateImageLayerPatch(quint64 id, const QImage& patch,
                             const QPoint& imageTopLeft) override;
  void setVehicleModelFile(const QString& path) override;
  void setVehicleModelTransform(const VehicleModelAdjust& adjust) override;
  void setVehiclePose(double x, double y, double yawRadians, bool valid) override;

  // ---- 视角 ----
  void setViewType(const QString& viewType) override;
  QString viewType() const override;
  void toggleView() override;
  void resetViewOrientation() override;
  void focusOnPoint(double x, double y) override;
  void focusOnPointAtScale(double x, double y, double pixelsPerMeter) override;
  void focusOnRegion(double minX, double minY, double maxX, double maxY) override;
  QPointF viewCenter() const override;

  /** @brief 某一层当前持有的图元数量（调试与测试用）。 */
  int markerCount(MarkerLayer layer) const;
  /** @brief 显式清空某一层（setMarkers 对空批早退，空批不能清层）。 */
  void clearMarkerLayer(MarkerLayer layer) override;

  const Camera& camera() const override { return camera_; }
  Camera& camera() override { return camera_; }

  // ---- 坐标换算 ----
  QPointF screenToWorld(const QPoint& screenPos) const override;
  QPolygonF screenRectToMap(const QPoint& start, const QPoint& end) const override;

  // ---- 模式 ----
  void setDisplayOnly(bool displayOnly) override;
  void setEditModeActive(bool active) override;
  bool isEditModeActive() const override { return editModeActive_; }
  void setCurveControlModeActive(bool active) override;
  bool isCurveControlModeActive() const override { return curveControlModeActive_; }
  void setMeasureModeActive(bool active) override;
  bool isMeasureModeActive() const override { return measureModeActive_; }
  void setCurveControlDragActive(bool active) override;
  bool isCurveControlDragActive() const override { return curveControlDragActive_; }
  void resetInteractionState() override;
  void cancelBoxSelection() override;

  // ---- 渲染控制 ----
  void forceRefresh() override;
  void setRenderingActive(bool active) override;
  void focusRenderPanel() override;
  QString degradationReason() const override { return degradationReason_; }

  /**
   * @brief 是否因环境变量而禁用了 GL。
   *
   * `ANT_UI_DISABLE_GL=1` 时完全不初始化 OpenGL，只显示提示文字。
   * 用途：在 GL 实现不可靠的环境（wine、远程桌面、虚拟机）里验证
   * 界面与业务逻辑是否正常——把"渲染问题"和"逻辑问题"分开。
   */
  static bool glDisabledByEnvironment();

  /**
   * @brief 箭头在该缩放下是否值得画。
   *
   * 缩到全景时一枚 0.08 m 的箭头只剩一两个像素，看起来像线上的噪点，
   * 不如不画。判据用**屏幕像素**，因此与相机比例直接相关。
   */
  static bool arrowVisibleAtScale(double headDiameterMeters, double lengthMeters,
                                  double pixelsPerMeter);

  /** @brief 上一帧的绘制统计（用于性能验收与调试）。 */
  struct FrameStats
  {
    int drawCalls{0};
    int primitives{0};
    int textItems{0};
  };
  FrameStats lastFrameStats() const { return lastFrameStats_; }

  /** @brief 车体模型加载失败原因（空表示正常或未设置模型）。 */
  QString vehicleModelError() const { return vehicleMeshError_; }
  /** @brief 是否已加载 STL 数据（测试与状态显示用；PNG 模式下不绘制）。 */
  bool hasVehicleModel() const { return !vehicleMeshData_.isEmpty(); }
  /** @brief 车体模型的世界变换（与 GPU 侧使用同一份矩阵，便于几何断言）。 */
  QMatrix4x4 vehicleModelWorldMatrix() const;

  // ---- 车体 PNG 显示模式（display.vehicle_display_mode）----
  /** @brief 当前车体显示方式（缺省配置时为 PNG 图片）。 */
  VehicleDisplayMode vehicleDisplayMode() const { return vehicleImageConfig_.mode; }
  /** @brief PNG 模式图片是否已成功解码（失败时回退 STL/方块+箭头）。 */
  bool hasVehicleImage() const { return !vehicleImage_.isNull(); }
  /** @brief PNG 模式图片加载失败原因（空 = 正常或未启用 PNG）。 */
  QString vehicleImageError() const { return vehicleImageError_; }
  /** @brief PNG 图片的世界尺寸（米）：长度 × 宽高比；未加载图片时为 0。 */
  QSizeF vehicleImageWorldSize() const;
  /** @brief 当前图标显示微调（旋转/相对车体偏移）；默认全 0。 */
  const VehicleImageAdjust& vehicleImageAdjust() const { return vehicleImageAdjust_; }
  /** @brief 当前 PNG 图标的默认锚点（归一化图片坐标）。 */
  QPointF vehicleImageAnchorNormalized() const { return vehicleImageAnchor_; }
  /** @brief 应用图标显示微调（非有限值忽略）；立即重绘。 */
  void setVehicleImageAdjust(const VehicleImageAdjust& adjust) override;

protected:
  void initializeGL() override;
  void resizeGL(int w, int h) override;
  void paintGL() override;

  void mousePressEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void contextMenuEvent(QContextMenuEvent* event) override;
  void keyReleaseEvent(QKeyEvent* event) override;

private:
  struct Mesh
  {
    QOpenGLVertexArrayObject vao;
    QOpenGLBuffer vbo{QOpenGLBuffer::VertexBuffer};
    QOpenGLBuffer ibo{QOpenGLBuffer::IndexBuffer};
    int indexCount{0};
    bool ready{false};
  };

  /** @brief 一个栅格图层的 GPU 纹理；revision 变化时重传。 */
  struct ImageTexture
  {
    unsigned int name{0};
    quint64 revision{0};
    /** true=灰度掩码（alpha=1-luma）；false=RGBA 点图（直接用 alpha）。 */
    bool lumaMask{true};
    /** 源图像尺寸与纹理尺寸；两者不同说明上传前被 GL 尺寸上限缩小。 */
    int sourceWidth{0};
    int sourceHeight{0};
    int uploadedWidth{0};
    int uploadedHeight{0};
  };

  /** @brief 上传结果：纹理名 + 着色器取样模式 + 尺寸。 */
  struct UploadedImageTexture
  {
    unsigned int name{0};
    bool lumaMask{true};
    int sourceWidth{0};
    int sourceHeight{0};
    int uploadedWidth{0};
    int uploadedHeight{0};
  };

  /** @brief 橡皮擦拖动时的局部纹理补丁（已 crop 的小图）。 */
  struct PendingImagePatch
  {
    quint64 id{0};
    QPoint topLeft;
    QImage patch;
  };

  /**
   * @brief 画布配色：底色来自 ant_ui.json 的 canvas_background，默认白色。
   *
   * 点云颜色默认单色 #55aaff，可由「设置 → 主题 → 点云」写本机覆盖
   * （param/pointcloud_color*）：single / gradient / auto；框选与文字描边
   * 仍按底色明暗自动选对比色。
   */
  struct CanvasPalette
  {
    QColor background{0xFF, 0xFF, 0xFF};
    QColor gridMinor{201, 205, 210};
    QColor axisX{217, 83, 79};
    QColor axisY{92, 184, 92};
    QColor selectionStroke{120, 200, 255};
    QColor selectionFill{120, 200, 255, 32};
    QColor pointLow{0x55, 0xAA, 0xFF};
    QColor pointHigh{0x55, 0xAA, 0xFF};
    /** @brief 点云点图的点颜色（RGBA 点图用 alpha；灰度掩码用 1-luma）。 */
    QColor imageObstacle{0x55, 0xAA, 0xFF};
    QColor labelHalo{0, 0, 0, 150};
    QColor fallbackFill{0xFF, 0xFF, 0xFF};
    QColor fallbackText{220, 220, 220};
    /** @brief 站点名标签是否加粗（display.station_label_bold，需求 8，默认 true）。 */
    bool stationLabelBold{true};
  };

  /** @brief 按画布底色与点云颜色覆盖载入调色板（默认白色画布 / #55aaff 点云）。 */
  void loadCanvasPalette();

  void createMeshes();
  void releaseGlResources();
  void uploadMarkers();
  /** @brief 重建球/盒实例数组（图元变化时调用）。 */
  void buildMarkerInstances();
  /** @brief 重建箭头实例数组（图元变化或缩放跨越可见性阈值时调用）。 */
  void buildArrowInstances(double pixelsPerMeter);
  /** @brief 上传车体 STL 网格（需要当前 GL 上下文）。 */
  void uploadVehicleMesh();
  /** @brief 读取 display.vehicle_* 并加载 PNG 图片（构造时一次）。 */
  void loadVehicleImageConfig();
  /** @brief 读取 display.vehicle_center_dot_size（构造时一次，改配置需重启）。 */
  void loadVehicleCenterDotConfig();
  /** @brief PNG 模式且图片可用：用图片表示车体，不画方块/箭头/STL。 */
  bool vehicleImageVisible() const;
  /** @brief 按当前位姿/模型重建车体图标（有模型时不画方块+箭头）。 */
  void rebuildVehicleMarkers();
  /** @brief 只为车体图标重建实例数组；不触碰底图/叠加层的 1 万站点几何。 */
  void buildVehicleMarkerInstances();
  void buildVehicleArrowInstances(double pixelsPerMeter);
  void uploadGrid();
  void uploadPointCloud();
  /** @brief 让 GPU 纹理与 imageLayers_ 的 id/revision 对齐（删除过期、重传变更）。 */
  void syncImageTextures();
  /** @brief 把橡皮擦拖动产生的局部补丁上传到已有纹理（需要当前 GL 上下文）。 */
  void applyPendingImagePatches();
  /** @brief 上传单层栅格纹理（需要当前 GL 上下文）；失败返回 name=0。 */
  UploadedImageTexture uploadImageLayerTexture(const MapImageLayer& layer);
  void drawMesh(Mesh& mesh, const QVector<float>& instances, int instanceCount,
                const QVector4D& lightDirection);
  void drawFlat(const QVector<float>& vertices, int vertexCount, unsigned int mode);
  void drawTexts(QPainter& painter, const QRect& viewport, double pixelSizeScale = 1.0);
  /** @brief PNG 车体图标（QPainter 叠加：GL 内容之上、站点文字之下）。 */
  void drawVehicleImage(QPainter& painter);
  /**
   * @brief base_link 中心预览点（QPainter 叠加：车体图形之上、站点文字之下）。
   *
   * 位姿有效即绘制，PNG/STL/回退图标三种显示都画；纯显示，不参与拾取与保存。
   */
  void drawVehicleCenterDot(QPainter& painter, const QRect& viewport,
                            double pixelSizeScale = 1.0);
  void updateViewportFromWidget();
  /** @brief 当前绘制目标的“输出像素/米”（线宽下限与箭头可见性判据用）。 */
  double markerPixelsPerMeter() const;
  bool isGlReady() const { return gl_ != nullptr; }
  /** @brief 当前点云图的最高原生分辨率（px/m）；没有点云图返回 0。 */
  double pointCloudImagePixelsPerMeter() const;
  /**
   * @brief 共用的离屏渲染实现（当前视口与整幅画布都走这里）。
   *
   * @param pixelSize          输出像素尺寸
   * @param logicalViewport    QPainter/文字使用的逻辑视口（相机投影按它排版）
   * @param exportDpr          逻辑像素 → 输出像素的缩放
   * @param includeBoxSelection 是否包含框选矩形（整幅导出时为 false）
   * @param syncCameraViewport 是否按控件尺寸刷新相机视口（整幅导出已手工设置）
   */
  QImage renderSnapshotInternal(const QSize& pixelSize, const QRect& logicalViewport,
                                qreal exportDpr, bool includeBoxSelection,
                                bool syncCameraViewport, QString* error);
  /** @brief 当前绘制使用的 view-projection：视野导出瓦片可叠加 NDC 裁剪变换。 */
  QMatrix4x4 renderViewProjection() const;
  /** @brief 视野内有效点云图的原生 px/m（透视或没有相交图层时为 0）。 */
  double visiblePointCloudImagePixelsPerMeter() const;
  /** @brief 把视野导出期间排队的场景更新按到达顺序补放。 */
  void flushDeferredViewportUpdates();
  /** @brief beginViewportSnapshot 与新冻结规格导出共用的快照初始化。 */
  bool beginFrozenViewportSnapshot(const PointCloudExportSpec& spec, QString* error);

  QOpenGLFunctions_3_3_Core* gl_{nullptr};
  CanvasPalette palette_;
  std::unique_ptr<QOpenGLShaderProgram> instancedProgram_;
  std::unique_ptr<QOpenGLShaderProgram> flatProgram_;

  Mesh cubeMesh_;
  Mesh sphereMesh_;
  Mesh cylinderMesh_;
  Mesh coneMesh_;

  QOpenGLVertexArrayObject gridVao_;
  QOpenGLBuffer gridVbo_{QOpenGLBuffer::VertexBuffer};

  QOpenGLVertexArrayObject flatVao_;
  QOpenGLBuffer flatVbo_{QOpenGLBuffer::VertexBuffer};

  QOpenGLBuffer instanceVbo_{QOpenGLBuffer::VertexBuffer};

  std::unique_ptr<QOpenGLShaderProgram> pointProgram_;
  QOpenGLVertexArrayObject pointVao_;
  QOpenGLBuffer pointVbo_{QOpenGLBuffer::VertexBuffer};
  float pointZMin_{0.0f};
  float pointZMax_{0.0f};

  /** @brief 栅格图层着色器与单位四边形（世界矩形用 uniform 变换）。 */
  std::unique_ptr<QOpenGLShaderProgram> imageProgram_;
  QOpenGLVertexArrayObject imageVao_;
  QOpenGLBuffer imageVbo_{QOpenGLBuffer::VertexBuffer};

  Camera camera_;
  MarkerStore baseStore_;
  MarkerStore overlayStore_;
  MarkerStore previewStore_;
  // 需求 12：区域站点高亮独立层（不参与工具 DELETEALL）。
  MarkerStore highlightStore_;
  // 标尺测距独立层（RulerMeasureHandler 每批 DELETEALL 只清这一层）。
  MarkerStore measureStore_;
  // 需求 5：导出时的目标像素尺寸与 QPainter 目标（空 = 正常屏幕绘制）。
  QSize offscreenPixelSize_;
  /**
   * @brief 导出时 glViewport 的原点（分块渲染用）。
   *
   * 整幅画面的投影仍按像素尺寸 pixelSize 计算；当前块 FBO 只覆盖其中一个
   * 子矩形，因此把 viewport 原点设为负偏移，让 GL 把子矩形裁剪进小块 FBO。
   */
  QPoint offscreenViewportOrigin_;
  /** @brief 导出时原始点云 glPointSize 的缩放（整幅导出按输出像素，不随 dpr 放大）。 */
  qreal offscreenGlPointScale_{1.0};
  /** @brief 导出时线宽/箭头判据使用的“输出像素/逻辑像素”比例。 */
  qreal offscreenMarkerPixelRatio_{0.0};
  /** @brief 非空时 paintGL 的 QPainter 画到该离屏设备，而不是控件自身。 */
  QOpenGLPaintDevice* exportPaintDevice_{nullptr};
  /** @brief 分块导出期间跳过 QPainter 叠加层（最后在整幅图上统一画一次）。 */
  bool suppressOverlays_{false};
  /** @brief 视野导出瓦片使用的 glViewport 尺寸（空 = 沿用旧快照实现）。 */
  QSize offscreenViewportSize_;
  /** @brief 视野导出瓦片的 NDC 裁剪矩阵；用于不受 GL_MAX_VIEWPORT_DIMS 限制的大图。 */
  QMatrix4x4 offscreenNdcAdjust_;
  bool offscreenNdcAdjustEnabled_{false};
  /** @brief 视野导出期间固定下来的相机/视口与场景快照状态。 */
  bool viewportSnapshotActive_{false};
  Camera viewportSnapshotCamera_;
  QSize viewportSnapshotOutputSize_;
  QSize viewportSnapshotLogicalSize_;
  qreal viewportSnapshotPixelRatio_{1.0};
  /** @brief 标准 1 m 刻度导出：文字布局不得继承屏幕 DPR。 */
  bool viewportSnapshotStandardMeters_{false};
  /** @brief 点云导出图是否绘制车体；由冻结规格写入，屏幕绘制不受影响。 */
  bool viewportSnapshotIncludeVehicle_{true};
  /** @brief 仅 composeViewportSnapshot 的统一标注阶段为 true。 */
  bool viewportSnapshotComposing_{false};
  /** @brief 标准导出首块渲染前需要按目标比例重建一次线宽几何。 */
  bool viewportSnapshotTargetGeometryPending_{false};
  QVector<std::function<void()>> deferredViewportUpdates_;
  /** 车体图标（协议 /current_pose），与地图 Marker 分开存，避免被 DELETEALL 清掉。 */
  MarkerStore vehicleStore_;
  bool vehiclePoseValid_{false};
  double vehiclePoseX_{0.0};
  double vehiclePoseY_{0.0};
  double vehiclePoseYaw_{0.0};
  /** 车体 STL 网格与解析缓存（同一路径只解析一次）。 */
  Mesh vehicleMesh_;
  StlMesh vehicleMeshData_;
  bool vehicleMeshDirty_{false};
  QString vehicleMeshError_;
  QHash<QString, StlMesh> vehicleMeshCache_;
  /** 车体 PNG 显示配置与解码后的图片（构造时读取/加载一次）。 */
  VehicleImageConfig vehicleImageConfig_;
  QImage vehicleImage_;
  QString vehicleImageError_;
  /** PNG 图标默认锚点（内置图=两叉臂黑点中点）与显示微调。 */
  QPointF vehicleImageAnchor_{0.5, 0.5};
  VehicleImageAdjust vehicleImageAdjust_;
  /** base_link 中心预览点配置（构造时读取一次；0 = 不显示）。 */
  VehicleCenterDotConfig vehicleCenterDotConfig_;
  PointCloud pointCloud_;
  bool pointCloudDirty_{false};
  // 顶点是否已经传进 VBO。点云只在 dirty 时上传一次；以前每帧 glBufferData
  // 重传整块，百万级点云一拖动就把界面拖死。
  bool pointVboValid_{false};
  float pointSize_{2.0f};
  QVector<float> pointVertices_;  // xyz + 高度归一化值（着色用）；上传后即释放
  // 显存里已有的顶点数（pointVertices_ 上传后会被释放，避免大点云双份占内存）。
  int pointVertexCount_{0};
  /** @brief 点云栅格图层（世界坐标贴地绘制；后续可擦除/移动/复制）。 */
  QVector<MapImageLayer> imageLayers_;
  /** @brief 图层 id → GPU 纹理与已上传的 revision。 */
  QHash<quint64, ImageTexture> imageTextures_;
  /** @brief 橡皮擦局部补丁队列；paintGL 中统一上传后清空。 */
  QVector<PendingImagePatch> pendingImagePatches_;
  bool imageLayersDirty_{true};
  MarkerGeometry geometry_;
  bool markersDirty_{true};
  /** @brief 车体独立 dirty：位姿流不再触发全量底图重建。 */
  MarkerGeometry vehicleGeometry_;
  bool vehicleDirty_{true};
  QVector<float> vehicleSphereInstances_;
  QVector<float> vehicleBoxInstances_;
  QVector<float> vehicleArrowShaftInstances_;
  QVector<float> vehicleArrowHeadInstances_;
  double vehicleArrowInstancesPixelsPerMeter_{-1.0};
  bool gridDirty_{true};

  QVector<float> gridVertices_;
  QVector<float> triangleVertices_;

  // Marker 实例数组：只在图元/缩放变化时重建，静止帧直接复用（1 万站点时省掉每帧的
  // 矩阵构造与浮点数组填充）。
  QVector<float> sphereInstances_;
  QVector<float> boxInstances_;
  QVector<float> arrowShaftInstances_;
  QVector<float> arrowHeadInstances_;
  /** @brief 上次构建箭头实例时使用的 pixels/m；比例未变就不重建。 */
  double arrowInstancesPixelsPerMeter_{-1.0};

  bool renderingActive_{true};
  bool displayOnly_{false};
  bool editModeActive_{false};
  bool curveControlModeActive_{false};
  bool measureModeActive_{false};
  bool curveControlDragActive_{false};
  /**
   * @brief 本次左键手势已被曲线控制点拖拽接管。
   *
   * 路径编辑期间 Ctrl+左键在按下时先尝试控制点；一旦工具确认开始拖拽就置位。
   * 松手时据此发 curveControlDragEnded，并跳过框选完成与 ctrlClick。
   */
  bool curveControlDragGesture_{false};

  /** @brief GL 资源是否已释放（避免析构与上下文销毁重复释放）。 */
  bool glReleased_{false};
  /** @brief 上次绘制时的 devicePixelRatio（跨屏拖动会变）。 */
  qreal lastDevicePixelRatio_{1.0};

  QString degradationReason_;
  QString vehicleModelPath_;
  VehicleModelAdjust vehicleAdjust_;

  // 交互状态
  QPoint pressPos_;
  QPoint lastPos_;
  bool leftDragging_{false};
  bool middleDragging_{false};
  bool rightDragging_{false};
  /**
   * @brief Alt+左键平面旋转手势进行中。
   *
   * 俯视视图绕视图中心旋转（`Camera::rotateInPlaneBy`），透视视图只改 yaw。
   * 该手势不启动平移/框选，也不产生点击选中。
   */
  bool planeRotateDragging_{false};
  bool boxSelectArmed_{false};
  bool boxSelectActive_{false};
  QPoint boxSelectStart_;
  QPoint boxSelectCurrent_;
  bool clickCandidate_{false};

  FrameStats lastFrameStats_;

  // ANT_UI_TRACE_RENDER=1 时的帧率统计（默认不启用，开销为两次自增）。
  int traceFrames_{0};
  QElapsedTimer traceTimer_;
  /** @brief 120 帧累计的纯绘制耗时（ns）。 */
  qint64 tracePaintNs_{0};
  /** @brief 采样模式下以 ~60 Hz 请求重绘的定时器（仅 trace 模式创建）。 */
  QTimer* tracePump_{nullptr};
};

/**
 * @brief 刷新当前进程内所有已创建画布的调色板并请求重绘。
 *
 * 「设置 → 保存」后由主窗口统一调用：只要保存成功就刷新一次，不再依赖
 * “颜色是否变化”的判断，避免出现“状态栏提示已生效、画布却没变”。部署页的
 * `forklift_nav::RvizEmbedWidget` 替身内部托管的也是 GlMapView，扫描
 * `QApplication::allWidgets()` 即可覆盖；今后新增其他画布实现时在此补充分支，
 * 不要把刷新逻辑散落到调用方。保存动作频率极低，遍历开销可忽略。
 *
 * @return 实际找到并刷新的画布数量；0 表示当前没有打开任何画布。
 */
int refreshAllCanvasPalettes();

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_GL_MAP_VIEW_H
