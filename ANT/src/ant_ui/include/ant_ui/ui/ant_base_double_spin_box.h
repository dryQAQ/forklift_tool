/**
 * @file ant_base_double_spin_box.h
 * @brief Ant 风格双精度数字框：2px 圆角边框 + 悬停滑入的上下箭头。
 *
 * 参考工程 QtAntWidgets 的 AntBaseDoubleSpinBox（NoButtons + 两个自绘 QToolButton
 * + 位移动画），本地化时去掉 DesignSystem / StyleSheet / SVG 箭头资源：
 *   - 边框由控件自身 QSS（属性选择器）绘制，不受祖先 QSS 的 objectName 规则影响；
 *   - 上下箭头用 QPainter 矢量绘制，无 QtSvg 依赖；
 *   - 设置页的端口/字号是整数，调用方用 setDecimals(0) 即可复用本类。
 */
#ifndef ANT_UI_UI_ANT_BASE_DOUBLE_SPIN_BOX_H
#define ANT_UI_UI_ANT_BASE_DOUBLE_SPIN_BOX_H

#include <QDoubleSpinBox>
#include <QPropertyAnimation>
#include <QToolButton>

namespace ant_ui
{
namespace ui
{

class AntBaseDoubleSpinBox : public QDoubleSpinBox
{
  Q_OBJECT
  Q_PROPERTY(int buttonX READ buttonX WRITE setButtonX)

public:
  explicit AntBaseDoubleSpinBox(QWidget* parent = nullptr);
  ~AntBaseDoubleSpinBox() override;

  int buttonX() const { return buttonX_; }
  void setButtonX(int x);

protected:
  void enterEvent(QEvent* event) override;
  void leaveEvent(QEvent* event) override;
  void stepBy(int steps) override;
  void resizeEvent(QResizeEvent* event) override;
  void focusInEvent(QFocusEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;

private:
  void applyStyleSheet();
  void updateButtonsPosition();

  QToolButton* plusButton_{nullptr};
  QToolButton* minusButton_{nullptr};
  QPropertyAnimation* animation_{nullptr};
  int buttonX_{0};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_ANT_BASE_DOUBLE_SPIN_BOX_H
