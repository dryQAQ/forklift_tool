/**
 * @file map_image_layer.h
 * @brief 画布点图层：可整体放置、后续可擦除/复制/另存的透明背景点图
 *
 * 设计目的：点云导入后生成的俯视点图不再只是一张贴图，而是一个
 * **可编辑的数据对象**，为后续「橡皮擦 / 整体移动 / 整体复制 / 另存为 PNG」
 * 预留稳定的身份与版本契约：
 *   - `id`：图层身份。复制必须换新 id，视图按 id 管理 GPU 纹理。
 *   - `revision`：像素版本。任何像素修改（擦除）后必须 `touch()` 并回写，
 *     视图据此判断是否需要重新上传纹理；只改 `worldRect` 不需要 bump。
 *   - `worldRect`：图层独立的世界坐标放置（米）。整体移动只改它，不会重新
 *     运行 pcd2grid、不会丢失擦除结果。
 *   - `userModified`：被擦除/移动/复制过。点云显示变换变化时，页面据此
 *     跳过“按点云自动重生成”，避免覆盖用户编辑。
 *
 * 本次只把模型与渲染链路建好，不实现橡皮擦/移动/复制/另存的界面。
 */
#ifndef ANT_UI_VIEW_MAP_IMAGE_LAYER_H
#define ANT_UI_VIEW_MAP_IMAGE_LAYER_H

#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QtGlobal>

namespace ant_ui
{
namespace view
{

/** @brief 一张按世界坐标放置的灰度栅格图层（0=障碍，255=背景）。 */
struct MapImageLayer
{
  /** @brief 图层身份；0 视为无效。复制时必须由 nextMapImageLayerId() 分配新值。 */
  quint64 id{0};
  /**
   * @brief 像素版本号。
   *
   * 擦除/编辑像素后必须 `touch()` 并通过画布 update 接口回写；视图只在
   * revision 变化时重传纹理。仅改 `worldRect` 不需要修改它。
   */
  quint64 revision{0};
  /** @brief 可编辑点图：RGBA8888，保留点为白色不透明、背景 alpha=0；另存 PNG 也用它。 */
  QImage image;
  /** @brief 世界坐标放置：x=左边界、y=下边界、w/h=米（只支持轴对齐平移）。 */
  QRectF worldRect;
  /** @brief 已被擦除/移动/复制；禁止按点云自动重生成。 */
  bool userModified{false};
  /** @brief 来源说明（文件名/“导入点云”），用于日志与后续另存信息，不参与渲染。 */
  QString sourceLabel;

  bool isValid() const
  {
    return id != 0 && !image.isNull() && worldRect.isValid();
  }

  /** @brief 像素已修改：递增版本号，让画布重新上传纹理。 */
  void touch() { ++revision; }
};

/**
 * @brief 分配一个图层 id。
 *
 * 只在 GUI 线程调用（出图、复制都由页面/画布在 GUI 线程发起）。
 * 函数内静态计数在 C++ 内联函数中跨编译单元唯一。
 */
inline quint64 nextMapImageLayerId()
{
  static quint64 next = 0;
  return ++next;
}

/**
 * @brief 深拷贝一个图层：新 id、像素独立、按 offset 平移、标记 userModified。
 *
 * 用 QImage::copy() 深拷贝而不是共享隐式副本：后续对副本擦除时不能影响原图。
 * 本次不接 UI，供后续「整体复制」直接调用。
 */
inline MapImageLayer duplicateMapImageLayer(const MapImageLayer& source,
                                            const QPointF& offset)
{
  MapImageLayer copy = source;
  copy.id = nextMapImageLayerId();
  copy.revision = 0;
  copy.image = source.image.copy();
  copy.worldRect = source.worldRect.translated(offset);
  copy.userModified = true;
  return copy;
}

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_MAP_IMAGE_LAYER_H
