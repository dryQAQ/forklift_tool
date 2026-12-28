/**
 * @file ant_button.h
 * @brief Ant 风格按钮：Primary（蓝底白字）/ Secondary（白底描边）+ 点击波纹。
 *
 * 参考工程 QtAntWidgets 的 AntButton（蓝色圆角主按钮 + 点击扩散波纹），按本仓
 * 技术栈本地化：
 *   - 去掉 DesignSystem / QSvgRenderer / MaskWidget 依赖，颜色取自 ant_style.h；
 *   - 增加 Secondary 态，供设置页的取消/刷新/断开/颜色选择按钮使用；
 *   - 波纹在按钮圆角矩形内按按下点扩散，不依赖独立 Ripple 类；
 *   - 字号不写死，跟随应用字体（设置 → 主题 → 界面字体仍生效）。
 */
#ifndef ANT_UI_UI_ANT_BUTTON_H
#define ANT_UI_UI_ANT_BUTTON_H

#include <QColor>
#include <QPointF>
#include <QPushButton>
#include <QString>

class QPropertyAnimation;

namespace ant_ui
{
namespace ui
{

class AntButton : public QPushButton
{
  Q_OBJECT
  Q_PROPERTY(qreal rippleProgress READ rippleProgress WRITE setRippleProgress)

public:
  /** @brief 按钮语义：主操作（蓝底白字）或次操作（白底描边）。 */
  enum class Variant
  {
    Primary,
    Secondary,
  };

  explicit AntButton(const QString& text = QString(), QWidget* parent = nullptr);
  ~AntButton() override;

  void setVariant(Variant variant);
  Variant variant() const { return variant_; }

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

protected:
  void paintEvent(QPaintEvent* event) override;
  void enterEvent(QEvent* event) override;
  void leaveEvent(QEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void focusInEvent(QFocusEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;

private:
  qreal rippleProgress() const { return rippleProgress_; }
  void setRippleProgress(qreal progress);
  void startRipple(const QPointF& origin);
  void applyVariantFont();
  QColor contentColor() const;

  Variant variant_{Variant::Secondary};
  bool hovered_{false};
  bool pressed_{false};
  qreal rippleProgress_{0.0};
  QPointF rippleOrigin_;
  QPropertyAnimation* rippleAnimation_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_ANT_BUTTON_H
