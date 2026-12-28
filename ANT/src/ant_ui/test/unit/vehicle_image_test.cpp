/**
 * @file vehicle_image_test.cpp
 * @brief 车体 PNG 显示模式：配置解析、图片加载与屏幕放置（不含 GL）
 *
 * 并入 `ant_ui_vehicle_model_test` 目标（main 由 vehicle_model_test.cpp 提供），
 * 因此本文件不再定义 main。
 */
#include <gtest/gtest.h>

#include <QColor>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTransform>

#include <cmath>
#include <limits>
#include <optional>

#include "ant_ui/view/camera.h"
#include "ant_ui/view/vehicle_image.h"

using ant_ui::view::Camera;
using ant_ui::view::VehicleCenterDotConfig;
using ant_ui::view::VehicleDisplayMode;
using ant_ui::view::VehicleImageAdjust;
using ant_ui::view::VehicleImageConfig;
using ant_ui::view::kVehicleCenterDotAlpha;
using ant_ui::view::kVehicleIconRotateStepDegrees;
using ant_ui::view::kVehicleCenterDotDefaultDiameterPx;
using ant_ui::view::kVehicleCenterDotMaxDiameterPx;
using ant_ui::view::kVehicleCenterDotMinDiameterPx;
using ant_ui::view::loadVehicleImage;
using ant_ui::view::makeVehicleCenterDotConfig;
using ant_ui::view::makeVehicleImageConfig;
using ant_ui::view::orientVehicleImageForDisplay;
using ant_ui::view::parseVehicleDisplayMode;
using ant_ui::view::vehicleCenterDotScreenPos;
using ant_ui::view::vehicleImageDefaultAnchorNormalized;
using ant_ui::view::vehicleImageScreenTransform;

namespace
{

constexpr double kPi = 3.14159265358979323846;

/** @brief 默认相机：800×600 视口、8 px/m、中心 (0,0)、正交俯视。 */
Camera defaultCamera()
{
  Camera camera;
  camera.setViewport(QSizeF(800.0, 600.0));
  camera.setScale(8.0);
  camera.setCenter(0.0, 0.0);
  return camera;
}

void expectPointNear(const QPointF& actual, double x, double y, double tolerance = 1e-6)
{
  EXPECT_NEAR(actual.x(), x, tolerance);
  EXPECT_NEAR(actual.y(), y, tolerance);
}

}  // namespace

TEST(VehicleImage, ParseDisplayMode)
{
  // 默认图片：空串/未知值都按 png。
  EXPECT_EQ(parseVehicleDisplayMode(QString()), VehicleDisplayMode::Png);
  EXPECT_EQ(parseVehicleDisplayMode(QStringLiteral("png")), VehicleDisplayMode::Png);
  EXPECT_EQ(parseVehicleDisplayMode(QStringLiteral(" PNG ")), VehicleDisplayMode::Png);
  EXPECT_EQ(parseVehicleDisplayMode(QStringLiteral("jpg")), VehicleDisplayMode::Png);
  // 唯一显式选项：stl（忽略大小写/空白）。
  EXPECT_EQ(parseVehicleDisplayMode(QStringLiteral("stl")), VehicleDisplayMode::Stl);
  EXPECT_EQ(parseVehicleDisplayMode(QStringLiteral(" STL ")), VehicleDisplayMode::Stl);
}

TEST(VehicleImage, ConfigParsesValidValues)
{
  QString warning;
  const VehicleImageConfig png = makeVehicleImageConfig(
      QStringLiteral("png"), QStringLiteral(" C:/icons/agv.png "), QStringLiteral("3.5"), &warning);
  EXPECT_EQ(png.mode, VehicleDisplayMode::Png);
  EXPECT_EQ(png.imagePath, QStringLiteral("C:/icons/agv.png"));
  EXPECT_DOUBLE_EQ(png.lengthMeters, 3.5);
  EXPECT_TRUE(warning.isEmpty());

  const VehicleImageConfig defaults =
      makeVehicleImageConfig(QString(), QString(), QString(), &warning);
  EXPECT_EQ(defaults.mode, VehicleDisplayMode::Png);
  EXPECT_EQ(defaults.imagePath, QStringLiteral(":/agv-6.png"));
  EXPECT_DOUBLE_EQ(defaults.lengthMeters, ant_ui::view::kVehicleImageDefaultLengthMeters);
  EXPECT_TRUE(warning.isEmpty());

  const VehicleImageConfig stl =
      makeVehicleImageConfig(QStringLiteral("stl"), QString(), QStringLiteral("20"), &warning);
  EXPECT_EQ(stl.mode, VehicleDisplayMode::Stl);
  EXPECT_DOUBLE_EQ(stl.lengthMeters, 20.0);
  EXPECT_TRUE(warning.isEmpty());
}

TEST(VehicleImage, ConfigFallsBackOnInvalidValues)
{
  QString warning;
  const VehicleImageConfig unknownMode = makeVehicleImageConfig(
      QStringLiteral("image"), QString(), QString(), &warning);
  EXPECT_EQ(unknownMode.mode, VehicleDisplayMode::Png) << "未知模式按默认 png";
  EXPECT_TRUE(warning.contains(QStringLiteral("vehicle_display_mode")));

  const QString invalidLengths[] = {QStringLiteral("abc"), QStringLiteral("0"),
                                    QStringLiteral("-1"), QStringLiteral("999")};
  for (const QString& length : invalidLengths)
  {
    warning.clear();
    const VehicleImageConfig config =
        makeVehicleImageConfig(QStringLiteral("png"), QString(), length, &warning);
    EXPECT_DOUBLE_EQ(config.lengthMeters, ant_ui::view::kVehicleImageDefaultLengthMeters)
        << length.toStdString();
    EXPECT_TRUE(warning.contains(QStringLiteral("vehicle_image_length_m"))) << length.toStdString();
  }

  // 边界值合法。
  const VehicleImageConfig low = makeVehicleImageConfig(
      QStringLiteral("png"), QString(), QStringLiteral("0.2"), &warning);
  EXPECT_DOUBLE_EQ(low.lengthMeters, 0.2);
  EXPECT_TRUE(warning.isEmpty());

  const VehicleImageConfig high = makeVehicleImageConfig(
      QStringLiteral("png"), QString(), QStringLiteral("20"), &warning);
  EXPECT_DOUBLE_EQ(high.lengthMeters, 20.0);
  EXPECT_TRUE(warning.isEmpty());
}

TEST(VehicleImage, LoadsBundledPngResource)
{
  QString error;
  const QImage image = loadVehicleImage(QStringLiteral(":/agv-6.png"), &error);
  ASSERT_FALSE(image.isNull()) << error.toStdString();
  EXPECT_TRUE(error.isEmpty());
  EXPECT_EQ(image.size(), QSize(480, 270));
  EXPECT_TRUE(image.hasAlphaChannel()) << "内置车体图标是透明底 PNG";
}

TEST(VehicleImage, BuiltInImageIsRotated180ForCanvasDisplay)
{
  QImage source(2, 2, QImage::Format_ARGB32);
  const QColor topLeft(255, 0, 0);
  const QColor topRight(0, 255, 0);
  const QColor bottomLeft(0, 0, 255);
  const QColor bottomRight(255, 255, 0);
  source.setPixelColor(0, 0, topLeft);
  source.setPixelColor(1, 0, topRight);
  source.setPixelColor(0, 1, bottomLeft);
  source.setPixelColor(1, 1, bottomRight);

  const QImage builtIn =
      orientVehicleImageForDisplay(source, QStringLiteral(":/agv-6.png"));
  ASSERT_EQ(builtIn.size(), source.size());
  EXPECT_EQ(builtIn.pixelColor(0, 0), bottomRight) << "内置图显示前应旋转 180°";
  EXPECT_EQ(builtIn.pixelColor(1, 0), bottomLeft);
  EXPECT_EQ(builtIn.pixelColor(0, 1), topRight);
  EXPECT_EQ(builtIn.pixelColor(1, 1), topLeft);

  const QImage qrcForm =
      orientVehicleImageForDisplay(source, QStringLiteral("qrc:/agv-6.png"));
  EXPECT_EQ(qrcForm.pixelColor(0, 0), bottomRight);

  // 用户自定义图片不做额外旋转，沿用图片自身的车头方向。
  const QImage custom =
      orientVehicleImageForDisplay(source, QStringLiteral("C:/images/agv-6.png"));
  EXPECT_EQ(custom.pixelColor(0, 0), topLeft);
  EXPECT_EQ(custom.pixelColor(1, 1), bottomRight);
}

TEST(VehicleImage, MissingOrBrokenImageReportsChineseReason)
{
  QString error;
  EXPECT_TRUE(loadVehicleImage(QStringLiteral(":/missing-agv-image.png"), &error).isNull());
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(error.contains(QStringLiteral("无法读取车体图片"))) << error.toStdString();

  error.clear();
  EXPECT_TRUE(loadVehicleImage(QString(), &error).isNull());
  EXPECT_TRUE(error.contains(QStringLiteral("为空"))) << error.toStdString();

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString broken = dir.filePath(QStringLiteral("broken.png"));
  QFile file(broken);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write("not an image");
  file.close();
  error.clear();
  EXPECT_TRUE(loadVehicleImage(broken, &error).isNull());
  EXPECT_TRUE(error.contains(QStringLiteral("无法读取车体图片"))) << error.toStdString();
}

TEST(VehicleImage, OrthoTransformCentersAndScalesAtPose)
{
  const Camera camera = defaultCamera();
  const QSize imageSize(480, 270);  // 与内置 agv-6.png 一致

  QTransform place;
  ASSERT_TRUE(vehicleImageScreenTransform(camera, imageSize, 10.0, -5.0, 0.0, 2.0, &place));
  ASSERT_TRUE(place.isInvertible());

  // 图片中心 = 车体位姿；(10,-5) 在 8 px/m 下是屏幕 (480,340)。
  expectPointNear(place.map(QPointF(240.0, 135.0)), 480.0, 340.0);

  // 需求 9：去掉 180° 翻转，图片 X 轴正方向就是车头；yaw=0 时图片右侧在 +X 一侧。
  expectPointNear(place.map(QPointF(0.0, 135.0)), 472.0, 340.0);
  expectPointNear(place.map(QPointF(480.0, 135.0)), 488.0, 340.0);

  // 不再旋转 180°：图片顶行仍在中心上方，底行在中心下方（纯旋转，不镜像）。
  expectPointNear(place.map(QPointF(240.0, 0.0)), 480.0, 335.5);
  expectPointNear(place.map(QPointF(240.0, 270.0)), 480.0, 344.5);

  // 世界长度 2 m → 屏幕宽 16 px，高按 270/480 比例 = 1.125 m → 9 px。
  const QPointF topLeft = place.map(QPointF(0.0, 0.0));
  const QPointF topRight = place.map(QPointF(480.0, 0.0));
  EXPECT_NEAR(std::hypot(topRight.x() - topLeft.x(), topRight.y() - topLeft.y()), 16.0, 1e-6);
  const QPointF bottomLeft = place.map(QPointF(0.0, 270.0));
  EXPECT_NEAR(std::hypot(bottomLeft.x() - topLeft.x(), bottomLeft.y() - topLeft.y()), 9.0, 1e-6);
}

TEST(VehicleImage, BuiltInDefaultAnchorUsesForkMarkerMidpoint)
{
  // 内置图显示前已翻 180°：两叉臂黑色标记的中点约在显示图 (0.8, 0.5)，
  // 而不是图片中心；自定义图保持居中，避免改变现场已有标定。
  expectPointNear(vehicleImageDefaultAnchorNormalized(QStringLiteral(":/agv-6.png")),
                  0.8, 0.5);
  expectPointNear(vehicleImageDefaultAnchorNormalized(QStringLiteral("qrc:/agv-6.png")),
                  0.8, 0.5);
  expectPointNear(vehicleImageDefaultAnchorNormalized(QStringLiteral("C:/icons/agv.png")),
                  0.5, 0.5);
  expectPointNear(vehicleImageDefaultAnchorNormalized(QString()), 0.5, 0.5);
  EXPECT_GT(kVehicleIconRotateStepDegrees, 0.0);
}

TEST(VehicleImage, AnchoredTransformKeepsAnchorAtPoseAndSupportsAdjustment)
{
  const Camera camera = defaultCamera();
  const QSize imageSize(480, 270);
  const QPointF anchor(0.8, 0.5);
  const QPointF anchorPixel(384.0, 135.0);
  QTransform place;

  // 默认锚点（两黑点中点）映射到 base_link；图片中心不再对齐位姿。
  ASSERT_TRUE(vehicleImageScreenTransform(camera, imageSize, 10.0, -5.0, 0.0, 2.0, anchor,
                                          VehicleImageAdjust(), &place));
  expectPointNear(place.map(anchorPixel), 480.0, 340.0);
  EXPECT_GT(std::hypot(place.map(QPointF(240.0, 135.0)).x() - 480.0,
                       place.map(QPointF(240.0, 135.0)).y() - 340.0),
            1.0);

  // 额外旋转围绕锚点，锚点本身不动；+90° 是画面上顺时针，图片 +X 指向屏幕下方。
  // 锚点在图片 x=384，图片右缘 x=480 距锚点 96 px × (16/480) = 3.2 px。
  VehicleImageAdjust rotated;
  rotated.rotationDeg = 90.0;
  ASSERT_TRUE(vehicleImageScreenTransform(camera, imageSize, 10.0, -5.0, 0.0, 2.0, anchor,
                                          rotated, &place));
  expectPointNear(place.map(anchorPixel), 480.0, 340.0);
  expectPointNear(place.map(QPointF(480.0, 135.0)), 480.0, 343.2);

  // 偏移按车头方向（前）+ 车体左侧（左）计算；yaw=0 时分别对应 +X 和 +Y。
  VehicleImageAdjust moved;
  moved.offsetForwardMeters = 0.5;
  moved.offsetLeftMeters = 0.25;
  ASSERT_TRUE(vehicleImageScreenTransform(camera, imageSize, 10.0, -5.0, 0.0, 2.0, anchor,
                                          moved, &place));
  expectPointNear(place.map(anchorPixel), 484.0, 338.0);

  // yaw=90° 时“向前”变成世界 +Y，因此图标锚点在屏幕上向上移。
  ASSERT_TRUE(vehicleImageScreenTransform(camera, imageSize, 10.0, -5.0, kPi / 2.0, 2.0,
                                          anchor, moved, &place));
  expectPointNear(place.map(anchorPixel), 478.0, 336.0);
}

TEST(VehicleImage, CenterDotMarksBaseLinkOrigin)
{
  // 位姿 (10,-5) 在默认相机（800×600、8 px/m）下是屏幕 (480,340)：
  // 预览点是一个固定屏幕尺寸的参考点，直接用位姿的屏幕位置。
  Camera camera = defaultCamera();
  const std::optional<QPointF> dot = vehicleCenterDotScreenPos(camera, 10.0, -5.0);
  ASSERT_TRUE(dot.has_value());
  expectPointNear(*dot, 480.0, 340.0);

  // 平面旋转/透视都沿用 Camera::worldToScreen，不另算一套投影。
  camera.setPlaneRotation(90.0);
  const std::optional<QPointF> rotated = vehicleCenterDotScreenPos(camera, 10.0, -5.0);
  ASSERT_TRUE(rotated.has_value());
  const QPointF rotatedExpected = camera.worldToScreen(QPointF(10.0, -5.0));
  expectPointNear(*rotated, rotatedExpected.x(), rotatedExpected.y());

  Camera perspective;
  perspective.setViewTypeString(QStringLiteral("rviz/XYOrbit"));
  const std::optional<QPointF> projected = vehicleCenterDotScreenPos(perspective, 0.0, 0.0);
  ASSERT_TRUE(projected.has_value());
  const QPointF projectedExpected = perspective.worldToScreen(QPointF(0.0, 0.0));
  expectPointNear(*projected, projectedExpected.x(), projectedExpected.y());

  // 非法位姿不画：画布上不会出现坐标为 NaN 的图元。
  EXPECT_FALSE(vehicleCenterDotScreenPos(camera, std::numeric_limits<double>::quiet_NaN(), 0.0)
                   .has_value());
  EXPECT_FALSE(vehicleCenterDotScreenPos(camera, 0.0, std::numeric_limits<double>::infinity())
                   .has_value());
}

TEST(VehicleImage, CenterDotConfigParsesSize)
{
  // 不写/空串 = 默认直径；合法范围 0–40（0 = 不显示）。
  QString warning;
  const VehicleCenterDotConfig defaults = makeVehicleCenterDotConfig(QString(), &warning);
  EXPECT_EQ(defaults.diameterPx, kVehicleCenterDotDefaultDiameterPx);
  EXPECT_TRUE(warning.isEmpty());

  const int validSizes[] = {kVehicleCenterDotMinDiameterPx, 12, kVehicleCenterDotMaxDiameterPx};
  for (const int size : validSizes)
  {
    warning.clear();
    const VehicleCenterDotConfig config =
        makeVehicleCenterDotConfig(QString::number(size), &warning);
    EXPECT_EQ(config.diameterPx, size) << size;
    EXPECT_TRUE(warning.isEmpty()) << size;
  }

  // 0 = 不显示：合法值，不算配置错误。
  warning.clear();
  EXPECT_EQ(makeVehicleCenterDotConfig(QStringLiteral("0"), &warning).diameterPx, 0);
  EXPECT_TRUE(warning.isEmpty());

  // 越界/非整数回退默认并告警。
  const QString invalidSizes[] = {QStringLiteral("-1"), QStringLiteral("41"),
                                  QStringLiteral("8.5"), QStringLiteral("abc")};
  for (const QString& invalid : invalidSizes)
  {
    warning.clear();
    const VehicleCenterDotConfig config = makeVehicleCenterDotConfig(invalid, &warning);
    EXPECT_EQ(config.diameterPx, kVehicleCenterDotDefaultDiameterPx) << invalid.toStdString();
    EXPECT_TRUE(warning.contains(QStringLiteral("vehicle_center_dot_size")))
        << invalid.toStdString();
  }

  // 样式常量：半透明红（0 < α < 255）。
  EXPECT_GT(kVehicleCenterDotAlpha, 0);
  EXPECT_LT(kVehicleCenterDotAlpha, 255);
}

TEST(VehicleImage, YawAndPlaneRotationFollowCamera)
{
  const QSize imageSize(480, 270);

  // yaw=90°（车头朝 +Y）：图片右侧朝屏幕上方，图片左侧在屏幕下方。
  {
    const Camera camera = defaultCamera();
    QTransform place;
    ASSERT_TRUE(
        vehicleImageScreenTransform(camera, imageSize, 0.0, 0.0, kPi / 2.0, 2.0, &place));
    expectPointNear(place.map(QPointF(240.0, 135.0)), 400.0, 300.0);
    expectPointNear(place.map(QPointF(0.0, 135.0)), 400.0, 308.0);
  }

  // 画布平面旋转 90°：yaw=0 时图片右侧朝屏幕上方、左侧朝屏幕下方。
  {
    Camera camera = defaultCamera();
    camera.setPlaneRotation(90.0);
    QTransform place;
    ASSERT_TRUE(vehicleImageScreenTransform(camera, imageSize, 0.0, 0.0, 0.0, 2.0, &place));
    expectPointNear(place.map(QPointF(240.0, 135.0)), 400.0, 300.0);
    expectPointNear(place.map(QPointF(0.0, 135.0)), 400.0, 308.0);
  }
}

TEST(VehicleImage, RejectsDegenerateInputs)
{
  const Camera camera = defaultCamera();
  const QSize imageSize(480, 270);
  QTransform place;

  EXPECT_FALSE(vehicleImageScreenTransform(camera, QSize(), 0.0, 0.0, 0.0, 2.0, &place));
  EXPECT_FALSE(vehicleImageScreenTransform(camera, imageSize, 0.0, 0.0, 0.0, 0.0, &place));
  EXPECT_FALSE(vehicleImageScreenTransform(camera, imageSize, 0.0, 0.0, 0.0, -1.0, &place));
  EXPECT_FALSE(vehicleImageScreenTransform(camera, imageSize, 0.0, 0.0, 0.0,
                                           std::numeric_limits<double>::quiet_NaN(), &place));
  EXPECT_FALSE(vehicleImageScreenTransform(
      camera, imageSize, std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0, 2.0, &place));
  EXPECT_FALSE(vehicleImageScreenTransform(camera, imageSize, 0.0, 0.0, 0.0, 2.0, nullptr));

  const QPointF anchor(0.8, 0.5);
  VehicleImageAdjust badRotation;
  badRotation.rotationDeg = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(vehicleImageScreenTransform(camera, imageSize, 0.0, 0.0, 0.0, 2.0, anchor,
                                           badRotation, &place));
  VehicleImageAdjust badOffset;
  badOffset.offsetForwardMeters = std::numeric_limits<double>::infinity();
  EXPECT_FALSE(vehicleImageScreenTransform(camera, imageSize, 0.0, 0.0, 0.0, 2.0, anchor,
                                           badOffset, &place));
  EXPECT_FALSE(vehicleImageScreenTransform(
      camera, imageSize, 0.0, 0.0, 0.0, 2.0,
      QPointF(std::numeric_limits<double>::quiet_NaN(), 0.5), VehicleImageAdjust(), &place));
}
