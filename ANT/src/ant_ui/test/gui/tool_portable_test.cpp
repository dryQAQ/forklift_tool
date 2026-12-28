/**
 * @file tool_portable_test.cpp
 * @brief W0 冒烟测试：工具业务层在无 ROS 构建下真的能跑
 *
 * 只覆盖"能不能用"的最小闭环：
 *   TXT 装载 → 导出 JSON v2 → 重新加载 → 生成 Marker
 *
 * 目的是把附录 L 的 W0 从"能编译"推进到"能工作"：
 * 一旦 compat 头与业务层语义不一致（字段错位、时间类型不符、
 * Marker 结构不对），这里会直接失败，而不是等到 W1 画图时才发现。
 */
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QColor>
#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include <string>

#include "forklift_nav_deploy/core/map_data.h"
#include "forklift_nav_deploy/export/txt_to_json_exporter.h"
#include "forklift_nav_deploy/json/json_map_document.h"
#include "forklift_nav_deploy/json/json_map_workspace.h"
#include "forklift_nav_deploy/json/json_rviz_marker_builder.h"
#include "forklift_nav_deploy/ui/signal_config_document.h"
#include "forklift_nav_deploy/ui/signal_config_paths.h"
#include "ant_ui/view/marker_conversion.h"
#include "ant_ui/view/marker_sink.h"
#include "ant_ui/view/marker_store.h"
#include <ros/node_handle.h>
#include "forklift_nav_deploy/loader/txt_loader.h"

#include "signal_config_fixtures.h"

namespace
{

// 由 CMake 注入，指向工具的样例地图目录（maps/load）。
QString sampleMapDirectory()
{
  return QStringLiteral(ANT_UI_TOOL_SAMPLE_MAP_DIR);
}

TEST(ToolPortable, TxtLoaderReadsSampleMap)
{
  const QString dir = sampleMapDirectory();
  if (!QDir(dir).exists())
  {
    GTEST_SKIP() << "样例地图目录不存在：" << dir.toStdString();
  }

  forklift_nav::MapData data;
  forklift_nav::TxtLoader loader;
  ASSERT_TRUE(loader.loadFromDirectory(dir.toStdString(), data));
  EXPECT_FALSE(data.stations.empty());

  bool hasFloor1 = false;
  bool hasFloor2 = false;
  for (const auto& station : data.stations)
  {
    hasFloor1 = hasFloor1 || station.floor == 1;
    hasFloor2 = hasFloor2 || station.floor == 2;
  }
  EXPECT_TRUE(hasFloor1);
  EXPECT_TRUE(hasFloor2);
}

TEST(ToolPortable, TxtExportJsonRoundTrip)
{
  const QString dir = sampleMapDirectory();
  if (!QDir(dir).exists())
  {
    GTEST_SKIP() << "样例地图目录不存在：" << dir.toStdString();
  }

  forklift_nav::MapData data;
  forklift_nav::TxtLoader loader;
  ASSERT_TRUE(loader.loadFromDirectory(dir.toStdString(), data));

  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());

  // 库位几何是 schema_v2 的必填项：工具界面里由对话框补录，
  // 无界面导出时必须显式给出，否则导出会被拒绝（这是工具的既有校验）。
  forklift_nav::TxtJsonExportOptions options;
  options.stockLength = 1.2;
  options.stockWidth = 1.0;
  options.stockHeight = 0.15;

  forklift_nav::TxtToJsonExporter exporter;
  const forklift_nav::ExportResult result = exporter.exportMap(data, temp.path(), options);
  ASSERT_TRUE(result.success) << result.error.toStdString();

  forklift_nav::jsonv2::JsonMapWorkspace workspace;
  QString error;
  ASSERT_TRUE(workspace.loadDirectory(result.outputDirectory, &error)) << error.toStdString();
  EXPECT_TRUE(workspace.hasDocument());

  // 导出再导入的节点数应与 TXT 站点数一致。
  EXPECT_EQ(static_cast<std::size_t>(workspace.document().nodes.size()), data.stations.size());
}

TEST(ToolPortable, MarkerBuilderHandlesEmptyDocument)
{
  forklift_nav::jsonv2::JsonMapWorkspace workspace;
  workspace.newDocument();

  // 空地图也必须能安全生成；坐标框统一使用 map 系。
  const auto markers = forklift_nav::jsonv2::buildEditorMarkers(
      workspace.document(), 1, ros::Time::now());
  for (const auto& marker : markers.markers)
  {
    EXPECT_EQ(marker.header.frame_id, "map");
  }
}

TEST(ToolPortable, CompatMarkerLayoutIsUsable)
{
  visualization_msgs::Marker marker;
  marker.type = visualization_msgs::Marker::ARROW;
  marker.action = visualization_msgs::Marker::ADD;
  marker.header.frame_id = "map";
  marker.header.stamp = ros::Time::now();
  marker.pose.position.x = 1.0;
  marker.pose.orientation.w = 1.0;
  marker.scale.x = 0.5;
  marker.color.r = 1.0f;
  marker.color.a = 1.0f;
  marker.text = "N001";

  EXPECT_EQ(marker.type, visualization_msgs::Marker::ARROW);
  EXPECT_FLOAT_EQ(marker.scale.x, 0.5);
  EXPECT_EQ(marker.text, "N001");
  EXPECT_FALSE(marker.header.stamp.isZero());
}

// W1 门槛：工具自己的 Marker 生成器输出，能被视图层直接消费。
TEST(ToolPortable, ToolMarkersConvertToViewGeometry)
{
  const QString dir = sampleMapDirectory();
  if (!QDir(dir).exists())
  {
    GTEST_SKIP() << "样例地图目录不存在：" << dir.toStdString();
  }

  forklift_nav::MapData data;
  forklift_nav::TxtLoader loader;
  ASSERT_TRUE(loader.loadFromDirectory(dir.toStdString(), data));

  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  forklift_nav::TxtJsonExportOptions options;
  options.stockLength = 1.2;
  options.stockWidth = 1.0;
  options.stockHeight = 0.15;
  forklift_nav::TxtToJsonExporter exporter;
  const auto exported = exporter.exportMap(data, temp.path(), options);
  ASSERT_TRUE(exported.success) << exported.error.toStdString();

  forklift_nav::jsonv2::JsonMapWorkspace workspace;
  QString error;
  ASSERT_TRUE(workspace.loadDirectory(exported.outputDirectory, &error)) << error.toStdString();

  const auto rosMarkers =
      forklift_nav::jsonv2::buildEditorMarkers(workspace.document(), 1, ros::Time::now());
  ASSERT_FALSE(rosMarkers.markers.empty()) << "工具在该楼层应生成站点/路径图元";

  const auto viewMarkers = ant_ui::view::fromRosMarkerArray(rosMarkers);
  ASSERT_EQ(viewMarkers.size(), rosMarkers.markers.size());

  ant_ui::view::MarkerStore store;
  store.apply(viewMarkers);
  const auto geometry = store.build();

  EXPECT_FALSE(geometry.spheres.isEmpty()) << "站点应以球体出现";
  EXPECT_FALSE(geometry.texts.isEmpty()) << "站点名应产生文字标签";
  EXPECT_GT(geometry.totalPrimitives(), 0);
}

// W2 门槛：工具的 handler 用 ros::Publisher 发 Marker，
// 单进程形态下必须能落到 MarkerSink（不经过任何序列化或网络）。
TEST(ToolPortable, PublisherRoutesMarkersIntoSink)
{
  QString receivedTopic;
  int receivedMarkers = 0;
  int batches = 0;

  ant_ui::view::MarkerSink::install(
      [&](const QString& topic, const QVector<ant_ui::view::MapMarker>& markers) {
        receivedTopic = topic;
        receivedMarkers = markers.size();
        ++batches;
      });

  {
    // 与工具 handler 完全一致的用法
    ros::NodeHandle nh;
    ros::Publisher publisher =
        nh.advertise<visualization_msgs::MarkerArray>("selection_highlight_markers", 10, true);
    ASSERT_TRUE(static_cast<bool>(publisher));

    visualization_msgs::MarkerArray array;
    visualization_msgs::Marker marker;
    marker.ns = "selection";
    marker.id = 1;
    marker.type = visualization_msgs::Marker::SPHERE;
    marker.action = visualization_msgs::Marker::ADD;
    marker.scale.x = 0.5;
    marker.color.a = 1.0f;
    array.markers.push_back(marker);

    publisher.publish(array);

    // DELETEALL 也要能透传（工具用它清高亮）
    visualization_msgs::MarkerArray clear;
    visualization_msgs::Marker clearAll;
    clearAll.action = visualization_msgs::Marker::DELETEALL;
    clear.markers.push_back(clearAll);
    publisher.publish(clear);
  }

  ant_ui::view::MarkerSink::uninstall();

  EXPECT_EQ(batches, 2);
  EXPECT_EQ(receivedTopic, QStringLiteral("selection_highlight_markers"));
  EXPECT_EQ(receivedMarkers, 1);
  EXPECT_GE(ant_ui::view::MarkerSink::deliveredBatches(), 2);
}

TEST(ToolPortable, ParamStoreReplacesRospy)
{
  ant_ui::compat::paramStore()["pointcloud_decimation"] = "5";
  ant_ui::compat::paramStore()["editor/active"] = "true";

  ros::NodeHandle nh;
  int decimation = 0;
  EXPECT_TRUE(nh.getParam("pointcloud_decimation", decimation));
  EXPECT_EQ(decimation, 5);

  bool active = false;
  EXPECT_TRUE(nh.getParam("editor/active", active));
  EXPECT_TRUE(active);

  int missing = 7;
  EXPECT_FALSE(nh.param("no/such/param", missing, 7));
  EXPECT_EQ(missing, 7);  // 与 ROS 语义一致：缺参数保留原值
}

// ---------------------------------------------------------------------------
// 站点标签：默认只显示站点 ID；show_stock_label=true 才带库位名称/编号
// ---------------------------------------------------------------------------

QStringList stationLabelTexts(const visualization_msgs::MarkerArray& array)
{
  QStringList texts;
  for (const auto& marker : array.markers)
  {
    if (marker.ns == "json_v2_editor_labels")
    {
      texts.append(QString::fromStdString(marker.text));
    }
  }
  return texts;
}

const visualization_msgs::Marker* firstStationLabel(
    const visualization_msgs::MarkerArray& array)
{
  for (const auto& marker : array.markers)
  {
    if (marker.ns == "json_v2_editor_labels")
    {
      return &marker;
    }
  }
  return nullptr;
}

/** @brief 一个站点 + 一条 STOCK 绑定；名称/编号/属性名按参数填入。 */
forklift_nav::jsonv2::JsonMapDocument makeStockLabelDocument(
    const QString& shelfName, const QString& shelfCode, const QString& pointName,
    const QString& nodeName, bool withGeometry = false)
{
  using namespace forklift_nav::jsonv2;
  JsonMapDocument document;
  JsonNode node;
  node.id = QStringLiteral("N001");
  node.name = nodeName;
  node.floor = 1;
  document.nodes.append(node);

  JsonBinding binding;
  binding.pointId = QStringLiteral("N001");
  binding.pointName = pointName;
  JsonStockBinding stock;
  if (withGeometry)
  {
    JsonGeometry geometry;
    geometry.size = JsonPoint{1.2, 1.0, 0.2};
    stock.geometry = geometry;
  }
  if (!shelfName.isEmpty())
  {
    stock.stockProperties.insert(QStringLiteral("shelfName"), shelfName);
  }
  if (!shelfCode.isEmpty())
  {
    stock.stockProperties.insert(QStringLiteral("shelfCode"), shelfCode);
  }
  binding.payload = stock;
  document.bindings.append(binding);
  return document;
}

bool hasStockGeometryLabel(const visualization_msgs::MarkerArray& array)
{
  for (const auto& marker : array.markers)
  {
    if (marker.ns == "json_v2_editor_stock_geometry_label")
    {
      return true;
    }
  }
  return false;
}

TEST(ToolPortable, StationLabelHidesStockNameByDefault)
{
  using namespace forklift_nav::jsonv2;
  const JsonMapDocument document =
      makeStockLabelDocument(QStringLiteral("Cc5"), QString(), QString(), QStringLiteral("节点1"));
  for (const auto mode : {JsonMarkerRenderMode::Batched, JsonMarkerRenderMode::Legacy})
  {
    const auto array =
        buildEditorMarkers(document, 1, ros::Time::now(), JsonRenderOverlay(), mode);
    EXPECT_EQ(stationLabelTexts(array).join(QLatin1Char('|')), QStringLiteral("N001"))
        << "默认不显示库位名称/编号，站点标签只保留站点 ID";
  }
}

TEST(ToolPortable, StationLabelShowsStockNameWhenEnabled)
{
  using namespace forklift_nav::jsonv2;
  const JsonMarkerStyle previous = markerStyle();
  JsonMarkerStyle enabled = previous;
  enabled.showStockLabel = true;
  setMarkerStyle(enabled);

  const JsonMapDocument document =
      makeStockLabelDocument(QStringLiteral("Cc5"), QString(), QString(), QStringLiteral("节点1"));
  for (const auto mode : {JsonMarkerRenderMode::Batched, JsonMarkerRenderMode::Legacy})
  {
    const auto array =
        buildEditorMarkers(document, 1, ros::Time::now(), JsonRenderOverlay(), mode);
    EXPECT_EQ(stationLabelTexts(array).join(QLatin1Char('|')), QStringLiteral("N001(Cc5)"))
        << "show_stock_label=true 时恢复 ID(库位名称)，并优先于节点名";
  }

  setMarkerStyle(previous);
}

TEST(ToolPortable, StationLabelStockNameFallbacksWhenEnabled)
{
  using namespace forklift_nav::jsonv2;
  const JsonMarkerStyle previous = markerStyle();
  JsonMarkerStyle enabled = previous;
  enabled.showStockLabel = true;
  setMarkerStyle(enabled);

  auto labelsOf = [](const JsonMapDocument& document) {
    const auto array = buildEditorMarkers(document, 1, ros::Time::now(), JsonRenderOverlay(),
                                          JsonMarkerRenderMode::Batched);
    return stationLabelTexts(array).join(QLatin1Char('|'));
  };

  EXPECT_EQ(labelsOf(makeStockLabelDocument(QString(), QStringLiteral("C1"), QString(), QString())),
            QStringLiteral("N001(C1)"))
      << "shelfName 为空时回退 shelfCode";
  EXPECT_EQ(
      labelsOf(makeStockLabelDocument(QString(), QString(), QStringLiteral("库位A1"), QString())),
      QStringLiteral("N001(库位A1)"))
      << "库位名称/编号都为空时回退属性点名称";

  JsonMapDocument plain;
  JsonNode node;
  node.id = QStringLiteral("N001");
  node.name = QStringLiteral("站点A");
  node.floor = 1;
  plain.nodes.append(node);
  EXPECT_EQ(labelsOf(plain), QStringLiteral("N001(站点A)"))
      << "没有 STOCK 绑定时仍显示节点名";

  // 名称与 ID 相同不重复括号（库位名 = 站点 ID）。
  EXPECT_EQ(labelsOf(makeStockLabelDocument(QStringLiteral("N001"), QString(), QString(), QString())),
            QStringLiteral("N001"))
      << "库位名称与 ID 相同时只显示一次";

  // 空边界的 STOCK 绑定：没有任何名称时只显示 ID。
  EXPECT_EQ(labelsOf(makeStockLabelDocument(QString(), QString(), QString(), QString())),
            QStringLiteral("N001"));

  setMarkerStyle(previous);
}

TEST(ToolPortable, StockGeometryLabelFollowsShowStockLabel)
{
  using namespace forklift_nav::jsonv2;
  const JsonMarkerStyle previous = markerStyle();
  JsonMarkerStyle style = previous;
  style.showStockLabel = false;
  setMarkerStyle(style);

  const JsonMapDocument document =
      makeStockLabelDocument(QStringLiteral("Cc5"), QString(), QString(), QString(), true);
  for (const auto mode : {JsonMarkerRenderMode::Batched, JsonMarkerRenderMode::Legacy})
  {
    EXPECT_FALSE(hasStockGeometryLabel(
                     buildEditorMarkers(document, 1, ros::Time::now(), JsonRenderOverlay(), mode)))
        << "默认不显示库位框上方的库位名/编号";
  }

  style.showStockLabel = true;
  setMarkerStyle(style);
  for (const auto mode : {JsonMarkerRenderMode::Batched, JsonMarkerRenderMode::Legacy})
  {
    EXPECT_TRUE(hasStockGeometryLabel(
                    buildEditorMarkers(document, 1, ros::Time::now(), JsonRenderOverlay(), mode)))
        << "show_stock_label=true 时保留库位框上方的库位名";
  }

  setMarkerStyle(previous);
}

TEST(ToolPortable, StationLabelColorDefaultsAndOverrides)
{
  using namespace forklift_nav::jsonv2;

  const JsonMarkerStyle savedStyle = markerStyle();
  setMarkerStyle(JsonMarkerStyle());

  auto& store = ant_ui::compat::paramStore();
  const auto previous = store.find("label_color");
  const bool hadPrevious = previous != store.end();
  const std::string previousValue = hadPrevious ? previous->second : std::string();

  const auto labelColorOf = [](const JsonMapDocument& document) {
    const auto array = buildEditorMarkers(document, 1, ros::Time::now(), JsonRenderOverlay(),
                                          JsonMarkerRenderMode::Batched);
    const visualization_msgs::Marker* label = firstStationLabel(array);
    EXPECT_NE(label, nullptr);
    return label != nullptr ? QColor::fromRgbF(label->color.r, label->color.g, label->color.b)
                            : QColor();
  };

  const JsonMapDocument stockDocument =
      makeStockLabelDocument(QStringLiteral("Cc5"), QString(), QString(), QString());
  QColor color = labelColorOf(stockDocument);
  EXPECT_NEAR(color.redF(), 0x39 / 255.0, 0.01) << "默认站点名颜色应为 #396059";
  EXPECT_NEAR(color.greenF(), 0x28 / 255.0, 0.01);
  EXPECT_NEAR(color.blueF(), 0xa9 / 255.0, 0.01);

  store["label_color"] = "#112233";
  reloadMarkerStyle();
  color = labelColorOf(stockDocument);
  EXPECT_NEAR(color.redF(), 0x11 / 255.0, 0.01) << "label_color 配置应覆盖默认色";
  EXPECT_NEAR(color.greenF(), 0x22 / 255.0, 0.01);
  EXPECT_NEAR(color.blueF(), 0x33 / 255.0, 0.01);

  // 非法颜色只告警并回退默认，不影响生成。
  store["label_color"] = "not-a-color";
  reloadMarkerStyle();
  color = labelColorOf(stockDocument);
  EXPECT_NEAR(color.redF(), 0x9f / 255.0, 0.01) << "非法 label_color 应回退默认色";

  if (hadPrevious)
  {
    store["label_color"] = previousValue;
  }
  else
  {
    store.erase("label_color");
  }
  reloadMarkerStyle();
  setMarkerStyle(savedStyle);
}

TEST(ToolPortable, StationLabelDeltaHidesStockNameByDefault)
{
  using namespace forklift_nav::jsonv2;
  const JsonMapDocument document =
      makeStockLabelDocument(QStringLiteral("Cc5"), QString(), QString(), QString());
  for (const auto mode : {JsonMarkerRenderMode::Batched, JsonMarkerRenderMode::Legacy})
  {
    const auto delta = buildEditorNodeDeltaMarkers(
        document, 1, ros::Time::now(), QStringList{QStringLiteral("N001")},
        JsonRenderOverlay(), mode);
    EXPECT_EQ(stationLabelTexts(delta).join(QLatin1Char('|')), QStringLiteral("N001"))
        << "增量 Marker 默认也只显示站点 ID";
  }
}

TEST(ToolPortable, StationLabelDeltaUsesStockNameWhenEnabled)
{
  using namespace forklift_nav::jsonv2;
  const JsonMarkerStyle previous = markerStyle();
  JsonMarkerStyle enabled = previous;
  enabled.showStockLabel = true;
  setMarkerStyle(enabled);

  const JsonMapDocument document =
      makeStockLabelDocument(QStringLiteral("Cc5"), QString(), QString(), QString());
  for (const auto mode : {JsonMarkerRenderMode::Batched, JsonMarkerRenderMode::Legacy})
  {
    const auto delta = buildEditorNodeDeltaMarkers(
        document, 1, ros::Time::now(), QStringList{QStringLiteral("N001")},
        JsonRenderOverlay(), mode);
    EXPECT_EQ(stationLabelTexts(delta).join(QLatin1Char('|')), QStringLiteral("N001(Cc5)"))
        << "show_stock_label=true 时增量 Marker 也带库位名称";
  }

  setMarkerStyle(previous);
}

}  // namespace

namespace
{

/** @brief 内存文件系统：模拟车体文件访问，记录写入内容与期望哈希。 */
struct FakeSignalFiles
{
  QHash<QString, QByteArray> files;
  QHash<QString, QByteArray> writes;
  QHash<QString, QByteArray> expected;
  QString failPath;
  QString failMessage;

  forklift_nav::SignalConfigFileAccess access()
  {
    forklift_nav::SignalConfigFileAccess result;
    result.read = [this](const QString& path, QByteArray* bytes, QString* error) {
      if (!files.contains(path))
      {
        if (error != nullptr) *error = QStringLiteral("not-found：%1").arg(path);
        return false;
      }
      *bytes = files.value(path);
      return true;
    };
    result.write = [this](const QString& path, const QByteArray& bytes,
                          const QByteArray& expectedSha256, QString* error) {
      if (path == failPath)
      {
        if (error != nullptr) *error = failMessage;
        return false;
      }
      writes.insert(path, bytes);
      expected.insert(path, expectedSha256);
      files.insert(path, bytes);
      return true;
    };
    return result;
  }
};

const QString kSignalOutputs = QStringLiteral("/vehicle/config/signal_outputs_light_strip.yaml");
const QString kStateConstraints = QStringLiteral("/vehicle/config/legacy_state_constraints.yaml");

void prepareSignalFiles(FakeSignalFiles* fake)
{
  fake->files.insert(kSignalOutputs, ant_ui::test::signalOutputsYaml().toUtf8());
  fake->files.insert(kStateConstraints, ant_ui::test::stateConstraintsYaml().toUtf8());
}

bool createFile(const QString& path)
{
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write("x") == 1;
}

}  // namespace

TEST(ToolPortable, SignalConfigDocumentUsesInjectedRemoteAccess)
{
  FakeSignalFiles fake;
  prepareSignalFiles(&fake);
  const QByteArray originalHash =
      QCryptographicHash::hash(fake.files.value(kSignalOutputs), QCryptographicHash::Sha256);

  forklift_nav::SignalConfigDocument document;
  document.setFileAccess(fake.access());
  ASSERT_TRUE(document.hasFileAccess());

  QString error;
  ASSERT_TRUE(document.load(kSignalOutputs, kStateConstraints, &error)) << error.toStdString();
  EXPECT_EQ(document.signalPath(), kSignalOutputs);
  EXPECT_EQ(document.constraintsPath(), kStateConstraints);
  EXPECT_FALSE(document.isDirty());

  document.setSignalValue(QStringList{QStringLiteral("outputs"), QStringLiteral("C2500007"),
                                      QStringLiteral("rank")},
                          YAML::Node(2));
  ASSERT_TRUE(document.isDirty());
  ASSERT_TRUE(document.save(&error)) << error.toStdString();
  EXPECT_FALSE(document.isDirty()) << "保存成功后基线应更新";

  // 只改了声光输出：只写这一份，且 expectedSha256 是加载时的内容。
  ASSERT_EQ(fake.writes.size(), 1);
  EXPECT_TRUE(fake.writes.contains(kSignalOutputs));
  EXPECT_EQ(fake.expected.value(kSignalOutputs), originalHash);
  EXPECT_TRUE(QString::fromUtf8(fake.writes.value(kSignalOutputs)).contains(QStringLiteral("rank: 2")));
}

TEST(ToolPortable, SignalConfigDocumentRemoteConflictKeepsEdits)
{
  FakeSignalFiles fake;
  prepareSignalFiles(&fake);
  fake.failPath = kSignalOutputs;
  fake.failMessage = QStringLiteral("conflict：车体文件已被改动");

  forklift_nav::SignalConfigDocument document;
  document.setFileAccess(fake.access());
  QString error;
  ASSERT_TRUE(document.load(kSignalOutputs, kStateConstraints, &error)) << error.toStdString();
  document.setSignalValue(QStringList{QStringLiteral("outputs"), QStringLiteral("C2500007"),
                                      QStringLiteral("rank")},
                          YAML::Node(3));

  EXPECT_FALSE(document.save(&error));
  EXPECT_TRUE(error.contains(QStringLiteral("conflict"))) << error.toStdString();
  EXPECT_TRUE(document.isDirty()) << "冲突后不能把改动当已保存";
  EXPECT_EQ(document.signal()["outputs"]["C2500007"]["rank"].as<int>(), 3);
  EXPECT_TRUE(fake.writes.isEmpty());
}

TEST(ToolPortable, SignalConfigDocumentRemotePartialSaveReportsSecondFile)
{
  FakeSignalFiles fake;
  prepareSignalFiles(&fake);
  fake.failPath = kStateConstraints;
  fake.failMessage = QStringLiteral("write-failed");

  forklift_nav::SignalConfigDocument document;
  document.setFileAccess(fake.access());
  QString error;
  ASSERT_TRUE(document.load(kSignalOutputs, kStateConstraints, &error)) << error.toStdString();
  document.setSignalValue(QStringList{QStringLiteral("outputs"), QStringLiteral("C2500007"),
                                      QStringLiteral("rank")},
                          YAML::Node(4));
  document.setConstraintValue(QStringList{QStringLiteral("states"), QStringLiteral("C2500007"),
                                          QStringLiteral("min_active_ms")},
                              YAML::Node(20));

  EXPECT_FALSE(document.save(&error));
  EXPECT_TRUE(error.contains(QStringLiteral("业务约束"))) << error.toStdString();
  EXPECT_TRUE(document.isDirty());
  ASSERT_EQ(fake.writes.size(), 1) << "第一份已写入，只是第二份失败";
  EXPECT_TRUE(fake.writes.contains(kSignalOutputs));

  // 重试：第一份基线已提交，只写第二份。
  fake.failPath.clear();
  fake.writes.clear();
  fake.expected.clear();
  ASSERT_TRUE(document.save(&error)) << error.toStdString();
  EXPECT_FALSE(document.isDirty());
  ASSERT_EQ(fake.writes.size(), 1);
  EXPECT_TRUE(fake.writes.contains(kStateConstraints));
}

TEST(ToolPortable, SignalConfigDefaultsPreferVehicleWorkspace)
{
  QTemporaryDir home;
  ASSERT_TRUE(home.isValid());
  const QDir sensor(home.filePath(QStringLiteral("work/workspace/config/sensor")));
  ASSERT_TRUE(QDir().mkpath(sensor.absolutePath()));
  const QString outputs = sensor.absoluteFilePath(QStringLiteral("signal_outputs_light_strip.yaml"));
  const QString constraints =
      sensor.absoluteFilePath(QStringLiteral("legacy_state_constraints.yaml"));
  ASSERT_TRUE(createFile(outputs));
  ASSERT_TRUE(createFile(constraints));

  // 包目录不存在 = ant_ui 的典型环境（没有 roslaunch / 工作区布局）。
  const forklift_nav::SignalConfigPaths paths = forklift_nav::findDefaultSignalConfigPaths(
      home.filePath(QStringLiteral("no-such-package")), home.path());
  EXPECT_EQ(paths.outputs, outputs);
  EXPECT_EQ(paths.constraints, constraints);
}

TEST(ToolPortable, SignalConfigDefaultsFallBackToVehicleWorkspace)
{
  QTemporaryDir home;
  ASSERT_TRUE(home.isValid());
  const forklift_nav::SignalConfigPaths paths =
      forklift_nav::findDefaultSignalConfigPaths(QString(), home.path());
  const QDir workspace(home.filePath(QStringLiteral("work/workspace")));
  EXPECT_EQ(paths.outputs,
            workspace.absoluteFilePath(
                QStringLiteral("config/sensor/signal_outputs_light_strip.yaml")));
  EXPECT_EQ(paths.constraints,
            workspace.absoluteFilePath(
                QStringLiteral("config/sensor/legacy_state_constraints.yaml")));
}

TEST(ToolPortable, SignalConfigDefaultsLoadLocalVehicleWorkspace)
{
  QTemporaryDir home;
  ASSERT_TRUE(home.isValid());
  const QDir sensor(home.filePath(QStringLiteral("work/workspace/config/sensor")));
  ASSERT_TRUE(QDir().mkpath(sensor.absolutePath()));
  const QString outputs = sensor.absoluteFilePath(QStringLiteral("signal_outputs_light_strip.yaml"));
  const QString constraints =
      sensor.absoluteFilePath(QStringLiteral("legacy_state_constraints.yaml"));
  {
    QFile file(outputs);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(ant_ui::test::signalOutputsYaml().toUtf8());
  }
  {
    QFile file(constraints);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(ant_ui::test::stateConstraintsYaml().toUtf8());
  }

  // 与「车体配置」本机模式一致：默认解析出的路径必须真的能加载（无注入文件访问）。
  const forklift_nav::SignalConfigPaths paths =
      forklift_nav::findDefaultSignalConfigPaths(QString(), home.path());
  ASSERT_EQ(paths.outputs, outputs);
  ASSERT_EQ(paths.constraints, constraints);
  forklift_nav::SignalConfigDocument document;
  QString error;
  ASSERT_TRUE(document.load(paths.outputs, paths.constraints, &error)) << error.toStdString();
  EXPECT_TRUE(document.isLoaded());
  EXPECT_FALSE(document.isDirty());
}

TEST(ToolPortable, SignalConfigDefaultsKeepWorkspaceSrcLayout)
{
  QTemporaryDir home;
  QTemporaryDir catkin;
  ASSERT_TRUE(home.isValid());
  ASSERT_TRUE(catkin.isValid());
  ASSERT_TRUE(createFile(catkin.filePath(QStringLiteral(".catkin_workspace"))));

  const QDir signal(catkin.filePath(QStringLiteral("src/signal_controller/config")));
  const QDir business(catkin.filePath(QStringLiteral("src/business_status/config")));
  ASSERT_TRUE(QDir().mkpath(signal.absolutePath()));
  ASSERT_TRUE(QDir().mkpath(business.absolutePath()));
  const QString outputs = signal.absoluteFilePath(QStringLiteral("signal_outputs_light_strip.yaml"));
  const QString constraints =
      business.absoluteFilePath(QStringLiteral("legacy_state_constraints.yaml"));
  ASSERT_TRUE(createFile(outputs));
  ASSERT_TRUE(createFile(constraints));

  const forklift_nav::SignalConfigPaths paths = forklift_nav::findDefaultSignalConfigPaths(
      catkin.filePath(QStringLiteral("src/forklift_nav_deploy")), home.path());
  EXPECT_EQ(paths.outputs, outputs);
  EXPECT_EQ(paths.constraints, constraints);
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  // 工具业务层里有 QObject（MapManager / JsonMapWorkspace），需要一个应用实例。
  // 用 QCoreApplication 而非 QApplication：本测试不创建任何控件，可在无显示环境跑。
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}
