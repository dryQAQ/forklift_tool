#include "ant_ui/view/point_cloud.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>
#include <unordered_map>

namespace ant_ui
{
namespace view
{
namespace
{

/** @brief PCD 中的一个字段（名称 + 大小 + 类型 + 数量）。 */
struct PcdField
{
  QString name;
  int size{4};
  char type{'F'};
  int count{1};
  int offset{0};
};

struct PcdHeader
{
  QString data;  // ascii / binary / binary_compressed
  int width{0};
  int height{1};
  int pointStep{0};
  std::vector<PcdField> fields;
  qint64 dataOffset{0};
};

QStringList splitTokens(const QByteArray& line)
{
  return QString::fromLatin1(line).simplified().split(QLatin1Char(' '), QString::SkipEmptyParts);
}

bool parsePcdHeader(QIODevice* file, PcdHeader* header, QString* error)
{
  if (!file->open(QIODevice::ReadOnly))
  {
    *error = QStringLiteral("无法打开文件：%1").arg(file->errorString());
    return false;
  }

  QStringList names;
  QStringList sizes;
  QStringList types;
  QStringList counts;

  qint64 offset = 0;
  while (!file->atEnd())
  {
    const QByteArray raw = file->readLine(4096);
    offset += raw.size();
    const QByteArray trimmed = raw.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith('#'))
    {
      continue;
    }

    const int space = trimmed.indexOf(' ');
    const QByteArray key = space < 0 ? trimmed : trimmed.left(space);
    const QByteArray rest = space < 0 ? QByteArray() : trimmed.mid(space + 1);

    if (key == "FIELDS" || key == "COLUMNS")
    {
      names = splitTokens(rest);
    }
    else if (key == "SIZE")
    {
      sizes = splitTokens(rest);
    }
    else if (key == "TYPE")
    {
      types = splitTokens(rest);
    }
    else if (key == "COUNT")
    {
      counts = splitTokens(rest);
    }
    else if (key == "WIDTH")
    {
      header->width = rest.trimmed().toInt();
    }
    else if (key == "HEIGHT")
    {
      header->height = std::max(1, rest.trimmed().toInt());
    }
    else if (key == "POINTS")
    {
      const int points = rest.trimmed().toInt();
      if (header->width == 0)
      {
        header->width = points;
      }
    }
    else if (key == "DATA")
    {
      header->data = QString::fromLatin1(rest.trimmed());
      header->dataOffset = offset;
      break;
    }
  }

  if (names.isEmpty())
  {
    *error = QStringLiteral("PCD 缺少 FIELDS 行");
    return false;
  }
  if (header->data.isEmpty())
  {
    *error = QStringLiteral("PCD 缺少 DATA 行");
    return false;
  }

  // COUNT 缺省时按 1 处理，与 PCD 规范一致。
  if (counts.size() < names.size())
  {
    counts.clear();
    for (int i = 0; i < names.size(); ++i)
    {
      counts.append(QStringLiteral("1"));
    }
  }

  int runningOffset = 0;
  for (int i = 0; i < names.size(); ++i)
  {
    PcdField field;
    field.name = names.at(i).toUpper();
    field.size = i < sizes.size() ? sizes.at(i).toInt() : 4;
    field.type = i < types.size() ? types.at(i).at(0).toLatin1() : 'F';
    field.count = i < counts.size() ? counts.at(i).toInt() : 1;
    field.offset = runningOffset;
    runningOffset += field.size * field.count;
    header->fields.push_back(field);
  }
  header->pointStep = runningOffset;
  return true;
}

float readNumeric(const char* source, int size, char type)
{
  if (type == 'F')
  {
    if (size == 4)
    {
      float value = 0.0f;
      std::memcpy(&value, source, 4);
      return value;
    }
    if (size == 8)
    {
      double value = 0.0;
      std::memcpy(&value, source, 8);
      return static_cast<float>(value);
    }
  }
  else if (type == 'I')
  {
    if (size == 1)
    {
      return static_cast<float>(*reinterpret_cast<const std::int8_t*>(source));
    }
    if (size == 2)
    {
      std::int16_t value = 0;
      std::memcpy(&value, source, 2);
      return static_cast<float>(value);
    }
    if (size == 4)
    {
      std::int32_t value = 0;
      std::memcpy(&value, source, 4);
      return static_cast<float>(value);
    }
  }
  else if (type == 'U')
  {
    if (size == 1)
    {
      return static_cast<float>(*reinterpret_cast<const std::uint8_t*>(source));
    }
    if (size == 2)
    {
      std::uint16_t value = 0;
      std::memcpy(&value, source, 2);
      return static_cast<float>(value);
    }
    if (size == 4)
    {
      std::uint32_t value = 0;
      std::memcpy(&value, source, 4);
      return static_cast<float>(value);
    }
  }
  return 0.0f;
}

/**
 * @brief LZF 解压（PCD 的 DATA binary_compressed 用它，不是 zlib/lz4）。
 *
 * 算法来自 liblzf：1 字节控制码 —— 小于 32 表示后跟 ctrl+1 个未压缩字节；
 * 否则高 3 位是长度（7 表示再读一字节扩展），低 5 位是偏移高位，
 * 接一字节偏移低位，回溯距离 = 偏移 + 1，复制 2 + 长度 个字节。
 * 所有读写都做越界检查，坏数据返回 false 而不是崩。
 */
bool lzfDecompress(const char* input, std::size_t inputSize, unsigned char* output,
                   std::size_t outputSize)
{
  const unsigned char* ip = reinterpret_cast<const unsigned char*>(input);
  const unsigned char* const inEnd = ip + inputSize;
  unsigned char* op = output;
  unsigned char* const outEnd = output + outputSize;

  while (ip < inEnd)
  {
    const unsigned int ctrl = *ip++;
    if (ctrl < 32)
    {
      // 字面量段
      const std::size_t length = ctrl + 1;
      if (static_cast<std::size_t>(inEnd - ip) < length ||
          static_cast<std::size_t>(outEnd - op) < length)
      {
        return false;
      }
      std::memcpy(op, ip, length);
      ip += length;
      op += length;
    }
    else
    {
      // 回溯引用
      std::size_t length = ctrl >> 5;
      std::size_t offset = (ctrl & 0x1f) << 8;
      if (length == 7)
      {
        if (ip >= inEnd)
        {
          return false;
        }
        length += *ip++;
      }
      if (ip >= inEnd)
      {
        return false;
      }
      offset += *ip++;

      // 回溯距离是 offset+1，且必须落在已解出的数据内
      if (static_cast<std::size_t>(op - output) < offset + 1 ||
          static_cast<std::size_t>(outEnd - op) < length + 2)
      {
        return false;
      }
      const unsigned char* ref = op - offset - 1;
      *op++ = *ref++;
      *op++ = *ref++;
      for (std::size_t i = 0; i < length; ++i)
      {
        *op++ = *ref++;
      }
    }
  }
  return op == outEnd;
}

PointCloudLoadResult loadPcd(QIODevice* file, QString* format)
{
  PointCloudLoadResult result;

  PcdHeader header;
  QString error;
  if (!parsePcdHeader(file, &header, &error))
  {
    result.error = error;
    return result;
  }

  const auto findField = [&header](const char* name) -> const PcdField* {
    for (const auto& field : header.fields)
    {
      if (field.name == QLatin1String(name))
      {
        return &field;
      }
    }
    return nullptr;
  };

  const PcdField* fx = findField("X");
  const PcdField* fy = findField("Y");
  const PcdField* fz = findField("Z");
  if (fx == nullptr || fy == nullptr || fz == nullptr)
  {
    result.error = QStringLiteral("PCD 缺少 X/Y/Z 字段");
    return result;
  }
  const PcdField* fi = findField("INTENSITY");

  const int declared = header.width * header.height;
  result.cloud.points.reserve(static_cast<std::size_t>(std::max(0, declared)));

  if (header.data == QStringLiteral("ascii"))
  {
    *format = QStringLiteral("pcd-ascii");
    file->seek(header.dataOffset);

    // 按字段顺序取第 n 个 token（COUNT>1 时按累加偏移计算）
    int maxIndex = 0;
    for (const auto& field : header.fields)
    {
      maxIndex += field.count;
    }

    while (!file->atEnd() && static_cast<int>(result.cloud.points.size()) < declared)
    {
      const QByteArray line = file->readLine();
      const QStringList tokens = splitTokens(line);
      if (tokens.size() < maxIndex)
      {
        ++result.skippedPoints;
        continue;
      }

      auto tokenAt = [&header, &tokens](const PcdField* field) -> double {
        if (field == nullptr)
        {
          return 0.0;
        }
        int index = 0;
        for (const auto& other : header.fields)
        {
          if (&other == field)
          {
            break;
          }
          index += other.count;
        }
        if (index < 0 || index >= tokens.size())
        {
          return 0.0;
        }
        return tokens.at(index).toDouble();
      };

      Point3f point;
      point.x = static_cast<float>(tokenAt(fx));
      point.y = static_cast<float>(tokenAt(fy));
      point.z = static_cast<float>(tokenAt(fz));
      point.intensity = static_cast<float>(tokenAt(fi));
      if (std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z))
      {
        result.cloud.points.push_back(point);
      }
      else
      {
        ++result.skippedPoints;
      }
    }
  }
  else if (header.data == QStringLiteral("binary"))
  {
    *format = QStringLiteral("pcd-binary");
    file->seek(header.dataOffset);
    const QByteArray blob = file->read(static_cast<qint64>(header.pointStep) * declared);
    const int available = blob.size() / std::max(1, header.pointStep);
    result.cloud.points.reserve(static_cast<std::size_t>(available));

    for (int i = 0; i < available; ++i)
    {
      const char* base = blob.constData() + static_cast<qint64>(i) * header.pointStep;
      Point3f point;
      point.x = readNumeric(base + fx->offset, fx->size, fx->type);
      point.y = readNumeric(base + fy->offset, fy->size, fy->type);
      point.z = readNumeric(base + fz->offset, fz->size, fz->type);
      if (fi != nullptr)
      {
        point.intensity = readNumeric(base + fi->offset, fi->size, fi->type);
      }
      if (std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z))
      {
        result.cloud.points.push_back(point);
      }
      else
      {
        ++result.skippedPoints;
      }
    }
  }
  else if (header.data == QStringLiteral("binary_compressed"))
  {
    *format = QStringLiteral("pcd-binary-compressed");
    file->seek(header.dataOffset);

    // 数据段：u32 压缩后长度 + u32 解压后长度（小端），随后是 LZF 流。
    const QByteArray sizes = file->read(8);
    if (sizes.size() != 8)
    {
      result.error = QStringLiteral("PCD binary_compressed 缺少压缩长度头");
      return result;
    }
    quint32 compressedSize = 0;
    quint32 uncompressedSize = 0;
    std::memcpy(&compressedSize, sizes.constData(), sizeof(quint32));
    std::memcpy(&uncompressedSize, sizes.constData() + sizeof(quint32), sizeof(quint32));

    const qint64 expected = static_cast<qint64>(header.pointStep) * declared;
    if (declared <= 0 || expected <= 0)
    {
      result.error = QStringLiteral("PCD 点数为 0 或字段布局非法");
      return result;
    }
    if (uncompressedSize != static_cast<quint32>(expected))
    {
      result.error =
          QStringLiteral("PCD binary_compressed 解压长度不符：头部声明 %1，按字段应为 %2")
              .arg(uncompressedSize)
              .arg(expected);
      return result;
    }
    const qint64 remain = file->size() - file->pos();
    if (compressedSize == 0 || static_cast<qint64>(compressedSize) > remain)
    {
      result.error =
          QStringLiteral("PCD binary_compressed 压缩数据不完整（声明 %1 字节，剩余 %2）")
              .arg(compressedSize)
              .arg(remain);
      return result;
    }

    const QByteArray compressed = file->read(static_cast<qint64>(compressedSize));
    std::vector<unsigned char> raw(static_cast<std::size_t>(uncompressedSize));
    if (!lzfDecompress(compressed.constData(), static_cast<std::size_t>(compressed.size()),
                       raw.data(), raw.size()))
    {
      result.error = QStringLiteral("PCD binary_compressed 解压失败（LZF 数据损坏）");
      return result;
    }

    // 解压结果是「字段优先」布局：先放全部点的 field0，再 field1……
    // 单个字段块内每个点占 size*count 字节。
    std::vector<qint64> blockOffsets(header.fields.size(), 0);
    qint64 running = 0;
    for (std::size_t i = 0; i < header.fields.size(); ++i)
    {
      blockOffsets[i] = running;
      running += static_cast<qint64>(header.fields[i].size) * header.fields[i].count * declared;
    }

    const auto fieldSlot = [&header](const PcdField* field) -> std::size_t {
      return static_cast<std::size_t>(field - header.fields.data());
    };
    const auto blockValue = [&](const PcdField* field, int point) -> float {
      if (field == nullptr)
      {
        return 0.0f;
      }
      const qint64 base = blockOffsets[fieldSlot(field)] +
                          static_cast<qint64>(point) * field->size * field->count;
      return readNumeric(reinterpret_cast<const char*>(raw.data()) + base, field->size,
                         field->type);
    };

    for (int i = 0; i < declared; ++i)
    {
      Point3f point;
      point.x = blockValue(fx, i);
      point.y = blockValue(fy, i);
      point.z = blockValue(fz, i);
      if (fi != nullptr)
      {
        point.intensity = blockValue(fi, i);
      }
      if (std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z))
      {
        result.cloud.points.push_back(point);
      }
      else
      {
        ++result.skippedPoints;
      }
    }
  }
  else
  {
    result.error = QStringLiteral("不支持的 PCD DATA 类型：%1").arg(header.data);
    return result;
  }

  result.ok = true;
  return result;
}

// --------------------------------------------------------------------- PLY --

struct PlyProperty
{
  QString name;
  QString type;
  int offset{0};
  int size{0};
  bool isList{false};
  QString countType;
  QString itemType;
  int listItemSize{0};
};

int plyTypeSize(const QString& type)
{
  if (type == QStringLiteral("char") || type == QStringLiteral("uchar") ||
      type == QStringLiteral("int8") || type == QStringLiteral("uint8"))
  {
    return 1;
  }
  if (type == QStringLiteral("short") || type == QStringLiteral("ushort") ||
      type == QStringLiteral("int16") || type == QStringLiteral("uint16"))
  {
    return 2;
  }
  if (type == QStringLiteral("int") || type == QStringLiteral("uint") ||
      type == QStringLiteral("int32") || type == QStringLiteral("uint32") ||
      type == QStringLiteral("float") || type == QStringLiteral("float32"))
  {
    return 4;
  }
  if (type == QStringLiteral("double") || type == QStringLiteral("float64"))
  {
    return 8;
  }
  return 0;
}

bool plyIsInteger(const QString& type)
{
  return type.startsWith(QStringLiteral("char")) || type.startsWith(QStringLiteral("uchar")) ||
         type.startsWith(QStringLiteral("int")) || type.startsWith(QStringLiteral("uint")) ||
         type.startsWith(QStringLiteral("short")) || type.startsWith(QStringLiteral("ushort"));
}

double readPlyScalar(const char* source, const QString& type)
{
  if (type == QStringLiteral("float") || type == QStringLiteral("float32"))
  {
    float value = 0.0f;
    std::memcpy(&value, source, 4);
    return value;
  }
  if (type == QStringLiteral("double") || type == QStringLiteral("float64"))
  {
    double value = 0.0;
    std::memcpy(&value, source, 8);
    return value;
  }
  if (type == QStringLiteral("uchar") || type == QStringLiteral("uint8"))
  {
    return static_cast<double>(*reinterpret_cast<const std::uint8_t*>(source));
  }
  if (type == QStringLiteral("char") || type == QStringLiteral("int8"))
  {
    return static_cast<double>(*reinterpret_cast<const std::int8_t*>(source));
  }
  if (type == QStringLiteral("short") || type == QStringLiteral("int16"))
  {
    std::int16_t value = 0;
    std::memcpy(&value, source, 2);
    return value;
  }
  if (type == QStringLiteral("ushort") || type == QStringLiteral("uint16"))
  {
    std::uint16_t value = 0;
    std::memcpy(&value, source, 2);
    return value;
  }
  if (type == QStringLiteral("int") || type == QStringLiteral("int32"))
  {
    std::int32_t value = 0;
    std::memcpy(&value, source, 4);
    return value;
  }
  if (type == QStringLiteral("uint") || type == QStringLiteral("uint32"))
  {
    std::uint32_t value = 0;
    std::memcpy(&value, source, 4);
    return value;
  }
  return 0.0;
}

PointCloudLoadResult loadPly(QIODevice* file, QString* format)
{
  PointCloudLoadResult result;

  if (!file->open(QIODevice::ReadOnly))
  {
    result.error = QStringLiteral("无法打开文件：%1").arg(file->errorString());
    return result;
  }

  // 头是 ASCII，以 end_header 结束
  QStringList elementOrder;
  std::vector<PlyProperty> vertexProperties;
  int vertexCount = 0;
  QString plyFormat;
  bool inVertexElement = false;
  bool sawEndHeader = false;

  while (!file->atEnd())
  {
    const QByteArray raw = file->readLine(8192).trimmed();
    if (raw.isEmpty())
    {
      continue;
    }
    const QStringList tokens = QString::fromLatin1(raw).simplified().split(QLatin1Char(' '));
    if (tokens.isEmpty())
    {
      continue;
    }

    if (tokens.first() == QStringLiteral("format") && tokens.size() >= 2)
    {
      plyFormat = tokens.at(1);
    }
    else if (tokens.first() == QStringLiteral("element") && tokens.size() >= 3)
    {
      inVertexElement = tokens.at(1) == QStringLiteral("vertex");
      if (inVertexElement)
      {
        vertexCount = tokens.at(2).toInt();
      }
      elementOrder.append(tokens.at(1));
    }
    else if (tokens.first() == QStringLiteral("property") && inVertexElement)
    {
      PlyProperty property;
      if (tokens.size() >= 5 && tokens.at(1) == QStringLiteral("list"))
      {
        property.isList = true;
        property.countType = tokens.at(2);
        property.itemType = tokens.at(3);
        property.name = tokens.at(4);
        property.listItemSize = plyTypeSize(property.itemType);
      }
      else if (tokens.size() >= 3)
      {
        property.type = tokens.at(1);
        property.name = tokens.at(2);
        property.size = plyTypeSize(property.type);
      }
      vertexProperties.push_back(property);
    }
    else if (tokens.first() == QStringLiteral("end_header"))
    {
      sawEndHeader = true;
      break;
    }
  }

  if (!sawEndHeader)
  {
    result.error = QStringLiteral("PLY 头缺少 end_header");
    return result;
  }
  if (vertexCount <= 0)
  {
    result.error = QStringLiteral("PLY 中没有 vertex 元素");
    return result;
  }
  if (plyFormat != QStringLiteral("ascii") && plyFormat != QStringLiteral("binary_little_endian"))
  {
    result.error = QStringLiteral("不支持的 PLY 格式：%1").arg(plyFormat);
    return result;
  }

  // 顶点元素之前的元素（如 face 之前的）在二进制下需要整体跳过；
  // 这里只支持 vertex 为第一个元素，遇到更复杂的结构明确报错。
  if (!elementOrder.isEmpty() && elementOrder.first() != QStringLiteral("vertex"))
  {
    result.error = QStringLiteral("PLY 的 vertex 不是首个元素，暂不支持跳过前置元素");
    return result;
  }

  int step = 0;
  int xOffset = -1;
  int yOffset = -1;
  int zOffset = -1;
  int intensityOffset = -1;
  bool hasListProperty = false;
  for (auto& property : vertexProperties)
  {
    if (property.isList)
    {
      hasListProperty = true;
      continue;
    }
    if (property.name.compare(QStringLiteral("x"), Qt::CaseInsensitive) == 0)
    {
      xOffset = step;
    }
    else if (property.name.compare(QStringLiteral("y"), Qt::CaseInsensitive) == 0)
    {
      yOffset = step;
    }
    else if (property.name.compare(QStringLiteral("z"), Qt::CaseInsensitive) == 0)
    {
      zOffset = step;
    }
    else if (property.name.compare(QStringLiteral("intensity"), Qt::CaseInsensitive) == 0 ||
             property.name.compare(QStringLiteral("scalar_intensity"), Qt::CaseInsensitive) == 0)
    {
      intensityOffset = step;
    }
    property.offset = step;
    step += property.size;
  }

  if (xOffset < 0 || yOffset < 0 || zOffset < 0)
  {
    result.error = QStringLiteral("PLY 顶点缺少 x/y/z 属性");
    return result;
  }

  result.cloud.points.reserve(static_cast<std::size_t>(vertexCount));

  if (plyFormat == QStringLiteral("ascii"))
  {
    *format = QStringLiteral("ply-ascii");
    for (int i = 0; i < vertexCount && !file->atEnd(); ++i)
    {
      const QStringList tokens = splitTokens(file->readLine());
      if (tokens.size() < vertexProperties.size())
      {
        ++result.skippedPoints;
        continue;
      }
      // ascii 下按属性顺序（而不是字节偏移）取列
      int column = 0;
      Point3f point;
      for (const auto& property : vertexProperties)
      {
        if (property.isList)
        {
          ++result.skippedPoints;
          column = -1;
          break;
        }
        const double value = tokens.at(column).toDouble();
        if (property.name.compare(QStringLiteral("x"), Qt::CaseInsensitive) == 0)
        {
          point.x = static_cast<float>(value);
        }
        else if (property.name.compare(QStringLiteral("y"), Qt::CaseInsensitive) == 0)
        {
          point.y = static_cast<float>(value);
        }
        else if (property.name.compare(QStringLiteral("z"), Qt::CaseInsensitive) == 0)
        {
          point.z = static_cast<float>(value);
        }
        ++column;
      }
      if (column >= 0 && std::isfinite(point.x) && std::isfinite(point.y) &&
          std::isfinite(point.z))
      {
        result.cloud.points.push_back(point);
      }
    }
  }
  else
  {
    *format = QStringLiteral("ply-binary");
    if (hasListProperty)
    {
      result.error = QStringLiteral("PLY 顶点包含 list 属性，暂不支持");
      return result;
    }

    const QByteArray blob = file->read(static_cast<qint64>(step) * vertexCount);
    const int available = blob.size() / std::max(1, step);
    result.cloud.points.reserve(static_cast<std::size_t>(available));

    for (int i = 0; i < available; ++i)
    {
      const char* base = blob.constData() + static_cast<qint64>(i) * step;
      Point3f point;
      for (const auto& property : vertexProperties)
      {
        const double value = readPlyScalar(base + property.offset, property.type);
        if (property.offset == xOffset)
        {
          point.x = static_cast<float>(value);
        }
        else if (property.offset == yOffset)
        {
          point.y = static_cast<float>(value);
        }
        else if (property.offset == zOffset)
        {
          point.z = static_cast<float>(value);
        }
        else if (property.offset == intensityOffset)
        {
          point.intensity = static_cast<float>(value);
        }
      }
      if (std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z))
      {
        result.cloud.points.push_back(point);
      }
      else
      {
        ++result.skippedPoints;
      }
    }
  }

  result.ok = true;
  return result;
}

}  // namespace

void PointCloud::bounds(QVector3D* minCorner, QVector3D* maxCorner) const
{
  QVector3D low(0.0f, 0.0f, 0.0f);
  QVector3D high(0.0f, 0.0f, 0.0f);
  if (!points.empty())
  {
    low = QVector3D(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                    std::numeric_limits<float>::max());
    high = QVector3D(std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
                     std::numeric_limits<float>::lowest());
    for (const auto& point : points)
    {
      low.setX(std::min(low.x(), point.x));
      low.setY(std::min(low.y(), point.y));
      low.setZ(std::min(low.z(), point.z));
      high.setX(std::max(high.x(), point.x));
      high.setY(std::max(high.y(), point.y));
      high.setZ(std::max(high.z(), point.z));
    }
  }
  if (minCorner != nullptr)
  {
    *minCorner = low;
  }
  if (maxCorner != nullptr)
  {
    *maxCorner = high;
  }
}

XyBounds pointCloudXyBounds(const PointCloud& cloud)
{
  XyBounds bounds;
  if (cloud.points.empty())
  {
    return bounds;
  }

  for (const auto& point : cloud.points)
  {
    // 解析器只放行有限值；外部数组路径也做一次防御，避免 NaN 把 min/max 全污染。
    if (!std::isfinite(point.x) || !std::isfinite(point.y))
    {
      continue;
    }
    if (!bounds.valid)
    {
      bounds.valid = true;
      bounds.minX = bounds.maxX = static_cast<double>(point.x);
      bounds.minY = bounds.maxY = static_cast<double>(point.y);
      continue;
    }
    bounds.minX = std::min(bounds.minX, static_cast<double>(point.x));
    bounds.maxX = std::max(bounds.maxX, static_cast<double>(point.x));
    bounds.minY = std::min(bounds.minY, static_cast<double>(point.y));
    bounds.maxY = std::max(bounds.maxY, static_cast<double>(point.y));
  }
  return bounds;
}

double xyGapMeters(const XyBounds& first, const XyBounds& second)
{
  if (!first.valid || !second.valid)
  {
    return std::numeric_limits<double>::infinity();
  }
  const double dx = std::max(0.0, std::max(first.minX - second.maxX, second.minX - first.maxX));
  const double dy = std::max(0.0, std::max(first.minY - second.maxY, second.minY - first.maxY));
  return std::hypot(dx, dy);
}

PointCloudDisplayTransform alignPointCloudToBounds(const XyBounds& cloud,
                                                   const XyBounds& target, double yawRad)
{
  PointCloudDisplayTransform transform;
  if (!cloud.valid || !target.valid)
  {
    return transform;
  }

  const double cosYaw = std::cos(yawRad);
  const double sinYaw = std::sin(yawRad);
  // 旋转绕原点：先把原中心转过去，再补平移让旋转后的中心落到目标中心。
  const double rotatedCenterX = cosYaw * cloud.centerX() - sinYaw * cloud.centerY();
  const double rotatedCenterY = sinYaw * cloud.centerX() + cosYaw * cloud.centerY();
  const double dx = target.centerX() - rotatedCenterX;
  const double dy = target.centerY() - rotatedCenterY;
  // 5 mm / 0.001 rad 以下视为重合：避免无意义变换。
  if (std::abs(dx) < 5e-3 && std::abs(dy) < 5e-3 && std::abs(yawRad) < 1e-3)
  {
    return transform;
  }
  transform.enabled = true;
  transform.dx = dx;
  transform.dy = dy;
  transform.yawRad = yawRad;
  return transform;
}

PointCloud applyPointCloudDisplayTransform(const PointCloud& cloud,
                                           const PointCloudDisplayTransform& transform)
{
  PointCloud result = cloud;  // 未启用/空点云时直接返回这份拷贝，保证"恢复原始"精确。
  if (cloud.points.empty() || !transform.enabled)
  {
    return result;
  }

  const double cosYaw = std::cos(transform.yawRad);
  const double sinYaw = std::sin(transform.yawRad);

  for (Point3f& point : result.points)
  {
    const double x = static_cast<double>(point.x);
    const double y = static_cast<double>(point.y);
    // 与 map_transforms.yaml 的平移+四元数语义一致：绕坐标原点旋转，再加平移。
    point.x = static_cast<float>(cosYaw * x - sinYaw * y + transform.dx);
    point.y = static_cast<float>(sinYaw * x + cosYaw * y + transform.dy);
    point.z = static_cast<float>(static_cast<double>(point.z) + transform.dz);
  }
  return result;
}

XyBounds transformPointCloudBounds(const XyBounds& bounds,
                                   const PointCloudDisplayTransform& transform)
{
  XyBounds result = bounds;
  if (!bounds.valid || !transform.enabled)
  {
    return result;
  }

  const double cosYaw = std::cos(transform.yawRad);
  const double sinYaw = std::sin(transform.yawRad);
  const double cornersX[4] = {bounds.minX, bounds.maxX, bounds.maxX, bounds.minX};
  const double cornersY[4] = {bounds.minY, bounds.minY, bounds.maxY, bounds.maxY};
  bool valid = false;
  for (int i = 0; i < 4; ++i)
  {
    const double x = cosYaw * cornersX[i] - sinYaw * cornersY[i] + transform.dx;
    const double y = sinYaw * cornersX[i] + cosYaw * cornersY[i] + transform.dy;
    if (!valid)
    {
      result.minX = result.maxX = x;
      result.minY = result.maxY = y;
      valid = true;
    }
    else
    {
      result.minX = std::min(result.minX, x);
      result.maxX = std::max(result.maxX, x);
      result.minY = std::min(result.minY, y);
      result.maxY = std::max(result.maxY, y);
    }
  }
  result.valid = valid;
  return result;
}

PointCloudLoadResult loadPointCloudFile(const QString& path)
{
  PointCloudLoadResult result;

  const QFileInfo info(path);
  if (!info.exists() || info.isDir())
  {
    result.error = QStringLiteral("文件不存在：%1").arg(path);
    return result;
  }

  const QString suffix = info.suffix().toLower();
  QFile file(path);

  // loadPcd/loadPly 返回自己的结果对象，format 需要回填到外层。
  if (suffix == QStringLiteral("pcd"))
  {
    QString format;
    PointCloudLoadResult parsed = loadPcd(&file, &format);
    parsed.format = format;
    return parsed;
  }
  if (suffix == QStringLiteral("ply"))
  {
    QString format;
    PointCloudLoadResult parsed = loadPly(&file, &format);
    parsed.format = format;
    return parsed;
  }

  result.error = QStringLiteral("不支持的点云格式：%1（只支持 .pcd / .ply）").arg(suffix);
  return result;
}

PointCloudLoadResult loadPointCloudData(const QByteArray& data, const QString& format,
                                        std::size_t maxPoints)
{
  PointCloudLoadResult result;
  if (data.isEmpty())
  {
    result.error = QStringLiteral("点云数据为空");
    return result;
  }

  QString kind = format.trimmed().toLower();
  if (kind == QStringLiteral("pcd") || kind == QStringLiteral("ply"))
  {
    // 显式格式
  }
  else if (data.startsWith("ply") || data.contains("\nply\n"))
  {
    kind = QStringLiteral("ply");
  }
  else
  {
    kind = QStringLiteral("pcd");  // 默认按 PCD 解析
  }

  // 不要在这里 open：parsePcdHeader/loadPly 内部会 open。重复 open 在 QBuffer 上
  // 会直接失败，表现为"无法打开文件"。
  QBuffer buffer;
  buffer.setData(data);

  QString parsedFormat;
  PointCloudLoadResult parsed = kind == QStringLiteral("ply") ? loadPly(&buffer, &parsedFormat)
                                                             : loadPcd(&buffer, &parsedFormat);
  parsed.format = parsedFormat;
  if (!parsed.ok)
  {
    return parsed;
  }

  // 超上限时体素降采样（车体一帧 5 万点正常；1 MiB 约 25 万点，降采样比拒绝更实用）。
  // 叶子尺寸按包围盒估算后**逐步加倍**重试，保证最终点数确实落在上限内
  // （纯几何估算在"薄板/单层点云"这类退化分布下会严重低估）。
  if (maxPoints > 0 && parsed.cloud.size() > maxPoints)
  {
    QVector3D low;
    QVector3D high;
    parsed.cloud.bounds(&low, &high);
    const QVector3D size = high - low;
    const double diagonal =
        std::sqrt(size.x() * size.x() + size.y() * size.y() + size.z() * size.z());
    const double target = static_cast<double>(maxPoints);
    double leaf = std::max(1e-3, diagonal / std::cbrt(target));

    PointCloud reduced = parsed.cloud;
    for (int attempt = 0; attempt < 24 && reduced.size() > maxPoints; ++attempt)
    {
      reduced = voxelDownsample(parsed.cloud, leaf);
      leaf *= 1.6;
    }
    if (reduced.size() <= maxPoints)
    {
      parsed.cloud = reduced;
      parsed.format += QStringLiteral("+voxel");
    }
    else
    {
      // 极端退化（所有点同一点）：直接截断，保证内存上界。
      parsed.cloud.points.resize(maxPoints);
      parsed.format += QStringLiteral("+truncated");
    }
  }
  return parsed;
}

PointCloud loadPointCloudFromXyzArray(const QJsonArray& points, int* skipped)
{
  PointCloud cloud;
  cloud.points.reserve(static_cast<std::size_t>(points.size()));
  int bad = 0;
  for (const QJsonValue& value : points)
  {
    if (!value.isArray())
    {
      ++bad;
      continue;
    }
    const QJsonArray xyz = value.toArray();
    if (xyz.size() < 3)
    {
      ++bad;
      continue;
    }
    Point3f point;
    point.x = static_cast<float>(xyz.at(0).toDouble());
    point.y = static_cast<float>(xyz.at(1).toDouble());
    point.z = static_cast<float>(xyz.at(2).toDouble());
    point.intensity = xyz.size() > 3 ? static_cast<float>(xyz.at(3).toDouble()) : 0.0f;
    cloud.points.push_back(point);
  }
  if (skipped != nullptr)
  {
    *skipped = bad;
  }
  return cloud;
}

PointCloud decimate(const PointCloud& source, int factor)
{
  if (factor <= 1 || source.points.empty())
  {
    return source;
  }

  PointCloud result;
  result.points.reserve((source.points.size() + static_cast<std::size_t>(factor) - 1) /
                        static_cast<std::size_t>(factor));
  for (std::size_t i = 0; i < source.points.size();
       i += static_cast<std::size_t>(factor))
  {
    result.points.push_back(source.points[i]);
  }
  return result;
}

PointCloud voxelDownsample(const PointCloud& source, double leafSize)
{
  if (leafSize <= 0.0 || source.points.empty())
  {
    return source;
  }

  // 每个格子保留「第一个」点：与工具的抽稀思路一致（不引入质心计算，
  // 避免把地面/墙面的边缘磨平）。
  struct Key
  {
    long long x;
    long long y;
    long long z;
    bool operator==(const Key& other) const
    {
      return x == other.x && y == other.y && z == other.z;
    }
  };
  struct KeyHash
  {
    std::size_t operator()(const Key& key) const
    {
      std::size_t h = std::hash<long long>()(key.x);
      h ^= std::hash<long long>()(key.y) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
      h ^= std::hash<long long>()(key.z) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
      return h;
    }
  };

  std::unordered_map<Key, std::size_t, KeyHash> seen;
  seen.reserve(source.points.size());

  PointCloud result;
  result.points.reserve(source.points.size() / 2);

  for (const auto& point : source.points)
  {
    const Key key{static_cast<long long>(std::floor(point.x / leafSize)),
                  static_cast<long long>(std::floor(point.y / leafSize)),
                  static_cast<long long>(std::floor(point.z / leafSize))};
    if (seen.emplace(key, result.points.size()).second)
    {
      result.points.push_back(point);
    }
  }
  return result;
}

PointCloud filterByHeight(const PointCloud& source, double minZ, double maxZ)
{
  PointCloud result;
  result.points.reserve(source.points.size());
  for (const auto& point : source.points)
  {
    if (point.z >= minZ && point.z <= maxZ)
    {
      result.points.push_back(point);
    }
  }
  return result;
}

PointCloudFloorSelection selectPointCloudsForFloor(
    const QMap<int, PointCloud>& importedByFloor, const PointCloud* external, int floor)
{
  PointCloudFloorSelection selection;
  selection.external = (external != nullptr && !external->isEmpty()) ? external : nullptr;

  auto lookup = [&importedByFloor](int key) -> const PointCloud* {
    const auto it = importedByFloor.constFind(key);
    if (it == importedByFloor.constEnd() || it->isEmpty())
    {
      return nullptr;
    }
    return &it.value();
  };

  // 本层优先；本层没有数据时回退到「全部楼层」那一份（导入时没指定楼层）。
  selection.imported = lookup(floor);
  if (selection.imported == nullptr && floor != kPointCloudAllFloors)
  {
    selection.imported = lookup(kPointCloudAllFloors);
  }
  return selection;
}

PointCloud mergePointClouds(const PointCloud& first, const PointCloud& second)
{
  PointCloud merged;
  merged.points.reserve(first.points.size() + second.points.size());
  merged.points.insert(merged.points.end(), first.points.begin(), first.points.end());
  merged.points.insert(merged.points.end(), second.points.begin(), second.points.end());
  return merged;
}

FloorFrameMatch matchPointCloudFloor(const XyBounds& cloud,
                                     const QMap<int, XyBounds>& floorBounds,
                                     int currentFloor, double toleranceMeters)
{
  FloorFrameMatch match;
  match.cloud = cloud;
  match.hasCloud = cloud.valid;
  if (!cloud.valid)
  {
    return match;
  }

  const double tolerance = std::max(0.0, toleranceMeters);
  match.bestGapMeters = std::numeric_limits<double>::infinity();
  match.currentGapMeters = std::numeric_limits<double>::infinity();

  for (auto it = floorBounds.constBegin(); it != floorBounds.constEnd(); ++it)
  {
    if (!it.value().valid)
    {
      continue;
    }
    const double gap = xyGapMeters(cloud, it.value());
    if (gap <= tolerance)
    {
      // QMap 按 key 升序，matchingFloors 天然有序。
      match.matchingFloors.push_back(it.key());
    }
    if (gap < match.bestGapMeters)
    {
      match.bestGapMeters = gap;
      match.bestFloorNumber = it.key();
      match.bestFloor = it.value();
    }
    if (it.key() == currentFloor)
    {
      match.hasCurrentFloor = true;
      match.currentGapMeters = gap;
      match.currentFloor = it.value();
    }
  }

  match.sameAsCurrent = match.hasCurrentFloor && match.currentGapMeters <= tolerance;
  match.bestIsOther = match.bestFloorNumber != currentFloor &&
                      match.bestGapMeters <= tolerance &&
                      (!match.hasCurrentFloor || match.currentGapMeters > tolerance);
  return match;
}

}  // namespace view
}  // namespace ant_ui
