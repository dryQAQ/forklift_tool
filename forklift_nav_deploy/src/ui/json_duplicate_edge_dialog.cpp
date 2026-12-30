#include "forklift_nav_deploy/ui/json_duplicate_edge_dialog.h"

#include <QDialogButtonBox>
#include <QFont>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QVBoxLayout>

namespace forklift_nav {

JsonDuplicateEdgeDialog::JsonDuplicateEdgeDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("删除重复路径"));
    auto* layout = new QVBoxLayout(this);

    summary_ = new QLabel(this);
    summary_->setWordWrap(true);
    layout->addWidget(summary_);

    auto* hint = new QLabel(
        QStringLiteral("重复路径在画布上完全重叠，请按路径 ID 判断保留哪一条。"
                       "勾选后删除，删除可通过撤销恢复。"),
        this);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    list_ = new QListWidget(this);
    list_->setSelectionMode(QAbstractItemView::NoSelection);
    list_->setMinimumSize(640, 300);
    layout->addWidget(list_, 1);

    auto* buttons = new QDialogButtonBox(this);
    deleteButton_ = buttons->addButton(QStringLiteral("删除勾选路径"),
                                       QDialogButtonBox::AcceptRole);
    QPushButton* closeButton = buttons->addButton(QStringLiteral("关闭"),
                                                  QDialogButtonBox::RejectRole);
    deleteButton_->setEnabled(false);
    layout->addWidget(buttons);

    connect(list_, &QListWidget::itemChanged, this,
            [this](QListWidgetItem*) { updateDeleteButton(); });
    connect(deleteButton_, &QPushButton::clicked, this,
            [this]() { emit deleteRequested(checkedIndices()); });
    connect(closeButton, &QPushButton::clicked, this, &QDialog::reject);
}

void JsonDuplicateEdgeDialog::setSummary(const QString& text) {
    if (summary_) summary_->setText(text);
}

void JsonDuplicateEdgeDialog::setGroups(const QVector<JsonDuplicateEdgeGroup>& groups) {
    if (!list_) return;
    list_->clear();
    for (const JsonDuplicateEdgeGroup& group : groups) {
        auto* headerItem = new QListWidgetItem(group.title, list_);
        headerItem->setFlags(Qt::NoItemFlags);
        QFont headerFont = headerItem->font();
        headerFont.setBold(true);
        headerItem->setFont(headerFont);
        for (const JsonDuplicateEdgeEntry& entry : group.entries) {
            auto* item = new QListWidgetItem(entry.label, list_);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Unchecked);
            item->setData(Qt::UserRole, entry.index);
        }
    }
    updateDeleteButton();
}

QVector<int> JsonDuplicateEdgeDialog::checkedIndices() const {
    QVector<int> indices;
    if (!list_) return indices;
    for (int row = 0; row < list_->count(); ++row) {
        QListWidgetItem* item = list_->item(row);
        if (!item->data(Qt::UserRole).isValid()) continue;
        if (item->checkState() == Qt::Checked)
            indices.push_back(item->data(Qt::UserRole).toInt());
    }
    return indices;
}

void JsonDuplicateEdgeDialog::updateDeleteButton() {
    if (deleteButton_) deleteButton_->setEnabled(!checkedIndices().isEmpty());
}

}  // namespace forklift_nav
