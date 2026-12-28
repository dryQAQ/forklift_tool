/**
 * @file editor_search_dialog.cpp
 * @brief 编辑器搜索对话框实现
 */
#include "forklift_nav_deploy/ui/dialogs/editor_search_dialog.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"

#include <geometry_msgs/Point.h>

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QWindow>
#include <algorithm>
#include <cmath>

namespace forklift_nav {

EditorSearchDialog::EditorSearchDialog(RvizEmbedWidget* rvizWidget,
                                       const QVector<EditorSearchRecord>& records,
                                       QWidget* parent)
    : QDialog(parent),
      rvizWidget_(rvizWidget),
      searchLineEdit_(nullptr),
      searchResultList_(nullptr),
      records_(records) {
    setWindowTitle(QStringLiteral("搜索站点"));
    setModal(true);
    setMinimumWidth(360);
    setMinimumHeight(360);
    resize(360, 440);

    auto* layout = new QVBoxLayout(this);

    auto* hintLabel = new QLabel(QStringLiteral("输入站点 ID、名称或点类型进行搜索:"), this);
    hintLabel->setStyleSheet(QStringLiteral("color: #aaaaaa; font-size: 12px;"));
    layout->addWidget(hintLabel);

    searchLineEdit_ = new QLineEdit(this);
    searchLineEdit_->setPlaceholderText(QStringLiteral("例如: N012、库位01、充电点或对接点"));
    searchLineEdit_->setStyleSheet(QStringLiteral(
        "color: white; background: #383838; border: 1px solid #555; "
        "border-radius: 3px; padding: 5px; font-size: 13px;"));
    layout->addWidget(searchLineEdit_);

    searchResultList_ = new QTableWidget(0, 3, this);
    searchResultList_->setObjectName(QStringLiteral("editorSearchResultTable"));
    searchResultList_->setHorizontalHeaderLabels(
        QStringList{QStringLiteral("ID"), QStringLiteral("站点名称"), QStringLiteral("点类型")});
    searchResultList_->verticalHeader()->setVisible(false);
    searchResultList_->horizontalHeader()->setHighlightSections(false);
    searchResultList_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    // ID 与站点名称按内容自适应；点类型占满右侧剩余空间，作为填充列。
    searchResultList_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    searchResultList_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    searchResultList_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    searchResultList_->setSelectionBehavior(QAbstractItemView::SelectRows);
    searchResultList_->setSelectionMode(QAbstractItemView::SingleSelection);
    searchResultList_->setShowGrid(false);
    searchResultList_->setWordWrap(false);
    searchResultList_->setTextElideMode(Qt::ElideMiddle);
    searchResultList_->setStyleSheet(QStringLiteral(
        "QTableWidget { color: white; background: #383838; border: 1px solid #555;"
        "  font-size: 12px; gridline-color: #4a4a4a; }"
        "QHeaderView::section { color: #e5e5e5; background: #444444; padding: 6px;"
        "  border: 0; border-right: 1px solid #555; border-bottom: 1px solid #555; }"
        "QTableWidget::item { padding: 5px; }"
        "QTableWidget::item:selected { background: #505050; }"));
    layout->addWidget(searchResultList_, 1);

    auto* btnLayout = new QHBoxLayout();
    auto* closeBtn = new QPushButton(QStringLiteral("关闭"), this);
    closeBtn->setStyleSheet(QStringLiteral(
        "QPushButton { color: white; background: #505050; border: 1px solid #666; "
        "border-radius: 3px; padding: 5px 15px; font-size: 12px; }"
        "QPushButton:hover { background: #606060; }"));
    btnLayout->addStretch();
    btnLayout->addWidget(closeBtn);
    layout->addLayout(btnLayout);

    connect(searchLineEdit_, &QLineEdit::textChanged, this, &EditorSearchDialog::onSearchTextChanged);
    connect(searchResultList_, &QTableWidget::cellClicked, this,
            &EditorSearchDialog::onSearchResultClicked);
    connect(closeBtn, &QPushButton::clicked, this, &EditorSearchDialog::onClose);
    adjustWidthToContent();
}

EditorSearchDialog::~EditorSearchDialog() = default;

void EditorSearchDialog::setRecords(const QVector<EditorSearchRecord>& records) {
    records_ = records;
    performSearch(searchLineEdit_ ? searchLineEdit_->text() : QString());
}

void EditorSearchDialog::onSearchTextChanged(const QString& text) {
    performSearch(text);
}

void EditorSearchDialog::performSearch(const QString& keyword) {
    searchResultList_->clearContents();
    searchResultList_->setRowCount(0);

    QString trimmed = keyword.trimmed();
    if (trimmed.isEmpty()) return;

    int selectedRow = -1;
    for (int index = 0; index < records_.size(); ++index) {
        const EditorSearchRecord& record = records_.at(index);
        const QString pointType = record.category.isEmpty() ? QStringLiteral("普通点")
                                                             : record.category;
        if (!record.id.contains(trimmed, Qt::CaseInsensitive) &&
            !record.name.contains(trimmed, Qt::CaseInsensitive) &&
            !pointType.contains(trimmed, Qt::CaseInsensitive)) continue;

        // ID、站点名称都直接取站点属性原值，不用 ID 回填名称，也不把空值改写成符号。
        const QString idText = record.id;
        const QString nameText = record.name;
        const int row = searchResultList_->rowCount();
        searchResultList_->insertRow(row);
        auto* idItem = new QTableWidgetItem(idText);
        auto* nameItem = new QTableWidgetItem(nameText);
        auto* typeItem = new QTableWidgetItem(pointType);
        idItem->setData(Qt::UserRole, index);
        nameItem->setData(Qt::UserRole, index);
        typeItem->setData(Qt::UserRole, index);
        idItem->setToolTip(idText);
        nameItem->setToolTip(nameText);
        typeItem->setToolTip(pointType);
        searchResultList_->setItem(row, 0, idItem);
        searchResultList_->setItem(row, 1, nameItem);
        searchResultList_->setItem(row, 2, typeItem);
        if (record.id == selectedRecordId_) {
            selectedRow = row;
        }
    }
    if (selectedRow >= 0) {
        searchResultList_->selectRow(selectedRow);
        searchResultList_->scrollToItem(searchResultList_->item(selectedRow, 0));
    }
    adjustWidthToContent();
}

void EditorSearchDialog::adjustWidthToContent() {
    // 三列均为 ResizeToContents：取列内容与表头两者的较大宽度，再补上表格
    // 边框和竖向滚动条占位。提示文字/搜索框比表格更宽时也要容纳。
    QHeaderView* header = searchResultList_->horizontalHeader();
    // 「点类型」是填充列（Stretch），直接读它的 sectionSize 会把上一轮窗体宽度
    // 带回来。计算窗体宽度时临时按内容量一次，最后恢复 Stretch，让它吃掉右侧空白。
    header->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    searchResultList_->resizeColumnsToContents();
    int tableWidth = searchResultList_->frameWidth() * 2
                     + searchResultList_->verticalScrollBar()->sizeHint().width();
    for (int column = 0; column < searchResultList_->columnCount(); ++column) {
        tableWidth += std::max(header->sectionSize(column), header->sectionSizeHint(column));
    }
    header->setSectionResizeMode(2, QHeaderView::Stretch);
    const QMargins margins = layout()->contentsMargins();
    const int chrome = margins.left() + margins.right();
    // 不取 layout()->sizeHint()：Stretch 列可能把上一轮窗体宽度带进 sizeHint，
    // 导致搜索结果变短后窗体缩不回去。提示文字和搜索框在 360px 最小宽度内可容纳。
    int width = std::max(tableWidth + chrome, minimumWidth());

    QScreen* screen = nullptr;
    if (parentWidget() != nullptr && parentWidget()->windowHandle() != nullptr) {
        screen = parentWidget()->windowHandle()->screen();
    }
    if (screen == nullptr) screen = QGuiApplication::primaryScreen();
    if (screen != nullptr) {
        width = std::min(width, std::max(minimumWidth(),
                                        screen->availableGeometry().width() - 80));
    }
    resize(width, height());
}

void EditorSearchDialog::onSearchResultClicked(int row, int column) {
    Q_UNUSED(column);
    auto* item = searchResultList_->item(row, 0);
    if (!item) return;

    const int index = item->data(Qt::UserRole).toInt();
    if (index < 0 || index >= records_.size()) return;
    const EditorSearchRecord& record = records_.at(index);
    selectedRecordId_ = record.id;
    searchResultList_->selectRow(row);

    geometry_msgs::Point point;
    point.x = record.x;
    point.y = record.y;
    point.z = record.z;
    if (rvizWidget_) {
        // 搜索定位统一站到俯视正交、清除平面旋转；标尺目标主间距 80 px，
        // 2 m 的米制主刻度因此对应 40 逻辑像素/米，后续手动缩放仍不受限。
        rvizWidget_->setViewType(QStringLiteral("rviz/TopDownOrtho"));
        rvizWidget_->resetViewOrientation();
        rvizWidget_->focusOnPointAtScale(
            point, 80.0 / 2.0);
    }

    emit recordSelected(record.id, record.x, record.y, record.z, record.yawDegrees);

    hide();
}

void EditorSearchDialog::onClose() {
    hide();
}

} // namespace forklift_nav
