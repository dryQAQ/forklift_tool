/**
 * @file material_progress_bar.h
 * @brief 自包含的 Material 风格圆角进度条（证明进度 + 不确定进度）。
 */
#ifndef ANT_UI_UI_MATERIAL_PROGRESS_BAR_H
#define ANT_UI_UI_MATERIAL_PROGRESS_BAR_H

#include <QColor>
#include <QProgressBar>

class QVariantAnimation;

namespace ant_ui
{
namespace ui
{

class MaterialProgressBar final : public QProgressBar
{
  Q_OBJECT

public:
  explicit MaterialProgressBar(QWidget* parent = nullptr);

  QSize sizeHint() const override;
  /** @brief 动画过渡到给定进度（范围 0–100）。 */
  void setRealProgress(int targetValue);
  void setIndeterminate(bool enabled);
  bool isIndeterminate() const { return indeterminate_; }
  void setGradientColors(const QColor& track, const QColor& start, const QColor& end);
  /** @brief 按当前界面主题重建底色、进度色和成功色。 */
  void reloadTheme();

protected:
  void paintEvent(QPaintEvent* event) override;

private:
  QColor background_;
  QColor chunk_;
  QColor success_;
  QColor gradientEnd_;
  QVariantAnimation* animation_{nullptr};
  QVariantAnimation* indeterminateAnimation_{nullptr};
  bool indeterminate_{false};
  qreal indeterminatePosition_{0.0};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_MATERIAL_PROGRESS_BAR_H
