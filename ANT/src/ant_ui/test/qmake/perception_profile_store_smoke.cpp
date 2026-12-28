#include "ant_ui/perception/perception_profile_store.h"
#include "ant_ui/perception/perception_types.h"
#include "ant_ui/storage/remote_fs.h"

#include "perception_profile_fixture.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <cstdio>

using ant_ui::perception::BoxSpec;
using ant_ui::perception::DirectionSpec;
using ant_ui::perception::PerceptionConfig;
using ant_ui::perception::PerceptionProfileStore;
using ant_ui::perception::RegionGroupSpec;
using ant_ui::perception::SensorSpec;
using ant_ui::perception::SuiteInfo;

namespace
{

int failures = 0;

void check(bool condition, const QString& message)
{
  if (!condition)
  {
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", message.toUtf8().constData());
  }
}

QString deepText(const PerceptionConfig& config)
{
  return QString::fromUtf8(QJsonDocument(ant_ui::perception::configToJson(config))
                               .toJson(QJsonDocument::Compact));
}

bool writeFile(const QString& path, const QByteArray& bytes)
{
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray readFile(const QString& path)
{
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

const DirectionSpec* findDirection(const PerceptionConfig& config, const QString& id)
{
  for (const DirectionSpec& direction : config.directions)
  {
    if (direction.id == id)
    {
      return &direction;
    }
  }
  return nullptr;
}

DirectionSpec* findDirection(PerceptionConfig& config, const QString& id)
{
  for (DirectionSpec& direction : config.directions)
  {
    if (direction.id == id)
    {
      return &direction;
    }
  }
  return nullptr;
}

const RegionGroupSpec* findGroup(const PerceptionConfig& config, const QString& directionId,
                                 const QString& groupId)
{
  const DirectionSpec* direction = findDirection(config, directionId);
  if (direction == nullptr)
  {
    return nullptr;
  }
  for (const RegionGroupSpec& group : direction->groups)
  {
    if (group.id == groupId)
    {
      return &group;
    }
  }
  return nullptr;
}

const SensorSpec* findSensor(const PerceptionConfig& config, const QString& id)
{
  for (const SensorSpec& sensor : config.sensors)
  {
    if (sensor.id == id)
    {
      return &sensor;
    }
  }
  return nullptr;
}

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication application(argc, argv);
  QTemporaryDir temporary(QDir::current().filePath(QStringLiteral("perc-profile-store-XXXXXX")));
  if (!temporary.isValid())
  {
    std::fprintf(stderr, "FAIL: temporary directory unavailable\n");
    return 1;
  }
  if (qEnvironmentVariableIsSet("PERCEPTION_SMOKE_KEEP")) { temporary.setAutoRemove(false); std::printf("kept: %s\n", qPrintable(temporary.path())); }
  const QString rootRelative = QStringLiteral("workspace/config/perception");
  const QString root = QDir(temporary.path()).filePath(rootRelative);
  const QString suiteDir = QDir(root).filePath(QStringLiteral("profiles/eight_v2"));
  const QString calibrationPath = QDir(root).filePath(QStringLiteral("calibration/sensors.yaml"));
  const QString runtimePath = QDir(root).filePath(QStringLiteral("runtime.yaml"));
  const QByteArray indexBytes("# index must stay untouched\n");
  if (!QDir().mkpath(suiteDir) || !QDir().mkpath(QDir(root).filePath(QStringLiteral("calibration"))) ||
      !writeFile(QDir(suiteDir).filePath(QStringLiteral("profile.yaml")),
                 perception_fixture::kEightProfile) ||
      !writeFile(QDir(suiteDir).filePath(QStringLiteral("forklift_perception_filter.yaml")),
                 perception_fixture::kEightFilter) ||
      !writeFile(QDir(suiteDir).filePath(QStringLiteral("forklift_3d_protection.yaml")),
                 perception_fixture::kEightProtection) ||
      !writeFile(QDir(suiteDir).filePath(QStringLiteral("op_trajectory_evaluator_v2.yaml")),
                 perception_fixture::kEightEvaluator) ||
      !writeFile(calibrationPath, perception_fixture::kCalibrationSensors) ||
      !writeFile(runtimePath, perception_fixture::kRuntime) ||
      !writeFile(QDir(root).filePath(QStringLiteral("profile_index.yaml")), indexBytes))
  {
    std::fprintf(stderr, "FAIL: could not seed temporary perception config directory\n");
    return 2;
  }

  ant_ui::view::LocalFs fs(temporary.path());
  PerceptionProfileStore store(&fs, rootRelative);

  QVector<SuiteInfo> suites;
  QString error;
  check(store.list(&suites, &error) && suites.size() == 1,
        QStringLiteral("list should find the single profiles/eight_v2 directory: %1").arg(error));
  if (suites.size() == 1)
  {
    const SuiteInfo& info = suites.constFirst();
    check(info.id == QStringLiteral("eight") && info.name == QStringLiteral("eight") &&
              info.sourceName == QStringLiteral("eight_v2") &&
              info.version == 2 && info.suiteKind == QStringLiteral("base") &&
              !info.isTemplate && info.description.contains(QStringLiteral("baseline")),
          QStringLiteral("profile.yaml fields should drive SuiteInfo; list name is the profiles entry"));
  }

  PerceptionConfig loaded;
  error.clear();
  check(store.load(QStringLiteral("eight"), &loaded, &error),
        QStringLiteral("load eight from its YAML files: %1").arg(error));
  check(loaded.suite.id == QStringLiteral("eight") && loaded.suite.name == QStringLiteral("eight") &&
            loaded.suite.version == 2 && loaded.suite.description.contains(QStringLiteral("baseline")),
        QStringLiteral("metadata fields should be loaded into the edit model"));
  check(loaded.sensors.size() == 6, QStringLiteral("six calibrated sensors should be listed"));
  check(loaded.sensors.size() == 6 && loaded.sensors.at(0).id == QStringLiteral("main") &&
            loaded.sensors.at(1).id == QStringLiteral("top") &&
            loaded.sensors.at(2).id == QStringLiteral("left"),
        QStringLiteral("calibration sensor order should be kept"));
  const SensorSpec* mainSensor = findSensor(loaded, QStringLiteral("main"));
  const SensorSpec* leftSensor = findSensor(loaded, QStringLiteral("left"));
  check(mainSensor != nullptr && mainSensor->enabled && mainSensor->fusionEnabled &&
            mainSensor->inputTopic == QStringLiteral("/points_16") &&
            mainSensor->outputTopic == QStringLiteral("/forklift_perception/main/filtered"),
        QStringLiteral("multiline filter enabled/fusion and topic fields should populate sensors"));
  check(leftSensor != nullptr && leftSensor->enabled && leftSensor->fusionEnabled &&
            leftSensor->inputTopic == QStringLiteral("/scan_left") &&
            leftSensor->outputTopic == QStringLiteral("/forklift_perception/left/filtered"),
        QStringLiteral("single_line filter enabled/fusion should populate the left radar row"));

  const DirectionSpec* front = findDirection(loaded, QStringLiteral("front"));
  const DirectionSpec* rear = findDirection(loaded, QStringLiteral("rear"));
  check(loaded.directions.size() == 4 && front != nullptr && rear != nullptr &&
            front->label == QStringLiteral("前方") && rear->label == QStringLiteral("后方"),
        QStringLiteral("protection directions should populate the direction selector"));
  const RegionGroupSpec* frontGroup =
      findGroup(loaded, QStringLiteral("front"), QStringLiteral("default"));
  const RegionGroupSpec* rearGroup =
      findGroup(loaded, QStringLiteral("rear"), QStringLiteral("default"));
  check(frontGroup != nullptr && frontGroup->cloudSource == QStringLiteral("top") &&
            frontGroup->decelBoxes.size() == 1 && frontGroup->stopBoxes.size() == 1 &&
            frontGroup->decelBoxes.front().id == QStringLiteral("front_decel") &&
            qAbs(frontGroup->decelBoxes.front().centerX - 2.862) < 1e-9 &&
            qAbs(frontGroup->decelBoxes.front().length - 2.0) < 1e-9,
        QStringLiteral("front group cloud source and decel box should populate protection fields"));
  check(rearGroup != nullptr && rearGroup->cloudSource == QStringLiteral("fused") &&
            rearGroup->stopBoxes.size() == 2 &&
            rearGroup->stopBoxes.at(1).id == QStringLiteral("rear_stop2") &&
            qAbs(rearGroup->stopBoxes.at(1).centerY + 0.25) < 1e-9,
        QStringLiteral("plural stop_boxes sequence should populate all stop boxes"));
  check(loaded.route.enabled == true && qAbs(loaded.route.stopZone.boxes.value(0).length - 1.5) < 1e-9 &&
            qAbs(loaded.route.decelZone.boxes.value(0).length - 3.5) < 1e-9 &&
            qAbs(loaded.route.decelZone.boxes.value(0).centerZ - 1.0) < 1e-9,
        QStringLiteral("evaluator YAML should populate route enabled/start offset/zone boxes"));
  check(ant_ui::perception::validateConfig(loaded).isEmpty(),
        QStringLiteral("YAML-loaded config should pass model validation: %1")
            .arg(ant_ui::perception::validateConfig(loaded)));

  // ---- 保存：不改字段时语义往返，不认识的字段仍在 --------------------------
  error.clear();
  check(store.save(loaded, QHash<QString, QByteArray>(), &error),
        QStringLiteral("save a loaded profile back: %1").arg(error));
  check(readFile(runtimePath) == QByteArray(perception_fixture::kRuntime),
        QStringLiteral("save must not touch runtime.yaml"));
  check(readFile(QDir(root).filePath(QStringLiteral("profile_index.yaml"))) == indexBytes,
        QStringLiteral("save must not touch profile_index.yaml"));
  const QByteArray savedProtection =
      readFile(QDir(suiteDir).filePath(QStringLiteral("forklift_3d_protection.yaml")));
  check(savedProtection.contains("clear_ms") && savedProtection.contains("boundary") &&
            savedProtection.contains("any_valid_point"),
        QStringLiteral("protection fields not modeled by the property panel should survive save"));
  const QByteArray savedFilter =
      readFile(QDir(suiteDir).filePath(QStringLiteral("forklift_perception_filter.yaml")));
  check(savedFilter.contains("ground_filter") && savedFilter.contains("max_iterations") &&
            savedFilter.contains("voxel_leaf_m") && savedFilter.contains("receive_timeout_ms"),
        QStringLiteral("filter fields not modeled by the property panel should survive save"));
  PerceptionConfig roundTrip;
  error.clear();
  check(store.load(QStringLiteral("eight"), &roundTrip, &error),
        QStringLiteral("reload after save: %1").arg(error));
  check(deepText(roundTrip) == deepText(loaded),
        QStringLiteral("unchanged save should round-trip through YAML without changing the model"));

  // ---- 编辑属性：值、删除框、开关都写回四份 YAML ---------------------------
  PerceptionConfig edited = roundTrip;
  for (SensorSpec& sensor : edited.sensors)
  {
    if (sensor.id == QStringLiteral("left"))
    {
      sensor.fusionEnabled = false;
    }
    if (sensor.id == QStringLiteral("top"))
    {
      sensor.enabled = false;
    }
  }
  DirectionSpec* editedFront = findDirection(edited, QStringLiteral("front"));
  DirectionSpec* editedRear = findDirection(edited, QStringLiteral("rear"));
  check(editedFront != nullptr && editedRear != nullptr &&
            !editedFront->groups.isEmpty() && !editedRear->groups.isEmpty(),
        QStringLiteral("editable front/rear groups should exist"));
  if (editedFront != nullptr && editedRear != nullptr && !editedFront->groups.isEmpty() &&
      !editedRear->groups.isEmpty())
  {
    RegionGroupSpec& editedFrontGroup = editedFront->groups.first();
    editedFrontGroup.cloudSource = QStringLiteral("fused");
    editedFrontGroup.enabled = false;
    editedFrontGroup.decelBoxes[0].length = 2.25;
    editedFrontGroup.decelBoxes[0].centerX = 3.0;
    editedFrontGroup.decelBoxes[0].recommendedSpeedKmh = 2.0;
    editedFrontGroup.stopBoxes[0].enabled = false;
    editedRear->groups.first().stopBoxes.removeLast();
  }
  edited.route.enabled = true;
  edited.route.startOffset = -0.25;
  edited.route.stopZone.boxes[0].width = 1.25;
  edited.route.stopZone.boxes[0].centerY = 0.1;
  edited.route.decelZone.boxes[0].height = 2.2;
  edited.suite.name = QStringLiteral("八号编辑套件");
  edited.suite.description = QStringLiteral("属性栏修改写回测试");
  error.clear();
  check(store.save(edited, QHash<QString, QByteArray>(), &error),
        QStringLiteral("save edited fields: %1").arg(error));

  PerceptionConfig reloaded;
  error.clear();
  check(store.load(QStringLiteral("eight"), &reloaded, &error),
        QStringLiteral("reload edited profile: %1").arg(error));
  check(deepText(reloaded) == deepText(edited),
        QStringLiteral("all edited property fields should be read back unchanged"));
  const SensorSpec* reloadedTop = findSensor(reloaded, QStringLiteral("top"));
  const SensorSpec* reloadedLeft = findSensor(reloaded, QStringLiteral("left"));
  check(reloadedTop != nullptr && !reloadedTop->enabled && reloadedTop->fusionEnabled &&
            reloadedLeft != nullptr && reloadedLeft->enabled && !reloadedLeft->fusionEnabled,
        QStringLiteral("sensor enable/fusion toggles should persist per sensor kind"));
  const RegionGroupSpec* reloadedFrontGroup =
      findGroup(reloaded, QStringLiteral("front"), QStringLiteral("default"));
  const RegionGroupSpec* reloadedRearGroup =
      findGroup(reloaded, QStringLiteral("rear"), QStringLiteral("default"));
  check(reloadedFrontGroup != nullptr && !reloadedFrontGroup->enabled &&
            reloadedFrontGroup->cloudSource == QStringLiteral("fused") &&
            qAbs(reloadedFrontGroup->decelBoxes[0].length - 2.25) < 1e-9 &&
            qAbs(reloadedFrontGroup->decelBoxes[0].recommendedSpeedKmh - 2.0) < 1e-9 &&
            !reloadedFrontGroup->stopBoxes[0].enabled,
        QStringLiteral("group enable/cloud source/box length/speed/box enabled should persist"));
  check(reloadedRearGroup != nullptr && reloadedRearGroup->stopBoxes.size() == 1,
        QStringLiteral("removed stop box should stay removed after save"));
  check(reloaded.route.enabled && qAbs(reloaded.route.startOffset + 0.25) < 1e-9 &&
            qAbs(reloaded.route.stopZone.boxes[0].width - 1.25) < 1e-9 &&
            qAbs(reloaded.route.stopZone.boxes[0].centerY - 0.1) < 1e-9 &&
            qAbs(reloaded.route.decelZone.boxes[0].height - 2.2) < 1e-9,
        QStringLiteral("route enabled/start offset/zone box fields should persist"));
  check(reloaded.suite.name == QStringLiteral("八号编辑套件") &&
            reloaded.suite.description == QStringLiteral("属性栏修改写回测试"),
        QStringLiteral("overview name/description should write profile.yaml"));
  const QByteArray rereadProtection =
      readFile(QDir(suiteDir).filePath(QStringLiteral("forklift_3d_protection.yaml")));
  check(rereadProtection.contains("clear_ms") && rereadProtection.contains("any_valid_point") &&
            rereadProtection.contains("sensor_fault"),
        QStringLiteral("unknown protection fields should survive an edit save"));

  // ---- 另存新套件：目录名 <id>_v<version>，四份文件身份一起更新 ----------
  QHash<QString, QByteArray> templates;
  error.clear();
  check(store.readSuiteFiles(QStringLiteral("eight"), &templates, &error) &&
            templates.size() == PerceptionProfileStore::fileNames().size(),
        QStringLiteral("readSuiteFiles should return the four raw YAML files: %1").arg(error));
  PerceptionConfig copy = reloaded;
  copy.suite.id = QStringLiteral("eight_copy");
  copy.suite.name = QStringLiteral("八号副本");
  copy.suite.description = QStringLiteral("另存副本");
  copy.suite.version = 1;
  copy.suite.revision.clear();
  copy.configRevision.clear();
  error.clear();
  check(store.save(copy, templates, &error),
        QStringLiteral("save as a new profile directory: %1").arg(error));
  const QString copyDirectory = store.suiteDirectory(QStringLiteral("eight_copy"));
  check(copyDirectory.endsWith(QStringLiteral("profiles/eight_copy_v1")) &&
            fs.exists(copyDirectory + QStringLiteral("/profile.yaml")) &&
            fs.exists(copyDirectory + QStringLiteral("/forklift_perception_filter.yaml")) &&
            fs.exists(copyDirectory + QStringLiteral("/forklift_3d_protection.yaml")) &&
            fs.exists(copyDirectory + QStringLiteral("/op_trajectory_evaluator_v2.yaml")),
        QStringLiteral("new suite should be written to profiles/eight_copy_v1: %1").arg(copyDirectory));
  const QString copyDirectoryAbs = QDir(temporary.path()).filePath(copyDirectory);
  const QByteArray copyFilter =
      readFile(QDir(copyDirectoryAbs).filePath(QStringLiteral("forklift_perception_filter.yaml")));
  const QByteArray copyProtection =
      readFile(QDir(copyDirectoryAbs).filePath(QStringLiteral("forklift_3d_protection.yaml")));
  check(copyFilter.contains("profile_id: eight_copy") && copyProtection.contains("profile_id: eight_copy") &&
            copyFilter.contains("version: 1"),
        QStringLiteral("new suite identity should be patched into filter/protection YAML"));
  PerceptionConfig copyLoaded;
  error.clear();
  check(store.load(QStringLiteral("eight_copy"), &copyLoaded, &error) &&
            copyLoaded.suite.id == QStringLiteral("eight_copy") &&
            copyLoaded.suite.version == 1 && copyLoaded.suite.name == QStringLiteral("八号副本") &&
            copyLoaded.sensors.size() == reloaded.sensors.size() &&
            copyLoaded.directions.size() == reloaded.directions.size(),
        QStringLiteral("save-as copy should load back as a complete suite: %1").arg(error));
  check(copyLoaded.sensors.size() == reloaded.sensors.size() &&
            findSensor(copyLoaded, QStringLiteral("left")) != nullptr &&
            !findSensor(copyLoaded, QStringLiteral("left"))->fusionEnabled,
        QStringLiteral("save-as copy should keep edited field values"));
  suites.clear();
  error.clear();
  check(store.list(&suites, &error) && suites.size() == 2,
        QStringLiteral("list should show the original and the copied suite"));

  // ---- 删除副本：原套件不受影响，删除目录树 -------------------------------
  error.clear();
  check(store.remove(QStringLiteral("eight_copy"), &error),
        QStringLiteral("remove copied profile: %1").arg(error));
  check(!fs.exists(copyDirectory), QStringLiteral("remove should delete the whole profile directory"));
  suites.clear();
  error.clear();
  check(store.list(&suites, &error) && suites.size() == 1 && suites.at(0).id == QStringLiteral("eight"),
        QStringLiteral("listing after remove should only show the original suite"));
  PerceptionConfig afterDelete;
  check(store.load(QStringLiteral("eight"), &afterDelete, &error) &&
            deepText(afterDelete) == deepText(reloaded),
        QStringLiteral("deleting a copy must not change the original suite"));

  // ---- 不能无损表达的错误：路线框数量不为 1，应拒绝而不丢数据 --------------
  PerceptionConfig invalidRoute = reloaded;
  invalidRoute.route.stopZone.boxes.append(BoxSpec());
  error.clear();
  const QByteArray beforeInvalid =
      readFile(QDir(suiteDir).filePath(QStringLiteral("op_trajectory_evaluator_v2.yaml")));
  check(!store.save(invalidRoute, QHash<QString, QByteArray>(), &error) &&
            error.contains(QStringLiteral("路线")),
        QStringLiteral("a route zone with two boxes should be rejected with a clear message"));
  check(readFile(QDir(suiteDir).filePath(QStringLiteral("op_trajectory_evaluator_v2.yaml"))) ==
            beforeInvalid,
        QStringLiteral("a rejected save must leave evaluator YAML untouched"));

  PerceptionConfig missing;
  error.clear();
  check(!store.load(QStringLiteral("no_such_suite"), &missing, &error) && !error.isEmpty(),
        QStringLiteral("loading an unknown suite id should fail with an error"));

  // ---- 工况套件只有部分 YAML：仍要能列出/载入，保存不合成缺失组件 -------------
  const QString rainDir = QDir(root).filePath(QStringLiteral("profiles/special_rain_v2"));
  const QString rotationDir =
      QDir(root).filePath(QStringLiteral("profiles/special_rotation_v2"));
  const QByteArray rainProfile = QByteArrayLiteral(
      "schema_version: 2\nprofile_id: special_rain\nversion: 2\ndisplay_name: 大雨过滤\n"
      "suite_kind: rain\nstatus: approved\n");
  const QByteArray rainFilter = QByteArrayLiteral(
      "schema_version: 2\nprofile_id: special_rain\nversion: 2\n"
      "multiline:\n  main:\n    enabled: true\n    pipeline:\n      rain:\n        enabled: true\n");
  const QByteArray rotationProfile = QByteArrayLiteral(
      "schema_version: 2\nprofile_id: special_rotation\nversion: 2\n"
      "display_name: 自转补充防护\nsuite_kind: rotation\ncondition:\n  enabled: false\n");
  const QByteArray rotationProtection = QByteArrayLiteral(
      "schema_version: 2\nprofile_id: special_rotation\nversion: 2\nbody_3d:\n  directions:\n"
      "    rear:\n      enabled: false\n      groups:\n        rear_left_fork:\n"
      "          enabled: false\n          cloud_source: bleft\n          decel_box:\n"
      "            id: rear_decel\n            center: {x: -3.0, y: 0.0, z: 0.75}\n"
      "            length: 2.0\n            width: 1.2\n            height: 1.5\n"
      "            recommended_speed_kmh: 1.0\n          stop_box:\n            id: rear_stop\n"
      "            center: {x: -1.5, y: 0.0, z: 0.75}\n            length: 1.0\n"
      "            width: 1.2\n            height: 1.5\n");
  const bool wrotePartial =
      QDir().mkpath(rainDir) && QDir().mkpath(rotationDir) &&
      writeFile(QDir(rainDir).filePath(QStringLiteral("profile.yaml")), rainProfile) &&
      writeFile(QDir(rainDir).filePath(QStringLiteral("forklift_perception_filter.yaml")),
                rainFilter) &&
      writeFile(QDir(rotationDir).filePath(QStringLiteral("profile.yaml")), rotationProfile) &&
      writeFile(QDir(rotationDir).filePath(QStringLiteral("forklift_3d_protection.yaml")),
                rotationProtection);
  check(wrotePartial, QStringLiteral("could not write partial-condition suites"));

  suites.clear();
  error.clear();
  check(store.list(&suites, &error) && suites.size() == 3,
        QStringLiteral("list should include both condition suites: %1").arg(error));
  bool rainListed = false;
  bool rotationListed = false;
  for (const SuiteInfo& info : suites)
  {
    if (info.id == QStringLiteral("special_rain"))
    {
      rainListed = info.name == QStringLiteral("大雨过滤") &&
                   info.sourceName == QStringLiteral("special_rain_v2") &&
                   info.suiteKind == QStringLiteral("rain");
    }
    if (info.id == QStringLiteral("special_rotation"))
    {
      rotationListed = info.name == QStringLiteral("自转补充防护") &&
                       info.sourceName == QStringLiteral("special_rotation_v2") &&
                       info.suiteKind == QStringLiteral("rotation");
    }
  }
  check(rainListed && rotationListed,
        QStringLiteral("condition suites should keep their profiles entry name and metadata"));

  PerceptionConfig rainLoaded;
  error.clear();
  check(store.load(QStringLiteral("special_rain"), &rainLoaded, &error) &&
            validateConfig(rainLoaded).isEmpty() && rainLoaded.sensors.size() == 6 &&
            rainLoaded.directions.isEmpty() && !rainLoaded.route.enabled &&
            rainLoaded.route.stopZone.boxes.isEmpty() &&
            rainLoaded.suite.name == QStringLiteral("大雨过滤") &&
            rainLoaded.suite.sourceName == QStringLiteral("special_rain_v2"),
        QStringLiteral("filter-only condition suite should load its YAML and fill sensor rows: %1")
            .arg(error.isEmpty() ? validateConfig(rainLoaded) : error));
  QHash<QString, QByteArray> rainFiles;
  error.clear();
  check(store.readSuiteFiles(QStringLiteral("special_rain"), &rainFiles, &error) &&
            rainFiles.size() == 2 &&
            rainFiles.contains(QStringLiteral("profile.yaml")) &&
            rainFiles.contains(QStringLiteral("forklift_perception_filter.yaml")) &&
            !rainFiles.contains(QStringLiteral("forklift_3d_protection.yaml")) &&
            !rainFiles.contains(QStringLiteral("op_trajectory_evaluator_v2.yaml")),
        QStringLiteral("readSuiteFiles should return only the present partial YAML files: %1")
            .arg(error));

  PerceptionConfig rotationLoaded;
  error.clear();
  check(store.load(QStringLiteral("special_rotation"), &rotationLoaded, &error) &&
            validateConfig(rotationLoaded).isEmpty() && rotationLoaded.sensors.isEmpty() &&
            rotationLoaded.directions.size() == 1 &&
            rotationLoaded.directions.constFirst().id == QStringLiteral("rear") &&
            !rotationLoaded.route.enabled,
        QStringLiteral("protection-only condition suite should load its YAML and fill directions: %1")
            .arg(error.isEmpty() ? validateConfig(rotationLoaded) : error));

  for (SensorSpec& sensor : rainLoaded.sensors)
  {
    if (sensor.id == QStringLiteral("main"))
    {
      sensor.fusionEnabled = false;
    }
  }
  rainLoaded.suite.description = QStringLiteral("仅过滤文件写回");
  error.clear();
  check(store.save(rainLoaded, QHash<QString, QByteArray>(), &error),
        QStringLiteral("saving a partial condition suite should succeed: %1").arg(error));
  const QStringList rainSavedNames =
      QDir(rainDir).entryList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
  const QByteArray rainSavedFilter =
      readFile(QDir(rainDir).filePath(QStringLiteral("forklift_perception_filter.yaml")));
  check(rainSavedNames.size() == 2 &&
            rainSavedFilter.contains("fusion_enabled: false") &&
            rainSavedFilter.contains("pipeline:") && rainSavedFilter.contains("rain:"),
        QStringLiteral("partial save should keep file set and unknown filter pipeline fields"));
  PerceptionConfig rainReloaded;
  error.clear();
  check(store.load(QStringLiteral("special_rain"), &rainReloaded, &error) &&
            !findSensor(rainReloaded, QStringLiteral("main"))->fusionEnabled &&
            rainReloaded.suite.description == QStringLiteral("仅过滤文件写回"),
        QStringLiteral("partial condition suite should read back after save: %1").arg(error));

  PerceptionConfig rainCopy = rainReloaded;
  rainCopy.suite.id = QStringLiteral("special_rain_copy");
  rainCopy.suite.name = QStringLiteral("大雨过滤副本");
  rainCopy.suite.version = 1;
  error.clear();
  check(store.save(rainCopy, rainFiles, &error),
        QStringLiteral("save-as from a partial condition suite: %1").arg(error));
  const QString rainCopyDir = store.suiteDirectory(QStringLiteral("special_rain_copy"));
  const QString rainCopyDirAbs = QDir(temporary.path()).filePath(rainCopyDir);
  const QStringList rainCopyNames =
      rainCopyDir.isEmpty()
          ? QStringList()
          : QDir(rainCopyDirAbs).entryList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
  check(rainCopyDir.endsWith(QStringLiteral("profiles/special_rain_copy_v1")) &&
            rainCopyNames.size() == 2 && rainCopyNames.contains(QStringLiteral("profile.yaml")) &&
            rainCopyNames.contains(QStringLiteral("forklift_perception_filter.yaml")) &&
            !rainCopyNames.contains(QStringLiteral("forklift_3d_protection.yaml")) &&
            !rainCopyNames.contains(QStringLiteral("op_trajectory_evaluator_v2.yaml")),
        QStringLiteral("save-as of a partial suite should not synthesize absent YAML files "
                       "(dir=%1 names=%2)")
            .arg(rainCopyDir, rainCopyNames.join(QStringLiteral("|"))));
  PerceptionConfig rainCopyLoaded;
  error.clear();
  check(store.load(QStringLiteral("special_rain_copy"), &rainCopyLoaded, &error) &&
            validateConfig(rainCopyLoaded).isEmpty() &&
            rainCopyLoaded.suite.version == 1 && rainCopyLoaded.sensors.size() == 6,
        QStringLiteral("partial save-as copy should load back: %1").arg(error));
  check(store.remove(QStringLiteral("special_rain_copy"), &error),
        QStringLiteral("could not clean up the partial suite copy"));

  if (failures != 0)
  {
    std::fprintf(stderr, "perception_profile_store_smoke: %d FAILURE(S)\n", failures);
    return 10;
  }
  std::printf("perception_profile_store_smoke: PASS (list/load/edit/save/save-as/remove)\n");
  return 0;
}
