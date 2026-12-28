#include "ant_ui/ui/shortcut_overview_dialog.h"

#include "ant_ui/ui/ant_button.h"
#include "ant_ui/ui/ant_combo_box.h"
#include "ant_ui/ui/ant_input.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSize>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace ant_ui
{
namespace ui
{
namespace
{

constexpr int kGroupColumn = 0;
constexpr int kActionColumn = 1;
constexpr int kKeysColumn = 2;
constexpr int kContextColumn = 3;
constexpr int kConditionColumn = 4;

/** @brief 与设置窗口同一套表格风格；正文颜色与白/浅黄隔行底色一并统一。 */
const char* const kDialogStyle =
    "QWidget#antDialogBody QLabel { color:#35475a; background:transparent; }"
    "QWidget#antDialogBody QTableWidget { background:#ffffff; alternate-background-color:#fff8e1;"
    " border:1px solid #e3e8ee; border-radius:8px; color:#35475a;"
    " gridline-color:#eef2f6; }"
    "QWidget#antDialogBody QTableWidget::item { padding:4px 6px; }"
    "QWidget#antDialogBody QTableWidget::item:selected { background:#e6f4ff;"
    " color:#27384a; }"
    "QWidget#antDialogBody QHeaderView::section { background:#f5f7f9; color:#657487;"
    " border:0; border-bottom:1px solid #e3e8ee; padding:6px; }";

QTableWidgetItem* makeItem(const QString& text)
{
  auto* item = new QTableWidgetItem(text);
  item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
  item->setToolTip(text);
  return item;
}

}  // namespace

ShortcutOverviewDialog::ShortcutOverviewDialog(QWidget* parent)
  : AntDialog(parent)
{
  setObjectName(QStringLiteral("shortcutOverviewDialog"));
  setDialogTitle(QStringLiteral("快捷键一览"));
  setDialogSubtitle(QStringLiteral(
      "只读参考 · 键位由页面与画布注册，本窗口不注册任何快捷键"));
  setCardSize(QSize(960, 580));
  setMinimumCardSize(QSize(620, 380));
  setResizable(true);
  // 非模态 + 无遮罩：用户可以把它拖到一边，照着窗口按快捷键。
  setOverlayEnabled(false);
  setModal(false);
  setStyleSheet(QString::fromUtf8(kDialogStyle));
  buildUi();
}

ShortcutOverviewDialog::~ShortcutOverviewDialog() = default;

void ShortcutOverviewDialog::buildUi()
{
  auto* bodyContainer = new QWidget(bodyWidget());
  auto* body = new QVBoxLayout(bodyContainer);
  body->setContentsMargins(0, 0, 0, 0);
  body->setSpacing(10);

  auto* filterRow = new QHBoxLayout();
  filterRow->setContentsMargins(0, 0, 0, 0);
  filterRow->setSpacing(8);

  // 搜索框用 AntInput（带放大镜按钮的开源组件，见 ant_input.h）。
  search_ = new AntInput(bodyContainer);
  search_->setObjectName(QStringLiteral("shortcutSearchInput"));
  search_->setPlaceholderText(QStringLiteral("搜索动作或按键…"));
  search_->setClearButtonEnabled(true);
  search_->setSearchButtonToolTip(QStringLiteral("搜索快捷键（Ctrl+F 留给编辑器）"));
  filterRow->addWidget(search_, 1);

  groupCombo_ = new AntComboBox(bodyContainer);
  groupCombo_->setObjectName(QStringLiteral("shortcutGroupCombo"));
  groupCombo_->addItem(QStringLiteral("全部分组"), QString());
  for (const QString& group : shortcutCatalogGroups())
  {
    groupCombo_->addItem(group, group);
  }
  groupCombo_->setMinimumWidth(120);
  filterRow->addWidget(groupCombo_);
  body->addLayout(filterRow);

  table_ = new QTableWidget(bodyContainer);
  table_->setObjectName(QStringLiteral("shortcutTable"));
  table_->setColumnCount(5);
  table_->setHorizontalHeaderLabels({QStringLiteral("分组"), QStringLiteral("动作"),
                                     QStringLiteral("快捷键"), QStringLiteral("生效位置"),
                                     QStringLiteral("条件与让位")});
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->setShowGrid(false);
  // 数据行白/浅黄隔行交替（首行白色、次行 #fff8e1）；筛选后按当前可见行重新起算。
  table_->setAlternatingRowColors(true);
  table_->setWordWrap(false);
  table_->setFocusPolicy(Qt::StrongFocus);
  table_->verticalHeader()->setVisible(false);
  table_->verticalHeader()->setDefaultSectionSize(28);
  table_->horizontalHeader()->setHighlightSections(false);
  table_->horizontalHeader()->setStretchLastSection(true);
  // 列宽按“最长的实际内容”留：快捷键列要放得下 Ctrl+Y / Ctrl+Shift+Z，
  // 生效位置列要放得下「部署工具页 / 站点属性页」；条件列自适应剩余宽度。
  table_->setColumnWidth(kGroupColumn, 66);
  table_->setColumnWidth(kActionColumn, 172);
  table_->setColumnWidth(kKeysColumn, 200);
  table_->setColumnWidth(kContextColumn, 214);
  body->addWidget(table_, 1);

  emptyLabel_ = new QLabel(QStringLiteral("未找到匹配项"), bodyContainer);
  emptyLabel_->setObjectName(QStringLiteral("shortcutEmptyLabel"));
  emptyLabel_->setAlignment(Qt::AlignCenter);
  emptyLabel_->setMinimumHeight(80);
  emptyLabel_->hide();
  body->addWidget(emptyLabel_);
  // 表格与空态：empty 时隐藏表格、显示文案（二者不同时出现）。
  body->setStretch(body->indexOf(emptyLabel_), 0);

  contentLayout()->addWidget(bodyContainer, 1);

  countLabel_ = new QLabel(footerWidget());
  countLabel_->setObjectName(QStringLiteral("shortcutCountLabel"));
  countLabel_->setProperty("settingsRole", QStringLiteral("hint"));
  countLabel_->setStyleSheet(QStringLiteral("color:#7a8795; background:transparent;"));
  actionLayout()->addWidget(countLabel_);
  actionLayout()->addStretch(1);

  auto* closeButton = new AntButton(QStringLiteral("关闭"), footerWidget());
  closeButton->setObjectName(QStringLiteral("shortcutCloseButton"));
  closeButton->setVariant(AntButton::Variant::Secondary);
  addFooterButton(closeButton);
  connect(closeButton, &QPushButton::clicked, this, &QDialog::close);

  connect(search_, &QLineEdit::textChanged, this,
          [this](const QString& text) { applyFilter(text, filterGroup_); });
  // 放大镜按钮/回车：立即按当前文本再过滤一次（列表本来就是即时过滤，这里是
  // AntInput 组件的“搜索”语义，顺带把焦点留在输入框）。
  connect(search_, &AntInput::searchTriggered, this, [this]() {
    applyFilter(search_->text(), filterGroup_);
    search_->setFocus(Qt::OtherFocusReason);
  });
  connect(groupCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { applyFilter(search_->text(), groupCombo_->currentData().toString()); });

  rebuildRows();
}

void ShortcutOverviewDialog::applyFilter(const QString& text, const QString& group)
{
  filterText_ = text;
  filterGroup_ = (group == QStringLiteral("全部")) ? QString() : group;

  // 宿主直接调用时同步控件；控件触发时值已经一致，不会重复 rebuild。
  const QSignalBlocker searchBlocker(search_);
  const QSignalBlocker comboBlocker(groupCombo_);
  if (search_ != nullptr && search_->text() != text)
  {
    search_->setText(text);
  }
  if (groupCombo_ != nullptr)
  {
    int index = groupCombo_->findData(filterGroup_);
    if (index < 0)
    {
      index = 0;
    }
    if (groupCombo_->currentIndex() != index)
    {
      groupCombo_->setCurrentIndex(index);
    }
  }
  rebuildRows();
}

bool ShortcutOverviewDialog::rowMatches(const ShortcutCatalogEntry& entry) const
{
  if (!filterGroup_.isEmpty() && entry.group != filterGroup_)
  {
    return false;
  }
  const QString needle = filterText_.trimmed();
  if (needle.isEmpty())
  {
    return true;
  }
  // 动作、键位、分组、条件都参与匹配：搜 "ctrl" 找键位，搜 "撤销" 找语义。
  const QStringList haystack = {entry.action, entry.group, entry.keys.join(QStringLiteral(" ")),
                                entry.context, entry.condition};
  for (const QString& text : haystack)
  {
    if (text.contains(needle, Qt::CaseInsensitive))
    {
      return true;
    }
  }
  return false;
}

void ShortcutOverviewDialog::rebuildRows()
{
  rows_.clear();
  for (const ShortcutCatalogEntry& entry : shortcutCatalog())
  {
    if (rowMatches(entry))
    {
      rows_.append(entry);
    }
  }

  if (table_ != nullptr)
  {
    table_->setUpdatesEnabled(false);
    table_->clearContents();
    table_->setRowCount(rows_.size());
    for (int row = 0; row < rows_.size(); ++row)
    {
      const ShortcutCatalogEntry& entry = rows_.at(row);
      table_->setItem(row, kGroupColumn, makeItem(entry.group));
      table_->setItem(row, kActionColumn, makeItem(entry.action));
      const QString keysText = entry.keys.join(QStringLiteral(" / ")).trimmed();
      table_->setItem(row, kKeysColumn,
                      makeItem(keysText.isEmpty() ? QStringLiteral("—") : keysText));
      table_->setItem(row, kContextColumn, makeItem(entry.context));
      table_->setItem(row, kConditionColumn, makeItem(entry.condition));
    }
    table_->setUpdatesEnabled(true);
    const bool hasRows = !rows_.isEmpty();
    table_->setVisible(hasRows);
    if (emptyLabel_ != nullptr)
    {
      emptyLabel_->setVisible(!hasRows);
    }
  }
  if (countLabel_ != nullptr)
  {
    countLabel_->setText(
        QStringLiteral("共 %1 条 · 当前显示 %2 条")
            .arg(QString::number(shortcutCatalog().size()), QString::number(rows_.size())));
  }
}

int ShortcutOverviewDialog::visibleRowCount() const
{
  return rows_.size();
}

QStringList ShortcutOverviewDialog::rowValues(int row) const
{
  if (row < 0 || row >= rows_.size())
  {
    return QStringList();
  }
  const ShortcutCatalogEntry& entry = rows_.at(row);
  return {entry.group, entry.action, entry.keys.join(QStringLiteral(" / ")), entry.context,
          entry.condition};
}

void ShortcutOverviewDialog::showEvent(QShowEvent* event)
{
  AntDialog::showEvent(event);
  // 每次打开复位过滤并定位搜索框（§7.7.5）：窗口是参考卡，不该记住上次的过滤。
  applyFilter(QString(), QString());
  if (table_ != nullptr)
  {
    table_->scrollToTop();
  }
  if (search_ != nullptr)
  {
    search_->setFocus(Qt::ActiveWindowFocusReason);
    search_->selectAll();
  }
}

}  // namespace ui
}  // namespace ant_ui
