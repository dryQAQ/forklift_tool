// 页面级冒烟：在「离线训练」里通过属性栏真实控件修改概览/雷达/防护/路线，
// 再点击「保存套件」。校验改动写进列表同名套件目录（profiles/<目录名>）的四份
// YAML：profile.yaml / forklift_perception_filter.yaml /
// forklift_3d_protection.yaml / op_trajectory_evaluator_v2.yaml；兄弟套件目录与
// 公共 runtime.yaml / calibration / profile_index.yaml 不变，重新 load 等于草稿。
//
// 覆盖的一个关键交互：在「名称」输入框刚打完字就点「保存套件」，这次点击造成的
// 失焦会先触发 editingFinished 把新名称写进草稿，再进入 clicked 保存。
//
// 运行时需要真实激活窗口（QApplication::setActiveWindow + QTest 键鼠模拟），
// 否则失焦事件不会发生；offscreen 平台同样可用。
#include "ant_ui/perception/perception_box_editor.h"
#include "ant_ui/perception/perception_controller.h"
#include "ant_ui/perception/perception_page.h"
#include "ant_ui/perception/perception_profile_store.h"
#include "ant_ui/perception/perception_types.h"
#include "ant_ui/storage/remote_fs.h"

#include "perception_profile_fixture.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <QtTest/QTest>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cstdio>

using ant_ui::perception::BoxSpec;
using ant_ui::perception::PerceptionConfig;
using ant_ui::perception::PerceptionPage;
using ant_ui::perception::PerceptionProfileStore;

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

QString compact(const PerceptionConfig& config)
{
  return QString::fromUtf8(
      QJsonDocument(ant_ui::perception::configToJson(config)).toJson(QJsonDocument::Compact));
}

QByteArray readFile(const QString& path)
{
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeFile(const QString& path, const QByteArray& bytes)
{
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QPushButton* buttonWithText(QWidget& root, const QString& text)
{
  for (QPushButton* button : root.findChildren<QPushButton*>())
  {
    if (button->text() == text)
    {
      return button;
    }
  }
  return nullptr;
}

QCheckBox* checkWithText(QWidget& root, const QString& text)
{
  for (QCheckBox* box : root.findChildren<QCheckBox*>())
  {
    if (box->text() == text)
    {
      return box;
    }
  }
  return nullptr;
}

QComboBox* comboWithData(const QList<QComboBox*>& combos, const QVariant& value)
{
  const auto it = std::find_if(combos.cbegin(), combos.cend(), [&](const QComboBox* combo) {
    return combo->findData(value) >= 0;
  });
  return it == combos.cend() ? nullptr : *it;
}

class RuntimeWriteFailureFs : public ant_ui::view::LocalFs
{
public:
  bool writeAtomically(const QString& path, const QByteArray& bytes,
                       const QByteArray& expectedHash, QString* error) override
  {
    if (path.endsWith(QStringLiteral("/runtime.yaml")))
    {
      if (error) *error = QStringLiteral("模拟并发修改");
      return false;
    }
    return LocalFs::writeAtomically(path, bytes, expectedHash, error);
  }
};

}  // namespace

int main(int argc, char** argv)
{
  QApplication application(argc, argv);
  application.setApplicationName(QStringLiteral("ANT UI"));
  application.setOrganizationName(QStringLiteral("ANT"));

  QTemporaryDir localScope(QDir::current().filePath(QStringLiteral("save-suite-probe-XXXXXX")));
  if (!localScope.isValid())
  {
    std::fprintf(stderr, "FAIL: local temp dir unavailable\n");
    return 1;
  }
  const QString root = localScope.path();
  const QString eightDir = QDir(root).filePath(QStringLiteral("profiles/eight_v2"));
  const QString nineDir = QDir(root).filePath(QStringLiteral("profiles/nine_v2"));
  QByteArray nineProfile(perception_fixture::kEightProfile);
  QByteArray nineFilter(perception_fixture::kEightFilter);
  QByteArray nineProtection(perception_fixture::kEightProtection);
  QByteArray nineEvaluator(perception_fixture::kEightEvaluator);
  nineProfile.replace("profile_id: eight", "profile_id: nine").replace("display_name: eight", "display_name: nine");
  nineFilter.replace("profile_id: eight", "profile_id: nine");
  nineProtection.replace("profile_id: eight", "profile_id: nine");
  // The evaluator fixture has no identity fields; it stays as-is.

  const QString runtimePath = QDir(root).filePath(QStringLiteral("runtime.yaml"));
  const QByteArray runtimeFixture = QByteArray(perception_fixture::kRuntime) +
      "business:\n"
      "  route_profile_selection:\n"
      "    default_profile: {profile_id: eight, version: 2}\n"
      "    profiles:\n"
      "      existing_route: {profile_id: nine, version: 2} # preserve this comment\n";
  bool seeded = QDir().mkpath(eightDir) && QDir().mkpath(nineDir) &&
                QDir().mkpath(QDir(root).filePath(QStringLiteral("calibration"))) &&
                writeFile(QDir(eightDir).filePath(QStringLiteral("profile.yaml")), perception_fixture::kEightProfile) &&
                writeFile(QDir(eightDir).filePath(QStringLiteral("forklift_perception_filter.yaml")), perception_fixture::kEightFilter) &&
                writeFile(QDir(eightDir).filePath(QStringLiteral("forklift_3d_protection.yaml")), perception_fixture::kEightProtection) &&
                writeFile(QDir(eightDir).filePath(QStringLiteral("op_trajectory_evaluator_v2.yaml")), perception_fixture::kEightEvaluator) &&
                writeFile(QDir(nineDir).filePath(QStringLiteral("profile.yaml")), nineProfile) &&
                writeFile(QDir(nineDir).filePath(QStringLiteral("forklift_perception_filter.yaml")), nineFilter) &&
                writeFile(QDir(nineDir).filePath(QStringLiteral("forklift_3d_protection.yaml")), nineProtection) &&
                writeFile(QDir(nineDir).filePath(QStringLiteral("op_trajectory_evaluator_v2.yaml")), nineEvaluator) &&
                writeFile(QDir(root).filePath(QStringLiteral("calibration/sensors.yaml")), perception_fixture::kCalibrationSensors) &&
                writeFile(runtimePath, runtimeFixture) &&
                writeFile(QDir(root).filePath(QStringLiteral("profile_index.yaml")), QByteArray("profile_index: unchanged\n"));
  if (!seeded)
  {
    std::fprintf(stderr, "FAIL: could not seed local profiles\n");
    return 2;
  }
  const QByteArray runtimeBefore = readFile(QDir(root).filePath(QStringLiteral("runtime.yaml")));
  const QByteArray calibrationBefore = readFile(QDir(root).filePath(QStringLiteral("calibration/sensors.yaml")));
  const QByteArray indexBefore = readFile(QDir(root).filePath(QStringLiteral("profile_index.yaml")));
  const QByteArray nineFilterBefore = readFile(QDir(nineDir).filePath(QStringLiteral("forklift_perception_filter.yaml")));
  const QByteArray nineProtectionBefore = readFile(QDir(nineDir).filePath(QStringLiteral("forklift_3d_protection.yaml")));

  PerceptionPage page;
  page.setVehicleLinkState(false);
  page.setPerceptionConfigRootsForTesting(root, QStringLiteral("workspace/config/perception"));
  page.show();
  (void)QTest::qWaitForWindowExposed(&page);
  page.activateWindow();
  QApplication::setActiveWindow(&page);
  QTest::qWait(50);

  int chooserCalls = 0;
  page.setFileLocationChooser(
      [&chooserCalls](PerceptionPage::FileScope, PerceptionPage::FileScope* chosen) {
        ++chooserCalls;
        *chosen = PerceptionPage::FileScope::Local;
        return true;
      });

  QLabel* message = page.findChild<QLabel*>(QStringLiteral("percMessage"));
  QPushButton* training = buttonWithText(page, QStringLiteral("离线训练"));
  if (training == nullptr || message == nullptr)
  {
    std::fprintf(stderr, "FAIL: perception page controls missing\n");
    return 3;
  }
  training->click();
  check(page.controller()->isTraining(), QStringLiteral("离线训练 should enter training mode"));
  check(page.controller()->draftConfig().suite.id == QStringLiteral("eight"),
        QStringLiteral("training should load the first profile ('eight') from local perception/profiles"));
  check(page.controller()->draftConfig().suite.sourceName == QStringLiteral("eight_v2"),
        QStringLiteral("loaded suite should remember its profiles directory name"));
  check(chooserCalls == 1, QStringLiteral("entering training should ask the file location once"));

  QListWidget* suiteList = page.findChild<QListWidget*>(QStringLiteral("suiteList"));
  check(suiteList != nullptr && suiteList->currentItem() != nullptr &&
            suiteList->currentItem()->text().contains(QStringLiteral("eight_v2")),
        QStringLiteral("training suite list should show the profiles folder name"));

  // ---- 雷达：实际勾选两个复选框 -------------------------------------------
  QTableWidget* sensorTable = page.findChild<QTableWidget*>();
  check(sensorTable != nullptr && sensorTable->rowCount() == 6,
        QStringLiteral("sensor property table should list six sensors"));
  if (sensorTable != nullptr && sensorTable->rowCount() == 6)
  {
    QCheckBox* leftEnabled = qobject_cast<QCheckBox*>(sensorTable->cellWidget(2, 1));
    QCheckBox* topFusion = qobject_cast<QCheckBox*>(sensorTable->cellWidget(1, 2));
    check(leftEnabled != nullptr && topFusion != nullptr,
          QStringLiteral("sensor table cells should carry checkboxes"));
    if (leftEnabled != nullptr && topFusion != nullptr)
    {
      leftEnabled->setChecked(false);
      topFusion->setChecked(false);
      check(!page.controller()->draftConfig().sensors.at(2).enabled &&
                !page.controller()->draftConfig().sensors.at(1).fusionEnabled,
            QStringLiteral("sensor checkbox edits should reach the draft"));
    }
  }

  // ---- 防护/路线：按标签页定位控件（findChildren 的顺序不可依赖） ------------
  QTabWidget* tabs = page.findChild<QTabWidget*>();
  check(tabs != nullptr, QStringLiteral("perception property tabs not found"));
  int protectionTab = -1;
  int routeTab = -1;
  for (int i = 0; tabs != nullptr && i < tabs->count(); ++i)
  {
    if (tabs->tabText(i) == QStringLiteral("防护"))
      protectionTab = i;
    if (tabs->tabText(i) == QStringLiteral("路线"))
      routeTab = i;
  }
  QWidget* protectionContent = tabs != nullptr ? tabs->widget(protectionTab) : nullptr;
  QWidget* routeContent = tabs != nullptr ? tabs->widget(routeTab) : nullptr;
  check(protectionContent != nullptr && routeContent != nullptr,
        QStringLiteral("protection/route right-panel tabs not found"));

  const QList<QComboBox*> protectionCombos =
      protectionContent != nullptr ? protectionContent->findChildren<QComboBox*>() : QList<QComboBox*>();
  check(protectionCombos.size() == 3,
        QStringLiteral("protection tab should expose direction/group/source combo boxes"));
  QComboBox* directionCombo = comboWithData(protectionCombos, QStringLiteral("front"));
  QComboBox* groupCombo = comboWithData(protectionCombos, QStringLiteral("default"));
  QComboBox* sourceCombo = comboWithData(protectionCombos, QStringLiteral("fused"));
  check(directionCombo && groupCombo && sourceCombo, QStringLiteral("find protection controls by values"));

  const QList<QComboBox*> routeCombos =
      routeContent != nullptr ? routeContent->findChildren<QComboBox*>() : QList<QComboBox*>();
  check(routeCombos.size() == 2, QStringLiteral("route tab should expose zone/source combo boxes"));
  QComboBox* routeZoneCombo = comboWithData(routeCombos, 1);
  check(routeZoneCombo != nullptr, QStringLiteral("find the route zone selector by value"));

  ant_ui::perception::PerceptionBoxEditor* protectionEditor =
      protectionContent != nullptr
          ? protectionContent->findChild<ant_ui::perception::PerceptionBoxEditor*>()
          : nullptr;
  ant_ui::perception::PerceptionBoxEditor* routeEditor =
      routeContent != nullptr
          ? routeContent->findChild<ant_ui::perception::PerceptionBoxEditor*>()
          : nullptr;
  check(protectionEditor != nullptr && routeEditor != nullptr,
        QStringLiteral("protection and route box editors not found"));

  if (directionCombo != nullptr)
  {
    directionCombo->setCurrentIndex(directionCombo->findData(QStringLiteral("front")));
  }
  if (groupCombo != nullptr && groupCombo->findData(QStringLiteral("default")) >= 0)
  {
    groupCombo->setCurrentIndex(groupCombo->findData(QStringLiteral("default")));
  }

  QCheckBox* groupEnabled = checkWithText(page, QStringLiteral("启用这个区域组"));
  check(groupEnabled != nullptr, QStringLiteral("group enable checkbox not found"));
  if (groupEnabled != nullptr)
  {
    check(groupEnabled->isChecked(), QStringLiteral("front/default group should initially be enabled"));
  }
  if (sourceCombo != nullptr)
  {
    const int fusedIndex = sourceCombo->findData(QStringLiteral("fused"));
    check(fusedIndex >= 0, QStringLiteral("protection source combo should offer fused"));
    check(sourceCombo->currentData().toString() == QStringLiteral("top"),
          QStringLiteral("front group cloud source should initially be top from YAML"));
    sourceCombo->setCurrentIndex(fusedIndex);
    const auto& groups = page.controller()->draftConfig().directions.at(0).groups;
    check(!groups.isEmpty() && groups.at(0).cloudSource == QStringLiteral("fused"),
          QStringLiteral("changing cloud source should update the draft"));
  }

  // ---- 防护框：通过实际 spinbox 修改并新增一个减速框 ------------------------
  if (protectionEditor != nullptr)
  {
    QTreeWidget* tree = protectionEditor->findChild<QTreeWidget*>();
    check(tree != nullptr && tree->topLevelItemCount() >= 2,
          QStringLiteral("protection box list should contain decel/stop boxes"));
    const QList<QDoubleSpinBox*> spins = protectionEditor->findChildren<QDoubleSpinBox*>();
    check(spins.size() == 7, QStringLiteral("box editor should expose seven numeric fields"));
    if (spins.size() == 7)
    {
      check(qAbs(spins.at(3)->value() - 2.0) < 1e-9,
            QStringLiteral("first protection box length should be 2.0 from YAML"));
      spins.at(3)->setValue(2.25);
      spins.at(6)->setValue(2.0);
      const auto& g = page.controller()->draftConfig().directions.at(0).groups.at(0);
      check(!g.decelBoxes.isEmpty() && qAbs(g.decelBoxes.front().length - 2.25) < 1e-9 &&
                qAbs(g.decelBoxes.front().recommendedSpeedKmh - 2.0) < 1e-9,
            QStringLiteral("edited box length/speed should reach the draft"));
    }
    QLineEdit* boxIdEdit =
        protectionEditor->findChild<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly);
    check(boxIdEdit != nullptr && boxIdEdit->text() == QStringLiteral("front_decel"),
          QStringLiteral("box id line edit should show the loaded decel box id"));
    if (boxIdEdit != nullptr)
    {
      boxIdEdit->setFocus(Qt::OtherFocusReason);
      boxIdEdit->selectAll();
      QTest::keyClicks(boxIdEdit, QStringLiteral("front_decel_x"));
      QTest::keyClick(boxIdEdit, Qt::Key_Return);
      check(page.controller()->draftConfig().directions.at(0).groups.at(0).decelBoxes.value(0).id ==
                QStringLiteral("front_decel_x"),
            QStringLiteral("edited box id should reach the draft after editingFinished"));
    }
    QPushButton* addDecel = nullptr;
    for (QPushButton* button : protectionEditor->findChildren<QPushButton*>())
    {
      if (button->text().contains(QStringLiteral("减速框")))
        addDecel = button;
    }
    check(addDecel != nullptr, QStringLiteral("add decel box button not found"));
    if (addDecel != nullptr)
    {
      addDecel->click();
      const auto& g = page.controller()->draftConfig().directions.at(0).groups.at(0);
      check(g.decelBoxes.size() == 2, QStringLiteral("adding a decel box should append to the draft"));
      check(tree != nullptr && tree->topLevelItemCount() == 3,
            QStringLiteral("added box should appear in the protection tree"));
    }
  }

  // ---- 路线：开关、起点偏移、所选区域几何 ----------------------------------
  QCheckBox* routeEnabled = checkWithText(page, QStringLiteral("启用路线工作感知"));
  check(routeEnabled != nullptr && routeEnabled->isChecked(),
        QStringLiteral("route enabled checkbox should be checked from evaluator YAML"));
  if (routeEnabled != nullptr)
  {
    routeEnabled->setChecked(false);
    check(!page.controller()->draftConfig().route.enabled,
          QStringLiteral("route enabled checkbox should reach the draft"));
    routeEnabled->setChecked(true);
  }
  QDoubleSpinBox* routeStart = nullptr;
  for (QDoubleSpinBox* spin : page.findChildren<QDoubleSpinBox*>())
  {
    if (qobject_cast<ant_ui::perception::PerceptionBoxEditor*>(spin->parentWidget()) == nullptr)
    {
      routeStart = spin;  // 唯一不在框编辑器里的数值框
      break;
    }
  }
  check(routeStart != nullptr, QStringLiteral("route start offset spin box not found"));
  if (routeStart != nullptr)
  {
    routeStart->setValue(-0.25);
    check(qAbs(page.controller()->draftConfig().route.startOffset + 0.25) < 1e-9,
          QStringLiteral("route start offset spin should reach the draft"));
  }
  if (routeEditor != nullptr && routeZoneCombo != nullptr)
  {
    routeZoneCombo->setCurrentIndex(1);  // 路线减速区
    const QList<QDoubleSpinBox*> routeSpins = routeEditor->findChildren<QDoubleSpinBox*>();
    check(routeSpins.size() == 7, QStringLiteral("route box editor should expose seven numeric fields"));
    if (routeSpins.size() == 7)
    {
      check(qAbs(routeSpins.at(3)->value() - 3.5) < 1e-9,
            QStringLiteral("route decel zone length should be 3.5 from YAML"));
      routeSpins.at(3)->setValue(4.25);
      routeSpins.at(1)->setValue(0.15);  // center Y -> offset.y
      const auto& zone = page.controller()->draftConfig().route.decelZone;
      check(!zone.boxes.isEmpty() && qAbs(zone.boxes.front().length - 4.25) < 1e-9 &&
                qAbs(zone.boxes.front().centerY - 0.15) < 1e-9,
            QStringLiteral("edited route zone geometry should reach the draft"));
    }
  }

  // ---- 概览：说明与名称 ------------------------------------------------------
  QPlainTextEdit* description = page.findChild<QPlainTextEdit*>();
  check(description != nullptr, QStringLiteral("suite description editor not found"));
  if (description != nullptr)
  {
    description->setPlainText(QStringLiteral("属性栏保存检查：描述已修改"));
    check(page.controller()->draftConfig().suite.description ==
              QStringLiteral("属性栏保存检查：描述已修改"),
          QStringLiteral("description edit should reach the draft"));
  }

  QLineEdit* nameEdit = nullptr;
  for (QLineEdit* edit : page.findChildren<QLineEdit*>())
  {
    if (edit->text() == QStringLiteral("eight"))
    {
      nameEdit = edit;
      break;
    }
  }
  check(nameEdit != nullptr, QStringLiteral("suite name line edit not found"));

  check(page.controller()->isDraftDirty(), QStringLiteral("edits should dirty the training draft"));

  // 用户输入新名称后直接点「保存套件」：这次点击应先让名称输入框的 editingFinished 生效。
  if (nameEdit != nullptr)
  {
    nameEdit->setFocus(Qt::OtherFocusReason);
    nameEdit->selectAll();
    QTest::keyClicks(nameEdit, QStringLiteral("eight-renamed"));
    check(nameEdit->text() == QStringLiteral("eight-renamed"),
          QStringLiteral("name field text should be edited"));
  }

  QPushButton* save = buttonWithText(page, QStringLiteral("保存套件"));
  check(save != nullptr && save->isEnabled(), QStringLiteral("save suite button should be enabled"));
  if (save != nullptr)
  {
    QTest::mouseClick(save, Qt::LeftButton);
  }
  const PerceptionConfig afterSave = page.controller()->draftConfig();
  check(chooserCalls == 2, QStringLiteral("saving should ask for a file location once"));
  check(afterSave.suite.name == QStringLiteral("eight-renamed"),
        QStringLiteral("the name typed right before clicking save should be the saved name"));
  check(!page.controller()->isDraftDirty(), QStringLiteral("successful save should clear the dirty flag"));
  check(message != nullptr && message->text().contains(QStringLiteral("已保存到本机 perception/profiles")),
        QStringLiteral("save should report the local profiles directory"));

  // ---- 校验落盘内容：正确的目录、四份文件、修改过的值 ---------------------
  const QString eightProfilePath = QDir(eightDir).filePath(QStringLiteral("profile.yaml"));
  const QString eightFilterPath = QDir(eightDir).filePath(QStringLiteral("forklift_perception_filter.yaml"));
  const QString eightProtectionPath = QDir(eightDir).filePath(QStringLiteral("forklift_3d_protection.yaml"));
  const QString eightEvaluatorPath = QDir(eightDir).filePath(QStringLiteral("op_trajectory_evaluator_v2.yaml"));
  const QByteArray savedProfile = readFile(eightProfilePath);
  const QByteArray savedFilter = readFile(eightFilterPath);
  const QByteArray savedProtection = readFile(eightProtectionPath);
  const QByteArray savedEvaluator = readFile(eightEvaluatorPath);
  check(savedProfile.contains("display_name: eight-renamed"),
        QStringLiteral("profile.yaml should carry the edited display name"));
  check(savedProfile.contains(QStringLiteral("属性栏保存检查").toUtf8()),
        QStringLiteral("profile.yaml should carry the edited description"));
  check(savedFilter.contains("enabled: false") && savedFilter.contains("fusion_enabled: false"),
        QStringLiteral("filter YAML should carry the sensor toggles"));
  check(savedProtection.contains("2.25") && savedProtection.contains("recommended_speed_kmh: 2"),
        QStringLiteral("protection YAML should carry the edited box length/speed"));
  check(savedProtection.contains("front_decel_x"),
        QStringLiteral("protection YAML should carry the edited box id"));
  check(savedProtection.contains("decel_boxes"), QStringLiteral("protection YAML should carry the added box"));
  check(savedEvaluator.contains("start_offset_m: -0.25") &&
            savedEvaluator.contains("length: 4.25"),
        QStringLiteral("evaluator YAML should carry the edited route fields"));
  check(readFile(QDir(nineDir).filePath(QStringLiteral("forklift_perception_filter.yaml"))) ==
                nineFilterBefore &&
            readFile(QDir(nineDir).filePath(QStringLiteral("forklift_3d_protection.yaml"))) ==
                nineProtectionBefore,
        QStringLiteral("sibling suite directory must stay untouched"));
  check(readFile(QDir(root).filePath(QStringLiteral("runtime.yaml"))) == runtimeBefore &&
            readFile(QDir(root).filePath(QStringLiteral("calibration/sensors.yaml"))) ==
                calibrationBefore &&
            readFile(QDir(root).filePath(QStringLiteral("profile_index.yaml"))) == indexBefore,
        QStringLiteral("shared runtime/calibration/index files must stay untouched"));

  const QStringList profileEntries =
      QDir(QDir(root).filePath(QStringLiteral("profiles"))).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
  check(profileEntries.size() == 2 && profileEntries.contains(QStringLiteral("eight_v2")) &&
            profileEntries.contains(QStringLiteral("nine_v2")),
        QStringLiteral("saving should not add or rename a profile directory: %1")
            .arg(profileEntries.join(QStringLiteral(","))));

  // 直接从磁盘重新读取，确认值一样。
  ant_ui::view::LocalFs storeFs{QString()};
  PerceptionProfileStore store(&storeFs, root);
  PerceptionConfig reloaded;
  QString reloadError;
  check(store.load(QStringLiteral("eight"), &reloaded, &reloadError),
        QStringLiteral("reload from disk after save: %1").arg(reloadError));
  check(reloaded.suite.name == QStringLiteral("eight-renamed") &&
            reloaded.suite.description == QStringLiteral("属性栏保存检查：描述已修改") &&
            reloaded.suite.sourceName == QStringLiteral("eight_v2"),
        QStringLiteral("reloaded metadata should match the edited draft"));
  check(!reloaded.route.decelZone.boxes.isEmpty() &&
            qAbs(reloaded.route.decelZone.boxes.front().centerY - 0.15) < 1e-9,
        QStringLiteral("reloaded route zone centerY should equal the edited value"));
  check(compact(reloaded) == compact(afterSave),
        QStringLiteral("reloaded suite should equal the saved draft"));

  // 保存后页面草稿也回填新名称，并保持 trainingScope 为 Local。
  check(page.trainingFileScope() == PerceptionPage::FileScope::Local,
        QStringLiteral("saving should keep the training file scope on Local"));

  auto* saveAs = buttonWithText(page, QStringLiteral("另存为"));
  check(saveAs && saveAs->isEnabled(), QStringLiteral("save-as action should be available"));
  if (saveAs && saveAs->isEnabled())
  {
    QTimer::singleShot(0, &page, []() {
      auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
      if (!dialog) qFatal("Missing save-as dialog");
      for (auto* edit : dialog->findChildren<QLineEdit*>())
      {
        if (edit->text() == "eight_copy") edit->setText("outdoor_low_speed");
      }
      auto* confirm = buttonWithText(*dialog, QStringLiteral("保存副本"));
      if (!confirm) qFatal("Missing save-as confirmation");
      confirm->click();
    });
    saveAs->click();
  }
  PerceptionConfig copied;
  check(store.load(QStringLiteral("outdoor_low_speed"), &copied, &reloadError),
        QStringLiteral("save as should create the YAML suite: %1").arg(reloadError));
  const QByteArray runtimeAfter = readFile(runtimePath);
  const auto runtime = YAML::Load(runtimeAfter.toStdString());
  const auto selection = runtime["business"]["route_profile_selection"];
  check(selection["profiles"]["outdoor_low_speed"]["profile_id"].as<std::string>("") == "outdoor_low_speed" &&
            selection["profiles"]["outdoor_low_speed"]["version"].as<unsigned>(0) == copied.suite.version,
        QStringLiteral("runtime.yaml should point to the actual saved suite and version"));
  check(selection["default_profile"]["profile_id"].as<std::string>("") == "eight" &&
            selection["profiles"]["existing_route"]["profile_id"].as<std::string>("") == "nine",
        QStringLiteral("save as should preserve the default and existing route mappings"));
  QByteArray preserved = runtimeAfter;
  preserved.replace("      outdoor_low_speed:\n        version: 1\n        profile_id: outdoor_low_speed\n", "");
  check(preserved == runtimeBefore, QStringLiteral("only the new route entry should change the file bytes"));
  PerceptionConfig conflictingCopy = afterSave;
  conflictingCopy.suite.id = QStringLiteral("existing_route");
  QString mappingError;
  check(!store.saveAs(conflictingCopy, {}, &mappingError) &&
            store.suiteDirectory(conflictingCopy.suite.id).isEmpty() && readFile(runtimePath) == runtimeAfter,
        QStringLiteral("a conflicting route key should preserve runtime.yaml and leave no new suite"));
  RuntimeWriteFailureFs failureFs;
  PerceptionProfileStore failureStore(&failureFs, root);
  PerceptionConfig retryCopy = afterSave;
  retryCopy.suite.id = QStringLiteral("retry_copy");
  check(!failureStore.saveAs(retryCopy, {}, &mappingError) &&
            store.suiteDirectory(retryCopy.suite.id).isEmpty() && readFile(runtimePath) == runtimeAfter,
        QStringLiteral("failed runtime write should roll back the new suite directory"));
  check(store.saveAs(retryCopy, {}, &mappingError),
        QStringLiteral("retry after rolled-back save: %1").arg(mappingError));
  const auto retryRuntime = YAML::Load(readFile(runtimePath).toStdString());
  check(retryRuntime["business"]["route_profile_selection"]["profiles"]["retry_copy"]["version"].as<unsigned>(0) == 2,
        QStringLiteral("a saved suite at version 2 should be registered with version 2"));
  const QByteArray registeredRuntime = readFile(runtimePath);
  check(store.registerRuntimeProfile(retryCopy.suite, &mappingError) &&
            readFile(runtimePath) == registeredRuntime,
        QStringLiteral("registering an already matching runtime entry is idempotent"));

  if (failures != 0)
  {
    std::fprintf(stderr, "perception_save_suite_smoke: %d FAILURE(S)\n", failures);
    return 10;
  }
  std::printf("perception_save_suite_smoke: PASS\n");
  return 0;
}
