/**
 * @file path_list_widget.h
 * @brief 路线列表组件
 */
#ifndef PATH_LIST_WIDGET_H
#define PATH_LIST_WIDGET_H

#include <QWidget>
#include <QLabel>
#include <QTableWidget>
#include <QLineEdit>
#include <QComboBox>
#include <QHBoxLayout>
#include <QPushButton>

namespace forklift_nav {

class MapManager;
class OperationManager;

class PathListWidget : public QWidget {
    Q_OBJECT

public:
    explicit PathListWidget(QWidget* parent = nullptr);
    void setMapManager(MapManager* manager);
    void setOperationManager(OperationManager* manager);  // 设置操作管理器，用于统一日志

public slots:
    void refresh();
    void onFloorFilterChanged(int floor);
    void onTypeFilterChanged(int index);
    void onSearchChanged(const QString& text);

signals:
    void pathSelected(int fromId, int toId);
    void pathDoubleClicked(int fromId, int toId);

private slots:
    void onCellClicked(int row, int column);
    void onCellDoubleClicked(int row, int column);
    void onDeleteClicked();
    void onRefreshClicked();

private:
    void buildTable();

    QHBoxLayout* filterLayout_;
    QComboBox* floorFilterCombo_;
    QComboBox* typeFilterCombo_;
    QLineEdit* searchEdit_;
    QTableWidget* tableWidget_;
    QHBoxLayout* buttonLayout_;
    QPushButton* deleteButton_;
    QPushButton* refreshButton_;

    MapManager* mapManager_;
    OperationManager* operationManager_;  // 操作管理器，用于统一日志
};

} // namespace forklift_nav

#endif // PATH_LIST_WIDGET_H
