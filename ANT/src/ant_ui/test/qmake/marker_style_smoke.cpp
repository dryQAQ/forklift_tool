// ============================================================================
// Marker 样式冒烟（需求 7/8/9/15）：不依赖 GTest / CMake / 桌面会话。
//
// 用法：
//   qmake marker_style_smoke.pro && mingw32-make
//   set QT_QPA_PLATFORM=offscreen && release\marker_style_smoke.exe
//
// 覆盖：站点/路线默认配色、line_width、曲线边线宽、停止点/充电点标识图标请求
// （标签旁图标，不改站点形状）、增量更新先删旧图标、对接点方框（不生成文字标签）、
// 跨层不绘制、配置改色后 reloadMarkerStyle() 生效，以及库位名/编号默认不上
// 画布（show_stock_label=true 才恢复）。
// 退出码 0 = 全部通过。
// ============================================================================
#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>
#include <string>

#include "ant_ui/storage/config_store.h"
#include "ant_ui/view/marker_conversion.h"
#include "ant_ui/view/marker_store.h"
#include "forklift_nav_deploy/json/json_map_document.h"
#include "forklift_nav_deploy/json/json_rviz_marker_builder.h"

namespace
{
int gFail = 0;

void expect(bool ok, const QString& what)
{
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what.toUtf8().constData());
  if (!ok)
  {
    ++gFail;
  }
}

bool almostEqual(double a, double b, double eps = 1e-6)
{
  return std::fabs(a - b) <= eps;
}

const visualization_msgs::Marker* findByNs(const visualization_msgs::MarkerArray& array,
                                           const char* ns, int type)
{
  for (const visualization_msgs::Marker& marker : array.markers)
  {
    if (marker.ns == ns && marker.type == type)
    {
      return &marker;
    }
  }
  return nullptr;
}

const visualization_msgs::Marker* findStationIcon(const visualization_msgs::MarkerArray& array,
                                                   const std::string& text)
{
  for (const visualization_msgs::Marker& marker : array.markers)
  {
    if (marker.ns == "json_v2_editor_station_icons" &&
        marker.type == visualization_msgs::Marker::TEXT_VIEW_FACING &&
        marker.text == text)
    {
      return &marker;
    }
  }
  return nullptr;
}

int countStationIcons(const visualization_msgs::MarkerArray& array)
{
  int count = 0;
  for (const visualization_msgs::Marker& marker : array.markers)
  {
    if (marker.ns == "json_v2_editor_station_icons" &&
        marker.action != visualization_msgs::Marker::DELETE)
    {
      ++count;
    }
  }
  return count;
}

int countMarkers(const visualization_msgs::MarkerArray& array, const char* ns, int type)
{
  int count = 0;
  for (const visualization_msgs::Marker& marker : array.markers)
  {
    if (marker.ns == ns && marker.type == type &&
        marker.action != visualization_msgs::Marker::DELETE)
    {
      ++count;
    }
  }
  return count;
}

const visualization_msgs::Marker* findConnectLabel(const visualization_msgs::MarkerArray& array)
{
  for (const visualization_msgs::Marker& marker : array.markers)
  {
    if (marker.ns == "json_v2_editor_connect_labels")
    {
      return &marker;
    }
  }
  return nullptr;
}

bool markerContainsPoint(const visualization_msgs::Marker& marker, double x, double y)
{
  const double yaw = 2.0 * std::atan2(marker.pose.orientation.z,
                                      marker.pose.orientation.w);
  const double dx = x - marker.pose.position.x;
  const double dy = y - marker.pose.position.y;
  const double localX = std::cos(yaw) * dx + std::sin(yaw) * dy;
  const double localY = -std::sin(yaw) * dx + std::cos(yaw) * dy;
  return std::fabs(localX) <= marker.scale.x * 0.5 + 1e-6 &&
         std::fabs(localY) <= marker.scale.y * 0.5 + 1e-6;
}

QString stationLabelText(const visualization_msgs::MarkerArray& array)
{
  for (const visualization_msgs::Marker& marker : array.markers)
  {
    if (marker.ns == "json_v2_editor_labels")
    {
      return QString::fromStdString(marker.text);
    }
  }
  return QString();
}

bool hasStockGeometryLabel(const visualization_msgs::MarkerArray& array)
{
  for (const visualization_msgs::Marker& marker : array.markers)
  {
    if (marker.ns == "json_v2_editor_stock_geometry_label")
    {
      return true;
    }
  }
  return false;
}

QString colorName(const std_msgs::ColorRGBA& color)
{
  return QColor::fromRgbF(color.r, color.g, color.b).name();
}

forklift_nav::jsonv2::JsonMapDocument sampleDocument()
{
  using namespace forklift_nav::jsonv2;
  JsonMapDocument document;
  for (int index = 0; index < 4; ++index)
  {
    JsonNode node;
    node.id = QStringLiteral("N%1").arg(index + 1);
    node.name = node.id;
    node.floor = 1;
    node.position.x = 5.0 * index;
    document.nodes.push_back(node);
  }
  JsonEdge straight;
  straight.id = qint64(1);
  straight.from = QStringLiteral("N1");
  straight.to = QStringLiteral("N2");
  straight.types = QStringList{QStringLiteral("standard")};
  document.edges.push_back(straight);

  JsonEdge curveEdge;
  curveEdge.id = qint64(2);
  curveEdge.from = QStringLiteral("N2");
  curveEdge.to = QStringLiteral("N3");
  curveEdge.types = QStringList{QStringLiteral("standard")};
  JsonCurve curve;
  curve.sampleDistance = 0.5;
  curve.controlPoints = QVector<JsonPoint>{JsonPoint{6.5, 1.2, 0.0}, JsonPoint{8.0, 1.2, 0.0}};
  curveEdge.curve = curve;
  document.edges.push_back(curveEdge);

  JsonBinding charge;
  charge.pointId = QStringLiteral("N1");
  charge.type = QStringLiteral("CHARGE");
  charge.payload = JsonChargeBinding();
  document.bindings.push_back(charge);

  JsonBinding stop;
  stop.pointId = QStringLiteral("N2");
  stop.type = QStringLiteral("STOP");
  stop.payload = JsonStopBinding();
  document.bindings.push_back(stop);

  // 需求 2：属性方框尺寸/朝向与同站点库位 geometry 一致。
  JsonBinding chargeStock;
  chargeStock.pointId = QStringLiteral("N1");
  chargeStock.type = QStringLiteral("STOCK");
  JsonStockBinding chargeStockPayload;
  JsonGeometry chargeStockGeometry;
  chargeStockGeometry.size = JsonPoint{1.5, 1.0, 0.2};
  chargeStockPayload.geometry = chargeStockGeometry;
  chargeStock.payload = chargeStockPayload;
  document.bindings.push_back(chargeStock);

  JsonBinding stopStock;
  stopStock.pointId = QStringLiteral("N2");
  stopStock.type = QStringLiteral("STOCK");
  JsonStockBinding stopStockPayload;
  JsonGeometry stopStockGeometry;
  stopStockGeometry.size = JsonPoint{0.8, 0.6, 0.2};
  stopStockGeometry.poseYaw = 0.3;
  stopStockPayload.geometry = stopStockGeometry;
  stopStock.payload = stopStockPayload;
  document.bindings.push_back(stopStock);

  JsonBinding connect;
  connect.pointId = QStringLiteral("N3");
  connect.type = QStringLiteral("CONNECT");
  JsonConnectBinding connectPayload;
  JsonConnectModule module;
  module.code = QStringLiteral("door_01");
  module.type = QStringLiteral("door");
  connectPayload.modules.push_back(module);
  connect.payload = connectPayload;
  document.bindings.push_back(connect);
  return document;
}

visualization_msgs::MarkerArray buildMarkers(const forklift_nav::jsonv2::JsonMapDocument& document,
                                             forklift_nav::jsonv2::JsonMarkerRenderMode mode)
{
  return forklift_nav::jsonv2::buildEditorMarkers(
      document, 1, ros::Time(), forklift_nav::jsonv2::JsonRenderOverlay(), mode);
}
}  // namespace

int main(int argc, char** argv)
{
  QApplication app(argc, argv);
  // 配置默认值由 ConfigStore 灌进兼容参数层；Marker 生成器按同名键读取。
  ant_ui::view::ConfigStore::install(QCoreApplication::applicationDirPath());
  forklift_nav::jsonv2::reloadMarkerStyle();

  using namespace forklift_nav::jsonv2;
  const JsonMapDocument document = sampleDocument();
  const JsonMarkerStyle& style = markerStyle();

  expect(style.nodeColor.name() == QStringLiteral("#396059"),
         QStringLiteral("站点默认色 #396059"));
  expect(style.edgeColor.name() == QStringLiteral("#7a7f7b"),
         QStringLiteral("路线默认色 #7A7F7B"));
  expect(style.arrowColor.name() == QStringLiteral("#ab63b0"),
         QStringLiteral("箭头默认色 #AB63B0"));
  expect(style.labelColor.name() == QStringLiteral("#396059"),
         QStringLiteral("站点名默认色 #396059"));
  expect(style.chargeBoxColor.name() == QStringLiteral("#17a673") &&
             style.stopBoxColor.name() == QStringLiteral("#d9534f"),
         QStringLiteral("充电绿/停止红方框默认色"));
  expect(almostEqual(style.chargeBoxSize, 1.0) && almostEqual(style.stopBoxSize, 1.0),
         QStringLiteral("充电点/停止点方框默认边长 1m"));
  expect(almostEqual(style.chargeBoxAlpha, 0.5) && almostEqual(style.stopBoxAlpha, 0.5) &&
             almostEqual(style.connectBoxAlpha, 1.0) && almostEqual(style.doorBoxAlpha, 0.5) &&
             almostEqual(style.elevatorBoxAlpha, 0.5),
         QStringLiteral("充电/停止/门控/梯控方框默认 0.5 半透明，普通对接点默认不透明"));
  expect(!style.showStationIcons, QStringLiteral("旧充电/停止图标默认关闭"));

  // 默认不生成任何旧的充电/停止图标 Marker。
  const visualization_msgs::MarkerArray defaultMarkers =
      buildMarkers(document, JsonMarkerRenderMode::Batched);
  expect(countStationIcons(defaultMarkers) == 0 &&
             findStationIcon(defaultMarkers, "CHARGE") == nullptr,
         QStringLiteral("默认不生成旧站点标识图标"));

  // 后续图标/增量用例显式打开旧开关，验证关闭是“不生成”而非“隐藏”。
  ant_ui::view::ConfigStore::setValue(QStringLiteral("show_station_icons"),
                                      QStringLiteral("true"));
  // 旧全局 attribute_box_alpha 不再约束任何一类方框：即使旧配置仍保留该键，
  // 各类方框也按自己的透明度配置（充电/停止/门控/梯控默认 0.5）渲染。
  ant_ui::view::ConfigStore::setValue(QStringLiteral("attribute_box_alpha"),
                                      QStringLiteral("0.05"));
  forklift_nav::jsonv2::reloadMarkerStyle();
  const visualization_msgs::MarkerArray batched =
      buildMarkers(document, JsonMarkerRenderMode::Batched);
  const auto* nodeBatch =
      findByNs(batched, "json_v2_editor_nodes", visualization_msgs::Marker::SPHERE_LIST);
  expect(nodeBatch != nullptr, QStringLiteral("站点球批存在"));
  if (nodeBatch != nullptr)
  {
    // 充电/停止站点与普通站点一样进同一球批（标识图标单独发）。
    expect(nodeBatch->points.size() == 4, QStringLiteral("所有站点（含充电/停止）都进球批"));
    expect(colorName(nodeBatch->color) == QStringLiteral("#396059"),
           QStringLiteral("站点球用 station_color"));
  }
  const auto* straightEdge =
      findByNs(batched, "json_v2_editor_edges", visualization_msgs::Marker::LINE_LIST);
  expect(straightEdge != nullptr, QStringLiteral("直线边批存在"));
  if (straightEdge != nullptr)
  {
    expect(colorName(straightEdge->color) == QStringLiteral("#7a7f7b"),
           QStringLiteral("路线用 route_color"));
    expect(almostEqual(straightEdge->scale.x, 0.024), QStringLiteral("直线线宽 = line_width"));
  }
  const visualization_msgs::Marker* curveLine = nullptr;
  for (const auto& marker : batched.markers)
  {
    if (marker.ns == "json_v2_editor_edges" &&
        marker.type == visualization_msgs::Marker::LINE_STRIP)
    {
      curveLine = &marker;
    }
  }
  expect(curveLine != nullptr, QStringLiteral("曲线边存在"));
  if (curveLine != nullptr)
  {
    expect(almostEqual(curveLine->scale.x, 0.024),
           QStringLiteral("曲线边线宽与直线一致（修掉硬编码 0.05）"));
  }
  const auto* arrowHead =
      findByNs(batched, "json_v2_editor_edge_directions", visualization_msgs::Marker::TRIANGLE_LIST);
  expect(arrowHead != nullptr && colorName(arrowHead->color) == QStringLiteral("#ab63b0"),
         QStringLiteral("路线方向箭头用 arrow_color（不改路线线色）"));
  const auto* batchedArrowShaft = findByNs(
      batched, "json_v2_editor_edge_direction_shafts", visualization_msgs::Marker::LINE_LIST);
  expect(batchedArrowShaft == nullptr || batchedArrowShaft->points.empty(),
         QStringLiteral("曲线方向箭头不输出零宽箭体线段，箭体由路线承担"));

  // 需求 2/3：停止/充电方框（无名称）+ 对接点方框是独立 CUBE。
  const auto* chargeBox = findByNs(batched, "json_v2_editor_charge_boxes",
                                   visualization_msgs::Marker::CUBE);
  expect(chargeBox != nullptr, QStringLiteral("充电点生成方框"));
  if (chargeBox != nullptr)
  {
    expect(colorName(chargeBox->color) == QStringLiteral("#17a673"),
           QStringLiteral("充电方框用 charge_box_color"));
    expect(almostEqual(chargeBox->color.a, 0.5, 1e-6),
           QStringLiteral("充电方框默认 0.5（忽略旧 attribute_box_alpha）"));
    expect(almostEqual(chargeBox->scale.x, 1.0) && almostEqual(chargeBox->scale.y, 1.0),
           QStringLiteral("充电方框默认 1m 正方形（不再被库位 geometry 撑大）"));
  }
  expect(countMarkers(batched, "json_v2_editor_charge_box_labels",
                      visualization_msgs::Marker::TEXT_VIEW_FACING) == 0,
         QStringLiteral("充电方框不发名称标签"));
  const auto* stopBox = findByNs(batched, "json_v2_editor_stop_boxes",
                                 visualization_msgs::Marker::CUBE);
  expect(stopBox != nullptr, QStringLiteral("停止点生成方框"));
  if (stopBox != nullptr)
  {
    expect(colorName(stopBox->color) == QStringLiteral("#d9534f"),
           QStringLiteral("停止方框用 stop_box_color"));
    expect(almostEqual(stopBox->color.a, 0.5, 1e-6),
           QStringLiteral("停止方框默认 0.5（忽略旧 attribute_box_alpha）"));
    expect(almostEqual(stopBox->scale.x, 1.0) && almostEqual(stopBox->scale.y, 1.0),
           QStringLiteral("停止方框默认 1m 正方形（不再被库位 geometry 撑大）"));
    expect(almostEqual(std::abs(stopBox->pose.orientation.z), 0.3 * 0.5, 2e-3),
           QStringLiteral("停止方框朝向叠加站点库位 poseYaw"));
  }
  expect(countMarkers(batched, "json_v2_editor_stop_box_labels",
                      visualization_msgs::Marker::TEXT_VIEW_FACING) == 0,
         QStringLiteral("停止方框不发名称标签"));

  const auto* chargeIcon = findStationIcon(batched, "CHARGE");
  expect(chargeIcon != nullptr, QStringLiteral("充电点发标识图标请求"));
  if (chargeIcon != nullptr)
  {
    expect(colorName(chargeIcon->color) == QStringLiteral("#17a673"),
           QStringLiteral("充电标识图标用 charge_color"));
    expect(chargeIcon->id == 0, QStringLiteral("充电图标 id 与站点标签一致"));
    // N1 在 (0,0)：图标锚点必须在站点位置正上方，不能带标签的 -0.3 m 水平偏移。
    expect(almostEqual(chargeIcon->pose.position.x, 0.0) &&
               almostEqual(chargeIcon->pose.position.y, 0.0) &&
               almostEqual(chargeIcon->pose.position.z, 0.5),
           QStringLiteral("充电图标锚点在站点正上方（不跟标签左偏）"));
  }
  const auto* stopIcon = findStationIcon(batched, "STOP");
  expect(stopIcon != nullptr, QStringLiteral("停止点发标识图标请求"));
  if (stopIcon != nullptr)
  {
    expect(colorName(stopIcon->color) == QStringLiteral("#d9534f"),
           QStringLiteral("停止标识图标用 stop_color"));
    expect(stopIcon->id == 1, QStringLiteral("停止图标 id 与站点标签一致"));
    expect(almostEqual(stopIcon->pose.position.x, 5.0) &&
               almostEqual(stopIcon->pose.position.y, 0.0),
           QStringLiteral("停止图标锚点在站点正上方（N2 位于 x=5）"));
    expect(almostEqual(stopIcon->scale.z, 0.35),
           QStringLiteral("标识图标高度跟随 label_text_height"));
  }
  bool hasLegacySpecialShape = false;
  for (const auto& marker : batched.markers)
  {
    if (marker.ns == "json_v2_editor_charge_nodes" ||
        marker.ns == "json_v2_editor_stop_nodes")
    {
      hasLegacySpecialShape = true;
    }
  }
  expect(!hasLegacySpecialShape, QStringLiteral("不再用圆柱/菱形替代站点球"));

  // 端到端：MarkerArray → view::MapMarker → MarkerStore 后，图标请求并入同 id
  // 的站点标签，不会多出一条可见文字；普通站点标签不带图标。
  ant_ui::view::MarkerStore store;
  store.apply(ant_ui::view::fromRosMarkerArray(batched));
  const ant_ui::view::MarkerGeometry geometry = store.build();
  expect(geometry.texts.size() == 4,
         QStringLiteral("图标请求不额外生成文字标签（4 个站点标签；对接点文字隐藏）"));
  bool chargeLabelFound = false;
  bool stopLabelFound = false;
  bool ordinaryLabelFound = false;
  bool iconAsTextFound = false;
  for (const auto& text : geometry.texts)
  {
    if (text.text == QStringLiteral("CHARGE") || text.text == QStringLiteral("STOP"))
    {
      iconAsTextFound = true;
    }
    if (text.text == QStringLiteral("N1"))
    {
      chargeLabelFound = text.icon == ant_ui::view::StationIconKind::Charge;
    }
    else if (text.text == QStringLiteral("N2"))
    {
      stopLabelFound = text.icon == ant_ui::view::StationIconKind::Stop;
    }
    else if (text.text == QStringLiteral("N4"))
    {
      ordinaryLabelFound = text.icon == ant_ui::view::StationIconKind::None;
    }
  }
  expect(chargeLabelFound && stopLabelFound && ordinaryLabelFound && !iconAsTextFound,
         QStringLiteral("图标按站点 id 并入标签（充电/停止/普通各正确）"));

  const auto* connectBox = findByNs(batched, "json_v2_editor_connect_boxes",
                                   visualization_msgs::Marker::CUBE);
  expect(connectBox != nullptr, QStringLiteral("对接点方框存在"));
  expect(countMarkers(batched, "json_v2_editor_connect_boxes",
                      visualization_msgs::Marker::CUBE) == 1,
         QStringLiteral("本层对接点只发一个合并组方框"));
  if (connectBox != nullptr)
  {
    expect(colorName(connectBox->color) == QStringLiteral("#ff9a2e"),
           QStringLiteral("方框用 connect_box_color"));
    expect(almostEqual(connectBox->color.a, 0.5, 1e-6),
           QStringLiteral("门控方框默认 0.5（忽略旧 attribute_box_alpha）"));
    expect(almostEqual(connectBox->scale.x, 1.2) && almostEqual(connectBox->scale.z, 0.05),
           QStringLiteral("方框尺寸 1.2×1.2×0.05"));
  }
  const auto* connectLabel = findConnectLabel(batched);
  expect(connectLabel == nullptr,
         QStringLiteral("所有对接点文字都不显示在画布上"));

  // 普通对接点（custom/空模块类型）同样只画方框。设置对接点属性后，画布上
  // 不能多出“对接点”属性文字与站点名 N304 叠在一起。
  JsonMapDocument dockDocument;
  JsonNode dockNode;
  dockNode.id = QStringLiteral("N304");
  dockNode.name = dockNode.id;
  dockNode.floor = 1;
  dockNode.position.x = 1.5;
  dockNode.position.y = -2.0;
  dockDocument.nodes.push_back(dockNode);
  const QStringList dockModuleTypes{QStringLiteral("custom"), QString()};
  for (const QString& dockModuleType : dockModuleTypes)
  {
    const QString dockModuleName = dockModuleType.isEmpty()
        ? QStringLiteral("(无模块)") : dockModuleType;
    JsonBinding dockBinding;
    dockBinding.pointId = dockNode.id;
    dockBinding.type = QStringLiteral("CONNECT");
    JsonConnectBinding dockConnect;
    if (!dockModuleType.isEmpty())
    {
      JsonConnectModule module;
      module.code = QStringLiteral("dock_01");
      module.type = dockModuleType;
      dockConnect.modules.push_back(module);
    }
    dockBinding.payload = dockConnect;
    dockDocument.bindings.clear();
    dockDocument.bindings.push_back(dockBinding);

    const auto dockMarkers = buildMarkers(dockDocument, JsonMarkerRenderMode::Batched);
    expect(countMarkers(dockMarkers, "json_v2_editor_connect_boxes",
                        visualization_msgs::Marker::CUBE) == 1,
           QStringLiteral("普通对接点 %1 仍生成方框").arg(dockModuleName));
    expect(findConnectLabel(dockMarkers) == nullptr,
           QStringLiteral("普通对接点 %1 不生成属性文字标签").arg(dockModuleName));

    ant_ui::view::MarkerStore dockStore;
    dockStore.apply(ant_ui::view::fromRosMarkerArray(dockMarkers));
    const ant_ui::view::MarkerGeometry dockGeometry = dockStore.build();
    bool hasDockStationLabel = false;
    bool hasDockConnectLabel = false;
    for (const auto& text : dockGeometry.texts)
    {
      if (text.text == QStringLiteral("N304"))
      {
        hasDockStationLabel = true;
      }
      if (text.text == QStringLiteral("对接点"))
      {
        hasDockConnectLabel = true;
      }
    }
    expect(dockGeometry.boxes.size() == 1,
           QStringLiteral("普通对接点 %1 方框进入渲染层").arg(dockModuleName));
    expect(hasDockStationLabel && !hasDockConnectLabel,
           QStringLiteral("普通对接点 %1 只保留站点名，不叠“对接点”文字").arg(dockModuleName));

    const auto dockDelta = buildEditorNodeDeltaMarkers(
        dockDocument, 1, ros::Time(), QStringList{dockNode.id}, JsonRenderOverlay(),
        JsonMarkerRenderMode::Batched);
    expect(findConnectLabel(dockDelta) == nullptr,
           QStringLiteral("普通对接点 %1 增量更新也不生成文字标签").arg(dockModuleName));
  }

  const visualization_msgs::MarkerArray otherFloor =
      buildMarkers(document, JsonMarkerRenderMode::Legacy);
  expect(otherFloor.markers.empty() == false, QStringLiteral("legacy 模式可出图"));
  const auto* legacyArrowShaft = findByNs(
      otherFloor, "json_v2_editor_edge_direction_shafts", visualization_msgs::Marker::LINE_LIST);
  expect(legacyArrowShaft == nullptr || legacyArrowShaft->points.empty(),
         QStringLiteral("legacy 曲线方向箭头同样不输出零宽箭体线段"));
  const auto* legacyCurvedHead = findByNs(
      otherFloor, "json_v2_editor_edge_directions", visualization_msgs::Marker::TRIANGLE_LIST);
  expect(legacyCurvedHead != nullptr && !legacyCurvedHead->points.empty(),
         QStringLiteral("legacy 曲线方向箭头三角头保留"));
  const auto* legacyChargeIcon = findStationIcon(otherFloor, "CHARGE");
  expect(legacyChargeIcon != nullptr && legacyChargeIcon->id == 0,
         QStringLiteral("legacy 同样发充电标识图标"));
  const visualization_msgs::MarkerArray floorTwo =
      forklift_nav::jsonv2::buildEditorMarkers(
          document, 2, ros::Time(), forklift_nav::jsonv2::JsonRenderOverlay(),
          forklift_nav::jsonv2::JsonMarkerRenderMode::Batched);
  expect(countStationIcons(floorTwo) == 0, QStringLiteral("非本层不画站点标识图标"));
  expect(findConnectLabel(floorTwo) == nullptr, QStringLiteral("非本层不画对接点"));

  // 增量更新（拖动节点）：旧图标必须先删，再按当前绑定重发。
  const visualization_msgs::MarkerArray delta =
      forklift_nav::jsonv2::buildEditorNodeDeltaMarkers(
          document, 1, ros::Time(), QStringList{QStringLiteral("N1")},
          forklift_nav::jsonv2::JsonRenderOverlay(),
          forklift_nav::jsonv2::JsonMarkerRenderMode::Batched);
  int iconDeleteIndex = -1;
  int iconAddIndex = -1;
  for (int index = 0; index < static_cast<int>(delta.markers.size()); ++index)
  {
    const auto& marker = delta.markers.at(index);
    if (marker.ns != "json_v2_editor_station_icons" || marker.id != 0)
    {
      continue;
    }
    if (marker.action == visualization_msgs::Marker::DELETE)
    {
      iconDeleteIndex = index;
    }
    else if (marker.action == visualization_msgs::Marker::ADD && marker.text == "CHARGE")
    {
      iconAddIndex = index;
    }
  }
  expect(iconDeleteIndex >= 0 && iconAddIndex > iconDeleteIndex,
         QStringLiteral("增量更新先删旧图标再按新绑定重发"));

  // 配置改色/改宽 → reloadMarkerStyle() 立即生效。
  ant_ui::view::ConfigStore::setValue(QStringLiteral("station_color"), QStringLiteral("#ff0000"));
  ant_ui::view::ConfigStore::setValue(QStringLiteral("route_color"), QStringLiteral("#0000ff"));
  ant_ui::view::ConfigStore::setValue(QStringLiteral("line_width"), QStringLiteral("0.05"));
  forklift_nav::jsonv2::reloadMarkerStyle();
  const visualization_msgs::MarkerArray overridden =
      buildMarkers(document, JsonMarkerRenderMode::Batched);
  const auto* overriddenNodes =
      findByNs(overridden, "json_v2_editor_nodes", visualization_msgs::Marker::SPHERE_LIST);
  expect(overriddenNodes != nullptr &&
             colorName(overriddenNodes->color) == QStringLiteral("#ff0000"),
         QStringLiteral("station_color 配置生效"));
  const auto* overriddenEdge =
      findByNs(overridden, "json_v2_editor_edges", visualization_msgs::Marker::LINE_LIST);
  expect(overriddenEdge != nullptr &&
             colorName(overriddenEdge->color) == QStringLiteral("#0000ff"),
         QStringLiteral("route_color 配置生效"));
  expect(overriddenEdge != nullptr && almostEqual(overriddenEdge->scale.x, 0.05),
         QStringLiteral("line_width 配置生效（0.05）"));

  // 箭头色 / 属性方框颜色与透明度按类型独立配置，互不影响。
  ant_ui::view::ConfigStore::setValue(QStringLiteral("arrow_color"), QStringLiteral("#00ff00"));
  ant_ui::view::ConfigStore::setValue(QStringLiteral("charge_box_color"), QStringLiteral("#112233"));
  ant_ui::view::ConfigStore::setValue(QStringLiteral("stop_box_color"), QStringLiteral("#445566"));
  ant_ui::view::ConfigStore::setValue(QStringLiteral("charge_box_alpha"), QStringLiteral("0.35"));
  ant_ui::view::ConfigStore::setValue(QStringLiteral("stop_box_alpha"), QStringLiteral("0.45"));
  ant_ui::view::ConfigStore::setValue(QStringLiteral("connect_box_alpha"), QStringLiteral("0.55"));
  ant_ui::view::ConfigStore::setValue(QStringLiteral("door_box_alpha"), QStringLiteral("0.65"));
  ant_ui::view::ConfigStore::setValue(QStringLiteral("elevator_box_alpha"), QStringLiteral("0.75"));
  forklift_nav::jsonv2::reloadMarkerStyle();
  const visualization_msgs::MarkerArray boxOverridden =
      buildMarkers(document, JsonMarkerRenderMode::Batched);
  const auto* overriddenArrow = findByNs(
      boxOverridden, "json_v2_editor_edge_directions", visualization_msgs::Marker::TRIANGLE_LIST);
  const auto* overriddenCharge = findByNs(boxOverridden, "json_v2_editor_charge_boxes",
                                          visualization_msgs::Marker::CUBE);
  const auto* overriddenStop = findByNs(boxOverridden, "json_v2_editor_stop_boxes",
                                        visualization_msgs::Marker::CUBE);
  expect(overriddenArrow != nullptr &&
             colorName(overriddenArrow->color) == QStringLiteral("#00ff00"),
         QStringLiteral("arrow_color 配置生效"));
  expect(overriddenCharge != nullptr &&
             colorName(overriddenCharge->color) == QStringLiteral("#112233") &&
             almostEqual(overriddenCharge->color.a, 0.35, 1e-6),
         QStringLiteral("charge_box_color / charge_box_alpha 独立配置生效"));
  expect(overriddenStop != nullptr &&
             colorName(overriddenStop->color) == QStringLiteral("#445566") &&
             almostEqual(overriddenStop->color.a, 0.45, 1e-6),
         QStringLiteral("stop_box_color / stop_box_alpha 独立配置生效"));
  const auto* overriddenDoor = findByNs(boxOverridden, "json_v2_editor_connect_boxes",
                                        visualization_msgs::Marker::CUBE);
  expect(overriddenDoor != nullptr && almostEqual(overriddenDoor->color.a, 0.65, 1e-6),
         QStringLiteral("door_box_alpha 独立配置生效"));
  const auto dockAlphaMarkers = buildMarkers(dockDocument, JsonMarkerRenderMode::Batched);
  const auto* overriddenDock = findByNs(dockAlphaMarkers, "json_v2_editor_connect_boxes",
                                        visualization_msgs::Marker::CUBE);
  expect(overriddenDock != nullptr && almostEqual(overriddenDock->color.a, 0.55, 1e-6),
         QStringLiteral("connect_box_alpha 独立配置生效"));

  // 类型着色开关：打开后标准边恢复绿色。
  ant_ui::view::ConfigStore::setValue(QStringLiteral("route_type_color_enabled"),
                                      QStringLiteral("true"));
  forklift_nav::jsonv2::reloadMarkerStyle();
  const visualization_msgs::MarkerArray typed =
      buildMarkers(document, JsonMarkerRenderMode::Batched);
  const auto* typedEdge =
      findByNs(typed, "json_v2_editor_edges", visualization_msgs::Marker::LINE_LIST);
  expect(typedEdge != nullptr && typedEdge->color.g > 0.9f && typedEdge->color.r < 0.1f,
         QStringLiteral("route_type_color_enabled=true 时按类型着色"));

  // 库位名/编号默认不上画布（display.show_stock_label=false）。
  JsonMapDocument stockDocument;
  JsonNode stockNode;
  stockNode.id = QStringLiteral("S1");
  stockNode.name = QStringLiteral("库位名不应显示");
  stockNode.floor = 1;
  stockDocument.nodes.push_back(stockNode);
  JsonBinding stockBinding;
  stockBinding.pointId = QStringLiteral("S1");
  stockBinding.pointName = QStringLiteral("库位Cc5");
  stockBinding.type = QStringLiteral("STOCK");
  JsonStockBinding stockPayload;
  JsonGeometry stockGeometry;
  stockGeometry.size = JsonPoint{1.2, 1.0, 0.2};
  stockPayload.geometry = stockGeometry;
  stockPayload.stockProperties.insert(QStringLiteral("shelfName"), QStringLiteral("Cc5"));
  stockBinding.payload = stockPayload;
  stockDocument.bindings.push_back(stockBinding);

  const visualization_msgs::MarkerArray stockMarkers =
      buildMarkers(stockDocument, JsonMarkerRenderMode::Batched);
  expect(stationLabelText(stockMarkers) == QStringLiteral("S1"),
         QStringLiteral("默认站点标签只显示 ID，不显示库位名/编号"));
  expect(!hasStockGeometryLabel(stockMarkers),
         QStringLiteral("默认不画库位框上方的库位名"));

  ant_ui::view::ConfigStore::setValue(QStringLiteral("show_stock_label"), QStringLiteral("true"));
  forklift_nav::jsonv2::reloadMarkerStyle();
  const visualization_msgs::MarkerArray stockMarkersEnabled =
      buildMarkers(stockDocument, JsonMarkerRenderMode::Batched);
  expect(stationLabelText(stockMarkersEnabled) == QStringLiteral("S1(Cc5)"),
         QStringLiteral("show_stock_label=true 时标签带库位名称"));
  expect(hasStockGeometryLabel(stockMarkersEnabled),
         QStringLiteral("show_stock_label=true 时恢复库位框上方的库位名"));

  // 需求 3：同一门控 code 下明确互相配对的两个点位合并成一个外包框；
  // 同 code 但未形成双向配对的端点不能仅凭编码合并。
  JsonMapDocument groupDocument;
  for (int index = 0; index < 3; ++index)
  {
    JsonNode node;
    node.id = QStringLiteral("G%1").arg(index + 1);
    node.name = node.id;
    node.floor = 1;
    node.position.x = index == 2 ? 10.0 : 4.0 * index;
    groupDocument.nodes.push_back(node);
  }
  const auto addConnect = [&groupDocument](const QString& pointId, const QString& code,
                                            const QString& partner = QString()) {
    JsonBinding binding;
    binding.pointId = pointId;
    binding.type = QStringLiteral("CONNECT");
    JsonConnectBinding payload;
    JsonConnectModule module;
    module.code = code;
    module.type = QStringLiteral("door");
    if (!partner.isEmpty())
    {
      JsonConnectAction open;
      open.action = QStringLiteral("open");
      open.toNodeId = partner;
      module.actions.push_back(open);
      JsonConnectAction close;
      close.action = QStringLiteral("close");
      close.fromNodeId = partner;
      module.actions.push_back(close);
    }
    payload.modules.push_back(module);
    binding.payload = payload;
    groupDocument.bindings.push_back(binding);
  };
  addConnect(QStringLiteral("G1"), QStringLiteral("door_01"), QStringLiteral("G2"));
  addConnect(QStringLiteral("G2"), QStringLiteral("door_01"), QStringLiteral("G1"));
  addConnect(QStringLiteral("G3"), QStringLiteral("door_02"));
  const visualization_msgs::MarkerArray grouped =
      buildMarkers(groupDocument, JsonMarkerRenderMode::Batched);
  expect(countMarkers(grouped, "json_v2_editor_connect_boxes",
                      visualization_msgs::Marker::CUBE) == 2 &&
             countMarkers(grouped, "json_v2_editor_connect_labels",
                          visualization_msgs::Marker::TEXT_VIEW_FACING) == 0,
         QStringLiteral("同 code 门控合并为 1 框，不同 code 保持 2 组，门控文字隐藏"));
  const auto* mergedBox = findByNs(grouped, "json_v2_editor_connect_boxes",
                                   visualization_msgs::Marker::CUBE);
  expect(mergedBox != nullptr && almostEqual(mergedBox->scale.x, 5.2),
         QStringLiteral("同 code 两点的外包框宽度为 5.2 m"));
  expect(findConnectLabel(grouped) == nullptr,
         QStringLiteral("合并组同样不显示门控文字"));
  const visualization_msgs::MarkerArray groupedDelta =
      forklift_nav::jsonv2::buildEditorNodeDeltaMarkers(
          groupDocument, 1, ros::Time(), QStringList{QStringLiteral("G1")},
          forklift_nav::jsonv2::JsonRenderOverlay(),
          forklift_nav::jsonv2::JsonMarkerRenderMode::Batched);
  expect(countMarkers(groupedDelta, "json_v2_editor_connect_boxes",
                      visualization_msgs::Marker::CUBE) == 1,
         QStringLiteral("增量重绘只重发包含变化端点的门控配对"));
  const auto* groupedDeltaBox = findByNs(
      groupedDelta, "json_v2_editor_connect_boxes", visualization_msgs::Marker::CUBE);
  expect(mergedBox != nullptr && groupedDeltaBox != nullptr &&
             groupedDeltaBox->id == mergedBox->id,
         QStringLiteral("配对端点移动时保持原方框 id，不叠出旧框"));

  // 同 code 但没有双向动作引用时不能猜测端点属于同一扇门：各自保留本地框。
  JsonMapDocument unpairedDocument;
  for (int index = 0; index < 2; ++index)
  {
    JsonNode node;
    node.id = QStringLiteral("U%1").arg(index + 1);
    node.name = node.id;
    node.floor = 1;
    node.position.x = index == 0 ? 0.0 : 6.0;
    unpairedDocument.nodes.push_back(node);
  }
  const auto addUnpaired = [&unpairedDocument](const QString& pointId) {
    JsonBinding binding;
    binding.pointId = pointId;
    binding.type = QStringLiteral("CONNECT");
    JsonConnectBinding payload;
    JsonConnectModule module;
    module.code = QStringLiteral("door_same");
    module.type = QStringLiteral("door");
    payload.modules.push_back(module);
    binding.payload = payload;
    unpairedDocument.bindings.push_back(binding);
  };
  addUnpaired(QStringLiteral("U1"));
  addUnpaired(QStringLiteral("U2"));
  const visualization_msgs::MarkerArray unpaired =
      buildMarkers(unpairedDocument, JsonMarkerRenderMode::Batched);
  expect(countMarkers(unpaired, "json_v2_editor_connect_boxes",
                      visualization_msgs::Marker::CUBE) == 2,
         QStringLiteral("无动作引用的同 code 门控拆为两个本地框"));
  bool unpairedLocal = true;
  for (const auto& marker : unpaired.markers)
  {
    if (marker.ns == "json_v2_editor_connect_boxes" &&
        marker.type == visualization_msgs::Marker::CUBE &&
        (!almostEqual(marker.scale.x, style.doorBoxSize) ||
         !almostEqual(marker.scale.y, style.doorBoxSize)))
    {
      unpairedLocal = false;
    }
  }
  expect(unpairedLocal, QStringLiteral("未形成配对的端点不跨站拉长方框"));

  // 现场地图的最小复现：N303↔N302、N302↔N301 是两对门控，N485 只单向
  // 指向 N487。再给 N489/N487 配成门控并复用已有 code，旧逻辑会把所有同
  // code 门控合成一个横跨 N303 到 N489 的框，N483 因而被误盖。
  JsonMapDocument reportDocument;
  const auto addReportNode = [&reportDocument](const QString& id, double x, double y) {
    JsonNode node;
    node.id = id;
    node.name = id;
    node.floor = 1;
    node.position.x = x;
    node.position.y = y;
    node.quaternion.w = 0.70710678;
    node.quaternion.z = -0.70710678;
    reportDocument.nodes.push_back(node);
  };
  addReportNode(QStringLiteral("N301"), 39.555639, -7.536980);
  addReportNode(QStringLiteral("N302"), 41.015054, -7.515098);
  addReportNode(QStringLiteral("N303"), 39.555639, -7.423215);
  addReportNode(QStringLiteral("N483"), 43.847495, -7.534278);
  addReportNode(QStringLiteral("N485"), 45.246643, -7.583137);
  addReportNode(QStringLiteral("N487"), 46.665790, -7.631996);
  addReportNode(QStringLiteral("N489"), 48.084937, -7.680856);
  const auto addReportDoor = [&reportDocument](const QString& pointId, const QString& code,
                                               const QString& partner) {
    JsonBinding binding;
    binding.pointId = pointId;
    binding.type = QStringLiteral("CONNECT");
    JsonConnectBinding payload;
    JsonConnectModule module;
    module.code = code;
    module.type = QStringLiteral("door");
    JsonConnectAction open;
    open.action = QStringLiteral("open");
    open.toNodeId = partner;
    module.actions.push_back(open);
    JsonConnectAction close;
    close.action = QStringLiteral("close");
    close.fromNodeId = partner;
    module.actions.push_back(close);
    payload.modules.push_back(module);
    binding.payload = payload;
    reportDocument.bindings.push_back(binding);
  };
  addReportDoor(QStringLiteral("N303"), QStringLiteral("2"), QStringLiteral("N302"));
  addReportDoor(QStringLiteral("N302"), QStringLiteral("2"), QStringLiteral("N303"));
  addReportDoor(QStringLiteral("N302"), QStringLiteral("4"), QStringLiteral("N301"));
  addReportDoor(QStringLiteral("N301"), QStringLiteral("4"), QStringLiteral("N302"));
  addReportDoor(QStringLiteral("N485"), QStringLiteral("3"), QStringLiteral("N487"));
  addReportDoor(QStringLiteral("N487"), QStringLiteral("2"), QStringLiteral("N489"));
  addReportDoor(QStringLiteral("N489"), QStringLiteral("2"), QStringLiteral("N487"));
  const visualization_msgs::MarkerArray reported =
      buildMarkers(reportDocument, JsonMarkerRenderMode::Batched);
  expect(countMarkers(reported, "json_v2_editor_connect_boxes",
                      visualization_msgs::Marker::CUBE) == 4,
         QStringLiteral("复用 code 的两对门控拆成两框，单向引用 N485 保留本地框"));
  bool unrelatedCovered = false;
  bool n485Local = false;
  bool allFourCovered = true;
  const QVector<QPair<QString, QPointF>> coveredPoints = {
      {QStringLiteral("N303"), QPointF(39.555639, -7.423215)},
      {QStringLiteral("N302"), QPointF(41.015054, -7.515098)},
      {QStringLiteral("N301"), QPointF(39.555639, -7.536980)},
      {QStringLiteral("N485"), QPointF(45.246643, -7.583137)}};
  for (const auto& marker : reported.markers)
  {
    if (marker.ns != "json_v2_editor_connect_boxes" ||
        marker.type != visualization_msgs::Marker::CUBE)
    {
      continue;
    }
    if (markerContainsPoint(marker, 43.847495, -7.534278))
    {
      unrelatedCovered = true;
    }
    if (markerContainsPoint(marker, 45.246643, -7.583137) &&
        almostEqual(marker.scale.x, style.doorBoxSize) &&
        almostEqual(marker.scale.y, style.doorBoxSize))
    {
      n485Local = true;
    }
  }
  for (const auto& point : coveredPoints)
  {
    bool covered = false;
    for (const auto& marker : reported.markers)
    {
      if (marker.ns == "json_v2_editor_connect_boxes" &&
          marker.type == visualization_msgs::Marker::CUBE &&
          markerContainsPoint(marker, point.second.x(), point.second.y()))
      {
        covered = true;
        break;
      }
    }
    if (!covered) allFourCovered = false;
  }
  expect(!unrelatedCovered, QStringLiteral("N483 不再落入任何一个门控方框"));
  expect(n485Local, QStringLiteral("只有单向引用的 N485 按本地门控尺寸显示"));
  expect(allFourCovered, QStringLiteral("原有 N303/N302/N301/N485 对接点方框全部保留"));

  // 需求 3/8：门控/梯控方框边长分别由 display.door_box_size_m /
  // display.elevator_box_size_m 控制；单点门控/梯控按配置尺寸显示。
  JsonNode elevatorNode;
  elevatorNode.id = QStringLiteral("G4");
  elevatorNode.name = elevatorNode.id;
  elevatorNode.floor = 1;
  elevatorNode.position.x = -4.0;
  groupDocument.nodes.push_back(elevatorNode);
  JsonBinding elevatorBinding;
  elevatorBinding.pointId = QStringLiteral("G4");
  elevatorBinding.type = QStringLiteral("CONNECT");
  JsonConnectBinding elevatorPayload;
  JsonConnectModule elevatorModule;
  elevatorModule.code = QStringLiteral("elevator_01");
  elevatorModule.type = QStringLiteral("elevator");
  elevatorPayload.modules.push_back(elevatorModule);
  elevatorBinding.payload = elevatorPayload;
  groupDocument.bindings.push_back(elevatorBinding);
  ant_ui::view::ConfigStore::setValue(QStringLiteral("door_box_size_m"), QStringLiteral("2.4"));
  ant_ui::view::ConfigStore::setValue(QStringLiteral("elevator_box_size_m"),
                                      QStringLiteral("3.0"));
  forklift_nav::jsonv2::reloadMarkerStyle();
  const visualization_msgs::MarkerArray sized =
      buildMarkers(groupDocument, JsonMarkerRenderMode::Batched);
  expect(countMarkers(sized, "json_v2_editor_connect_boxes",
                      visualization_msgs::Marker::CUBE) == 3 &&
             countMarkers(sized, "json_v2_editor_connect_labels",
                          visualization_msgs::Marker::TEXT_VIEW_FACING) == 0,
         QStringLiteral("门控/梯控方框各一组且文字全部隐藏"));
  bool doorSized = false;
  bool elevatorSized = false;
  bool doorAlphaApplied = false;
  bool elevatorAlphaApplied = false;
  for (const auto& marker : sized.markers)
  {
    if (marker.ns != "json_v2_editor_connect_boxes" ||
        marker.type != visualization_msgs::Marker::CUBE)
    {
      continue;
    }
    if (almostEqual(marker.pose.position.x, 10.0) &&
        almostEqual(marker.scale.x, 2.4) && almostEqual(marker.scale.y, 2.4))
    {
      doorSized = true;
    }
    if (almostEqual(marker.pose.position.x, 10.0) &&
        almostEqual(marker.color.a, 0.65, 1e-6))
    {
      doorAlphaApplied = true;
    }
    if (almostEqual(marker.pose.position.x, -4.0) &&
        almostEqual(marker.scale.x, 3.0) && almostEqual(marker.scale.y, 3.0))
    {
      elevatorSized = true;
    }
    if (almostEqual(marker.pose.position.x, -4.0) &&
        almostEqual(marker.color.a, 0.75, 1e-6))
    {
      elevatorAlphaApplied = true;
    }
  }
  expect(doorSized, QStringLiteral("门控方框采用 door_box_size_m=2.4"));
  expect(elevatorSized, QStringLiteral("梯控方框采用 elevator_box_size_m=3.0"));
  expect(doorAlphaApplied && elevatorAlphaApplied,
         QStringLiteral("door_box_alpha / elevator_box_alpha 分别生效"));

  // 充电点/停止点方框边长可由 display.charge_box_size_m / stop_box_size_m 独立覆盖；
  // 显式配置时优先于同站点 STOCK 库位几何，并保持方框朝向。
  ant_ui::view::ConfigStore::setValue(QStringLiteral("charge_box_size_m"), QStringLiteral("0.65"));
  ant_ui::view::ConfigStore::setValue(QStringLiteral("stop_box_size_m"), QStringLiteral("0.35"));
  forklift_nav::jsonv2::reloadMarkerStyle();
  const visualization_msgs::MarkerArray boxSized =
      buildMarkers(document, JsonMarkerRenderMode::Batched);
  const auto* sizedCharge = findByNs(boxSized, "json_v2_editor_charge_boxes",
                                     visualization_msgs::Marker::CUBE);
  const auto* sizedStop = findByNs(boxSized, "json_v2_editor_stop_boxes",
                                   visualization_msgs::Marker::CUBE);
  expect(sizedCharge != nullptr &&
             almostEqual(sizedCharge->scale.x, 0.65) &&
             almostEqual(sizedCharge->scale.y, 0.65),
         QStringLiteral("充电方框采用 charge_box_size_m=0.65 的边长"));
  expect(sizedStop != nullptr &&
             almostEqual(sizedStop->scale.x, 0.35) &&
             almostEqual(sizedStop->scale.y, 0.35) &&
             almostEqual(std::abs(sizedStop->pose.orientation.z), 0.3 * 0.5, 2e-3),
         QStringLiteral("停止方框采用 stop_box_size_m=0.35 的边长且朝向不变"));

  // 显式把充电/停止边长配成 0 仍保留“沿用库位几何”的兼容语义。
  ant_ui::view::ConfigStore::setValue(QStringLiteral("charge_box_size_m"), QStringLiteral("0"));
  ant_ui::view::ConfigStore::setValue(QStringLiteral("stop_box_size_m"), QStringLiteral("0"));
  forklift_nav::jsonv2::reloadMarkerStyle();
  const visualization_msgs::MarkerArray legacyAutoSized =
      buildMarkers(document, JsonMarkerRenderMode::Batched);
  const auto* autoSizedCharge = findByNs(legacyAutoSized, "json_v2_editor_charge_boxes",
                                         visualization_msgs::Marker::CUBE);
  const auto* autoSizedStop = findByNs(legacyAutoSized, "json_v2_editor_stop_boxes",
                                       visualization_msgs::Marker::CUBE);
  expect(autoSizedCharge != nullptr &&
             almostEqual(autoSizedCharge->scale.x, 1.5) &&
             almostEqual(autoSizedCharge->scale.y, 1.0),
         QStringLiteral("charge_box_size_m=0 兼容沿用库位 geometry"));
  expect(autoSizedStop != nullptr &&
             almostEqual(autoSizedStop->scale.x, 0.8) &&
             almostEqual(autoSizedStop->scale.y, 0.6),
         QStringLiteral("stop_box_size_m=0 兼容沿用库位 geometry"));

  // 门控/梯控没有单独配置透明度时用自己的默认 0.5，不再回退 connect_box_alpha；
  // 此时 connect_box_alpha 已显式配成 0.55，必须区分 0.5 和 0.55。
  ant_ui::view::ConfigStore::removeValue(QStringLiteral("door_box_alpha"));
  ant_ui::view::ConfigStore::removeValue(QStringLiteral("elevator_box_alpha"));
  forklift_nav::jsonv2::reloadMarkerStyle();
  const visualization_msgs::MarkerArray alphaFallback =
      buildMarkers(groupDocument, JsonMarkerRenderMode::Batched);
  bool connectFamilyUsesDefault = true;
  int connectFamilyBoxes = 0;
  for (const auto& marker : alphaFallback.markers)
  {
    if (marker.ns != "json_v2_editor_connect_boxes" ||
        marker.type != visualization_msgs::Marker::CUBE)
    {
      continue;
    }
    ++connectFamilyBoxes;
    if (!almostEqual(marker.color.a, 0.5, 1e-6))
    {
      connectFamilyUsesDefault = false;
    }
  }
  expect(connectFamilyBoxes == 3 && connectFamilyUsesDefault,
         QStringLiteral("门控/梯控透明度缺省时为默认 0.5（不回退 connect_box_alpha）"));

  // 配置文件里显式写的同名键必须优先于内置默认 0.5：写一份临时 ant_ui.json，
  // 走真实的 display 段加载入口后重新读取样式。
  QTemporaryDir alphaConfigRoot;
  expect(alphaConfigRoot.isValid(), QStringLiteral("创建临时配置目录"));
  const QString alphaConfigPath = alphaConfigRoot.filePath(QStringLiteral("ant_ui.json"));
  QFile alphaConfigFile(alphaConfigPath);
  bool alphaConfigWritten = alphaConfigFile.open(QIODevice::WriteOnly);
  if (alphaConfigWritten)
  {
    alphaConfigWritten =
        alphaConfigFile.write(R"({
          "version": 1,
          "display": {
            "charge_box_alpha": 0.11,
            "stop_box_alpha": 0.22,
            "door_box_alpha": 0.33,
            "elevator_box_alpha": 0.44,
            "connect_box_alpha": 0.55
          }
        })") > 0;
    alphaConfigFile.close();
  }
  expect(alphaConfigWritten, QStringLiteral("写入临时 ant_ui.json"));
  QString alphaConfigError;
  expect(ant_ui::view::ConfigStore::loadDisplayConfig(alphaConfigPath, &alphaConfigError),
         QStringLiteral("加载含不透明度配置的 ant_ui.json"));
  forklift_nav::jsonv2::reloadMarkerStyle();
  const JsonMarkerStyle& configuredStyle = markerStyle();
  expect(almostEqual(configuredStyle.chargeBoxAlpha, 0.11) &&
             almostEqual(configuredStyle.stopBoxAlpha, 0.22) &&
             almostEqual(configuredStyle.doorBoxAlpha, 0.33) &&
             almostEqual(configuredStyle.elevatorBoxAlpha, 0.44) &&
             almostEqual(configuredStyle.connectBoxAlpha, 0.55),
         QStringLiteral("配置文件里的方框不透明度优先于默认 0.5"));

  std::printf("\n%s（失败 %d 项）\n", gFail == 0 ? "全部通过" : "存在失败项", gFail);
  return gFail == 0 ? 0 : 1;
}
