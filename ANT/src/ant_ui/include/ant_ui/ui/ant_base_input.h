/**
 * @file ant_base_input.h
 * @brief Ant 风格单行输入框：圆角描边、悬停/聚焦主色、聚焦内发光。
 *
 * 参考工程 QtAntWidgets 的 AntBaseInput（QLineEdit + 自绘 QProxyStyle 面板），
 * 本地化时去掉 DesignSystem 依赖，颜色取自 ant_style.h；不依赖 objectName 识别
 * 控件（设置页仍可用自己的 objectName 供测试 findChild），保留 QLineEdit 默认
 * 右键菜单（复制/粘贴可用）。
 */
#ifndef ANT_UI_UI_ANT_BASE_INPUT_H
#define ANT_UI_UI_ANT_BASE_INPUT_H

#include <QLineEdit>

namespace ant_ui
{
namespace ui
{

class AntBaseInputStyle;

class AntBaseInput : public QLineEdit
{
  Q_OBJECT

public:
  explicit AntBaseInput(QWidget* parent = nullptr);
  ~AntBaseInput() override;

protected:
  void enterEvent(QEvent* event) override;
  void leaveEvent(QEvent* event) override;
  void focusInEvent(QFocusEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;

private:
  AntBaseInputStyle* style_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_ANT_BASE_INPUT_H
