/**
 * @file editor_search_dialog.cpp
 * @brief 编辑器搜索对话框实现
 */
#include "forklift_nav_deploy/ui/dialogs/editor_search_dialog.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"

#include <geometry_msgs/Point.h>

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QBrush>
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
    setFixedSize(350, 400);

    auto* layout = new QVBoxLayout(this);

    auto* hintLabel = new QLabel(QStringLiteral("输入节点 ID、名称或类型进行搜索:"), this);
    hintLabel->setStyleSheet(QStringLiteral("color: #aaaaaa; font-size: 12px;"));
    layout->addWidget(hintLabel);

    searchLineEdit_ = new QLineEdit(this);
    searchLineEdit_->setPlaceholderText(QStringLiteral("例如: N012、库位01 或节点名称"));
    searchLineEdit_->setStyleSheet(QStringLiteral(
        "color: white; background: #383838; border: 1px solid #555; "
        "border-radius: 3px; padding: 5px; font-size: 13px;"));
    layout->addWidget(searchLineEdit_);

    searchResultList_ = new QListWidget(this);
    searchResultList_->setStyleSheet(QStringLiteral(
        "QListWidget { color: white; background: #383838; border: 1px solid #555; font-size: 12px; }"
        "QListWidget::item { padding: 5px; }"
        "QListWidget::item:selected { background: #505050; }"));
    layout->addWidget(searchResultList_);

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
    connect(searchResultList_, &QListWidget::itemClicked, this, &EditorSearchDialog::onSearchResultClicked);
    connect(closeBtn, &QPushButton::clicked, this, &EditorSearchDialog::onClose);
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
    searchResultList_->clear();

    QString trimmed = keyword.trimmed();
    if (trimmed.isEmpty()) return;

    for (int index = 0; index < records_.size(); ++index) {
        const EditorSearchRecord& record = records_.at(index);
        if (!record.id.contains(trimmed, Qt::CaseInsensitive) &&
            !record.name.contains(trimmed, Qt::CaseInsensitive) &&
            !record.category.contains(trimmed, Qt::CaseInsensitive)) continue;

        const QString displayText = record.category.isEmpty()
            ? (record.name.isEmpty() ? QStringLiteral("节点 ID:%1").arg(record.id)
                                     : QStringLiteral("节点 ID:%1 (%2)").arg(record.id, record.name))
            : QStringLiteral("[%1] ID:%2 名称:%3").arg(record.category, record.id, record.name);

        auto* item = new QListWidgetItem(displayText, searchResultList_);
        item->setData(Qt::UserRole, index);
        if (record.id == selectedRecordId_) {
            item->setBackground(QBrush(QColor(60, 60, 60)));
        }
    }
}

void EditorSearchDialog::onSearchResultClicked(QListWidgetItem* item) {
    if (!item) return;

    const int index = item->data(Qt::UserRole).toInt();
    if (index < 0 || index >= records_.size()) return;
    const EditorSearchRecord& record = records_.at(index);
    selectedRecordId_ = record.id;

    geometry_msgs::Point point;
    point.x = record.x;
    point.y = record.y;
    point.z = record.z;
    if (rvizWidget_) {
        rvizWidget_->focusOnPoint(point);
    }

    emit recordSelected(record.id, record.x, record.y, record.z, record.yawDegrees);

    hide();
}

void EditorSearchDialog::onClose() {
    hide();
}

} // namespace forklift_nav
