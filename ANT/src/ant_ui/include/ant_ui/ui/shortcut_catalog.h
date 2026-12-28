/**
 * @file shortcut_catalog.h
 * @brief 项目快捷键清单（唯一数据源）：菜单栏「快捷键一览」窗口与菜单键位列都读这一张表。
 *
 * 为什么需要它：快捷键散落在三处注册（工具 `EditorActionSet` 的 QShortcut、页面级
 * QShortcut、点动事件过滤器），任何一处改了而窗口/文档没跟上都会出现“窗口写着
 * Ctrl+Q、实际按了没反应”。这里把“展示口径”收成一张静态表，并用测试
 * `ShortcutCatalog.CoversEditorActionSet` 保证工具侧新增键位不会漏登记。
 *
 * 维护约定（见 docs/shortcuts.md §7.8）：
 *   - 键位文本用 QString 展示口径（`↑` `Ctrl+Y / Ctrl+Shift+Z`），`sequences` 放机器
 *     可比对的 QKeySequence，两者同时维护；
 *   - `condition` 里必须写明让位/互斥关系（测试会检查重复键位是否标注）；
 *   - 新增键位要同时改三处：注册处、本表、docs/shortcuts.md §0。
 */
#ifndef ANT_UI_UI_SHORTCUT_CATALOG_H
#define ANT_UI_UI_SHORTCUT_CATALOG_H

#include <QKeySequence>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVector>

namespace ant_ui
{
namespace ui
{

/** @brief 清单中的一行（一个动作，可能对应多个键位）。 */
struct ShortcutCatalogEntry
{
  /** @brief 分组：文件 / 编辑 / 工具 / 视图 / 控制。 */
  QString group;
  /** @brief 动作名，与菜单项、docs/shortcuts.md §0 同名。 */
  QString action;
  /** @brief 展示用键位；空 = 该动作没有快捷键（鼠标手势/按钮入口）。 */
  QStringList keys;
  /** @brief 机器比对用键序列（与 keys 一一对应；鼠标手势为空）。 */
  QList<QKeySequence> sequences;
  /** @brief 生效位置：部署工具页 / 画布焦点 / 站点属性页 / 控制车辆激活 / 主窗口。 */
  QString context;
  /** @brief 生效条件与让位说明。 */
  QString condition;
};

/**
 * @brief 全部项目快捷键（静态表，进程内只构建一次）。
 *
 * 行数与 docs/shortcuts.md §7.7.4 一致（30 行）；顺序即窗口默认显示顺序。
 */
const QVector<ShortcutCatalogEntry>& shortcutCatalog();

/** @brief 分组顺序（下拉框与表格共用，不依赖条目顺序）。 */
QStringList shortcutCatalogGroups();

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_SHORTCUT_CATALOG_H
