#include "ant_ui/perception/perception_controller.h"
#include "ant_ui/perception/perception_page.h"
#include "ant_ui/storage/remote_fs.h"
#include "ant_ui/storage/zip_archive.h"

#include "perception_profile_fixture.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

using ant_ui::perception::PerceptionPage;

namespace
{

QPushButton* buttonWithText(PerceptionPage& page, const QString& text)
{
  for (QPushButton* button : page.findChildren<QPushButton*>())
  {
    if (button->text() == text)
    {
      return button;
    }
  }
  return nullptr;
}

bool clickBundleButton(QPushButton* button, const QString& title = {},
                       const QString& detail = {})
{
  int popupCount = 0;
  bool matched = false;
  QTimer timer;
  timer.setInterval(10);
  QObject::connect(&timer, &QTimer::timeout, [&]() {
    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
    if (box == nullptr || box->objectName() != QStringLiteral("percBundleResult"))
    {
      return;
    }
    ++popupCount;
    auto* ok = box->button(QMessageBox::Ok);
    matched = box->windowTitle() == title && box->text().contains(detail) &&
              ok != nullptr && ok->text() == QStringLiteral("确定");
    if (ok != nullptr)
    {
      ok->click();
    }
    else
    {
      box->reject();
    }
  });
  timer.start();
  button->click();
  return title.isEmpty() ? popupCount == 0 : popupCount == 1 && matched;
}

}  // namespace

int main(int argc, char** argv)
{
  QApplication application(argc, argv);
  // 使用测试专用命名空间，避免覆盖真实部署工具的 perception/lastLocal* 设置。
  application.setApplicationName(QStringLiteral("perception_file_scope_smoke"));
  application.setOrganizationName(QStringLiteral("ANT Smoke"));
  // 每次从「从未导入过」的状态开始，保证「第一次本机导入」流程可复现。
  {
    QSettings settings;
    settings.clear();
    settings.sync();
  }

  QTemporaryDir vehicleRoot(QDir::current().filePath(QStringLiteral("perc-files-smoke-XXXXXX")));
  if (!vehicleRoot.isValid())
  {
    std::fprintf(stderr, "FAIL: temporary vehicle root unavailable\n");
    return 1;
  }
  ant_ui::view::LocalFs vehicleFs(vehicleRoot.path());
  PerceptionPage page;
  page.setVehicleFileSystem(&vehicleFs);
  page.setVehicleLinkState(false);

  // 本机 perception 目录也放一份同样的 profiles 套件；通过 roots override 指向临时目录，
  // 不读写本机用户目录。
  QTemporaryDir localScope(QDir::current().filePath(QStringLiteral("perc-local-scope-XXXXXX")));
  if (!localScope.isValid())
  {
    std::fprintf(stderr, "FAIL: temporary local perception root unavailable\n");
    return 1;
  }
  const QString vehicleConfigRequest = QStringLiteral("workspace/config/perception");
  auto writeScopeFile = [](const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
  };
  auto seedScope = [&writeScopeFile](const QString& root) {
    const QString suite = QDir(root).filePath(QStringLiteral("profiles/eight_v2"));
    return QDir().mkpath(suite) &&
           QDir().mkpath(QDir(root).filePath(QStringLiteral("calibration"))) &&
           writeScopeFile(QDir(suite).filePath(QStringLiteral("profile.yaml")),
                          QByteArray(perception_fixture::kEightProfile)) &&
           writeScopeFile(QDir(suite).filePath(QStringLiteral("forklift_perception_filter.yaml")),
                          QByteArray(perception_fixture::kEightFilter)) &&
           writeScopeFile(QDir(suite).filePath(QStringLiteral("forklift_3d_protection.yaml")),
                          QByteArray(perception_fixture::kEightProtection)) &&
           writeScopeFile(
               QDir(suite).filePath(QStringLiteral("op_trajectory_evaluator_v2.yaml")),
               QByteArray(perception_fixture::kEightEvaluator)) &&
           writeScopeFile(QDir(root).filePath(QStringLiteral("calibration/sensors.yaml")),
                          QByteArray(perception_fixture::kCalibrationSensors)) &&
           writeScopeFile(QDir(root).filePath(QStringLiteral("runtime.yaml")),
                          QByteArray(perception_fixture::kRuntime));
  };
  if (!seedScope(QDir(vehicleRoot.path()).filePath(vehicleConfigRequest)) ||
      !seedScope(localScope.path()))
  {
    std::fprintf(stderr, "FAIL: could not seed perception/profiles suite files\n");
    return 1;
  }
  page.setPerceptionConfigRootsForTesting(localScope.path(), vehicleConfigRequest);

  int chooserCalls = 0;
  PerceptionPage::FileScope lastDefault = PerceptionPage::FileScope::Local;
  PerceptionPage::FileScope answer = PerceptionPage::FileScope::Vehicle;
  page.setFileLocationChooser(
      [&chooserCalls, &lastDefault, &answer](PerceptionPage::FileScope defaultScope,
                                             PerceptionPage::FileScope* chosen) {
        ++chooserCalls;
        lastDefault = defaultScope;
        *chosen = answer;
        return true;
      });

  QPushButton* training = buttonWithText(page, QStringLiteral("离线训练"));
  if (training == nullptr)
  {
    std::fprintf(stderr, "FAIL: training button not found\n");
    return 2;
  }
  QLabel* message = page.findChild<QLabel*>(QStringLiteral("percMessage"));
  training->click();
  if (page.controller()->isTraining() || chooserCalls != 1 ||
      lastDefault != PerceptionPage::FileScope::Local || message == nullptr ||
      !message->text().contains(QStringLiteral("未连接车体")))
  {
    std::fprintf(stderr, "FAIL: unavailable vehicle file source was not rejected with a notice\n");
    return 3;
  }
  page.setVehicleLinkState(true);
  training->click();
  if (!page.controller()->isTraining() ||
      page.trainingFileScope() != PerceptionPage::FileScope::Vehicle || chooserCalls != 2)
  {
    std::fprintf(stderr, "FAIL: entering training did not honor vehicle file choice\n");
    return 4;
  }
  // 套件库从车体 perception/profiles 读取，进入训练直接载入首项；属性栏控件应回填 YAML 字段。
  const ant_ui::perception::PerceptionConfig loadedFromFiles = page.controller()->draftConfig();
  bool directionWidgetPopulated = false;
  for (QComboBox* combo : page.findChildren<QComboBox*>())
  {
    if (combo != nullptr && combo->findData(QStringLiteral("front")) >= 0)
    {
      directionWidgetPopulated = true;
    }
  }
  if (loadedFromFiles.suite.id != QStringLiteral("eight") ||
      loadedFromFiles.suite.name != QStringLiteral("eight") ||
      loadedFromFiles.suite.version != 2 || loadedFromFiles.sensors.size() != 6 ||
      loadedFromFiles.directions.size() != 4 || !directionWidgetPopulated)
  {
    std::fprintf(stderr,
                 "FAIL: suite library did not populate the editor from perception/profiles YAML "
                 "(id=%s sensors=%d directions=%d)\n",
                 loadedFromFiles.suite.id.toUtf8().constData(),
                 loadedFromFiles.sensors.size(), loadedFromFiles.directions.size());
    return 4;
  }

  // 属性栏的雷达表也从套件 YAML 回填；勾选框的修改应进入草稿（随后会被保存写回 YAML）。
  QTableWidget* sensorTable = page.findChild<QTableWidget*>();
  const bool sensorTablePopulated = sensorTable != nullptr && sensorTable->rowCount() == 6;
  QCheckBox* mainFusion =
      sensorTablePopulated ? qobject_cast<QCheckBox*>(sensorTable->cellWidget(0, 2)) : nullptr;
  if (!sensorTablePopulated || mainFusion == nullptr || !mainFusion->isChecked() ||
      !mainFusion->isEnabled())
  {
    std::fprintf(stderr, "FAIL: sensor property table was not populated from filter YAML\n");
    return 5;
  }
  mainFusion->setChecked(false);
  if (page.controller()->draftConfig().sensors.isEmpty() ||
      page.controller()->draftConfig().sensors.front().id != QStringLiteral("main") ||
      page.controller()->draftConfig().sensors.front().fusionEnabled)
  {
    std::fprintf(stderr, "FAIL: toggling a sensor checkbox did not edit the file-loaded draft\n");
    return 5;
  }
  ant_ui::perception::PerceptionConfig edited = page.controller()->draftConfig();
  bool editedSensor = false;
  bool editedBox = false;
  for (ant_ui::perception::SensorSpec& sensor : edited.sensors)
  {
    if (sensor.id == QStringLiteral("main"))
    {
      sensor.fusionEnabled = false;
      editedSensor = true;
    }
  }
  for (ant_ui::perception::DirectionSpec& direction : edited.directions)
  {
    if (direction.id != QStringLiteral("front"))
    {
      continue;
    }
    for (ant_ui::perception::RegionGroupSpec& group : direction.groups)
    {
      if (!editedBox && !group.decelBoxes.isEmpty())
      {
        group.decelBoxes[0].length = 2.25;
        editedBox = true;
      }
    }
  }
  if (!editedSensor || !editedBox ||
      !page.controller()->setDraftConfig(edited) || !page.controller()->isDraftDirty())
  {
    std::fprintf(stderr, "FAIL: could not stage an edited draft for a file-backed suite\n");
    return 5;
  }

  QPushButton* save = buttonWithText(page, QStringLiteral("保存套件"));
  if (save == nullptr)
  {
    std::fprintf(stderr, "FAIL: scope-neutral training save button not found\n");
    return 5;
  }
  save->click();
  const QString vehicleSuiteDir =
      QDir(vehicleRoot.path()).filePath(vehicleConfigRequest + QStringLiteral("/profiles/eight_v2"));
  const QString savedProfileFile =
      QDir(vehicleSuiteDir).filePath(QStringLiteral("forklift_perception_filter.yaml"));
  QFile savedFilterFile(savedProfileFile);
  const bool filterReadable = savedFilterFile.open(QIODevice::ReadOnly);
  const QByteArray savedFilter = filterReadable ? savedFilterFile.readAll() : QByteArray();
  savedFilterFile.close();
  QFile savedProtectionFile(
      QDir(vehicleSuiteDir).filePath(QStringLiteral("forklift_3d_protection.yaml")));
  const bool protectionReadable = savedProtectionFile.open(QIODevice::ReadOnly);
  const QByteArray savedProtection =
      protectionReadable ? savedProtectionFile.readAll() : QByteArray();
  savedProtectionFile.close();
  if (chooserCalls != 3 ||
      !QFileInfo::exists(QDir(vehicleSuiteDir).filePath(QStringLiteral("profile.yaml"))) ||
      !QFileInfo::exists(QDir(vehicleSuiteDir).filePath(QStringLiteral("op_trajectory_evaluator_v2.yaml"))) ||
      !savedFilter.contains("fusion_enabled: false") || !savedProtection.contains("2.25") ||
      page.controller()->isDraftDirty() || message == nullptr ||
      !message->text().contains(QStringLiteral("已保存到车体 perception/profiles")))
  {
    std::fprintf(stderr,
                 "FAIL: edited property fields were not saved back to perception/profiles YAML "
                 "(chooser=%d fusion=%d length=%d message=%s)\n",
                 chooserCalls, savedFilter.contains("fusion_enabled: false") ? 1 : 0,
                 savedProtection.contains("2.25") ? 1 : 0,
                 message != nullptr ? message->text().toUtf8().constData() : "(null)");
    return 6;
  }

  answer = PerceptionPage::FileScope::Local;
  QPushButton* refresh = buttonWithText(page, QStringLiteral("刷新"));
  if (refresh == nullptr)
  {
    std::fprintf(stderr, "FAIL: refresh button not found\n");
    return 7;
  }
  refresh->click();
  if (chooserCalls != 4 || lastDefault != PerceptionPage::FileScope::Vehicle ||
      page.trainingFileScope() != PerceptionPage::FileScope::Local || message == nullptr ||
      !message->text().contains(QStringLiteral("已刷新本机 perception/profiles 套件库")))
  {
    std::fprintf(stderr, "FAIL: refresh did not honor local file choice\n");
    return 8;
  }
  if (page.controller()->draftConfig().suite.id != QStringLiteral("eight"))
  {
    std::fprintf(stderr, "FAIL: switching suite library scope should keep the current draft\n");
    return 8;
  }

  // 13. 整个 perception 配置目录的 zip 导入/导出按钮与文件位置选择。
  QPushButton* exportBundle = buttonWithText(page, QStringLiteral("导出配置包"));
  QPushButton* importBundle = buttonWithText(page, QStringLiteral("导入配置包"));
  if (exportBundle == nullptr || importBundle == nullptr)
  {
    std::fprintf(stderr, "FAIL: perception config bundle buttons not found\n");
    return 9;
  }
  const QString vehicleConfigRoot =
      QDir(vehicleRoot.path()).filePath(QStringLiteral("workspace/config/perception"));
  QDir().mkpath(QDir(vehicleConfigRoot).filePath(QStringLiteral("profiles/demo")));
  auto writeConfigFile = [](const QString& path, const QByteArray& data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
  };
  const QByteArray originalRuntime("runtime: original\n");
  const bool wroteSeed =
      writeConfigFile(QDir(vehicleConfigRoot).filePath(QStringLiteral("runtime.yaml")),
                      originalRuntime) &&
      writeConfigFile(QDir(vehicleConfigRoot).filePath(QStringLiteral("profiles/demo/config.yaml")),
                      QByteArray("name: demo\n"));
  if (!wroteSeed)
  {
    std::fprintf(stderr, "FAIL: could not seed vehicle perception config directory\n");
    return 10;
  }
  const QString bundleZipRemote = QStringLiteral("backups/perception-config.zip");
  const QString bundleZip = QDir(vehicleRoot.path()).filePath(bundleZipRemote);
  int bundlePathChooserCalls = 0;
  int bundleVehiclePathChooserCalls = 0;
  bool lastVehicleSave = false;
  page.setBundleVehiclePathChooser(
      [&bundleZipRemote, &bundleVehiclePathChooserCalls,
       &lastVehicleSave](const QString&, bool save, const QString& suggested) {
        ++bundleVehiclePathChooserCalls;
        lastVehicleSave = save;
        if (save && (!suggested.startsWith(QStringLiteral("perception-")) ||
                     !suggested.endsWith(QStringLiteral(".zip"))))
        {
          return QString();
        }
        return bundleZipRemote;
      });
  answer = PerceptionPage::FileScope::Vehicle;
  const int callsBeforeExport = chooserCalls;
  const QString exportSucceeded = QStringLiteral("感知配置包导出成功");
  const QString exportFailed = QStringLiteral("感知配置包导出失败");
  const QString importSucceeded = QStringLiteral("感知配置包导入成功");
  if (!clickBundleButton(exportBundle, exportSucceeded,
                         QStringLiteral("vehicle:/%1").arg(bundleZipRemote)))
  {
    std::fprintf(stderr, "FAIL: vehicle bundle export success popup\n");
    return 11;
  }
  QByteArray exportedZip;
  {
    QFile file(bundleZip);
    if (file.open(QIODevice::ReadOnly))
    {
      exportedZip = file.readAll();
    }
  }
  QList<ant_ui::storage::ZipEntry> exportedFiles;
  QStringList exportedDirectories;
  QString zipError;
  const bool exportedReadable =
      ant_ui::storage::readZipArchiveTree(exportedZip, &exportedFiles, &exportedDirectories,
                                           &zipError);
  bool exportedHasRuntime = false;
  bool exportedAllUnderPerception = !exportedFiles.isEmpty();
  for (const ant_ui::storage::ZipEntry& entry : exportedFiles)
  {
    exportedHasRuntime = exportedHasRuntime || entry.name == QStringLiteral("perception/runtime.yaml");
    exportedAllUnderPerception =
        exportedAllUnderPerception && entry.name.startsWith(QStringLiteral("perception/"));
  }
  if (chooserCalls != callsBeforeExport + 1 || bundlePathChooserCalls != 0 ||
      bundleVehiclePathChooserCalls != 1 || !lastVehicleSave || !exportedReadable ||
      !exportedHasRuntime || !exportedAllUnderPerception || message == nullptr ||
      !message->text().contains(QStringLiteral("已导出车体感知配置包")) ||
      !message->text().contains(QStringLiteral("vehicle:/%1").arg(bundleZipRemote)))
  {
    std::fprintf(stderr,
                 "FAIL: export button did not package the vehicle perception directory to "
                 "the vehicle file chosen by the vehicle browser (under perception/)\n");
    return 11;
  }
  if (lastDefault != PerceptionPage::FileScope::Vehicle)
  {
    std::fprintf(stderr, "FAIL: bundle export should default to the vehicle file location\n");
    return 15;
  }

  const QString directoryZip = QStringLiteral("backups/directory.zip");
  if (!QDir(vehicleRoot.path()).mkpath(directoryZip))
  {
    std::fprintf(stderr, "FAIL: could not create vehicle export failure fixture\n");
    return 36;
  }
  page.setBundleVehiclePathChooser(
      [directoryZip](const QString&, bool, const QString&) { return directoryZip; });
  if (!clickBundleButton(exportBundle, exportFailed,
                         QStringLiteral("车体保存路径是目录：vehicle:/%1").arg(directoryZip)))
  {
    std::fprintf(stderr, "FAIL: vehicle bundle export failure popup\n");
    return 36;
  }

  // 改动原目录并多放一个旧文件，导入 zip 应整目录恢复。
  writeConfigFile(QDir(vehicleConfigRoot).filePath(QStringLiteral("runtime.yaml")),
                  QByteArray("runtime: modified\n"));
  writeConfigFile(QDir(vehicleConfigRoot).filePath(QStringLiteral("stale.yaml")), QByteArray("old"));
  QString bundleError;
  if (!page.importPerceptionConfigBundle(PerceptionPage::FileScope::Vehicle, bundleZipRemote,
                                         &bundleError))
  {
    std::fprintf(stderr, "FAIL: importPerceptionConfigBundle failed: %s\n",
                 bundleError.toUtf8().constData());
    return 12;
  }
  QFile restoredRuntime(QDir(vehicleConfigRoot).filePath(QStringLiteral("runtime.yaml")));
  restoredRuntime.open(QIODevice::ReadOnly);
  const QByteArray restoredRuntimeBytes = restoredRuntime.readAll();
  restoredRuntime.close();
  if (restoredRuntimeBytes != originalRuntime ||
      QFileInfo::exists(QDir(vehicleConfigRoot).filePath(QStringLiteral("stale.yaml"))))
  {
    std::fprintf(stderr, "FAIL: imported bundle did not replace the whole directory\n");
    return 13;
  }

  // 导入按钮也走「文件位置 → 车体文件浏览器」；车体路径选择返回空时安全取消。
  page.setBundleVehiclePathChooser(
      [&bundleVehiclePathChooserCalls](const QString&, bool, const QString&) {
        ++bundleVehiclePathChooserCalls;
        return QString();
      });
  const int callsBeforeImport = chooserCalls;
  const int vehicleCallsBeforeImport = bundleVehiclePathChooserCalls;
  if (!clickBundleButton(importBundle) || chooserCalls != callsBeforeImport + 1 ||
      bundleVehiclePathChooserCalls != vehicleCallsBeforeImport + 1)
  {
    std::fprintf(stderr,
                 "FAIL: import button did not open the vehicle path chooser after choosing "
                 "the vehicle file scope\n");
    return 14;
  }

  // 车体导入也可以通过文件窗口选择文件夹（或未选中条目时导入当前文件夹）。
  // offscreen 平台下 QMessageBox 的确认框会崩溃，这一 UI 交互只在真实窗口平台跑。
  if (QGuiApplication::platformName() != QStringLiteral("offscreen"))
  {
    QTemporaryDir vehicleFolderSource(
        QDir::current().filePath(QStringLiteral("perc-vehicle-folder-XXXXXX")));
    if (!vehicleFolderSource.isValid())
    {
      std::fprintf(stderr, "FAIL: vehicle folder import temp directory unavailable\n");
      return 24;
    }
    const QString vehicleFolderRequest = QStringLiteral("backups/perception-folder-source");
    const QString vehicleFolderRoot = QDir(vehicleRoot.path()).filePath(vehicleFolderRequest);
    const QByteArray vehicleFolderRuntime("runtime: vehicle-folder\n");
    if (!QDir().mkpath(QDir(vehicleFolderRoot).filePath(QStringLiteral("profiles/vehicle-folder"))) ||
        !writeConfigFile(QDir(vehicleFolderRoot).filePath(QStringLiteral("runtime.yaml")),
                         vehicleFolderRuntime) ||
        !writeConfigFile(
            QDir(vehicleFolderRoot).filePath(QStringLiteral("profiles/vehicle-folder/config.yaml")),
            QByteArray("name: vehicle-folder\n")))
    {
      std::fprintf(stderr, "FAIL: could not seed vehicle perception config folder\n");
      return 25;
    }
    writeConfigFile(QDir(vehicleConfigRoot).filePath(QStringLiteral("runtime.yaml")),
                    QByteArray("runtime: modified before folder import\n"));
    writeConfigFile(QDir(vehicleConfigRoot).filePath(QStringLiteral("stale.yaml")),
                    QByteArray("old"));
    const int vehicleFolderCallsBefore = bundleVehiclePathChooserCalls;
    page.setBundleVehiclePathChooser(
        [&vehicleFolderRequest, &bundleVehiclePathChooserCalls](const QString&, bool,
                                                                  const QString&) {
          ++bundleVehiclePathChooserCalls;
          return vehicleFolderRequest;
        });
    bool vehicleFolderConfirmClicked = false;
    QTimer confirmTimer;
    confirmTimer.setInterval(50);
    QObject::connect(&confirmTimer, &QTimer::timeout, [&]() {
      QMessageBox* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
      if (box == nullptr)
      {
        return;
      }
      QAbstractButton* yes = box->button(QMessageBox::Yes);
      if (yes != nullptr)
      {
        vehicleFolderConfirmClicked = true;
        confirmTimer.stop();
        yes->click();
      }
    });
    confirmTimer.start();
    answer = PerceptionPage::FileScope::Vehicle;
    const bool vehicleImportResultShown =
        clickBundleButton(importBundle, importSucceeded, QStringLiteral("已导入感知配置包到车体"));
    confirmTimer.stop();
    QFile vehicleFolderRestored(QDir(vehicleConfigRoot).filePath(QStringLiteral("runtime.yaml")));
    vehicleFolderRestored.open(QIODevice::ReadOnly);
    const QByteArray vehicleFolderRestoredRuntime = vehicleFolderRestored.readAll();
    vehicleFolderRestored.close();
    if (!vehicleFolderConfirmClicked || !vehicleImportResultShown ||
        bundleVehiclePathChooserCalls != vehicleFolderCallsBefore + 1 ||
        vehicleFolderRestoredRuntime != vehicleFolderRuntime ||
        !QFileInfo::exists(
            QDir(vehicleConfigRoot).filePath(QStringLiteral("profiles/vehicle-folder/config.yaml"))) ||
        QFileInfo::exists(QDir(vehicleConfigRoot).filePath(QStringLiteral("stale.yaml"))) ||
        message == nullptr ||
        !message->text().contains(QStringLiteral("已导入感知配置包到车体")))
    {
      std::fprintf(stderr,
                   "FAIL: vehicle folder import did not replace the perception directory "
                   "(confirm=%d calls=%d runtimeOK=%d message=%s)\n",
                   vehicleFolderConfirmClicked ? 1 : 0,
                   bundleVehiclePathChooserCalls - vehicleFolderCallsBefore,
                   vehicleFolderRestoredRuntime == vehicleFolderRuntime ? 1 : 0,
                   message != nullptr ? message->text().toUtf8().constData() : "(null)");
      return 26;
    }
  }

  // 本机路径仍使用本机配置包选择器（可返回 ZIP 或文件夹），不受车体文件浏览器影响。
  page.setBundlePathChooser([&bundlePathChooserCalls](const QString&, bool, const QString&) {
    ++bundlePathChooserCalls;
    return QString();
  });
  answer = PerceptionPage::FileScope::Local;
  const int callsBeforeLocalImport = chooserCalls;
  const int vehicleCallsBeforeLocalImport = bundleVehiclePathChooserCalls;
  const int localCallsBeforeImport = bundlePathChooserCalls;
  if (!clickBundleButton(importBundle) || chooserCalls != callsBeforeLocalImport + 1 ||
      bundleVehiclePathChooserCalls != vehicleCallsBeforeLocalImport ||
      bundlePathChooserCalls != localCallsBeforeImport + 1)
  {
    std::fprintf(stderr, "FAIL: local bundle import should keep using the local zip chooser\n");
    return 16;
  }

  // 本机路径导出仍用本机 ZIP 对话框并写本机文件；不经过车体文件浏览器。
  QTemporaryDir localBundle(QDir::current().filePath(QStringLiteral("perc-local-bundle-XXXXXX")));
  if (!localBundle.isValid())
  {
    std::fprintf(stderr, "FAIL: local bundle temp directory unavailable\n");
    return 17;
  }
  const QString localConfigRoot =
      QDir(localBundle.path()).filePath(QStringLiteral("config/perception"));
  const QByteArray localRuntime("runtime: local\n");
  if (!QDir().mkpath(localConfigRoot) ||
      !writeConfigFile(QDir(localConfigRoot).filePath(QStringLiteral("runtime.yaml")), localRuntime))
  {
    std::fprintf(stderr, "FAIL: could not seed local perception config directory\n");
    return 18;
  }
  page.setPerceptionConfigRootsForTesting(localConfigRoot, QString());
  const QString localZip = QDir(localBundle.path()).filePath(QStringLiteral("perception-local.zip"));
  int localBundleChooserCalls = 0;
  page.setBundlePathChooser(
      [&localZip, &localBundleChooserCalls](const QString&, bool, const QString&) {
        ++localBundleChooserCalls;
        return localZip;
      });
  // 本机导出不再先弹目录选择框：直接读取当前本机感知配置目录，只弹 ZIP 保存框。
  int localDirectoryChooserCalls = 0;
  QString chosenLocalDirectory = localConfigRoot;
  page.setBundleLocalDirectoryChooser(
      [&chosenLocalDirectory, &localDirectoryChooserCalls](const QString&, const QString&) {
        ++localDirectoryChooserCalls;
        return chosenLocalDirectory;
      });
  answer = PerceptionPage::FileScope::Local;
  const int vehicleCallsBeforeLocalExport = bundleVehiclePathChooserCalls;
  if (!clickBundleButton(exportBundle, exportSucceeded, QDir::toNativeSeparators(localZip)))
  {
    std::fprintf(stderr, "FAIL: local bundle export success popup\n");
    return 19;
  }
  QByteArray localExportedZip;
  {
    QFile file(localZip);
    if (file.open(QIODevice::ReadOnly))
    {
      localExportedZip = file.readAll();
    }
  }
  QList<ant_ui::storage::ZipEntry> localExportedFiles;
  QStringList localExportedDirectories;
  QString localZipError;
  const bool localZipReadable = ant_ui::storage::readZipArchiveTree(
      localExportedZip, &localExportedFiles, &localExportedDirectories, &localZipError);
  bool localExportedHasRuntime = false;
  bool localExportedAllUnderPerception = !localExportedFiles.isEmpty();
  for (const ant_ui::storage::ZipEntry& entry : localExportedFiles)
  {
    localExportedHasRuntime =
        localExportedHasRuntime || entry.name == QStringLiteral("perception/runtime.yaml");
    localExportedAllUnderPerception =
        localExportedAllUnderPerception && entry.name.startsWith(QStringLiteral("perception/"));
  }
  if (localBundleChooserCalls != 1 || localDirectoryChooserCalls != 0 ||
      bundleVehiclePathChooserCalls != vehicleCallsBeforeLocalExport ||
      !localZipReadable || !localExportedHasRuntime || !localExportedAllUnderPerception ||
      message == nullptr ||
      !message->text().contains(QStringLiteral("已导出本机感知配置包")) ||
      message->text().contains(QStringLiteral("vehicle:/")))
  {
    std::fprintf(stderr,
                 "FAIL: local bundle export should save the current local perception directory "
                 "via the save dialog only (zip has a perception/ top-level folder)\n");
    return 19;
  }

  const QString unavailableZip =
      QDir(localBundle.path()).filePath(QStringLiteral("missing/perception.zip"));
  page.setBundlePathChooser(
      [unavailableZip](const QString&, bool, const QString&) { return unavailableZip; });
  if (!clickBundleButton(exportBundle, exportFailed, QStringLiteral("无法写入感知配置包")))
  {
    std::fprintf(stderr, "FAIL: local bundle export failure popup\n");
    return 37;
  }

  // 保存对话框返回空（用户取消）时不写文件，也不应弹目录选择框。
  page.setBundlePathChooser([&localBundleChooserCalls](const QString&, bool, const QString&) {
    ++localBundleChooserCalls;
    return QString();
  });
  const int localDirectoryCallsBeforeCancel = localDirectoryChooserCalls;
  const int localZipCallsBeforeCancel = localBundleChooserCalls;
  const bool localExportCancelled = clickBundleButton(exportBundle);
  QByteArray localZipAfterCancel;
  {
    QFile file(localZip);
    if (file.open(QIODevice::ReadOnly))
    {
      localZipAfterCancel = file.readAll();
    }
  }
  if (!localExportCancelled || localDirectoryChooserCalls != localDirectoryCallsBeforeCancel ||
      localBundleChooserCalls != localZipCallsBeforeCancel + 1 ||
      localZipAfterCancel != localExportedZip)
  {
    std::fprintf(stderr,
                 "FAIL: cancelled local bundle save must not write the zip or ask for a "
                 "directory\n");
    return 22;
  }
  page.setBundlePathChooser(
      [&localZip, &localBundleChooserCalls](const QString&, bool, const QString&) {
        ++localBundleChooserCalls;
        return localZip;
      });

  // 本机 ZIP 导入：不再弹确认框或目录选择框。后台把压缩包里的 perception 内容
  // 解压到压缩包同级的 perception 目录，并直接采用这个文件夹。
  page.setPerceptionConfigRootsForTesting(QString(), QString());
  const QString zipSiblingRoot =
      QDir(localBundle.path()).filePath(QStringLiteral("perception"));
  if (QFileInfo::exists(zipSiblingRoot))
  {
    std::fprintf(stderr, "FAIL: zip sibling extraction directory unexpectedly exists\n");
    return 31;
  }
  {
    QSettings settings;
    settings.setValue(QStringLiteral("perception/lastLocalImportedDirectory"), localConfigRoot);
    settings.setValue(QStringLiteral("perception/lastLocalBundleDirectory"), localConfigRoot);
  }
  const QByteArray localRootBeforeZip("runtime: current local root before zip import\n");
  writeConfigFile(QDir(localConfigRoot).filePath(QStringLiteral("runtime.yaml")),
                  localRootBeforeZip);
  const int directoryCallsBeforeZipImport = localDirectoryChooserCalls;
  const int zipCallsBeforeZipImport = localBundleChooserCalls;
  answer = PerceptionPage::FileScope::Local;
  if (!clickBundleButton(importBundle, importSucceeded, QDir::toNativeSeparators(zipSiblingRoot)))
  {
    std::fprintf(stderr, "FAIL: local zip import success popup\n");
    return 32;
  }
  QFile zipExtractedRuntimeFile(QDir(zipSiblingRoot).filePath(QStringLiteral("runtime.yaml")));
  zipExtractedRuntimeFile.open(QIODevice::ReadOnly);
  const QByteArray zipExtractedRuntime = zipExtractedRuntimeFile.readAll();
  zipExtractedRuntimeFile.close();
  QFile localRootAfterZipFile(QDir(localConfigRoot).filePath(QStringLiteral("runtime.yaml")));
  localRootAfterZipFile.open(QIODevice::ReadOnly);
  const QByteArray localRootAfterZip = localRootAfterZipFile.readAll();
  localRootAfterZipFile.close();
  if (localDirectoryChooserCalls != directoryCallsBeforeZipImport ||
      localBundleChooserCalls != zipCallsBeforeZipImport + 1 ||
      zipExtractedRuntime != localRuntime || localRootAfterZip != localRootBeforeZip ||
      QSettings().value(QStringLiteral("perception/lastLocalImportedDirectory")).toString() !=
          QDir::cleanPath(QDir::fromNativeSeparators(zipSiblingRoot)) ||
      message == nullptr ||
      !message->text().contains(QStringLiteral("已导入感知配置包到本机")))
  {
    std::fprintf(stderr,
                 "FAIL: local zip import must extract the archive perception folder next to "
                 "the zip and adopt it without touching the old local root (dirCalls=%d "
                 "zipCalls=%d zipOK=%d oldRootOK=%d message=%s)\n",
                 localDirectoryChooserCalls - directoryCallsBeforeZipImport,
                 localBundleChooserCalls - zipCallsBeforeZipImport,
                 zipExtractedRuntime == localRuntime ? 1 : 0,
                 localRootAfterZip == localRootBeforeZip ? 1 : 0,
                 message != nullptr ? message->text().toUtf8().constData() : "(null)");
    return 32;
  }

  // 再次导入同一个 ZIP：同级 perception 目录已经存在、而且是当前本机根目录。
  // 仍应原地覆盖并清掉包外旧文件；即使进程的当前目录就在目标里（Windows 下
  // rename 旧目录会失败）也必须成功，不能依赖整目录重命名。
  writeConfigFile(QDir(zipSiblingRoot).filePath(QStringLiteral("runtime.yaml")),
                  QByteArray("runtime: modified zip sibling\n"));
  writeConfigFile(QDir(zipSiblingRoot).filePath(QStringLiteral("stale.yaml")),
                  QByteArray("old"));
  QDir().mkpath(QDir(zipSiblingRoot).filePath(QStringLiteral("stale-dir/nested")));
  writeConfigFile(QDir(zipSiblingRoot).filePath(QStringLiteral("stale-dir/nested/old.yaml")),
                  QByteArray("old"));
  const int directoryCallsBeforeOverwriteZip = localDirectoryChooserCalls;
  const int zipCallsBeforeOverwriteZip = localBundleChooserCalls;
  const QString previousCurrentDirectory = QDir::currentPath();
  QDir::setCurrent(zipSiblingRoot);
  answer = PerceptionPage::FileScope::Local;
  const bool overwriteResultShown =
      clickBundleButton(importBundle, importSucceeded, QDir::toNativeSeparators(zipSiblingRoot));
  QDir::setCurrent(previousCurrentDirectory);
  QFile zipOverwriteRuntimeFile(QDir(zipSiblingRoot).filePath(QStringLiteral("runtime.yaml")));
  zipOverwriteRuntimeFile.open(QIODevice::ReadOnly);
  const QByteArray zipOverwriteRuntime = zipOverwriteRuntimeFile.readAll();
  zipOverwriteRuntimeFile.close();
  if (!overwriteResultShown || localDirectoryChooserCalls != directoryCallsBeforeOverwriteZip ||
      localBundleChooserCalls != zipCallsBeforeOverwriteZip + 1 ||
      zipOverwriteRuntime != localRuntime ||
      QFileInfo::exists(QDir(zipSiblingRoot).filePath(QStringLiteral("stale.yaml"))) ||
      QFileInfo::exists(QDir(zipSiblingRoot).filePath(QStringLiteral("stale-dir"))) ||
      message == nullptr ||
      !message->text().contains(QStringLiteral("已导入感知配置包到本机")))
  {
    std::fprintf(stderr,
                 "FAIL: re-importing a zip into its existing sibling perception directory must "
                 "overwrite in place and remove stale entries (dirCalls=%d zipCalls=%d "
                 "runtimeOK=%d staleOK=%d message=%s)\n",
                 localDirectoryChooserCalls - directoryCallsBeforeOverwriteZip,
                 localBundleChooserCalls - zipCallsBeforeOverwriteZip,
                 zipOverwriteRuntime == localRuntime ? 1 : 0,
                 !QFileInfo::exists(QDir(zipSiblingRoot).filePath(QStringLiteral("stale.yaml"))) &&
                         !QFileInfo::exists(QDir(zipSiblingRoot).filePath(QStringLiteral("stale-dir")))
                     ? 1
                     : 0,
                 message != nullptr ? message->text().toUtf8().constData() : "(null)");
    return 33;
  }

  // 直接调用本机 ZIP 导入入口也应走同一套“解压到压缩包同级 perception 再采用”的
  // 逻辑；旧的 localDirectory 目标参数对该流程不再生效。
  writeConfigFile(QDir(zipSiblingRoot).filePath(QStringLiteral("runtime.yaml")),
                  QByteArray("runtime: modified before API zip import\n"));
  writeConfigFile(QDir(localConfigRoot).filePath(QStringLiteral("runtime.yaml")),
                  localRootBeforeZip);
  QString localZipImportError;
  if (!page.importPerceptionConfigBundle(PerceptionPage::FileScope::Local, localZip,
                                         &localZipImportError, localConfigRoot) ||
      localZipImportError.size() != 0)
  {
    std::fprintf(stderr, "FAIL: local zip import API failed: %s\n",
                 localZipImportError.toUtf8().constData());
    return 34;
  }
  QFile zipApiRuntimeFile(QDir(zipSiblingRoot).filePath(QStringLiteral("runtime.yaml")));
  zipApiRuntimeFile.open(QIODevice::ReadOnly);
  const QByteArray zipApiRuntime = zipApiRuntimeFile.readAll();
  zipApiRuntimeFile.close();
  QFile localRootAfterApiZipFile(QDir(localConfigRoot).filePath(QStringLiteral("runtime.yaml")));
  localRootAfterApiZipFile.open(QIODevice::ReadOnly);
  const QByteArray localRootAfterApiZip = localRootAfterApiZipFile.readAll();
  localRootAfterApiZipFile.close();
  if (zipApiRuntime != localRuntime || localRootAfterApiZip != localRootBeforeZip ||
      QSettings().value(QStringLiteral("perception/lastLocalImportedDirectory")).toString() !=
          QDir::cleanPath(QDir::fromNativeSeparators(zipSiblingRoot)))
  {
    std::fprintf(stderr,
                 "FAIL: local zip import API must ignore localDirectory and use the zip "
                 "sibling perception folder\n");
    return 34;
  }

  // 本机选中文件夹导入：只读取、校验所选文件夹，直接把它设为当前本机感知配置
  // 目录；不替换任何原目录，也完全不碰 ~/work/workspace/config/perception。
  const QString localFolderSource =
      QDir(localBundle.path()).filePath(QStringLiteral("perception-folder-source"));
  const QByteArray localFolderRuntime("runtime: local-folder\n");
  if (!QDir().mkpath(QDir(localFolderSource).filePath(QStringLiteral("profiles/local-folder"))) ||
      !writeConfigFile(QDir(localFolderSource).filePath(QStringLiteral("runtime.yaml")),
                       localFolderRuntime) ||
      !writeConfigFile(
          QDir(localFolderSource).filePath(QStringLiteral("profiles/local-folder/config.yaml")),
          QByteArray("name: local-folder\n")))
  {
    std::fprintf(stderr, "FAIL: could not seed local perception config folder\n");
    return 34;
  }
  const QByteArray zipSiblingBeforeFolderImport("runtime: zip sibling before folder import\n");
  writeConfigFile(QDir(zipSiblingRoot).filePath(QStringLiteral("runtime.yaml")),
                  zipSiblingBeforeFolderImport);
  writeConfigFile(QDir(zipSiblingRoot).filePath(QStringLiteral("stale-keep.yaml")),
                  QByteArray("keep"));
  QString localFolderError;
  if (!page.importPerceptionConfigBundle(PerceptionPage::FileScope::Local, localFolderSource,
                                         &localFolderError))
  {
    std::fprintf(stderr, "FAIL: local folder importPerceptionConfigBundle failed: %s\n",
                 localFolderError.toUtf8().constData());
    return 34;
  }
  QFile zipSiblingAfterFolderFile(QDir(zipSiblingRoot).filePath(QStringLiteral("runtime.yaml")));
  zipSiblingAfterFolderFile.open(QIODevice::ReadOnly);
  const QByteArray zipSiblingAfterFolder = zipSiblingAfterFolderFile.readAll();
  zipSiblingAfterFolderFile.close();
  QFile localFolderAfterImport(QDir(localFolderSource).filePath(QStringLiteral("runtime.yaml")));
  localFolderAfterImport.open(QIODevice::ReadOnly);
  const QByteArray localFolderAfterImportRuntime = localFolderAfterImport.readAll();
  localFolderAfterImport.close();
  const QString expectedLocalFolderRoot =
      QDir::cleanPath(QDir::fromNativeSeparators(QFileInfo(localFolderSource).absoluteFilePath()));
  if (zipSiblingAfterFolder != zipSiblingBeforeFolderImport ||
      !QFileInfo::exists(QDir(zipSiblingRoot).filePath(QStringLiteral("stale-keep.yaml"))) ||
      localFolderAfterImportRuntime != localFolderRuntime ||
      !QFileInfo::exists(
          QDir(localFolderSource).filePath(QStringLiteral("profiles/local-folder/config.yaml"))) ||
      QSettings().value(QStringLiteral("perception/lastLocalImportedDirectory")).toString() !=
          expectedLocalFolderRoot)
  {
    std::fprintf(stderr,
                 "FAIL: local folder import must adopt the selected folder in place without "
                 "replacing the old local directory or touching its contents\n");
    return 34;
  }

  // 本机选择文件夹导入：不弹确认框、不弹目录选择框，直接把该文件夹设为当前本机
  // 感知配置目录；只读校验，不复制、不替换，也不动之前目录里的文件。
  {
    const QString localFolderUiSource =
        QDir(localBundle.path()).filePath(QStringLiteral("perception-folder-ui-source"));
    const QByteArray localFolderUiRuntime("runtime: local-folder-ui\n");
    if (!QDir().mkpath(
            QDir(localFolderUiSource).filePath(QStringLiteral("profiles/local-folder-ui"))) ||
        !writeConfigFile(QDir(localFolderUiSource).filePath(QStringLiteral("runtime.yaml")),
                         localFolderUiRuntime) ||
        !writeConfigFile(
            QDir(localFolderUiSource).filePath(
                QStringLiteral("profiles/local-folder-ui/config.yaml")),
            QByteArray("name: local-folder-ui\n")))
    {
      std::fprintf(stderr, "FAIL: could not seed UI local folder import source\n");
      return 35;
    }
    const int directoryCallsBeforeFolderImport = localDirectoryChooserCalls;
    const int sourceCallsBeforeFolderImport = localBundleChooserCalls;
    page.setBundlePathChooser(
        [&localFolderUiSource, &localBundleChooserCalls](const QString&, bool, const QString&) {
          ++localBundleChooserCalls;
          return localFolderUiSource;
        });
    answer = PerceptionPage::FileScope::Local;
    if (!clickBundleButton(importBundle, importSucceeded,
                           QDir::toNativeSeparators(localFolderUiSource)))
    {
      std::fprintf(stderr, "FAIL: local folder import success popup\n");
      return 35;
    }
    QFile uiFolderRuntimeFile(QDir(localFolderUiSource).filePath(QStringLiteral("runtime.yaml")));
    uiFolderRuntimeFile.open(QIODevice::ReadOnly);
    const QByteArray uiFolderRuntime = uiFolderRuntimeFile.readAll();
    uiFolderRuntimeFile.close();
    QFile previousRootRuntimeFile(QDir(localFolderSource).filePath(QStringLiteral("runtime.yaml")));
    previousRootRuntimeFile.open(QIODevice::ReadOnly);
    const QByteArray previousRootRuntime = previousRootRuntimeFile.readAll();
    previousRootRuntimeFile.close();
    const QString expectedUiFolderRoot =
        QDir::cleanPath(QDir::fromNativeSeparators(QFileInfo(localFolderUiSource).absoluteFilePath()));
    if (localBundleChooserCalls != sourceCallsBeforeFolderImport + 1 ||
        localDirectoryChooserCalls != directoryCallsBeforeFolderImport ||
        uiFolderRuntime != localFolderUiRuntime || previousRootRuntime != localFolderRuntime ||
        QSettings().value(QStringLiteral("perception/lastLocalImportedDirectory")).toString() !=
            expectedUiFolderRoot ||
        message == nullptr ||
        !message->text().contains(QStringLiteral("已导入感知配置包到本机")))
    {
      std::fprintf(stderr,
                   "FAIL: local folder import button must adopt the selected folder without "
                   "confirmation or replacing files (dirCalls=%d zipCalls=%d runtimeOK=%d "
                   "previousOK=%d message=%s)\n",
                   localDirectoryChooserCalls - directoryCallsBeforeFolderImport,
                   localBundleChooserCalls - sourceCallsBeforeFolderImport,
                   uiFolderRuntime == localFolderUiRuntime ? 1 : 0,
                   previousRootRuntime == localFolderRuntime ? 1 : 0,
                   message != nullptr ? message->text().toUtf8().constData() : "(null)");
      return 35;
    }
  }

  std::printf("perception_file_scope_smoke: PASS vehicleFile=%s\n",
              savedProfileFile.toUtf8().constData());
  return 0;
}
