#include "ant_ui/perception/perception_page.h"
#include "ant_ui/perception/perception_protocol.h"
#include "ant_ui/perception/perception_scene_widget.h"
#include "ant_ui/ui/app_theme.h"
#include "perception_profile_fixture.h"

#include <QApplication>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QLabel>
#include <QHeaderView>
#include <QImage>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollBar>
#include <QStackedWidget>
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
  bool writeAtomically(const QString& path, const QByteArray& data,
                       const QByteArray& expectedHash, QString* error) override
  {
    check(path == "workspace/config/perception/weather.yaml", "only global weather can be written");
    return LocalFs::writeAtomically(path, data, expectedHash, error);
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
  const QString weatherPath = base + "/weather.yaml";
  const QByteArray originalWeather = QByteArray::fromHex("efbbbf") +
      QStringLiteral("# 全局天气\r\nweather:\r\n"
                     "  primary_source: rcs\r\n"
                     "  rain_levels:\r\n"
                     "    - {id: light, min_amount_mm: '1', keep: true}\r\n"
                     "    - {id: heavy, min_amount_mm: 8} # 原注释\r\n").toUtf8();
  put(weatherPath, originalWeather);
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
        check(label->toolTip().isEmpty(), "no instructional tooltip in the property panel");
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
  auto* filter = page.findChild<QLineEdit*>("suiteFilter");
  check(filter != nullptr, "suite filter exists");
  filter->setText("OLD");
  check(list->item(0) != nullptr && config().suite.id == "eight", "filter keeps current suite");
  int visibleCount = 0;
  for (int row = 0; row < list->count(); ++row)
    if (!list->item(row)->isHidden()) ++visibleCount;
  check(visibleCount == 1, "suite filter matches folder case-insensitively");
  filter->clear();
  tabs->setCurrentIndex(1);
  page.setAttribute(Qt::WA_DontShowOnScreen);
  page.show();
  drain();
  const auto checkRadarTable = [&]() {
    check(table->rowCount() == 6 && table->item(0, 0)->text() == "main" &&
          table->item(1, 0)->text() == "top" && table->item(5, 0)->text() == "bright",
          "six radar rows without duplicate labels");
    check(table->viewport()->height() >= table->verticalHeader()->length() &&
          table->verticalScrollBar()->maximum() == 0, "radar rows fit their table viewport");
  };
  checkRadarTable();
  auto* propertyPages = page.findChild<QStackedWidget*>("percPropertyPages");
  const int beforeWeather = tabs->currentIndex();
  button(QStringLiteral("天气规则"))->click();
  drain();
  auto* weatherPage = page.findChild<QWidget*>("percWeatherPage");
  check(weatherPage && propertyPages->currentWidget() == weatherPage &&
        tabs->currentIndex() == beforeWeather && config().suite.sourceName == "eight_v2",
        "global weather opens inline without changing the current suite");
  const auto checkWeatherTheme = [&](const QColor& background, const QColor& foreground) {
    const auto palette = ant_ui::ui::makeRegionPalette(background, foreground, QColor("#277dd1"));
    page.applyUiTheme(palette, palette, palette);
    drain();
    const QImage image = weatherPage->grab().toImage();
    check(!image.isNull() && image.pixelColor(image.width() / 2, image.height() - 8) == background,
          "visible weather background follows the current property theme");
  };
  checkWeatherTheme(QColor("#232b37"), QColor("#f0f3f7"));
  checkWeatherTheme(QColor("#eeeaef"), QColor("#20242a"));
  const auto thresholds = weatherPage->findChildren<QLineEdit*>();
  check(thresholds.size() == 2 && thresholds[0]->text() == "1" && thresholds[1]->text() == "8" &&
        thresholds[0]->isReadOnly(), "only rainfall fields, initially read-only");
  button(QStringLiteral("编辑雨量"))->click();
  auto* saveWeather = button(QStringLiteral("保存"));
  thresholds[0]->setText("9");
  saveWeather->click();
  check(fs.read("workspace/config/perception/weather.yaml") == originalWeather,
        "invalid threshold ordering rejected");
  thresholds[0]->setText("2.5");
  select("a_old");
  list->itemClicked(list->currentItem());
  drain();
  check(name->text() == "old" && thresholds[0]->text() == "2.5", "single click loads suite and keeps weather draft");
  saveWeather->click();
  drain();
  QByteArray expectedWeather = originalWeather;
  expectedWeather.replace("min_amount_mm: '1'", "min_amount_mm: '2.5'");
  check(thresholds[0]->isReadOnly() && fs.read("workspace/config/perception/weather.yaml") == expectedWeather,
        "only the rainfall scalar changes, preserving YAML bytes");
  button(QStringLiteral("编辑雨量"))->click();
  thresholds[0]->setText("3");
  const auto changedExternally = expectedWeather + "# external edit\r\n";
  put(weatherPath, changedExternally);
  saveWeather->click();
  drain();
  check(!thresholds[0]->isReadOnly() && fs.read("workspace/config/perception/weather.yaml") == changedExternally,
        "conflicting weather edit preserves remote file and draft");
  button(QStringLiteral("取消"))->click();
  button(QStringLiteral("套件参数"))->click();
  check(propertyPages->currentWidget() != weatherPage && tabs->currentIndex() == beforeWeather,
        "suite parameters restores the previously selected tab");
  load("eight_v2");
  checkRadarTable();
  page.hide();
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

  const QString localRoot = root.path() + "/local/perception";
  const QString localWeatherPath = localRoot + "/weather.yaml";
  QByteArray localWeather = originalWeather;
  localWeather.replace("id: light", "name: light");
  localWeather.replace("min_amount_mm: '1'", "min_amount_mm: '0.5'");
  put(localWeatherPath, localWeather);
  page.setPerceptionConfigRootsForTesting(localRoot, {});
  page.controller()->startTrainingExample();
  button(QStringLiteral("天气规则"))->click();
  auto* localRain = weatherPage->findChild<QLineEdit*>("weatherMinimumAmount0");
  check(localRain && localRain->text() == "0.5" && localRain->accessibleName().contains(QStringLiteral("小雨量")),
        "local training weather uses the local perception root while vehicle is connected");
  button(QStringLiteral("编辑雨量"))->click();
  localRain->setText("1.25");
  saveWeather->click();
  localWeather.replace("min_amount_mm: '0.5'", "min_amount_mm: '1.25'");
  check(localRain->isReadOnly() && LocalFs().read(localWeatherPath) == localWeather &&
        fs.read("workspace/config/perception/weather.yaml") == changedExternally,
        "local write only changes the local rainfall scalar");

  button(QStringLiteral("编辑雨量"))->click();
  localRain->setText("2");
  button(QStringLiteral("套件预览"))->click();
  drain();
  check(!saveWeather->isEnabled() && localRain->isReadOnly() &&
        LocalFs().read(localWeatherPath) == localWeather,
        "changing file source during edit prevents saving to either source");
  button(QStringLiteral("取消"))->click();
  page.setVehicleLinkState(false);
  drain();
  localRain = weatherPage->findChild<QLineEdit*>("weatherMinimumAmount0");
  check(localRain && localRain->text() == "1.25", "disconnected weather reads the local config");
  button(QStringLiteral("套件参数"))->click();
  page.setVehicleLinkState(true);
  page.setVehicleFileServiceReady(true);
  drain();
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
    PerceptionConfig training = config();
    for (auto& sensor : training.sensors) sensor.label = sensor.id;
    page.controller()->startTraining(training);
    check(!page.isPreviewing() && page.controller()->isTraining(), "enter training");
    checkRadarTable();
    button(QStringLiteral("套件预览"))->click();
    drain();
    check(page.isPreviewing() && config().suite.sourceName == "default_v2", "return from training");
    page.setVehicleLinkState(false);
    page.setVehicleFileSystem(nullptr);
    std::puts("PASS: 20 sample directories, all 8 property groups");
  }
  std::puts("PASS: radar table, local/vehicle rainfall editing, preview lifecycle and async cancellation");
  return 0;
}
