#include "ant_ui/view/text_layout.h"

#include <QFont>
#include <QFontMetricsF>
#include <QHash>

#include <algorithm>
#include <cmath>
#include <map>

namespace ant_ui
{
namespace view
{
namespace
{

constexpr int kMinPixelSize = kMinTextPixelSize;
constexpr int kMaxPixelSize = kMaxTextPixelSize;
/** @brief 文字尺寸缓存上限，超过就整体清空（避免站点频繁改名时无限增长）。 */
constexpr int kMaxCachedSizes = 200000;

QColor toColor(const Rgba& rgba)
{
  return QColor(static_cast<int>(rgba.r * 255.0f), static_cast<int>(rgba.g * 255.0f),
                static_cast<int>(rgba.b * 255.0f), static_cast<int>(rgba.a * 255.0f));
}

/**
 * @brief 文字尺寸缓存（字号 + 文本 → 像素尺寸）。
 *
 * 每帧都要排版，但站点名称在一次编辑里几乎不变；没缓存时每帧要为 1 万条文字
 * 重新做字形整形（Release 下约 30 ms，把 50 FPS 直接吃掉）。
 * 命中缓存后只剩一次哈希查找，静止帧的文字开销可以忽略。
 */
QHash<QPair<int, QString>, QSizeF>& textSizeCache()
{
  static QHash<QPair<int, QString>, QSizeF> cache;
  return cache;
}

}  // namespace

void clearTextMetricsCache()
{
  textSizeCache().clear();
}

QVector<TextPlacement> layoutTexts(const QVector<TextItem>& items, const Camera& camera,
                                   const QRect& viewport, double devicePixelRatio,
                                   const QFont& baseFont, double pixelSizeScale)
{
  QVector<TextPlacement> placements;
  if (items.isEmpty() || viewport.isEmpty())
  {
    return placements;
  }
  if (!(pixelSizeScale > 0.0) || !std::isfinite(pixelSizeScale))
  {
    pixelSizeScale = 1.0;
  }
  const double minPixelSize = kMinPixelSize * pixelSizeScale;
  const double maxPixelSize = std::max(minPixelSize, kMaxPixelSize * pixelSizeScale);

  const QRectF viewportF(viewport);
  const bool ortho = camera.mode() == ViewMode::TopDownOrtho;
  // 先用世界矩形粗筛，避免对屏幕外的标签做投影（全景下 1 万条标签的投影
  // 本身就要 5 ms 左右）。留一点余量，保证边缘标签不被误裁。
  QRectF worldCull = camera.visibleWorldRect();
  if (!worldCull.isEmpty())
  {
    worldCull.adjust(-worldCull.width() * 0.02, -worldCull.height() * 0.02,
                     worldCull.width() * 0.02, worldCull.height() * 0.02);
  }
  // 度量对象按字号缓存：同一字号只构造一次 QFontMetricsF。
  // 用 std::map 而不是 QHash：QFontMetricsF 没有默认构造函数。
  std::map<int, QFontMetricsF> metricsBySize;
  QFont font = baseFont;
  QHash<int, QVector<int>> indicesBySize;

  placements.reserve(items.size());
  for (int index = 0; index < items.size(); ++index)
  {
    const TextItem& item = items.at(index);
    if (item.text.isEmpty())
    {
      continue;
    }

    if (!worldCull.isEmpty() && !worldCull.contains(item.world.x(), item.world.y()))
    {
      continue;  // 世界坐标粗筛：不需要投影
    }

    double pixelHeight = 0.0;
    QPointF screen;
    if (ortho)
    {
      // 正交视角的字高只与 scale 有关；字号在下面统一夹到 [10, 96]，
      // 不因缩小而丢弃标签（站点 ID 必须始终可见）。
      pixelHeight = item.heightMeters * camera.scale();
      screen = camera.worldToScreen(QPointF(item.world.x(), item.world.y()));
    }
    else
    {
      screen = camera.worldToScreen(QPointF(item.world.x(), item.world.y()));
      const QPointF above = camera.worldToScreen(
          QPointF(item.world.x(), item.world.y() + item.heightMeters));
      pixelHeight = std::abs(screen.y() - above.y());
    }
    if (!viewportF.contains(screen))
    {
      continue;  // 投影后判一次（透视视角下世界矩形与屏幕矩形不重合）
    }
    pixelHeight = std::clamp(pixelHeight, minPixelSize, maxPixelSize);
    const int pixelSize = static_cast<int>(std::lround(pixelHeight));

    if (!metricsBySize.count(pixelSize))
    {
      font.setPixelSize(pixelSize);
      metricsBySize.emplace(pixelSize, QFontMetricsF(font));
    }
    const QFontMetricsF& metrics = metricsBySize.find(pixelSize)->second;

    QHash<QPair<int, QString>, QSizeF>& sizes = textSizeCache();
    const QPair<int, QString> key(pixelSize, item.text);
    const auto cached = sizes.constFind(key);
    QSizeF size;
    if (cached != sizes.constEnd())
    {
      size = cached.value();
    }
    else
    {
      size = metrics.size(Qt::TextSingleLine, item.text);
      if (sizes.size() < kMaxCachedSizes)
      {
        sizes.insert(key, size);
      }
    }

    TextPlacement placement;
    placement.text = item.text;
    placement.color = toColor(item.color);
    placement.pixelSize = pixelSize;
    placement.size = size;
    placement.icon = item.icon;
    placement.iconColor = toColor(item.iconColor);
    placement.iconWorld = item.iconWorld;
    // 锚点：水平居中，垂直保留抽取前的基线位置（QPainter::drawText(QPointF)
    // 把 position 当作基线；绘制端再按 size/ascent 做视口边缘夹取）。
    placement.anchor = QPointF(screen.x() - size.width() / 2.0 + item.screenOffset.x(),
                               screen.y() - size.height() / devicePixelRatio +
                                   item.heightMeters * 0.5 + item.screenOffset.y());
    indicesBySize[pixelSize].append(placements.size());
    placements.append(placement);
  }

  // 按字号分桶输出：同一字号的文字连续，调用方每个字号只需 setFont 一次。
  QVector<int> sizes = indicesBySize.keys().toVector();
  std::sort(sizes.begin(), sizes.end());
  QVector<TextPlacement> grouped;
  grouped.reserve(placements.size());
  for (int size : sizes)
  {
    for (int index : indicesBySize.value(size))
    {
      grouped.append(placements.at(index));
    }
  }
  return grouped;
}

}  // namespace view
}  // namespace ant_ui
