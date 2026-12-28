#include "ant_ui/view/point_cloud_grid_export.h"

#include <QDir>
#include <QFileInfo>
#include <QBuffer>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <new>
#include <utility>

#include <pcd2grid/qt/QtAdapter.h>

namespace ant_ui
{
namespace view
{
namespace
{

void setError(QString* error, const QString& message)
{
  if (error != nullptr)
  {
    *error = message;
  }
}

/** @brief pcd2grid 异常统一转成中文 + 可操作提示。 */
QString describeConversionError(const std::exception& exception)
{
  return QStringLiteral("点云转换失败：%1")
      .arg(QString::fromUtf8(exception.what()));
}

/**
 * @brief 扫描点云的有限 XYZ 范围（与 buildPointCloudGrid 的取值口径一致）。
 *
 * 只用于尺寸预估：非有限点不参与，全部无效时返回 false。
 */
bool cloudXyExtent(const PointCloud& cloud, double* minX, double* maxX, double* minY,
                   double* maxY)
{
  if (cloud.points.empty())
  {
    return false;
  }
  bool hasFinite = false;
  for (const Point3f& point : cloud.points)
  {
    const double x = static_cast<double>(point.x);
    const double y = static_cast<double>(point.y);
    const double z = static_cast<double>(point.z);
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
    {
      continue;
    }
    if (!hasFinite)
    {
      *minX = *maxX = x;
      *minY = *maxY = y;
      hasFinite = true;
    }
    else
    {
      *minX = std::min(*minX, x);
      *maxX = std::max(*maxX, x);
      *minY = std::min(*minY, y);
      *maxY = std::max(*maxY, y);
    }
  }
  return hasFinite;
}

}  // namespace

PointCloudGridOptions pointCloudDisplayGridOptions()
{
  PointCloudGridOptions options;
  options.fixedGround = true;
  options.groundZ = kPointCloudDisplayGroundZ;
  options.groundThreshold = kPointCloudDisplayMinHeightM;
  options.hasMaxHeight = true;
  options.maxHeight = kPointCloudDisplayMaxHeightM;
  options.transparentPoints = true;
  return options;
}

PointCloudGridOptions pointCloudPngConversionGridOptions()
{
  PointCloudGridOptions options = pointCloudDisplayGridOptions();
  // 与自动出图使用同一套 10–40 cm 过滤/透明掩码参数，但文件转换不设
  // 「画布纹理」的 2000 万像素上限；也不调用 fit... 改分辨率。
  options.maxCells = 0;
  return options;
}

QStringList pointCloudRasterImageSuffixes()
{
  return {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
          QStringLiteral("bmp"), QStringLiteral("gif"), QStringLiteral("webp"),
          QStringLiteral("tif"), QStringLiteral("tiff")};
}

bool isPointCloudRasterImageSuffix(const QString& suffix)
{
  return pointCloudRasterImageSuffixes().contains(suffix.toLower());
}

QStringList pointCloudRasterImagePatterns()
{
  QStringList patterns;
  for (const QString& suffix : pointCloudRasterImageSuffixes())
  {
    patterns.append(QStringLiteral("*.") + suffix);
  }
  return patterns;
}

QRectF pointCloudGridWorldRect(const PointCloudGridSummary& summary)
{
  if (summary.widthPx <= 0 || summary.heightPx <= 0 || !(summary.resolution > 0.0) ||
      !std::isfinite(summary.originX) || !std::isfinite(summary.originY) ||
      !std::isfinite(summary.resolution))
  {
    return QRectF();
  }
  return QRectF(summary.originX, summary.originY,
                static_cast<double>(summary.widthPx) * summary.resolution,
                static_cast<double>(summary.heightPx) * summary.resolution);
}

PointCloudGridOptions fitPointCloudGridOptionsToExtent(const PointCloud& cloud,
                                                       PointCloudGridOptions options,
                                                       int maxDimension)
{
  if (!(options.resolution > 0.0) || options.padding < 0.0)
  {
    return options;
  }

  double minX = 0.0;
  double maxX = 0.0;
  double minY = 0.0;
  double maxY = 0.0;
  if (!cloudXyExtent(cloud, &minX, &maxX, &minY, &maxY))
  {
    return options;
  }

  // 与 raster.cpp 的尺寸口径对齐：范围两侧各留 padding，再按分辨率向上取整。
  const double width = (maxX - minX) + 2.0 * options.padding;
  const double height = (maxY - minY) + 2.0 * options.padding;
  if (!(width > 0.0) || !(height > 0.0) || !std::isfinite(width) ||
      !std::isfinite(height))
  {
    return options;
  }

  const auto estimatedCells = [width, height](double resolution) -> long double {
    const long double pixelsX = std::ceil(width / resolution) + 2.0L;
    const long double pixelsY = std::ceil(height / resolution) + 2.0L;
    return pixelsX * pixelsY;
  };

  double resolution = options.resolution;
  if (options.maxCells > 0)
  {
    const long double maxCells = static_cast<long double>(options.maxCells);
    if (estimatedCells(resolution) > maxCells)
    {
      const double areaResolution =
          std::sqrt(width * height / static_cast<double>(options.maxCells));
      if (areaResolution > resolution)
      {
        resolution = areaResolution;
      }
      // 估算包含 +2 的边界像素，面积公式可能仍差一点：小幅抬升直到满足。
      for (int i = 0; i < 64 && estimatedCells(resolution) > maxCells; ++i)
      {
        resolution *= 1.05;
      }
    }
  }

  if (maxDimension > 0)
  {
    const double dimension = static_cast<double>(maxDimension);
    resolution = std::max(resolution, width / dimension);
    resolution = std::max(resolution, height / dimension);
    // ceil 后仍可能比上限多 1 px：继续小幅抬升。
    for (int i = 0; i < 64 &&
                    (std::ceil(width / resolution) > dimension ||
                     std::ceil(height / resolution) > dimension);
         ++i)
    {
      resolution *= 1.01;
    }
  }

  if (resolution > options.resolution && std::isfinite(resolution))
  {
    // 0.001 m 粒度：避免日志/配置里出现 0.052000000000000005 这类数字。
    options.resolution = std::ceil(resolution * 1000.0) / 1000.0;
  }
  return options;
}

bool buildPointCloudGrid(const PointCloud& cloud,
                         const PointCloudGridOptions& options,
                         const QString& outputFileName,
                         PointCloudGridResult* result,
                         QString* error)
{
  if (result == nullptr)
  {
    setError(error, QStringLiteral("内部错误：转换结果指针为空"));
    return false;
  }
  *result = PointCloudGridResult();
  if (cloud.points.empty())
  {
    setError(error, QStringLiteral("点云为空，无法导出"));
    return false;
  }
  if (!(options.resolution > 0.0) || options.padding < 0.0 ||
      options.minPoints < 1 || !(options.groundGrid > 0.0) ||
      options.groundWindow < 3 || (options.groundWindow % 2) == 0)
  {
    setError(error, QStringLiteral("导出参数无效：分辨率/地面网格必须大于 0，"
                                  "窗口必须为不小于 3 的奇数，每像素点数至少为 1"));
    return false;
  }

  pcd2grid::ConversionConfig config;
  config.ground.method = options.fixedGround ? pcd2grid::GroundMethod::Height
                                             : pcd2grid::GroundMethod::Pmf;
  config.ground.hasGroundZ = options.fixedGround;
  config.ground.groundZ = options.groundZ;
  config.ground.threshold = options.groundThreshold;
  config.ground.gridSize = options.groundGrid;
  config.ground.maxWindow = options.groundWindow;
  config.ground.slope = options.groundSlope;
  config.ground.hasMaxHeight = options.hasMaxHeight;
  config.ground.maxHeight = options.maxHeight;
  config.ground.hasMaxZ = options.hasMaxZ;
  config.ground.maxZ = options.maxZ;
  config.raster.resolution = options.resolution;
  config.raster.padding = options.padding;
  // 点图模式必须“每个保留点都画出来”，不受每像素最少点数阈值影响。
  config.raster.minPoints = options.transparentPoints ? 1 : options.minPoints;
  // 0 = 不限制像素数：pcd2grid 的 maxCells 必须是正数，这里用 uint64 上限表示“不设上限”。
  // 真正的失败点仍是内存分配（bad_alloc / QImage 分配失败），下面统一转成可操作提示。
  config.raster.maxCells = options.maxCells > 0
                               ? options.maxCells
                               : std::numeric_limits<std::uint64_t>::max();

  pcd2grid::PointCloud points;
  points.reserve(cloud.points.size());
  double minX = 0.0;
  double maxX = 0.0;
  double minY = 0.0;
  double maxY = 0.0;
  bool hasFinite = false;
  for (const Point3f& source : cloud.points)
  {
    pcd2grid::Point3 point;
    point.x = static_cast<double>(source.x);
    point.y = static_cast<double>(source.y);
    point.z = static_cast<double>(source.z);
    points.push_back(point);

    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
    {
      continue;
    }
    if (!hasFinite)
    {
      minX = maxX = point.x;
      minY = maxY = point.y;
      hasFinite = true;
    }
    else
    {
      minX = std::min(minX, point.x);
      maxX = std::max(maxX, point.x);
      minY = std::min(minY, point.y);
      maxY = std::max(maxY, point.y);
    }
  }
  if (!hasFinite)
  {
    setError(error, QStringLiteral("点云为空或不含有效 XYZ 点"));
    return false;
  }

  // 先按 XY 范围和分辨率估算图像尺寸：离群点常把 0.05 m/px 撑到几千万像素，
  // 提前给出“至少用多大分辨率”，比让 pcd2grid 抛一句英文尺寸错误更可操作。
  // maxCells=0 表示用户明确要求不限制像素数（导出图片），此时不做这层拦截。
  const double paddedWidth = (maxX - minX) + 2.0 * options.padding;
  const double paddedHeight = (maxY - minY) + 2.0 * options.padding;
  const double approxWidth = std::ceil(paddedWidth / options.resolution) + 2.0;
  const double approxHeight = std::ceil(paddedHeight / options.resolution) + 2.0;
  const long double approxCells =
      static_cast<long double>(approxWidth) * static_cast<long double>(approxHeight);
  if (options.maxCells > 0 &&
      approxCells > static_cast<long double>(options.maxCells))
  {
    double suggested = 0.0;
    if (paddedWidth > 0.0 && paddedHeight > 0.0)
    {
      suggested = std::sqrt(paddedWidth * paddedHeight /
                            static_cast<double>(options.maxCells));
      suggested = std::ceil(suggested * 1000.0) / 1000.0;
    }
    setError(
        error,
        QStringLiteral("点云 XY 范围约 %1 × %2 m，%3 m/px 约需 %4 万像素，"
                       "超过上限 %5 万像素。\n建议分辨率不小于 %6 m/px，"
                       "或先清理离群点/改用固定地面高度。")
            .arg(QString::number(paddedWidth, 'f', 1),
                 QString::number(paddedHeight, 'f', 1),
                 QString::number(options.resolution, 'f', 3),
                 QString::number(static_cast<double>(approxCells) / 10000.0, 'f', 1),
                 QString::number(static_cast<double>(options.maxCells) / 10000.0, 'f', 1),
                 QString::number(suggested, 'f', 3)));
    return false;
  }

  try
  {
    pcd2grid::ConversionResult converted =
        pcd2grid::convertPoints(points, config);
    if (!outputFileName.isEmpty())
    {
      converted.grid.metadata.image = pcd2grid::qt::toUtf8(outputFileName);
    }

    PointCloudGridResult convertedResult;
    if (options.transparentPoints)
    {
      // 透明背景 + 只画点：pcd2grid 已经用同一套 PMF/固定地面、maxHeight/maxZ
      // 去掉了地面与多余点；这里把最终保留的点各画 1 px（同像素多点合并），
      // 背景 alpha=0。白色点由画布按主题着色；另存 PNG 时保持透明背景。
      // 直接用 RGBA8888，避免画布上传纹理时再做一次整图格式转换。
      QImage pointImage(converted.grid.width, converted.grid.height, QImage::Format_RGBA8888);
      if (pointImage.isNull())
      {
        // 已解除像素数上限：超大图只会在内存/单张图片尺寸上失败，这里要给可操作提示，
        // 不能继续 scanLine（空 QImage 的 scanLine 会解引用空指针）。
        setError(error, QStringLiteral("点云图 %1 × %2 像素过大，内存不足，无法生成。\n"
                                       "可调大分辨率（m/px）、减小留白或清理离群点后重试。")
                            .arg(converted.grid.width)
                            .arg(converted.grid.height));
        result->image = QImage();
        result->metadataJson.clear();
        result->summary = PointCloudGridSummary();
        return false;
      }
      pointImage.fill(0);
      std::uint64_t occupiedPixels = 0;
      for (const pcd2grid::Point3& point : converted.retainedPoints)
      {
        int u = 0;
        int v = 0;
        converted.grid.worldToPixel(point.x, point.y, u, v);
        if (!converted.grid.contains(u, v))
        {
          continue;
        }
        unsigned char* pixel = pointImage.scanLine(v) + static_cast<int>(u) * 4;
        if (pixel[3] == 0)
        {
          pixel[0] = 255;
          pixel[1] = 255;
          pixel[2] = 255;
          pixel[3] = 255;
          ++occupiedPixels;
        }
      }
      if (occupiedPixels == 0)
      {
        setError(error, QStringLiteral("过滤后没有可画的点（点都落在图像范围外或为空）"));
        result->image = QImage();
        result->metadataJson.clear();
        result->summary = PointCloudGridSummary();
        return false;
      }

      converted.grid.metadata.occupiedPixels = occupiedPixels;
      converted.grid.metadata.obstacleColor = 0xFFFFFF;
      converted.grid.metadata.backgroundColor = 0;
      converted.grid.metadata.backgroundNote =
          "Transparent background; white pixels are retained points "
          "(after ground/height filtering).";
      convertedResult.image = std::move(pointImage);
    }
    else
    {
      convertedResult.image = pcd2grid::qt::toQImage(converted.grid);
    }
    convertedResult.metadataJson =
        pcd2grid::qt::fromUtf8(pcd2grid::metadataToJson(converted.grid.metadata));

    PointCloudGridSummary& summary = convertedResult.summary;
    summary.widthPx = converted.grid.width;
    summary.heightPx = converted.grid.height;
    summary.resolution = converted.grid.resolution;
    summary.originX = converted.grid.originX;
    summary.originY = converted.grid.originY;
    summary.inputPoints = converted.counts.input;
    summary.validPoints = converted.counts.valid;
    summary.groundPoints = converted.counts.ground;
    summary.projectedPoints = converted.counts.projected;
    summary.occupiedPixels = converted.grid.metadata.occupiedPixels;

    *result = std::move(convertedResult);
    return true;
  }
  catch (const pcd2grid::EmptyPointCloudError& exception)
  {
    setError(error, QStringLiteral("点云为空或不含有效 XYZ 点：%1")
                        .arg(QString::fromUtf8(exception.what())));
  }
  catch (const pcd2grid::NoObstacleError& exception)
  {
    setError(error, QStringLiteral("没有可导出的障碍点：可尝试调低地面阈值、"
                                   "提高高度上限、增大分辨率，或确认该点云不是只有地面。\n%1")
                        .arg(QString::fromUtf8(exception.what())));
  }
  catch (const pcd2grid::ParameterError& exception)
  {
    setError(error, QStringLiteral("参数或图像尺寸无效（常见原因：地图范围过大、"
                                   "分辨率过小、PMF 网格被离群点撑大）。"
                                   "可增大分辨率/地面网格，或改用固定地面高度。\n%1")
                        .arg(QString::fromUtf8(exception.what())));
  }
  catch (const pcd2grid::IoError& exception)
  {
    setError(error, QStringLiteral("点云读写失败：%1")
                        .arg(QString::fromUtf8(exception.what())));
  }
  catch (const pcd2grid::Error& exception)
  {
    // pcd2grid 的 QtAdapter 在 QImage 分配失败时抛 Error("failed to allocate QImage")。
    // 解除像素数上限后，超大图最可能卡在这里，翻译成可操作的中文而不是英文原文。
    const QString message = QString::fromUtf8(exception.what());
    if (message.contains(QStringLiteral("QImage"), Qt::CaseInsensitive))
    {
      setError(error,
               QStringLiteral("图像约 %1 × %2 像素，内存不足，无法生成 PNG。\n"
                              "可调大分辨率（m/px）、减小留白或清理离群点后重试。")
                   .arg(QString::number(approxWidth, 'f', 0),
                        QString::number(approxHeight, 'f', 0)));
    }
    else
    {
      setError(error, describeConversionError(exception));
    }
  }
  catch (const std::bad_alloc&)
  {
    setError(error, QStringLiteral("内存不足：点云或图像过大，请增大分辨率/地面网格，"
                                   "或先过滤点云范围。"));
  }
  catch (const std::exception& exception)
  {
    setError(error, describeConversionError(exception));
  }

  result->image = QImage();
  result->metadataJson.clear();
  result->summary = PointCloudGridSummary();
  return false;
}

namespace
{

void appendBigEndian32(QByteArray* bytes, quint32 value)
{
  bytes->append(static_cast<char>((value >> 24) & 0xffu));
  bytes->append(static_cast<char>((value >> 16) & 0xffu));
  bytes->append(static_cast<char>((value >> 8) & 0xffu));
  bytes->append(static_cast<char>(value & 0xffu));
}

quint32 readBigEndian32(const QByteArray& bytes, int offset)
{
  return (static_cast<quint32>(static_cast<unsigned char>(bytes.at(offset))) << 24) |
         (static_cast<quint32>(static_cast<unsigned char>(bytes.at(offset + 1))) << 16) |
         (static_cast<quint32>(static_cast<unsigned char>(bytes.at(offset + 2))) << 8) |
         static_cast<quint32>(static_cast<unsigned char>(bytes.at(offset + 3)));
}

quint32 pngCrc32(const QByteArray& bytes)
{
  quint32 crc = 0xffffffffu;
  for (const char ch : bytes)
  {
    crc ^= static_cast<unsigned char>(ch);
    for (int bit = 0; bit < 8; ++bit)
    {
      crc = (crc >> 1) ^ ((crc & 1u) != 0u ? 0xedb88320u : 0u);
    }
  }
  return ~crc;
}

QByteArray worldRectText(const QRectF& worldRect)
{
  const QJsonArray array{worldRect.x(), worldRect.y(), worldRect.width(), worldRect.height()};
  return QJsonDocument(array).toJson(QJsonDocument::Compact).trimmed();
}

bool insertPngTextChunk(QByteArray* bytes, const QByteArray& key,
                        const QByteArray& text, QString* error)
{
  static const char kSignature[] = "\x89PNG\r\n\x1a\n";
  if (bytes == nullptr || bytes->size() < 8 ||
      bytes->left(8) != QByteArray(kSignature, 8))
  {
    setError(error, QStringLiteral("PNG 编码结果格式无效"));
    return false;
  }

  int offset = 8;
  while (offset + 12 <= bytes->size())
  {
    const quint32 length = readBigEndian32(*bytes, offset);
    const qint64 chunkEnd = static_cast<qint64>(offset) + 12 + length;
    if (chunkEnd > bytes->size())
    {
      break;
    }
    const QByteArray type = bytes->mid(offset + 4, 4);
    // Qt 5.12 的 PNG 读取器只在 IDAT 前读取文本块；放在 IEND 前虽然符合 PNG
    // 规范，却会让 Qt 读不到并在解码后报 libpng Read Error。统一放到首个
    // IDAT 前，Pillow 等其它解码器也按标准识别。
    if (type == QByteArrayLiteral("IDAT"))
    {
      QByteArray data = key;
      data.append('\0');
      data.append(text);
      QByteArray chunk;
      appendBigEndian32(&chunk, static_cast<quint32>(data.size()));
      const int typeStart = chunk.size();
      chunk.append(QByteArrayLiteral("tEXt"));
      chunk.append(data);
      appendBigEndian32(&chunk, pngCrc32(chunk.mid(typeStart)));
      bytes->insert(offset, chunk);
      return true;
    }
    offset = static_cast<int>(chunkEnd);
  }
  setError(error, QStringLiteral("PNG 编码结果缺少图像数据块，无法写入元数据"));
  return false;
}

bool readPngEmbeddedText(const QByteArray& pngBytes, const QString& key, QString* text)
{
  static const char kSignature[] = "\x89PNG\r\n\x1a\n";
  if (pngBytes.size() < 8 || pngBytes.left(8) != QByteArray(kSignature, 8))
  {
    return false;
  }
  int offset = 8;
  while (offset + 12 <= pngBytes.size())
  {
    const quint32 length = readBigEndian32(pngBytes, offset);
    const qint64 chunkEnd = static_cast<qint64>(offset) + 12 + length;
    if (chunkEnd > pngBytes.size())
    {
      return false;
    }
    const QByteArray type = pngBytes.mid(offset + 4, 4);
    if (type == QByteArrayLiteral("tEXt"))
    {
      const QByteArray data = pngBytes.mid(offset + 8, static_cast<int>(length));
      const int separator = data.indexOf('\0');
      if (separator > 0 &&
          QString::fromLatin1(data.left(separator)) == key)
      {
        if (text != nullptr)
        {
          *text = QString::fromLatin1(data.mid(separator + 1));
        }
        return true;
      }
    }
    if (type == QByteArrayLiteral("IEND"))
    {
      break;
    }
    offset = static_cast<int>(chunkEnd);
  }
  return false;
}

QJsonArray colorJson(const QColor& color)
{
  return QJsonArray{color.red(), color.green(), color.blue(), color.alpha()};
}

QByteArray pointCloudColorsText(const QColor& background, const QColor& pointColor)
{
  const QJsonObject object{
      {QStringLiteral("background"), colorJson(background)},
      {QStringLiteral("point"), colorJson(pointColor)},
  };
  return QJsonDocument(object).toJson(QJsonDocument::Compact).trimmed();
}

bool colorFromJsonArray(const QJsonValue& value, QColor* color)
{
  if (!value.isArray())
  {
    return false;
  }
  const QJsonArray array = value.toArray();
  if (array.size() != 4)
  {
    return false;
  }
  int channels[4] = {0, 0, 0, 255};
  for (int index = 0; index < 4; ++index)
  {
    const QJsonValue channel = array.at(index);
    if (!channel.isDouble())
    {
      return false;
    }
    const double number = channel.toDouble(-1.0);
    if (!std::isfinite(number) || number < 0.0 || number > 255.0 ||
        std::floor(number) != number)
    {
      return false;
    }
    channels[index] = static_cast<int>(number);
  }
  if (color != nullptr)
  {
    *color = QColor(channels[0], channels[1], channels[2], channels[3]);
  }
  return true;
}

QRgb blendPointColor(const QColor& background, const QColor& pointColor, int maskAlpha)
{
  const QColor base = background.isValid() ? background : QColor(Qt::white);
  const QColor point = pointColor.isValid() ? pointColor : defaultPointCloudColor();
  const int alpha = std::max(0, std::min(255, (point.alpha() * maskAlpha + 127) / 255));
  const auto channel = [&alpha](int foreground, int back) {
    return (foreground * alpha + back * (255 - alpha) + 127) / 255;
  };
  return qRgb(channel(point.red(), base.red()), channel(point.green(), base.green()),
              channel(point.blue(), base.blue()));
}

}  // namespace

bool parsePointCloudPngWorldRect(const QString& text, const QSize& imageSize,
                                 QRectF* worldRect, double* resolution, QString* error)
{
  if (imageSize.width() <= 0 || imageSize.height() <= 0)
  {
    setError(error, QStringLiteral("PNG 图片尺寸无效"));
    return false;
  }
  if (text.trimmed().isEmpty())
  {
    setError(error, QStringLiteral("未找到 PNG 内嵌坐标（ant_ui.world_rect_m）"));
    return false;
  }
  QJsonParseError parseError;
  const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8(), &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isArray())
  {
    setError(error, QStringLiteral("PNG 内嵌坐标格式无效：%1").arg(parseError.errorString()));
    return false;
  }
  const QJsonArray array = document.array();
  if (array.size() != 4)
  {
    setError(error, QStringLiteral("PNG 内嵌坐标应为 [x,y,w,h]"));
    return false;
  }
  const double x = array.at(0).toDouble(std::numeric_limits<double>::quiet_NaN());
  const double y = array.at(1).toDouble(std::numeric_limits<double>::quiet_NaN());
  const double width = array.at(2).toDouble(std::numeric_limits<double>::quiet_NaN());
  const double height = array.at(3).toDouble(std::numeric_limits<double>::quiet_NaN());
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width) ||
      !std::isfinite(height) || width <= 0.0 || height <= 0.0)
  {
    setError(error, QStringLiteral("PNG 内嵌世界矩形无效"));
    return false;
  }
  if (worldRect != nullptr)
  {
    *worldRect = QRectF(x, y, width, height);
  }
  if (resolution != nullptr)
  {
    *resolution = width / static_cast<double>(imageSize.width());
  }
  return true;
}

bool parsePointCloudPngColors(const QString& text, QColor* background,
                              QColor* pointColor, QString* error)
{
  if (text.trimmed().isEmpty())
  {
    setError(error, QStringLiteral("未找到 PNG 内嵌配色（ant_ui.point_cloud_colors）"));
    return false;
  }
  QJsonParseError parseError;
  const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8(), &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    setError(error, QStringLiteral("PNG 内嵌配色格式无效：%1").arg(parseError.errorString()));
    return false;
  }
  const QJsonObject object = document.object();
  QColor parsedBackground;
  QColor parsedPoint;
  if (!colorFromJsonArray(object.value(QStringLiteral("background")), &parsedBackground) ||
      !colorFromJsonArray(object.value(QStringLiteral("point")), &parsedPoint))
  {
    setError(error, QStringLiteral("PNG 内嵌配色应为 background/point 两个 [r,g,b,a] 数组"));
    return false;
  }
  if (background != nullptr)
  {
    *background = parsedBackground;
  }
  if (pointColor != nullptr)
  {
    *pointColor = parsedPoint;
  }
  return true;
}

bool isPointCloudPngConversionImage(const QString& path, QString* error)
{
  const QFileInfo info(path);
  if (!info.isFile())
  {
    setError(error, QStringLiteral("点云图 PNG 文件不存在：%1").arg(path));
    return false;
  }
  if (info.suffix().compare(QStringLiteral("png"), Qt::CaseInsensitive) != 0)
  {
    setError(error, QStringLiteral("%1 不是 PNG 图片（pcd转png 只输出 .png）")
                        .arg(info.fileName()));
    return false;
  }
  QImageReader reader(path);
  reader.setDecideFormatFromContent(true);
  if (!reader.canRead() ||
      reader.format().compare(QByteArrayLiteral("png"), Qt::CaseInsensitive) != 0)
  {
    setError(error, QStringLiteral("%1 不是可读取的 PNG 图片（%2）")
                        .arg(info.fileName(), reader.errorString()));
    return false;
  }
  const QSize size = reader.size();
  if (size.width() <= 0 || size.height() <= 0)
  {
    setError(error, QStringLiteral("%1 的 PNG 尺寸无效").arg(info.fileName()));
    return false;
  }
  // 与导入端一致：QImageReader 只在 read() 前提供 PNG 文本块。
  const QString worldText = reader.text(QStringLiteral("ant_ui.world_rect_m"));
  const QString colorsText = reader.text(QStringLiteral("ant_ui.point_cloud_colors"));
  if (worldText.trimmed().isEmpty() || colorsText.trimmed().isEmpty())
  {
    setError(error,
             QStringLiteral("%1 缺少 pcd转png 写入的内嵌元数据"
                            "（ant_ui.world_rect_m / ant_ui.point_cloud_colors）")
                 .arg(info.fileName()));
    return false;
  }
  QRectF worldRect;
  double resolution = 0.0;
  if (!parsePointCloudPngWorldRect(worldText, size, &worldRect, &resolution, error))
  {
    return false;
  }
  QColor background;
  QColor pointColor;
  if (!parsePointCloudPngColors(colorsText, &background, &pointColor, error))
  {
    return false;
  }
  return true;
}

QImage stylePointCloudPointImage(const QImage& alphaMask, const QColor& background,
                                 const QColor& pointColor)
{
  if (alphaMask.isNull() || alphaMask.width() <= 0 || alphaMask.height() <= 0)
  {
    return QImage();
  }
  const QImage mask = alphaMask.format() == QImage::Format_RGBA8888
                          ? alphaMask
                          : alphaMask.convertToFormat(QImage::Format_RGBA8888);
  if (mask.isNull())
  {
    return QImage();
  }
  QImage styled(mask.size(), QImage::Format_RGB32);
  if (styled.isNull())
  {
    return QImage();
  }
  const QColor base = background.isValid() ? background : QColor(Qt::white);
  styled.fill(qRgb(base.red(), base.green(), base.blue()));
  for (int y = 0; y < mask.height(); ++y)
  {
    const unsigned char* source = mask.constScanLine(y);
    QRgb* destination = reinterpret_cast<QRgb*>(styled.scanLine(y));
    for (int x = 0; x < mask.width(); ++x)
    {
      const int alpha = source[static_cast<int>(x) * 4 + 3];
      if (alpha > 0)
      {
        destination[x] = blendPointColor(background, pointColor, alpha);
      }
    }
  }
  return styled;
}

bool savePointCloudPngWithWorldRect(const QImage& image, const QRectF& worldRect,
                                    const QColor& background, const QColor& pointColor,
                                    const QString& pngPath, QString* error)
{
  if (image.isNull() || image.width() <= 0 || image.height() <= 0)
  {
    setError(error, QStringLiteral("没有可保存的图片"));
    return false;
  }
  if (pngPath.isEmpty())
  {
    setError(error, QStringLiteral("输出 PNG 路径不能为空"));
    return false;
  }
  if (!worldRect.isValid() || !std::isfinite(worldRect.x()) ||
      !std::isfinite(worldRect.y()) || !std::isfinite(worldRect.width()) ||
      !std::isfinite(worldRect.height()) || worldRect.width() <= 0.0 ||
      worldRect.height() <= 0.0)
  {
    setError(error, QStringLiteral("转换结果没有有效世界坐标"));
    return false;
  }
  if (!background.isValid() || !pointColor.isValid())
  {
    setError(error, QStringLiteral("当前画布底色或点云颜色无效"));
    return false;
  }

  const QByteArray text = worldRectText(worldRect);
  const QByteArray colorText = pointCloudColorsText(background, pointColor);
  QByteArray encoded;
  QBuffer output(&encoded);
  if (!output.open(QIODevice::WriteOnly))
  {
    setError(error, QStringLiteral("无法创建 PNG 图像缓冲区"));
    return false;
  }
  if (!image.save(&output, "PNG"))
  {
    setError(error, QStringLiteral("PNG 编码失败"));
    return false;
  }
  output.close();
  if (!insertPngTextChunk(&encoded, QByteArrayLiteral("ant_ui.world_rect_m"), text, error))
  {
    return false;
  }
  if (!insertPngTextChunk(&encoded, QByteArrayLiteral("ant_ui.point_cloud_colors"),
                          colorText, error))
  {
    return false;
  }
  QString readText;
  if (!readPngEmbeddedText(encoded, QStringLiteral("ant_ui.world_rect_m"), &readText) ||
      readText != QString::fromLatin1(text))
  {
    setError(error, QStringLiteral("PNG 世界坐标写入后无法读回"));
    return false;
  }
  QString readColors;
  if (!readPngEmbeddedText(encoded, QStringLiteral("ant_ui.point_cloud_colors"), &readColors) ||
      readColors != QString::fromLatin1(colorText))
  {
    setError(error, QStringLiteral("PNG 配色元数据写入后无法读回"));
    return false;
  }

  QSaveFile file(pngPath);
  if (!file.open(QIODevice::WriteOnly))
  {
    setError(error, QStringLiteral("无法写入 PNG：%1（%2）")
                        .arg(pngPath, file.errorString()));
    return false;
  }
  if (file.write(encoded) != encoded.size())
  {
    file.cancelWriting();
    setError(error, QStringLiteral("PNG 写入不完整：%1（%2）")
                        .arg(pngPath, file.errorString()));
    return false;
  }
  if (!file.commit())
  {
    setError(error, QStringLiteral("PNG 提交失败：%1（%2）")
                        .arg(pngPath, file.errorString()));
    return false;
  }
  return true;
}

bool savePointCloudGrid(const PointCloudGridResult& result,
                        const QString& pngPath,
                        QString* error)
{
  if (result.image.isNull())
  {
    setError(error, QStringLiteral("没有可保存的图片"));
    return false;
  }
  if (pngPath.isEmpty())
  {
    setError(error, QStringLiteral("输出 PNG 路径不能为空"));
    return false;
  }

  const QFileInfo info(pngPath);
  if (info.suffix().compare(QStringLiteral("png"), Qt::CaseInsensitive) != 0)
  {
    setError(error, QStringLiteral("输出图片扩展名必须是 .png：%1").arg(pngPath));
    return false;
  }
  if (info.completeBaseName().isEmpty())
  {
    setError(error, QStringLiteral("输出 PNG 文件名不能为空"));
    return false;
  }

  const QString directory = info.absolutePath();
  if (!directory.isEmpty() && !QDir().exists(directory) && !QDir().mkpath(directory))
  {
    setError(error, QStringLiteral("无法创建输出目录：%1").arg(directory));
    return false;
  }

  // PNG 先写临时文件再提交，避免中途失败留下半张图。
  QSaveFile pngFile(pngPath);
  if (!pngFile.open(QIODevice::WriteOnly))
  {
    setError(error, QStringLiteral("无法写入 PNG：%1（%2）")
                        .arg(pngPath, pngFile.errorString()));
    return false;
  }
  if (!result.image.save(&pngFile, "PNG"))
  {
    pngFile.cancelWriting();
    setError(error, QStringLiteral("PNG 编码失败：%1").arg(pngPath));
    return false;
  }
  if (!pngFile.commit())
  {
    setError(error, QStringLiteral("PNG 写入失败：%1（%2）")
                        .arg(pngPath, pngFile.errorString()));
    return false;
  }

  const QString jsonPath =
      info.dir().filePath(info.completeBaseName() + QStringLiteral(".json"));
  QSaveFile jsonFile(jsonPath);
  if (!jsonFile.open(QIODevice::WriteOnly))
  {
    setError(error, QStringLiteral("PNG 已保存，但无法写入 JSON：%1（%2）")
                        .arg(jsonPath, jsonFile.errorString()));
    return false;
  }
  QByteArray json = result.metadataJson.toUtf8();
  json.append('\n');
  if (jsonFile.write(json) != json.size())
  {
    jsonFile.cancelWriting();
    setError(error, QStringLiteral("PNG 已保存，但 JSON 写入不完整：%1").arg(jsonPath));
    return false;
  }
  if (!jsonFile.commit())
  {
    setError(error, QStringLiteral("PNG 已保存，但 JSON 提交失败：%1（%2）")
                        .arg(jsonPath, jsonFile.errorString()));
    return false;
  }

  return true;
}

}  // namespace view
}  // namespace ant_ui
