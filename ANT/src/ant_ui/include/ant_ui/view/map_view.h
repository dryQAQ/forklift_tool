/**
 * @file map_view.h
 * @brief 视图层接口：工具原有 RvizEmbedWidget 的替代契约
 *
 * 设计原则：**签名与语义对齐 RvizEmbedWidget**，这样
 *   - 6 个 handler、编辑器主逻辑、部署主界面都不用改；
 *   - Ubuntu 上无需第二套实现（工具不再在 Ubuntu 运行，rviz 随之退役）。
 *
 * 接口继承 QOpenGLWidget：当前只有一套实现（GlMapView），
 * 让接口直接承载 GL 生命周期，避免"QWidget 接口 + QOpenGLWidget 实现"的
 * 多重继承与 QObject 二义性。降级路径（QPainter 2D）也是 QOpenGLWidget，
 * 只是不画 GL 内容。
 *
 * 坐标：世界坐标（米，Z 向上）；屏幕坐标（逻辑像素，原点左上）。
 */
#ifndef ANT_UI_VIEW_MAP_VIEW_H
#define ANT_UI_VIEW_MAP_VIEW_H

#include <QColor>
#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QPolygonF>
#include <QRect>
#include <QRectF>
#include <QString>
#include <QVector>
#include <QVector3D>
#include <QOpenGLWidget>

#include <cstddef>
#include <vector>

#include "ant_ui/view/camera.h"
#include "ant_ui/view/map_image_layer.h"
#include "ant_ui/view/marker_types.h"
#include "ant_ui/view/point_cloud.h"
#include "ant_ui/view/vehicle_image.h"
#include "ant_ui/view/vehicle_model.h"
#include "ant_ui/view/viewport_export_plan.h"

class QKeyEvent;
class QMouseEvent;
class QWheelEvent;

namespace ant_ui
{
namespace view
{

class IMapView : public QOpenGLWidget
{
  Q_OBJECT

public:
  explicit IMapView(QWidget* parent = nullptr) : QOpenGLWidget(parent) {}
  ~IMapView() override = default;

  // ---- 内容 ----
  /** @brief 等价于 setMarkers(MarkerLayer::Base, ...)。 */
  virtual void setMarkers(const QVector<MapMarker>& markers) = 0;
  /** @brief 按图层设置 Marker（Overlay 的 DELETEALL 不影响 Base）。 */
  virtual void setMarkers(MarkerLayer layer, const QVector<MapMarker>& markers) = 0;
  /**
   * @brief 清空某一层（默认空实现）。
   *
   * setMarkers() 对空数组早退，空批不能清层；区域高亮等需要显式清理的层用本接口。
   */
  virtual void clearMarkerLayer(MarkerLayer layer) { Q_UNUSED(layer); }
  virtual void setPointCloud(const PointCloud& cloud) = 0;
  virtual void setPointSize(float pixels) = 0;
  /**
   * @brief 当前实际显示的点云包围盒（空点云返回 false）。
   *
   * 供"切楼层后自动取景"把点云纳入可视区使用：视图侧持有的是**已经按楼层
   * 过滤并合并**的那一份，因此这里给出的就是屏幕上真实可见的范围。
   */
  virtual bool pointCloudBounds(QVector3D* minCorner, QVector3D* maxCorner) const = 0;
  /** @brief 当前实际显示的点云点数（调试与测试用）。 */
  virtual std::size_t pointCloudPointCount() const = 0;

  // ---- 点图层（点云导入后生成的透明背景点图，后续可编辑） ----
  /**
   * @brief 替换全部点图层。
   *
   * 向量顺序即绘制顺序：后面的图层盖在前面的上面。图层按世界坐标
   * `worldRect` 贴地绘制：RGBA 点图直接用像素 alpha（背景 alpha=0），
   * 兼容旧灰度障碍栅格时 alpha=1-luma。QImage 隐式共享，
   * 拷贝向量本身很廉价；像素编辑后必须递增 `revision` 再回写才会重传纹理。
   */
  virtual void setImageLayers(const QVector<MapImageLayer>& layers) = 0;
  virtual void clearImageLayers() = 0;
  virtual bool hasImageLayers() const = 0;
  /** @brief 当前栅格图层（按绘制顺序；供测试与后续另存/编辑使用）。 */
  virtual QVector<MapImageLayer> imageLayers() const = 0;
  /**
   * @brief 局部更新某图层的 GPU 纹理（橡皮擦拖动时避免整图上传输）。
   *
   * `patch` 是图层图像坐标下的矩形像素，`imageTopLeft` 是它在整图中的左上角。
   * 只更新纹理，不改 `imageLayers()` 中保存的图；整笔结束时由调用方递增
   * revision 并通过 `setImageLayers()` 全量提交。纹理不存在/被缩小/上下文丢失
   * 时可以安全丢弃，等全量提交补齐。
   */
  virtual void updateImageLayerPatch(quint64 id, const QImage& patch,
                                     const QPoint& imageTopLeft) = 0;

  virtual void setVehicleModelFile(const QString& path) = 0;
  virtual void setVehicleModelTransform(const VehicleModelAdjust& adjust) = 0;
  /** @brief 车体位姿（来自协议 /current_pose），无效时传 valid=false 清除图标。 */
  virtual void setVehiclePose(double x, double y, double yawRadians, bool valid) = 0;
  /**
   * @brief 车体 PNG 图标的显示微调（旋转 + 相对车体的前后/左右偏移）。
   *
   * 只影响 PNG 图标的显示位置，不改变 base_link、位姿、地图或站点。默认空实现
   * 让非 PNG/测试视图无需实现；GlMapView 会立即应用并重绘。
   */
  virtual void setVehicleImageAdjust(const VehicleImageAdjust& adjust)
  {
    Q_UNUSED(adjust);
  }

  // ---- 视角 ----
  virtual void setViewType(const QString& viewType) = 0;
  virtual QString viewType() const = 0;
  virtual void toggleView() = 0;
  /** @brief 复位视图方向：清除画布平面旋转（标尺/角标随之恢复坐标刻度）。 */
  virtual void resetViewOrientation() = 0;
  virtual void focusOnPoint(double x, double y) = 0;
  /** @brief 居中到世界点，并把正交比例固定为 pixelsPerMeter。 */
  virtual void focusOnPointAtScale(double x, double y, double pixelsPerMeter) = 0;
  virtual void focusOnRegion(double minX, double minY, double maxX, double maxY) = 0;
  virtual QPointF viewCenter() const = 0;

  virtual const Camera& camera() const = 0;
  virtual Camera& camera() = 0;

  // ---- 坐标换算 ----
  virtual QPointF screenToWorld(const QPoint& screenPos) const = 0;
  virtual QPolygonF screenRectToMap(const QPoint& start, const QPoint& end) const = 0;

  // ---- 模式 ----
  virtual void setDisplayOnly(bool displayOnly) = 0;
  virtual void setEditModeActive(bool active) = 0;
  virtual bool isEditModeActive() const = 0;
  virtual void setCurveControlModeActive(bool active) = 0;
  virtual bool isCurveControlModeActive() const = 0;
  virtual void setMeasureModeActive(bool active) = 0;
  virtual bool isMeasureModeActive() const = 0;
  virtual void setCurveControlDragActive(bool active) = 0;
  virtual bool isCurveControlDragActive() const = 0;
  virtual void resetInteractionState() = 0;
  virtual void cancelBoxSelection() = 0;

  // ---- 渲染控制 ----
  virtual void forceRefresh() = 0;
  virtual void setRenderingActive(bool active) = 0;
  virtual void focusRenderPanel() = 0;

  /**
   * @brief 旧画布快照/兼容接口的推荐像素尺寸。
   *
   * 默认给控件物理像素的 2 倍，保证“放大也能看清单个站点”；不设像素总量
   * 上限。点云导出俯视路径已改用固定 1 m = 80 px，不再调用这里；透视回退
   * 仍按当前投影和点云图原生分辨率计算。
   */
  virtual QSize recommendedSnapshotSize() const
  {
    const qreal dpr = devicePixelRatioF() > 0.0 ? devicePixelRatioF() : 1.0;
    return QSize(qMax(1, qRound(width() * dpr * 2.0)),
                 qMax(1, qRound(height() * dpr * 2.0)));
  }

  /**
   * @brief 按当前相机投影导出时的推荐像素尺寸（透视回退沿用）。
   *
   * 尺寸由画布 DPR、4K 长边下限和视野内点云图原生分辨率决定；俯视标准
   * 1 m 比例导出不使用这个值。默认实现退回旧视口快照尺寸。
   */
  virtual QSize recommendedViewportSnapshotSize() const { return recommendedSnapshotSize(); }

  /**
   * @brief 点击导出时冻结当前视野，生成不受后续交互影响的点云导出规格。
   *
   * 俯视正交（含平面旋转）记录当前可见范围，按 1 m = 80 px 构造目标相机，
   * 输出只由范围决定；透视没有统一米制比例，继续按当前相机投影和旧清晰度
   * 规则生成规格。规格同时冻结相机/视口/像素比，文件对话框期间缩放、平移、
   * 旋转或改窗口尺寸都不会改变成图范围。
   */
  virtual bool capturePointCloudExport(PointCloudExportSpec* spec,
                                       QString* error = nullptr) const
  {
    Q_UNUSED(spec);
    if (error != nullptr)
    {
      *error = QStringLiteral("当前画布不支持点云范围导出");
    }
    return false;
  }

  /**
   * @brief 按冻结规格开始一次点云导出快照。
   *
   * 与 beginViewportSnapshot 共用分块/文字叠加机制，但相机、逻辑视口和像素比
   * 全部来自规格，不再取实时控件/相机。调用方负责逐块渲染、compose 和 end。
   */
  virtual bool beginPointCloudExportSnapshot(const PointCloudExportSpec& spec,
                                             QString* error = nullptr)
  {
    Q_UNUSED(spec);
    if (error != nullptr)
    {
      *error = QStringLiteral("当前画布不支持按冻结规格导出点云");
    }
    return false;
  }

  /**
   * @brief 开始一次按当前视野分辨率逐瓦片导出。
   *
   * 进入后视图捕获相机与视口、冻结场景内容；后续内容更新排队到结束/取消后
   * 补放。每次只渲染指定输出区域的瓦片，调用方负责跨事件循环分批调用，
   * 最后用 composeViewportSnapshot() 绘制文字/站点标签并调用
   * endViewportSnapshot()。不支持的视图直接返回失败，不生成低清截图。
   */
  virtual bool beginViewportSnapshot(const QSize& pixelSize, QString* error = nullptr)
  {
    Q_UNUSED(pixelSize);
    if (error != nullptr)
    {
      *error = QStringLiteral("当前画布不支持超高清视野导出");
    }
    return false;
  }
  /** @brief 渲染成图中的一个瓦片区域（输出像素坐标，左上原点）。 */
  virtual QImage renderViewportSnapshotTile(const QRect& pixelRect, QString* error = nullptr)
  {
    Q_UNUSED(pixelRect);
    if (error != nullptr)
    {
      *error = QStringLiteral("当前画布不支持超高清视野导出");
    }
    return QImage();
  }
  /** @brief 在已拼好的栅格成图上统一绘制文字/站点标签等叠加层。 */
  virtual bool composeViewportSnapshot(QImage* target, QString* error = nullptr)
  {
    Q_UNUSED(target);
    if (error != nullptr)
    {
      *error = QStringLiteral("当前画布不支持超高清视野导出");
    }
    return false;
  }
  /** @brief 结束本次视野导出并补放期间排队的场景更新；可重复调用。 */
  virtual void endViewportSnapshot() {}
  /** @brief 当前是否处于视野导出快照中。 */
  virtual bool isViewportSnapshotActive() const { return false; }
  /** @brief 当前视野内有效点云图的原生 px/m（无点云图/透视时为 0）。 */
  virtual double viewportSnapshotPointCloudPixelsPerMeter() const { return 0.0; }

  /**
   * @brief 按像素尺寸离屏渲染一帧（旧视口快照能力，当前导出不再使用）。
   *
   * 默认实现退化为 `grabFramebuffer()` 缩放（无 GL 的测试环境也能用），并在
   * `error` 里说明清晰度受限；GlMapView 用 FBO 在目标分辨率上真实重绘。
   * @param pixelSize 输出像素尺寸（调用方不设像素总量上限）。
   * @param error     失败/降级原因（可为空）。
   * @return 输出图像；失败返回空 QImage。
   */
  virtual QImage renderSnapshot(const QSize& pixelSize, QString* error = nullptr)
  {
    // 默认实现：抓当前帧缓冲再缩放（无 GL 的测试环境/非 GlMapView 视图的兜底）。
    const QImage frame = grabFramebuffer();
    if (frame.isNull() || pixelSize.isEmpty())
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("画布尚未就绪，无法导出图片");
      }
      return QImage();
    }
    if (error != nullptr)
    {
      *error = QStringLiteral("当前视图只能截屏放大导出（清晰度受限）");
    }
    return frame.scaled(pixelSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  }

  /** @brief GL 不可用时的原因（空字符串表示正常）。 */
  virtual QString degradationReason() const = 0;

signals:
  void mousePressedSignal(QMouseEvent* event);
  void mouseReleasedSignal(QMouseEvent* event);
  void mouseMovedSignal(QMouseEvent* event);
  void worldMouseMovedSignal(const QPointF& worldPos);
  void keyPressedSignal(int key, Qt::KeyboardModifiers modifiers);
  void keyReleasedSignal(int key, Qt::KeyboardModifiers modifiers);

  void leftClickSignal(const QPointF& worldPos);
  void ctrlClickSignal(const QPointF& worldPos, const QPoint& screenPos);
  void rightClickSignal(const QPointF& worldPos, const QPoint& screenPos);
  /**
   * @brief 右键上下文菜单请求（来自 QWidget::contextMenuEvent）。
   *
   * globalPos 由 Qt 直接给出，调用方**不要**再做 mapToGlobal 换算。
   */
  void contextMenuRequested(const QPointF& worldPos, const QPoint& globalPos);

  void boxSelectStarted(const QPoint& screenPos);
  void boxSelectUpdated(const QPoint& screenPos);
  void boxSelectFinished(const std::vector<int>& selectedIds);
  void boxSelectCanceled();

  /**
   * @brief 左键按下时的曲线控制点命中请求（曲线编辑模式激活期间）。
   *
   * withCtrl=true 表示 Ctrl+左键。接收方若命中控制点并开始拖拽，必须**同步**调用
   * setCurveControlDragActive(true)；视图随后接管本次手势：
   *   - 不启动框选（路径编辑期间 Ctrl+左键拖拽让位给控制点）；
   *   - 不发送 ctrlClick / leftClick；
   *   - 移动时发 curveControlMouseMoved，左键松开时发 curveControlDragEnded。
   * 未命中时也允许接收方忽略，此时本次手势同样不会启动框选。
   */
  void curveControlPointClicked(const QPointF& worldPos, bool withCtrl);
  void curveControlMouseMoved(const QPoint& screenPos);
  /** @brief 控制点拖拽手势结束（左键松开或被交互重置）。 */
  void curveControlDragEnded();

  /** @brief 视角变化（用于状态栏显示与持久化）。 */
  void cameraChanged();

  /** @brief GL 初始化失败（已自动降级为不渲染）。 */
  void rendererUnavailable(const QString& reason);
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_MAP_VIEW_H
