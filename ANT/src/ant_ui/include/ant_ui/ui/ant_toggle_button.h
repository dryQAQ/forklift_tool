/**
 * @file ant_toggle_button.h
 * @brief Ant 风格开关（参考 QtAntWidgets 的 AntToggleButton）。
 *
 * 本地化实现（遵守 docs/ant-controls-component.md 的移植约定）：
 *   - 去掉 DesignSystem / QPropertyAnimation 对自定义成员的直接依赖，颜色取自
 *     ant_style.h 的浅色调色板；
 *   - 继承 QAbstractButton，自动获得鼠标/键盘切换、checked/toggled 语义与禁用态；
 *   - 滑块位置做 160 ms 缓动，尺寸跟随应用字体，不写死 11pt 或固定像素；
 *   - 只实现本仓用到的“纯开关”形态，不带参考组件的 ON/OFF 内嵌文字。
 */
#ifndef ANT_UI_UI_ANT_TOGGLE_BUTTON_H
#define ANT_UI_UI_ANT_TOGGLE_BUTTON_H

#include <QAbstractButton>

class QEvent;
class QPropertyAnimation;

namespace ant_ui
{
namespace ui
{

class AntToggleButton : public QAbstractButton
{
  Q_OBJECT
  Q_PROPERTY(qreal knobPosition READ knobPosition WRITE setKnobPosition)

public:
  explicit AntToggleButton(QWidget* parent = nullptr);
  ~AntToggleButton() override;

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

  /** @brief 是否启用滑块缓动；关闭后切换立即到位（无显示环境/截图测试用）。 */
  void setAnimationEnabled(bool enabled);
  bool isAnimationEnabled() const { return animationEnabled_; }

protected:
  void paintEvent(QPaintEvent* event) override;
  void checkStateSet() override;
  void enterEvent(QEvent* event) override;
  void leaveEvent(QEvent* event) override;

private:
  qreal knobPosition() const { return knobPosition_; }
  void setKnobPosition(qreal position);
  int trackHeight() const;
  int trackWidth() const;

  bool hovered_{false};
  bool animationEnabled_{true};
  /** 0 = 滑块在左（关闭），1 = 滑块在右（开启）。 */
  qreal knobPosition_{0.0};
  QPropertyAnimation* knobAnimation_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_ANT_TOGGLE_BUTTON_H
