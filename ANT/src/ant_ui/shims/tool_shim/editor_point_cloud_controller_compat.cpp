#include "forklift_nav_deploy/ui/editor_point_cloud_controller.h"

#include <iterator>
#include <utility>

#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QProgressDialog>
#include <QSettings>
#include <QStringList>
#include <QWidget>

#include "forklift_nav_deploy/point_cloud/point_cloud_manager.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"

#include "ant_ui/ui/point_cloud_export_dialog.h"
#include "ant_ui/view/point_cloud.h"
#include "ant_ui/view/point_cloud_grid_export.h"
#include "ant_ui/view/point_cloud_grid_export_worker.h"

namespace forklift_nav
{
namespace
{

/**
 * @brief 在父对象树里找画布。
 *
 * 工具的控制器在构造时自己找到 RvizEmbedWidget；替身原先的构造函数是空的，
 * 于是 canvas_ 恒为 nullptr：导入流程一路成功（日志照写"共 N 点"），
 * 却从来没把点云推给画布，界面上什么都不显示。这里补上同样的自动绑定，
 * 并在真正用到画布时再兜底找一次（画布可能晚于控制器创建）。
 */
RvizEmbedWidget* findCanvas(QObject* parent)
{
  if (parent == nullptr)
  {
    return nullptr;
  }
  if (auto* self = qobject_cast<RvizEmbedWidget*>(parent))
  {
    return self;
  }
  return parent->findChild<RvizEmbedWidget*>();
}

/** @brief 导出默认目录：上次导出 > 上次导入点云 > 上次地图目录 > 用户目录。 */
QString defaultExportDirectory()
{
  QSettings settings;
  const QStringList keys{
      QStringLiteral("deployTool/lastPointCloudExportDirectory"),
      QStringLiteral("deployTool/lastPointCloudDirectory"),
      QStringLiteral("deployTool/lastDirectory")};
  for (const QString& key : keys)
  {
    const QString value = settings.value(key).toString();
    if (!value.isEmpty() && QDir(value).exists())
    {
      return value;
    }
  }
  return QDir::homePath();
}

QString defaultExportPath(int floor)
{
  const QString floorTag = floor > 0 ? QString::number(floor) : QStringLiteral("all");
  return QDir(defaultExportDirectory())
      .filePath(QStringLiteral("pointcloud_floor%1_grid.png").arg(floorTag));
}

}  // namespace

EditorPointCloudController::EditorPointCloudController(QObject* parent) : QObject(parent)
{
  canvas_ = findCanvas(parent);
}

EditorPointCloudController::~EditorPointCloudController()
{
  if (exportProgress_ != nullptr)
  {
    exportProgress_->close();
    exportProgress_->deleteLater();
    exportProgress_ = nullptr;
  }
  // 转换没有取消接口：析构时等它跑完，避免 QThread 在运行中被销毁。
  if (exportWorker_ != nullptr)
  {
    exportWorker_->wait();
    delete exportWorker_;
    exportWorker_ = nullptr;
  }
}

void EditorPointCloudController::importPointCloud(QWidget* dialogParent, int currentFloor,
                                                 QString* lastDirectory,
                                                 const LogCallback& log)
{
  const QString start = (lastDirectory != nullptr && !lastDirectory->isEmpty())
                            ? *lastDirectory
                            : QDir::homePath();
  const QStringList files = QFileDialog::getOpenFileNames(
      dialogParent, QStringLiteral("选择点云"), start,
      QStringLiteral("点云 (*.pcd *.ply);;所有文件 (*)"));
  if (files.isEmpty())
  {
    return;
  }
  if (lastDirectory != nullptr)
  {
    *lastDirectory = QFileInfo(files.first()).absolutePath();
  }

  ant_ui::view::PointCloud merged;
  QStringList errors;
  for (const QString& path : files)
  {
    ant_ui::view::PointCloudLoadResult loaded = ant_ui::view::loadPointCloudFile(path);
    if (!loaded.ok)
    {
      errors.append(QStringLiteral("%1：%2").arg(QFileInfo(path).fileName(), loaded.error));
      continue;
    }
    // 不抽稀：原样搬进 merged。用移动迭代器，避免大点云再多一次整份拷贝。
    merged.points.insert(merged.points.end(),
                         std::make_move_iterator(loaded.cloud.points.begin()),
                         std::make_move_iterator(loaded.cloud.points.end()));
    if (log)
    {
      log(QStringLiteral("导入点云"),
          QStringLiteral("%1 · %2 点 · %3")
              .arg(QFileInfo(path).fileName())
              .arg(loaded.cloud.size())
              .arg(loaded.format));
    }
  }

  if (!errors.isEmpty())
  {
    QMessageBox::warning(dialogParent, QStringLiteral("导入点云"),
                         errors.join(QLatin1Char('\n')));
  }
  if (merged.isEmpty())
  {
    return;
  }

  // 画布可能晚于控制器创建：这里再找一次，避免"导入成功却什么都不显示"。
  if (canvas_ == nullptr)
  {
    canvas_ = findCanvas(parent());
  }
  if (canvas_ == nullptr)
  {
    QMessageBox::warning(dialogParent, QStringLiteral("导入点云"),
                         QStringLiteral("画布尚未就绪，点云没有显示出来。"));
    return;
  }
  const std::size_t originalPoints = merged.size();
  // 按**导入时所在的楼层**归属：与工具 PointCloudManager 的行为一致。
  // 画布替身按楼层分开存，因此 F1/F2 各导一份不会互相覆盖。
  canvas_->setImportedPointCloud(std::move(merged), currentFloor);
  if (log)
  {
    log(QStringLiteral("导入点云"),
        QStringLiteral("共 %1 点 → 显示 %2 点（楼层 F%3）")
            .arg(static_cast<qulonglong>(originalPoints))
            .arg(static_cast<qulonglong>(canvas_->importedPointCloudDisplayCount()))
            .arg(currentFloor));
  }
}

void EditorPointCloudController::exportImage(QWidget* dialogParent, const LogCallback& log)
{
  if (exportWorker_ != nullptr)
  {
    QMessageBox::information(dialogParent, QStringLiteral("导出点云图"),
                             QStringLiteral("正在导出点云图，请稍候。"));
    return;
  }
  if (canvas_ == nullptr)
  {
    canvas_ = findCanvas(parent());
  }
  if (canvas_ == nullptr)
  {
    QMessageBox::information(dialogParent, QStringLiteral("导出点云图"),
                             QStringLiteral("画布尚不可用。"));
    return;
  }

  const int floor = PointCloudManager::instance().currentFloor();
  ant_ui::view::PointCloud cloud;
  QString sourceLabel;
  if (!canvas_->pointCloudForExport(floor, &cloud, &sourceLabel))
  {
    QMessageBox::information(
        dialogParent, QStringLiteral("导出点云图"),
        QStringLiteral("当前楼层没有可导出的点云。\n"
                       "请先导入 PCD/PLY，或切换到有点云的楼层。"));
    return;
  }

  ant_ui::ui::PointCloudExportDialog dialog(dialogParent);
  dialog.setPointCloudSummary(floor, sourceLabel, cloud.size());
  dialog.setDefaultOutputPath(defaultExportPath(floor));
  if (dialog.exec() != QDialog::Accepted)
  {
    return;
  }

  const QString pngPath = dialog.outputPath();
  if (pngPath.isEmpty())
  {
    QMessageBox::warning(dialogParent, QStringLiteral("导出点云图"),
                         QStringLiteral("输出路径为空。"));
    return;
  }
  const ant_ui::view::PointCloudGridOptions options = dialog.options();
  const QString outputFileName = QFileInfo(pngPath).fileName();

  exportProgress_ = new QProgressDialog(
      QStringLiteral("正在生成点云栅格图（%1 点）…")
          .arg(static_cast<qulonglong>(cloud.size())),
      QString(), 0, 0, dialogParent);
  exportProgress_->setWindowTitle(QStringLiteral("导出点云图"));
  exportProgress_->setWindowModality(Qt::WindowModal);
  exportProgress_->setMinimumDuration(0);
  exportProgress_->setCancelButton(nullptr);
  exportProgress_->setAutoClose(false);
  exportProgress_->setAutoReset(false);
  exportProgress_->show();

  auto* worker = new ant_ui::view::PointCloudGridExportWorker(
      std::move(cloud), options, outputFileName);
  exportWorker_ = worker;

  const QPointer<QWidget> parentGuard(dialogParent);
  connect(worker, &ant_ui::view::PointCloudGridExportWorker::exportFinished, this,
          [this, worker, parentGuard, pngPath, log](bool ok, const QString& error) {
            if (exportProgress_ != nullptr)
            {
              exportProgress_->close();
              exportProgress_->deleteLater();
              exportProgress_ = nullptr;
            }
            if (exportWorker_ == worker)
            {
              exportWorker_ = nullptr;
            }

            const ant_ui::view::PointCloudGridResult result = worker->result();
            worker->deleteLater();

            QWidget* parent = parentGuard.data();
            if (!ok)
            {
              QMessageBox::warning(
                  parent, QStringLiteral("导出失败"),
                  error.isEmpty() ? QStringLiteral("点云转换失败") : error);
              return;
            }

            QString saveError;
            if (!ant_ui::view::savePointCloudGrid(result, pngPath, &saveError))
            {
              QMessageBox::warning(parent, QStringLiteral("导出失败"), saveError);
              return;
            }

            QSettings().setValue(
                QStringLiteral("deployTool/lastPointCloudExportDirectory"),
                QFileInfo(pngPath).absolutePath());

            const QString jsonPath =
                QFileInfo(pngPath).dir().filePath(
                    QFileInfo(pngPath).completeBaseName() + QStringLiteral(".json"));
            const ant_ui::view::PointCloudGridSummary& summary = result.summary;
            const QString message =
                QStringLiteral("PNG：%1\nJSON：%2\n尺寸：%3 × %4 px · 分辨率 %5 m/px\n"
                               "障碍像素：%6 · 地面点：%7 / 输入点：%8")
                    .arg(QDir::toNativeSeparators(pngPath),
                         QDir::toNativeSeparators(jsonPath))
                    .arg(summary.widthPx)
                    .arg(summary.heightPx)
                    .arg(summary.resolution, 0, 'g', 6)
                    .arg(static_cast<qulonglong>(summary.occupiedPixels))
                    .arg(static_cast<qulonglong>(summary.groundPoints))
                    .arg(static_cast<qulonglong>(summary.inputPoints));
            QMessageBox::information(parent, QStringLiteral("导出成功"), message);
            if (log)
            {
              log(QStringLiteral("导出点云图"),
                  QStringLiteral("%1（%2×%3 px，障碍 %4，地面 %5/%6）")
                      .arg(QDir::toNativeSeparators(pngPath))
                      .arg(summary.widthPx)
                      .arg(summary.heightPx)
                      .arg(static_cast<qulonglong>(summary.occupiedPixels))
                      .arg(static_cast<qulonglong>(summary.groundPoints))
                      .arg(static_cast<qulonglong>(summary.inputPoints)));
            }
          });
  worker->start();
}

}  // namespace forklift_nav
