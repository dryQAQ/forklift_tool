/**
 * @file view_math_test.cpp
 * @brief 视图层可测部分：相机坐标换算 + Marker 增量语义
 *
 * 不创建任何 GL 上下文，因此可在无显示器环境（CI、远程 shell）里运行。
 * 这是 W1 的"精度门槛"：一旦 screenToWorld 与正交投影不一致，
 * 点击就会选错站点，必须在这里发现而不是到现场才发现。
 */
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QPointF>
#include <QVector4D>

#include <algorithm>
#include <cmath>
#include <limits>

#include "ant_ui/view/camera.h"
#include "ant_ui/view/marker_store.h"
#include "ant_ui/view/ruler_ticks.h"
#include "ant_ui/view/viewport_export_plan.h"

using ant_ui::view::buildRulerTicks;
using ant_ui::view::Camera;
using ant_ui::view::formatRulerTick;
using ant_ui::view::MapMarker;
using ant_ui::view::MarkerAction;
using ant_ui::view::MarkerGeometry;
using ant_ui::view::MarkerShape;
using ant_ui::view::MarkerStore;
using ant_ui::view::niceRulerStep;
using ant_ui::view::kPointCloudExportPixelsPerMeter;
using ant_ui::view::kRulerTargetMajorSpacingPx;
using ant_ui::view::pointCloudExportPixelSize;
using ant_ui::view::Rgba;
using ant_ui::view::RulerTick;
using ant_ui::view::RulerTicks;
using ant_ui::view::StationIconKind;
using ant_ui::view::standardPointCloudExportCamera;
using ant_ui::view::ViewMode;
using ant_ui::view::ViewportExportInput;
using ant_ui::view::viewportExportPixelSize;

namespace
{

MapMarker makeMarker(const QString& ns, int id, MarkerShape shape, MarkerAction action)
{
  MapMarker marker;
  marker.ns = ns;
  marker.id = id;
  marker.shape = shape;
  marker.action = action;
  return marker;
}

Camera makeOrthoCamera(double centerX, double centerY, double scale, double width,
                       double height)
{
  Camera camera;
  camera.setMode(ViewMode::TopDownOrtho);
  camera.setViewport(QSizeF(width, height));
  camera.setCenter(centerX, centerY);
  camera.setScale(scale);
  return camera;
}

const RulerTick* findRulerTick(const QVector<RulerTick>& ticks, double world,
                               double tolerance = 1e-6)
{
  for (const RulerTick& tick : ticks)
  {
    if (std::abs(tick.world - world) <= tolerance)
    {
      return &tick;
    }
  }
  return nullptr;
}

/** @brief 标尺像素处的边缘世界值（测试里标尺长度与画布视口一致时可直接用像素）。 */
double edgeWorldAtPixel(const Camera& camera, Qt::Orientation orientation, int pixel)
{
  return orientation == Qt::Horizontal ? camera.screenToWorld(QPointF(pixel, 0.0)).x()
                                       : camera.screenToWorld(QPointF(0.0, pixel)).y();
}

/** @brief 单像素允许的世界误差：取该像素附近的边缘一阶差分，留 1.5 倍量化余量。 */
double edgeToleranceAtPixel(const Camera& camera, Qt::Orientation orientation, int lengthPixels,
                            int pixel)
{
  const int low = std::max(0, pixel - 1);
  const int high = std::min(lengthPixels - 1, pixel + 1);
  return std::abs(edgeWorldAtPixel(camera, orientation, high) -
                  edgeWorldAtPixel(camera, orientation, low)) *
             1.5 +
         1e-9;
}

}  // namespace

TEST(ViewCamera, CenterMapsToViewportCenter)
{
  const Camera camera = makeOrthoCamera(10.0, -5.0, 8.0, 800.0, 600.0);
  const QPointF screen = camera.worldToScreen(QPointF(10.0, -5.0));
  EXPECT_NEAR(screen.x(), 400.0, 1e-9);
  EXPECT_NEAR(screen.y(), 300.0, 1e-9);
}

TEST(ViewCamera, ScreenToWorldIsInverseOfWorldToScreen)
{
  const Camera camera = makeOrthoCamera(12.0, -3.0, 6.5, 1024.0, 768.0);

  const QPointF samples[] = {
      QPointF(0.0, 0.0),      QPointF(1023.0, 767.0), QPointF(512.0, 384.0),
      QPointF(37.0, 651.0),   QPointF(900.0, 120.0),
  };

  for (const auto& screen : samples)
  {
    const QPointF world = camera.screenToWorld(screen);
    const QPointF back = camera.worldToScreen(world);
    EXPECT_NEAR(back.x(), screen.x(), 1e-6) << "screen x=" << screen.x();
    EXPECT_NEAR(back.y(), screen.y(), 1e-6) << "screen y=" << screen.y();
  }
}

TEST(ViewCamera, ScreenOriginIsTopLeftInWorld)
{
  // 世界 Y 向上、屏幕 Y 向下：屏幕左上角应是世界坐标的「左 + 上」。
  const Camera camera = makeOrthoCamera(0.0, 0.0, 10.0, 800.0, 600.0);
  const QPointF topLeft = camera.screenToWorld(QPointF(0.0, 0.0));
  EXPECT_NEAR(topLeft.x(), -40.0, 1e-9);
  EXPECT_NEAR(topLeft.y(), 30.0, 1e-9);
}

TEST(ViewCamera, PanIsGrabSemantics)
{
  // 「抓住地图拖动」：拖拽起点下的世界点，拖到终点后仍在光标下。
  Camera camera = makeOrthoCamera(0.0, 0.0, 10.0, 800.0, 600.0);
  const QPointF grabbed = camera.screenToWorld(QPointF(100.0, 100.0));

  camera.panByPixels(50.0, -20.0);

  const QPointF underCursor = camera.screenToWorld(QPointF(150.0, 80.0));
  EXPECT_NEAR(underCursor.x(), grabbed.x(), 1e-9);
  EXPECT_NEAR(underCursor.y(), grabbed.y(), 1e-9);
}

TEST(ViewCamera, ZoomAroundCursorKeepsAnchor)
{
  Camera camera = makeOrthoCamera(3.0, 4.0, 8.0, 900.0, 700.0);
  const QPoint cursor(220, 480);
  const QPointF anchor = camera.screenToWorld(QPointF(cursor));

  camera.zoomBy(1.6);
  const QPointF moved = camera.screenToWorld(QPointF(cursor));
  camera.setCenter(camera.center().x() + (anchor.x() - moved.x()),
                   camera.center().y() + (anchor.y() - moved.y()));

  const QPointF fixed = camera.screenToWorld(QPointF(cursor));
  EXPECT_NEAR(fixed.x(), anchor.x(), 1e-9);
  EXPECT_NEAR(fixed.y(), anchor.y(), 1e-9);
}

TEST(ViewCamera, ScreenRectBecomesAxisAlignedRectInOrtho)
{
  const Camera camera = makeOrthoCamera(0.0, 0.0, 10.0, 800.0, 600.0);
  const QPolygonF polygon = camera.screenRectToWorld(QPointF(100, 100), QPointF(300, 200));

  ASSERT_EQ(polygon.size(), 4);
  EXPECT_NEAR(polygon.at(0).x(), -30.0, 1e-9);  // 左上
  EXPECT_NEAR(polygon.at(0).y(), 20.0, 1e-9);
  EXPECT_NEAR(polygon.at(2).x(), -10.0, 1e-9);  // 右下
  EXPECT_NEAR(polygon.at(2).y(), 10.0, 1e-9);
}

TEST(ViewCamera, RayFromScreenHitsPlaneAtScreenToWorldPoint)
{
  const Camera camera = makeOrthoCamera(-7.0, 5.0, 4.0, 640.0, 480.0);
  const QPointF screen(120.0, 400.0);
  const QPointF expected = camera.screenToWorld(screen);

  const auto ray = camera.rayFromScreen(screen);
  // 正交俯视：射线平行于 -Z，因此 XY 分量为 0、Z 分量非 0。
  EXPECT_LT(std::abs(ray.direction.x()), 1e-5f);
  EXPECT_LT(std::abs(ray.direction.y()), 1e-5f);
  ASSERT_GT(std::abs(ray.direction.z()), 1e-3f);

  const float t = -ray.origin.z() / ray.direction.z();
  const float x = ray.origin.x() + t * ray.direction.x();
  const float y = ray.origin.y() + t * ray.direction.y();

  EXPECT_NEAR(x, expected.x(), 1e-3);
  EXPECT_NEAR(y, expected.y(), 1e-3);
}

TEST(ViewCamera, RotatedRayStillHitsScreenToWorldPoint)
{
  // 旋转后射线仍要与 screenToWorld 落在同一世界点，否则基于射线的拾取会偏。
  Camera camera = makeOrthoCamera(-7.0, 5.0, 4.0, 640.0, 480.0);
  camera.setPlaneRotation(65.0);

  const QPointF screen(120.0, 400.0);
  const QPointF expected = camera.screenToWorld(screen);

  const auto ray = camera.rayFromScreen(screen);
  ASSERT_GT(std::abs(ray.direction.z()), 1e-3f);
  const float t = -ray.origin.z() / ray.direction.z();
  EXPECT_NEAR(ray.origin.x() + t * ray.direction.x(), expected.x(), 1e-3);
  EXPECT_NEAR(ray.origin.y() + t * ray.direction.y(), expected.y(), 1e-3);
}

TEST(ViewCamera, PerspectiveRayHitsPlaneAtScreenToWorldPoint)
{
  Camera camera;
  camera.setMode(ViewMode::Perspective);
  camera.setViewport(QSizeF(1280.0, 720.0));
  camera.setCenter(0.0, 0.0);
  camera.setPerspectiveDistance(60.0);
  camera.setRotation(35.0, 55.0);

  const QPointF screen(400.0, 500.0);
  const QPointF world = camera.screenToWorld(screen);

  const auto ray = camera.rayFromScreen(screen);
  ASSERT_GT(std::abs(ray.direction.z()), 1e-4f);
  const float t = -ray.origin.z() / ray.direction.z();
  EXPECT_NEAR(ray.origin.x() + t * ray.direction.x(), world.x(), 1e-2);
  EXPECT_NEAR(ray.origin.y() + t * ray.direction.y(), world.y(), 1e-2);
}

TEST(ViewCamera, FocusOnRegionFitsBoundsWithMargin)
{
  Camera camera = makeOrthoCamera(0.0, 0.0, 10.0, 800.0, 600.0);
  camera.focusOnRegion(QRectF(0.0, 0.0, 200.0, 100.0), 0.1);

  const QRectF visible = camera.visibleWorldRect();
  EXPECT_NEAR(camera.center().x(), 100.0, 1e-9);
  EXPECT_NEAR(camera.center().y(), 50.0, 1e-9);
  EXPECT_TRUE(visible.contains(QRectF(0.0, 0.0, 200.0, 100.0)));
}

// ------------------------------------------------------ 平面旋转（Alt+左键） --

TEST(ViewCamera, PlaneRotationTurnsPlaneCounterClockwise)
{
  Camera camera = makeOrthoCamera(0.0, 0.0, 10.0, 800.0, 600.0);
  camera.setPlaneRotation(90.0);
  EXPECT_TRUE(camera.hasPlaneRotation());

  // 逆时针 90°：世界 +X（原来朝右）转到屏幕上方，世界 +Y（原来朝上）转到左侧。
  const QPointF right = camera.worldToScreen(QPointF(1.0, 0.0));
  EXPECT_NEAR(right.x(), 400.0, 1e-6);
  EXPECT_NEAR(right.y(), 290.0, 1e-6);

  const QPointF up = camera.worldToScreen(QPointF(0.0, 1.0));
  EXPECT_NEAR(up.x(), 390.0, 1e-6);
  EXPECT_NEAR(up.y(), 300.0, 1e-6);

  // 视图中心是不动点。
  const QPointF center = camera.worldToScreen(QPointF(0.0, 0.0));
  EXPECT_NEAR(center.x(), 400.0, 1e-6);
  EXPECT_NEAR(center.y(), 300.0, 1e-6);
}

TEST(ViewCamera, PlaneRotationKeepsScreenWorldRoundTrip)
{
  Camera camera = makeOrthoCamera(12.0, -3.0, 6.5, 1024.0, 768.0);
  camera.setPlaneRotation(37.0);

  const QPointF samples[] = {
      QPointF(0.0, 0.0),    QPointF(1023.0, 767.0), QPointF(512.0, 384.0),
      QPointF(37.0, 651.0), QPointF(900.0, 120.0),
  };

  for (const auto& screen : samples)
  {
    const QPointF back = camera.worldToScreen(camera.screenToWorld(screen));
    EXPECT_NEAR(back.x(), screen.x(), 1e-6) << "screen x=" << screen.x();
    EXPECT_NEAR(back.y(), screen.y(), 1e-6) << "screen y=" << screen.y();
  }
}

TEST(ViewCamera, PlaneRotationPanIsGrabSemantics)
{
  // 旋转过的画布上拖动也必须"抓住"：起点下的世界点拖到终点后仍在光标下。
  Camera camera = makeOrthoCamera(0.0, 0.0, 10.0, 800.0, 600.0);
  camera.setPlaneRotation(30.0);

  const QPointF grabbed = camera.screenToWorld(QPointF(120.0, 500.0));
  camera.panByPixels(40.0, -25.0);

  const QPointF underCursor = camera.screenToWorld(QPointF(160.0, 475.0));
  EXPECT_NEAR(underCursor.x(), grabbed.x(), 1e-9);
  EXPECT_NEAR(underCursor.y(), grabbed.y(), 1e-9);
}

TEST(ViewCamera, PlaneRotationVisibleRectCoversRotatedViewport)
{
  Camera camera = makeOrthoCamera(-4.0, 9.0, 12.0, 900.0, 600.0);
  camera.setPlaneRotation(45.0);

  const QRectF visible = camera.visibleWorldRect().adjusted(-1e-6, -1e-6, 1e-6, 1e-6);
  const QPointF corners[] = {QPointF(0.0, 0.0), QPointF(900.0, 0.0), QPointF(900.0, 600.0),
                             QPointF(0.0, 600.0)};
  for (const auto& corner : corners)
  {
    const QPointF world = camera.screenToWorld(corner);
    EXPECT_TRUE(visible.contains(world))
        << "corner " << corner.x() << "," << corner.y() << " -> " << world.x() << ","
        << world.y();
  }
}

TEST(ViewCamera, PlaneRotationFocusKeepsRegionOnScreen)
{
  Camera camera = makeOrthoCamera(0.0, 0.0, 10.0, 800.0, 600.0);
  camera.setPlaneRotation(30.0);

  const QRectF region(10.0, 20.0, 120.0, 60.0);
  camera.focusOnRegion(region, 0.1);

  const QPointF corners[] = {
      QPointF(region.left(), region.top()), QPointF(region.right(), region.top()),
      QPointF(region.right(), region.bottom()), QPointF(region.left(), region.bottom())};
  for (const auto& corner : corners)
  {
    const QPointF screen = camera.worldToScreen(corner);
    EXPECT_GE(screen.x(), -1e-6);
    EXPECT_LE(screen.x(), 800.0 + 1e-6);
    EXPECT_GE(screen.y(), -1e-6);
    EXPECT_LE(screen.y(), 600.0 + 1e-6);
  }
}

TEST(ViewCamera, ViewMatrixAgreesWithScreenMappingWhenRotated)
{
  // 渲染走 viewProjection，点击/框选走 screenToWorld：两条路径必须一致，
  // 否则画布一转，看到的位置与点到的站点就会错开。
  Camera camera = makeOrthoCamera(5.0, -2.0, 7.0, 640.0, 480.0);
  camera.setPlaneRotation(30.0);

  const QPointF world(8.0, 3.0);
  const QPointF expected = camera.worldToScreen(world);

  const QVector4D clip = camera.viewProjection() * QVector4D(world.x(), world.y(), 0.0, 1.0);
  ASSERT_NE(clip.w(), 0.0);
  const double ndcX = clip.x() / clip.w();
  const double ndcY = clip.y() / clip.w();
  const QPointF screen((ndcX + 1.0) / 2.0 * 640.0, (1.0 - ndcY) / 2.0 * 480.0);

  EXPECT_NEAR(screen.x(), expected.x(), 1e-5);
  EXPECT_NEAR(screen.y(), expected.y(), 1e-5);
}

TEST(ViewCamera, PlaneRotationAngleNormalizes)
{
  Camera camera;
  camera.setPlaneRotation(-90.0);
  EXPECT_NEAR(camera.planeRotationDegrees(), 270.0, 1e-9);

  camera.rotateInPlaneBy(180.0);
  EXPECT_NEAR(camera.planeRotationDegrees(), 90.0, 1e-9);

  camera.setPlaneRotation(720.0);
  EXPECT_NEAR(camera.planeRotationDegrees(), 0.0, 1e-9);
  EXPECT_FALSE(camera.hasPlaneRotation());
}

TEST(ViewCamera, PlaneRotationDoesNotAffectPerspective)
{
  Camera plain;
  plain.setMode(ViewMode::Perspective);
  plain.setViewport(QSizeF(1280.0, 720.0));
  plain.setCenter(2.0, 3.0);
  plain.setPerspectiveDistance(60.0);
  plain.setRotation(35.0, 55.0);

  Camera rotated = plain;
  rotated.setPlaneRotation(45.0);

  const QPointF a = plain.worldToScreen(QPointF(9.0, -4.0));
  const QPointF b = rotated.worldToScreen(QPointF(9.0, -4.0));
  EXPECT_NEAR(a.x(), b.x(), 1e-9);
  EXPECT_NEAR(a.y(), b.y(), 1e-9);
}

TEST(ViewCamera, ViewTypeStringsMatchRvizNames)
{
  Camera camera;
  camera.setMode(ViewMode::TopDownOrtho);
  EXPECT_EQ(camera.viewTypeString(), QStringLiteral("rviz/TopDownOrtho"));

  EXPECT_TRUE(camera.setViewTypeString(QStringLiteral("rviz/XYOrbit")));
  EXPECT_EQ(camera.mode(), ViewMode::Perspective);

  EXPECT_TRUE(camera.setViewTypeString(QStringLiteral("rviz/TopDownOrtho")));
  EXPECT_EQ(camera.mode(), ViewMode::TopDownOrtho);
}

// ------------------------------------------------------------ MarkerStore --

TEST(MarkerStore, AddThenModifyReplacesSameKey)
{
  MarkerStore store;

  MapMarker sphere = makeMarker("stations", 1, MarkerShape::Sphere, MarkerAction::Add);
  sphere.position = QVector3D(1.0f, 2.0f, 0.0f);
  sphere.scale = QVector3D(0.6f, 0.6f, 0.6f);
  store.apply({sphere});
  ASSERT_EQ(store.markerCount(), 1);
  ASSERT_EQ(store.build().spheres.size(), 1);
  EXPECT_FLOAT_EQ(store.build().spheres.at(0).center.x(), 1.0f);

  MapMarker moved = sphere;
  moved.action = MarkerAction::Modify;
  moved.position = QVector3D(5.0f, 6.0f, 0.0f);
  store.apply({moved});

  EXPECT_EQ(store.markerCount(), 1);  // 同一 ns+id 覆盖，不是追加
  const MarkerGeometry geometry = store.build();
  ASSERT_EQ(geometry.spheres.size(), 1);
  EXPECT_FLOAT_EQ(geometry.spheres.at(0).center.x(), 5.0f);
  EXPECT_FLOAT_EQ(geometry.spheres.at(0).radii.x(), 0.3f);  // scale 是直径
}

TEST(MarkerStore, DeleteRemovesOnlyTargetKey)
{
  MarkerStore store;
  store.apply({makeMarker("a", 1, MarkerShape::Sphere, MarkerAction::Add),
               makeMarker("a", 2, MarkerShape::Sphere, MarkerAction::Add)});
  ASSERT_EQ(store.markerCount(), 2);

  store.apply({makeMarker("a", 1, MarkerShape::Sphere, MarkerAction::Delete)});
  EXPECT_EQ(store.markerCount(), 1);
  EXPECT_FALSE(store.contains(QStringLiteral("a") + QLatin1Char('\x1f') + QStringLiteral("1")));
}

TEST(MarkerStore, DeleteAllClearsEverything)
{
  MarkerStore store;
  store.apply({makeMarker("a", 1, MarkerShape::LineList, MarkerAction::Add),
               makeMarker("b", 1, MarkerShape::LineList, MarkerAction::Add)});
  ASSERT_EQ(store.markerCount(), 2);

  store.apply({makeMarker("", 0, MarkerShape::Sphere, MarkerAction::DeleteAll)});
  EXPECT_EQ(store.markerCount(), 0);
  EXPECT_TRUE(store.build().isEmpty());
}

TEST(MarkerStore, BuildsAllMarkerShapesUsedByTool)
{
  MarkerStore store;

  auto addPoints = [](MapMarker* marker, const QVector<QVector3D>& points) {
    marker->points = points;
  };

  MapMarker arrow = makeMarker("n", 1, MarkerShape::Arrow, MarkerAction::Add);
  addPoints(&arrow, {QVector3D(0, 0, 0), QVector3D(1, 0, 0)});
  arrow.scale = QVector3D(0.05f, 0.1f, 0.1f);

  MapMarker text = makeMarker("n", 2, MarkerShape::TextViewFacing, MarkerAction::Add);
  text.text = QStringLiteral("N001");
  text.scale = QVector3D(0, 0, 0.4f);

  MapMarker lineList = makeMarker("n", 3, MarkerShape::LineList, MarkerAction::Add);
  addPoints(&lineList, {QVector3D(0, 0, 0), QVector3D(1, 1, 0)});

  MapMarker strip = makeMarker("n", 4, MarkerShape::LineStrip, MarkerAction::Add);
  addPoints(&strip, {QVector3D(0, 0, 0), QVector3D(1, 0, 0), QVector3D(2, 0, 0)});

  MapMarker triangles = makeMarker("n", 5, MarkerShape::TriangleList, MarkerAction::Add);
  addPoints(&triangles,
            {QVector3D(0, 0, 0), QVector3D(1, 0, 0), QVector3D(0, 1, 0)});

  MapMarker cube = makeMarker("n", 6, MarkerShape::Cube, MarkerAction::Add);
  cube.scale = QVector3D(1.0f, 2.0f, 0.5f);

  MapMarker cylinder = makeMarker("n", 7, MarkerShape::Cylinder, MarkerAction::Add);
  cylinder.scale = QVector3D(0.2f, 0.2f, 1.0f);

  store.apply({arrow, text, lineList, strip, triangles, cube, cylinder});

  const MarkerGeometry geometry = store.build();
  EXPECT_EQ(geometry.arrows.size(), 1);
  EXPECT_EQ(geometry.texts.size(), 1);
  EXPECT_EQ(geometry.lineList.size(), 2);      // 一段 = 2 个顶点
  EXPECT_EQ(geometry.lineStrips.size(), 1);
  EXPECT_EQ(geometry.lineStrips.at(0).vertices.size(), 3);
  EXPECT_EQ(geometry.triangles.size(), 3);     // 一个三角 = 3 个顶点
  EXPECT_EQ(geometry.boxes.size(), 2);         // cube + cylinder
  EXPECT_GT(geometry.totalPrimitives(), 0);
}

TEST(MarkerStore, CubeListBuildsOneTranslucentBoxPerPoint)
{
  // 需求 15：对接点半透明橙色方框由工具以 CUBE_LIST 批量发出；
  // 渲染层必须把每个 point 展开成一个盒子，否则画布上只剩属性名。
  MarkerStore store;
  MapMarker cubes = makeMarker("json_v2_editor_connect_boxes", -1, MarkerShape::CubeList,
                               MarkerAction::Add);
  cubes.scale = QVector3D(1.2f, 1.2f, 0.05f);
  cubes.color = Rgba{1.0f, 0.6f, 0.18f, 0.25f};
  cubes.points = {QVector3D(1.0f, 2.0f, 0.02f), QVector3D(3.0f, -1.0f, 0.02f)};
  store.apply({cubes});

  const MarkerGeometry geometry = store.build();
  ASSERT_EQ(geometry.boxes.size(), 2);
  for (int i = 0; i < geometry.boxes.size(); ++i)
  {
    const auto& box = geometry.boxes.at(i);
    EXPECT_FLOAT_EQ(box.color.a, 0.25f) << "方框必须半透明";
    EXPECT_FLOAT_EQ(box.color.r, 1.0f);
    EXPECT_FLOAT_EQ(box.color.g, 0.6f);
    EXPECT_FLOAT_EQ(box.color.b, 0.18f);
    EXPECT_NEAR(box.transform.column(0).toVector3D().length(), 1.2f, 1e-5f);
    EXPECT_NEAR(box.transform.column(1).toVector3D().length(), 1.2f, 1e-5f);
    EXPECT_NEAR(box.transform.column(2).toVector3D().length(), 0.05f, 1e-5f);
    const QVector3D center = box.transform.map(QVector3D(0.0f, 0.0f, 0.0f));
    EXPECT_NEAR(center.x(), cubes.points.at(i).x(), 1e-5f);
    EXPECT_NEAR(center.y(), cubes.points.at(i).y(), 1e-5f);
    EXPECT_NEAR(center.z(), 0.02f, 1e-5f);
  }
}

TEST(MarkerStore, CubePoseTranslationIsNotRotated)
{
  // 回归：poseMatrix 若先 rotate 后 translate，CUBE/CUBE_LIST 的中心会被乘以旋转，
  // 现场表现为门控/梯控/库位方框整体错位，不在站点上。
  MarkerStore store;
  MapMarker cube = makeMarker("json_v2_editor_connect_boxes", 7, MarkerShape::Cube,
                              MarkerAction::Add);
  cube.position = QVector3D(10.0f, 20.0f, 0.5f);
  const double halfPi = 3.14159265358979323846 / 4.0;
  cube.orientationXyzw =
      QVector4D(0.0f, 0.0f, static_cast<float>(std::sin(halfPi)),
                static_cast<float>(std::cos(halfPi)));  // 绕 Z 旋转 90°
  cube.scale = QVector3D(2.0f, 1.0f, 0.5f);
  store.apply({cube});

  const MarkerGeometry geometry = store.build();
  ASSERT_EQ(geometry.boxes.size(), 1);
  const QMatrix4x4 transform = geometry.boxes.at(0).transform;
  const QVector3D center = transform.map(QVector3D(0.0f, 0.0f, 0.0f));
  EXPECT_NEAR(center.x(), 10.0f, 1e-5f);
  EXPECT_NEAR(center.y(), 20.0f, 1e-5f);
  EXPECT_NEAR(center.z(), 0.5f, 1e-5f);

  const QVector3D localX = transform.map(QVector3D(1.0f, 0.0f, 0.0f)) - center;
  const QVector3D localY = transform.map(QVector3D(0.0f, 1.0f, 0.0f)) - center;
  EXPECT_NEAR(localX.x(), 0.0f, 1e-5f) << "旋转 90° 后本地 X 应指向世界 Y";
  EXPECT_NEAR(localX.y(), 2.0f, 1e-5f);
  EXPECT_NEAR(localY.x(), -1.0f, 1e-5f) << "旋转 90° 后本地 Y 应指向世界 -X";
  EXPECT_NEAR(localY.y(), 0.0f, 1e-5f);
}

TEST(MarkerStore, TextMarkerKeepsHeightAndContent)
{
  MarkerStore store;
  MapMarker text = makeMarker("labels", 9, MarkerShape::TextViewFacing, MarkerAction::Add);
  text.text = QStringLiteral("库位16");
  text.scale = QVector3D(0.0f, 0.0f, 0.35f);
  text.position = QVector3D(3.0f, 4.0f, 0.1f);
  store.apply({text});

  const MarkerGeometry geometry = store.build();
  ASSERT_EQ(geometry.texts.size(), 1);
  EXPECT_EQ(geometry.texts.at(0).text, QStringLiteral("库位16"));
  EXPECT_FLOAT_EQ(geometry.texts.at(0).heightMeters, 0.35f);
}

TEST(MarkerStore, EmptyTextIsNotDrawn)
{
  MarkerStore store;
  MapMarker text = makeMarker("labels", 9, MarkerShape::TextViewFacing, MarkerAction::Add);
  text.text.clear();
  store.apply({text});

  EXPECT_TRUE(store.build().texts.isEmpty());
}

TEST(MarkerStore, StationIconMarkerIsAttachedToStationLabel)
{
  // 需求 9：标识图标请求（单独 namespace）并到同 id 的站点标签，不另画成文字。
  MarkerStore store;
  MapMarker label = makeMarker("json_v2_editor_labels", 5, MarkerShape::TextViewFacing,
                               MarkerAction::Add);
  label.text = QStringLiteral("N007(充电点1)");
  label.scale = QVector3D(0.0f, 0.0f, 0.35f);

  MapMarker icon = makeMarker("json_v2_editor_station_icons", 5,
                              MarkerShape::TextViewFacing, MarkerAction::Add);
  icon.text = QStringLiteral("CHARGE");
  icon.color = Rgba{0.09f, 0.65f, 0.45f, 1.0f};
  icon.position = QVector3D(3.0f, 4.0f, 0.5f);
  store.apply({label, icon});

  const MarkerGeometry geometry = store.build();
  ASSERT_EQ(geometry.texts.size(), 1);
  EXPECT_EQ(geometry.texts.at(0).text, QStringLiteral("N007(充电点1)"));
  EXPECT_EQ(geometry.texts.at(0).icon, StationIconKind::Charge);
  EXPECT_FLOAT_EQ(geometry.texts.at(0).iconColor.g, 0.65f);
  EXPECT_FLOAT_EQ(geometry.texts.at(0).iconWorld.x(), 3.0f);
  EXPECT_FLOAT_EQ(geometry.texts.at(0).iconWorld.y(), 4.0f);

  // 换绑定类型/删除图标后，标签不应残留旧图标。
  store.apply({makeMarker("json_v2_editor_station_icons", 5,
                          MarkerShape::TextViewFacing, MarkerAction::Delete)});
  const MarkerGeometry cleared = store.build();
  ASSERT_EQ(cleared.texts.size(), 1);
  EXPECT_EQ(cleared.texts.at(0).icon, StationIconKind::None);
}

TEST(MarkerStore, StationIconMarkerWithoutLabelIsNotDrawn)
{
  MarkerStore store;
  MapMarker stop = makeMarker("json_v2_editor_station_icons", 7,
                              MarkerShape::TextViewFacing, MarkerAction::Add);
  stop.text = QStringLiteral("STOP");
  store.apply({stop});

  const MarkerGeometry geometry = store.build();
  EXPECT_TRUE(geometry.texts.isEmpty()) << "图标只作为标签的附属内容出现";
}

TEST(RulerTicks, NiceStepUsesOneTwoFiveSeries)
{
  EXPECT_NEAR(niceRulerStep(0.9), 1.0, 1e-12);
  EXPECT_NEAR(niceRulerStep(1.1), 2.0, 1e-12);
  EXPECT_NEAR(niceRulerStep(2.1), 5.0, 1e-12);
  EXPECT_NEAR(niceRulerStep(5.1), 10.0, 1e-12);
  EXPECT_NEAR(niceRulerStep(9.9), 10.0, 1e-12);
  EXPECT_NEAR(niceRulerStep(0.03), 0.05, 1e-12);
  EXPECT_NEAR(niceRulerStep(0.0), 1.0, 1e-12);
}

TEST(RulerTicks, FormatsLabelsByMajorStep)
{
  EXPECT_EQ(formatRulerTick(0.0, 0.5), QStringLiteral("0"));
  EXPECT_EQ(formatRulerTick(-0.0, 0.5), QStringLiteral("0"));
  EXPECT_EQ(formatRulerTick(0.5, 0.5), QStringLiteral("0.5"));
  EXPECT_EQ(formatRulerTick(-10.0, 10.0), QStringLiteral("-10"));
  EXPECT_EQ(formatRulerTick(0.05, 0.05), QStringLiteral("0.05"));
  EXPECT_EQ(formatRulerTick(1234.0, 10.0), QStringLiteral("1234"));
}

TEST(RulerTicks, HorizontalOriginAndMajorSpacing)
{
  const Camera camera = makeOrthoCamera(0.0, 0.0, 8.0, 1000.0, 600.0);
  const RulerTicks result = buildRulerTicks(camera, Qt::Horizontal, 1000);
  const QVector<RulerTick>& ticks = result.ticks;
  ASSERT_FALSE(ticks.isEmpty());
  EXPECT_FALSE(result.scaleBar);

  const RulerTick* zero = findRulerTick(ticks, 0.0);
  ASSERT_NE(zero, nullptr);
  EXPECT_TRUE(zero->major);
  EXPECT_EQ(zero->pixel, 500);
  EXPECT_EQ(zero->label, QStringLiteral("0"));

  const RulerTick* ten = findRulerTick(ticks, 10.0);
  ASSERT_NE(ten, nullptr);
  EXPECT_TRUE(ten->major);
  EXPECT_EQ(ten->pixel, 580);
  EXPECT_EQ(ten->label, QStringLiteral("10"));

  const RulerTick* two = findRulerTick(ticks, 2.0);
  ASSERT_NE(two, nullptr);
  EXPECT_FALSE(two->major);
  EXPECT_TRUE(two->label.isEmpty());
  EXPECT_EQ(two->pixel, 516);
}

TEST(RulerTicks, VerticalOriginIsViewportCenter)
{
  const Camera camera = makeOrthoCamera(0.0, 0.0, 8.0, 800.0, 600.0);
  const RulerTicks result = buildRulerTicks(camera, Qt::Vertical, 600);
  const QVector<RulerTick>& ticks = result.ticks;
  ASSERT_FALSE(ticks.isEmpty());
  EXPECT_FALSE(result.scaleBar);

  const RulerTick* zero = findRulerTick(ticks, 0.0);
  ASSERT_NE(zero, nullptr);
  EXPECT_EQ(zero->pixel, 300);

  const RulerTick* ten = findRulerTick(ticks, 10.0);
  ASSERT_NE(ten, nullptr);
  EXPECT_EQ(ten->pixel, 220);
  EXPECT_TRUE(ten->major);
  EXPECT_EQ(ten->label, QStringLiteral("10"));
}

TEST(RulerTicks, OffsetCenterMapsToRulerCenter)
{
  const Camera camera = makeOrthoCamera(100.0, -50.0, 20.0, 800.0, 600.0);

  const RulerTicks horizontalResult = buildRulerTicks(camera, Qt::Horizontal, 800);
  const QVector<RulerTick>& horizontal = horizontalResult.ticks;
  ASSERT_FALSE(horizontal.isEmpty());
  const RulerTick* centerX = findRulerTick(horizontal, 100.0);
  ASSERT_NE(centerX, nullptr);
  EXPECT_EQ(centerX->pixel, 400);
  EXPECT_EQ(centerX->label, QStringLiteral("100"));

  const RulerTicks verticalResult = buildRulerTicks(camera, Qt::Vertical, 600);
  const QVector<RulerTick>& vertical = verticalResult.ticks;
  ASSERT_FALSE(vertical.isEmpty());
  const RulerTick* centerY = findRulerTick(vertical, -50.0);
  ASSERT_NE(centerY, nullptr);
  EXPECT_EQ(centerY->pixel, 300);
  EXPECT_EQ(centerY->label, QStringLiteral("-50"));
}

TEST(RulerTicks, PlaneRotationKeepsEdgeCoordinates)
{
  // 画布旋转后刻度取标尺所在画布边缘的世界坐标：仍然有刻度，且数值在该边缘上精确。
  Camera camera = makeOrthoCamera(0.0, 0.0, 8.0, 800.0, 600.0);
  camera.setPlaneRotation(30.0);

  const RulerTicks horizontal = buildRulerTicks(camera, Qt::Horizontal, 800);
  ASSERT_FALSE(horizontal.ticks.isEmpty());
  EXPECT_FALSE(horizontal.scaleBar);
  EXPECT_TRUE(horizontal.hint.isEmpty());
  for (const RulerTick& tick : horizontal.ticks)
  {
    EXPECT_NEAR(edgeWorldAtPixel(camera, Qt::Horizontal, tick.pixel), tick.world,
                edgeToleranceAtPixel(camera, Qt::Horizontal, 800, tick.pixel))
        << "pixel " << tick.pixel;
  }

  const RulerTicks vertical = buildRulerTicks(camera, Qt::Vertical, 600);
  ASSERT_FALSE(vertical.ticks.isEmpty());
  EXPECT_FALSE(vertical.scaleBar);
  for (const RulerTick& tick : vertical.ticks)
  {
    EXPECT_NEAR(edgeWorldAtPixel(camera, Qt::Vertical, tick.pixel), tick.world,
                edgeToleranceAtPixel(camera, Qt::Vertical, 600, tick.pixel))
        << "pixel " << tick.pixel;
  }

  int labeledTicks = 0;
  for (const RulerTick& tick : horizontal.ticks)
  {
    if (tick.major && !tick.label.isEmpty())
    {
      ++labeledTicks;
    }
  }
  EXPECT_GE(labeledTicks, 2);
}

TEST(RulerTicks, PerspectiveKeepsEdgeTicks)
{
  Camera camera = makeOrthoCamera(0.0, 0.0, 8.0, 800.0, 600.0);
  camera.setMode(ViewMode::Perspective);
  camera.setPerspectiveDistance(60.0);
  camera.setRotation(0.0, 60.0);

  const RulerTicks horizontal = buildRulerTicks(camera, Qt::Horizontal, 800);
  ASSERT_FALSE(horizontal.ticks.isEmpty()) << horizontal.hint.toStdString();
  EXPECT_FALSE(horizontal.scaleBar) << horizontal.hint.toStdString();
  for (const RulerTick& tick : horizontal.ticks)
  {
    EXPECT_NEAR(edgeWorldAtPixel(camera, Qt::Horizontal, tick.pixel), tick.world,
                edgeToleranceAtPixel(camera, Qt::Horizontal, 800, tick.pixel))
        << "pixel " << tick.pixel;
  }

  const RulerTicks vertical = buildRulerTicks(camera, Qt::Vertical, 600);
  ASSERT_FALSE(vertical.ticks.isEmpty()) << vertical.hint.toStdString();
  EXPECT_FALSE(vertical.scaleBar) << vertical.hint.toStdString();
  for (const RulerTick& tick : vertical.ticks)
  {
    EXPECT_NEAR(edgeWorldAtPixel(camera, Qt::Vertical, tick.pixel), tick.world,
                edgeToleranceAtPixel(camera, Qt::Vertical, 600, tick.pixel))
        << "pixel " << tick.pixel;
  }
}

TEST(RulerTicks, NearNinetyDegreesFallsBackToScaleBar)
{
  // 90° 时世界 X 沿顶边、世界 Y 沿左边几乎不变，无法给出线性坐标：退化为比例尺但不空白。
  Camera camera = makeOrthoCamera(0.0, 0.0, 8.0, 800.0, 600.0);
  camera.setPlaneRotation(90.0);

  const RulerTicks horizontal = buildRulerTicks(camera, Qt::Horizontal, 800);
  ASSERT_FALSE(horizontal.ticks.isEmpty());
  EXPECT_TRUE(horizontal.scaleBar);
  EXPECT_GT(horizontal.ticks.size(), 3);

  int labels = 0;
  for (const RulerTick& tick : horizontal.ticks)
  {
    if (!tick.label.isEmpty())
    {
      ++labels;
      EXPECT_TRUE(tick.label.endsWith(QStringLiteral(" m"))) << tick.label.toStdString();
    }
  }
  EXPECT_EQ(labels, 1) << "比例尺只需要一个格值标签";

  const RulerTicks vertical = buildRulerTicks(camera, Qt::Vertical, 600);
  ASSERT_FALSE(vertical.ticks.isEmpty());
  EXPECT_TRUE(vertical.scaleBar);
}

TEST(RulerTicks, InvalidCameraReportsHintInsteadOfCrash)
{
  Camera camera = makeOrthoCamera(0.0, 0.0, 8.0, 800.0, 600.0);
  camera.setScale(std::numeric_limits<double>::quiet_NaN());

  const RulerTicks horizontal = buildRulerTicks(camera, Qt::Horizontal, 800);
  EXPECT_TRUE(horizontal.ticks.isEmpty());
  EXPECT_FALSE(horizontal.scaleBar);
  EXPECT_FALSE(horizontal.hint.isEmpty());
}

TEST(RulerTicks, ExtremeZoomStaysBoundedAndReadable)
{
  const Camera camera = makeOrthoCamera(0.0, 0.0, 5000.0, 4000.0, 3000.0);
  const RulerTicks result = buildRulerTicks(camera, Qt::Horizontal, 4000);
  const QVector<RulerTick>& ticks = result.ticks;
  ASSERT_FALSE(ticks.isEmpty());
  EXPECT_FALSE(result.scaleBar);
  EXPECT_LT(ticks.size(), 1000);

  int lastMajorPixel = -1;
  int minimumSpacing = 100000;
  for (const RulerTick& tick : ticks)
  {
    if (!tick.major)
    {
      continue;
    }
    if (lastMajorPixel >= 0)
    {
      minimumSpacing = std::min(minimumSpacing, tick.pixel - lastMajorPixel);
    }
    lastMajorPixel = tick.pixel;
  }
  EXPECT_GE(minimumSpacing, 70);
}

TEST(ViewportExportPlan, UsesFourKLongEdgeFloorAndPreservesAspect)
{
  ViewportExportInput input;
  input.viewportSize = QSize(800, 600);
  input.devicePixelRatio = 1.0;
  input.orthographic = true;
  input.screenPixelsPerMeter = 20.0;

  EXPECT_EQ(viewportExportPixelSize(input), QSize(3840, 2880));
}

TEST(ViewportExportPlan, UsesTwicePhysicalPixelsWhenItExceedsFourK)
{
  ViewportExportInput input;
  input.viewportSize = QSize(1280, 720);
  input.devicePixelRatio = 2.0;
  input.orthographic = true;
  input.screenPixelsPerMeter = 10.0;

  EXPECT_EQ(viewportExportPixelSize(input), QSize(5120, 2880));
}

TEST(ViewportExportPlan, PointCloudNativeResolutionRaisesOrthoQualityOnly)
{
  ViewportExportInput input;
  input.viewportSize = QSize(1000, 500);
  input.devicePixelRatio = 1.0;
  input.orthographic = true;
  input.screenPixelsPerMeter = 10.0;
  input.nativePointCloudPixelsPerMeter = 100.0;
  // 3840/1000 = 3.84；2 × 100 / 10 = 20 是决定项。
  EXPECT_EQ(viewportExportPixelSize(input), QSize(20000, 10000));

  input.orthographic = false;
  EXPECT_EQ(viewportExportPixelSize(input), QSize(3840, 1920));
}

TEST(ViewportExportPlan, HasNoPixelBudgetClamp)
{
  ViewportExportInput input;
  input.viewportSize = QSize(4096, 2160);
  input.devicePixelRatio = 2.0;
  input.orthographic = true;
  input.screenPixelsPerMeter = 1.0;
  input.nativePointCloudPixelsPerMeter = 10000.0;
  // 这是一个极端质量要求：不能被截成旧的 16K/128MP 上限。
  EXPECT_EQ(viewportExportPixelSize(input), QSize(81920000, 43200000));
}

TEST(ViewportExportPlan, RejectsInvalidViewport)
{
  ViewportExportInput input;
  input.viewportSize = QSize(0, 600);
  EXPECT_TRUE(viewportExportPixelSize(input).isEmpty());
}

TEST(PointCloudExportPlan, UsesFixedMeterScaleIndependentOfScreenQuality)
{
  // 1 m 主刻度 = 标尺目标间距 = 导出 80 像素；与 4K、DPR、点云原生分辨率无关。
  EXPECT_DOUBLE_EQ(kPointCloudExportPixelsPerMeter, 80.0);
  EXPECT_DOUBLE_EQ(kPointCloudExportPixelsPerMeter, kRulerTargetMajorSpacingPx);
  EXPECT_EQ(pointCloudExportPixelSize(QSizeF(10.0, 5.0)), QSize(800, 400));
  EXPECT_EQ(pointCloudExportPixelSize(QSizeF(0.1, 0.05)), QSize(8, 4));
  EXPECT_EQ(pointCloudExportPixelSize(QSizeF(1.0, 1.0)), QSize(80, 80));
}

TEST(PointCloudExportPlan, RejectsRangeThatCannotMakeAWholePixel)
{
  EXPECT_TRUE(pointCloudExportPixelSize(QSizeF()).isEmpty());
  EXPECT_TRUE(pointCloudExportPixelSize(QSizeF(0.0, 5.0)).isEmpty());
  EXPECT_TRUE(pointCloudExportPixelSize(QSizeF(5.0, -1.0)).isEmpty());
  EXPECT_TRUE(pointCloudExportPixelSize(QSizeF(0.001, 1.0)).isEmpty());
  EXPECT_TRUE(pointCloudExportPixelSize(
                  QSizeF(std::numeric_limits<double>::quiet_NaN(), 1.0))
                  .isEmpty());
}

TEST(PointCloudExportPlan, BuildsFixedScaleCameraWithCenterAndRotation)
{
  Camera view = makeOrthoCamera(3.0, -2.0, 12.5, 640.0, 480.0);
  view.setPlaneRotation(30.0);

  Camera target;
  ASSERT_TRUE(standardPointCloudExportCamera(view, QSize(800, 400), &target));
  EXPECT_EQ(target.mode(), ViewMode::TopDownOrtho);
  EXPECT_EQ(target.viewport(), QSizeF(800.0, 400.0));
  EXPECT_DOUBLE_EQ(target.center().x(), 3.0);
  EXPECT_DOUBLE_EQ(target.center().y(), -2.0);
  EXPECT_DOUBLE_EQ(target.scale(), 80.0);
  EXPECT_DOUBLE_EQ(target.planeRotationDegrees(), 30.0);
  EXPECT_NEAR(target.worldToScreen(QPointF(3.0, -2.0)).x(), 400.0, 1e-9);
  EXPECT_NEAR(target.worldToScreen(QPointF(3.0, -2.0)).y(), 200.0, 1e-9);
  // 1 m 在视图轴向上恰为 80 个输出像素。
  const double c = std::cos(30.0 * 3.14159265358979323846 / 180.0);
  const double s = std::sin(30.0 * 3.14159265358979323846 / 180.0);
  // 相机平面 +u 方向对应世界方向 (cosθ, -sinθ)。
  const QPointF oneMeter = target.worldToScreen(QPointF(3.0 + c, -2.0 - s));
  EXPECT_NEAR(oneMeter.x() - 400.0, 80.0, 1e-6);
  EXPECT_NEAR(oneMeter.y() - 200.0, 0.0, 1e-6);
}

TEST(PointCloudExportPlan, RejectsNonOrthographicOrInvalidCameraTarget)
{
  Camera view = makeOrthoCamera(0.0, 0.0, 10.0, 640.0, 480.0);
  Camera target;
  EXPECT_FALSE(standardPointCloudExportCamera(view, QSize(), &target));
  EXPECT_FALSE(standardPointCloudExportCamera(view, QSize(800, 400), nullptr));

  view.setMode(ViewMode::Perspective);
  EXPECT_FALSE(standardPointCloudExportCamera(view, QSize(800, 400), &target));
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}
