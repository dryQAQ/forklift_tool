/**
 * @file station_list_widget.h
 * @brief 站点列表组件
 */
#ifndef STATION_LIST_WIDGET_H
#define STATION_LIST_WIDGET_H

#include <QWidget>
#include <QTreeWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>

namespace forklift_nav {

class MapManager;
class OperationManager;

class StationListWidget : public QWidget {
    Q_OBJECT

public:
    explicit StationListWidget(QWidget* parent = nullptr);
    void setMapManager(MapManager* manager);
    void setOperationManager(OperationManager* manager);  // 设置操作管理器，用于统一日志

signals:
    void stationSelected(int stationId);
    void stationDoubleClicked(int stationId);

public slots:
    void refresh();
    void updateStationId(int oldId, int newId);
    void removeStation(int stationId);
    void setFilterFloor(int floor);

private slots:
    void onItemClicked(QTreeWidgetItem* item, int column);
    void onItemDoubleClicked(QTreeWidgetItem* item, int column);
    void onAddStationClicked();
    void onDeleteStationClicked();
    void onSearchChanged(const QString& text);
    void onFloorFilterChanged(const QString& text);

private:
    void buildTree();
    void updateItemId(QTreeWidgetItem* item, int newId);
    QTreeWidgetItem* findItemByStationId(int stationId);

    QVBoxLayout* mainLayout_;
    QHBoxLayout* searchLayout_;
    QHBoxLayout* buttonLayout_;
    QLineEdit* searchEdit_;
    QComboBox* floorFilterCombo_;
    QPushButton* addButton_;
    QPushButton* deleteButton_;
    QTreeWidget* treeWidget_;
    MapManager* mapManager_;
    OperationManager* operationManager_;  // 操作管理器，用于统一日志
    int currentFilterFloor_;
};

} // namespace forklift_nav

#endif // STATION_LIST_WIDGET_H
