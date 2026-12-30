#include "forklift_nav_deploy/ui/dialogs/zone_station_dialog.h"

#include <QComboBox>
#include <QAbstractItemView>
#include <QEvent>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHideEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMouseEvent>
#include <QPushButton>
#include <QRegularExpression>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <QSet>

namespace forklift_nav {
namespace {

const QVector<QPair<QString, QString>>& zoneTypes() {
    static const QVector<QPair<QString, QString>> values = {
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
        {QStringLiteral("WORKSPACE"), QStringLiteral("工作区")}
    };
    return values;
}

QStringList words(const QString& text) {
    return text.split(QRegularExpression(QStringLiteral("\\s+")), QString::SkipEmptyParts);
}

}  // namespace

ZoneStationDialog::ZoneStationDialog(QWidget* parent) : QDialog(parent) {
    setObjectName(QStringLiteral("zoneStationDialog"));
    setWindowTitle(QStringLiteral("区域站点"));
    setWindowFlags((windowFlags() & ~Qt::WindowContextHelpButtonHint) |
                   Qt::Tool | Qt::FramelessWindowHint);
    setModal(false);
    setAttribute(Qt::WA_DeleteOnClose, false);
    resize(900, 590);
    setMinimumSize(760, 520);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* titleBar = new QWidget(this);
    titleBar->setObjectName(QStringLiteral("zoneStationTitleBar"));
    titleBar->setFixedHeight(48);
    titleBar->setCursor(Qt::OpenHandCursor);
    auto* titleBarLayout = new QHBoxLayout(titleBar);
    titleBarLayout->setContentsMargins(24, 0, 18, 0);
    titleBarLayout->setSpacing(8);
    auto* titleBarTitle = new QLabel(QStringLiteral("区域站点"), titleBar);
    titleBarTitle->setObjectName(QStringLiteral("zoneStationTitleBarTitle"));
    titleBarLayout->addWidget(titleBarTitle);
    titleBarLayout->addStretch();
    auto* titleCloseButton = new QPushButton(QStringLiteral("×"), titleBar);
    titleCloseButton->setObjectName(QStringLiteral("zoneStationTitleClose"));
    titleCloseButton->setFixedSize(32, 32);
    titleCloseButton->setCursor(Qt::PointingHandCursor);
    titleBarLayout->addWidget(titleCloseButton);
    titleBar->installEventFilter(this);
    titleBarTitle->installEventFilter(this);
    root->addWidget(titleBar);

    auto* content = new QWidget(this);
    content->setObjectName(QStringLiteral("zoneStationContent"));
    auto* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(24, 12, 24, 14);
    contentLayout->setSpacing(8);

    subtitle_ = new QLabel(this);
    subtitle_->setObjectName(QStringLiteral("zoneStationSubtitle"));
    contentLayout->addWidget(subtitle_);

    auto* filters = new QHBoxLayout();
    filters->setSpacing(10);
    searchEdit_ = new QLineEdit(this);
    searchEdit_->setObjectName(QStringLiteral("zoneStationSearch"));
    searchEdit_->setPlaceholderText(
        QStringLiteral("搜索区域、类型、子类型或会员站点 ID/名称"));
    searchEdit_->setClearButtonEnabled(true);
    searchEdit_->setFixedHeight(38);
    searchEdit_->setMinimumWidth(260);
    filters->addWidget(searchEdit_, 1);

    typeFilter_ = new QComboBox(this);
    typeFilter_->setObjectName(QStringLiteral("zoneStationTypeFilter"));
    typeFilter_->addItem(QStringLiteral("全部区域类型"), QString());
    for (const auto& type : zoneTypes()) typeFilter_->addItem(type.second, type.first);
    typeFilter_->setFixedHeight(38);
    typeFilter_->setFixedWidth(150);
    filters->addWidget(typeFilter_);

    subTypeFilter_ = new QComboBox(this);
    subTypeFilter_->setObjectName(QStringLiteral("zoneStationSubTypeFilter"));
    subTypeFilter_->addItem(QStringLiteral("全部子类型"), QString());
    subTypeFilter_->addItem(QStringLiteral("通用区域"), QStringLiteral("GENERIC"));
    const QVector<QPair<QString, QString>> subTypeFilters = {
        {QStringLiteral("关联区域"), QStringLiteral("ZONE_RESTRICTED")},
        {QStringLiteral("公共区域"), QStringLiteral("PUBLIC_RESTRICTED")},
        {QStringLiteral("路线"), QStringLiteral("ROUTE")},
        {QStringLiteral("管制区"), QStringLiteral("RESTRICTED")},
        {QStringLiteral("工作区域"), QStringLiteral("WORKSPACE")},
        {QStringLiteral("暂存区"), QStringLiteral("STAGING")},
        {QStringLiteral("避让区"), QStringLiteral("DEADLOCK_AVOID")},
        {QStringLiteral("危险区域"), QStringLiteral("DANGER")},
        {QStringLiteral("关联点"), QStringLiteral("ASSOCIATED")}
    };
    for (const auto& subType : subTypeFilters)
        subTypeFilter_->addItem(subType.first, subType.second);
    subTypeFilter_->setFixedHeight(38);
    subTypeFilter_->setFixedWidth(150);
    filters->addWidget(subTypeFilter_);

    auto* resetButton = new QPushButton(QStringLiteral("重置筛选"), this);
    resetButton->setObjectName(QStringLiteral("zoneStationReset"));
    resetButton->setFixedHeight(38);
    resetButton->setFixedWidth(92);
    filters->addWidget(resetButton);
    contentLayout->addLayout(filters);

    table_ = new QTableWidget(this);
    table_->setObjectName(QStringLiteral("zoneStationTable"));
    table_->setColumnCount(3);
    table_->setHorizontalHeaderLabels(
        {QStringLiteral("区域名称"), QStringLiteral("区域类型"), QStringLiteral("子类型")});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->verticalHeader()->hide();
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setShowGrid(false);
    table_->setAlternatingRowColors(false);
    table_->setMinimumHeight(160);
    table_->horizontalHeader()->setFixedHeight(38);
    table_->horizontalHeader()->setDefaultAlignment(Qt::AlignCenter);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    contentLayout->addWidget(table_, 1);

    emptyState_ = new QLabel(this);
    emptyState_->setObjectName(QStringLiteral("zoneStationEmptyState"));
    emptyState_->setAlignment(Qt::AlignCenter);
    emptyState_->setWordWrap(true);
    contentLayout->addWidget(emptyState_, 1);

    countLabel_ = new QLabel(this);
    countLabel_->setObjectName(QStringLiteral("zoneStationCount"));
    contentLayout->addWidget(countLabel_);

    auto* footer = new QHBoxLayout();
    statusLabel_ = new QLabel(this);
    statusLabel_->setObjectName(QStringLiteral("zoneStationStatus"));
    footer->addWidget(statusLabel_, 1);
    auto* closeButton = new QPushButton(QStringLiteral("关闭"), this);
    closeButton->setObjectName(QStringLiteral("zoneStationClose"));
    closeButton->setFixedSize(92, 38);
    footer->addWidget(resetButton);
    footer->addWidget(closeButton);
    contentLayout->addLayout(footer);
    root->addWidget(content);

    setStyleSheet(QStringLiteral(
        "QWidget#zoneStationContent { background: #ffffff; }"
        "QWidget#zoneStationTitleBar { background: #ffffff; border: none; }"
        "QLabel#zoneStationTitleBarTitle { color: #222222; font-size: 15px; font-weight: bold; }"
        "QLabel#zoneStationSubtitle { color: #777777; font-size: 12px; }"
        "QPushButton#zoneStationTitleClose {"
        "  border: none; border-radius: 16px; background: transparent;"
        "  color: #888888; font-size: 20px;"
        "}"
        "QPushButton#zoneStationTitleClose:hover { background: #f0f1f3; color: #555555; }"
        "QLineEdit#zoneStationSearch {"
        "  background: white; border: 2px solid #8dbaf6; border-radius: 7px;"
        "  padding: 3px 10px; font-size: 14px;"
        "}"
        "QComboBox#zoneStationTypeFilter, QComboBox#zoneStationSubTypeFilter {"
        "  background: white; border: 1px solid #d0d4da; border-radius: 7px;"
        "  padding: 3px 8px; font-size: 13px; color: #222222;"
        "}"
        "QComboBox#zoneStationTypeFilter::drop-down, "
        "QComboBox#zoneStationSubTypeFilter::drop-down {"
        "  width: 28px; border: none;"
        "}"
        "QComboBox#zoneStationTypeFilter QAbstractItemView, "
        "QComboBox#zoneStationSubTypeFilter QAbstractItemView {"
        "  background: #ffffff; color: #222222;"
        "  border: 1px solid #d0d4da; border-radius: 6px;"
        "  outline: none;"
        "}"
        "QComboBox#zoneStationTypeFilter QAbstractItemView::item, "
        "QComboBox#zoneStationSubTypeFilter QAbstractItemView::item {"
        "  min-height: 34px; padding-left: 10px; color: #222222;"
        "}"
        "QComboBox#zoneStationTypeFilter QAbstractItemView::item:selected, "
        "QComboBox#zoneStationSubTypeFilter QAbstractItemView::item:selected {"
        "  background: #e9f2ff; color: #1769aa;"
        "}"
        "QTableWidget#zoneStationTable {"
        "  background: white; alternate-background-color: white;"
        "  border: 1px solid #e2e5ea; border-radius: 7px;"
        "  gridline-color: transparent; font-size: 13px;"
        "}"
        "QHeaderView::section {"
        "  background: #f7f8fa; color: #111111; border: none;"
        "  border-right: 1px solid #dfe3e8; padding: 0 4px;"
        "  font-size: 13px; font-weight: bold;"
        "}"
        "QTableWidget::item { padding: 0 4px; }"
        "QTableWidget::item:selected { background: #e9f2ff; color: #1769aa; }"
        "QPushButton#zoneStationReset, QPushButton#zoneStationClose {"
        "  min-width: 78px; min-height: 38px;"
        "  background: #ffffff; border: 1px solid #d0d4da; border-radius: 7px;"
        "  font-size: 13px;"
        "}"
        "QPushButton#zoneStationReset:hover, QPushButton#zoneStationClose:hover {"
        "  background: #e9f2fb; border-color: #4b86bd;"
        "}"
        "QLabel#zoneStationCount { color: #111111; font-size: 13px; }"
        "QLabel#zoneStationStatus { color: #333333; font-size: 12px; }"));

    connect(searchEdit_, &QLineEdit::textChanged, this, &ZoneStationDialog::rebuildRows);
    connect(typeFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ZoneStationDialog::rebuildRows);
    connect(subTypeFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ZoneStationDialog::rebuildRows);
    connect(table_, &QTableWidget::currentCellChanged, this,
            [this](int currentRow, int, int, int) { updateSelection(currentRow); });
    connect(resetButton, &QPushButton::clicked, this, &ZoneStationDialog::resetFilters);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::close);
    connect(titleCloseButton, &QPushButton::clicked, this, &QDialog::close);

    rebuildRows();
}

void ZoneStationDialog::setStations(const QVector<ZoneStation>& stations, int floor) {
    floor_ = floor;
    const QString previousSelection = selectedZoneKey_;
    const QStringList previousIds = highlightedStationIds();
    groups_.clear();
    QMap<QString, int> groupIndexes;
    for (const ZoneStation& station : stations) {
        const QString zoneId = station.zoneId.trimmed();
        const QString key = zoneId.isEmpty()
            ? QString(QChar(0x1f)) + station.zoneName.trimmed() : zoneId;
        auto it = groupIndexes.constFind(key);
        int index = -1;
        if (it == groupIndexes.cend()) {
            index = groups_.size();
            groupIndexes.insert(key, index);
            ZoneGroup group;
            group.key = key;
            group.id = zoneId;
            group.name = station.zoneName;
            group.type = station.zoneType;
            groups_.push_back(group);
        } else {
            index = it.value();
        }
        ZoneGroup& group = groups_[index];
        if (group.name.isEmpty()) group.name = station.zoneName;
        if (group.type.isEmpty()) group.type = station.zoneType;
        for (const QString& subType : station.subTypes) {
            if (!group.subTypes.contains(subType)) group.subTypes.push_back(subType);
        }
        group.members.push_back(station);
    }

    subtitle_->setText(QStringLiteral(
        "当前楼层 F%1 · 按区域显示会员站点；点击区域高亮站点")
                           .arg(floor_));
    selectedZoneKey_ = previousSelection;
    rebuildRows();
    if (isVisible() && previousSelection == selectedZoneKey_) {
        const QStringList currentIds = highlightedStationIds();
        if (previousIds != currentIds)
            emit highlightChanged(!currentIds.isEmpty(), currentIds);
    }
}

QStringList ZoneStationDialog::highlightedStationIds() const {
    if (selectedZoneKey_.isEmpty()) return {};
    for (const ZoneGroup& group : visibleGroups_) {
        if (group.key != selectedZoneKey_) continue;
        QStringList ids;
        QSet<QString> seen;
        for (const ZoneStation& member : group.members) {
            if (member.nodeId.isEmpty() || seen.contains(member.nodeId)) continue;
            seen.insert(member.nodeId);
            ids.push_back(member.nodeId);
        }
        return ids;
    }
    return {};
}

void ZoneStationDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    selectedZoneKey_.clear();
    resetFilters();
    searchEdit_->setFocus(Qt::OtherFocusReason);
    searchEdit_->selectAll();
    table_->scrollToTop();
    QTimer::singleShot(0, this, [this]() { adjustSize(); });
}

void ZoneStationDialog::hideEvent(QHideEvent* event) {
    dragging_ = false;
    selectedZoneKey_.clear();
    emit highlightChanged(false, {});
    QDialog::hideEvent(event);
}

void ZoneStationDialog::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && event->pos().y() <= 48) {
        if (QWidget* child = childAt(event->pos())) {
            if (child->objectName() == QStringLiteral("zoneStationTitleClose"))
                return QDialog::mousePressEvent(event);
        }
        dragging_ = true;
        dragOffset_ = event->globalPos() - frameGeometry().topLeft();
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QDialog::mousePressEvent(event);
}

void ZoneStationDialog::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_ && (event->buttons() & Qt::LeftButton)) {
        move(event->globalPos() - dragOffset_);
        event->accept();
        return;
    }
    QDialog::mouseMoveEvent(event);
}

void ZoneStationDialog::mouseReleaseEvent(QMouseEvent* event) {
    if (dragging_) {
        dragging_ = false;
        setCursor(Qt::ArrowCursor);
        event->accept();
        return;
    }
    QDialog::mouseReleaseEvent(event);
}

bool ZoneStationDialog::eventFilter(QObject* watched, QEvent* event) {
    if (watched->objectName() == QStringLiteral("zoneStationTitleBar") ||
        watched->objectName() == QStringLiteral("zoneStationTitleBarTitle")) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto* mouseEvent = static_cast<QMouseEvent*>(event);
            if (mouseEvent->button() == Qt::LeftButton) {
                dragging_ = true;
                dragOffset_ = mouseEvent->globalPos() - frameGeometry().topLeft();
                setCursor(Qt::ClosedHandCursor);
                return true;
            }
        } else if (event->type() == QEvent::MouseMove) {
            auto* mouseEvent = static_cast<QMouseEvent*>(event);
            if (dragging_ && (mouseEvent->buttons() & Qt::LeftButton)) {
                move(mouseEvent->globalPos() - dragOffset_);
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            if (dragging_) {
                dragging_ = false;
                setCursor(Qt::ArrowCursor);
                return true;
            }
        }
    }
    return QDialog::eventFilter(watched, event);
}

void ZoneStationDialog::resetFilters() {
    searchEdit_->clear();
    typeFilter_->setCurrentIndex(0);
    subTypeFilter_->setCurrentIndex(0);
    selectedZoneKey_.clear();
    rebuildRows();
    emit highlightChanged(false, {});
}

void ZoneStationDialog::rebuildRows() {
    const QString search = searchEdit_ ? searchEdit_->text().trimmed() : QString();
    const QString type = typeFilter_ ? typeFilter_->currentData().toString() : QString();
    const QString subType = subTypeFilter_ ? subTypeFilter_->currentData().toString() : QString();
    const QString previousSelection = selectedZoneKey_;
    visibleGroups_.clear();
    for (const ZoneGroup& group : groups_) {
        if (groupMatches(group, search, type, subType)) visibleGroups_.push_back(group);
    }

    const QSignalBlocker blocker(table_);
    table_->setRowCount(visibleGroups_.size());
    int selectedRow = -1;
    for (int row = 0; row < visibleGroups_.size(); ++row) {
        const ZoneGroup& group = visibleGroups_.at(row);
        const QString subTypes = group.subTypes.isEmpty()
            ? QStringLiteral("—")
            : [&]() {
                  QStringList labels;
                  for (const QString& code : group.subTypes)
                      labels.push_back(zoneSubTypeLabel(code));
                  return labels.join(QStringLiteral("、"));
              }();
        const QStringList values = {
            displayName(group), zoneTypeLabel(group.type), subTypes
        };
        for (int column = 0; column < values.size(); ++column) {
            auto* item = new QTableWidgetItem(values.at(column));
            item->setTextAlignment(Qt::AlignCenter);
            item->setData(Qt::UserRole, group.id);
            table_->setItem(row, column, item);
        }
        table_->setRowHeight(row, 38);
        if (!previousSelection.isEmpty() && group.key == previousSelection)
            selectedRow = row;
    }

    if (selectedRow >= 0) {
        selectedZoneKey_ = previousSelection;
        table_->selectRow(selectedRow);
        table_->setCurrentCell(selectedRow, 0);
    } else {
        selectedZoneKey_.clear();
        table_->clearSelection();
        table_->setCurrentCell(-1, -1);
    }

    const bool hasStations = !groups_.isEmpty();
    const bool hasVisible = !visibleGroups_.isEmpty();
    table_->setVisible(hasVisible);
    emptyState_->setVisible(!hasVisible);
    if (!hasStations) {
        emptyState_->setText(QStringLiteral(
            "当前楼层没有区域站点\n请先在编辑器中为站点关联区域"));
    } else if (!hasVisible) {
        emptyState_->setText(QStringLiteral(
            "未找到匹配的区域\n请调整搜索关键字或筛选条件"));
    }
    if (hasVisible) {
        table_->setMinimumHeight(160);
        table_->setMaximumHeight(QWIDGETSIZE_MAX);
    } else {
        table_->setMaximumHeight(0);
        table_->setMinimumHeight(0);
        emptyState_->setMinimumHeight(160);
    }
    if (isVisible()) QTimer::singleShot(0, this, [this]() { adjustSize(); });
    updateFooter();
    if (previousSelection != selectedZoneKey_)
        emit highlightChanged(false, {});
}

void ZoneStationDialog::updateFooter() {
    const bool filtered = !searchEdit_->text().trimmed().isEmpty() ||
        !typeFilter_->currentData().toString().isEmpty() ||
        !subTypeFilter_->currentData().toString().isEmpty();
    if (filtered) {
        countLabel_->setText(QStringLiteral("筛选结果 %1 / 共 %2 个区域")
                                 .arg(visibleGroups_.size()).arg(groups_.size()));
    } else {
        countLabel_->setText(QStringLiteral("共 %1 个区域 · 当前显示 %2 个")
                                 .arg(groups_.size()).arg(visibleGroups_.size()));
    }
    const QStringList ids = highlightedStationIds();
    if (!ids.isEmpty()) {
        QString name;
        for (const ZoneGroup& group : visibleGroups_) {
            if (group.key == selectedZoneKey_) {
                name = displayName(group);
                break;
            }
        }
        statusLabel_->setText(QStringLiteral("已高亮「%1」：%2 个站点在画布上闪烁")
                                  .arg(name).arg(ids.size()));
    } else if (groups_.isEmpty()) {
        statusLabel_->setText(QStringLiteral("当前楼层没有可高亮的区域站点"));
    } else if (visibleGroups_.isEmpty()) {
        statusLabel_->setText(QStringLiteral("当前搜索/筛选无匹配，暂无高亮"));
    } else {
        statusLabel_->setText(QStringLiteral("点击区域名称高亮该区域的站点"));
    }
}

bool ZoneStationDialog::groupMatches(const ZoneGroup& group, const QString& search,
                                     const QString& typeFilter,
                                     const QString& subTypeFilter) const {
    if (!typeFilter.isEmpty() && group.type != typeFilter) return false;
    if (subTypeFilter == QStringLiteral("GENERIC")) {
        if (group.type != subTypeFilter) return false;
    } else if (!subTypeFilter.isEmpty() && !group.subTypes.contains(subTypeFilter)) {
        return false;
    }

    QStringList searchable = {group.id, group.name, group.type, zoneTypeLabel(group.type)};
    for (const QString& subType : group.subTypes) {
        searchable << subType << zoneSubTypeLabel(subType);
    }
    for (const ZoneStation& member : group.members) {
        searchable << member.nodeId << member.nodeName;
    }
    const QString searchText = searchable.join(QLatin1Char(' '));
    for (const QString& word : words(search)) {
        if (!searchText.contains(word, Qt::CaseInsensitive)) return false;
    }
    return true;
}

void ZoneStationDialog::updateSelection(int row) {
    const QString previous = selectedZoneKey_;
    selectedZoneKey_ = row >= 0 && row < visibleGroups_.size()
        ? visibleGroups_.at(row).key : QString();
    updateFooter();
    if (selectedZoneKey_ != previous) {
        const QStringList ids = highlightedStationIds();
        emit highlightChanged(!ids.isEmpty(), ids);
    }
}

QString ZoneStationDialog::zoneTypeLabel(const QString& type) {
    for (const auto& value : zoneTypes()) {
        if (value.first == type) return value.second;
    }
    return type.isEmpty() ? QStringLiteral("—") : type;
}

QString ZoneStationDialog::zoneSubTypeLabel(const QString& subType) {
    static const QMap<QString, QString> labels = {
        {QStringLiteral("ROUTE"), QStringLiteral("路线")},
        {QStringLiteral("RESTRICTED"), QStringLiteral("管制区")},
        {QStringLiteral("PUBLIC_RESTRICTED"), QStringLiteral("公共区域")},
        {QStringLiteral("WORKSPACE"), QStringLiteral("工作区域")},
        {QStringLiteral("STAGING"), QStringLiteral("暂存区")},
        {QStringLiteral("DEADLOCK_AVOID"), QStringLiteral("避让区")},
        {QStringLiteral("DANGER"), QStringLiteral("危险区域")},
        {QStringLiteral("ZONE_RESTRICTED"), QStringLiteral("关联区域")},
        {QStringLiteral("ASSOCIATED"), QStringLiteral("关联点")}
    };
    return labels.value(subType, subType);
}

QString ZoneStationDialog::displayName(const ZoneGroup& group) {
    if (!group.name.trimmed().isEmpty()) return group.name.trimmed();
    if (!group.id.trimmed().isEmpty()) return group.id.trimmed();
    return QStringLiteral("未命名区域");
}

}  // namespace forklift_nav
