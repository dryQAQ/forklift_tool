/**
 * @file path_list_widget.cpp
 * @brief 路线列表组件实现
 */
#include "forklift_nav_deploy/ui/path_list_widget.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/ui/operation_command.h"
#include "forklift_nav_deploy/core/enums.h"
#include <QVBoxLayout>
#include <QHeaderView>
#include <QDebug>

namespace forklift_nav {

PathListWidget::PathListWidget(QWidget* parent)
    : QWidget(parent)
    , mapManager_(nullptr)
    , operationManager_(nullptr)
{
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(4, 4, 4, 4);
    
    // 过滤器
    filterLayout_ = new QHBoxLayout();
    
    floorFilterCombo_ = new QComboBox(this);
    floorFilterCombo_->addItem("全部楼层", 0);
    connect(floorFilterCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PathListWidget::onFloorFilterChanged);
    filterLayout_->addWidget(new QLabel("楼层:", this));
    filterLayout_->addWidget(floorFilterCombo_);
    
    typeFilterCombo_ = new QComboBox(this);
    typeFilterCombo_->addItem("全部类型", -1);
    typeFilterCombo_->addItem("正常", 0);
    typeFilterCombo_->addItem("不避让", 1);
    typeFilterCombo_->addItem("倒车", 2);
    typeFilterCombo_->addItem("坡道", 4);
    connect(typeFilterCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PathListWidget::onTypeFilterChanged);
    filterLayout_->addWidget(new QLabel("类型:", this));
    filterLayout_->addWidget(typeFilterCombo_);
    
    searchEdit_ = new QLineEdit(this);
    searchEdit_->setPlaceholderText("搜索...");
    connect(searchEdit_, &QLineEdit::textChanged, this, &PathListWidget::onSearchChanged);
    filterLayout_->addWidget(searchEdit_);
    
    mainLayout->addLayout(filterLayout_);
    
    // 表格
    tableWidget_ = new QTableWidget(this);
    tableWidget_->setColumnCount(5);
    tableWidget_->setHorizontalHeaderLabels({"ID", "起点", "终点", "类型", "限速(km/h)"});
    tableWidget_->setSelectionBehavior(QAbstractItemView::SelectRows);
    tableWidget_->setAlternatingRowColors(true);
    tableWidget_->horizontalHeader()->setStretchLastSection(true);
    connect(tableWidget_, &QTableWidget::cellClicked, this, &PathListWidget::onCellClicked);
    connect(tableWidget_, &QTableWidget::cellDoubleClicked, this, &PathListWidget::onCellDoubleClicked);
    mainLayout->addWidget(tableWidget_);
    
    // 按钮
    buttonLayout_ = new QHBoxLayout();
    refreshButton_ = new QPushButton("刷新", this);
    connect(refreshButton_, &QPushButton::clicked, this, &PathListWidget::onRefreshClicked);
    buttonLayout_->addWidget(refreshButton_);
    
    deleteButton_ = new QPushButton("删除", this);
    connect(deleteButton_, &QPushButton::clicked, this, &PathListWidget::onDeleteClicked);
    buttonLayout_->addWidget(deleteButton_);
    
    buttonLayout_->addStretch();
    mainLayout->addLayout(buttonLayout_);
}

void PathListWidget::setMapManager(MapManager* manager) {
    mapManager_ = manager;
    if (mapManager_) {
        connect(mapManager_, &MapManager::dataChanged, this, &PathListWidget::refresh);
    }
    refresh();
}

void PathListWidget::setOperationManager(OperationManager* manager) {
    operationManager_ = manager;
}

void PathListWidget::refresh() {
    if (!mapManager_) return;
    
    // 更新楼层过滤
    const int previousFloor = floorFilterCombo_->currentData().toInt();
    floorFilterCombo_->blockSignals(true);
    floorFilterCombo_->clear();
    floorFilterCombo_->addItem("全部楼层", 0);
    auto floorIds = mapManager_->getAllFloorIds();
    for (int floor : floorIds) {
        floorFilterCombo_->addItem(QString("楼层 %1").arg(floor), floor);
    }
    const int floorIndex = floorFilterCombo_->findData(previousFloor);
    if (floorIndex >= 0) floorFilterCombo_->setCurrentIndex(floorIndex);
    floorFilterCombo_->blockSignals(false);
    
    buildTable();
}

void PathListWidget::onFloorFilterChanged(int index) {
    Q_UNUSED(index);
    buildTable();
}

void PathListWidget::onTypeFilterChanged(int index) {
    Q_UNUSED(index);
    buildTable();
}

void PathListWidget::onSearchChanged(const QString& text) {
    Q_UNUSED(text);
    buildTable();
}

void PathListWidget::buildTable() {
    tableWidget_->setRowCount(0);
    
    if (!mapManager_) return;
    
    int floorFilter = floorFilterCombo_->currentData().toInt();
    int typeFilter = typeFilterCombo_->currentData().toInt();
    QString searchText = searchEdit_->text().toLower();
    
    int row = 0;
    auto data = mapManager_->getData();
    if (!data) return;
    
    for (const auto& station : data->stations) {
        // 楼层过滤
        if (floorFilter != 0 && station.floor != floorFilter) continue;
        
        for (const auto& path : station.outgoingPaths) {
            // 类型过滤
            if (typeFilter >= 0 && static_cast<int>(path.type) != typeFilter) continue;
            
            // 搜索过滤
            if (!searchText.isEmpty()) {
                QStringList items = {
                    QString::number(row),
                    QString::number(station.id),
                    QString::number(path.toStationId),
                    QString::fromStdString(EnumHelper::pathTypeToString(path.type))
                };
                
                bool match = false;
                for (const QString& item : items) {
                    if (item.toLower().contains(searchText)) {
                        match = true;
                        break;
                    }
                }
                if (!match) continue;
            }
            
            tableWidget_->insertRow(row);
            tableWidget_->setItem(row, 0, new QTableWidgetItem(QString::number(row)));
            tableWidget_->setItem(row, 1, new QTableWidgetItem(QString::number(station.id)));
            tableWidget_->setItem(row, 2, new QTableWidgetItem(QString::number(path.toStationId)));
            tableWidget_->setItem(row, 3, new QTableWidgetItem(QString::fromStdString(EnumHelper::pathTypeToString(path.type))));
            tableWidget_->setItem(row, 4, new QTableWidgetItem(QString::number(path.speed, 'f', 1)));
            
            row++;
        }
    }
}

void PathListWidget::onCellClicked(int row, int column) {
    Q_UNUSED(column);
    int fromId = tableWidget_->item(row, 1)->text().toInt();
    int toId = tableWidget_->item(row, 2)->text().toInt();
    emit pathSelected(fromId, toId);
}

void PathListWidget::onCellDoubleClicked(int row, int column) {
    Q_UNUSED(column);
    int fromId = tableWidget_->item(row, 1)->text().toInt();
    int toId = tableWidget_->item(row, 2)->text().toInt();
    emit pathDoubleClicked(fromId, toId);
}

void PathListWidget::onDeleteClicked() {
    auto selectedRows = tableWidget_->selectionModel()->selectedRows();
    if (selectedRows.isEmpty()) return;

    // 收集所有选中的路径
    std::vector<std::pair<int, int>> pathsToDelete;
    for (const auto& rowIndex : selectedRows) {
        int row = rowIndex.row();
        int fromId = tableWidget_->item(row, 1)->text().toInt();
        int toId = tableWidget_->item(row, 2)->text().toInt();
        pathsToDelete.push_back(std::make_pair(fromId, toId));
    }

    // 使用 OperationManager 执行删除（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_ && !pathsToDelete.empty()) {
        operationManager_->execute(
            std::make_unique<DeletePathsCommand>(mapManager_, pathsToDelete));
    }
}

void PathListWidget::onRefreshClicked() {
    refresh();
}

} // namespace forklift_nav
