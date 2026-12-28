#include "ant_ui/perception/perception_page.h"
#include "ant_ui/perception/perception_protocol.h"
#include "ant_ui/perception/perception_scene_widget.h"
#include "../../src/ant_ui/test/qmake/perception_profile_fixture.h"

#include "ant_ui/ui/app_theme.h"
#include "../../src/ant_ui/src/perception/perception_property_help.h"
#include <QToolButton>
#include <QScrollArea>
#include <QApplication>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>

using namespace ant_ui::perception;
using ant_ui::view::LocalFs;

namespace
{
void check(bool ok, const QString& label)
{
  if (!ok) qFatal("FAIL: %s", qPrintable(label));
}

struct TestFs : LocalFs
{
  using LocalFs::LocalFs;
  QStringList listed;
  QString sampleRoot;
  QString resolveVehicle(const QString& path) const
  {
    const QString prefix = "workspace/config/perception";
    if (!sampleRoot.isEmpty() && path.startsWith(prefix))
      return sampleRoot + path.mid(prefix.size());
    return path;
  }
  QString delay;
  ReadCallback pending;
  void listEntriesAsync(const QString& path, ListCallback callback) override
  {
    listed << path;
    LocalFs::listEntriesAsync(resolveVehicle(path), callback);
  }
  void readAsync(const QString& path, ReadCallback callback) override
  {
    if (!delay.isEmpty() && path.endsWith(delay))
    {
      pending = std::move(callback);
      delay.clear();
      return;
    }
    LocalFs::readAsync(resolveVehicle(path), callback);
  }
  bool writeAtomically(const QString&, const QByteArray&, const QByteArray&, QString*) override
  {
    qFatal("preview attempted to write");
  }
};

void put(const QString& path, const QByteArray& data)
{
  check(QDir().mkpath(QFileInfo(path).path()), path);
  QFile file(path);
  check(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), path);
}

void drain()
{
  for (int i = 0; i < 40; ++i) QCoreApplication::processEvents();
}
}  // namespace

int main(int argc, char** argv)
{
  QApplication app(argc, argv);
  app.setApplicationName("perception_preview_smoke");
  app.setOrganizationName("ANT Smoke");
  QTemporaryDir root;
  check(root.isValid(), "temp");
  const QString base = root.path() + "/workspace/config/perception";
  const QString profiles = base + "/profiles/";
  const QString index = base + "/profile_index.yaml";
  put(index, "active: {profile_id: eight, version: 2}\ndefault: {profile_id: eight, version: 1}");
  put(profiles + "a_old/profile.yaml", "profile_id: eight\nversion: 1\ndisplay_name: old");
  put(profiles + "broken/profile.yaml", "[");
  put(profiles + "eight_v2/profile.yaml", perception_fixture::kEightProfile);
  put(profiles + "eight_v2/forklift_perception_filter.yaml", perception_fixture::kEightFilter);
  put(profiles + "eight_v2/forklift_3d_protection.yaml", perception_fixture::kEightProtection);
  put(profiles + "eight_v2/op_trajectory_evaluator_v2.yaml", perception_fixture::kEightEvaluator);
  put(profiles + "weather/profile.yaml", "profile_id: snow\nversion: 2\ndisplay_name: snow");
  put(profiles + "weather/forklift_perception_filter.yaml",
      "multiline:\n  top: {pipeline: {snow: {enabled: true, neighbor_radius_m: 0.12}}}");
  put(profiles + "disabled/profile.yaml", "profile_id: disabled\nversion: 2");
  put(profiles + "disabled/forklift_3d_protection.yaml",
      "body_3d:\n  enabled: false\n  directions:\n    front: {enabled: true, groups: {}}");
  TestFs fs(root.path());
  PerceptionPage page;
  page.resize(1480, 940);
  page.setVehicleFileSystem(&fs);
  page.setFileLocationChooser([](auto, auto*) -> bool { qFatal("unexpected file dialog"); });
  auto* list = page.findChild<QListWidget*>("suiteList");
  auto* name = page.findChild<QLineEdit*>("profileDisplayName");
  auto* banner = page.findChild<QLabel*>("percPreviewBanner");
  auto* offset = page.findChild<QDoubleSpinBox*>("routeStartOffset");
  auto* table = page.findChild<QTableWidget*>();
  auto* tabs = page.findChild<QTabWidget*>();
  auto config = [&]() -> const PerceptionConfig& { return page.scene()->config(); };
  auto button = [&](const QString& label) -> QPushButton* {
    for (auto* b : page.findChildren<QPushButton*>())
      if (b->text() == label) return b;
    qFatal("missing action: %s", qPrintable(label));
  };
  auto field = [&](const QString& key) {
    for (auto* label : page.findChildren<QLabel*>())
      if (label->property("yamlKey").toString() == key)
      {
        check(label->toolTip() == key, "tooltip");
        return label->text();
      }
    return QString();
  };
  auto select = [&](const QString& folder) {
    for (int i = 0; i < list->count(); ++i)
      if (list->item(i)->text().section('\n', 0, 0) == folder)
      {
        list->setCurrentRow(i);
        return;
      }
    qFatal("missing folder: %s", qPrintable(folder));
  };
  auto load = [&](const QString& folder) {
    select(folder);
    button(QStringLiteral("加载所选套件"))->click();
    drain();
  };
  page.setVehicleLinkState(true);
  check(page.isPreviewing() && fs.listed.isEmpty(), "wait for service");
  page.setVehicleFileServiceReady(true);
  drain();
  check(list->count() == 4 && config().suite.sourceName == "eight_v2" &&
        name->isReadOnly() && name->text() == "eight", "index + duplicate ID + bad metadata");
  check(fs.listed.first() == "workspace/config/perception/profiles", "vehicle root");
  const int calls = fs.listed.size();
  page.setVehicleFileServiceReady(true);
  page.setVehiclePerceptionConfigPath("workspace/config/perception/runtime.yaml");
  select("weather");
  check(fs.listed.size() == calls && config().suite.id == "eight", "no rescans or single click load");
  list->itemDoubleClicked(list->currentItem());
  drain();
  check(config().suite.id == "snow" && config().directions.isEmpty() && !config().route.enabled &&
        table->rowCount() == 1 && field("multiline.top.pipeline.snow.enabled") == QStringLiteral("开启"),
        "double click partial suite");
  fs.delay = "/eight_v2/profile.yaml";
  load("eight_v2");
  check(bool(fs.pending), "delay injected");
  load("disabled");
  fs.pending(true, perception_fixture::kEightProfile, {});
  drain();
  check(config().directions.isEmpty() && config().suite.id == "disabled" &&
        field("body_3d.directions.front.enabled") == QStringLiteral("开启"), "late reply + global off");
  put(profiles + "weather/forklift_perception_filter.yaml", "[");
  load("weather");
  check(name->text().isEmpty() && config().suite.id.isEmpty() && banner->text().contains("yaml"),
        "failure clears preview");
  put(index, "active: {profile_id: eight, version: 7}\ndefault: {profile_id: eight, version: 1}");
  page.setVehicleFileServiceReady(false);
  page.setVehicleFileServiceReady(true);
  drain();
  check(config().suite.sourceName == "a_old", "fallback to default version");
  put(index, "active: {profile_id: eight, version: 2}");
  page.setVehicleLinkState(false);
  check(config().suite.id.isEmpty() && !page.isPreviewing(), "disconnect");
  page.setVehicleLinkState(true);
  page.setVehicleFileServiceReady(true);
  drain();
  check(config().suite.sourceName == "eight_v2", "reconnect");
  page.setVehiclePerceptionConfigPath("other/runtime.yaml");
  drain();
  check(list->count() == 0 && config().suite.id.isEmpty() && banner->text().contains(QStringLiteral("刷新")),
        "no local fallback");
  put(root.path() + "/other/profiles/first/profile.yaml", "profile_id: first\nversion: 3");
  button(QStringLiteral("刷新"))->click();
  drain();
  check(config().suite.id == "first", "retry and fallback to first");
  put(root.path() + "/next/profiles/first/profile.yaml", "profile_id: first\nversion: 3");
  put(root.path() + "/next/profiles/other/profile.yaml", "profile_id: second\nversion: 1");
  put(root.path() + "/next/profile_index.yaml", "active: {profile_id: second, version: 1}");
  page.setVehiclePerceptionConfigPath("next/runtime.yaml");
  drain();
  check(config().suite.id == "second" && list->currentItem()->text().startsWith("other"),
        "path change uses active index over previous folder");
  page.setVehiclePerceptionConfigPath("other/runtime.yaml");
  drain();
  auto live = makeTrainingExample();
  live.configRevision = "10";
  live.suite.id = "running";
  page.handleGatewayFrame(wrapPerceptionEnvelope({
      {"protocol", kPerceptionProtocol}, {"kind", "event"}, {"type", "effective_config"},
      {"complete", true}, {"config", configToJson(live)}, {"config_revision", "10"}}));
  check(page.controller()->hasCompleteEffectiveConfig() && config().suite.id == "first", "live update");
  const auto listsBeforeFollow = fs.listed.size();
  button(QStringLiteral("跟随运行"))->click();
  check(config().suite.id == "running" && !page.isPreviewing(), "follow");
  check(page.controller()->catalog().suites.isEmpty() && list->count() == 1 &&
        list->currentItem()->text().startsWith("first\n") && fs.listed.size() == listsBeforeFollow,
        "follow retains filesystem catalog and selection with no runtime catalog");
  put(root.path() + "/other/profiles/new_weather/profile.yaml", "profile_id: snowfall\nversion: 1");
  button(QStringLiteral("刷新"))->click();
  drain();
  check(list->count() == 2 && config().suite.id == "running" && !page.isPreviewing(),
        "refresh lists vehicle files while following runtime");
  select("new_weather");
  check(config().suite.id == "running", "selection alone keeps following runtime");
  list->itemDoubleClicked(list->currentItem());
  drain();
  check(config().suite.id == "snowfall" && page.isPreviewing(),
        "double click in follow loads chosen filesystem profile");
  fs.delay = "/first/profile.yaml";
  load("first");
  auto pendingProfile = std::move(fs.pending);
  check(bool(pendingProfile), "profile pending when follow clicked");
  button(QStringLiteral("跟随运行"))->click();
  pendingProfile(true, QByteArray("profile_id: first\nversion: 3"), {});
  drain();
  check(list->count() == 2 && config().suite.id == "running" && !page.isPreviewing(),
        "pending profile does not override follow");
  button(QStringLiteral("套件预览"))->click();
  drain();
  check(config().suite.id == "first", "return to preview");
  if (argc > 1)
  {
    TestFs samples;
    page.setVehicleFileServiceReady(false);
    page.setVehicleFileSystem(&samples);
    samples.sampleRoot = QString::fromLocal8Bit(argv[1]);
    page.setVehiclePerceptionConfigPath("workspace/config/perception/runtime.yaml");
    page.setVehicleFileServiceReady(true);
    drain();
    check(list->count() == 20 && config().suite.sourceName == "default_v2", "20 profiles + index");
    button(QStringLiteral("跟随运行"))->click();
    check(list->count() == 20 && !page.isPreviewing(), "follow retains all 20 profiles");
    for (int i = 0; i < list->count(); ++i)
    {
      const QString folder = list->item(i)->text().section('\n', 0, 0);
      load(folder);
      check(config().suite.sourceName == folder && !name->text().isEmpty(), folder);
    }
    auto capture = [&](const QString& file, int tab) {
      if (argc < 3) return;
      tabs->setCurrentIndex(tab);
      page.setAttribute(Qt::WA_DontShowOnScreen);
      page.show();
      drain();
      check(page.grab().save(file + ".png"), file);
    };
    load("eight_v2");
    check(qAbs(offset->value() + 0.9) < 0.0001 && config().directions.size() == 4 &&
          field("multiline.range_clip.max_x") == "6 m" &&
          field("multiline.ground_filter.max_tilt_deg").startsWith("15") &&
          field("route_work.clear_ms") == "200 ms" && field("fusion.rate_hz") == "10 Hz" &&
          field("schema_version") == "2" && field("route_work.enabled") == QStringLiteral("关闭"),
          "eight_v2 values");
    check(config().route.stopZone.boxes.size() == 1 && config().route.decelZone.boxes.size() == 1 &&
          qAbs(config().route.stopZone.boxes.first().centerX + 0.15) < 0.0001 &&
          qAbs(config().route.decelZone.boxes.first().centerX - 2.35) < 0.0001,
          "consecutive stop and decel boxes with negative offset");
    capture("eight", 3);
    load("special_snow_v2");
    check(table->item(0, 1) && table->item(0, 1)->text() == QStringLiteral("未配置"), "absent radar switch");
    check(field("multiline.main.pipeline.snow.enabled") == QStringLiteral("关闭") &&
          field("multiline.top.pipeline.snow.enabled") == QStringLiteral("开启") &&
          config().directions.isEmpty() && !config().route.enabled && offset->isHidden(), "snow");
    capture("snow", 1);
    load("special_rotation_v2");
    check(config().directions.size() == 1 && config().directions.first().id == "rear" &&
          table->rowCount() == 0 && field("body_3d.directions.rear.reference_point.x") == "-0.33 m" &&
          field("multiline.top.pipeline.snow.enabled").isEmpty(), "rotation");
    capture("rotation", 2);
    load("default_v2");
    capture("default", 0);
    capture("radar", 1);
    check(table->item(0, 1) && table->item(0, 1)->text() == QStringLiteral("开启"), "radar status");
    tabs->setCurrentIndex(2);
    page.show();
    drain();
    auto* rear = button(QStringLiteral("后方"));
    rear->click();
    check(rear->isChecked(), "segmented rear direction");
    check(field(QStringLiteral("body_3d.directions.rear.reference_point.x")) == "-0.33 m", "rear fields");
    auto* front = button(QStringLiteral("前方"));
    front->click();
    check(front->isChecked() && !rear->isChecked(), "segmented front direction");
    auto* collapse = button(QStringLiteral("全部折叠"));
    collapse->click();
    check(collapse->text() == QStringLiteral("全部展开"), "collapse all");
    collapse->click();
    check(collapse->text() == QStringLiteral("全部折叠"), "expand all");
    QWidget* propertyRow = nullptr;
    for (auto* label : tabs->currentWidget()->findChildren<QLabel*>())
    {
      if (label->property("yamlKey").toString().endsWith(".decel_box.length"))
      {
        propertyRow = label->parentWidget();
        break;
      }
    }
    check(propertyRow != nullptr, "property row");
    auto* scroll = qobject_cast<QScrollArea*>(tabs->currentWidget());
    scroll->ensureWidgetVisible(propertyRow);
    drain();
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(2, 2),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    app.sendEvent(propertyRow, &press);
    check(propertyHelpPopup(propertyRow) && propertyHelpPopup(propertyRow)->isVisible()
          && propertyRow->property("helpActive").toBool(), "click shows help and highlights row");
    QEvent leave(QEvent::Leave);
    app.sendEvent(propertyRow, &leave);
    check(!propertyHelpPopup(propertyRow)->isVisible() &&
          !propertyRow->property("helpActive").toBool(), "leave clears help and row highlight");
    const auto palette = ant_ui::ui::makeRegionPalette(QColor("#242c39"), QColor("#ffffff"), QColor("#1f7ce0"));
    page.applyUiTheme(palette, palette, palette);
    drain();
    check(page.styleSheet().contains("background: #242c39"), "active theme is applied");
    check(page.property("propertyHelpForeground").value<QColor>() == palette.foreground, "help uses theme");
    button(QStringLiteral("路线减速区"))->click();
    tabs->setCurrentIndex(3);
    check(button(QStringLiteral("路线减速区"))->isChecked(), "segmented route zone");
    tabs->setCurrentIndex(2);
    const PerceptionConfig beforePick = config();
    auto isolated = beforePick;
    isolated.route.enabled = false;
    isolated.directions = {beforePick.directions.first()};
    auto& oneDirection = isolated.directions.first();
    oneDirection.groups = {oneDirection.groups.first()};
    auto& oneGroup = oneDirection.groups.first();
    oneGroup.stopBoxes.clear();
    auto& box = oneGroup.decelBoxes.first();
    box.centerX = 0; box.centerY = 0; box.centerZ = 0.7;
    box.length = 2; box.width = 2; box.height = 2;
    page.scene()->setConfig(isolated);
    page.scene()->resetView();
    drain();
    tabs->setCurrentIndex(0);
    auto* scene = page.scene();
    check(scene->isOpenGLAvailable(), "OpenGL ready");
    QPointF point(scene->rect().center());
    QMouseEvent pickPress(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent pickRelease(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    app.sendEvent(scene, &pickPress);
    app.sendEvent(scene, &pickRelease);
    check(tabs->currentIndex() == 2, "click box navigates to its property tab");
    page.scene()->setConfig(beforePick);
    capture("panel-theme", 2);
    std::puts("PASS: segmented controls, collapsing, property help, theme changes and scene picking");
    page.controller()->startTrainingExample();
    check(!page.isPreviewing() && page.controller()->isTraining(), "enter training");
    button(QStringLiteral("套件预览"))->click();
    drain();
    check(page.isPreviewing() && config().suite.sourceName == "default_v2", "return from training");
    page.setVehicleLinkState(false);
    page.setVehicleFileSystem(nullptr);
    std::puts("PASS: 20 sample directories, all 8 property groups");
  }
  std::puts("PASS: preview lifecycle, version fallback, errors, live state, async cancellation");
  return 0;
}

