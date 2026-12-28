/**
 * @file map_view_smoke_test.cpp
 * @brief W1 冒烟：用真实地图目录把 GlMapView 驱动起来
 *
 * 不显示窗口（offscreen），只验证：
 *   - 地图目录能加载
 *   - Marker 能生成并转换
 *   - 视图接受数据、报告楼层与视角
 *   - 没有 GL 上下文时不会崩溃（走降级路径）
 */
#include <gtest/gtest.h>

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QWidget>

#include <cmath>
#include <algorithm>
#include <QLabel>

#include "ant_ui/storage/config_store.h"
#include "ant_ui/view/gl_map_view.h"
#include "ant_ui/view/map_view_window.h"
#include "ant_ui/view/marker_conversion.h"

namespace
{

// TXT 格式样例（地图编辑器的旧格式）
QString sampleTxtMapDirectory()
{
  return QStringLiteral(ANT_UI_TOOL_SAMPLE_MAP_DIR);
}

// JSON v2 格式样例（视图层的原生输入，6 个 json 文件）
QString sampleJsonMapDirectory()
{
  return QStringLiteral(ANT_UI_TOOL_ROOT_DIR) + QStringLiteral("/schema/schema_v2/converted");
}

}  // namespace

TEST(MapViewSmoke, CameraDefaultsToOrtho)
{
  ant_ui::view::GlMapView view;
  EXPECT_EQ(view.viewType(), QStringLiteral("rviz/TopDownOrtho"));
  view.setViewType(QStringLiteral("rviz/XYOrbit"));
  EXPECT_EQ(view.viewType(), QStringLiteral("rviz/XYOrbit"));
  view.toggleView();
  EXPECT_EQ(view.viewType(), QStringLiteral("rviz/TopDownOrtho"));
}

TEST(MapViewSmoke, AltLeftDragRotatesCanvasInPlane)
{
  ant_ui::view::GlMapView view;
  view.resize(800, 600);
  ASSERT_DOUBLE_EQ(view.camera().planeRotationDegrees(), 0.0);

  QMouseEvent press(QEvent::MouseButtonPress, QPointF(200.0, 300.0), Qt::LeftButton,
                    Qt::LeftButton, Qt::AltModifier);
  QApplication::sendEvent(&view, &press);

  QMouseEvent move(QEvent::MouseMove, QPointF(400.0, 300.0), Qt::NoButton, Qt::LeftButton,
                   Qt::AltModifier);
  QApplication::sendEvent(&view, &move);

  QMouseEvent release(QEvent::MouseButtonRelease, QPointF(400.0, 300.0), Qt::LeftButton,
                      Qt::NoButton, Qt::AltModifier);
  QApplication::sendEvent(&view, &release);

  // 拖右 200 px × 0.4°/px = 顺时针 80°（内部归一化为 280°）。
  EXPECT_NEAR(view.camera().planeRotationDegrees(), 280.0, 1e-6);
  EXPECT_TRUE(view.camera().hasPlaneRotation());

  // 旋转不改数据、不触发点击选中。
  EXPECT_EQ(view.viewType(), QStringLiteral("rviz/TopDownOrtho"));
}

TEST(MapViewSmoke, AltLeftDragInPerspectiveOnlyChangesYaw)
{
  ant_ui::view::GlMapView view;
  view.resize(800, 600);
  view.setViewType(QStringLiteral("rviz/XYOrbit"));

  const double yawBefore = view.camera().yawDegrees();
  const double pitchBefore = view.camera().pitchDegrees();

  QMouseEvent press(QEvent::MouseButtonPress, QPointF(200.0, 300.0), Qt::LeftButton,
                    Qt::LeftButton, Qt::AltModifier);
  QApplication::sendEvent(&view, &press);
  QMouseEvent move(QEvent::MouseMove, QPointF(300.0, 500.0), Qt::NoButton, Qt::LeftButton,
                   Qt::AltModifier);
  QApplication::sendEvent(&view, &move);
  QMouseEvent release(QEvent::MouseButtonRelease, QPointF(300.0, 500.0), Qt::LeftButton,
                      Qt::NoButton, Qt::AltModifier);
  QApplication::sendEvent(&view, &release);

  EXPECT_NEAR(view.camera().pitchDegrees(), pitchBefore, 1e-9);
  EXPECT_NEAR(view.camera().yawDegrees(), yawBefore + 320.0, 1e-6);  // 360 - 40
  EXPECT_DOUBLE_EQ(view.camera().planeRotationDegrees(), 0.0);
}

TEST(MapViewSmoke, AcceptsToolMarkerOutput)
{
  ant_ui::view::GlMapView view;

  visualization_msgs::MarkerArray array;
  visualization_msgs::Marker marker;
  marker.ns = "stations";
  marker.id = 3;
  marker.type = visualization_msgs::Marker::SPHERE;
  marker.action = visualization_msgs::Marker::ADD;
  marker.pose.position.x = 12.0;
  marker.pose.position.y = -4.0;
  marker.scale.x = 0.6;
  marker.scale.y = 0.6;
  marker.scale.z = 0.6;
  marker.color.g = 0.8f;
  marker.color.a = 1.0f;
  array.markers.push_back(marker);

  // 不应崩溃；坐标换算仍然可用（不依赖 GL）。
  view.setMarkers(ant_ui::view::fromRosMarkerArray(array));
  const QPointF world = view.screenToWorld(QPoint(0, 0));
  EXPECT_TRUE(std::isfinite(world.x()));
  EXPECT_TRUE(std::isfinite(world.y()));
}

TEST(MapViewSmoke, OpensJsonMapAndProducesMarkers)
{
  const QString directory = sampleJsonMapDirectory();
  if (!QDir(directory).exists())
  {
    GTEST_SKIP() << "JSON 样例地图不存在：" << directory.toStdString();
  }

  ant_ui::view::MapViewWindow window;
  QString error;
  ASSERT_TRUE(window.openDirectory(directory, &error)) << error.toStdString();

  // 目录能打开还不够：必须真的读到节点，否则只是"打开了一个空地图"。
  EXPECT_GT(window.renderedMarkerCount(), 0);
  EXPECT_GT(window.renderedNodeCount(), 0);
}

TEST(MapViewSmoke, LoadsSiblingPointCloud)
{
  const QString directory = sampleJsonMapDirectory();
  if (!QDir(directory).exists())
  {
    GTEST_SKIP() << "JSON 样例地图不存在：" << directory.toStdString();
  }

  // 复制地图 + 生成一个最小 PCD，验证"打开目录顺带加载点云"这条链路。
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  for (const QString& name : QDir(directory).entryList({QStringLiteral("*.json")}, QDir::Files))
  {
    QFile::copy(QDir(directory).filePath(name), temp.filePath(name));
  }

  QByteArray header;
  header += "FIELDS x y z\nSIZE 4 4 4\nTYPE F F F\nCOUNT 1 1 1\n";
  header += "WIDTH 4\nHEIGHT 1\nPOINTS 4\nDATA binary\n";
  QByteArray payload;
  const float values[12] = {0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3};
  payload.append(reinterpret_cast<const char*>(values), sizeof(values));
  QFile pcd(temp.filePath(QStringLiteral("cloud.pcd")));
  ASSERT_TRUE(pcd.open(QIODevice::WriteOnly));
  pcd.write(header + payload);
  pcd.close();

  ant_ui::view::MapViewWindow window;
  QString error;
  ASSERT_TRUE(window.openDirectory(temp.path(), &error)) << error.toStdString();
  EXPECT_EQ(window.renderedPointCount(), 4);
}

TEST(MapViewSmoke, MissingDirectoryIsReportedAsError)
{
  ant_ui::view::MapViewWindow window;
  QString error;
  EXPECT_FALSE(window.openDirectory(QStringLiteral("/nonexistent/ant_ui/map"), &error));
  EXPECT_FALSE(error.isEmpty());
}

TEST(MapViewSmoke, AltDragNearZeroSnapsToZero)
{
  ant_ui::view::GlMapView view;
  view.resize(800, 600);

  QMouseEvent press(QEvent::MouseButtonPress, QPointF(200.0, 300.0), Qt::LeftButton,
                    Qt::LeftButton, Qt::AltModifier);
  QApplication::sendEvent(&view, &press);
  QMouseEvent move(QEvent::MouseMove, QPointF(202.0, 300.0), Qt::NoButton, Qt::LeftButton,
                   Qt::AltModifier);
  QApplication::sendEvent(&view, &move);
  QMouseEvent release(QEvent::MouseButtonRelease, QPointF(202.0, 300.0), Qt::LeftButton,
                      Qt::NoButton, Qt::AltModifier);
  QApplication::sendEvent(&view, &release);

  // 2 px × 0.4°/px = 0.8°，落在 1° 吸附范围内 → 精确 0（标尺回到轴对齐状态）。
  EXPECT_DOUBLE_EQ(view.camera().planeRotationDegrees(), 0.0);
  EXPECT_FALSE(view.camera().hasPlaneRotation());
}

TEST(MapViewSmoke, ResetViewOrientationClearsPlaneRotation)
{
  ant_ui::view::GlMapView view;
  view.resize(800, 600);
  view.camera().setPlaneRotation(30.0);
  ASSERT_TRUE(view.camera().hasPlaneRotation());

  int cameraChanges = 0;
  QObject::connect(&view, &ant_ui::view::IMapView::cameraChanged, &view,
                   [&cameraChanges]() { ++cameraChanges; });

  view.resetViewOrientation();
  EXPECT_DOUBLE_EQ(view.camera().planeRotationDegrees(), 0.0);
  EXPECT_FALSE(view.camera().hasPlaneRotation());
  EXPECT_EQ(cameraChanges, 1);
}

TEST(MapViewSmoke, ImageLayersAreStoredInOrderAndCleared)
{
  ant_ui::view::GlMapView view;

  QImage image(4, 3, QImage::Format_Grayscale8);
  image.fill(255);
  image.scanLine(0)[0] = 0;

  ant_ui::view::MapImageLayer first;
  first.id = ant_ui::view::nextMapImageLayerId();
  first.image = image;
  first.worldRect = QRectF(-2.0, 1.0, 4.0, 3.0);
  first.sourceLabel = QStringLiteral("first.pcd");

  ant_ui::view::MapImageLayer second;
  second.id = ant_ui::view::nextMapImageLayerId();
  second.image = image;
  second.worldRect = QRectF(10.0, -5.0, 2.0, 2.0);

  view.setImageLayers({first, second});
  ASSERT_TRUE(view.hasImageLayers());
  ASSERT_EQ(view.imageLayers().size(), 2);
  EXPECT_EQ(view.imageLayers().at(0).id, first.id);
  EXPECT_EQ(view.imageLayers().at(1).id, second.id);
  EXPECT_EQ(view.imageLayers().at(0).worldRect, first.worldRect);
  EXPECT_EQ(view.imageLayers().at(1).worldRect, second.worldRect);

  // 同 id/revision/矩形重复设置不应被当成变化（外部点云逐帧刷新依赖这一点）。
  view.setImageLayers({first, second});
  ASSERT_EQ(view.imageLayers().size(), 2);

  view.clearImageLayers();
  EXPECT_FALSE(view.hasImageLayers());
  EXPECT_TRUE(view.imageLayers().isEmpty());
}

TEST(MapViewSmoke, RecommendedSnapshotSizeStartsAtTwicePhysicalPixels)
{
  ant_ui::view::GlMapView view;
  view.resize(800, 600);
  const qreal dpr = view.devicePixelRatioF() > 0.0 ? view.devicePixelRatioF() : 1.0;

  const QSize size = view.recommendedSnapshotSize();
  EXPECT_EQ(size, QSize(qRound(800 * dpr * 2.0), qRound(600 * dpr * 2.0)));
  EXPECT_GT(size.width(), 0);
  EXPECT_GT(size.height(), 0);
}

TEST(MapViewSmoke, RecommendedSnapshotSizeKeepsPointCloudNativeResolution)
{
  ant_ui::view::GlMapView view;
  view.resize(800, 600);
  view.camera().setScale(10.0);  // 画布 10 px/m

  // 点云图 800×600 px 覆盖 20×15 m = 40 px/m，是画布逻辑分辨率的 4 倍；
  // 导出尺寸应达到 800×4 × 600×4（屏幕 dpr 更高时取更大的那个），不再被固定
  // 长边（4096）限制。
  QImage cloud(800, 600, QImage::Format_RGBA8888);
  cloud.fill(Qt::transparent);
  ant_ui::view::MapImageLayer layer;
  layer.id = ant_ui::view::nextMapImageLayerId();
  layer.image = cloud;
  layer.worldRect = QRectF(0.0, 0.0, 20.0, 15.0);
  view.setImageLayers({layer});

  const qreal dpr = view.devicePixelRatioF() > 0.0 ? view.devicePixelRatioF() : 1.0;
  const double ratio = std::max(4.0, 2.0 * dpr);
  EXPECT_EQ(view.recommendedSnapshotSize(),
            QSize(qRound(800 * ratio), qRound(600 * ratio)));
}

TEST(MapViewSmoke, RecommendedSnapshotSizeIgnoresInvalidImageLayers)
{
  ant_ui::view::GlMapView view;
  view.resize(800, 600);
  view.camera().setScale(10.0);
  const QSize baseline = view.recommendedSnapshotSize();

  ant_ui::view::MapImageLayer invalid;
  invalid.id = ant_ui::view::nextMapImageLayerId();
  invalid.image = QImage();  // isValid() == false
  invalid.worldRect = QRectF(0.0, 0.0, 20.0, 15.0);
  view.setImageLayers({invalid});

  EXPECT_EQ(view.recommendedSnapshotSize(), baseline);
}

TEST(MapViewSmoke, ViewportSnapshotSizeUsesCurrentViewAndPointCloudNativeResolution)
{
  ant_ui::view::GlMapView view;
  view.resize(800, 600);
  view.camera().setScale(10.0);

  // 点云图原生 40 px/m，取 2 倍原生分辨率即 80 px/m；输出 800×600 的 8 倍。
  // 导出范围仍只由当前视野决定，不会被点云图的世界矩形扩大或切成点云外框。
  QImage cloud(800, 600, QImage::Format_RGBA8888);
  cloud.fill(Qt::transparent);
  ant_ui::view::MapImageLayer layer;
  layer.id = ant_ui::view::nextMapImageLayerId();
  layer.image = cloud;
  layer.worldRect = QRectF(0.0, 0.0, 20.0, 15.0);
  view.setImageLayers({layer});

  const qreal dpr = view.devicePixelRatioF() > 0.0 ? view.devicePixelRatioF() : 1.0;
  const double ratio = std::max({2.0 * dpr, 3840.0 / 800.0, 2.0 * 40.0 / 10.0});
  EXPECT_EQ(view.recommendedViewportSnapshotSize(),
            QSize(qRound(800.0 * ratio), qRound(600.0 * ratio)));
  EXPECT_DOUBLE_EQ(view.viewportSnapshotPointCloudPixelsPerMeter(), 40.0);
}

TEST(MapViewSmoke, ViewportSnapshotSizeFallsBackToViewportWithoutCloudImage)
{
  ant_ui::view::GlMapView view;
  view.resize(1920, 1080);
  view.camera().setScale(4.0);

  const qreal dpr = view.devicePixelRatioF() > 0.0 ? view.devicePixelRatioF() : 1.0;
  const double ratio = std::max(2.0 * dpr, 3840.0 / 1920.0);
  const QSize size = view.recommendedViewportSnapshotSize();
  EXPECT_EQ(size, QSize(qRound(1920.0 * ratio), qRound(1080.0 * ratio)));
  EXPECT_DOUBLE_EQ(view.viewportSnapshotPointCloudPixelsPerMeter(), 0.0);
}

TEST(MapViewSmoke, DuplicateImageLayerHasIndependentPixels)
{
  QImage image(4, 3, QImage::Format_Grayscale8);
  image.fill(255);
  image.scanLine(0)[0] = 0;

  ant_ui::view::MapImageLayer source;
  source.id = ant_ui::view::nextMapImageLayerId();
  source.image = image;
  source.worldRect = QRectF(-2.0, 1.0, 4.0, 3.0);
  source.userModified = false;

  ant_ui::view::MapImageLayer copy =
      ant_ui::view::duplicateMapImageLayer(source, QPointF(5.0, -2.0));
  EXPECT_NE(copy.id, source.id);
  EXPECT_EQ(copy.worldRect, source.worldRect.translated(QPointF(5.0, -2.0)));
  EXPECT_TRUE(copy.userModified);
  ASSERT_TRUE(copy.isValid());

  // 深拷贝：改副本像素不影响原图（后续橡皮擦依赖）。
  copy.image.scanLine(0)[0] = 255;
  EXPECT_EQ(qGray(source.image.pixel(0, 0)), 0);
  EXPECT_EQ(qGray(copy.image.pixel(0, 0)), 255);

  ant_ui::view::MapImageLayer invalid;
  invalid.id = 0;
  invalid.image = image;
  invalid.worldRect = QRectF(0.0, 0.0, 1.0, 1.0);
  EXPECT_FALSE(invalid.isValid());
  invalid.id = ant_ui::view::nextMapImageLayerId();
  invalid.image = QImage();
  EXPECT_FALSE(invalid.isValid());
}

TEST(MapViewSmoke, PointCloudColorsFollowSettings)
{
  using ant_ui::view::ConfigStore;
  using ant_ui::view::GlMapView;
  using ant_ui::view::PointCloudDisplayColors;

  const auto clearPointColorKeys = []() {
    ConfigStore::setValue(QStringLiteral("pointcloud_color_mode"), QString());
    ConfigStore::setValue(QStringLiteral("pointcloud_color"), QString());
    ConfigStore::setValue(QStringLiteral("pointcloud_color_low"), QString());
    ConfigStore::setValue(QStringLiteral("pointcloud_color_high"), QString());
  };
  clearPointColorKeys();

  // 默认：单色 #55aaff（含导入点云出图的栅格颜色）。
  {
    GlMapView view;
    const PointCloudDisplayColors colors = view.pointCloudDisplayColors();
    EXPECT_EQ(colors.low, QColor(QStringLiteral("#55aaff")));
    EXPECT_EQ(colors.high, QColor(QStringLiteral("#55aaff")));
    EXPECT_EQ(colors.image, QColor(QStringLiteral("#55aaff")));
  }

  // 单色：三个颜色都跟随配置。
  ConfigStore::setValue(QStringLiteral("pointcloud_color_mode"), QStringLiteral("single"));
  ConfigStore::setValue(QStringLiteral("pointcloud_color"), QStringLiteral("#ff0000"));
  {
    GlMapView view;
    const PointCloudDisplayColors colors = view.pointCloudDisplayColors();
    EXPECT_EQ(colors.low, QColor(QStringLiteral("#ff0000")));
    EXPECT_EQ(colors.high, QColor(QStringLiteral("#ff0000")));
    EXPECT_EQ(colors.image, QColor(QStringLiteral("#ff0000")));
  }

  // 高度渐变：低/高处色来自配置，栅格图用高处色。
  ConfigStore::setValue(QStringLiteral("pointcloud_color_mode"), QStringLiteral("gradient"));
  ConfigStore::setValue(QStringLiteral("pointcloud_color"), QString());
  ConfigStore::setValue(QStringLiteral("pointcloud_color_low"), QStringLiteral("#00ff00"));
  ConfigStore::setValue(QStringLiteral("pointcloud_color_high"), QStringLiteral("#0000ff"));
  {
    GlMapView view;
    const PointCloudDisplayColors colors = view.pointCloudDisplayColors();
    EXPECT_EQ(colors.low, QColor(QStringLiteral("#00ff00")));
    EXPECT_EQ(colors.high, QColor(QStringLiteral("#0000ff")));
    EXPECT_EQ(colors.image, QColor(QStringLiteral("#0000ff")));
  }

  // 跟随画布：默认底色是白色 #ffffff，取浅底对比色。
  ConfigStore::setValue(QStringLiteral("pointcloud_color_mode"), QStringLiteral("auto"));
  ConfigStore::setValue(QStringLiteral("pointcloud_color_low"), QString());
  ConfigStore::setValue(QStringLiteral("pointcloud_color_high"), QString());
  {
    GlMapView view;
    const PointCloudDisplayColors colors = view.pointCloudDisplayColors();
    EXPECT_EQ(colors.low, QColor(31, 79, 184));
    EXPECT_EQ(colors.high, QColor(209, 84, 26));
    EXPECT_EQ(colors.image, colors.high);
  }

  // 清空，避免影响本进程后续用例。
  clearPointColorKeys();
  {
    GlMapView view;
    EXPECT_EQ(view.pointCloudDisplayColors().low, QColor(QStringLiteral("#55aaff")));
  }
}

TEST(MapViewSmoke, ReloadCanvasPaletteAppliesLive)
{
  using ant_ui::view::ConfigStore;
  using ant_ui::view::GlMapView;

  const auto clearPointColorKeys = []() {
    ConfigStore::setValue(QStringLiteral("pointcloud_color_mode"), QString());
    ConfigStore::setValue(QStringLiteral("pointcloud_color"), QString());
    ConfigStore::setValue(QStringLiteral("pointcloud_color_low"), QString());
    ConfigStore::setValue(QStringLiteral("pointcloud_color_high"), QString());
  };
  ConfigStore::setValue(QStringLiteral("canvas_background"), QStringLiteral("#2B2F33"));
  clearPointColorKeys();

  GlMapView view;
  EXPECT_EQ(view.canvasBackground(), QColor(QStringLiteral("#2B2F33")));
  EXPECT_EQ(view.pointCloudDisplayColors().low, QColor(QStringLiteral("#55aaff")));

  // 与设置窗口保存后的路径一致：先改运行期配置，再重载调色板。
  ConfigStore::setValue(QStringLiteral("canvas_background"), QStringLiteral("#A9A9A9"));
  ConfigStore::setValue(QStringLiteral("pointcloud_color_mode"), QStringLiteral("single"));
  ConfigStore::setValue(QStringLiteral("pointcloud_color"), QStringLiteral("#ff0000"));
  view.reloadCanvasPalette();

  EXPECT_EQ(view.canvasBackground(), QColor(QStringLiteral("#A9A9A9")))
      << "已有地图视图应无需重启就换底色";
  EXPECT_EQ(view.pointCloudDisplayColors().low, QColor(QStringLiteral("#ff0000")));
  EXPECT_EQ(view.pointCloudDisplayColors().high, QColor(QStringLiteral("#ff0000")));
  EXPECT_EQ(view.pointCloudDisplayColors().image, QColor(QStringLiteral("#ff0000")));

  // 「跟随画布配色」：浅底取浅底对比色，验证重载后点的低/高处色同步变化。
  ConfigStore::setValue(QStringLiteral("pointcloud_color_mode"), QStringLiteral("auto"));
  ConfigStore::setValue(QStringLiteral("pointcloud_color"), QString());
  view.reloadCanvasPalette();
  EXPECT_EQ(view.pointCloudDisplayColors().low, QColor(31, 79, 184));
  EXPECT_EQ(view.pointCloudDisplayColors().high, QColor(209, 84, 26));

  ConfigStore::setValue(QStringLiteral("canvas_background"), QStringLiteral("#2B2F33"));
  clearPointColorKeys();
}

TEST(MapViewSmoke, RefreshAllCanvasPalettesCoversLiveViews)
{
  using ant_ui::view::ConfigStore;
  using ant_ui::view::GlMapView;

  ConfigStore::setValue(QStringLiteral("canvas_background"), QStringLiteral("#2B2F33"));
  // 未 show 的父控件 + 两个视图：隐藏/后台画布也必须被保存后的刷新覆盖。
  QWidget parent;
  GlMapView first(&parent);
  GlMapView second(&parent);
  ConfigStore::setValue(QStringLiteral("canvas_background"), QStringLiteral("#D0D4D8"));

  // 与设置窗口保存后的调用路径一致：不靠颜色差异标志，直接刷新所有画布。
  const int refreshed = ant_ui::view::refreshAllCanvasPalettes();
  EXPECT_EQ(refreshed, 2) << "保存后应刷新所有已创建视图";
  EXPECT_EQ(first.canvasBackground(), QColor(QStringLiteral("#D0D4D8")));
  EXPECT_EQ(second.canvasBackground(), QColor(QStringLiteral("#D0D4D8")));

  ConfigStore::setValue(QStringLiteral("canvas_background"), QStringLiteral("#2B2F33"));
}

int main(int argc, char** argv)
{
  // 无显示器环境（CI / ssh）也能跑：使用 offscreen 平台。
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  QApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
