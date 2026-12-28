#ifndef FORKLIFT_NAV_DEPLOY_EDITOR_POINT_CLOUD_CONTROLLER_H
#define FORKLIFT_NAV_DEPLOY_EDITOR_POINT_CLOUD_CONTROLLER_H

#include <functional>

#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

class QDialog;
class QFileDialog;
class QLabel;
class QProgressBar;
class QProgressDialog;
class QPushButton;
class QWidget;

namespace forklift_nav {

class ImageExportWorker;

class EditorPointCloudController : public QObject {
public:
    using LogCallback = std::function<void(const QString&, const QString&)>;

    explicit EditorPointCloudController(QObject* parent = nullptr);
    ~EditorPointCloudController() override;

    void importPointCloud(QWidget* dialogParent, int currentFloor,
                          QString* lastDirectory, const LogCallback& log = LogCallback());
    void exportImage(QWidget* dialogParent, const LogCallback& log = LogCallback());

private:
    enum class ImportState { Idle, SelectingFiles, Loading };

    void beginLoad(const QStringList& selectedFiles);
    void connectLoadObservers();
    void disconnectLoadObservers();
    void showLoadProgress(int total);
    void finishImport(bool success, bool cancelled, const QString& message = QString());
    void resetImportState();

    ImportState importState_ = ImportState::Idle;
    QPointer<QWidget> importParent_;
    QPointer<QFileDialog> importFileDialog_;
    QPointer<QDialog> importProgressDialog_;
    QPointer<QLabel> importProgressStatus_;
    QPointer<QProgressBar> importProgressBar_;
    QPointer<QPushButton> importCancelButton_;
    QString* importLastDirectory_ = nullptr;
    LogCallback importLog_;
    QStringList importFiles_;
    QStringList importErrors_;
    int importFloor_ = 1;
    quint64 importGenerationId_ = 0;
    QMetaObject::Connection loadStartedConnection_;
    QMetaObject::Connection loadProgressConnection_;
    QMetaObject::Connection loadErrorConnection_;
    QMetaObject::Connection loadFinishedConnection_;
    QMetaObject::Connection loadBatchFinishedConnection_;
    QMetaObject::Connection loadCancelledConnection_;

    ImageExportWorker* exportWorker_ = nullptr;
    QPointer<QProgressDialog> exportProgress_;
};

}  // namespace forklift_nav

#endif
