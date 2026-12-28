/**
 * @file window_title_bar.h
 * @brief 主窗口自绘标题栏（系统无边框窗口）。
 *
 * 只负责标题栏本身：应用图标、窗口标题、最小化 / 最大 / 还原 / 关闭按钮、
 * 拖动移动和双击最大化/还原。标题栏底色、文字与按钮着色来自注入的顶部系统栏
 * RegionPalette，窗口状态通过信号交给宿主处理。
 */
#ifndef ANT_UI_UI_WINDOW_TITLE_BAR_H
#define ANT_UI_UI_WINDOW_TITLE_BAR_H

#include <QColor>
#include <QPoint>
#include <QWidget>

class QAbstractButton;
class QEvent;
class QLabel;
class QMouseEvent;
class QPaintEvent;

namespace ant_ui
{
namespace ui
{

struct RegionPalette;

class WindowTitleBar final : public QWidget
{
  Q_OBJECT

public:
  explicit WindowTitleBar(QWidget* parent = nullptr);

  QSize sizeHint() const override;
  /** @brief 按顶部系统栏配色刷新标题栏背景、文字、边框与按钮着色。 */
  void applyTheme(const RegionPalette& palette);
  /** @brief 按宿主窗口当前最大化/全屏状态切换「最大化 / 还原」按钮。 */
  void refreshWindowState();

signals:
  void minimizeRequested();
  void maximizeRequested();
  void restoreRequested();
  void closeRequested();

protected:
  void paintEvent(QPaintEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  void updateWindowPresentation();
  void updateButtonColors();
  bool windowIsZoomed() const;

  QLabel* iconLabel_{nullptr};
  QLabel* titleLabel_{nullptr};
  QAbstractButton* minimizeButton_{nullptr};
  QAbstractButton* maximizeButton_{nullptr};
  QAbstractButton* restoreButton_{nullptr};
  QAbstractButton* closeButton_{nullptr};

  QColor background_;
  QColor foreground_;
  QColor border_;
  QColor hover_;
  QColor pressed_;
  bool dragging_{false};
  QPoint dragOffset_;
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_WINDOW_TITLE_BAR_H
