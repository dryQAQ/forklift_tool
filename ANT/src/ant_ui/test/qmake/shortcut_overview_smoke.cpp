// ============================================================================
// 快捷键一览窗口独立冒烟：不依赖 GTest / CMake，只编译 catalog + 窗口本身。
//
// 用法：
//   qmake shortcut_overview_smoke.pro && mingw32-make
//   set QT_QPA_PLATFORM=offscreen && release\shortcut_overview_smoke.exe
//   （可选：shortcut_overview_smoke.exe 一览窗口.png）
//
// 覆盖：目录表完整性（31 行 / 27 条有键位 / 分组顺序 / 键位查表）、
// 窗口对象名与五列表头、搜索（键位/语义）、分组过滤、空态、复位、
// 不注册任何 QShortcut、非模态 + 无遮罩、Esc 关闭。
// 退出码 0 = 通过。
// ============================================================================
#include "ant_ui/ui/ant_button.h"
#include "ant_ui/ui/ant_combo_box.h"
#include "ant_ui/ui/ant_input.h"
#include "ant_ui/ui/shortcut_catalog.h"
#include "ant_ui/ui/shortcut_overview_dialog.h"

#include <QApplication>
#include <QComboBox>
#include <QHeaderView>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QShortcut>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>

#include <cstdio>

namespace
{

int g_failures = 0;

void expect(bool ok, const QString& what)
{
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL %s\n", what.toUtf8().constData());
  }
}

void expectEq(const QString& actual, const QString& expected, const QString& what)
{
  expect(actual == expected, QStringLiteral("%1（实际：%2，期望：%3）").arg(what, actual, expected));
}

void expectCount(int actual, int expected, const QString& what)
{
  expect(actual == expected,
         QStringLiteral("%1（实际：%2，期望：%3）")
             .arg(what, QString::number(actual), QString::number(expected)));
}

/** @brief 取某行“分组”单元格右侧留白处在整窗截图中的实际底色。 */
QString rowFillColor(QWidget* view, QTableWidget* table, int row)
{
  if (view == nullptr || table == nullptr || row < 0 || row >= table->rowCount())
  {
    return QString();
  }
  const QRect cell = table->visualRect(table->model()->index(row, 0));
  if (!cell.isValid() || cell.width() < 12)
  {
    return QString();
  }
  // 普通白行由弹窗的白色卡片透出，单独抓表格会得到透明像素；抓整窗并映射坐标，
  // 才能检查到用户实际看到的合成底色。
  const QPoint point =
      table->viewport()->mapTo(view, QPoint(cell.right() - 4, cell.center().y()));
  const QImage image = view->grab().toImage();
  const qreal ratio = image.devicePixelRatio();
  return image.pixelColor(qRound(point.x() * ratio), qRound(point.y() * ratio)).name();
}

}  // namespace

int main(int argc, char** argv)
{
  QApplication app(argc, argv);

  using ant_ui::ui::AntInput;
  using ant_ui::ui::AntButton;
  using ant_ui::ui::AntComboBox;
  using ant_ui::ui::ShortcutCatalogEntry;
  using ant_ui::ui::ShortcutOverviewDialog;

  // ---- 1. 目录表 ----
  const QVector<ShortcutCatalogEntry>& catalog = ant_ui::ui::shortcutCatalog();
  expectCount(catalog.size(), 31, QStringLiteral("目录表应有 31 行"));
  int withKeys = 0;
  for (const ShortcutCatalogEntry& entry : catalog)
  {
    if (!entry.keys.join(QStringLiteral(" / ")).trimmed().isEmpty())
    {
      ++withKeys;
    }
    expect(!entry.group.isEmpty() && !entry.action.isEmpty() && !entry.context.isEmpty() &&
               !entry.condition.isEmpty(),
           QStringLiteral("目录行字段不能为空：%1").arg(entry.action));
    if (!entry.sequences.isEmpty())
    {
      expectCount(entry.keys.size(), entry.sequences.size(),
                  QStringLiteral("%1 的展示键位与机器序列数量").arg(entry.action));
    }
  }
  expectCount(withKeys, 27, QStringLiteral("有键位的目录行数"));
  expectEq(ant_ui::ui::shortcutCatalogGroups().join(QLatin1Char('/')),
           QStringLiteral("文件/编辑/工具/视图/控制"), QStringLiteral("分组顺序"));
  // 键位文本按平台 NativeText 生成；另存为在没有主题绑定的平台要回退到项目组合。
  const auto findEntry = [&catalog](const QString& action) -> const ShortcutCatalogEntry* {
    for (const ShortcutCatalogEntry& entry : catalog)
    {
      if (entry.action == action)
      {
        return &entry;
      }
    }
    return nullptr;
  };
  const ShortcutCatalogEntry* saveEntry = findEntry(QStringLiteral("保存"));
  expect(saveEntry != nullptr, QStringLiteral("目录里应有保存"));
  expect(saveEntry != nullptr && !saveEntry->keys.isEmpty() &&
             saveEntry->keys.first() ==
                 QKeySequence(QKeySequence::Save).toString(QKeySequence::NativeText),
         QStringLiteral("保存键位按 NativeText 生成"));
  const ShortcutCatalogEntry* saveAsEntry = findEntry(QStringLiteral("另存为…"));
  expect(saveAsEntry != nullptr && !saveAsEntry->keys.join(QString()).trimmed().isEmpty(),
         QStringLiteral("另存为键位不能为空（无主题绑定时要回退）"));
  const ShortcutCatalogEntry* eraserEntry = findEntry(QStringLiteral("橡皮擦"));
  expect(eraserEntry != nullptr &&
             eraserEntry->keys.join(QString()).trimmed().isEmpty(),
         QStringLiteral("无键位动作的 keys 应为空"));

  // ---- 2. 窗口骨架 ----
  ShortcutOverviewDialog dialog;
  dialog.show();
  QApplication::processEvents();

  expectEq(dialog.objectName(), QStringLiteral("shortcutOverviewDialog"),
           QStringLiteral("窗口 objectName"));
  expect(!dialog.isModal(), QStringLiteral("一览窗口应为非模态"));
  expect(!dialog.isOverlayMode(), QStringLiteral("一览窗口不应启用遮罩"));
  expect(dialog.findChild<QWidget*>(QStringLiteral("antDialogCard")) != nullptr,
         QStringLiteral("缺少通用弹窗卡片"));
  auto* title = dialog.findChild<QLabel*>(QStringLiteral("antDialogTitle"));
  expect(title != nullptr && title->text() == QStringLiteral("快捷键一览"),
         QStringLiteral("窗口标题应为快捷键一览"));
  auto* search = dialog.findChild<AntInput*>(QStringLiteral("shortcutSearchInput"));
  auto* groupCombo = dialog.findChild<AntComboBox*>(QStringLiteral("shortcutGroupCombo"));
  auto* table = dialog.findChild<QTableWidget*>(QStringLiteral("shortcutTable"));
  auto* emptyLabel = dialog.findChild<QLabel*>(QStringLiteral("shortcutEmptyLabel"));
  auto* closeButton = dialog.findChild<AntButton*>(QStringLiteral("shortcutCloseButton"));
  expect(search != nullptr && groupCombo != nullptr && table != nullptr &&
             emptyLabel != nullptr && closeButton != nullptr,
         QStringLiteral("缺少搜索框/分组框/表格/空态/关闭按钮"));
  if (table == nullptr || groupCombo == nullptr || emptyLabel == nullptr ||
      search == nullptr || closeButton == nullptr)
  {
    std::printf("shortcut_overview_smoke: %d 项失败（控件缺失，后续检查跳过）\n", g_failures);
    return 1;
  }

  expectCount(groupCombo->count(), ant_ui::ui::shortcutCatalogGroups().size() + 1,
              QStringLiteral("分组下拉应有「全部」+ 5 组"));

  // 搜索框必须是 AntInput（开源组件本地化）：左侧有放大镜按钮，点击发 searchTriggered。
  auto* searchButton = search->searchButton();
  expect(searchButton != nullptr, QStringLiteral("AntInput 缺少放大镜按钮"));
  expect(searchButton != nullptr &&
             searchButton->objectName() == QStringLiteral("antInputSearchButton"),
         QStringLiteral("放大镜按钮 objectName"));
  expect(searchButton != nullptr && !searchButton->icon().isNull(),
         QStringLiteral("放大镜按钮应有图标"));
  expect(search->textMargins().left() > 0,
         QStringLiteral("文本左边距应避让放大镜按钮"));
  int searchSignals = 0;
  QObject::connect(search, &AntInput::searchTriggered, [&searchSignals]() { ++searchSignals; });
  if (searchButton != nullptr)
  {
    searchButton->click();
    QApplication::processEvents();
  }
  expectCount(searchSignals, 1, QStringLiteral("点击放大镜应发一次 searchTriggered"));

  // Esc 清空输入（AntInput 的本地化行为）。
  search->setText(QStringLiteral("abc"));
  QKeyEvent clearEscape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(search, &clearEscape);
  expect(search->text().isEmpty(), QStringLiteral("Esc 应清空搜索框"));
  dialog.applyFilter(QString());
  expectCount(table->columnCount(), 5, QStringLiteral("表格应为 5 列"));
  expectCount(table->rowCount(), 31, QStringLiteral("表格应有 31 行"));
  expect(table->editTriggers() == QAbstractItemView::NoEditTriggers,
         QStringLiteral("表格必须只读"));
  expect(table->selectionBehavior() == QAbstractItemView::SelectRows,
         QStringLiteral("表格应按行选择"));
  expect(!table->verticalHeader()->isVisible(), QStringLiteral("不应显示行号表头"));
  expect(table->horizontalHeader()->stretchLastSection(),
         QStringLiteral("条件列应自适应剩余宽度"));
  expect(closeButton->variant() == AntButton::Variant::Secondary,
         QStringLiteral("关闭按钮应为次按钮"));

  const QStringList headers = [table]() {
    QStringList labels;
    for (int column = 0; column < table->columnCount(); ++column)
    {
      labels << table->horizontalHeaderItem(column)->text();
    }
    return labels;
  }();
  expectEq(headers.join(QLatin1Char('|')),
           QStringLiteral("分组|动作|快捷键|生效位置|条件与让位"), QStringLiteral("表头"));

  // 首行内容：文件 / 新建地图 / Ctrl+N。
  expectEq(dialog.rowValues(0).at(0), QStringLiteral("文件"), QStringLiteral("首行分组"));
  expectEq(dialog.rowValues(0).at(1), QStringLiteral("新建地图"), QStringLiteral("首行动作"));
  expectEq(dialog.rowValues(0).at(2),
           QKeySequence(QKeySequence::New).toString(QKeySequence::NativeText),
           QStringLiteral("首行键位"));
  expect(dialog.rowValues(-1).isEmpty() && dialog.rowValues(9999).isEmpty(),
         QStringLiteral("越界行应返回空"));
  // 白/浅黄隔行交替，不再按条件文案选择性标黄。
  expect(table->alternatingRowColors(), QStringLiteral("表格应启用隔行交替底色"));
  expectEq(rowFillColor(&dialog, table, 0), QStringLiteral("#ffffff"),
           QStringLiteral("首行应为白色底"));
  expectEq(rowFillColor(&dialog, table, 1), QStringLiteral("#fff8e1"),
           QStringLiteral("次行应为浅黄色底"));
  expectEq(rowFillColor(&dialog, table, 6), QStringLiteral("#ffffff"),
           QStringLiteral("让位/互斥行也应遵循白/黄交替（第 7 行白）"));
  expectEq(rowFillColor(&dialog, table, 7), QStringLiteral("#fff8e1"),
           QStringLiteral("让位/互斥行也应遵循白/黄交替（第 8 行黄）"));
  // 交替底色不能盖掉整行选中态。
  table->selectRow(1);
  QApplication::processEvents();
  expectEq(rowFillColor(&dialog, table, 1), QStringLiteral("#e6f4ff"),
           QStringLiteral("选中行仍应显示选中底色"));
  table->clearSelection();
  QApplication::processEvents();

  // ---- 3. 不注册任何快捷键 ----
  const QList<QShortcut*> dialogShortcuts = dialog.findChildren<QShortcut*>();
  expect(dialogShortcuts.isEmpty(),
         QStringLiteral("一览窗口不应注册 QShortcut（实际 %1 条）")
             .arg(dialogShortcuts.size()));

  // ---- 4. 搜索 / 分组 / 空态 / 复位 ----
  dialog.applyFilter(QStringLiteral("ctrl"));
  expect(dialog.visibleRowCount() > 0 && dialog.visibleRowCount() < 31,
         QStringLiteral("搜索 ctrl 应有命中且不是全量"));
  for (int row = 0; row < dialog.visibleRowCount(); ++row)
  {
    const QString joined = dialog.rowValues(row).join(QStringLiteral(" "));
    expect(joined.contains(QStringLiteral("Ctrl"), Qt::CaseInsensitive),
           QStringLiteral("搜索 ctrl 命中行必须含 Ctrl：%1").arg(dialog.rowValues(row).at(1)));
  }

  dialog.applyFilter(QStringLiteral("撤销"));
  expectCount(dialog.visibleRowCount(), 3, QStringLiteral("搜索「撤销」命中数"));
  expectEq(dialog.rowValues(0).at(1), QStringLiteral("撤销"), QStringLiteral("撤销首行"));
  expectEq(dialog.rowValues(1).at(1), QStringLiteral("撤销擦除"), QStringLiteral("撤销次行"));
  expectEq(dialog.rowValues(2).at(1), QStringLiteral("平面旋转画布"),
           QStringLiteral("撤销第三行（条件里提到撤销栈）"));
  expectEq(rowFillColor(&dialog, table, 0), QStringLiteral("#ffffff"),
           QStringLiteral("筛选后首行应重新从白色起算"));
  expectEq(rowFillColor(&dialog, table, 1), QStringLiteral("#fff8e1"),
           QStringLiteral("筛选后次行应为浅黄色"));
  expectEq(rowFillColor(&dialog, table, 2), QStringLiteral("#ffffff"),
           QStringLiteral("筛选后第三行应为白色"));

  dialog.applyFilter(QString(), QStringLiteral("工具"));
  expect(dialog.visibleRowCount() > 0, QStringLiteral("按工具分组过滤应有结果"));
  for (int row = 0; row < dialog.visibleRowCount(); ++row)
  {
    expectEq(dialog.rowValues(row).at(0), QStringLiteral("工具"),
             QStringLiteral("分组过滤后每行都应是工具"));
  }

  dialog.applyFilter(QStringLiteral("zzz"));
  expectCount(dialog.visibleRowCount(), 0, QStringLiteral("无匹配时应为 0 行"));
  expect(emptyLabel->isVisible(), QStringLiteral("无匹配时应显示空态文案"));
  expect(!table->isVisible(), QStringLiteral("无匹配时应隐藏表格"));
  expectEq(emptyLabel->text(), QStringLiteral("未找到匹配项"), QStringLiteral("空态文案"));

  dialog.applyFilter(QString());
  expectCount(dialog.visibleRowCount(), 31, QStringLiteral("清空过滤后应恢复 31 行"));
  expect(!emptyLabel->isVisible() && table->isVisible(),
         QStringLiteral("恢复后应隐藏空态、显示表格"));

  // 重新 show 复位过滤（窗口是参考卡，不该记住上次过滤）。
  dialog.applyFilter(QStringLiteral("zzz"));
  dialog.hide();
  dialog.show();
  QApplication::processEvents();
  expectCount(dialog.visibleRowCount(), 31, QStringLiteral("重新打开应复位过滤"));

  // ---- 5. Esc 关闭 ----
  QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(&dialog, &escape);
  QApplication::processEvents();
  expect(!dialog.isVisible(), QStringLiteral("Esc 应关闭一览窗口"));

  // ---- 6. 可选截图 ----
  if (argc > 1)
  {
    ShortcutOverviewDialog preview;
    preview.show();
    QApplication::processEvents();
    const QString path = QString::fromLocal8Bit(argv[1]);
    expect(preview.grab().save(path), QStringLiteral("截图保存失败：%1").arg(path));
  }

  if (g_failures > 0)
  {
    std::printf("shortcut_overview_smoke: %d 项失败\n", g_failures);
    return 1;
  }
  std::printf("shortcut_overview_smoke: OK\n");
  return 0;
}
