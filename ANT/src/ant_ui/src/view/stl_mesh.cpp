#include "ant_ui/view/stl_mesh.h"

#include <QFile>
#include <QFileInfo>
#include <QQuaternion>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numeric>
#include <vector>

namespace ant_ui
{
namespace view
{
namespace
{

constexpr int kBinaryHeaderBytes = 80;
constexpr int kRecordBytes = 50;   // 12 floats + uint16 attribute

struct QuantizedVertex
{
  std::int64_t x{0};
  std::int64_t y{0};
  std::int64_t z{0};
};

bool operator<(const QuantizedVertex& a, const QuantizedVertex& b)
{
  if (a.x != b.x) return a.x < b.x;
  if (a.y != b.y) return a.y < b.y;
  return a.z < b.z;
}

bool operator==(const QuantizedVertex& a, const QuantizedVertex& b)
{
  return a.x == b.x && a.y == b.y && a.z == b.z;
}

int componentRoot(std::vector<int>& parent, int node)
{
  while (parent[static_cast<std::size_t>(node)] != node)
  {
    parent[static_cast<std::size_t>(node)] =
        parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(node)])];
    node = parent[static_cast<std::size_t>(node)];
  }
  return node;
}

void joinComponents(std::vector<int>& parent, std::vector<int>& sizes, int a, int b)
{
  a = componentRoot(parent, a);
  b = componentRoot(parent, b);
  if (a == b) return;
  if (sizes[static_cast<std::size_t>(a)] < sizes[static_cast<std::size_t>(b)])
  {
    std::swap(a, b);
  }
  parent[static_cast<std::size_t>(b)] = a;
  sizes[static_cast<std::size_t>(a)] += sizes[static_cast<std::size_t>(b)];
}

/**
 * @brief 从 STL 连通分量中识别接地叉臂轮，并计算它们的中点锚点。
 *
 * 典型叉车模型的承重轮是独立的小型近球形/短圆柱壳体，位于模型最低处；
 * 精确按整车包围盒居中会把 base_link 推到车体中心，而不是两叉臂轮之间。
 * 这里只看几何特征（独立分量、接地、尺寸远小于整车、三轴跨度接近），
 * 不依赖固定文件名/顶点编号。至少找到两个轮状分量才采用；其它模型仍回退
 * 包围盒中心。
 */
void assignBaseLinkAnchor(StlMesh* mesh)
{
  if (mesh == nullptr || mesh->isEmpty() || mesh->vertexCount() < 16)
  {
    return;
  }

  const QVector3D boundsMin = mesh->minCorner;
  const QVector3D boundsSize = mesh->size();
  const float maxSpan = std::max(boundsSize.x(), std::max(boundsSize.y(), boundsSize.z()));
  if (!(maxSpan > 0.0f))
  {
    return;
  }

  const int vertexCount = mesh->vertexCount();
  const double step = static_cast<double>(maxSpan) * 1e-5;
  std::vector<QuantizedVertex> keys(static_cast<std::size_t>(vertexCount));
  for (int i = 0; i < vertexCount; ++i)
  {
    const float* p = mesh->vertices.data() + static_cast<std::size_t>(i) * 6;
    QuantizedVertex& key = keys[static_cast<std::size_t>(i)];
    key.x = static_cast<std::int64_t>(std::llround((p[0] - boundsMin.x()) / step));
    key.y = static_cast<std::int64_t>(std::llround((p[1] - boundsMin.y()) / step));
    key.z = static_cast<std::int64_t>(std::llround((p[2] - boundsMin.z()) / step));
  }

  // STL 是三角面汤：按位置焊接重复顶点后再对每个三角形的三个顶点并查集，
  // 避免依赖文件顶点顺序或顶点索引复用（二进制/ASCII 解析都没有索引共享）。
  std::vector<int> order(static_cast<std::size_t>(vertexCount));
  std::iota(order.begin(), order.end(), 0);
  std::sort(order.begin(), order.end(), [&keys](int a, int b) {
    return keys[static_cast<std::size_t>(a)] < keys[static_cast<std::size_t>(b)];
  });

  std::vector<int> welded(static_cast<std::size_t>(vertexCount), -1);
  std::vector<int> representative;
  representative.reserve(static_cast<std::size_t>(vertexCount));
  int uniqueIndex = -1;
  for (std::size_t i = 0; i < order.size(); ++i)
  {
    const int vertex = order[i];
    if (i == 0 ||
        !(keys[static_cast<std::size_t>(vertex)] ==
          keys[static_cast<std::size_t>(order[i - 1])]))
    {
      ++uniqueIndex;
      representative.push_back(vertex);
    }
    welded[static_cast<std::size_t>(vertex)] = uniqueIndex;
  }
  const int uniqueCount = uniqueIndex + 1;

  std::vector<int> parent(static_cast<std::size_t>(uniqueCount));
  std::iota(parent.begin(), parent.end(), 0);
  std::vector<int> sizes(static_cast<std::size_t>(uniqueCount), 1);
  for (std::size_t i = 0; i + 2 < mesh->indices.size(); i += 3)
  {
    const std::size_t ia = mesh->indices[i];
    const std::size_t ib = mesh->indices[i + 1];
    const std::size_t ic = mesh->indices[i + 2];
    if (ia >= static_cast<std::size_t>(vertexCount) ||
        ib >= static_cast<std::size_t>(vertexCount) ||
        ic >= static_cast<std::size_t>(vertexCount))
    {
      continue;
    }
    const int a = welded[ia];
    const int b = welded[ib];
    const int c = welded[ic];
    joinComponents(parent, sizes, a, b);
    joinComponents(parent, sizes, a, c);
  }

  struct ComponentInfo
  {
    QVector3D min;
    QVector3D max;
    int vertexCount{0};
  };
  std::vector<ComponentInfo> components(static_cast<std::size_t>(uniqueCount));
  std::vector<unsigned char> present(static_cast<std::size_t>(uniqueCount), 0);
  for (int uid = 0; uid < uniqueCount; ++uid)
  {
    const int root = componentRoot(parent, uid);
    const int source = representative[static_cast<std::size_t>(uid)];
    const float* p = mesh->vertices.data() + static_cast<std::size_t>(source) * 6;
    const QVector3D point(p[0], p[1], p[2]);
    ComponentInfo& info = components[static_cast<std::size_t>(root)];
    if (present[static_cast<std::size_t>(root)] == 0)
    {
      present[static_cast<std::size_t>(root)] = 1;
      info.min = point;
      info.max = point;
      info.vertexCount = 0;
    }
    else
    {
      info.min.setX(std::min(info.min.x(), point.x()));
      info.min.setY(std::min(info.min.y(), point.y()));
      info.min.setZ(std::min(info.min.z(), point.z()));
      info.max.setX(std::max(info.max.x(), point.x()));
      info.max.setY(std::max(info.max.y(), point.y()));
      info.max.setZ(std::max(info.max.z(), point.z()));
    }
    ++info.vertexCount;
  }

  QVector3D anchorSum;
  int wheelCount = 0;
  const float minimumExtent = maxSpan * 0.01f;
  const float maximumExtent = maxSpan * 0.25f;
  const float groundLimit = mesh->minCorner.z() + boundsSize.z() * 0.03f;
  for (int uid = 0; uid < uniqueCount; ++uid)
  {
    if (present[static_cast<std::size_t>(uid)] == 0)
    {
      continue;
    }
    const ComponentInfo& info = components[static_cast<std::size_t>(uid)];
    if (info.vertexCount < 16 || info.min.z() > groundLimit)
    {
      continue;
    }
    const QVector3D extent = info.max - info.min;
    const float smallest = std::min(extent.x(), std::min(extent.y(), extent.z()));
    const float largest = std::max(extent.x(), std::max(extent.y(), extent.z()));
    if (smallest < minimumExtent || largest > maximumExtent)
    {
      continue;
    }
    // 球形/短圆柱承重轮三个方向跨度接近；车架、门架等长条件不满足。
    if (largest > smallest * 1.35f)
    {
      continue;
    }
    anchorSum += (info.min + info.max) * 0.5f;
    ++wheelCount;
  }

  if (wheelCount < 2)
  {
    return;
  }
  mesh->baseLinkAnchor = anchorSum / static_cast<float>(wheelCount);
  mesh->hasBaseLinkAnchor = true;
}

float readFloat(const char* data)
{
  float value = 0.0f;
  std::memcpy(&value, data, sizeof(float));
  return value;
}

unsigned int readUint32(const char* data)
{
  unsigned int value = 0;
  std::memcpy(&value, data, sizeof(unsigned int));
  return value;
}

/** @brief 三角形法向（右手定则）；退化三角形返回零向量。 */
QVector3D faceNormal(const QVector3D& a, const QVector3D& b, const QVector3D& c)
{
  const QVector3D normal = QVector3D::crossProduct(b - a, c - a);
  const float length = normal.length();
  if (!(length > 1e-12f))
  {
    return QVector3D();
  }
  return normal / length;
}

void appendTriangle(StlMesh* mesh, const QVector3D& a, const QVector3D& b, const QVector3D& c,
                    const QVector3D& stored)
{
  QVector3D normal = stored;
  if (normal.lengthSquared() < 1e-12f)
  {
    normal = faceNormal(a, b, c);
  }
  const QVector3D corners[3] = {a, b, c};
  for (const QVector3D& corner : corners)
  {
    mesh->vertices.push_back(corner.x());
    mesh->vertices.push_back(corner.y());
    mesh->vertices.push_back(corner.z());
    mesh->vertices.push_back(normal.x());
    mesh->vertices.push_back(normal.y());
    mesh->vertices.push_back(normal.z());

    mesh->minCorner.setX(std::min(mesh->minCorner.x(), corner.x()));
    mesh->minCorner.setY(std::min(mesh->minCorner.y(), corner.y()));
    mesh->minCorner.setZ(std::min(mesh->minCorner.z(), corner.z()));
    mesh->maxCorner.setX(std::max(mesh->maxCorner.x(), corner.x()));
    mesh->maxCorner.setY(std::max(mesh->maxCorner.y(), corner.y()));
    mesh->maxCorner.setZ(std::max(mesh->maxCorner.z(), corner.z()));
  }
  ++mesh->triangleCount;
}

/** @brief 是否看起来是 ASCII STL：前 512 字节含 "facet normal" 且不含 NUL。 */
bool looksLikeAscii(const QByteArray& head)
{
  if (head.isEmpty() || head.contains('\0'))
  {
    return false;
  }
  return head.contains("facet") || head.contains("solid");
}

StlLoadResult loadBinary(const QByteArray& data)
{
  StlLoadResult result;
  if (data.size() < kBinaryHeaderBytes + 4)
  {
    result.error = QStringLiteral("二进制 STL 过短（%1 字节）").arg(data.size());
    return result;
  }

  const unsigned int declared = readUint32(data.constData() + kBinaryHeaderBytes);
  const qint64 expected = kBinaryHeaderBytes + 4 + static_cast<qint64>(declared) * kRecordBytes;
  if (declared == 0 || data.size() < expected)
  {
    result.error = QStringLiteral("二进制 STL 面数声明为 %1，但文件只有 %2 字节（需要 %3）")
                       .arg(declared)
                       .arg(data.size())
                       .arg(expected);
    return result;
  }

  StlMesh& mesh = result.mesh;
  mesh.minCorner = QVector3D(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                             std::numeric_limits<float>::max());
  mesh.maxCorner = QVector3D(std::numeric_limits<float>::lowest(),
                             std::numeric_limits<float>::lowest(),
                             std::numeric_limits<float>::lowest());
  mesh.vertices.reserve(static_cast<int>(declared) * 18);
  mesh.indices.reserve(static_cast<int>(declared) * 3);

  const char* base = data.constData() + kBinaryHeaderBytes + 4;
  for (unsigned int face = 0; face < declared; ++face)
  {
    const char* record = base + static_cast<qint64>(face) * kRecordBytes;
    const QVector3D normal(readFloat(record), readFloat(record + 4), readFloat(record + 8));
    const QVector3D a(readFloat(record + 12), readFloat(record + 16), readFloat(record + 20));
    const QVector3D b(readFloat(record + 24), readFloat(record + 28), readFloat(record + 32));
    const QVector3D c(readFloat(record + 36), readFloat(record + 40), readFloat(record + 44));
    appendTriangle(&mesh, a, b, c, normal);
  }

  for (int i = 0; i < mesh.vertexCount(); ++i)
  {
    mesh.indices.push_back(static_cast<unsigned int>(i));
  }
  result.format = QStringLiteral("stl-binary");
  result.ok = !mesh.isEmpty();
  if (!result.ok)
  {
    result.error = QStringLiteral("二进制 STL 没有三角面");
  }
  return result;
}

StlLoadResult loadAscii(const QByteArray& data)
{
  StlLoadResult result;
  StlMesh& mesh = result.mesh;
  mesh.minCorner = QVector3D(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                             std::numeric_limits<float>::max());
  mesh.maxCorner = QVector3D(std::numeric_limits<float>::lowest(),
                             std::numeric_limits<float>::lowest(),
                             std::numeric_limits<float>::lowest());

  const QString text = QString::fromLatin1(data);
  const QStringList lines = text.split(QLatin1Char('\n'));

  QVector3D stored;
  QVector<QVector3D> corners;
  for (const QString& rawLine : lines)
  {
    const QString line = rawLine.trimmed();
    if (line.startsWith(QStringLiteral("facet")))
    {
      const QStringList tokens = line.split(QRegularExpression(QStringLiteral("\\s+")),
                                            QString::SkipEmptyParts);
      // facet normal nx ny nz
      if (tokens.size() >= 5)
      {
        stored = QVector3D(tokens.at(2).toFloat(), tokens.at(3).toFloat(),
                           tokens.at(4).toFloat());
      }
      else
      {
        stored = QVector3D();
      }
      corners.clear();
    }
    else if (line.startsWith(QStringLiteral("vertex")))
    {
      const QStringList tokens = line.split(QRegularExpression(QStringLiteral("\\s+")),
                                            QString::SkipEmptyParts);
      if (tokens.size() >= 4)
      {
        corners.append(QVector3D(tokens.at(1).toFloat(), tokens.at(2).toFloat(),
                                 tokens.at(3).toFloat()));
      }
    }
    else if (line.startsWith(QStringLiteral("endfacet")))
    {
      if (corners.size() >= 3)
      {
        appendTriangle(&mesh, corners.at(0), corners.at(1), corners.at(2), stored);
      }
      corners.clear();
    }
  }

  for (int i = 0; i < mesh.vertexCount(); ++i)
  {
    mesh.indices.push_back(static_cast<unsigned int>(i));
  }
  result.format = QStringLiteral("stl-ascii");
  result.ok = !mesh.isEmpty();
  if (!result.ok)
  {
    result.error = QStringLiteral("ASCII STL 没有解析到三角面");
  }
  return result;
}

}  // namespace

StlLoadResult loadStlFile(const QString& path, int maxTriangles)
{
  StlLoadResult result;

  const QFileInfo info(path);
  if (path.trimmed().isEmpty())
  {
    result.error = QStringLiteral("模型路径为空");
    return result;
  }
  if (!info.exists() || !info.isFile())
  {
    result.error = QStringLiteral("模型文件不存在：%1").arg(path);
    return result;
  }

  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    result.error = QStringLiteral("无法读取模型：%1（%2）").arg(path, file.errorString());
    return result;
  }
  const QByteArray data = file.readAll();
  file.close();

  const QByteArray head = data.left(512);
  StlLoadResult parsed = looksLikeAscii(head) ? loadAscii(data) : loadBinary(data);
  if (!parsed.ok)
  {
    // 头部判据偶尔会被二进制文件的随机字节误导，回退再试一次另一种格式。
    StlLoadResult retry = looksLikeAscii(head) ? loadBinary(data) : loadAscii(data);
    if (retry.ok)
    {
      parsed = retry;
    }
  }
  if (!parsed.ok)
  {
    return parsed;
  }

  if (maxTriangles > 0 && parsed.mesh.triangleCount > maxTriangles)
  {
    result.error = QStringLiteral("模型有 %1 个三角面，超过上限 %2；请先抽稀（例如用 MeshLab）")
                       .arg(parsed.mesh.triangleCount)
                       .arg(maxTriangles);
    return result;
  }
  assignBaseLinkAnchor(&parsed.mesh);
  return parsed;
}

QMatrix4x4 vehicleModelMatrix(const StlMesh& mesh, const VehicleModelAdjust& adjust, double poseX,
                              double poseY, double yawRadians)
{
  QMatrix4x4 matrix;

  // 1) 车体位姿（z 保持 0：编辑在平面地图上）
  matrix.translate(static_cast<float>(poseX), static_cast<float>(poseY), 0.0f);
  matrix.rotate(static_cast<float>(yawRadians * 57.29577951308232), 0.0f, 0.0f, 1.0f);

  // 2) 「调整模型位置」的平移与姿态
  matrix.translate(static_cast<float>(adjust.offsetX), static_cast<float>(adjust.offsetY),
                   static_cast<float>(adjust.offsetZ));
  matrix.rotate(static_cast<float>(adjust.roll), 1.0f, 0.0f, 0.0f);
  matrix.rotate(static_cast<float>(adjust.pitch), 0.0f, 1.0f, 0.0f);
  matrix.rotate(static_cast<float>(adjust.yaw), 0.0f, 0.0f, 1.0f);

  // 3) STL 单位 → 米（×0.001）再乘界面倍数与 base_link 显示比例
  const double scale = kVehicleModelUnitScale * adjust.scale * adjust.baseLinkScale;
  matrix.scale(static_cast<float>(scale));

  // 4) 锚点对齐 base_link：优先叉臂轮组中点，识别不到轮组才回退包围盒中心。
  //    底面始终贴 z=0；锚点的 Z 不参与偏移，避免把轮组从地面抬高。
  const QVector3D anchor = mesh.anchor();
  matrix.translate(-anchor.x(), -anchor.y(), -mesh.minCorner.z());
  return matrix;
}

}  // namespace view
}  // namespace ant_ui
