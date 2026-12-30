/**
 * @file point_cloud_widget.cpp
 * @brief 点云模块UI控件实现
 */
#include "forklift_nav_deploy/point_cloud/point_cloud_widget.h"
#include "forklift_nav_deploy/point_cloud/point_cloud_to_image.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/utils/logger.h"
#include "forklift_nav_deploy/utils/path_utils.h"

#include <QFileDialog>
#include <QMessageBox>
#include <QInputDialog>
#include <QDialogButtonBox>
#include <QTimer>
#include <QDir>
#include <QFileInfo>

#include <ros/ros.h>

namespace forklift_nav {

// ==================== PointCloudWidget ====================

PointCloudWidget::PointCloudWidget(QWidget* parent)
    : QWidget(parent) {
    setupUI();
    connectSignals();
    refreshList();
}

void PointCloudWidget::setupUI() {
    mainLayout_ = new QVBoxLayout(this);
    mainLayout_->setContentsMargins(5, 5, 5, 5);

    // 标题
    QLabel* titleLabel = new QLabel(QStringLiteral("点云管理"), this);
    titleLabel->setStyleSheet("font-weight: bold; font-size: 14px; color: #e0e0e0;");
    mainLayout_->addWidget(titleLabel);

    // 按钮行
    buttonLayout_ = new QHBoxLayout();
    importBtn_ = new QPushButton(QStringLiteral("导入点云"), this);
    removeBtn_ = new QPushButton(QStringLiteral("移除"), this);
    removeBtn_->setEnabled(false);
    clearAllBtn_ = new QPushButton(QStringLiteral("清空全部"), this);
    exportBtn_ = new QPushButton(QStringLiteral("导出图片"), this);
    buttonLayout_->addWidget(importBtn_);
    buttonLayout_->addWidget(removeBtn_);
    buttonLayout_->addWidget(clearAllBtn_);
    buttonLayout_->addWidget(exportBtn_);
    buttonLayout_->addStretch();
    mainLayout_->addLayout(buttonLayout_);

    // 点云列表
    QGroupBox* listGroup = new QGroupBox(QStringLiteral("已加载点云"), this);
    QVBoxLayout* listLayout = new QVBoxLayout(listGroup);

    pointCloudList_ = new QListWidget(this);
    pointCloudList_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    pointCloudList_->setStyleSheet(
        "QListWidget { background: #404040; color: white; border: 1px solid #555; }"
        "QListWidget::item { padding: 4px; }"
        "QListWidget::item:selected { background: #0057e7; }");
    listLayout->addWidget(pointCloudList_);

    // 列表操作按钮
    QHBoxLayout* listBtnLayout = new QHBoxLayout();
    QPushButton* selectAllBtn = new QPushButton(QStringLiteral("全选"), this);
    QPushButton* selectNoneBtn = new QPushButton(QStringLiteral("取消"), this);
    listBtnLayout->addWidget(selectAllBtn);
    listBtnLayout->addWidget(selectNoneBtn);
    listBtnLayout->addStretch();
    listLayout->addLayout(listBtnLayout);

    mainLayout_->addWidget(listGroup);

    // 楼层控制
    floorGroup_ = new QGroupBox(QStringLiteral("楼层过滤"), this);
    QHBoxLayout* floorLayout = new QHBoxLayout(floorGroup_);

    floorCombo_ = new QComboBox(this);
    floorCombo_->setEditable(false);
    floorLayout->addWidget(new QLabel(QStringLiteral("显示楼层:"), this));
    floorLayout->addWidget(floorCombo_);
    floorLayout->addStretch();

    mainLayout_->addWidget(floorGroup_);

    // 全局显示控制
    showAllCheck_ = new QCheckBox(QStringLiteral("显示所有点云"), this);
    showAllCheck_->setChecked(true);
    mainLayout_->addWidget(showAllCheck_);

    // 状态栏
    statusLabel_ = new QLabel(QStringLiteral("未加载点云"), this);
    statusLabel_->setStyleSheet("color: #888; font-size: 11px;");
    mainLayout_->addWidget(statusLabel_);

    // 进度条
    loadProgress_ = new QProgressBar(this);
    loadProgress_->setVisible(false);
    loadProgress_->setStyleSheet(
        "QProgressBar { border: 1px solid #555; border-radius: 3px; text-align: center; }"
        "QProgressBar::chunk { background: #007acc; }");
    mainLayout_->addWidget(loadProgress_);

    mainLayout_->addStretch();

    // 连接列表操作按钮
    connect(selectAllBtn, &QPushButton::clicked, this, &PointCloudWidget::onSelectAll);
    connect(selectNoneBtn, &QPushButton::clicked, this, &PointCloudWidget::onSelectNone);
}

void PointCloudWidget::connectSignals() {
    PointCloudManager& manager = PointCloudManager::instance();

    connect(importBtn_, &QPushButton::clicked, this, &PointCloudWidget::importPointCloudFromDirectory);
    connect(removeBtn_, &QPushButton::clicked, this, &PointCloudWidget::onRemoveItem);
    connect(clearAllBtn_, &QPushButton::clicked, this, &PointCloudWidget::clearAllPointClouds);
    connect(exportBtn_, &QPushButton::clicked, this, &PointCloudWidget::onExportImage);
    connect(pointCloudList_, &QListWidget::itemChanged, this, &PointCloudWidget::onItemCheckStateChanged);
    connect(pointCloudList_, &QListWidget::itemSelectionChanged, this, [this]() {
        removeBtn_->setEnabled(!pointCloudList_->selectedItems().isEmpty());
    });

    connect(showAllCheck_, &QCheckBox::toggled, this, &PointCloudWidget::toggleAllVisibility);

    connect(floorCombo_, static_cast<void(QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
            this, &PointCloudWidget::onFloorChanged);

    connect(&manager, &PointCloudManager::pointCloudLoaded, this, &PointCloudWidget::refreshList);
    connect(&manager, &PointCloudManager::allPointCloudsCleared, this, &PointCloudWidget::refreshList);
    connect(&manager, &PointCloudManager::loadProgress, this, [this](int current, int total) {
        loadProgress_->setVisible(true);
        loadProgress_->setRange(0, total);
        loadProgress_->setValue(current);
        if (current >= total) {
            QTimer::singleShot(500, this, [this]() { loadProgress_->setVisible(false); });
        }
    });
    connect(&manager, &PointCloudManager::loadFinished, this, [this](bool, const QString&) {
        refreshList();
        QTimer::singleShot(500, this, [this]() { loadProgress_->setVisible(false); });
    });
}

void PointCloudWidget::refreshList() {
    PointCloudManager& manager = PointCloudManager::instance();

    pointCloudList_->blockSignals(true);
    pointCloudList_->clear();

    // 从Manager获取当前选中的楼层（而不是从已清空的floorCombo_）
    int currentFloor = manager.getCurrentFloor();

    // 更新楼层下拉框
    floorCombo_->blockSignals(true);
    floorCombo_->clear();
    std::set<int> floors;
    const auto& configs = manager.getAllConfigs();  // 获取const引用，避免重复锁
    for (const auto& pair : configs) {
        floors.insert(pair.second.floor);
    }

    // 添加"全部"选项
    floorCombo_->addItem(QStringLiteral("全部"), PointCloudManager::kAllFloors);

    int defaultIndex = 0;
    int idx = 1;
    for (int floor : floors) {
        floorCombo_->addItem(QStringLiteral("%1楼").arg(floor), floor);
        if (floor == currentFloor) {
            defaultIndex = idx;
        }
        idx++;
    }
    if (currentFloor == PointCloudManager::kAllFloors) {
        defaultIndex = 0;
    }
    floorCombo_->setCurrentIndex(defaultIndex);
    floorCombo_->blockSignals(false);

    // 根据当前选中的楼层过滤显示点云
    for (const auto& pair : configs) {
        const auto& config = pair.second;
        if (currentFloor == PointCloudManager::kAllFloors || config.floor == currentFloor) {
            QListWidgetItem* item = new QListWidgetItem(
                QStringLiteral("%1 (楼层 %2)").arg(config.name).arg(config.floor),
                pointCloudList_);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(config.visible ? Qt::Checked : Qt::Unchecked);
            item->setData(Qt::UserRole, config.name);
        }
    }

    pointCloudList_->blockSignals(false);

    // 更新状态
    int count = manager.getPointCloudCount();
    statusLabel_->setText(count > 0
        ? QStringLiteral("已加载 %1 个点云").arg(count)
        : QStringLiteral("未加载点云"));

    bool allVisible = configs.empty() || std::all_of(configs.begin(), configs.end(),
        [](const std::pair<const QString, PointCloudConfig>& pair) { return pair.second.visible; });
    showAllCheck_->setChecked(allVisible);
}

void PointCloudWidget::importPointCloudFromDirectory() {
    QString defaultDir = QDir::homePath();
    ros::NodeHandle privateNh("~");
    std::string defaultPointcloudDir;
    if (privateNh.getParam("pointcloud_dir", defaultPointcloudDir)) {
        const QString configured = expandHomePath(QString::fromStdString(defaultPointcloudDir));
        if (QDir(configured).exists()) {
            defaultDir = configured;
            LOG_INFO("PointCloudWidget: Using default pointcloud_dir: %s", defaultDir.toStdString().c_str());
        }
    }

    // 直接打开文件选择对话框，支持多选PCD和YAML文件
    QStringList selectedFiles = DialogPresenter::openFileNames(
        this,
        QStringLiteral("选择点云文件 (PCD) 和配置 (YAML)"),
        defaultDir,
        QStringLiteral("点云/配置文件 (*.pcd *.PCD *.yaml *.yml);;PCD文件 (*.pcd *.PCD);;YAML文件 (*.yaml *.yml);;所有文件 (*)"));

    if (selectedFiles.isEmpty()) {
        return;
    }

    QString yamlFile;
    QStringList pcdFiles;

    // 分类文件和目录
    QStringList pcdDirs;
    for (const QString& filePath : selectedFiles) {
        QFileInfo fileInfo(filePath);
        if (fileInfo.suffix().toLower() == "yaml" || fileInfo.suffix().toLower() == "yml") {
            yamlFile = filePath;
        } else if (fileInfo.isFile()) {
            pcdFiles.append(filePath);
        } else if (fileInfo.isDir()) {
            pcdDirs.append(filePath);
        }
    }

    // 如果选择了目录，扫描目录中的PCD文件
    for (const QString& dirPath : pcdDirs) {
        QDir dir(dirPath);
        QStringList pcdInDir = dir.entryList(QStringList() << "*.pcd" << "*.PCD", QDir::Files);
        for (const QString& pcdName : pcdInDir) {
            pcdFiles.append(dirPath + "/" + pcdName);
        }
    }

    if (pcdFiles.isEmpty() && yamlFile.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("导入失败"),
                            QStringLiteral("未选择任何有效的文件"));
        return;
    }

    PointCloudManager& manager = PointCloudManager::instance();
    if (!yamlFile.isEmpty()) {
        manager.loadMultiplePcdAsync(yamlFile, QFileInfo(yamlFile).absolutePath());
    } else {
        manager.loadFilesAsync(pcdFiles, 1);
    }
}

void PointCloudWidget::onFloorChanged(int index) {
    int floor = floorCombo_->currentData().toInt();
    LOG_INFO("PointCloudWidget: onFloorChanged - index=%d, floor=%d", index, floor);
    PointCloudManager::instance().setCurrentFloor(floor);
    refreshList();
}

void PointCloudWidget::clearAllPointClouds() {
    if (QMessageBox::question(this, QStringLiteral("确认清空"),
                            QStringLiteral("确定要清空所有已加载的点云吗？"),
                            QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
        PointCloudManager::instance().clearAll();
    }
}

void PointCloudWidget::toggleAllVisibility(bool visible) {
    PointCloudManager::instance().setAllVisible(visible);
    refreshList();
}

void PointCloudWidget::onItemCheckStateChanged(QListWidgetItem* item) {
    QString name = item->data(Qt::UserRole).toString();
    bool visible = (item->checkState() == Qt::Checked);

    PointCloudManager::instance().setPointCloudVisible(name, visible);

    emit visibilityChanged(name, visible);
    refreshList();
}

void PointCloudWidget::onRemoveItem() {
    auto selectedItems = pointCloudList_->selectedItems();
    if (selectedItems.isEmpty()) return;

    PointCloudManager& manager = PointCloudManager::instance();

    for (QListWidgetItem* item : selectedItems) {
        QString name = item->data(Qt::UserRole).toString();
        emit pointCloudRemoved(name);
    }

    refreshList();
}

void PointCloudWidget::onSelectAll() {
    for (int i = 0; i < pointCloudList_->count(); ++i) {
        pointCloudList_->item(i)->setSelected(true);
    }
}

void PointCloudWidget::onSelectNone() {
    for (int i = 0; i < pointCloudList_->count(); ++i) {
        pointCloudList_->item(i)->setSelected(false);
    }
}

void PointCloudWidget::onExportImage() {
    PointCloudManager& manager = PointCloudManager::instance();

    // 检查是否有点云数据
    if (!manager.hasData()) {
        QMessageBox::warning(this, QStringLiteral("导出失败"),
                          QStringLiteral("没有可导出的点云数据"));
        return;
    }

    // Export all visible floors independently of the current display filter.
    auto cloud = manager.getOriginalPointCloud(PointCloudManager::kAllFloors);
    if (!cloud || cloud->width * cloud->height == 0) {
        QMessageBox::warning(this, QStringLiteral("导出失败"),
                          QStringLiteral("点云数据为空"));
        return;
    }

    // 获取默认保存路径
    QString defaultDir;
    ros::NodeHandle nh("~");
    std::string defaultPointcloudDir;
    if (nh.getParam("pointcloud_dir", defaultPointcloudDir) ||
        nh.getParam("/pointcloud_dir", defaultPointcloudDir)) {
        defaultDir = expandHomePath(QString::fromStdString(defaultPointcloudDir));
    } else {
        defaultDir = "/home/ant/lrt/cursor_pro/forklift_nav_deploy_ws/src/forklift_nav_deploy/maps";
    }

    // 弹出保存对话框
    QString filePath = DialogPresenter::saveFileName(
        this,
        QStringLiteral("保存点云图片"),
        defaultDir + "/pointcloud_export.png",
        QStringLiteral("PNG图片 (*.png);;所有文件 (*)"));

    if (filePath.isEmpty()) {
        return;
    }

    // 确保有正确的扩展名
    if (!filePath.endsWith(".png", Qt::CaseInsensitive)) {
        filePath += ".png";
    }

    // 加载配置并转换
    forklift_nav::PointCloudToImageConfig config;
    QString configPath = forklift_nav::PointCloudToImage::getDefaultConfigPath();

    if (QFile::exists(configPath)) {
        if (!forklift_nav::PointCloudToImage::loadConfig(configPath, config)) {
            LOG_WARN("PointCloudWidget: Failed to load config, using defaults");
        }
    } else {
        LOG_WARN("PointCloudWidget: Config file not found at %s, using defaults",
                 configPath.toStdString().c_str());
    }

    // 转换点云为图片
    forklift_nav::PointCloudImageTransform transform;
    cv::Mat image = forklift_nav::PointCloudToImage::convert(cloud, config, transform);

    if (image.empty()) {
        QMessageBox::warning(this, QStringLiteral("导出失败"),
                          QStringLiteral("点云转换图片失败"));
        return;
    }

    // 保存图片
    if (PointCloudToImage::saveImage(image, filePath, transform)) {
        QMessageBox::information(this, QStringLiteral("导出成功"),
                              QStringLiteral("图片与转换文件已保存到:\n%1").arg(filePath));
    } else {
        QMessageBox::warning(this, QStringLiteral("导出失败"),
                          QStringLiteral("无法保存图片到:\n%1").arg(filePath));
    }
}

}  // namespace forklift_nav
