/**
 * @file point_cloud_widget.h
 * @brief 点云模块UI控件 - 用于导入和管理点云
 */
#ifndef POINT_CLOUD_WIDGET_H
#define POINT_CLOUD_WIDGET_H

#include <QWidget>
#include <QListWidget>
#include <QPushButton>
#include <QCheckBox>
#include <QComboBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QGroupBox>

#include "forklift_nav_deploy/point_cloud/point_cloud_manager.h"

namespace forklift_nav {

/**
 * @brief 点云管理面板
 *
 * 提供点云列表管理功能：
 * - 显示已加载的点云列表
 * - 每个点云可单独控制显示/隐藏
 * - 楼层过滤显示控制
 */
class PointCloudWidget : public QWidget {
    Q_OBJECT

public:
    explicit PointCloudWidget(QWidget* parent = nullptr);
    ~PointCloudWidget() = default;

    void refreshList();
    PointCloudManager* getManager() { return &PointCloudManager::instance(); }

signals:
    void pointCloudImportRequested();
    void pointCloudRemoved(const QString& name);
    void visibilityChanged(const QString& name, bool visible);

public slots:
    void importPointCloudFromDirectory();
    void clearAllPointClouds();
    void toggleAllVisibility(bool visible);
    void onFloorChanged(int index);
    void onExportImage();

private slots:
    void onItemCheckStateChanged(QListWidgetItem* item);
    void onRemoveItem();
    void onSelectAll();
    void onSelectNone();

private:
    void setupUI();
    void connectSignals();

    QVBoxLayout* mainLayout_;
    QHBoxLayout* buttonLayout_;

    QListWidget* pointCloudList_;
    QPushButton* importBtn_;
    QPushButton* removeBtn_;
    QPushButton* clearAllBtn_;
    QPushButton* exportBtn_;

    QCheckBox* showAllCheck_;
    QGroupBox* floorGroup_;
    QComboBox* floorCombo_;

    QLabel* statusLabel_;
    QProgressBar* loadProgress_;
};

}  // namespace forklift_nav

#endif  // POINT_CLOUD_WIDGET_H
