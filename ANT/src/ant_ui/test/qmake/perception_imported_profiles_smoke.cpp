#include "ant_ui/perception/perception_page.h"
#include "ant_ui/storage/remote_fs.h"

#include "perception_profile_fixture.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTemporaryDir>

#include <cstdio>

using ant_ui::perception::PerceptionPage;

namespace
{

bool writeFile(const QString& path, const QByteArray& bytes)
{
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

bool seedFullEightSuite(const QString& perceptionRoot)
{
  const QString suite = QDir(perceptionRoot).filePath(QStringLiteral("profiles/eight_v2"));
  return QDir().mkpath(suite) &&
         QDir().mkpath(QDir(perceptionRoot).filePath(QStringLiteral("calibration"))) &&
         writeFile(QDir(suite).filePath(QStringLiteral("profile.yaml")),
                   perception_fixture::kEightProfile) &&
         writeFile(QDir(suite).filePath(QStringLiteral("forklift_perception_filter.yaml")),
                   perception_fixture::kEightFilter) &&
         writeFile(QDir(suite).filePath(QStringLiteral("forklift_3d_protection.yaml")),
                   perception_fixture::kEightProtection) &&
         writeFile(QDir(suite).filePath(QStringLiteral("op_trajectory_evaluator_v2.yaml")),
                   perception_fixture::kEightEvaluator) &&
         writeFile(QDir(perceptionRoot).filePath(QStringLiteral("calibration/sensors.yaml")),
                   perception_fixture::kCalibrationSensors) &&
         writeFile(QDir(perceptionRoot).filePath(QStringLiteral("runtime.yaml")),
                   perception_fixture::kRuntime);
}

bool seedRainOnlyPackage(const QString& perceptionRoot)
{
  const QString suite = QDir(perceptionRoot).filePath(QStringLiteral("profiles/special_rain_v2"));
  const QByteArray profile = QByteArrayLiteral(
      "schema_version: 2\nprofile_id: special_rain\nversion: 2\ndisplay_name: 大雨过滤\n"
      "suite_kind: rain\nstatus: approved\n");
  const QByteArray filter = QByteArrayLiteral(
      "schema_version: 2\nprofile_id: special_rain\nversion: 2\n"
      "multiline:\n  main:\n    pipeline:\n      rain:\n        enabled: true\n");
  return QDir().mkpath(suite) &&
         QDir().mkpath(QDir(perceptionRoot).filePath(QStringLiteral("calibration"))) &&
         writeFile(QDir(suite).filePath(QStringLiteral("profile.yaml")), profile) &&
         writeFile(QDir(suite).filePath(QStringLiteral("forklift_perception_filter.yaml")), filter) &&
         writeFile(QDir(perceptionRoot).filePath(QStringLiteral("calibration/sensors.yaml")),
                   perception_fixture::kCalibrationSensors) &&
         writeFile(QDir(perceptionRoot).filePath(QStringLiteral("runtime.yaml")),
                   perception_fixture::kRuntime);
}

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

int suiteItemCount(const PerceptionPage& page)
{
  const QListWidget* list = page.findChild<QListWidget*>(QStringLiteral("suiteList"));
  if (list == nullptr)
  {
    return -1;
  }
  int count = 0;
  for (int i = 0; i < list->count(); ++i)
  {
    if (!list->item(i)->data(Qt::UserRole).toString().isEmpty())
    {
      ++count;
    }
  }
  return count;
}

QString suiteListText(const PerceptionPage& page)
{
  const QListWidget* list = page.findChild<QListWidget*>(QStringLiteral("suiteList"));
  if (list == nullptr)
  {
    return QString();
  }
  QStringList rows;
  for (int i = 0; i < list->count(); ++i)
  {
    rows.append(list->item(i)->text());
  }
  return rows.join(QStringLiteral("\n"));
}

}  // namespace

int main(int argc, char** argv)
{
  QApplication application(argc, argv);
  // 独立于真实部署工具 QSettings，测试不会改动用户上次导入目录。
  application.setOrganizationName(QStringLiteral("ANT Smoke"));
  application.setApplicationName(QStringLiteral("perception_imported_profiles_smoke"));

  QTemporaryDir temporary(QDir::current().filePath(QStringLiteral("perc-imported-smoke-XXXXXX")));
  if (!temporary.isValid())
  {
    std::fprintf(stderr, "FAIL: temporary directory unavailable\n");
    return 1;
  }
  const QString defaultLocalRoot =
      QDir(temporary.path()).filePath(QStringLiteral("default-local-perception"));
  const QString importedRoot =
      QDir(temporary.path()).filePath(QStringLiteral("portable-config/perception"));
  const QString secondImportedRoot =
      QDir(temporary.path()).filePath(QStringLiteral("second-import-target"));
  const QString secondSource =
      QDir(temporary.path()).filePath(QStringLiteral("rain-source/perception"));
  if (!QDir().mkpath(defaultLocalRoot) || !QDir().mkpath(secondImportedRoot) ||
      !seedFullEightSuite(importedRoot) || !seedRainOnlyPackage(secondSource))
  {
    std::fprintf(stderr, "FAIL: could not seed imported perception packages\n");
    return 1;
  }

  QSettings settings;
  settings.clear();
  // 模拟升级前的用户状态：只有旧版本记住的导入目标 lastLocalBundleDirectory，
  // 还没有新的 lastLocalImportedDirectory。重启后本机套件库仍应读到已导入配置包。
  settings.setValue(QStringLiteral("perception/lastLocalBundleDirectory"), importedRoot);
  settings.sync();

  PerceptionPage page;
  page.setPerceptionConfigRootsForTesting(QString(), QStringLiteral("workspace/config/perception"));
  page.setLocalPerceptionConfigPath(QDir(defaultLocalRoot).filePath(QStringLiteral("runtime.yaml")));
  page.setFileLocationChooser([](PerceptionPage::FileScope, PerceptionPage::FileScope* chosen) {
    *chosen = PerceptionPage::FileScope::Local;
    return true;
  });

  QPushButton* training = buttonWithText(page, QStringLiteral("离线训练"));
  if (training == nullptr)
  {
    std::fprintf(stderr, "FAIL: training button not found\n");
    return 2;
  }
  training->click();
  if (!page.controller()->isTraining() ||
      page.controller()->draftConfig().suite.id != QStringLiteral("eight") ||
      page.controller()->draftConfig().suite.name != QStringLiteral("eight") ||
      page.controller()->draftConfig().sensors.size() != 6 ||
      page.controller()->draftConfig().directions.size() != 4 || suiteItemCount(page) != 1 ||
      !suiteListText(page).contains(QStringLiteral("eight_v2")))
  {
    std::fprintf(stderr,
                 "FAIL: suite library did not read the remembered imported config package "
                 "(mode=%s id=%s items=%d list=%s)\n",
                 page.controller()->isTraining() ? "training" : "other",
                 page.controller()->draftConfig().suite.id.toUtf8().constData(),
                 suiteItemCount(page), suiteListText(page).toUtf8().constData());
    return 3;
  }
  QTableWidget* sensorTable = page.findChild<QTableWidget*>();
  if (sensorTable == nullptr || sensorTable->rowCount() != 6 ||
      sensorTable->cellWidget(0, 2) == nullptr)
  {
    std::fprintf(stderr, "FAIL: properties panel controls were not populated from imported YAML\n");
    return 4;
  }
  QCheckBox* mainFusion = qobject_cast<QCheckBox*>(sensorTable->cellWidget(0, 2));
  if (mainFusion == nullptr || !mainFusion->isChecked())
  {
    std::fprintf(stderr, "FAIL: imported filter YAML did not fill the sensor checkbox state\n");
    return 4;
  }
  bool foundImportedPath = false;
  for (const QLabel* label : page.findChildren<QLabel*>())
  {
    if (label != nullptr && label->text().contains(importedRoot) &&
        label->text().contains(QStringLiteral("profiles")))
    {
      foundImportedPath = true;
      break;
    }
  }
  if (!foundImportedPath)
  {
    std::fprintf(stderr, "FAIL: suite file location label does not show the imported package\n");
    return 5;
  }

  // 在训练中导入只含工况过滤文件的另一个配置包（目标目录与默认本机 perception 不同）。
  QString importError;
  if (!page.importPerceptionConfigBundle(PerceptionPage::FileScope::Local, secondSource,
                                         &importError, secondImportedRoot))
  {
    std::fprintf(stderr, "FAIL: local config package import failed: %s\n",
                 importError.toUtf8().constData());
    return 6;
  }
  const ant_ui::perception::PerceptionConfig importedRain = page.controller()->draftConfig();
  if (page.trainingFileScope() != PerceptionPage::FileScope::Local ||
      importedRain.suite.id != QStringLiteral("special_rain") ||
      importedRain.suite.name != QStringLiteral("大雨过滤") ||
      importedRain.suite.version != 2 || importedRain.sensors.size() != 6 ||
      !importedRain.directions.isEmpty() || importedRain.route.enabled ||
      suiteItemCount(page) != 1 ||
      !suiteListText(page).contains(QStringLiteral("special_rain_v2")))
  {
    std::fprintf(stderr,
                 "FAIL: import did not switch the suite library to the new package and load its YAML "
                 "(scope=%s id=%s items=%d list=%s routeEnabled=%d)\n",
                 page.trainingFileScope() == PerceptionPage::FileScope::Local ? "local" : "vehicle",
                 importedRain.suite.id.toUtf8().constData(), suiteItemCount(page),
                 suiteListText(page).toUtf8().constData(), importedRain.route.enabled ? 1 : 0);
    return 7;
  }
  if (sensorTable->rowCount() != 6 || sensorTable->cellWidget(0, 2) == nullptr)
  {
    std::fprintf(stderr, "FAIL: filter-only condition suite did not fill the sensor controls\n");
    return 8;
  }

  // 再新建页面模拟重启：新的本机导入目录已经持久化，套件库应继续读它，
  // 而不是回退到配置的默认本机目录。
  PerceptionPage restarted;
  restarted.setPerceptionConfigRootsForTesting(QString(),
                                                QStringLiteral("workspace/config/perception"));
  restarted.setLocalPerceptionConfigPath(
      QDir(defaultLocalRoot).filePath(QStringLiteral("runtime.yaml")));
  restarted.setFileLocationChooser(
      [](PerceptionPage::FileScope, PerceptionPage::FileScope* chosen) {
        *chosen = PerceptionPage::FileScope::Local;
        return true;
      });
  QPushButton* restartTraining = buttonWithText(restarted, QStringLiteral("离线训练"));
  if (restartTraining == nullptr)
  {
    std::fprintf(stderr, "FAIL: restarted page training button not found\n");
    return 9;
  }
  restartTraining->click();
  if (!restarted.controller()->isTraining() ||
      restarted.controller()->draftConfig().suite.id != QStringLiteral("special_rain") ||
      restarted.controller()->draftConfig().sensors.size() != 6 ||
      suiteItemCount(restarted) != 1 ||
      !suiteListText(restarted).contains(QStringLiteral("special_rain_v2")))
  {
    std::fprintf(stderr,
                 "FAIL: restarted page did not keep reading the last imported config package "
                 "(id=%s items=%d list=%s)\n",
                 restarted.controller()->draftConfig().suite.id.toUtf8().constData(),
                 suiteItemCount(restarted), suiteListText(restarted).toUtf8().constData());
    return 10;
  }

  settings.clear();
  settings.sync();
  std::printf("perception_imported_profiles_smoke: PASS importedRoot=%s\n",
              importedRoot.toUtf8().constData());
  return 0;
}
