/**
 * @file shortcut_overview_dialog.h
 * @brief 菜单栏「快捷键 → 快捷键一览…」：只读的快捷键清单窗口。
 *
 * 设计约束（docs/shortcuts.md §7.7）：
 *   - **不注册任何快捷键**：它是参考窗口，Ctrl+F 等键位留给编辑器；
 *   - **非模态 + 无遮罩**：用户可以把它拖到一边照着按；
 *   - 数据只来自 `shortcut_catalog.h`，窗口里不写第二份清单；
 *   - 单实例由调用方（MainWindow）持有，连点菜单不会堆窗口。
 */
#ifndef ANT_UI_UI_SHORTCUT_OVERVIEW_DIALOG_H
#define ANT_UI_UI_SHORTCUT_OVERVIEW_DIALOG_H

#include <QString>
#include <QStringList>
#include <QVector>

#include "ant_ui/ui/ant_dialog.h"
#include "ant_ui/ui/shortcut_catalog.h"

class QLabel;
class QShowEvent;
class QTableWidget;

namespace ant_ui
{
namespace ui
{

class AntInput;
class AntComboBox;

class ShortcutOverviewDialog final : public AntDialog
{
  Q_OBJECT

public:
  explicit ShortcutOverviewDialog(QWidget* parent = nullptr);
  ~ShortcutOverviewDialog() override;

  /**
   * @brief 直接设置过滤条件（等价于在搜索框输入 + 选择分组）。
   *
   * 供宿主与测试使用；`group` 为空或「全部」表示不过滤分组。
   */
  void applyFilter(const QString& text, const QString& group = QString());
  /** @brief 当前过滤后仍显示的行数（= 表格行数）。 */
  int visibleRowCount() const;
  /**
   * @brief 第 row 行的五列文本：{分组, 动作, 快捷键, 生效位置, 条件与让位}。
   *
   * 越界返回空列表。
   */
  QStringList rowValues(int row) const;

protected:
  void showEvent(QShowEvent* event) override;

private:
  void buildUi();
  void rebuildRows();
  bool rowMatches(const ShortcutCatalogEntry& entry) const;

  AntInput* search_{nullptr};
  AntComboBox* groupCombo_{nullptr};
  QTableWidget* table_{nullptr};
  QLabel* emptyLabel_{nullptr};
  QLabel* countLabel_{nullptr};
  /** 过滤后仍显示的行（与表格行一一对应）。 */
  QVector<ShortcutCatalogEntry> rows_;
  QString filterText_;
  QString filterGroup_;
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_SHORTCUT_OVERVIEW_DIALOG_H
