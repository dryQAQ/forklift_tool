/**
 * @file point_cloud_test.cpp
 * @brief W3：点云解析与降采样的验证（不依赖 PCL / OpenCV）
 *
 * 用临时目录里生成的 PCD/PLY 文件做往返验证，避免依赖外部样例数据；
 * 同时验证不支持的结构会明确报错，而不是静默返回半份数据。
 */
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QJsonArray>
#include <QFile>
#include <QMap>
#include <QTemporaryDir>
#include <QVector3D>

#include <cmath>
#include <algorithm>

#include "ant_ui/view/point_cloud.h"

using ant_ui::view::Point3f;
using ant_ui::view::PointCloud;

namespace
{

bool writeFile(const QString& path, const QByteArray& content)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly))
  {
    return false;
  }
  file.write(content);
  return true;
}

QString makePcdAscii(const QTemporaryDir& dir)
{
  const QString path = dir.path() + QStringLiteral("/ascii.pcd");
  QByteArray content;
  content += "# .PCD v0.7\n";
  content += "VERSION 0.7\n";
  content += "FIELDS x y z intensity\n";
  content += "SIZE 4 4 4 4\n";
  content += "TYPE F F F F\n";
  content += "COUNT 1 1 1 1\n";
  content += "WIDTH 3\n";
  content += "HEIGHT 1\n";
  content += "POINTS 3\n";
  content += "DATA ascii\n";
  content += "0 0 0 10\n";
  content += "1 2 3 20\n";
  content += "-1 -2 -3 30\n";
  writeFile(path, content);
  return path;
}

QString makePcdBinary(const QTemporaryDir& dir)
{
  const QString path = dir.path() + QStringLiteral("/binary.pcd");
  QByteArray header;
  header += "# .PCD v0.7\n";
  header += "VERSION 0.7\n";
  header += "FIELDS x y z\n";
  header += "SIZE 4 4 4\n";
  header += "TYPE F F F\n";
  header += "COUNT 1 1 1\n";
  header += "WIDTH 2\n";
  header += "HEIGHT 1\n";
  header += "POINTS 2\n";
  header += "DATA binary\n";

  QByteArray payload;
  const float values[6] = {1.0f, 2.0f, 3.0f, -4.0f, 5.0f, -6.0f};
  payload.append(reinterpret_cast<const char*>(values), sizeof(values));

  writeFile(path, header + payload);
  return path;
}

QString makePlyAscii(const QTemporaryDir& dir)
{
  const QString path = dir.path() + QStringLiteral("/ascii.ply");
  QByteArray content;
  content += "ply\n";
  content += "format ascii 1.0\n";
  content += "element vertex 2\n";
  content += "property float x\n";
  content += "property float y\n";
  content += "property float z\n";
  content += "property float intensity\n";
  content += "end_header\n";
  content += "0 0 0 5\n";
  content += "10 20 30 15\n";
  writeFile(path, content);
  return path;
}

// ------------------------------------------------------- binary_compressed --
// 数据段 = u32 压缩长度 + u32 解压长度 + LZF 流。测试里不引入压缩器：
// 字面量编码足以覆盖「字段优先」取值，回溯分支用下面手写的重复流覆盖。

QByteArray lzfLiteralRuns(const QByteArray& input)
{
  QByteArray out;
  int pos = 0;
  while (pos < input.size())
  {
    const int run = std::min(32, input.size() - pos);
    out.append(static_cast<char>(run - 1));
    out.append(input.mid(pos, run));
    pos += run;
  }
  return out;
}

/** @brief 把同一个 float 编码成「1 个字面量 + 若干回溯引用」，copies 需 >= 2。 */
QByteArray lzfRepeatFloat(float value, int copies)
{
  QByteArray out;
  out.append(static_cast<char>(3));  // 3+1 = 4 字节字面量
  out.append(reinterpret_cast<const char*>(&value), 4);

  int left = 4 * (copies - 1);
  while (left > 0)
  {
    const int chunk = std::min(264, left);  // 单次回溯最多复制 2+7+255 字节
    const int length = chunk - 2;
    if (length < 7)
    {
      out.append(static_cast<char>(length << 5));
    }
    else
    {
      out.append(static_cast<char>(7 << 5));
      out.append(static_cast<char>(length - 7));
    }
    out.append(static_cast<char>(3));  // 偏移低字节：回溯距离 4
    left -= chunk;
  }
  return out;
}

QByteArray pcdHeader(const QString& fields, const QString& sizes, const QString& types,
                     const QString& counts, int points)
{
  QByteArray header;
  header += "# .PCD v0.7\n";
  header += "VERSION 0.7\n";
  header += "FIELDS " + fields.toLatin1() + "\n";
  header += "SIZE " + sizes.toLatin1() + "\n";
  header += "TYPE " + types.toLatin1() + "\n";
  header += "COUNT " + counts.toLatin1() + "\n";
  header += QStringLiteral("WIDTH %1\nHEIGHT 1\nPOINTS %1\n").arg(points).toLatin1();
  header += "DATA binary_compressed\n";
  return header;
}

QByteArray wrapCompressed(const QByteArray& header, const QByteArray& payload, quint32 rawSize)
{
  QByteArray out = header;
  const quint32 compressedSize = static_cast<quint32>(payload.size());
  out.append(reinterpret_cast<const char*>(&compressedSize), 4);
  out.append(reinterpret_cast<const char*>(&rawSize), 4);
  out.append(payload);
  return out;
}

QString makePcdBinaryCompressed(const QTemporaryDir& dir)
{
  // 字段顺序故意让 intensity 打头：binary_compressed 是「字段优先」布局
  // （先全部点的 intensity，再全部 x……），按错顺序读会得到完全不同的数值。
  const int points = 3;
  const float rows[points][3] = {{1.0f, 2.0f, 3.0f}, {-4.0f, 5.5f, -6.0f}, {7.25f, 8.0f, 9.5f}};
  const float intensities[points] = {10.0f, 20.0f, 30.0f};

  QByteArray soa;
  const auto put = [&soa](float value) {
    soa.append(reinterpret_cast<const char*>(&value), 4);
  };
  for (float value : intensities) put(value);   // intensity 块
  for (const auto& row : rows) put(row[0]);     // x 块
  for (const auto& row : rows) put(row[1]);     // y 块
  for (const auto& row : rows) put(row[2]);     // z 块

  const QString path = dir.path() + QStringLiteral("/compressed.pcd");
  writeFile(path, wrapCompressed(pcdHeader("intensity x y z", "4 4 4 4", "F F F F", "1 1 1 1",
                                           points),
                                 lzfLiteralRuns(soa), static_cast<quint32>(soa.size())));
  return path;
}

QString makePcdBinaryCompressedBackref(const QTemporaryDir& dir)
{
  // 4 个点完全相同 (1,2,3)：每个字段块是 16 字节的重复数据，
  // 用"字面量 + 回溯引用"编码，覆盖 LZF 的复制分支。
  const int points = 4;
  QByteArray payload;
  payload += lzfRepeatFloat(1.0f, points);  // x 块
  payload += lzfRepeatFloat(2.0f, points);  // y 块
  payload += lzfRepeatFloat(3.0f, points);  // z 块

  const QString path = dir.path() + QStringLiteral("/backref.pcd");
  writeFile(path, wrapCompressed(pcdHeader("x y z", "4 4 4", "F F F", "1 1 1", points), payload,
                                 static_cast<quint32>(points * 3 * 4)));
  return path;
}

}  // namespace

TEST(PointCloud, LoadsAsciiPcd)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const auto result = ant_ui::view::loadPointCloudFile(makePcdAscii(dir));
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.format, QStringLiteral("pcd-ascii"));
  ASSERT_EQ(result.cloud.size(), 3u);
  EXPECT_FLOAT_EQ(result.cloud.points[1].x, 1.0f);
  EXPECT_FLOAT_EQ(result.cloud.points[1].y, 2.0f);
  EXPECT_FLOAT_EQ(result.cloud.points[1].z, 3.0f);
  EXPECT_FLOAT_EQ(result.cloud.points[1].intensity, 20.0f);
}

TEST(PointCloud, LoadsBinaryPcd)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const auto result = ant_ui::view::loadPointCloudFile(makePcdBinary(dir));
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.format, QStringLiteral("pcd-binary"));
  ASSERT_EQ(result.cloud.size(), 2u);
  EXPECT_FLOAT_EQ(result.cloud.points[0].z, 3.0f);
  EXPECT_FLOAT_EQ(result.cloud.points[1].x, -4.0f);
}

TEST(PointCloud, LoadsBinaryCompressedPcd)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const auto result = ant_ui::view::loadPointCloudFile(makePcdBinaryCompressed(dir));
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.format, QStringLiteral("pcd-binary-compressed"));
  ASSERT_EQ(result.cloud.size(), 3u);
  EXPECT_FLOAT_EQ(result.cloud.points[0].x, 1.0f);
  EXPECT_FLOAT_EQ(result.cloud.points[0].y, 2.0f);
  EXPECT_FLOAT_EQ(result.cloud.points[0].z, 3.0f);
  EXPECT_FLOAT_EQ(result.cloud.points[0].intensity, 10.0f);
  EXPECT_FLOAT_EQ(result.cloud.points[1].x, -4.0f);
  EXPECT_FLOAT_EQ(result.cloud.points[2].x, 7.25f);
  EXPECT_FLOAT_EQ(result.cloud.points[2].z, 9.5f);
  EXPECT_FLOAT_EQ(result.cloud.points[2].intensity, 30.0f);
}

TEST(PointCloud, LoadsBinaryCompressedWithBackReferences)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const auto result = ant_ui::view::loadPointCloudFile(makePcdBinaryCompressedBackref(dir));
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.format, QStringLiteral("pcd-binary-compressed"));
  ASSERT_EQ(result.cloud.size(), 4u);
  for (const auto& point : result.cloud.points)
  {
    EXPECT_FLOAT_EQ(point.x, 1.0f);
    EXPECT_FLOAT_EQ(point.y, 2.0f);
    EXPECT_FLOAT_EQ(point.z, 3.0f);
  }
}

TEST(PointCloud, LoadsAsciiPly)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const auto result = ant_ui::view::loadPointCloudFile(makePlyAscii(dir));
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.format, QStringLiteral("ply-ascii"));
  ASSERT_EQ(result.cloud.size(), 2u);
  EXPECT_FLOAT_EQ(result.cloud.points[1].x, 10.0f);
  EXPECT_FLOAT_EQ(result.cloud.points[1].z, 30.0f);
}

TEST(PointCloud, RejectsUnknownDataMode)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.path() + QStringLiteral("/unknown.pcd");
  QByteArray content;
  content += "FIELDS x y z\nSIZE 4 4 4\nTYPE F F F\nCOUNT 1 1 1\n";
  content += "WIDTH 1\nHEIGHT 1\nPOINTS 1\nDATA rdbuf\n";
  writeFile(path, content);

  const auto result = ant_ui::view::loadPointCloudFile(path);
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(result.error.contains(QStringLiteral("rdbuf")));
}

TEST(PointCloud, RejectsBinaryCompressedWithoutPayload)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.path() + QStringLiteral("/truncated.pcd");
  QByteArray content;
  content += "FIELDS x y z\nSIZE 4 4 4\nTYPE F F F\nCOUNT 1 1 1\n";
  content += "WIDTH 1\nHEIGHT 1\nPOINTS 1\nDATA binary_compressed\n";
  writeFile(path, content);

  const auto result = ant_ui::view::loadPointCloudFile(path);
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(result.error.contains(QStringLiteral("binary_compressed")));
}

TEST(PointCloud, RejectsUnknownExtension)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.path() + QStringLiteral("/cloud.xyz");
  writeFile(path, "0 0 0\n");

  const auto result = ant_ui::view::loadPointCloudFile(path);
  EXPECT_FALSE(result.ok);
  EXPECT_FALSE(result.error.isEmpty());
}

TEST(PointCloud, DecimateKeepsEveryNthPoint)
{
  PointCloud cloud;
  for (int i = 0; i < 10; ++i)
  {
    Point3f point;
    point.x = static_cast<float>(i);
    cloud.points.push_back(point);
  }

  EXPECT_EQ(ant_ui::view::decimate(cloud, 1).size(), 10u);

  const PointCloud third = ant_ui::view::decimate(cloud, 3);
  ASSERT_EQ(third.size(), 4u);  // 0,3,6,9
  EXPECT_FLOAT_EQ(third.points[1].x, 3.0f);

  const PointCloud fourth = ant_ui::view::decimate(cloud, 4);
  ASSERT_EQ(fourth.size(), 3u);  // 0,4,8
  EXPECT_FLOAT_EQ(fourth.points[2].x, 8.0f);
}

TEST(PointCloud, VoxelDownsampleMergesSameCell)
{
  PointCloud cloud;
  // 同一个 1 m 格子里的 3 个点 + 相邻格子的 1 个点
  const float coords[4][3] = {{0.1f, 0.1f, 0.0f}, {0.2f, 0.9f, 0.0f}, {0.9f, 0.1f, 0.0f},
                              {1.1f, 1.1f, 0.0f}};
  for (const auto& c : coords)
  {
    Point3f point;
    point.x = c[0];
    point.y = c[1];
    point.z = c[2];
    cloud.points.push_back(point);
  }

  const PointCloud result = ant_ui::view::voxelDownsample(cloud, 1.0);
  EXPECT_EQ(result.size(), 2u);
  // 保留的是每格第一个点（与工具抽稀语义一致，不做质心）
  EXPECT_FLOAT_EQ(result.points[0].x, 0.1f);
  EXPECT_FLOAT_EQ(result.points[1].x, 1.1f);
}

TEST(PointCloud, HeightFilterAndBounds)
{
  PointCloud cloud;
  for (int i = 0; i < 5; ++i)
  {
    Point3f point;
    point.x = static_cast<float>(i);
    point.y = static_cast<float>(-i);
    point.z = static_cast<float>(i) * 0.5f;
    cloud.points.push_back(point);
  }

  QVector3D low;
  QVector3D high;
  cloud.bounds(&low, &high);
  EXPECT_FLOAT_EQ(low.x(), 0.0f);
  EXPECT_FLOAT_EQ(high.x(), 4.0f);
  EXPECT_FLOAT_EQ(low.z(), 0.0f);
  EXPECT_FLOAT_EQ(high.z(), 2.0f);

  const PointCloud filtered = ant_ui::view::filterByHeight(cloud, 0.5, 1.5);
  EXPECT_EQ(filtered.size(), 3u);  // z = 0.5, 1.0, 1.5
}

TEST(PointCloud, EmptyCloudBoundsAreZero)
{
  const PointCloud cloud;
  QVector3D low(9.0f, 9.0f, 9.0f);
  QVector3D high(9.0f, 9.0f, 9.0f);
  cloud.bounds(&low, &high);
  EXPECT_FLOAT_EQ(low.x(), 0.0f);
  EXPECT_FLOAT_EQ(high.x(), 0.0f);
}

TEST(PointCloud, LoadsInlinePacketData)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = makePcdAscii(dir);
  QFile file(path);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  const QByteArray raw = file.readAll();

  // 协议 `content.mode=file` 走这条路径：不落盘，直接解析内存数据。
  const auto loaded = ant_ui::view::loadPointCloudData(raw, QStringLiteral("pcd"));
  ASSERT_TRUE(loaded.ok) << loaded.error.toStdString();
  EXPECT_FALSE(loaded.cloud.isEmpty());
  EXPECT_EQ(loaded.format, QStringLiteral("pcd-ascii"));

  // 格式为空时按文件头判断
  const auto guessed = ant_ui::view::loadPointCloudData(raw, QString());
  ASSERT_TRUE(guessed.ok) << guessed.error.toStdString();
  EXPECT_EQ(guessed.cloud.size(), loaded.cloud.size());

  // 损坏数据必须报错，而不是返回空点云当成"成功"
  const auto broken = ant_ui::view::loadPointCloudData(QByteArrayLiteral("not a point cloud"),
                                                      QStringLiteral("pcd"));
  EXPECT_FALSE(broken.ok);
  EXPECT_FALSE(broken.error.isEmpty());
}

TEST(PointCloud, InlineDataIsDownsampledAboveLimit)
{
  // 车体一帧可能 5 万点以上：超过上限时按体素降采样，而不是拒绝。
  QByteArray pcd =
      "VERSION .7\nFIELDS x y z\nSIZE 4 4 4\nTYPE F F F\nCOUNT 1 1 1\n"
      "WIDTH 1000\nHEIGHT 1\nPOINTS 1000\nDATA ascii\n";
  for (int i = 0; i < 1000; ++i)
  {
    // 铺在 1 m 见方的薄板上，体素能有效合并
    pcd += QByteArray::number(i % 100) + " " + QByteArray::number(i / 100) + " 0\n";
  }

  const auto loaded = ant_ui::view::loadPointCloudData(pcd, QStringLiteral("pcd"), 100);
  ASSERT_TRUE(loaded.ok) << loaded.error.toStdString();
  EXPECT_LE(loaded.cloud.size(), 100u) << "必须降到上限以内";
  EXPECT_GT(loaded.cloud.size(), 0u);
  EXPECT_TRUE(loaded.format.contains(QStringLiteral("voxel"))) << loaded.format.toStdString();
}

TEST(PointCloud, BuildsFromXyzArray)
{
  QJsonArray array;
  array.append(QJsonArray{1.0, 2.0, 3.0});
  array.append(QJsonArray{4.0, 5.0, 6.0, 9.0});  // 第 4 项是 intensity
  array.append(QJsonArray{7.0, 8.0});            // 缺 z → 计为跳过
  array.append(QJsonValue(42));                  // 非数组 → 跳过
  array.append(QJsonArray{"x", 1.0, 2.0});       // 非数值 → toDouble 得 0，仍接受

  int skipped = 0;
  const PointCloud cloud = ant_ui::view::loadPointCloudFromXyzArray(array, &skipped);
  EXPECT_EQ(cloud.size(), 3u);
  EXPECT_EQ(skipped, 2);
  EXPECT_FLOAT_EQ(cloud.points.at(0).x, 1.0f);
  EXPECT_FLOAT_EQ(cloud.points.at(1).intensity, 9.0f);
}

// ---------------------------------------------------------------- 按楼层挑选 --

namespace
{

PointCloud makeCloud(int count, float offset)
{
  PointCloud cloud;
  for (int i = 0; i < count; ++i)
  {
    cloud.points.push_back(Point3f{offset + static_cast<float>(i), offset, 0.0f, 0.0f});
  }
  return cloud;
}

}  // namespace

TEST(PointCloud, SelectForFloorPrefersExactFloor)
{
  QMap<int, PointCloud> byFloor;
  byFloor.insert(1, makeCloud(2, 0.0f));
  byFloor.insert(2, makeCloud(3, 10.0f));

  const auto first = ant_ui::view::selectPointCloudsForFloor(byFloor, nullptr, 1);
  ASSERT_NE(first.imported, nullptr);
  EXPECT_EQ(first.imported->size(), 2u);

  const auto second = ant_ui::view::selectPointCloudsForFloor(byFloor, nullptr, 2);
  ASSERT_NE(second.imported, nullptr);
  EXPECT_EQ(second.imported->size(), 3u);
}

TEST(PointCloud, SelectForFloorFallsBackToAllFloors)
{
  QMap<int, PointCloud> byFloor;
  byFloor.insert(ant_ui::view::kPointCloudAllFloors, makeCloud(4, 0.0f));

  // 本层没有数据 → 用"全部楼层"那一份；本层有数据时优先本层。
  const auto fallback = ant_ui::view::selectPointCloudsForFloor(byFloor, nullptr, 7);
  ASSERT_NE(fallback.imported, nullptr);
  EXPECT_EQ(fallback.imported->size(), 4u);

  byFloor.insert(7, makeCloud(2, 0.0f));
  const auto exact = ant_ui::view::selectPointCloudsForFloor(byFloor, nullptr, 7);
  ASSERT_NE(exact.imported, nullptr);
  EXPECT_EQ(exact.imported->size(), 2u);
}

TEST(PointCloud, SelectForFloorSkipsEmptyAndKeepsExternalOnEveryFloor)
{
  QMap<int, PointCloud> byFloor;
  byFloor.insert(1, PointCloud{});
  PointCloud emptyExternal;
  const auto empty =
      ant_ui::view::selectPointCloudsForFloor(byFloor, &emptyExternal, 1);
  EXPECT_EQ(empty.imported, nullptr) << "空点云不该被选中";
  EXPECT_EQ(empty.external, nullptr) << "空的外部点云也不该被选中";

  PointCloud external = makeCloud(5, 100.0f);
  for (int floor : {1, 2, 9})
  {
    const auto selection = ant_ui::view::selectPointCloudsForFloor(byFloor, &external, floor);
    ASSERT_NE(selection.external, nullptr) << "外部实时点云不分楼层";
    EXPECT_EQ(selection.external->size(), 5u);
  }
}

TEST(PointCloud, MergeKeepsOrderAndCount)
{
  const PointCloud first = makeCloud(2, 0.0f);
  const PointCloud second = makeCloud(3, 100.0f);
  const PointCloud merged = ant_ui::view::mergePointClouds(first, second);

  EXPECT_EQ(merged.size(), 5u);
  ASSERT_FALSE(merged.points.empty());
  EXPECT_FLOAT_EQ(merged.points.front().x, first.points.front().x);
  EXPECT_FLOAT_EQ(merged.points.back().x, second.points.back().x);
}

TEST(PointCloud, XyBoundsIgnoresZAndReportsInvalidWhenEmpty)
{
  PointCloud cloud;
  cloud.points.push_back(Point3f{1.0f, -2.0f, 9.0f, 0.0f});
  cloud.points.push_back(Point3f{-3.0f, 4.0f, -1.0f, 0.0f});
  cloud.points.push_back(Point3f{2.0f, 0.0f, 0.0f, 0.0f});

  const auto bounds = ant_ui::view::pointCloudXyBounds(cloud);
  ASSERT_TRUE(bounds.valid);
  EXPECT_DOUBLE_EQ(bounds.minX, -3.0);
  EXPECT_DOUBLE_EQ(bounds.maxX, 2.0);
  EXPECT_DOUBLE_EQ(bounds.minY, -2.0);
  EXPECT_DOUBLE_EQ(bounds.maxY, 4.0);

  EXPECT_FALSE(ant_ui::view::pointCloudXyBounds(PointCloud{}).valid);
}

TEST(PointCloud, XyGapIsZeroWhenOverlappingAndInfiniteWhenInvalid)
{
  using ant_ui::view::XyBounds;
  const XyBounds first{true, 0.0, 0.0, 10.0, 10.0};
  const XyBounds inside{true, 4.0, 4.0, 6.0, 6.0};
  const XyBounds apart{true, 13.0, 14.0, 20.0, 20.0};

  EXPECT_DOUBLE_EQ(ant_ui::view::xyGapMeters(first, inside), 0.0);
  EXPECT_DOUBLE_EQ(ant_ui::view::xyGapMeters(first, apart), 5.0) << "3-4-5 斜向距离";
  EXPECT_TRUE(std::isinf(ant_ui::view::xyGapMeters(first, XyBounds())));
}

TEST(PointCloud, MatchFloorFrameDetectsForeignCoordinateFrame)
{
  using ant_ui::view::matchPointCloudFloor;
  using ant_ui::view::XyBounds;

  // 现场形状：F1 在 y≈0、F-1 在 y≈+300、F10 在 y≈-197，点云在 F1 附近。
  QMap<int, XyBounds> floors;
  floors.insert(1, XyBounds{true, 22.0, -15.0, 36.0, 0.0});
  floors.insert(-1, XyBounds{true, -6.0, 292.0, 1.5, 303.0});
  floors.insert(10, XyBounds{true, 0.3, -199.3, 5.5, -196.7});
  const XyBounds cloud{true, -10.4, -35.5, 23.3, 24.6};

  const auto onF1 = matchPointCloudFloor(cloud, floors, 1, 5.0);
  EXPECT_TRUE(onF1.hasCurrentFloor);
  EXPECT_TRUE(onF1.sameAsCurrent);
  EXPECT_FALSE(onF1.bestIsOther);
  EXPECT_EQ(onF1.matchingFloors, QList<int>{1});

  const auto onF10 = matchPointCloudFloor(cloud, floors, 10, 5.0);
  EXPECT_TRUE(onF10.hasCurrentFloor);
  EXPECT_FALSE(onF10.sameAsCurrent);
  EXPECT_EQ(onF10.bestFloorNumber, 1);
  EXPECT_TRUE(onF10.bestIsOther) << "应提示更像 F1";
  EXPECT_GT(onF10.currentGapMeters, 100.0);

  const XyBounds far{true, 100.0, 100.0, 110.0, 110.0};
  const auto unmatched = matchPointCloudFloor(far, floors, 10, 5.0);
  EXPECT_FALSE(unmatched.sameAsCurrent);
  EXPECT_FALSE(unmatched.bestIsOther) << "都超出容差时不给单一结论";

  QMap<int, XyBounds> withoutF10 = floors;
  withoutF10.remove(10);
  const auto missing = matchPointCloudFloor(cloud, withoutF10, 10, 5.0);
  EXPECT_FALSE(missing.hasCurrentFloor);
  EXPECT_EQ(missing.bestFloorNumber, 1);
}

TEST(PointCloud, MatchFloorFrameKeepsAmbiguousFloorsInMatchingList)
{
  using ant_ui::view::matchPointCloudFloor;
  using ant_ui::view::XyBounds;

  QMap<int, XyBounds> floors;
  floors.insert(1, XyBounds{true, 0.0, 0.0, 10.0, 10.0});
  floors.insert(2, XyBounds{true, 5.0, 5.0, 15.0, 15.0});
  const auto match =
      matchPointCloudFloor(XyBounds{true, 4.0, 4.0, 6.0, 6.0}, floors, 2, 5.0);

  EXPECT_EQ(match.matchingFloors, (QList<int>{1, 2}));
  EXPECT_TRUE(match.sameAsCurrent);
}

TEST(PointCloud, AlignDisplayTransformCentersOnTargetBounds)
{
  using ant_ui::view::alignPointCloudToBounds;
  using ant_ui::view::XyBounds;

  const auto transform = alignPointCloudToBounds(
      XyBounds{true, 0.0, 0.0, 10.0, 4.0}, XyBounds{true, 90.0, 190.0, 110.0, 196.0});
  ASSERT_TRUE(transform.enabled);
  EXPECT_DOUBLE_EQ(transform.dx, 95.0);
  EXPECT_DOUBLE_EQ(transform.dy, 191.0);
  EXPECT_DOUBLE_EQ(transform.yawRad, 0.0);

  // 先绕原点转 90°，再把旋转后的中心 (-2,5) 移到 (100,193)：dx=102, dy=188。
  const auto rotated = alignPointCloudToBounds(
      XyBounds{true, 0.0, 0.0, 10.0, 4.0}, XyBounds{true, 90.0, 190.0, 110.0, 196.0},
      1.5707963267948966);
  ASSERT_TRUE(rotated.enabled);
  EXPECT_NEAR(rotated.dx, 102.0, 1e-9);
  EXPECT_NEAR(rotated.dy, 188.0, 1e-9);

  EXPECT_FALSE(alignPointCloudToBounds(XyBounds{}, XyBounds{true, 0, 0, 1, 1}).enabled);
  EXPECT_FALSE(alignPointCloudToBounds(XyBounds{true, 0, 0, 1, 1},
                                       XyBounds{true, 0, 0, 1, 1})
                   .enabled)
      << "已经中心重合时不应产生变换";
}

TEST(PointCloud, ApplyDisplayTransformTranslatesRotatesAndKeepsZ)
{
  using ant_ui::view::applyPointCloudDisplayTransform;
  using ant_ui::view::PointCloudDisplayTransform;

  PointCloud cloud;
  cloud.points.push_back(Point3f{0.0f, 0.0f, 1.5f, 7.0f});
  cloud.points.push_back(Point3f{10.0f, 0.0f, 2.5f, 8.0f});
  cloud.points.push_back(Point3f{10.0f, 4.0f, 3.5f, 9.0f});
  cloud.points.push_back(Point3f{0.0f, 4.0f, 4.5f, 10.0f});

  const auto translated = applyPointCloudDisplayTransform(
      cloud, PointCloudDisplayTransform{true, 100.0, -50.0, 0.0, 0.0});
  const auto translatedBounds = ant_ui::view::pointCloudXyBounds(translated);
  EXPECT_DOUBLE_EQ(translatedBounds.minX, 100.0);
  EXPECT_DOUBLE_EQ(translatedBounds.maxX, 110.0);
  EXPECT_DOUBLE_EQ(translatedBounds.minY, -50.0);
  EXPECT_DOUBLE_EQ(translatedBounds.maxY, -46.0);
  ASSERT_FALSE(translated.points.empty());
  EXPECT_FLOAT_EQ(translated.points.front().z, 1.5f);
  EXPECT_FLOAT_EQ(translated.points.front().intensity, 7.0f);

  // 绕坐标原点旋转 90°（与 map_transforms.yaml 一致）：
  // (0..10, 0..4) → x [-4,0]、y [0,10]。
  const auto rotated = applyPointCloudDisplayTransform(
      cloud, PointCloudDisplayTransform{true, 0.0, 0.0, 0.0, 1.5707963267948966});
  const auto rotatedBounds = ant_ui::view::pointCloudXyBounds(rotated);
  EXPECT_NEAR(rotatedBounds.minX, -4.0, 1e-4);
  EXPECT_NEAR(rotatedBounds.maxX, 0.0, 1e-4);
  EXPECT_NEAR(rotatedBounds.minY, 0.0, 1e-4);
  EXPECT_NEAR(rotatedBounds.maxY, 10.0, 1e-4);

  const auto lifted = applyPointCloudDisplayTransform(
      cloud, PointCloudDisplayTransform{true, 0.0, 0.0, 1.25, 0.0});
  EXPECT_NEAR(lifted.points.front().z, 2.75f, 1e-6f);

  const auto identity =
      applyPointCloudDisplayTransform(cloud, PointCloudDisplayTransform{});
  ASSERT_EQ(identity.size(), cloud.size());
  EXPECT_FLOAT_EQ(identity.points.back().x, cloud.points.back().x);
  EXPECT_FLOAT_EQ(identity.points.back().y, cloud.points.back().y);
}

int main(int argc, char** argv)
{
  ::testing::InitGoogleTest(&argc, argv);
  QCoreApplication app(argc, argv);
  return RUN_ALL_TESTS();
}
