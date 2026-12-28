#include "ant_ui/ui/zone_station_dialog.h"

#include "ant_ui/ui/ant_button.h"
#include "ant_ui/ui/ant_combo_box.h"
#include "ant_ui/ui/ant_input.h"
#include "ant_ui/ui/ant_style.h"

#include <QColor>
#include <QComboBox>
#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QHash>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QPen>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSet>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QVBoxLayout>

namespace ant_ui
{
namespace ui
{
namespace
{

constexpr int kLeftRightPadding = 16;
constexpr int kCellPadding = 8;
constexpr int kScrollbarWidth = 8;
constexpr int kRowInsetX = 6;
constexpr int kRowInsetY = 2;
constexpr int kColumnCount = 3;
constexpr double kColumnWeights[kColumnCount] = {0.34, 0.30, 0.36};

const QColor kRowSelectedColor(0xe6, 0xf4, 0xff);
const QColor kRowHoverColor(0xf5, 0xf7, 0xfa);
const QColor kRowSeparatorColor(0xf0, 0xf2, 0xf5);
const QColor kHeaderTextColor(0x5c, 0x66, 0x73);

/**
 * @brief 第 column 列的左边界（以整个列表宽度为基准）。
 *
 * 表头与列表代理共用本函数；表头预留滚动条宽度，因此三列始终对齐。
 */
int columnBoundary(int column, int width)
{
  if (column <= 0)
  {
    return 0;
  }
  if (column >= kColumnCount)
  {
    return width;
  }
  double fraction = 0.0;
  for (int index = 0; index < column; ++index)
  {
    fraction += kColumnWeights[index];
  }
  const int usable = qMax(0, width - 2 * kLeftRightPadding);
  return qMin(width, kLeftRightPadding + qRound(usable * fraction));
}

QRect columnRect(int column, int width, int height)
{
  const int left = columnBoundary(column, width);
  const int right = columnBoundary(column + 1, width);
  return QRect(left, 0, qMax(0, right - left), height);
}

/** @brief 把单元格文本限制在列宽内，避免长区域名/站点名盖住下一列。 */
void drawColumnText(QPainter* painter, int column, int width, int height, const QString& text,
                    const QColor& color, const QFont& font)
{
  if (painter == nullptr || width <= 0)
  {
    return;
  }
  const QRect cell = columnRect(column, width, height);
  const int textWidth = qMax(0, cell.width() - 2 * kCellPadding);
  painter->setFont(font);
  painter->setPen(color);
  const QString elided =
      QFontMetrics(font).elidedText(text, Qt::ElideRight, textWidth);
  painter->drawText(QRect(cell.left() + kCellPadding, cell.top(), textWidth, cell.height()),
                    Qt::AlignCenter, elided);
}

/** @brief 三列表头：背景透明，列位置与行代理保持一致。 */
class ZoneStationHeader final : public QWidget
{
public:
  explicit ZoneStationHeader(QWidget* parent = nullptr)
    : QWidget(parent)
  {
    setObjectName(QStringLiteral("zoneStationHeader"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMinimumHeight(34);
  }

  void refreshHeight()
  {
    setFixedHeight(qMax(34, fontMetrics().height() + 14));
    update();
  }

protected:
  void paintEvent(QPaintEvent*) override
  {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const int contentWidth = qMax(0, width() - kScrollbarWidth);
    QFont font = this->font();
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(kHeaderTextColor);
    const QStringList headers{QStringLiteral("区域名称"), QStringLiteral("区域类型"),
                              QStringLiteral("子类型")};
    for (int column = 0; column < headers.size(); ++column)
    {
      const QRect cell = columnRect(column, contentWidth, height());
      const int textWidth = qMax(0, cell.width() - 2 * kCellPadding);
      painter.drawText(
          QRect(cell.left() + kCellPadding, cell.top(), textWidth, cell.height()),
          Qt::AlignCenter,
          QFontMetrics(font).elidedText(headers.at(column), Qt::ElideRight, textWidth));
    }

    painter.setPen(QPen(QColor(QStringLiteral("#eef1f5")), 1.0));
    painter.drawLine(0, height() - 1, width() - 1, height() - 1);
  }
};

/** @brief 列表行代理：悬停/选中圆角底、分隔线、三列文本（参考 AntBaseListView）。 */
class ZoneStationDelegate final : public QStyledItemDelegate
{
public:
  explicit ZoneStationDelegate(QObject* parent = nullptr)
    : QStyledItemDelegate(parent)
  {
  }

  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
  {
    Q_UNUSED(index);
    return QSize(option.rect.width(), qMax(40, option.fontMetrics.height() + 20));
  }

  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override
  {
    if (painter == nullptr)
    {
      return;
    }
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    // 代理的 option.rect 是视口坐标；列定位函数以行左上角为原点，先平移再画。
    painter->translate(option.rect.topLeft());
    const QRect localRect(0, 0, option.rect.width(), option.rect.height());

    const QRect rowRect = localRect.adjusted(kRowInsetX, kRowInsetY, -kRowInsetX, -kRowInsetY);
    if (option.state & QStyle::State_Selected)
    {
      painter->setPen(Qt::NoPen);
      painter->setBrush(kRowSelectedColor);
      painter->drawRoundedRect(rowRect, 6.0, 6.0);
    }
    else if (option.state & QStyle::State_MouseOver)
    {
      painter->setPen(Qt::NoPen);
      painter->setBrush(kRowHoverColor);
      painter->drawRoundedRect(rowRect, 6.0, 6.0);
    }

    painter->setPen(QPen(kRowSeparatorColor, 1.0));
    painter->drawLine(kLeftRightPadding, localRect.bottom(),
                      localRect.width() - kLeftRightPadding, localRect.bottom());

    const QStringList texts{
        index.sibling(index.row(), 0).data(Qt::DisplayRole).toString(),
        index.sibling(index.row(), 1).data(Qt::DisplayRole).toString(),
        index.sibling(index.row(), 2).data(Qt::DisplayRole).toString()};
    const QColor colors[kColumnCount] = {QColor(0x1f, 0x23, 0x29), QColor(0x35, 0x47, 0x5a),
                                         QColor(0x5c, 0x66, 0x73)};
    QFont normalFont = option.font;
    QFont regionFont = normalFont;
    regionFont.setBold(true);
    for (int column = 0; column < texts.size(); ++column)
    {
      drawColumnText(painter, column, localRect.width(), localRect.height(), texts.at(column),
                     colors[column], column == 0 ? regionFont : normalFont);
    }
    painter->restore();
  }
};

/** @brief 自绘列表：去掉默认边框，滚动条按 AntScrollArea 的细圆条样式。 */
class ZoneStationListView final : public QListView
{
public:
  explicit ZoneStationListView(QWidget* parent = nullptr)
    : QListView(parent)
  {
    setObjectName(QStringLiteral("zoneStationList"));
    setAccessibleName(QStringLiteral("区域站点列表"));
    setFrameShape(QFrame::NoFrame);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setFocusPolicy(Qt::NoFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // 始终保留 8px 滚动条槽：表头按同一宽度预留，列才不会随滚动条出现而错位。
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setUniformItemSizes(true);
    setSpacing(0);
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
    setStyleSheet(QStringLiteral(
        "QListView#zoneStationList { background:transparent; border:none; outline:0; }"
        "QListView#zoneStationList::item { border:none; padding:0; }"));
    // 细滚动条按 AntScrollArea 样式直接设在滚动条本体上（放在列表上的后代规则
    // 会被部分 Windows 样式忽略，导致上下箭头仍按原生 15px 样式出现）。
    // 8px 槽位始终保留（表头按同宽预留，列不会随滚动条出现而错位）；内容不足
    // 一屏时只把滑块设成透明，避免出现一条占满全高的假滑块。
    updateScrollBarHandle();
  }

protected:
  void updateGeometries() override
  {
    QListView::updateGeometries();
    updateScrollBarHandle();
  }

private:
  void updateScrollBarHandle()
  {
    QScrollBar* bar = verticalScrollBar();
    if (bar == nullptr)
    {
      return;
    }
    const bool showHandle = bar->maximum() > bar->minimum();
    const QString handleColor = showHandle ? QStringLiteral("#d8dce2") : QStringLiteral("transparent");
    const QString handleHover = showHandle ? QStringLiteral("#bfc6cf") : QStringLiteral("transparent");
    const QString sheet =
        QStringLiteral("QScrollBar:vertical { background:transparent; width:%1px;"
                       " margin:4px 2px 4px 0; border:none; }"
                       "QScrollBar::handle:vertical { background:%2; border-radius:3px;"
                       " min-height:28px; }"
                       "QScrollBar::handle:vertical:hover { background:%3; }"
                       "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
                       " height:0px; width:0px; border:none; background:none; }"
                       "QScrollBar::up-arrow:vertical, QScrollBar::down-arrow:vertical {"
                       " width:0px; height:0px; border:none; background:none; }"
                       "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {"
                       " background:transparent; }")
            .arg(kScrollbarWidth)
            .arg(handleColor, handleHover);
    if (bar->styleSheet() != sheet)
    {
      bar->setStyleSheet(sheet);
    }
  }
};

}  // namespace

ZoneStationDialog::ZoneStationDialog(QWidget* parent)
  : AntDialog(parent)
{
  setObjectName(QStringLiteral("zoneStationDialog"));
  setDialogTitle(QStringLiteral("区域站点"));
  setDialogSubtitle(QStringLiteral(
      "按区域列出会员站点（含节点组与多边形）；点击区域名称高亮该区域站点"));
  setCardSize(QSize(900, 600));
  setMinimumCardSize(QSize(740, 440));
  setResizable(true);
  // 非模态 + 无遮罩：窗口放在画布旁边，筛选时能直接看到画布上的闪烁变化。
  setOverlayEnabled(false);
  setModal(false);
  setAttribute(Qt::WA_DeleteOnClose, false);
  setStyleSheet(QStringLiteral(
      "QWidget#antDialogBody QLabel { color:#35475a; background:transparent; }"
      "QWidget#antDialogBody QLabel#zoneStationCountLabel { color:#7a8795; }"
      "QWidget#antDialogBody QLabel#zoneStationEmptyLabel { color:#8a94a0; }"));

  buildUi();
  rebuildRows();
}

ZoneStationDialog::~ZoneStationDialog() = default;

void ZoneStationDialog::buildUi()
{
  auto* bodyContainer = new QWidget(bodyWidget());
  auto* body = new QVBoxLayout(bodyContainer);
  body->setContentsMargins(0, 0, 0, 0);
  body->setSpacing(10);

  auto* toolbar = new QHBoxLayout();
  toolbar->setContentsMargins(0, 0, 0, 0);
  toolbar->setSpacing(8);

  search_ = new AntInput(bodyContainer);
  search_->setObjectName(QStringLiteral("zoneStationSearchInput"));
  search_->setPlaceholderText(QStringLiteral("搜索区域、站点、类型或子类型…"));
  search_->setClearButtonEnabled(true);
  search_->setSearchButtonToolTip(QStringLiteral("按关键字搜索区域站点"));
  search_->setMinimumWidth(180);
  toolbar->addWidget(search_, 1);

  zoneTypeFilter_ = new AntComboBox(bodyContainer);
  zoneTypeFilter_->setObjectName(QStringLiteral("zoneStationTypeFilter"));
  zoneTypeFilter_->setToolTip(QStringLiteral("按区域类型筛选"));
  zoneTypeFilter_->addItem(QStringLiteral("全部区域类型"), QString());
  for (const QString& code : zoneTypeCodes())
  {
    zoneTypeFilter_->addItem(zoneTypeLabel(code), code);
  }
  zoneTypeFilter_->setMinimumWidth(154);
  toolbar->addWidget(zoneTypeFilter_);

  subTypeFilter_ = new AntComboBox(bodyContainer);
  subTypeFilter_->setObjectName(QStringLiteral("zoneStationSubTypeFilter"));
  subTypeFilter_->setToolTip(
      QStringLiteral("按子类型筛选区域（含暂存区、避让区及通用区域类型）"));
  subTypeFilter_->addItem(QStringLiteral("全部子类型"), QString());
  for (const QString& code : zoneSubTypeFilterCodes())
  {
    const QString label = code == QStringLiteral("GENERIC")
                              ? QStringLiteral("通用区域")
                              : zoneSubTypeLabel(code);
    subTypeFilter_->addItem(label, code);
  }
  subTypeFilter_->setMinimumWidth(154);
  toolbar->addWidget(subTypeFilter_);

  resetButton_ = new AntButton(QStringLiteral("重置筛选"), bodyContainer);
  resetButton_->setObjectName(QStringLiteral("zoneStationResetFiltersButton"));
  resetButton_->setVariant(AntButton::Variant::Secondary);
  resetButton_->setToolTip(QStringLiteral("清空搜索词并恢复全部类型/全部子类型"));
  toolbar->addWidget(resetButton_);
  body->addLayout(toolbar);

  countLabel_ = new QLabel(bodyContainer);
  countLabel_->setObjectName(QStringLiteral("zoneStationCountLabel"));
  body->addWidget(countLabel_);

  auto* listCard = new QFrame(bodyContainer);
  listCard->setObjectName(QStringLiteral("zoneStationListCard"));
  listCard->setStyleSheet(QStringLiteral(
      "QFrame#zoneStationListCard { background:#ffffff; border:1px solid #e4e9ef;"
      " border-radius:8px; }"));
  auto* listLayout = new QVBoxLayout(listCard);
  listLayout->setContentsMargins(1, 1, 1, 1);
  listLayout->setSpacing(0);

  auto* header = new ZoneStationHeader(listCard);
  header->refreshHeight();
  listLayout->addWidget(header);

  model_ = new QStandardItemModel(0, kColumnCount, this);
  auto* listView = new ZoneStationListView(listCard);
  listView->setItemDelegate(new ZoneStationDelegate(listView));
  listView->setModel(model_);
  listView_ = listView;
  listLayout->addWidget(listView_, 1);

  emptyLabel_ = new QLabel(listCard);
  emptyLabel_->setObjectName(QStringLiteral("zoneStationEmptyLabel"));
  emptyLabel_->setAlignment(Qt::AlignCenter);
  emptyLabel_->setWordWrap(true);
  emptyLabel_->setMinimumHeight(140);
  listLayout->addWidget(emptyLabel_, 1);
  body->addWidget(listCard, 1);
  contentLayout()->addWidget(bodyContainer, 1);

  hintLabel_ = new QLabel(footerWidget());
  hintLabel_->setObjectName(QStringLiteral("zoneStationHintLabel"));
  hintLabel_->setStyleSheet(QStringLiteral("color:#7a8795; background:transparent;"));
  actionLayout()->addWidget(hintLabel_);
  actionLayout()->addStretch(1);

  closeButton_ = new AntButton(QStringLiteral("关闭"), footerWidget());
  closeButton_->setObjectName(QStringLiteral("zoneStationCloseButton"));
  closeButton_->setVariant(AntButton::Variant::Secondary);
  addFooterButton(closeButton_);

  connect(search_, &QLineEdit::textChanged, this, [this](const QString&) {
    applyFilter(search_->text(), zoneTypeFilter_->currentData().toString(),
                subTypeFilter_->currentData().toString());
  });
  connect(search_, &AntInput::searchTriggered, this, [this]() {
    applyFilter(search_->text(), zoneTypeFilter_->currentData().toString(),
                subTypeFilter_->currentData().toString());
    search_->setFocus(Qt::OtherFocusReason);
  });
  connect(zoneTypeFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) {
            applyFilter(search_->text(), zoneTypeFilter_->currentData().toString(),
                        subTypeFilter_->currentData().toString());
          });
  connect(subTypeFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) {
            applyFilter(search_->text(), zoneTypeFilter_->currentData().toString(),
                        subTypeFilter_->currentData().toString());
          });
  connect(resetButton_, &QPushButton::clicked, this, &ZoneStationDialog::resetFilters);
  connect(listView_, &QListView::clicked, this, [this](const QModelIndex& index) {
    if (!index.isValid() || index.row() < 0 || index.row() >= visibleGroups_.size())
    {
      return;
    }
    selectedZoneId_ = visibleGroups_.at(index.row()).zoneId;
    updateSummaryAndHint();
    emitHighlightState();
  });
  connect(closeButton_, &QPushButton::clicked, this, &QDialog::close);
}

QString ZoneStationDialog::zoneTypeLabel(const QString& type)
{
  const QString code = type.trimmed();
  if (code.isEmpty())
  {
    return QStringLiteral("—");
  }
  static const QVector<QPair<QString, QString>> labels{
      {QStringLiteral("GENERIC"), QStringLiteral("通用区域")},
      {QStringLiteral("KEYPOINT"), QStringLiteral("关联点")},
      {QStringLiteral("STORAGE"), QStringLiteral("存储区")},
      {QStringLiteral("PARKING"), QStringLiteral("停车区")},
      {QStringLiteral("CHARGING"), QStringLiteral("充电区")},
      {QStringLiteral("RESTRICTED"), QStringLiteral("限制区")},
      {QStringLiteral("SPEED_LIMIT"), QStringLiteral("限速区")},
      {QStringLiteral("NARROW"), QStringLiteral("窄通道")},
      {QStringLiteral("ENTRY"), QStringLiteral("入口区")},
      {QStringLiteral("EXIT"), QStringLiteral("出口区")},
      {QStringLiteral("WORKSPACE"), QStringLiteral("工作区")}};
  for (const auto& entry : labels)
  {
    if (entry.first == code)
    {
      return entry.second;
    }
  }
  return code;
}

QString ZoneStationDialog::zoneSubTypeLabel(const QString& subType)
{
  const QString code = subType.trimmed();
  if (code.isEmpty())
  {
    return QStringLiteral("—");
  }
  static const QVector<QPair<QString, QString>> labels{
      {QStringLiteral("ROUTE"), QStringLiteral("路线")},
      {QStringLiteral("RESTRICTED"), QStringLiteral("管制区")},
      {QStringLiteral("PUBLIC_RESTRICTED"), QStringLiteral("公共区域")},
      {QStringLiteral("WORKSPACE"), QStringLiteral("工作区域")},
      {QStringLiteral("STAGING"), QStringLiteral("暂存区")},
      {QStringLiteral("DANGER"), QStringLiteral("危险区域")},
      {QStringLiteral("DEADLOCK_AVOID"), QStringLiteral("避让区")},
      {QStringLiteral("ZONE_RESTRICTED"), QStringLiteral("关联区域")},
      {QStringLiteral("ASSOCIATED"), QStringLiteral("关联点")}};
  for (const auto& entry : labels)
  {
    if (entry.first == code)
    {
      return entry.second;
    }
  }
  return code;
}

QStringList ZoneStationDialog::zoneTypeCodes()
{
  return {QStringLiteral("GENERIC"), QStringLiteral("KEYPOINT"), QStringLiteral("STORAGE"),
          QStringLiteral("PARKING"), QStringLiteral("CHARGING"), QStringLiteral("RESTRICTED"),
          QStringLiteral("SPEED_LIMIT"), QStringLiteral("NARROW"), QStringLiteral("ENTRY"),
          QStringLiteral("EXIT"), QStringLiteral("WORKSPACE")};
}

QStringList ZoneStationDialog::zoneSubTypeCodes()
{
  return {QStringLiteral("ROUTE"), QStringLiteral("RESTRICTED"),
          QStringLiteral("PUBLIC_RESTRICTED"), QStringLiteral("WORKSPACE"),
          QStringLiteral("STAGING"), QStringLiteral("DANGER"),
          QStringLiteral("DEADLOCK_AVOID"), QStringLiteral("ZONE_RESTRICTED"),
          QStringLiteral("ASSOCIATED")};
}

QStringList ZoneStationDialog::zoneSubTypeFilterCodes()
{
  // GENERIC 是按区域类型筛选通用区域；其余为可跨区域类型过滤的子类型代码。
  return QStringList{QStringLiteral("GENERIC")} + zoneSubTypeCodes();
}

QString ZoneStationDialog::zoneDisplayName(const ZoneStationEntry& entry) const
{
  const QString name = entry.zoneName.trimmed();
  if (!name.isEmpty())
  {
    return name;
  }
  const QString id = entry.zoneId.trimmed();
  return id.isEmpty() ? QStringLiteral("未命名区域") : id;
}

void ZoneStationDialog::setStations(const QVector<ZoneStationEntry>& stations, int floor)
{
  stations_ = stations;
  groups_.clear();
  QHash<QString, int> groupIndexByZone;
  for (const ZoneStationEntry& entry : stations_)
  {
    const QString zoneId = entry.zoneId.trimmed();
    const QString key = zoneId.isEmpty()
                            ? QStringLiteral("\x1f") + entry.zoneName.trimmed()
                            : zoneId;
    auto found = groupIndexByZone.constFind(key);
    if (found == groupIndexByZone.constEnd())
    {
      ZoneGroup group;
      group.zoneId = entry.zoneId;
      group.zoneName = entry.zoneName;
      group.zoneType = entry.zoneType;
      group.subTypes = entry.subTypes;
      group.members.append(entry);
      groupIndexByZone.insert(key, groups_.size());
      groups_.append(group);
    }
    else
    {
      ZoneGroup& group = groups_[found.value()];
      for (const QString& subType : entry.subTypes)
      {
        if (!group.subTypes.contains(subType))
        {
          group.subTypes.append(subType);
        }
      }
      group.members.append(entry);
    }
  }
  setDialogSubtitle(
      QStringLiteral("当前楼层 F%1 · 按区域显示会员站点（含节点组与多边形）；"
                     "点击区域名称高亮该区域的站点")
          .arg(floor));
  rebuildRows();
}

bool ZoneStationDialog::groupMatches(const ZoneGroup& group, const QString& needle,
                                     const QString& zoneType, const QString& subType) const
{
  if (!zoneType.isEmpty() && group.zoneType != zoneType)
  {
    return false;
  }
  if (!subType.isEmpty())
  {
    if (subType == QStringLiteral("GENERIC"))
    {
      if (group.zoneType != QStringLiteral("GENERIC"))
      {
        return false;
      }
    }
    else if (!group.subTypes.contains(subType))
    {
      return false;
    }
  }
  if (needle.isEmpty())
  {
    return true;
  }

  QStringList haystack{group.zoneId, group.zoneName, group.zoneType,
                       zoneTypeLabel(group.zoneType)};
  for (const QString& code : group.subTypes)
  {
    haystack.append(code);
    haystack.append(zoneSubTypeLabel(code));
  }
  for (const ZoneStationEntry& entry : group.members)
  {
    haystack.append(entry.nodeId);
    haystack.append(entry.nodeName);
  }
  const QString combined = haystack.join(QLatin1Char('\n'));
  const QStringList tokens =
      needle.split(QRegularExpression(QStringLiteral("\\s+")), QString::SkipEmptyParts);
  for (const QString& token : tokens)
  {
    if (!combined.contains(token, Qt::CaseInsensitive))
    {
      return false;
    }
  }
  return true;
}

bool ZoneStationDialog::hasActiveFilter() const
{
  return search_ != nullptr && !search_->text().trimmed().isEmpty();
}

void ZoneStationDialog::applyFilter(const QString& text, const QString& zoneType,
                                    const QString& subType)
{
  if (search_ != nullptr)
  {
    const QSignalBlocker blocker(search_);
    if (search_->text() != text)
    {
      search_->setText(text);
    }
  }
  const auto selectCombo = [](AntComboBox* combo, const QString& value) {
    if (combo == nullptr)
    {
      return;
    }
    const QSignalBlocker blocker(combo);
    int index = combo->findData(value);
    if (index < 0)
    {
      index = 0;
    }
    if (combo->currentIndex() != index)
    {
      combo->setCurrentIndex(index);
    }
  };
  selectCombo(zoneTypeFilter_, zoneType);
  selectCombo(subTypeFilter_, subType);
  rebuildRows();
}

void ZoneStationDialog::resetFilters()
{
  applyFilter(QString(), QString(), QString());
}

void ZoneStationDialog::selectZone(const QString& zoneId)
{
  const QString wanted = zoneId.trimmed();
  int row = -1;
  for (int index = 0; index < visibleGroups_.size(); ++index)
  {
    if (visibleGroups_.at(index).zoneId == wanted)
    {
      row = index;
      break;
    }
  }
  if (wanted.isEmpty() || row < 0)
  {
    selectedZoneId_.clear();
    if (listView_ != nullptr && listView_->selectionModel() != nullptr)
    {
      const QSignalBlocker blocker(listView_->selectionModel());
      listView_->clearSelection();
    }
    updateSummaryAndHint();
    emitHighlightState();
    return;
  }
  selectedZoneId_ = wanted;
  if (listView_ != nullptr && model_ != nullptr)
  {
    const QSignalBlocker blocker(listView_->selectionModel());
    listView_->setCurrentIndex(model_->index(row, 0));
  }
  updateSummaryAndHint();
  emitHighlightState();
}

QStringList ZoneStationDialog::highlightedStationIds() const
{
  QStringList ids;
  if (selectedZoneId_.isEmpty())
  {
    return ids;
  }
  const ZoneGroup* selected = nullptr;
  for (const ZoneGroup& group : visibleGroups_)
  {
    if (group.zoneId == selectedZoneId_)
    {
      selected = &group;
      break;
    }
  }
  if (selected == nullptr)
  {
    return ids;
  }
  QSet<QString> seen;
  for (const ZoneStationEntry& entry : selected->members)
  {
    if (entry.nodeId.isEmpty() || seen.contains(entry.nodeId))
    {
      continue;
    }
    seen.insert(entry.nodeId);
    ids.append(entry.nodeId);
  }
  return ids;
}

QStringList ZoneStationDialog::rowValues(int row) const
{
  if (row < 0 || row >= visibleGroups_.size())
  {
    return {};
  }
  const ZoneGroup& group = visibleGroups_.at(row);
  const QString zoneName =
      group.members.isEmpty() ? group.zoneName : zoneDisplayName(group.members.first());
  QStringList labels;
  labels.reserve(group.subTypes.size());
  for (const QString& code : group.subTypes)
  {
    labels.append(zoneSubTypeLabel(code));
  }
  return {zoneName, zoneTypeLabel(group.zoneType),
          labels.isEmpty() ? QStringLiteral("—") : labels.join(QStringLiteral("、"))};
}

void ZoneStationDialog::rebuildRows()
{
  visibleGroups_.clear();
  const QString needle =
      search_ != nullptr ? search_->text().trimmed() : QString();
  const QString zoneType =
      zoneTypeFilter_ != nullptr ? zoneTypeFilter_->currentData().toString() : QString();
  const QString subType =
      subTypeFilter_ != nullptr ? subTypeFilter_->currentData().toString() : QString();
  for (const ZoneGroup& group : groups_)
  {
    if (groupMatches(group, needle, zoneType, subType))
    {
      visibleGroups_.append(group);
    }
  }
  bool selectedStillVisible = false;
  for (const ZoneGroup& group : visibleGroups_)
  {
    if (!selectedZoneId_.isEmpty() && group.zoneId == selectedZoneId_)
    {
      selectedStillVisible = true;
      break;
    }
  }
  if (!selectedStillVisible)
  {
    selectedZoneId_.clear();
  }

  if (listView_ != nullptr)
  {
    listView_->setUpdatesEnabled(false);
  }
  if (model_ != nullptr)
  {
    model_->removeRows(0, model_->rowCount());
    for (const ZoneGroup& group : visibleGroups_)
    {
      QList<QStandardItem*> items;
      items.reserve(kColumnCount);
      QStringList typeLabels;
      for (const QString& code : group.subTypes)
      {
        typeLabels.append(zoneSubTypeLabel(code));
      }
      const QString zoneName = group.members.isEmpty()
                                   ? group.zoneName
                                   : zoneDisplayName(group.members.first());
      const QStringList values{zoneName, zoneTypeLabel(group.zoneType),
                               typeLabels.isEmpty() ? QStringLiteral("—")
                                                    : typeLabels.join(QStringLiteral("、"))};
      for (const QString& value : values)
      {
        auto* item = new QStandardItem(value);
        item->setEditable(false);
        item->setTextAlignment(Qt::AlignCenter);
        items.append(item);
      }
      if (!items.isEmpty())
      {
        items.first()->setData(group.zoneId, Qt::UserRole);
      }
      model_->appendRow(items);
    }
    if (listView_ != nullptr && listView_->selectionModel() != nullptr)
    {
      const QSignalBlocker blocker(listView_->selectionModel());
      listView_->clearSelection();
      if (!selectedZoneId_.isEmpty())
      {
        for (int row = 0; row < visibleGroups_.size(); ++row)
        {
          if (visibleGroups_.at(row).zoneId == selectedZoneId_)
          {
            listView_->setCurrentIndex(model_->index(row, 0));
            break;
          }
        }
      }
    }
  }
  if (listView_ != nullptr)
  {
    listView_->setUpdatesEnabled(true);
    listView_->viewport()->update();
  }

  const bool hasRows = !visibleGroups_.isEmpty();
  if (listView_ != nullptr)
  {
    listView_->setVisible(hasRows);
  }
  if (emptyLabel_ != nullptr)
  {
    if (hasRows)
    {
      emptyLabel_->clear();
    }
    else if (groups_.isEmpty())
    {
      emptyLabel_->setText(
          QStringLiteral("当前楼层没有区域站点\n请先在编辑器中为站点关联区域"));
    }
    else
    {
      emptyLabel_->setText(
          QStringLiteral("未找到匹配的区域\n请调整搜索关键字或筛选条件"));
    }
    emptyLabel_->setVisible(!hasRows);
  }
  if (listView_ != nullptr && selectedZoneId_.isEmpty())
  {
    listView_->scrollToTop();
  }
  updateSummaryAndHint();
  emitHighlightState();
}

void ZoneStationDialog::updateSummaryAndHint()
{
  if (countLabel_ != nullptr)
  {
    if (hasActiveFilter() || visibleGroups_.size() != groups_.size() ||
        (zoneTypeFilter_ != nullptr && zoneTypeFilter_->currentIndex() > 0) ||
        (subTypeFilter_ != nullptr && subTypeFilter_->currentIndex() > 0))
    {
      countLabel_->setText(
          QStringLiteral("筛选结果 %1 / 共 %2 个区域")
              .arg(visibleGroups_.size())
              .arg(groups_.size()));
    }
    else
    {
      countLabel_->setText(
          QStringLiteral("共 %1 个区域 · 当前显示 %2 个")
              .arg(groups_.size())
              .arg(visibleGroups_.size()));
    }
  }
  if (hintLabel_ != nullptr)
  {
    if (visibleGroups_.isEmpty())
    {
      if (groups_.isEmpty())
      {
        hintLabel_->setText(QStringLiteral("当前楼层没有可高亮的区域站点"));
      }
      else
      {
        hintLabel_->setText(QStringLiteral("当前搜索/筛选无匹配，暂无高亮"));
      }
    }
    else if (!selectedZoneId_.isEmpty())
    {
      QString name = selectedZoneId_;
      for (const ZoneGroup& group : visibleGroups_)
      {
        if (group.zoneId == selectedZoneId_)
        {
          name = group.members.isEmpty() ? group.zoneName
                                         : zoneDisplayName(group.members.first());
          break;
        }
      }
      hintLabel_->setText(
          QStringLiteral("已高亮「%1」：%2 个站点在画布上闪烁")
              .arg(name)
              .arg(highlightedStationIds().size()));
    }
    else
    {
      hintLabel_->setText(QStringLiteral("点击区域名称高亮该区域的站点"));
    }
  }
}

void ZoneStationDialog::emitHighlightState()
{
  const QStringList ids = highlightedStationIds();
  emit highlightChanged(!ids.isEmpty(), ids);
}

void ZoneStationDialog::showEvent(QShowEvent* event)
{
  AntDialog::showEvent(event);
  // 每次打开恢复默认：无搜索、无筛选、无选中区域 → 不显示高亮，等待点击区域行。
  selectedZoneId_.clear();
  applyFilter(QString(), QString(), QString());
  if (search_ != nullptr)
  {
    search_->setFocus(Qt::OtherFocusReason);
    search_->selectAll();
  }
  if (listView_ != nullptr)
  {
    listView_->scrollToTop();
  }
}

void ZoneStationDialog::hideEvent(QHideEvent* event)
{
  AntDialog::hideEvent(event);
  // 窗口关闭即停止闪烁并清除选中。
  selectedZoneId_.clear();
  emit highlightChanged(false, QStringList());
}

}  // namespace ui
}  // namespace ant_ui
