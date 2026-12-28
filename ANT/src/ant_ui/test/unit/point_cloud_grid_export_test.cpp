/**
 * @file point_cloud_grid_export_test.cpp
 * @brief 点云 → XY 障碍栅格导出的单元测试（不依赖窗口/GL）
 */
#include <gtest/gtest.h>

#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <string>
#include <cmath>
#include <limits>

#include "ant_ui/view/point_cloud_grid_export.h"

namespace
{

ant_ui::view::PointCloud makeCloud()
{
  using ant_ui::view::Point3f;
  ant_ui::view::PointCloud cloud;
  // 2 m × 2 m 地面（z=0）：去地面后应全部消失。
  for (int x = 0; x <= 1; ++x)
  {
    for (int y = 0; y <= 1; ++y)
    {
      cloud.points.push_back(Point3f{static_cast<float>(x), static_cast<float>(y), 0.0f, 0.0f});
    }
  }
  cloud.points.push_back(Point3f{0.5f, 0.5f, 0.0f, 0.0f});
  // 两个障碍点落在同一 0.5 m 像素单元 (0.75, 0.75)。
  cloud.points.push_back(Point3f{0.75f, 0.75f, 1.0f, 0.0f});
  cloud.points.push_back(Point3f{0.75f, 0.75f, 1.1f, 0.0f});
  return cloud;
}

ant_ui::view::PointCloudGridOptions makeOptions()
{
  ant_ui::view::PointCloudGridOptions options;
  options.resolution = 0.5;
  options.padding = 0.0;
  options.fixedGround = true;
  options.groundZ = 0.0;
  options.groundThreshold = 0.2;
  options.hasMaxHeight = false;
  options.minPoints = 1;
  return options;
}

}  // namespace

TEST(PointCloudGridExport, ConvertsKnownCloudToGrayscaleGrid)
{
  const ant_ui::view::PointCloud cloud = makeCloud();
  ant_ui::view::PointCloudGridResult result;
  QString error;
  ASSERT_TRUE(ant_ui::view::buildPointCloudGrid(cloud, makeOptions(),
                                                QStringLiteral("cloud.png"), &result,
                                                &error))
      << error.toStdString();

  ASSERT_EQ(result.image.width(), 3);
  ASSERT_EQ(result.image.height(), 3);
  EXPECT_EQ(result.image.format(), QImage::Format_Grayscale8);
  EXPECT_EQ(result.summary.widthPx, 3);
  EXPECT_EQ(result.summary.heightPx, 3);
  EXPECT_DOUBLE_EQ(result.summary.resolution, 0.5);
  EXPECT_EQ(result.summary.inputPoints, std::uint64_t{7});
  EXPECT_EQ(result.summary.validPoints, std::uint64_t{7});
  EXPECT_EQ(result.summary.groundPoints, std::uint64_t{5});
  EXPECT_EQ(result.summary.projectedPoints, std::uint64_t{2});
  EXPECT_EQ(result.summary.occupiedPixels, std::uint64_t{1});

  // 障碍在 (u=1, v=1)：世界 (0.75, 0.75)，v = height-1-floor(0.75/0.5) = 1。
  EXPECT_EQ(qGray(result.image.pixel(1, 1)), 0);
  // 地面点全部被过滤，角落是背景。
  EXPECT_EQ(qGray(result.image.pixel(0, 0)), 255);

  const QJsonObject metadata =
      QJsonDocument::fromJson(result.metadataJson.toUtf8()).object();
  EXPECT_EQ(metadata.value(QStringLiteral("width_px")).toInt(), 3);
  EXPECT_EQ(metadata.value(QStringLiteral("height_px")).toInt(), 3);
  EXPECT_EQ(metadata.value(QStringLiteral("occupied_pixels")).toInt(), 1);
  EXPECT_EQ(metadata.value(QStringLiteral("points")).toObject()
                .value(QStringLiteral("ground")).toInt(),
            5);
  EXPECT_EQ(metadata.value(QStringLiteral("image")).toString(),
            QStringLiteral("cloud.png"));
}

TEST(PointCloudGridExport, SavesPngAndJsonSidecar)
{
  QTemporaryDir directory;
  ASSERT_TRUE(directory.isValid());

  ant_ui::view::PointCloudGridResult result;
  QString error;
  ASSERT_TRUE(ant_ui::view::buildPointCloudGrid(
      makeCloud(), makeOptions(), QStringLiteral("cloud.png"), &result, &error))
      << error.toStdString();

  const QString pngPath = directory.filePath(QStringLiteral("cloud.png"));
  ASSERT_TRUE(ant_ui::view::savePointCloudGrid(result, pngPath, &error))
      << error.toStdString();
  ASSERT_TRUE(QFileInfo::exists(pngPath));
  const QString jsonPath = directory.filePath(QStringLiteral("cloud.json"));
  ASSERT_TRUE(QFileInfo::exists(jsonPath));

  QImage loaded(pngPath);
  ASSERT_FALSE(loaded.isNull());
  const QImage grayscale = loaded.convertToFormat(QImage::Format_Grayscale8);
  EXPECT_EQ(qGray(grayscale.pixel(1, 1)), 0);
  EXPECT_EQ(qGray(grayscale.pixel(0, 0)), 255);
}

TEST(PointCloudGridExport, TransparentPointImageDrawsOnlyRetainedPoints)
{
  ant_ui::view::PointCloudGridOptions options = makeOptions();
  options.transparentPoints = true;

  ant_ui::view::PointCloudGridResult result;
  QString error;
  ASSERT_TRUE(ant_ui::view::buildPointCloudGrid(
      makeCloud(), options, QStringLiteral("points.png"), &result, &error))
      << error.toStdString();

  ASSERT_FALSE(result.image.isNull());
  EXPECT_EQ(result.image.format(), QImage::Format_RGBA8888);
  EXPECT_TRUE(result.image.hasAlphaChannel());
  EXPECT_EQ(result.summary.occupiedPixels, std::uint64_t{1});
  // 背景透明；障碍点像素是白色不透明（画布上再按主题着色）。
  EXPECT_EQ(qAlpha(result.image.pixel(0, 0)), 0);
  EXPECT_EQ(qAlpha(result.image.pixel(1, 1)), 255);
  EXPECT_EQ(qRed(result.image.pixel(1, 1)), 255);
  EXPECT_EQ(qGreen(result.image.pixel(1, 1)), 255);
  EXPECT_EQ(qBlue(result.image.pixel(1, 1)), 255);

  const QJsonObject metadata =
      QJsonDocument::fromJson(result.metadataJson.toUtf8()).object();
  EXPECT_EQ(metadata.value(QStringLiteral("occupied_pixels")).toInt(), 1);
  const QJsonObject colors = metadata.value(QStringLiteral("colors")).toObject();
  EXPECT_EQ(colors.value(QStringLiteral("background")).toInt(), 0);
  EXPECT_EQ(colors.value(QStringLiteral("obstacle")).toInt(), 0xFFFFFF);
}

TEST(PointCloudGridExport, DisplayOptionsUseFixedGroundBand)
{
  const ant_ui::view::PointCloudGridOptions options =
      ant_ui::view::pointCloudDisplayGridOptions();
  EXPECT_TRUE(options.fixedGround) << "显示点图以 Z=0 为固定地面";
  EXPECT_DOUBLE_EQ(options.groundZ, ant_ui::view::kPointCloudDisplayGroundZ);
  EXPECT_DOUBLE_EQ(options.groundThreshold,
                   ant_ui::view::kPointCloudDisplayMinHeightM);
  EXPECT_TRUE(options.hasMaxHeight);
  EXPECT_DOUBLE_EQ(options.maxHeight, ant_ui::view::kPointCloudDisplayMaxHeightM);
  EXPECT_TRUE(options.transparentPoints) << "画布显示用透明背景 RGBA 点图";
}

TEST(PointCloudGridExport, DisplayBandKeepsOnlyPointsInsideTenToFortyCm)
{
  using ant_ui::view::Point3f;
  ant_ui::view::PointCloud cloud;
  // 地面（z=0）：应被剔除。
  cloud.points.push_back(Point3f{0.0f, 0.0f, 0.0f, 0.0f});
  cloud.points.push_back(Point3f{1.25f, 1.0f, 0.0f, 0.0f});
  cloud.points.push_back(Point3f{0.75f, 0.75f, 0.0f, 0.0f});
  // z=0.05 m：地面阈值内，应剔除。
  cloud.points.push_back(Point3f{0.25f, 0.25f, 0.05f, 0.0f});
  // z=0.20 m：需求 2 的保留区间，应画 1 px。
  cloud.points.push_back(Point3f{0.75f, 0.75f, 0.20f, 0.0f});
  // z=0.50 m：超过 0.40 m 上限，应剔除。
  cloud.points.push_back(Point3f{1.0f, 0.25f, 0.50f, 0.0f});

  ant_ui::view::PointCloudGridOptions options =
      ant_ui::view::pointCloudDisplayGridOptions();
  options.resolution = 0.5;
  options.padding = 0.0;

  ant_ui::view::PointCloudGridResult result;
  QString error;
  ASSERT_TRUE(ant_ui::view::buildPointCloudGrid(
      cloud, options, QStringLiteral("display-band.png"), &result, &error))
      << error.toStdString();

  EXPECT_EQ(result.summary.projectedPoints, std::uint64_t{1})
      << "只应保留 0.20 m 高度的点";
  EXPECT_EQ(result.summary.occupiedPixels, std::uint64_t{1});
  EXPECT_EQ(result.summary.groundPoints, std::uint64_t{4})
      << "地面点 + z=0.05 都应按地面剔除";

  int opaque = 0;
  for (int y = 0; y < result.image.height(); ++y)
  {
    for (int x = 0; x < result.image.width(); ++x)
    {
      if (qAlpha(result.image.pixel(x, y)) != 0)
      {
        ++opaque;
      }
    }
  }
  EXPECT_EQ(opaque, 1);
}

TEST(PointCloudGridExport, RejectsCloudWithOnlyGround)
{
  ant_ui::view::PointCloud cloud;
  cloud.points.push_back(ant_ui::view::Point3f{0.0f, 0.0f, 0.0f, 0.0f});
  cloud.points.push_back(ant_ui::view::Point3f{1.0f, 1.0f, 0.0f, 0.0f});

  ant_ui::view::PointCloudGridResult result;
  QString error;
  EXPECT_FALSE(ant_ui::view::buildPointCloudGrid(cloud, makeOptions(),
                                                 QStringLiteral("ground.png"), &result,
                                                 &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_NE(error.indexOf(QStringLiteral("障碍")), -1) << error.toStdString();
  EXPECT_TRUE(result.image.isNull());
}

TEST(PointCloudGridExport, RejectsEmptyCloudAndInvalidSize)
{
  ant_ui::view::PointCloudGridResult result;
  QString error;
  EXPECT_FALSE(ant_ui::view::buildPointCloudGrid(
      ant_ui::view::PointCloud(), makeOptions(), QString(), &result, &error));
  EXPECT_FALSE(error.isEmpty());

  ant_ui::view::PointCloudGridOptions options = makeOptions();
  options.maxCells = 1;
  error.clear();
  EXPECT_FALSE(ant_ui::view::buildPointCloudGrid(
      makeCloud(), options, QString(), &result, &error));
  EXPECT_FALSE(error.isEmpty());
}

TEST(PointCloudGridExport, ZeroMaxCellsMeansUnlimitedPixels)
{
  // 「导出图片」传 maxCells=0：不再按 2000 万像素上限拦截转换。
  ant_ui::view::PointCloudGridOptions options = makeOptions();
  options.maxCells = 0;
  ant_ui::view::PointCloudGridResult result;
  QString error;
  ASSERT_TRUE(ant_ui::view::buildPointCloudGrid(
      makeCloud(), options, QStringLiteral("cloud.png"), &result, &error))
      << error.toStdString();
  EXPECT_EQ(result.image.width(), 3);
  EXPECT_EQ(result.image.height(), 3);

  // 自动调分辨率也只按 maxDimension；maxCells=0 不再抬分辨率。
  ant_ui::view::PointCloud large;
  large.points.push_back(ant_ui::view::Point3f{-1000.0f, -500.0f, 0.0f, 0.0f});
  large.points.push_back(ant_ui::view::Point3f{1000.0f, 500.0f, 0.0f, 0.0f});
  ant_ui::view::PointCloudGridOptions unlimited;
  unlimited.padding = 0.0;
  unlimited.maxCells = 0;
  const ant_ui::view::PointCloudGridOptions fitted =
      ant_ui::view::fitPointCloudGridOptionsToExtent(large, unlimited, 0);
  EXPECT_DOUBLE_EQ(fitted.resolution, unlimited.resolution)
      << "maxCells=0 时不应按像素数自动抬分辨率";
}

TEST(PointCloudGridExport, ConvertsSummaryToWorldRect)
{
  ant_ui::view::PointCloudGridSummary summary;
  summary.widthPx = 4;
  summary.heightPx = 2;
  summary.resolution = 0.5;
  summary.originX = -1.0;
  summary.originY = 2.0;
  const QRectF rect = ant_ui::view::pointCloudGridWorldRect(summary);
  ASSERT_TRUE(rect.isValid());
  EXPECT_DOUBLE_EQ(rect.left(), -1.0);
  EXPECT_DOUBLE_EQ(rect.y(), 2.0);
  EXPECT_DOUBLE_EQ(rect.width(), 2.0);
  EXPECT_DOUBLE_EQ(rect.height(), 1.0);

  ant_ui::view::PointCloudGridSummary invalid;
  EXPECT_FALSE(ant_ui::view::pointCloudGridWorldRect(invalid).isValid());
  invalid = summary;
  invalid.widthPx = 0;
  EXPECT_FALSE(ant_ui::view::pointCloudGridWorldRect(invalid).isValid());
  invalid = summary;
  invalid.resolution = 0.0;
  EXPECT_FALSE(ant_ui::view::pointCloudGridWorldRect(invalid).isValid());
}

TEST(PointCloudGridExport, FitsOptionsToExtentAndLimits)
{
  using ant_ui::view::Point3f;
  using ant_ui::view::PointCloud;
  using ant_ui::view::PointCloudGridOptions;

  // 小范围：默认 0.05 m/px 能放下，原样返回。
  PointCloud small;
  small.points.push_back(Point3f{0.0f, 0.0f, 0.0f, 0.0f});
  small.points.push_back(Point3f{1.0f, 1.0f, 0.0f, 0.0f});
  PointCloudGridOptions defaults;
  defaults.padding = 0.0;
  EXPECT_DOUBLE_EQ(ant_ui::view::fitPointCloudGridOptionsToExtent(small, defaults).resolution,
                   defaults.resolution);

  // 空点云/无有效点：原样返回。
  EXPECT_DOUBLE_EQ(
      ant_ui::view::fitPointCloudGridOptionsToExtent(PointCloud(), defaults).resolution,
      defaults.resolution);
  PointCloud onlyNan;
  onlyNan.points.push_back(Point3f{std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, 0.0f});
  EXPECT_DOUBLE_EQ(
      ant_ui::view::fitPointCloudGridOptionsToExtent(onlyNan, defaults).resolution,
      defaults.resolution);

  // 超大范围：按 maxCells 抬分辨率，估算像素数必须不超限。
  PointCloud large;
  large.points.push_back(Point3f{-1000.0f, -500.0f, 0.0f, 0.0f});
  large.points.push_back(Point3f{1000.0f, 500.0f, 0.0f, 0.0f});
  const PointCloudGridOptions fitted =
      ant_ui::view::fitPointCloudGridOptionsToExtent(large, defaults);
  EXPECT_GT(fitted.resolution, defaults.resolution);
  const auto estimatedCells = [&large, &fitted]() -> long double {
    const long double width = 2000.0L + 2.0L * fitted.padding;
    const long double height = 1000.0L + 2.0L * fitted.padding;
    return (std::ceil(width / fitted.resolution) + 2.0L) *
           (std::ceil(height / fitted.resolution) + 2.0L);
  };
  EXPECT_LE(estimatedCells(), static_cast<long double>(fitted.maxCells));

  // 长条形：单边不超过 maxDimension。
  PointCloud longCloud;
  longCloud.points.push_back(Point3f{0.0f, 0.0f, 0.0f, 0.0f});
  longCloud.points.push_back(Point3f{10000.0f, 1.0f, 0.0f, 0.0f});
  PointCloudGridOptions longOptions = defaults;
  longOptions.maxCells = 2000000000ULL;
  const int maxDimension = 512;
  const PointCloudGridOptions fittedLong =
      ant_ui::view::fitPointCloudGridOptionsToExtent(longCloud, longOptions, maxDimension);
  EXPECT_LE(std::ceil((10000.0 + 2.0 * fittedLong.padding) / fittedLong.resolution),
            static_cast<double>(maxDimension));
}
