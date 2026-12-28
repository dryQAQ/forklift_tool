#include "ant_ui/tool/map_ruler_widget.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPen>
#include <QRectF>
#include <QSizePolicy>

#include <algorithm>
#include <cmath>
#include <utility>

#include "ant_ui/view/camera.h"
#include "ant_ui/view/font_settings.h"
#include "ant_ui/view/ruler_ticks.h"

namespace ant_ui
{
namespace tool
{
namespace
{

constexpr int kMajorTickLength = 7;
constexpr int kMinorTickLength = 4;
constexpr int kTopRulerHeight = 26;
constexpr int kLeftRulerWidth = 32;

const QColor kBackground(0x26, 0x2a, 0x2d);
const QColor kBorder(0x4b, 0x50, 0x54);
const QColor kMinorTick(0x6f, 0x7b, 0x86);
const QColor kMajorTick(0xb6, 0xc0, 0xca);
const QColor kLabel(0xc9, 0xd2, 0xda);
const QColor kAxisX(0xd9, 0x53, 0x4f);
const QColor kAxisY(0x5c, 0xb8, 0x5c);
const QColor kCursor(0x4a, 0x90, 0xd9);

bool nearlyZero(double value)
{
  return std::abs(value) < 1e-9;
}

bool overlapsPlacedLabel(const QVector<QRect>& placed, const QRect& candidate)
{
  const QRect padded = candidate.adjusted(-2, -2, 2, 2);
  for (const QRect& rect : placed)
  {
    if (padded.intersects(rect))
    {
      return true;
    }
  }
  return false;
}

/** @brief 无法生成刻度时在标尺上画一行提示，避免留下空白底条。 */
void paintCenteredHint(QPainter* painter, const QSize& size, Qt::Orientation orientation,
                       const QString& text)
{
  if (painter == nullptr || text.isEmpty())
  {
    return;
  }
  painter->save();
  painter->setPen(kLabel);
  if (orientation == Qt::Horizontal)
  {
    painter->drawText(QRect(QPoint(0, 0), size), Qt::AlignCenter, text);
  }
  else
  {
    // 竖标尺较窄：文字旋转 -90° 后沿高度方向排布。
    painter->translate(size.width() / 2.0, size.height() / 2.0);
    painter->rotate(-90.0);
    painter->drawText(QRectF(-size.height() / 2.0, -size.width() / 2.0, size.height(),
                             size.width()),
                      Qt::AlignCenter, text);
  }
  painter->restore();
}

}  // namespace

MapRulerWidget::MapRulerWidget(Qt::Orientation orientation, QWidget* parent)
  : QWidget(parent), orientation_(orientation)
{
  // 标尺刻度属于地图文字，不是界面字体：不跟随 ant_ui.json 的 display.font_*。
  setProperty("antUiMapSurface", true);
  if (!view::FontSettings::baseFont().family().isEmpty())
  {
    setFont(view::FontSettings::baseFont());
  }
  setObjectName(orientation == Qt::Horizontal ? QStringLiteral("mapTopRuler")
                                              : QStringLiteral("mapLeftRuler"));
  setFocusPolicy(Qt::NoFocus);
  setToolTip(tr("标尺单位：米。刻度随缩放自动调整；画布旋转/透视时按标尺所在画布边缘取值。"
                "双击或右键可复位画布旋转。"));

  if (orientation == Qt::Horizontal)
  {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(kTopRulerHeight);
  }
  else
  {
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    setFixedWidth(kLeftRulerWidth);
  }
}

void MapRulerWidget::setView(ant_ui::view::IMapView* view)
{
  if (view_.data() == view)
  {
    return;
  }

  if (view_ != nullptr)
  {
    disconnect(view_, nullptr, this, nullptr);
    view_->removeEventFilter(this);
  }

  view_ = view;
  if (view_ != nullptr)
  {
    connect(view_, &ant_ui::view::IMapView::cameraChanged, this, [this]() { update(); });
    view_->installEventFilter(this);
  }
  update();
}

void MapRulerWidget::setViewResolver(std::function<ant_ui::view::IMapView*()> resolver)
{
  resolver_ = std::move(resolver);
  if (view_ == nullptr && resolver_)
  {
    setView(resolver_());
  }
  update();
}

void MapRulerWidget::setCursorPosition(const QPointF& world, bool valid)
{
  if (cursorValid_ == valid && (!valid || cursorWorld_ == world))
  {
    return;
  }
  cursorWorld_ = world;
  cursorValid_ = valid;
  update();
}

void MapRulerWidget::paintEvent(QPaintEvent* event)
{
  Q_UNUSED(event);

  const int widgetWidth = width();
  const int widgetHeight = height();
  if (widgetWidth <= 0 || widgetHeight <= 0)
  {
    return;
  }

  // 首帧视图可能还没建好：用解析器再试一次，避免标尺永久空白。
  if (view_ == nullptr && resolver_)
  {
    setView(resolver_());
  }

  QPainter painter(this);
  painter.fillRect(rect(), kBackground);
  painter.setRenderHint(QPainter::Antialiasing, false);

  painter.setPen(kBorder);
  if (orientation_ == Qt::Horizontal)
  {
    painter.drawLine(0, widgetHeight - 1, widgetWidth, widgetHeight - 1);
  }
  else
  {
    painter.drawLine(widgetWidth - 1, 0, widgetWidth - 1, widgetHeight);
  }

  QFont font = painter.font();
  font.setPixelSize(10);
  painter.setFont(font);

  if (view_ == nullptr)
  {
    paintCenteredHint(&painter, size(), orientation_, tr("画布未就绪"));
    return;
  }

  const int length = orientation_ == Qt::Horizontal ? widgetWidth : widgetHeight;
  const ant_ui::view::RulerTicks ruler =
      ant_ui::view::buildRulerTicks(view_->camera(), orientation_, length);
  if (!ruler.hint.isEmpty())
  {
    paintCenteredHint(&painter, size(), orientation_, ruler.hint);
    return;
  }

  const QFontMetrics metrics(font);
  QVector<QRect> placedLabels;

  for (const ant_ui::view::RulerTick& tick : ruler.ticks)
  {
    QColor tickColor = tick.major ? kMajorTick : kMinorTick;
    if (!ruler.scaleBar && tick.major && nearlyZero(tick.world))
    {
      tickColor = orientation_ == Qt::Horizontal ? kAxisY : kAxisX;
    }
    painter.setPen(tickColor);

    const int tickLength = tick.major ? kMajorTickLength : kMinorTickLength;
    if (orientation_ == Qt::Horizontal)
    {
      painter.drawLine(tick.pixel, widgetHeight - 1, tick.pixel,
                       widgetHeight - 1 - tickLength);
    }
    else
    {
      painter.drawLine(widgetWidth - 1, tick.pixel, widgetWidth - 1 - tickLength,
                       tick.pixel);
    }

    if (!tick.major || tick.label.isEmpty())
    {
      continue;
    }

    painter.setPen(kLabel);
    if (orientation_ == Qt::Horizontal)
    {
      const int textWidth = metrics.horizontalAdvance(tick.label);
      const int labelHeight = std::max(10, widgetHeight - kMajorTickLength - 3);
      const QRect labelRect(tick.pixel - textWidth / 2 - 2, 1, textWidth + 4, labelHeight);
      if (overlapsPlacedLabel(placedLabels, labelRect))
      {
        continue;
      }
      painter.drawText(labelRect, Qt::AlignHCenter | Qt::AlignVCenter, tick.label);
      placedLabels.append(labelRect);
    }
    else
    {
      // 垂直刻度按像素升序返回（上→下）；用矩形相交判重叠，不再依赖刻度方向。
      const int labelWidth = std::max(10, widgetWidth - kMajorTickLength - 5);
      const QRect labelRect(2, tick.pixel - 8, labelWidth, 16);
      if (overlapsPlacedLabel(placedLabels, labelRect))
      {
        continue;
      }
      painter.drawText(labelRect, Qt::AlignRight | Qt::AlignVCenter, tick.label);
      placedLabels.append(labelRect);
    }
  }

  // 光标蓝线只在"俯视正交且未旋转"时显示：其余状态下边缘坐标与指针屏幕位置
  // 不重合，画出来反而误导（属性栏仍有精确的 X/Y）。
  if (!cursorValid_ || ruler.scaleBar)
  {
    return;
  }
  const ant_ui::view::Camera& camera = view_->camera();
  if (camera.mode() != ant_ui::view::ViewMode::TopDownOrtho ||
      camera.hasPlaneRotation())
  {
    return;
  }
  int pixel = 0;
  const double world =
      orientation_ == Qt::Horizontal ? cursorWorld_.x() : cursorWorld_.y();
  if (!ant_ui::view::rulerPixelForWorld(camera, orientation_, length, world, &pixel))
  {
    return;
  }

  painter.setPen(QPen(kCursor, 1.0));
  if (orientation_ == Qt::Horizontal)
  {
    painter.drawLine(pixel, 0, pixel, widgetHeight - 1);
  }
  else
  {
    painter.drawLine(0, pixel, widgetWidth - 1, pixel);
  }
}

bool MapRulerWidget::eventFilter(QObject* watched, QEvent* event)
{
  if (watched == view_.data() && event != nullptr)
  {
    if (event->type() == QEvent::Resize || event->type() == QEvent::Show)
    {
      update();
    }
    else if (event->type() == QEvent::Leave)
    {
      cursorValid_ = false;
      update();
    }
  }
  return QWidget::eventFilter(watched, event);
}

void MapRulerWidget::contextMenuEvent(QContextMenuEvent* event)
{
  if (event == nullptr || view_ == nullptr)
  {
    QWidget::contextMenuEvent(event);
    return;
  }

  QMenu menu(this);
  menu.setToolTipsVisible(true);
  QAction* reset = menu.addAction(tr("复位画布旋转"));
  reset->setToolTip(tr("把画布平面旋转角归零，恢复轴对齐的坐标刻度"));
  reset->setEnabled(view_->camera().hasPlaneRotation());
  if (menu.exec(event->globalPos()) == reset)
  {
    view_->resetViewOrientation();
  }
  event->accept();
}

void MapRulerWidget::mouseDoubleClickEvent(QMouseEvent* event)
{
  if (event != nullptr && view_ != nullptr)
  {
    view_->resetViewOrientation();
    event->accept();
    return;
  }
  QWidget::mouseDoubleClickEvent(event);
}

}  // namespace tool
}  // namespace ant_ui
