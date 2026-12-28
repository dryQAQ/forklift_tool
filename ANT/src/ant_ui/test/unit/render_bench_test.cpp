/**
 * @file render_bench_test.cpp
 * @brief 渲染 CPU 侧基准（附录 N 的 N3）：1 万站点 + 1.5 万路径的每帧预算
 *
 * 为什么不用 GL 计时：真机帧率受驱动/窗口系统影响，CI 里不可重复。
 * 而"每帧 CPU 侧工作"才是我们能控制的部分：
 *   ① `MarkerStore::build()`  —— 图元变化时才做，但仍需有上界（拖拽编辑时高频）
 *   ② 线四边形展开            —— 相机变化时会重做（缩放/平移）
 *   ③ 文字布局                —— 每帧都做（投影 + 裁剪 + 字号换算 + 分桶）
 *
 * 判据：①–③ 合计 < 20 ms（对应 50 FPS 的 50% 预算，留给 GPU 与 Qt 绘制）。
 * 文字实际栅格化（QPainter::drawText）另由 WideZoomLabelDrawCost 记录：
 * 站点 ID 始终显示后，全景会真正绘制全部标签，不再有“裁掉不可读标签”的零成本路径。
 * 阈值刻意留了余量：Debug/ASAN 构建比 Release 慢一个量级，这里按 Debug 也能过。
 */
#include <gtest/gtest.h>

#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QElapsedTimer>
#include <QRect>
#include <QSet>

#include <cstdio>

#include "ant_ui/view/camera.h"
#include "ant_ui/view/line_geometry.h"
#include "ant_ui/view/marker_store.h"
#include "ant_ui/view/marker_types.h"
#include "ant_ui/view/text_layout.h"

namespace
{

constexpr int kStationCount = 10000;
constexpr int kPathCount = 15000;

/** @brief 100×100 网格铺开的 1 万站点，间隔 1 m（够密但都在一屏之内）。 */
QPointF stationPosition(int index)
{
  return QPointF(index % 100, index / 100);
}

ant_ui::view::MapMarker sphereMarker(int index)
{
  ant_ui::view::MapMarker marker;
  marker.ns = QStringLiteral("stations");
  marker.id = index;
  marker.shape = ant_ui::view::MarkerShape::Sphere;
  const QPointF position = stationPosition(index);
  marker.position = QVector3D(static_cast<float>(position.x()), static_cast<float>(position.y()),
                              0.0f);
  marker.scale = QVector3D(0.24f, 0.24f, 0.24f);
  marker.color = ant_ui::view::Rgba{0.20f, 0.55f, 0.95f, 1.0f};
  return marker;
}

ant_ui::view::MapMarker textMarker(int index)
{
  ant_ui::view::MapMarker marker;
  marker.ns = QStringLiteral("station_labels");
  marker.id = index;
  marker.shape = ant_ui::view::MarkerShape::TextViewFacing;
  const QPointF position = stationPosition(index);
  marker.position = QVector3D(static_cast<float>(position.x()), static_cast<float>(position.y()),
                              0.3f);
  marker.scale = QVector3D(1.0f, 1.0f, 0.38f);
  marker.color = ant_ui::view::Rgba{1.0f, 1.0f, 1.0f, 1.0f};
  marker.text = QStringLiteral("站点%1").arg(index);
  return marker;
}

ant_ui::view::MapMarker lineMarker(int index)
{
  ant_ui::view::MapMarker marker;
  marker.ns = QStringLiteral("edges");
  marker.id = index;
  marker.shape = ant_ui::view::MarkerShape::LineStrip;
  const int from = index % kStationCount;
  const int to = (index + 7) % kStationCount;
  const QPointF a = stationPosition(from);
  const QPointF b = stationPosition(to);
  marker.points = {QVector3D(static_cast<float>(a.x()), static_cast<float>(a.y()), 0.01f),
                   QVector3D(static_cast<float>(b.x()), static_cast<float>(b.y()), 0.01f)};
  marker.scale = QVector3D(0.024f, 0.024f, 0.024f);  // 与工具路线线宽一致
  marker.color = ant_ui::view::Rgba{1.0f, 0.85f, 0.30f, 1.0f};
  return marker;
}

QVector<ant_ui::view::MapMarker> buildBatch()
{
  QVector<ant_ui::view::MapMarker> batch;
  batch.reserve(kStationCount * 2 + kPathCount);
  for (int i = 0; i < kStationCount; ++i)
  {
    batch.append(sphereMarker(i));
    batch.append(textMarker(i));
  }
  for (int i = 0; i < kPathCount; ++i)
  {
    batch.append(lineMarker(i));
  }
  return batch;
}

/** @brief 让整张地图铺满视口（文字与线段都在可见范围内，才是真实每帧的负担）。 */
ant_ui::view::Camera benchCamera()
{
  ant_ui::view::Camera camera;
  camera.setViewport(QSizeF(1600.0, 1000.0));
  camera.focusOnRegion(QRectF(0.0, 0.0, 100.0, 100.0), 0.02);
  return camera;
}

double elapsedMs(const QElapsedTimer& timer)
{
  return static_cast<double>(timer.nsecsElapsed()) / 1.0e6;
}

}  // namespace

TEST(RenderBench, TenThousandStationsStaysWithinFrameBudget)
{
  const QVector<ant_ui::view::MapMarker> batch = buildBatch();
  ASSERT_EQ(batch.size(), kStationCount * 2 + kPathCount);

  // ① Marker 状态 + 几何构建
  ant_ui::view::MarkerStore store;
  QElapsedTimer timer;
  timer.start();
  store.apply(batch);
  const ant_ui::view::MarkerGeometry geometry = store.build();
  const double buildMs = elapsedMs(timer);

  EXPECT_EQ(geometry.spheres.size(), kStationCount);
  EXPECT_EQ(geometry.texts.size(), kStationCount);
  EXPECT_EQ(geometry.lineStrips.size(), kPathCount);

  // ② 线四边形展开（相机变化时的开销）
  ant_ui::view::LineExpandOptions options;
  const ant_ui::view::Camera camera = benchCamera();
  const double pixelsPerMeter = camera.scale();
  options.minWorldWidth = static_cast<float>(1.2 / pixelsPerMeter);
  options.extendCap = true;

  QVector<ant_ui::view::TriangleVertex> quads;
  timer.restart();
  quads.reserve(geometry.lineStrips.size() * 12);
  for (const auto& strip : geometry.lineStrips)
  {
    ant_ui::view::appendLineStripQuads(strip, options, &quads);
  }
  const double lineMs = elapsedMs(timer);
  EXPECT_FALSE(quads.isEmpty());

  // ③ 文字布局（每帧都做），两种缩放各测一次：
  //    全景 → 站点 ID 也必须全部保留（字号下限 10 px，不做可读性裁剪）；
  //    可读 → 测冷启动与连续帧开销。
  ant_ui::view::clearTextMetricsCache();
  timer.restart();
  const auto widePlacements =
      ant_ui::view::layoutTexts(geometry.texts, camera, QRect(0, 0, 1600, 1000), 1.0);
  const double wideFirstMs = elapsedMs(timer);
  // 连续帧取平均：首帧可能含一次性的分配/页错误，稳态才是每帧成本。
  timer.restart();
  for (int frame = 0; frame < 10; ++frame)
  {
    ant_ui::view::layoutTexts(geometry.texts, camera, QRect(0, 0, 1600, 1000), 1.0);
  }
  const double wideMs = elapsedMs(timer) / 10.0;
  EXPECT_EQ(widePlacements.size(), kStationCount)
      << "全景下站点标签也必须全部保留，不能因字小而裁掉";
  for (const auto& placement : widePlacements)
  {
    EXPECT_GE(placement.pixelSize, ant_ui::view::kMinTextPixelSize)
        << "任何缩放下标签字号都不能低于下限";
  }

  ant_ui::view::Camera legible;
  legible.setViewport(QSizeF(1600.0, 1000.0));
  legible.focusOnRegion(QRectF(40.0, 40.0, 12.0, 8.0), 0.0);

  ant_ui::view::clearTextMetricsCache();
  timer.restart();
  QVector<ant_ui::view::TextPlacement> placements =
      ant_ui::view::layoutTexts(geometry.texts, legible, QRect(0, 0, 1600, 1000), 1.0);
  const double textColdMs = elapsedMs(timer);
  ASSERT_FALSE(placements.isEmpty()) << "可读缩放下必须有标签，否则基准测不到负担";

  timer.restart();
  for (int frame = 0; frame < 10; ++frame)
  {
    placements = ant_ui::view::layoutTexts(geometry.texts, legible, QRect(0, 0, 1600, 1000), 1.0);
  }
  const double textWarmMs = elapsedMs(timer) / 10.0;

  // 静止帧 = 文字布局（热）+ 场景未变时的零开销；编辑/缩放帧才叠加 build 与线展开。
  // 注意：QPainter 的实际栅格化不在这里，全景绘制成本见 WideZoomLabelDrawCost。
  const double steadyFrameMs = textWarmMs;
  const double worstFrameMs = buildMs + lineMs + textColdMs;
  std::printf(
      "[bench] 1 万站点 / 1.5 万路径 | build=%.1f ms | 线展开=%.1f ms(%d 顶点) | "
      "文字冷=%.2f ms 热=%.3f ms(%d 条) | 全景文字=%.3f ms(首帧 %.2f, 保留 %d 条) | "
      "静止帧=%.3f ms | 最坏帧=%.1f ms\n",
      buildMs, lineMs, static_cast<int>(quads.size()), textColdMs, textWarmMs,
      static_cast<int>(placements.size()), wideMs, wideFirstMs,
      static_cast<int>(widePlacements.size()), steadyFrameMs, worstFrameMs);

  // 阈值：Debug 构建留足余量的同时，仍能挡住"每帧 O(n) 重复计算"这类回归。
  EXPECT_LT(buildMs, 400.0) << "MarkerStore::build 超预算";
  EXPECT_LT(lineMs, 200.0) << "线展开超预算";
  EXPECT_LT(wideMs, 50.0) << "全景文字布局仍应命中缓存、接近零开销";
  EXPECT_LT(textColdMs, 300.0) << "文字冷启动超预算（换字号/首次加载）";
  EXPECT_LT(textWarmMs, 20.0) << "静止帧文字布局超预算（50 FPS 的 50% 预算）";
  EXPECT_LT(worstFrameMs, 800.0) << "最坏帧（图元+缩放+首帧文字）超预算";
}

TEST(RenderBench, TextLayoutIsGroupedByFontSize)
{
  // 分桶是"setFont 次数从 N 降到字号数"的前提：同一字号的文字必须连续。
  QVector<ant_ui::view::TextItem> items;
  for (int i = 0; i < 200; ++i)
  {
    ant_ui::view::TextItem item;
    item.world = QVector3D(static_cast<float>(i % 20), static_cast<float>(i / 20), 0.0f);
    item.heightMeters = (i % 2 == 0) ? 1.0f : 3.0f;  // 9.6→10 px / 28.8 px
    item.text = QStringLiteral("N%1").arg(i);
    items.append(item);
  }

  const ant_ui::view::Camera camera = benchCamera();
  const auto placements = ant_ui::view::layoutTexts(items, camera, QRect(0, 0, 1600, 1000), 1.0);
  ASSERT_FALSE(placements.isEmpty());

  bool nonDecreasing = true;
  QSet<int> sizes;
  for (int i = 0; i < placements.size(); ++i)
  {
    sizes.insert(placements.at(i).pixelSize);
    if (i > 0 && placements.at(i).pixelSize < placements.at(i - 1).pixelSize)
    {
      nonDecreasing = false;
    }
  }
  EXPECT_TRUE(nonDecreasing) << "必须按字号升序分组，才能每个字号只 setFont 一次";
  EXPECT_GT(sizes.size(), 1) << "样例应产生多个字号（否则分桶没有被验证）";
}

TEST(RenderBench, TextLayoutCullsOutsideViewport)
{
  ant_ui::view::Camera camera;
  camera.setViewport(QSizeF(400.0, 300.0));
  camera.focusOnRegion(QRectF(0.0, 0.0, 10.0, 10.0), 0.0);

  QVector<ant_ui::view::TextItem> items;
  for (int i = 0; i < 100; ++i)
  {
    ant_ui::view::TextItem inside;
    inside.world = QVector3D(static_cast<float>(i % 10), static_cast<float>(i / 10), 0.0f);
    inside.heightMeters = 0.4f;
    inside.text = QStringLiteral("in%1").arg(i);
    items.append(inside);

    ant_ui::view::TextItem outside;  // 远在视口之外
    outside.world = QVector3D(static_cast<float>(1000 + i), -1000.0f, 0.0f);
    outside.heightMeters = 0.4f;
    outside.text = QStringLiteral("out%1").arg(i);
    items.append(outside);
  }

  const auto placements = ant_ui::view::layoutTexts(items, camera, QRect(0, 0, 400, 300), 1.0);
  for (const auto& placement : placements)
  {
    EXPECT_FALSE(placement.text.startsWith(QStringLiteral("out")))
        << "视口外的文字不应进入绘制列表";
  }
}

TEST(RenderBench, QPainterTextCostAtLegibleZoom)
{
  // 放大后屏幕内标签数有限，此时每帧文字开销与站点总数无关；
  // 全景下所有标签都会绘制（不裁掉），成本见 WideZoomLabelDrawCost。
  const QVector<ant_ui::view::MapMarker> batch = buildBatch();
  ant_ui::view::MarkerStore store;
  store.apply(batch);
  const ant_ui::view::MarkerGeometry geometry = store.build();

  // 放大到 12×8 m 的范围（≈ 133 px/m，字号 0.38 m → 50 px）。
  ant_ui::view::Camera camera;
  camera.setViewport(QSizeF(1600.0, 1000.0));
  camera.focusOnRegion(QRectF(40.0, 40.0, 12.0, 8.0), 0.0);

  ant_ui::view::clearTextMetricsCache();
  const auto placements =
      ant_ui::view::layoutTexts(geometry.texts, camera, QRect(0, 0, 1600, 1000), 1.0);
  ASSERT_FALSE(placements.isEmpty()) << "放大后必须有可读标签";
  ASSERT_LT(placements.size(), 400) << "可读缩放下屏幕内的标签数应当有限";

  QImage canvas(1600, 1000, QImage::Format_ARGB32_Premultiplied);
  QElapsedTimer timer;
  timer.start();
  QPainter painter(&canvas);
  painter.setRenderHint(QPainter::TextAntialiasing, true);
  QFont font = painter.font();
  int currentPixelSize = -1;
  for (const auto& placement : placements)
  {
    if (placement.pixelSize != currentPixelSize)
    {
      currentPixelSize = placement.pixelSize;
      font.setPixelSize(currentPixelSize);
      painter.setFont(font);
    }
    painter.setPen(placement.color);
    painter.drawText(placement.anchor, placement.text);
  }
  painter.end();
  const double textDrawMs = elapsedMs(timer);

  std::printf("[bench] 可读缩放 QPainter 文字 %d 条 = %.1f ms\n",
              static_cast<int>(placements.size()), textDrawMs);

  // 50 FPS 的 50% 预算内；可读缩放下标签数被视口限住，这条闸门能挡住"突然画全量"。
  EXPECT_LT(textDrawMs, 10.0) << "可读缩放下的文字绘制超预算";
}

TEST(RenderBench, WideZoomKeepsAllLabels)
{
  // 回归：站点 ID 不能因为缩小后字太小而消失。
  QVector<ant_ui::view::TextItem> items;
  for (int i = 0; i < 5000; ++i)
  {
    ant_ui::view::TextItem item;
    item.world = QVector3D(static_cast<float>(i % 100), static_cast<float>(i / 100), 0.0f);
    item.heightMeters = 0.38f;
    item.text = QStringLiteral("N%1").arg(i);
    items.append(item);
  }

  ant_ui::view::Camera camera;
  camera.setViewport(QSizeF(1600.0, 1000.0));
  camera.focusOnRegion(QRectF(0.0, 0.0, 100.0, 100.0), 0.02);  // ≈9.6 px/m → 3.7 px 字高

  const auto placements = ant_ui::view::layoutTexts(items, camera, QRect(0, 0, 1600, 1000), 1.0);
  ASSERT_EQ(placements.size(), items.size()) << "全景下所有可见站点 ID 都必须保留";
  for (const auto& placement : placements)
  {
    EXPECT_EQ(placement.pixelSize, ant_ui::view::kMinTextPixelSize)
        << "低于可读下限时应按 10 px 绘制，而不是丢弃";
  }

  // 放大后字号必须继续随缩放增长（不是永久固定在 10 px）。
  ant_ui::view::Camera zoomed = camera;
  zoomed.focusOnRegion(QRectF(0.0, 0.0, 12.0, 8.0), 0.0);
  const auto zoomedPlacements =
      ant_ui::view::layoutTexts(items, zoomed, QRect(0, 0, 1600, 1000), 1.0);
  ASSERT_FALSE(zoomedPlacements.isEmpty()) << "放大后仍必须有站点标签";
  for (const auto& placement : zoomedPlacements)
  {
    EXPECT_GT(placement.pixelSize, ant_ui::view::kMinTextPixelSize)
        << "可读缩放下的字号应大于下限";
  }
}

TEST(RenderBench, WideZoomLabelDrawCost)
{
  // 需求改为“ID 始终显示”后，全景下 1 万条标签都会真正交给 QPainter；
  // 这里只记录成本并挡住病态回归，不代表 50 FPS 承诺。
  const QVector<ant_ui::view::MapMarker> batch = buildBatch();
  ant_ui::view::MarkerStore store;
  store.apply(batch);
  const ant_ui::view::MarkerGeometry geometry = store.build();

  const ant_ui::view::Camera camera = benchCamera();
  ant_ui::view::clearTextMetricsCache();
  const auto placements =
      ant_ui::view::layoutTexts(geometry.texts, camera, QRect(0, 0, 1600, 1000), 1.0);
  ASSERT_EQ(placements.size(), kStationCount);

  QImage canvas(1600, 1000, QImage::Format_ARGB32_Premultiplied);
  QElapsedTimer timer;
  timer.start();
  QPainter painter(&canvas);
  painter.setRenderHint(QPainter::TextAntialiasing, true);
  QFont font = painter.font();
  int currentPixelSize = -1;
  for (const auto& placement : placements)
  {
    if (placement.pixelSize != currentPixelSize)
    {
      currentPixelSize = placement.pixelSize;
      font.setPixelSize(currentPixelSize);
      painter.setFont(font);
    }
    painter.setPen(placement.color);
    painter.drawText(placement.anchor, placement.text);
  }
  painter.end();
  const double textDrawMs = elapsedMs(timer);

  std::printf("[bench] 全景 QPainter 文字 %d 条 = %.1f ms（全部保留）\n",
              static_cast<int>(placements.size()), textDrawMs);

  EXPECT_LT(textDrawMs, 500.0) << "全景文字绘制回归到病态耗时";
}

int main(int argc, char** argv)
{
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  QGuiApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

