/**
 * @file station_list_widget.cpp
 * @brief 站点列表组件实现
 */
#include "forklift_nav_deploy/ui/station_list_widget.h"
#include "forklift_nav_deploy/manager/map_manager.h"
#include "forklift_nav_deploy/ui/operation_command.h"
#include <QHeaderView>
#include <QMenu>
#include <algorithm>

namespace forklift_nav {

StationListWidget::StationListWidget(QWidget* parent)
    : QWidget(parent)
    , mapManager_(nullptr)
    , operationManager_(nullptr)
    , currentFilterFloor_(0)
{
    // 创建布局
    mainLayout_ = new QVBoxLayout(this);
    mainLayout_->setContentsMargins(4, 4, 4, 4);
    
    // 搜索和过滤
    searchLayout_ = new QHBoxLayout();
    searchEdit_ = new QLineEdit(this);
    searchEdit_->setPlaceholderText("搜索站点...");
    connect(searchEdit_, &QLineEdit::textChanged, this, &StationListWidget::onSearchChanged);
    searchLayout_->addWidget(searchEdit_);
    
    floorFilterCombo_ = new QComboBox(this);
    floorFilterCombo_->addItem("全部楼层", 0);
    connect(floorFilterCombo_, QOverload<const QString&>::of(&QComboBox::currentIndexChanged),
            this, &StationListWidget::onFloorFilterChanged);
    searchLayout_->addWidget(floorFilterCombo_);
    mainLayout_->addLayout(searchLayout_);
    
    // 按钮
    buttonLayout_ = new QHBoxLayout();
    addButton_ = new QPushButton("+ 添加", this);
    connect(addButton_, &QPushButton::clicked, this, &StationListWidget::onAddStationClicked);
    buttonLayout_->addWidget(addButton_);
    
    deleteButton_ = new QPushButton("删除", this);
    connect(deleteButton_, &QPushButton::clicked, this, &StationListWidget::onDeleteStationClicked);
    buttonLayout_->addWidget(deleteButton_);
    mainLayout_->addLayout(buttonLayout_);
    
    // 树形列表
    treeWidget_ = new QTreeWidget(this);
    treeWidget_->setHeaderLabel("站点列表");
    treeWidget_->setAlternatingRowColors(true);
    treeWidget_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(treeWidget_, &QTreeWidget::itemClicked, this, &StationListWidget::onItemClicked);
    connect(treeWidget_, &QTreeWidget::itemDoubleClicked, this, &StationListWidget::onItemDoubleClicked);
    mainLayout_->addWidget(treeWidget_);
}

void StationListWidget::setMapManager(MapManager* manager) {
    mapManager_ = manager;
    if (mapManager_) {
        connect(mapManager_, &MapManager::dataChanged, this, &StationListWidget::refresh);
        connect(mapManager_, &MapManager::stationAdded, this, &StationListWidget::refresh);
        connect(mapManager_, &MapManager::stationDeleted, this, &StationListWidget::removeStation);
        connect(mapManager_, &MapManager::idChanged, this, &StationListWidget::updateStationId);
    }
    refresh();
}

void StationListWidget::setOperationManager(OperationManager* manager) {
    operationManager_ = manager;
}

void StationListWidget::refresh() {
    if (!mapManager_) return;
    
    // 保存当前选中的站点
    int selectedId = -1;
    auto selectedItems = treeWidget_->selectedItems();
    if (!selectedItems.isEmpty()) {
        selectedId = selectedItems[0]->data(0, Qt::UserRole).toInt();
    }
    
    // 重建楼层过滤
    floorFilterCombo_->blockSignals(true);
    floorFilterCombo_->clear();
    floorFilterCombo_->addItem("全部楼层", 0);
    auto floorIds = mapManager_->getAllFloorIds();
    for (int floor : floorIds) {
        floorFilterCombo_->addItem(QString("楼层 %1").arg(floor), floor);
    }
    int idx = floorFilterCombo_->findData(currentFilterFloor_);
    if (idx >= 0) floorFilterCombo_->setCurrentIndex(idx);
    floorFilterCombo_->blockSignals(false);
    
    // 重建树
    treeWidget_->clear();
    buildTree();
    
    // 恢复选中
    if (selectedId >= 0) {
        auto item = findItemByStationId(selectedId);
        if (item) {
            item->setSelected(true);
        }
    }
}

void StationListWidget::buildTree() {
    if (!mapManager_) return;
    
    // 获取搜索文本
    QString searchText = searchEdit_->text().toLower();
    
    // 按楼层分组
    auto floorIds = mapManager_->getAllFloorIds();
    std::sort(floorIds.begin(), floorIds.end());
    
    for (int floor : floorIds) {
        // 过滤楼层
        if (currentFilterFloor_ != 0 && floor != currentFilterFloor_) {
            continue;
        }
        
        auto stations = mapManager_->getStationsOnFloor(floor);
        if (stations.empty()) continue;
        
        // 创建楼层节点
        auto floorItem = new QTreeWidgetItem(treeWidget_);
        floorItem->setText(0, QString("楼层 %1 (%2个站点)").arg(floor).arg(stations.size()));
        floorItem->setData(0, Qt::UserRole, -1);  // 标记为楼层节点
        floorItem->setExpanded(true);
        
        // 添加站点节点
        for (const auto& station : stations) {
            auto stationItem = new QTreeWidgetItem(floorItem);
            
            QString name = station->name.empty() ? 
                QString("站点 #%1").arg(station->id) :
                QString::fromStdString(station->name);
            
            stationItem->setText(0, name);
            stationItem->setData(0, Qt::UserRole, station->id);
            
            // 搜索过滤
            if (!searchText.isEmpty()) {
                QString itemText = stationItem->text(0).toLower();
                if (!itemText.contains(searchText)) {
                    stationItem->setHidden(true);
                }
            }
            
            // 设置图标
            if (station->charge) {
                stationItem->setIcon(0, QIcon(":/icons/charge.png"));
            } else if (station->carport) {
                stationItem->setIcon(0, QIcon(":/icons/carport.png"));
            }
        }
    }
}

void StationListWidget::updateStationId(int oldId, int newId) {
    auto item = findItemByStationId(oldId);
    if (item) {
        item->setText(0, QString("站点 #%1").arg(newId));
        item->setData(0, Qt::UserRole, newId);
    }
}

void StationListWidget::removeStation(int stationId) {
    auto item = findItemByStationId(stationId);
    if (item) {
        delete item;
    }
}

void StationListWidget::setFilterFloor(int floor) {
    currentFilterFloor_ = floor;
    refresh();
}

void StationListWidget::onItemClicked(QTreeWidgetItem* item, int column) {
    Q_UNUSED(column);
    int stationId = item->data(0, Qt::UserRole).toInt();
    if (stationId >= 0) {
        emit stationSelected(stationId);
    }
}

void StationListWidget::onItemDoubleClicked(QTreeWidgetItem* item, int column) {
    Q_UNUSED(column);
    int stationId = item->data(0, Qt::UserRole).toInt();
    if (stationId >= 0) {
        emit stationDoubleClicked(stationId);
    }
}

void StationListWidget::onAddStationClicked() {
    if (!mapManager_) return;

    // 默认添加到当前过滤的楼层
    int floor = currentFilterFloor_ == 0 ? 1 : currentFilterFloor_;

    // 使用 OperationManager 执行添加（自动记录一条日志）
    // 【重要】一次操作只记录一次日志
    if (operationManager_) {
        operationManager_->execute(
            std::make_unique<AddStationCommand>(mapManager_, floor, 0.0, 0.0));
    }

    // 通知外部选中新添加的站点
    // 注意：新站点的 ID 需要通过 stationAdded 信号获取，这里暂时使用 emit stationSelected(-1)
}

void StationListWidget::onDeleteStationClicked() {
    auto selectedItems = treeWidget_->selectedItems();
    if (selectedItems.isEmpty()) return;

    int stationId = selectedItems[0]->data(0, Qt::UserRole).toInt();
    if (stationId >= 0 && mapManager_) {
        // 使用 OperationManager 执行删除（自动记录一条日志）
        // 【重要】一次操作只记录一次日志
        if (operationManager_) {
            std::vector<int> ids = {stationId};
            operationManager_->execute(
                std::make_unique<DeleteStationsCommand>(mapManager_, ids));
        }
    }
}

void StationListWidget::onSearchChanged(const QString& text) {
    Q_UNUSED(text);
    refresh();
}

void StationListWidget::onFloorFilterChanged(const QString& text) {
    Q_UNUSED(text);
    int index = floorFilterCombo_->currentIndex();
    currentFilterFloor_ = floorFilterCombo_->itemData(index).toInt();
    refresh();
}

QTreeWidgetItem* StationListWidget::findItemByStationId(int stationId) {
    for (int i = 0; i < treeWidget_->topLevelItemCount(); ++i) {
        auto floorItem = treeWidget_->topLevelItem(i);
        for (int j = 0; j < floorItem->childCount(); ++j) {
            auto stationItem = floorItem->child(j);
            if (stationItem->data(0, Qt::UserRole).toInt() == stationId) {
                return stationItem;
            }
        }
    }
    return nullptr;
}

} // namespace forklift_nav
