/**
 * @file point_cloud_grid_export_smoke.cpp
 * @brief 点云栅格导出冒烟：合成点云断言 + 对话框默认值 + 可选真实 PCD 转换
 *
 * 用法：
 *   point_cloud_grid_export_smoke.exe
 *   point_cloud_grid_export_smoke.exe <input.pcd> <output.png> [maxHeight] [resolution]
 *
 * 不带参数时只做合成数据断言，不读任何工程文件；退出码 0 = 通过。
 * 带参数时额外用 ant_ui 的 PCD 解析 + 同一转换核心生成 PNG/JSON。
 */
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "ant_ui/ui/point_cloud_export_dialog.h"
#include "ant_ui/view/map_image_layer.h"
#include "ant_ui/view/point_cloud.h"
#include "ant_ui/view/point_cloud_grid_export.h"

namespace
{

int g_failures = 0;

void expect(bool condition, const char* what)
{
  if (condition)
  {
    std::printf("  PASS  %s\n", what);
    return;
  }
  ++g_failures;
  std::printf("  FAIL  %s\n", what);
}

ant_ui::view::PointCloud makeCloud()
{
  using ant_ui::view::Point3f;
  ant_ui::view::PointCloud cloud;
  for (int x = 0; x <= 1; ++x)
  {
    for (int y = 0; y <= 1; ++y)
    {
      cloud.points.push_back(
          Point3f{static_cast<float>(x), static_cast<float>(y), 0.0f, 0.0f});
    }
  }
  cloud.points.push_back(Point3f{0.5f, 0.5f, 0.0f, 0.0f});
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

void testSyntheticConversion()
{
  std::printf("== 1. 合成点云转换\n");
  ant_ui::view::PointCloudGridResult result;
  QString error;
  const bool ok = ant_ui::view::buildPointCloudGrid(
      makeCloud(), makeOptions(), QStringLiteral("cloud.png"), &result, &error);
  expect(ok, "转换成功");
  if (!ok)
  {
    std::printf("       error: %s\n", error.toUtf8().constData());
    return;
  }

  expect(result.image.width() == 3 && result.image.height() == 3, "图像 3x3");
  expect(result.image.format() == QImage::Format_Grayscale8, "8-bit 灰度");
  expect(result.summary.inputPoints == 7, "输入 7 点");
  expect(result.summary.groundPoints == 5, "地面 5 点");
  expect(result.summary.projectedPoints == 2, "非地面 2 点");
  expect(result.summary.occupiedPixels == 1, "障碍像素 1 个");
  expect(qGray(result.image.pixel(1, 1)) == 0, "障碍像素为黑");
  expect(qGray(result.image.pixel(0, 0)) == 255, "地面区域为白");

  QTemporaryDir directory;
  expect(directory.isValid(), "临时目录可用");
  const QString pngPath = directory.filePath(QStringLiteral("cloud.png"));
  error.clear();
  expect(ant_ui::view::savePointCloudGrid(result, pngPath, &error), "PNG 保存成功");
  expect(QFileInfo::exists(pngPath), "PNG 文件存在");
  expect(QFileInfo::exists(directory.filePath(QStringLiteral("cloud.json"))),
         "JSON 文件存在");

  ant_ui::view::PointCloudGridResult groundOnly;
  ant_ui::view::PointCloud cloud;
  cloud.points.push_back(ant_ui::view::Point3f{0.0f, 0.0f, 0.0f, 0.0f});
  error.clear();
  expect(!ant_ui::view::buildPointCloudGrid(cloud, makeOptions(), QString(), &groundOnly,
                                           &error),
         "只有地面时失败");
  expect(!error.isEmpty(), "只有地面时有中文错误");
}

void testNoPixelCap()
{
  std::printf("== 1b. 解除像素数上限（超过旧上限 2000 万像素）\n");
  ant_ui::view::PointCloud cloud;
  // 225 m × 225 m、0.05 m/px → 4501 × 4501 = 2026 万像素，旧 maxCells=2000 万会直接拒绝。
  cloud.points.push_back(ant_ui::view::Point3f{0.0f, 0.0f, 0.0f, 0.0f});
  cloud.points.push_back(ant_ui::view::Point3f{225.0f, 0.0f, 0.0f, 0.0f});
  cloud.points.push_back(ant_ui::view::Point3f{0.0f, 225.0f, 0.0f, 0.0f});
  cloud.points.push_back(ant_ui::view::Point3f{225.0f, 225.0f, 0.0f, 0.0f});
  cloud.points.push_back(ant_ui::view::Point3f{112.5f, 112.5f, 1.0f, 0.0f});

  ant_ui::view::PointCloudGridOptions options;
  options.resolution = 0.05;
  options.padding = 0.0;
  options.fixedGround = true;
  options.groundZ = 0.0;
  options.groundThreshold = 0.1;
  options.hasMaxHeight = false;
  options.maxCells = 0;  // 导出图片：不限制像素数

  ant_ui::view::PointCloudGridResult result;
  QString error;
  const bool ok = ant_ui::view::buildPointCloudGrid(
      cloud, options, QStringLiteral("large.png"), &result, &error);
  expect(ok, "超过 2000 万像素仍能转换");
  if (!ok)
  {
    std::printf("       error: %s\n", error.toUtf8().constData());
    return;
  }
  const long long pixels = static_cast<long long>(result.image.width()) *
                           static_cast<long long>(result.image.height());
  expect(pixels > 20000000LL, "图像像素数超过旧上限 2000 万");
  expect(result.summary.occupiedPixels == 1, "中心障碍点保留 1 像素");

  QTemporaryDir directory;
  const QString pngPath = directory.filePath(QStringLiteral("large.png"));
  error.clear();
  expect(ant_ui::view::savePointCloudGrid(result, pngPath, &error), "大图 PNG 保存成功");
  expect(QFileInfo::exists(pngPath), "大图 PNG 文件存在");

  // 同一份点云用默认 maxCells=2000 万（导入后自动出图）仍应在转换前拦截：
  // 解除上限只针对「导出图片」，不能把自动出图的保护一起拆掉。
  ant_ui::view::PointCloudGridOptions capped = options;
  capped.maxCells = 20000000;
  ant_ui::view::PointCloudGridResult cappedResult;
  QString cappedError;
  expect(!ant_ui::view::buildPointCloudGrid(cloud, capped, QString(), &cappedResult,
                                            &cappedError),
         "默认 maxCells 仍拦截超大图（自动出图保护）");
  expect(cappedError.contains(QStringLiteral("上限")), "拦截提示包含像素上限");
}

void testDialogDefaults()
{
  std::printf("== 2. 导出对话框默认值/联动\n");
  ant_ui::ui::PointCloudExportDialog dialog;
  dialog.setPointCloudSummary(1, QStringLiteral("导入点云"), 1234);

  auto* resolution =
      dialog.findChild<QDoubleSpinBox*>(QStringLiteral("pointCloudExportResolution"));
  auto* method =
      dialog.findChild<QComboBox*>(QStringLiteral("pointCloudExportGroundMethod"));
  auto* groundZ =
      dialog.findChild<QDoubleSpinBox*>(QStringLiteral("pointCloudExportGroundZ"));
  auto* maxHeightCheck = dialog.findChild<QCheckBox*>(
      QStringLiteral("pointCloudExportMaxHeightEnabled"));
  auto* maxHeight =
      dialog.findChild<QDoubleSpinBox*>(QStringLiteral("pointCloudExportMaxHeight"));
  auto* pathEdit =
      dialog.findChild<QLineEdit*>(QStringLiteral("pointCloudExportPath"));

  expect(resolution != nullptr, "分辨率控件存在");
  expect(method != nullptr, "地面方式控件存在");
  expect(groundZ != nullptr, "固定地面 Z 控件存在");
  expect(maxHeightCheck != nullptr && maxHeight != nullptr, "高度上限控件存在");
  expect(pathEdit != nullptr, "输出路径控件存在");
  if (resolution == nullptr || method == nullptr || groundZ == nullptr ||
      maxHeightCheck == nullptr || maxHeight == nullptr || pathEdit == nullptr)
  {
    return;
  }

  expect(std::abs(resolution->value() - 0.05) < 1e-9, "默认分辨率 0.05 m/px");
  expect(method->currentData().toInt() == 0, "默认 PMF 地面方式");
  expect(!groundZ->isEnabled(), "PMF 模式下固定地面 Z 禁用");
  expect(maxHeightCheck->isChecked(), "默认启用高度上限");
  expect(std::abs(maxHeight->value() - 2.0) < 1e-9, "默认高度上限 2.0 m");

  method->setCurrentIndex(1);
  expect(groundZ->isEnabled(), "切到固定高度后地面 Z 可用");

  QTemporaryDir directory;
  const QString basePath = directory.filePath(QStringLiteral("no_suffix"));
  dialog.setDefaultOutputPath(basePath);
  expect(dialog.outputPath().endsWith(QStringLiteral(".png")), "缺扩展名时补 .png");
  expect(dialog.options().fixedGround, "options() 读到固定高度模式");
  expect(dialog.options().hasMaxHeight, "options() 读到高度上限启用");
  expect(dialog.options().maxCells == 0, "导出不限制像素数（maxCells=0）");

  // 可选人工核对：POINT_CLOUD_EXPORT_SMOKE_SHOT=<目录> 时把对话框抓成 PNG。
  const QString shotDir = qEnvironmentVariable("POINT_CLOUD_EXPORT_SMOKE_SHOT");
  if (!shotDir.isEmpty())
  {
    QDir().mkpath(shotDir);
    dialog.setAnimationEnabled(false);
    dialog.show();
    QApplication::processEvents();
    const bool saved = dialog.grab().save(
        QDir(shotDir).filePath(QStringLiteral("point_cloud_export_dialog.png")));
    expect(saved, "对话框截图保存");
    dialog.hide();
  }
}

void testImageLayerGeometry()
{
  std::printf("== 3. 栅格图层/世界矩形/自适应分辨率\n");
  ant_ui::view::PointCloudGridSummary summary;
  summary.widthPx = 4;
  summary.heightPx = 2;
  summary.resolution = 0.5;
  summary.originX = -1.0;
  summary.originY = 2.0;
  const QRectF rect = ant_ui::view::pointCloudGridWorldRect(summary);
  expect(rect.isValid(), "世界矩形有效");
  expect(std::abs(rect.left() - (-1.0)) < 1e-9, "左边界=originX");
  expect(std::abs(rect.y() - 2.0) < 1e-9, "下边界=originY");
  expect(std::abs(rect.width() - 2.0) < 1e-9, "宽=widthPx*resolution");
  expect(std::abs(rect.height() - 1.0) < 1e-9, "高=heightPx*resolution");

  ant_ui::view::PointCloud large;
  large.points.push_back(ant_ui::view::Point3f{-1000.0f, -500.0f, 0.0f, 0.0f});
  large.points.push_back(ant_ui::view::Point3f{1000.0f, 500.0f, 0.0f, 0.0f});
  ant_ui::view::PointCloudGridOptions options;
  options.padding = 0.0;
  const ant_ui::view::PointCloudGridOptions fitted =
      ant_ui::view::fitPointCloudGridOptionsToExtent(large, options, 512);
  expect(fitted.resolution > options.resolution, "超大范围自动调大分辨率");
  const long double cells =
      (std::ceil(2000.0L / fitted.resolution) + 2.0L) *
      (std::ceil(1000.0L / fitted.resolution) + 2.0L);
  expect(cells <= static_cast<long double>(fitted.maxCells), "估算像素数不超 maxCells");
  expect(std::ceil(2000.0L / fitted.resolution) <= 512.0L, "单边不超过 maxDimension");

  // maxCells=0（导出图片）且不设 maxDimension 时，不按像素数抬分辨率。
  ant_ui::view::PointCloudGridOptions unlimited;
  unlimited.padding = 0.0;
  unlimited.maxCells = 0;
  const ant_ui::view::PointCloudGridOptions fittedUnlimited =
      ant_ui::view::fitPointCloudGridOptionsToExtent(large, unlimited, 0);
  expect(std::abs(fittedUnlimited.resolution - unlimited.resolution) < 1e-12,
         "maxCells=0 时保留原分辨率");

  QImage image(8, 8, QImage::Format_Grayscale8);
  image.fill(255);
  image.scanLine(0)[0] = 0;
  ant_ui::view::MapImageLayer source;
  source.id = ant_ui::view::nextMapImageLayerId();
  source.image = image;
  source.worldRect = QRectF(-1.0, -2.0, 4.0, 3.0);
  ant_ui::view::MapImageLayer copy =
      ant_ui::view::duplicateMapImageLayer(source, QPointF(5.0, -2.0));
  expect(copy.id != source.id, "复制使用新 id");
  expect(copy.userModified, "复制标记 userModified");
  expect(copy.worldRect == source.worldRect.translated(QPointF(5.0, -2.0)),
         "复制按 offset 平移");
  copy.image.scanLine(0)[0] = 255;
  expect(qGray(source.image.pixel(0, 0)) == 0, "复制后修改像素不影响原图");
  expect(qGray(copy.image.pixel(0, 0)) == 255, "副本像素已修改");

  // 透明背景点图：背景 alpha=0，保留点为白色不透明。
  ant_ui::view::PointCloudGridOptions pointOptions = makeOptions();
  pointOptions.transparentPoints = true;
  ant_ui::view::PointCloudGridResult pointResult;
  QString pointError;
  expect(ant_ui::view::buildPointCloudGrid(
             makeCloud(), pointOptions, QStringLiteral("points.png"), &pointResult, &pointError),
         "透明点图转换成功");
  expect(pointResult.image.format() == QImage::Format_RGBA8888, "点图为 RGBA8888");
  expect(qAlpha(pointResult.image.pixel(0, 0)) == 0, "点图背景 alpha=0");
  expect(qAlpha(pointResult.image.pixel(1, 1)) == 255, "保留点 alpha=255");
  expect(pointResult.summary.occupiedPixels == 1, "点图占用像素 1 个");
}

void testWorldRectPng()
{
  std::printf("== 3b. 自包含 PNG 世界坐标\n");
  QImage image(4, 3, QImage::Format_RGBA8888);
  image.fill(Qt::transparent);
  image.setPixel(1, 1, qRgba(255, 255, 255, 255));
  const QRectF worldRect(-2.0, 3.0, 1.5, 1.2);
  const QColor background(20, 30, 40);
  const QColor pointColor(240, 200, 60);
  const QImage styled =
      ant_ui::view::stylePointCloudPointImage(image, background, pointColor);
  expect(!styled.isNull() && styled.format() == QImage::Format_RGB32 &&
             styled.pixel(0, 0) == background.rgb() &&
             styled.pixel(1, 1) == pointColor.rgb(),
         "透明点掩码绘成画布底色与点云颜色");
  const ant_ui::view::PointCloudGridOptions conversionOptions =
      ant_ui::view::pointCloudPngConversionGridOptions();
  expect(conversionOptions.maxCells == 0 &&
             conversionOptions.fixedGround &&
             std::abs(conversionOptions.groundThreshold - 0.10) < 1e-9 &&
             std::abs(conversionOptions.maxHeight - 0.40) < 1e-9,
         "pcd转png 参数保留 10–40 cm 过滤且不限制像素数");
  QTemporaryDir directory;
  const QString pngPath = directory.filePath(QStringLiteral("points.png"));
  QString error;
  expect(ant_ui::view::savePointCloudPngWithWorldRect(
             styled, worldRect, background, pointColor, pngPath, &error),
         "PNG 带世界坐标保存成功");
  if (!error.isEmpty())
  {
    std::printf("       error: %s\n", error.toUtf8().constData());
  }
  expect(!QFileInfo::exists(directory.filePath(QStringLiteral("points.json"))),
         "不自作主张写同名 JSON");

  QImage decoded;
  QString embeddedText;
  QString embeddedColors;
  {
    QImageReader reader(pngPath);
    reader.setDecideFormatFromContent(true);
    embeddedText = reader.text(QStringLiteral("ant_ui.world_rect_m"));
    embeddedColors = reader.text(QStringLiteral("ant_ui.point_cloud_colors"));
    decoded = reader.read();
  }
  expect(!decoded.isNull() && decoded.size() == image.size(), "带元数据 PNG 仍可解码");
  QRectF parsedRect;
  double resolution = 0.0;
  expect(ant_ui::view::parsePointCloudPngWorldRect(
             embeddedText, decoded.size(), &parsedRect, &resolution, &error),
         "PNG 内嵌世界坐标可读回");
  if (!error.isEmpty())
  {
    std::printf("       error: %s；text=%s\n", error.toUtf8().constData(),
                embeddedText.toUtf8().constData());
  }
  expect(std::abs(parsedRect.x() - worldRect.x()) < 1e-9 &&
             std::abs(parsedRect.y() - worldRect.y()) < 1e-9 &&
             std::abs(parsedRect.width() - worldRect.width()) < 1e-9 &&
             std::abs(parsedRect.height() - worldRect.height()) < 1e-9,
         "世界矩形往返后不变");
  expect(std::abs(resolution - 0.375) < 1e-9, "分辨率由世界宽和像素宽得出");
  QColor parsedBackground;
  QColor parsedPoint;
  error.clear();
  expect(ant_ui::view::parsePointCloudPngColors(embeddedColors, &parsedBackground,
                                                &parsedPoint, &error) &&
             parsedBackground == background && parsedPoint == pointColor,
         "最终配色可从 PNG 元数据精确读回");

  // 点云图导入格式=1 的识别依据：同时带 world_rect_m 与 point_cloud_colors 的 PNG。
  error.clear();
  expect(ant_ui::view::isPointCloudPngConversionImage(pngPath, &error),
         "带两个内嵌文本块的 PNG 被识别为 pcd转png 输出");
  const QString plainPngPath = directory.filePath(QStringLiteral("plain.png"));
  expect(styled.save(plainPngPath, "PNG"), "无元数据的普通 PNG 保存成功");
  error.clear();
  expect(!ant_ui::view::isPointCloudPngConversionImage(plainPngPath, &error) &&
             !error.isEmpty(),
         "无内嵌元数据的普通 PNG 不被识别为 pcd转png 输出");

  QFile oldFile(pngPath);
  expect(oldFile.open(QIODevice::ReadOnly), "旧 PNG 可读");
  const QByteArray oldBytes = oldFile.readAll();
  oldFile.close();
  error.clear();
  expect(!ant_ui::view::savePointCloudPngWithWorldRect(
             styled, QRectF(0.0, 0.0, 0.0, 1.0), background, pointColor, pngPath, &error),
         "无效世界矩形拒绝保存");
  expect(!error.isEmpty(), "无效世界矩形有错误说明");
  oldFile.open(QIODevice::ReadOnly);
  expect(oldFile.readAll() == oldBytes, "失败时已有 PNG 不被替换");
}

int convertFile(const QString& inputPath, const QString& outputPath, double maxHeight,
                double resolution)
{
  std::printf("== 4. 真实 PCD 转换\n");
  const ant_ui::view::PointCloudLoadResult loaded =
      ant_ui::view::loadPointCloudFile(inputPath);
  if (!loaded.ok)
  {
    std::printf("  FAIL  读取点云：%s\n", loaded.error.toUtf8().constData());
    return 1;
  }
  std::printf("  输入：%s  format=%s  points=%zu  skipped=%zu\n",
              inputPath.toUtf8().constData(), loaded.format.toUtf8().constData(),
              loaded.cloud.size(), loaded.skippedPoints);

  ant_ui::view::PointCloudGridOptions options;
  options.maxHeight = maxHeight;
  options.resolution = resolution;
  ant_ui::view::PointCloudGridResult result;
  QString error;
  const QFileInfo outputInfo(outputPath);
  if (!QDir().mkpath(outputInfo.absolutePath()))
  {
    std::printf("  FAIL  无法创建输出目录：%s\n",
                outputInfo.absolutePath().toUtf8().constData());
    return 1;
  }
  if (!ant_ui::view::buildPointCloudGrid(loaded.cloud, options,
                                         outputInfo.fileName(), &result, &error))
  {
    std::printf("  FAIL  转换：%s\n", error.toUtf8().constData());
    return 1;
  }
  if (!ant_ui::view::savePointCloudGrid(result, outputPath, &error))
  {
    std::printf("  FAIL  保存：%s\n", error.toUtf8().constData());
    return 1;
  }

  std::printf("  PASS  PNG：%s\n", outputPath.toUtf8().constData());
  std::printf("        %d x %d px, %.3f m/px, 障碍像素 %llu, 地面 %llu/%llu\n",
              result.summary.widthPx, result.summary.heightPx,
              result.summary.resolution,
              static_cast<unsigned long long>(result.summary.occupiedPixels),
              static_cast<unsigned long long>(result.summary.groundPoints),
              static_cast<unsigned long long>(result.summary.inputPoints));
  return 0;
}

}  // namespace

int main(int argc, char** argv)
{
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
  {
    qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  }
  QApplication app(argc, argv);

  testSyntheticConversion();
  testNoPixelCap();
  testDialogDefaults();
  testImageLayerGeometry();
  testWorldRectPng();

  if (argc >= 3)
  {
    double maxHeight = 2.0;
    double resolution = 0.05;
    if (argc >= 4)
    {
      bool ok = false;
      maxHeight = QString::fromLocal8Bit(argv[3]).toDouble(&ok);
      if (!ok)
      {
        std::printf("  FAIL  第 3 个参数 maxHeight 不是数字：%s\n", argv[3]);
        return 1;
      }
    }
    if (argc >= 5)
    {
      bool ok = false;
      resolution = QString::fromLocal8Bit(argv[4]).toDouble(&ok);
      if (!ok || !(resolution > 0.0))
      {
        std::printf("  FAIL  第 4 个参数 resolution 无效：%s\n", argv[4]);
        return 1;
      }
    }
    g_failures += convertFile(QString::fromLocal8Bit(argv[1]),
                              QString::fromLocal8Bit(argv[2]), maxHeight, resolution);
  }

  std::printf("%s（失败 %d 项）\n", g_failures == 0 ? "SMOKE PASS" : "SMOKE FAIL",
              g_failures);
  return g_failures == 0 ? 0 : 1;
}
