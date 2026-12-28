/**
 * @file ant_input.h
 * @brief 带搜索按钮的 Ant 风格输入框（参考 QtAntWidgets 的 AntInput）。
 *
 * 与参考实现的差异（本地化，遵守 docs/目录规范.md §5.2）：
 *   - 去掉 DesignSystem / PopupViewController / TransparentMask 依赖：本仓没有
 *     全局遮罩与动画弹层，候选列表由调用方按需实现；
 *   - 放大镜图标改为运行时 QPainter 生成（参考实现用 `:/Imgs/search.svg` + QtSvg），
 *     不新增图片资源、不引入 QtSvg；
 *   - 保留原组件的核心交互：按钮固定在输入框左侧、文本左边距避让按钮、点击放大镜
 *     （或按回车）发出 searchTriggered()，鼠标点击输入框即可直接输入。
 *
 * 典型用法：
 *   auto* search = new AntInput(parent);
 *   connect(search, &QLineEdit::textChanged, this, &X::applyFilter);
 *   connect(search, &AntInput::searchTriggered, this, &X::applyFilterNow);
 */
#ifndef ANT_UI_UI_ANT_INPUT_H
#define ANT_UI_UI_ANT_INPUT_H

#include <QString>

#include "ant_ui/ui/ant_base_input.h"

class QKeyEvent;
class QResizeEvent;
class QToolButton;

namespace ant_ui
{
namespace ui
{

class AntInput : public AntBaseInput
{
  Q_OBJECT

public:
  explicit AntInput(QWidget* parent = nullptr);
  ~AntInput() override;

  /** @brief 左侧放大镜按钮（测试按 objectName `antInputSearchButton` 查找）。 */
  QToolButton* searchButton() const { return searchButton_; }

  void setSearchButtonToolTip(const QString& text);

signals:
  /** @brief 点击放大镜或按回车：调用方执行一次“立即搜索”。 */
  void searchTriggered();

protected:
  void resizeEvent(QResizeEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;

private:
  void updateSearchButtonPosition();
  void emitSearch();

  QToolButton* searchButton_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_ANT_INPUT_H
