/**
 * @file raster_eraser.h
 * @brief 点云点图的橡皮擦：屏幕笔刷 → 图像像素擦除、局部纹理补丁、逐笔撤销。
 *
 * 本类只负责“一笔之内”的数据与撤销记录；何时进入/退出橡皮擦、鼠标事件
 * 如何路由、快捷键如何让位由 JsonEditorPage 决定。
 */
#ifndef ANT_UI_TOOL_RASTER_ERASER_H
#define ANT_UI_TOOL_RASTER_ERASER_H

#include <QHash>
#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QString>
#include <QVector>
#include <cstdint>

namespace forklift_nav
{
class RvizEmbedWidget;
}

namespace ant_ui
{
namespace view
{
class IMapView;
}

namespace tool
{

class RasterEraser
{
public:
  enum class UndoResult
  {
    Undone,
    NoHistory,
    LayerMissing,
  };

  explicit RasterEraser(int radiusPx = 12);
  ~RasterEraser() = default;

  void setRadiusPx(int radiusPx);
  int radiusPx() const { return radiusPx_; }

  /**
   * @brief 开始一笔：选中最上层光标下的 RGBA 点图，复制为工作图并锁定 userModified。
   * @return false 表示没有可擦除的点图（光标不在图内/图无 alpha）。
   */
  bool begin(forklift_nav::RvizEmbedWidget* canvas, view::IMapView* view, int floor,
             const QPoint& screenPos);
  /** @brief 拖动擦除；返回本事件是否有像素变化。 */
  bool eraseTo(const QPoint& screenPos);
  /** @brief 结束一笔：有变化则提交图层（revision++/userModified=true），无变化则解锁。 */
  bool finish();

  bool stroking() const { return stroking_; }
  std::uint64_t lastStrokeErasedPixels() const { return lastStrokeErasedPixels_; }

  /** @brief 当前楼层是否还有可撤销的橡皮擦笔画（会顺手丢弃图层已不存在的记录）。 */
  bool hasUndo(forklift_nav::RvizEmbedWidget* canvas, int floor);
  /** @brief 撤销当前楼层最近一笔擦除并整图提交。 */
  UndoResult undoLast(forklift_nav::RvizEmbedWidget* canvas, int floor);
  /** @brief 丢弃当前楼层已失效图层的撤销记录（图像被重新生成/删除时调用）。 */
  void pruneUndoHistory(forklift_nav::RvizEmbedWidget* canvas, int floor);
  void clearUndoHistory();

private:
  struct Patch
  {
    QRect rect;
    QImage before;
  };

  struct StrokeRecord
  {
    int floor{0};
    quint64 layerId{0};
    QVector<Patch> patches;
  };

  QPointF imagePointForWorld(const QPointF& world) const;
  double imageRadiusForScreen(const QPoint& screenPos) const;
  void resetStrokeState();
  bool eraseSegment(const QPointF& from, const QPointF& to, double radius);
  std::uint64_t eraseCircle(const QPointF& center, double radius);
  bool layerExists(forklift_nav::RvizEmbedWidget* canvas, int floor, quint64 id) const;
  void applyPatches(QImage* target, const QVector<Patch>& patches) const;

  int radiusPx_{12};
  forklift_nav::RvizEmbedWidget* canvas_{nullptr};
  view::IMapView* view_{nullptr};
  int floor_{0};
  quint64 layerId_{0};
  QRectF worldRect_;
  QImage working_;
  bool stroking_{false};
  bool finishing_{false};
  bool changed_{false};
  bool originalUserModified_{false};
  bool undoOverflow_{false};
  QPointF lastImagePos_;
  QVector<Patch> currentPatches_;
  std::uint64_t lastStrokeErasedPixels_{0};
  QHash<int, QVector<StrokeRecord>> undoByFloor_;
};

} // namespace tool
} // namespace ant_ui

#endif // ANT_UI_TOOL_RASTER_ERASER_H
