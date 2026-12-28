/**
 * @file ant_combo_box.h
 * @brief Ant 风格下拉选择框：圆角描边字段 + 圆角阴影弹层。
 *
 * 参考工程 QtAntWidgets 的 AntComboBox（白底圆角字段、灰色下箭头、圆角弹层、
 * 36px 选项行），按本仓技术栈本地化：
 *   - 继承 QComboBox 而不是照搬参考的 QWidget 版本，保留 addItem/findData/
 *     currentData/currentIndexChanged 等既有 API，设置页业务代码无需改数据模型；
 *   - 去掉 DesignSystem / MaskWidget / TransparentMask / PopupViewController /
 *     QtSvg 依赖，颜色取 ant_style.h，箭头与弹层阴影全部 QPainter 绘制；
 *   - 只支持扁平单选列表（设置页 4 个下拉框均为扁平列表），不移植二级子项；
 *   - 弹层是 Qt::Popup 顶层窗口，外部点击关闭由 Qt 处理，不需要透明遮罩；
 *   - 弹层打开时淡入，关闭立即收起（不做参考组件的缩放动画）。
 *
 * 本控件只用于本仓 ui/ 层，不反向依赖 tool/ 或 view/。
 */
#ifndef ANT_UI_UI_ANT_COMBO_BOX_H
#define ANT_UI_UI_ANT_COMBO_BOX_H

#include <QComboBox>

namespace ant_ui
{
namespace ui
{

class AntComboBox : public QComboBox
{
  Q_OBJECT

public:
  explicit AntComboBox(QWidget* parent = nullptr);
  ~AntComboBox() override;

  void showPopup() override;
  void hidePopup() override;
  bool isPopupVisible() const;

protected:
  void paintEvent(QPaintEvent* event) override;
  void enterEvent(QEvent* event) override;
  void leaveEvent(QEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void focusInEvent(QFocusEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;

private:
  class Popup;

  void commitPopupRow(int row);
  void notifyPopupHidden();
  void moveFocusOutOfPopup(bool forward);

  Popup* popup_{nullptr};
  bool popupVisible_{false};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_ANT_COMBO_BOX_H
