#include "forklift_nav_deploy/ui/editor_point_cloud_controller.h"

#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPushButton>
#include <QVBoxLayout>

#include <ros/param.h>

#include "forklift_nav_deploy/point_cloud/point_cloud_manager.h"
#include "forklift_nav_deploy/point_cloud/point_cloud_to_image.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/ui/image_export_worker.h"
#include "forklift_nav_deploy/utils/path_utils.h"

namespace forklift_nav {

namespace {

QString configuredPointCloudDirectory() {
    std::string directory;
    ros::NodeHandle privateNh("~");
    if (privateNh.getParam("pointcloud_dir", directory)) {
        const QString configured = expandHomePath(QString::fromStdString(directory));
        if (QDir(configured).exists()) return configured;
    }
    return QDir::homePath();
}

}  // namespace

EditorPointCloudController::EditorPointCloudController(QObject* parent) : QObject(parent) {}

EditorPointCloudController::~EditorPointCloudController() {
    disconnectLoadObservers();
    if (importFileDialog_) importFileDialog_->close();
    if (importProgressDialog_) importProgressDialog_->close();
}

void EditorPointCloudController::importPointCloud(QWidget* dialogParent, int currentFloor,
                                                   QString* lastDirectory,
                                                   const LogCallback& log) {
    if (importState_ != ImportState::Idle) return;

    QString startDirectory = configuredPointCloudDirectory();
    if (lastDirectory && !lastDirectory->isEmpty() && QDir(*lastDirectory).exists())
        startDirectory = *lastDirectory;

    importState_ = ImportState::SelectingFiles;
    importParent_ = dialogParent ? dialogParent->window() : nullptr;
    importLastDirectory_ = lastDirectory;
    importLog_ = log;
    importFloor_ = currentFloor;

    importFileDialog_ = new QFileDialog(importParent_);
    importFileDialog_->setAttribute(Qt::WA_DeleteOnClose);
    importFileDialog_->setWindowTitle(QStringLiteral("选择点云文件 (PCD) 和配置 (YAML)"));
    importFileDialog_->setDirectory(startDirectory);
    importFileDialog_->setNameFilter(
        QStringLiteral("点云/配置文件 (*.pcd *.PCD *.yaml *.yml);;PCD文件 (*.pcd *.PCD);;"
                       "YAML文件 (*.yaml *.yml);;所有文件 (*)"));
    importFileDialog_->setFileMode(QFileDialog::ExistingFiles);
    importFileDialog_->setAcceptMode(QFileDialog::AcceptOpen);
    importFileDialog_->setOption(QFileDialog::DontUseNativeDialog, true);
    DialogPresenter::configure(importFileDialog_, importParent_);
    QFileDialog* const fileDialog = importFileDialog_;
    connect(fileDialog, &QFileDialog::filesSelected, this,
            [this](const QStringList& files) { beginLoad(files); });
    connect(fileDialog, &QDialog::rejected, this, [this]() {
        if (importState_ == ImportState::SelectingFiles) resetImportState();
    });
    connect(fileDialog, &QObject::destroyed, this, [this, fileDialog]() {
        if (importFileDialog_ == fileDialog) importFileDialog_.clear();
        if (importState_ == ImportState::SelectingFiles) resetImportState();
    });
    DialogPresenter::present(importFileDialog_, importParent_);
}

void EditorPointCloudController::beginLoad(const QStringList& selectedFiles) {
    if (importState_ != ImportState::SelectingFiles) return;
    if (selectedFiles.isEmpty()) {
        resetImportState();
        return;
    }
    if (importLastDirectory_) *importLastDirectory_ = QFileInfo(selectedFiles.first()).absolutePath();

    QString yamlFile;
    QStringList pcdFiles;
    for (const QString& path : selectedFiles) {
        const QFileInfo info(path);
        const QString suffix = info.suffix().toLower();
        if (suffix == QStringLiteral("yaml") || suffix == QStringLiteral("yml"))
            yamlFile = path;
        else if (suffix == QStringLiteral("pcd"))
            pcdFiles.push_back(path);
    }
    if (yamlFile.isEmpty() && pcdFiles.isEmpty()) {
        QWidget* parent = importParent_;
        resetImportState();
        QMessageBox::warning(parent, QStringLiteral("导入失败"),
                             QStringLiteral("未选择任何有效的点云文件。"));
        return;
    }

    PointCloudManager& manager = PointCloudManager::instance();
    if (manager.isLoading()) {
        QWidget* parent = importParent_;
        resetImportState();
        QMessageBox::warning(parent, QStringLiteral("导入点云"),
                             QStringLiteral("已有点云导入任务正在进行。"));
        return;
    }

    importFiles_ = selectedFiles;
    importErrors_.clear();
    importGenerationId_ = 0;
    importState_ = ImportState::Loading;
    connectLoadObservers();
    if (!yamlFile.isEmpty()) {
        manager.loadMultiplePcdAsync(yamlFile, QFileInfo(yamlFile).absolutePath());
    } else {
        manager.loadFilesAsync(pcdFiles, importFloor_);
    }
}

void EditorPointCloudController::connectLoadObservers() {
    disconnectLoadObservers();
    PointCloudManager& manager = PointCloudManager::instance();
    loadStartedConnection_ = connect(&manager, &PointCloudManager::loadStarted, this,
                                     [this](quint64 generationId, int total) {
        if (importState_ != ImportState::Loading || importGenerationId_ != 0) return;
        importGenerationId_ = generationId;
        showLoadProgress(total);
    });
    loadProgressConnection_ = connect(&manager, &PointCloudManager::loadProgress, this,
                                      [this](int current, int total) {
        if (importState_ != ImportState::Loading || importGenerationId_ == 0 ||
            !importProgressStatus_ || !importProgressBar_) {
            return;
        }
        importProgressStatus_->setText(
            QStringLiteral("正在加载: %1/%2").arg(current).arg(total));
        if (total > 0) importProgressBar_->setValue(current * 100 / total);
    });
    loadErrorConnection_ = connect(&manager, &PointCloudManager::loadError, this,
                                   [this](const QString& error) {
        if (importState_ == ImportState::Loading && !error.isEmpty()) importErrors_.push_back(error);
    });
    loadBatchFinishedConnection_ = connect(
        &manager, &PointCloudManager::loadBatchFinished, this,
        [this](quint64 generationId, bool success, int, int, const QStringList&) {
            if (importState_ != ImportState::Loading || generationId != importGenerationId_) return;
            finishImport(success, false);
        });
    loadCancelledConnection_ = connect(&manager, &PointCloudManager::loadCancelled, this,
                                       [this](quint64 generationId) {
        if (importState_ != ImportState::Loading || generationId != importGenerationId_) return;
        finishImport(false, true);
    });
    loadFinishedConnection_ = connect(&manager, &PointCloudManager::loadFinished, this,
                                      [this](bool success, const QString& message) {
        // A request that fails before the worker starts has no generation ID.
        if (importState_ == ImportState::Loading && importGenerationId_ == 0) {
            finishImport(success, false, message);
        }
    });
}

void EditorPointCloudController::disconnectLoadObservers() {
    disconnect(loadStartedConnection_);
    disconnect(loadProgressConnection_);
    disconnect(loadErrorConnection_);
    disconnect(loadFinishedConnection_);
    disconnect(loadBatchFinishedConnection_);
    disconnect(loadCancelledConnection_);
    loadStartedConnection_ = QMetaObject::Connection();
    loadProgressConnection_ = QMetaObject::Connection();
    loadErrorConnection_ = QMetaObject::Connection();
    loadFinishedConnection_ = QMetaObject::Connection();
    loadBatchFinishedConnection_ = QMetaObject::Connection();
    loadCancelledConnection_ = QMetaObject::Connection();
}

void EditorPointCloudController::showLoadProgress(int total) {
    if (importProgressDialog_) return;
    importProgressDialog_ = new QDialog(importParent_);
    importProgressDialog_->setAttribute(Qt::WA_DeleteOnClose);
    importProgressDialog_->setWindowTitle(QStringLiteral("正在加载点云..."));
    importProgressDialog_->setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
    DialogPresenter::configure(importProgressDialog_, importParent_);
    importProgressDialog_->setMinimumWidth(320);
    auto* layout = new QVBoxLayout(importProgressDialog_);
    importProgressStatus_ = new QLabel(
        QStringLiteral("正在加载: 0/%1").arg(total), importProgressDialog_);
    importProgressBar_ = new QProgressBar(importProgressDialog_);
    importCancelButton_ = new QPushButton(QStringLiteral("取消"), importProgressDialog_);
    importProgressBar_->setRange(0, 100);
    layout->addWidget(importProgressStatus_);
    layout->addWidget(importProgressBar_);
    layout->addWidget(importCancelButton_, 0, Qt::AlignRight);
    connect(importCancelButton_, &QPushButton::clicked, this, [this]() {
        if (importState_ != ImportState::Loading || !importCancelButton_) return;
        importCancelButton_->setEnabled(false);
        if (importProgressStatus_)
            importProgressStatus_->setText(QStringLiteral("正在取消点云加载..."));
        PointCloudManager::instance().cancelLoading();
    });
    QDialog* const progressDialog = importProgressDialog_;
    connect(progressDialog, &QObject::destroyed, this, [this, progressDialog]() {
        if (importProgressDialog_ != progressDialog) return;
        importProgressDialog_.clear();
        importProgressStatus_.clear();
        importProgressBar_.clear();
        importCancelButton_.clear();
    });
    DialogPresenter::present(importProgressDialog_, importParent_);
}

void EditorPointCloudController::finishImport(bool success, bool cancelled, const QString& message) {
    if (importState_ != ImportState::Loading) return;

    QWidget* parent = importParent_;
    const LogCallback log = importLog_;
    const QStringList files = importFiles_;
    QStringList messages = importErrors_;
    if (!message.isEmpty() && !messages.contains(message)) messages.push_back(message);

    if (importProgressDialog_) importProgressDialog_->close();
    disconnectLoadObservers();
    resetImportState();

    if (!cancelled && !messages.isEmpty()) {
        QMessageBox::warning(parent, QStringLiteral("导入点云"), messages.join(QStringLiteral("\n")));
    } else if (!cancelled && success && log) {
        log(QStringLiteral("导入点云"), files.join(QStringLiteral("; ")));
    }
}

void EditorPointCloudController::resetImportState() {
    disconnectLoadObservers();
    importState_ = ImportState::Idle;
    importParent_.clear();
    importLastDirectory_ = nullptr;
    importLog_ = LogCallback();
    importFiles_.clear();
    importErrors_.clear();
    importFloor_ = 1;
    importGenerationId_ = 0;
}

void EditorPointCloudController::exportImage(QWidget* dialogParent, const LogCallback& log) {
    PointCloudManager& manager = PointCloudManager::instance();
    if (!manager.hasData()) {
        QMessageBox::warning(dialogParent, QStringLiteral("导出失败"),
                             QStringLiteral("没有可导出的点云数据"));
        return;
    }
    QString filePath = DialogPresenter::saveFileName(
        dialogParent, QStringLiteral("保存点云图片"),
        QDir(configuredPointCloudDirectory()).filePath(QStringLiteral("pointcloud_export.png")),
        QStringLiteral("PNG图片 (*.png);;所有文件 (*)"));
    if (filePath.isEmpty()) return;
    if (!filePath.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)) filePath += QStringLiteral(".png");

    PointCloudToImageConfig config;
    const QString configPath = PointCloudToImage::getDefaultConfigPath();
    if (QFile::exists(configPath)) PointCloudToImage::loadConfig(configPath, config);
    const sensor_msgs::PointCloud2::Ptr cloud =
        manager.getOriginalPointCloud(PointCloudManager::kAllFloors);
    if (!cloud || cloud->width * cloud->height == 0) {
        QMessageBox::warning(dialogParent, QStringLiteral("导出失败"),
                             QStringLiteral("点云数据为空或加载失败"));
        return;
    }

    if (exportWorker_) return;
    exportProgress_ = new QProgressDialog(
        QStringLiteral("正在导出点云图片..."), QStringLiteral("取消"), 0, 100, dialogParent);
    exportProgress_->setWindowTitle(QStringLiteral("导出中"));
    exportProgress_->setMinimumDuration(0);
    DialogPresenter::present(exportProgress_, dialogParent);
    exportWorker_ = new ImageExportWorker(filePath, config, this);
    exportWorker_->setPointCloud(cloud);
    connect(exportProgress_, &QProgressDialog::canceled, exportWorker_, [this]() {
        if (exportWorker_) exportWorker_->requestInterruption();
    });
    connect(exportWorker_, &ImageExportWorker::progressUpdated, exportProgress_,
            [progress = exportProgress_](int current, int, const QString& status) {
                if (!progress) return;
                if (!status.isEmpty()) progress->setLabelText(status);
                // Modal setValue() processes events and may destroy the dialog.
                if (progress) progress->setValue(current);
            });
    connect(exportWorker_, &ImageExportWorker::exportFinished, this,
            [this, dialogParent, log](bool success, const QString& path, const QString& error) {
                if (exportProgress_) {
                    exportProgress_->close();
                    exportProgress_->deleteLater();
                    exportProgress_ = nullptr;
                }
                if (success) {
                    QMessageBox::information(dialogParent, QStringLiteral("导出成功"),
                                             QStringLiteral("图片已保存到:\n%1").arg(path));
                    if (log) log(QStringLiteral("导出点云图片"), path);
                } else {
                    QMessageBox::warning(dialogParent, QStringLiteral("导出失败"), error);
                }
                exportWorker_->deleteLater();
                exportWorker_ = nullptr;
            });
    exportProgress_->show();
    exportWorker_->start();
}

}  // namespace forklift_nav
