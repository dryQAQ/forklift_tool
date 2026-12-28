#include "ant_ui/tool/raster_eraser.h"

#include "ant_ui/view/map_image_layer.h"
#include "ant_ui/view/map_view.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ant_ui
{
namespace tool
{
namespace
{

constexpr int kMaxUndoStrokes = 20;
constexpr int kMaxPatchesPerStroke = 2048;
constexpr qint64 kMaxPatchArea = 4 * 1024 * 1024;
constexpr int kMaxInterpolationSteps = 2048;

QRect circleBounds(const QPointF& center, double radius)
{
  return QRect(QPoint(static_cast<int>(std::floor(center.x() - radius)),
                      static_cast<int>(std::floor(center.y() - radius))),
               QPoint(static_cast<int>(std::ceil(center.x() + radius)),
                      static_cast<int>(std::ceil(center.y() + radius))));
}

/** @brief 把 source 的像素按 topLeft 写入 target；要求两边都是 RGBA8888。 */
void blitImage(QImage* target, const QImage& source, const QPoint& topLeft)
{
  if (target == nullptr || source.isNull())
  {
    return;
  }
  const QRect targetRect(0, 0, target->width(), target->height());
  const QRect sourceRect(QPoint(0, 0), source.size());
  const QRect dst = QRect(topLeft, source.size()).intersected(targetRect);
  if (dst.isEmpty())
  {
    return;
  }
  const QRect src = dst.translated(-topLeft).intersected(sourceRect);
  if (src.isEmpty())
  {
    return;
  }
  const int bytes = src.width() * 4;
  for (int y = 0; y < src.height(); ++y)
  {
    std::memcpy(target->scanLine(dst.top() + y) + dst.left() * 4,
                source.constScanLine(src.top() + y) + src.left() * 4,
                static_cast<std::size_t>(bytes));
  }
}

} // namespace

RasterEraser::RasterEraser(int radiusPx)
{
  setRadiusPx(radiusPx);
}

void RasterEraser::setRadiusPx(int radiusPx)
{
  radiusPx_ = std::clamp(radiusPx, 2, 64);
}

QPointF RasterEraser::imagePointForWorld(const QPointF& world) const
{
  if (working_.isNull() || !(worldRect_.width() > 0.0) || !(worldRect_.height() > 0.0))
  {
    return QPointF(-1.0, -1.0);
  }
  const double fx = (world.x() - worldRect_.x()) / worldRect_.width();
  const double fy =
      (worldRect_.y() + worldRect_.height() - world.y()) / worldRect_.height();
  return QPointF(fx * working_.width(), fy * working_.height());
}

double RasterEraser::imageRadiusForScreen(const QPoint& screenPos) const
{
  if (view_ == nullptr || working_.isNull() || !(worldRect_.width() > 0.0) ||
      !(worldRect_.height() > 0.0))
  {
    return 1.0;
  }

  const QPointF centerWorld = view_->screenToWorld(screenPos);
  const QPointF xWorld = view_->screenToWorld(screenPos + QPoint(radiusPx_, 0));
  const QPointF yWorld = view_->screenToWorld(screenPos + QPoint(0, radiusPx_));
  const double worldRx =
      std::hypot(xWorld.x() - centerWorld.x(), xWorld.y() - centerWorld.y());
  const double worldRy =
      std::hypot(yWorld.x() - centerWorld.x(), yWorld.y() - centerWorld.y());
  const double xScale = worldRect_.width() / std::max(1, working_.width());
  const double yScale = worldRect_.height() / std::max(1, working_.height());

  double imageRadius = 0.0;
  if (std::isfinite(worldRx) && std::isfinite(worldRy) && worldRx > 0.0 && worldRy > 0.0)
  {
    imageRadius = 0.5 * (worldRx / xScale + worldRy / yScale);
  }
  else if (std::isfinite(xScale) && xScale > 0.0)
  {
    imageRadius = radiusPx_ / xScale;
  }
  if (!std::isfinite(imageRadius) || imageRadius <= 0.0)
  {
    imageRadius = 1.0;
  }
  const double maxRadius =
      std::max(1.0, 0.5 * std::min(working_.width(), working_.height()));
  return std::clamp(imageRadius, 1.0, maxRadius);
}

std::uint64_t RasterEraser::eraseCircle(const QPointF& center, double radius)
{
  if (working_.isNull() || radius <= 0.0)
  {
    return 0;
  }
  const QRect bounds = circleBounds(center, radius)
                           .intersected(QRect(0, 0, working_.width(), working_.height()));
  if (bounds.isEmpty())
  {
    return 0;
  }

  const double r2 = radius * radius;
  std::uint64_t erased = 0;
  for (int y = bounds.top(); y <= bounds.bottom(); ++y)
  {
    const double dy = y + 0.5 - center.y();
    if (dy * dy > r2)
    {
      continue;
    }
    unsigned char* line = working_.scanLine(y);
    for (int x = bounds.left(); x <= bounds.right(); ++x)
    {
      const double dx = x + 0.5 - center.x();
      if (dx * dx + dy * dy > r2)
      {
        continue;
      }
      unsigned char* pixel = line + x * 4;
      if (pixel[3] == 0)
      {
        continue;
      }
      pixel[0] = 0;
      pixel[1] = 0;
      pixel[2] = 0;
      pixel[3] = 0;
      ++erased;
    }
  }
  return erased;
}

bool RasterEraser::eraseSegment(const QPointF& from, const QPointF& to, double radius)
{
  if (working_.isNull())
  {
    return false;
  }

  QVector<QPointF> centers;
  const double distance = std::hypot(to.x() - from.x(), to.y() - from.y());
  const double step = std::max(1.0, radius * 0.5);
  int steps = distance <= 0.0 ? 1 : static_cast<int>(std::ceil(distance / step));
  steps = std::clamp(steps, 1, kMaxInterpolationSteps);
  centers.reserve(steps + 1);
  for (int i = 0; i <= steps; ++i)
  {
    const double t = static_cast<double>(i) / static_cast<double>(steps);
    centers.append(QPointF(from.x() + (to.x() - from.x()) * t,
                           from.y() + (to.y() - from.y()) * t));
  }

  const QRect imageRect(0, 0, working_.width(), working_.height());
  QRect dirty;
  for (const QPointF& center : centers)
  {
    const QRect bounds = circleBounds(center, radius).intersected(imageRect);
    if (!bounds.isEmpty())
    {
      dirty = dirty.isNull() ? bounds : dirty.united(bounds);
    }
  }
  if (dirty.isEmpty())
  {
    return false;
  }

  const qint64 area = static_cast<qint64>(dirty.width()) * dirty.height();
  const bool canRecordUndo = !undoOverflow_ &&
                             currentPatches_.size() < kMaxPatchesPerStroke &&
                             area <= kMaxPatchArea;
  QImage before;
  if (canRecordUndo)
  {
    before = working_.copy(dirty);
  }

  std::uint64_t erased = 0;
  for (const QPointF& center : centers)
  {
    erased += eraseCircle(center, radius);
  }
  if (erased == 0)
  {
    return false;
  }

  changed_ = true;
  lastStrokeErasedPixels_ += erased;
  if (canRecordUndo && !before.isNull())
  {
    Patch patch;
    patch.rect = dirty;
    patch.before = before;
    currentPatches_.append(patch);
    if (currentPatches_.size() >= kMaxPatchesPerStroke)
    {
      undoOverflow_ = true;
      currentPatches_.clear();
    }
  }
  else
  {
    // 本笔太大/旧记录已溢出：仍继续擦，但本笔不进入撤销栈。
    undoOverflow_ = true;
    currentPatches_.clear();
  }

  if (view_ != nullptr)
  {
    const QImage after = working_.copy(dirty);
    view_->updateImageLayerPatch(layerId_, after, dirty.topLeft());
  }
  return true;
}

bool RasterEraser::begin(forklift_nav::RvizEmbedWidget* canvas, view::IMapView* view,
                         int floor, const QPoint& screenPos)
{
  if (stroking_)
  {
    finish();
  }
  resetStrokeState();
  if (canvas == nullptr || view == nullptr)
  {
    return false;
  }

  const QPointF world = view->screenToWorld(screenPos);
  const QVector<view::MapImageLayer> images = canvas->importedPointCloudImages(floor);
  view::MapImageLayer target;
  QPointF imagePos;
  bool found = false;
  for (int i = images.size() - 1; i >= 0; --i)
  {
    const view::MapImageLayer& layer = images.at(i);
    if (!layer.isValid() || !layer.image.hasAlphaChannel() ||
        !(layer.worldRect.width() > 0.0) || !(layer.worldRect.height() > 0.0))
    {
      continue;
    }
    if (world.x() < layer.worldRect.x() || world.y() < layer.worldRect.y() ||
        world.x() >= layer.worldRect.x() + layer.worldRect.width() ||
        world.y() >= layer.worldRect.y() + layer.worldRect.height())
    {
      continue;
    }

    QImage image = layer.image;
    if (image.format() != QImage::Format_RGBA8888)
    {
      image = image.convertToFormat(QImage::Format_RGBA8888);
    }
    if (image.isNull() || !image.hasAlphaChannel())
    {
      continue;
    }

    const double fx = (world.x() - layer.worldRect.x()) / layer.worldRect.width();
    const double fy =
        (layer.worldRect.y() + layer.worldRect.height() - world.y()) /
        layer.worldRect.height();
    const QPointF candidate(fx * image.width(), fy * image.height());
    if (candidate.x() < 0.0 || candidate.y() < 0.0 ||
        candidate.x() >= image.width() || candidate.y() >= image.height())
    {
      continue;
    }

    target = layer;
    target.image = image;
    imagePos = candidate;
    found = true;
    break;
  }
  if (!found)
  {
    return false;
  }

  canvas_ = canvas;
  view_ = view;
  floor_ = floor;
  layerId_ = target.id;
  worldRect_ = target.worldRect;
  working_ = target.image;
  originalUserModified_ = target.userModified;
  lastImagePos_ = imagePos;
  lastStrokeErasedPixels_ = 0;
  changed_ = false;
  undoOverflow_ = false;
  currentPatches_.clear();
  stroking_ = true;

  // 从按下开始锁定 userModified：即使笔画进行中点云显示变换变化，
  // 画布也不会把这张图作废。无像素变化时 finish() 会恢复原值。
  view::MapImageLayer locked = target;
  locked.image = working_;
  locked.userModified = true;
  canvas_->updateImportedPointCloudImage(floor_, locked);

  const double radius = imageRadiusForScreen(screenPos);
  eraseSegment(imagePos, imagePos, radius);
  return true;
}

bool RasterEraser::eraseTo(const QPoint& screenPos)
{
  if (!stroking_ || view_ == nullptr)
  {
    return false;
  }
  const QPointF world = view_->screenToWorld(screenPos);
  const QPointF imagePos = imagePointForWorld(world);
  const double radius = imageRadiusForScreen(screenPos);
  const bool erased = eraseSegment(lastImagePos_, imagePos, radius);
  lastImagePos_ = imagePos;
  return erased;
}

bool RasterEraser::finish()
{
  if (finishing_ || !stroking_)
  {
    return false;
  }
  finishing_ = true;
  stroking_ = false;

  bool committed = false;
  if (canvas_ != nullptr)
  {
    const QVector<view::MapImageLayer> images =
        canvas_->importedPointCloudImages(floor_);
    auto it = std::find_if(images.constBegin(), images.constEnd(),
                           [this](const view::MapImageLayer& layer) {
                             return layer.id == layerId_;
                           });
    if (it != images.constEnd())
    {
      if (changed_)
      {
        view::MapImageLayer layer = *it;
        layer.image = working_;
        layer.userModified = true;
        layer.touch();
        canvas_->updateImportedPointCloudImage(floor_, layer);
        committed = true;

        if (!undoOverflow_ && !currentPatches_.isEmpty())
        {
          StrokeRecord record;
          record.floor = floor_;
          record.layerId = layerId_;
          record.patches = currentPatches_;
          QVector<StrokeRecord>& bucket = undoByFloor_[floor_];
          bucket.append(record);
          while (bucket.size() > kMaxUndoStrokes)
          {
            bucket.removeFirst();
          }
        }
      }
      else if (!originalUserModified_)
      {
        // 只是按下/松开、没有真的擦到点：解除 begin() 时的临时锁定。
        view::MapImageLayer layer = *it;
        layer.userModified = false;
        canvas_->updateImportedPointCloudImage(floor_, layer);
      }
    }
  }

  resetStrokeState();
  finishing_ = false;
  return committed;
}

bool RasterEraser::layerExists(forklift_nav::RvizEmbedWidget* canvas, int floor,
                               quint64 id) const
{
  if (canvas == nullptr || id == 0)
  {
    return false;
  }
  const QVector<view::MapImageLayer> images = canvas->importedPointCloudImages(floor);
  for (const view::MapImageLayer& layer : images)
  {
    if (layer.id == id)
    {
      return true;
    }
  }
  return false;
}

void RasterEraser::applyPatches(QImage* target, const QVector<Patch>& patches) const
{
  if (target == nullptr || target->isNull())
  {
    return;
  }
  for (int i = patches.size() - 1; i >= 0; --i)
  {
    QImage before = patches.at(i).before;
    if (before.format() != QImage::Format_RGBA8888)
    {
      before = before.convertToFormat(QImage::Format_RGBA8888);
    }
    blitImage(target, before, patches.at(i).rect.topLeft());
  }
}

bool RasterEraser::hasUndo(forklift_nav::RvizEmbedWidget* canvas, int floor)
{
  auto it = undoByFloor_.find(floor);
  if (it == undoByFloor_.end())
  {
    return false;
  }
  QVector<StrokeRecord>& bucket = it.value();
  while (!bucket.isEmpty())
  {
    if (layerExists(canvas, floor, bucket.constLast().layerId))
    {
      return true;
    }
    bucket.removeLast();
  }
  undoByFloor_.erase(it);
  return false;
}

RasterEraser::UndoResult RasterEraser::undoLast(forklift_nav::RvizEmbedWidget* canvas,
                                                int floor)
{
  if (canvas == nullptr)
  {
    return UndoResult::NoHistory;
  }
  auto it = undoByFloor_.find(floor);
  if (it == undoByFloor_.end())
  {
    return UndoResult::NoHistory;
  }

  bool stale = false;
  QVector<StrokeRecord>& bucket = it.value();
  while (!bucket.isEmpty())
  {
    StrokeRecord record = bucket.constLast();
    const QVector<view::MapImageLayer> images = canvas->importedPointCloudImages(floor);
    auto layerIt = std::find_if(images.constBegin(), images.constEnd(),
                                [&record](const view::MapImageLayer& layer) {
                                  return layer.id == record.layerId;
                                });
    if (layerIt == images.constEnd())
    {
      bucket.removeLast();
      stale = true;
      continue;
    }

    view::MapImageLayer layer = *layerIt;
    QImage restored = layer.image;
    if (restored.format() != QImage::Format_RGBA8888)
    {
      restored = restored.convertToFormat(QImage::Format_RGBA8888);
    }
    applyPatches(&restored, record.patches);
    layer.image = restored;
    layer.userModified = true;
    layer.touch();
    canvas->updateImportedPointCloudImage(floor, layer);
    bucket.removeLast();
    if (bucket.isEmpty())
    {
      undoByFloor_.erase(it);
    }
    return UndoResult::Undone;
  }

  undoByFloor_.erase(it);
  return stale ? UndoResult::LayerMissing : UndoResult::NoHistory;
}

void RasterEraser::pruneUndoHistory(forklift_nav::RvizEmbedWidget* canvas, int floor)
{
  auto it = undoByFloor_.find(floor);
  if (it == undoByFloor_.end())
  {
    return;
  }
  QVector<StrokeRecord>& bucket = it.value();
  for (int i = bucket.size() - 1; i >= 0; --i)
  {
    if (!layerExists(canvas, floor, bucket.at(i).layerId))
    {
      bucket.removeAt(i);
    }
  }
  if (bucket.isEmpty())
  {
    undoByFloor_.erase(it);
  }
}

void RasterEraser::clearUndoHistory()
{
  undoByFloor_.clear();
}

void RasterEraser::resetStrokeState()
{
  canvas_ = nullptr;
  view_ = nullptr;
  floor_ = 0;
  layerId_ = 0;
  worldRect_ = QRectF();
  working_ = QImage();
  stroking_ = false;
  finishing_ = false;
  changed_ = false;
  originalUserModified_ = false;
  undoOverflow_ = false;
  lastImagePos_ = QPointF();
  currentPatches_.clear();
}

} // namespace tool
} // namespace ant_ui
