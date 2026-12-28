/**
 * @file operation_log_dialog.h
 * @brief 操作日志窗口（Ant 风格浅色弹窗）。
 *
 * 复用工具侧的 EditorLogWidget 作为日志数据与渲染控件，外层改用 QtAntWidgets
 * 风格的 AntDialog：圆角白卡、标题/副标题、可搜索过滤、类型筛选、自动滚动、
 * 复制/清空/关闭入口。窗口非模态、可反复开关；关闭只隐藏，日志历史保留。
 */
#ifndef ANT_UI_UI_OPERATION_LOG_DIALOG_H
#define ANT_UI_UI_OPERATION_LOG_DIALOG_H

#include "ant_ui/ui/ant_dialog.h"

class QCheckBox;
class QLabel;
class QShowEvent;
class QTimer;

namespace forklift_nav
{
class EditorLogWidget;
}

namespace ant_ui
{
namespace ui
{

class AntButton;
class AntComboBox;
class AntInput;

class OperationLogDialog final : public AntDialog
{
  Q_OBJECT

public:
  /**
   * @param logWidget 工具侧日志控件；本窗口接管其父对象，调用方仍可通过
   *                  logWidget()/layoutManager->logWidget() 继续写日志。
   */
  explicit OperationLogDialog(forklift_nav::EditorLogWidget* logWidget,
                              QWidget* parent = nullptr);
  ~OperationLogDialog() override;

  forklift_nav::EditorLogWidget* logWidget() const { return logWidget_; }

protected:
  void showEvent(QShowEvent* event) override;

private:
  void buildUi();
  void updateSummary();
  void copyVisibleText();
  void showTemporaryHint(const QString& text);

  forklift_nav::EditorLogWidget* logWidget_{nullptr};
  AntInput* searchInput_{nullptr};
  AntComboBox* typeFilter_{nullptr};
  QCheckBox* autoScrollCheck_{nullptr};
  QLabel* countLabel_{nullptr};
  QLabel* hintLabel_{nullptr};
  AntButton* clearButton_{nullptr};
  AntButton* copyButton_{nullptr};
  AntButton* closeButton_{nullptr};
  QTimer* hintTimer_{nullptr};
  QString defaultHint_;
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_OPERATION_LOG_DIALOG_H
