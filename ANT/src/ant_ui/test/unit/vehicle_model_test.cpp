/**
 * @file vehicle_model_test.cpp
 * @brief N1：车体 STL 解析与变换（几何断言，不需要 GL）
 */
#include <gtest/gtest.h>

#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>

#include <cmath>
#include <cstring>

#include "ant_ui/view/stl_mesh.h"

namespace
{

QString sampleStl()
{
  return QStringLiteral(ANT_UI_TOOL_ROOT_DIR) + QStringLiteral("/models/叉车01.STL");
}

/** @brief 写一个最小 ASCII STL（两个三角形，单位毫米）。 */
QString writeAsciiStl(const QTemporaryDir& dir)
{
  const QString path = dir.filePath(QStringLiteral("sample.stl"));
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly))
  {
    return QString();
  }
  file.write(
      "solid sample\n"
      "  facet normal 0 0 1\n"
      "    outer loop\n"
      "      vertex 0 0 0\n"
      "      vertex 1000 0 0\n"
      "      vertex 0 1000 0\n"
      "    endloop\n"
      "  endfacet\n"
      "  facet normal 0 0 0\n"       // 零法向 → 必须按顶点重算
      "    outer loop\n"
      "      vertex 0 0 1000\n"
      "      vertex 0 1000 1000\n"
      "      vertex 1000 0 1000\n"
      "    endloop\n"
      "  endfacet\n"
      "endsolid sample\n");
  file.close();
  return path;
}

/** @brief 写一个二进制 STL，面数由参数决定。 */
QString writeBinaryStl(const QTemporaryDir& dir, quint32 faces)
{
  const QString path = dir.filePath(QStringLiteral("binary.stl"));
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly))
  {
    return QString();
  }
  QByteArray header(80, '\0');
  file.write(header);
  QByteArray count(4, '\0');
  const quint32 value = faces;
  std::memcpy(count.data(), &value, 4);
  file.write(count);
  for (quint32 i = 0; i < faces; ++i)
  {
    float record[12] = {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,
                        1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
    file.write(reinterpret_cast<const char*>(record), sizeof(record));
    QByteArray attr(2, '\0');
    file.write(attr);
  }
  file.close();
  return path;
}

}  // namespace

TEST(VehicleModel, LoadsProductionStl)
{
  const QString path = sampleStl();
  if (!QFile::exists(path))
  {
    GTEST_SKIP() << "样例模型不存在：" << path.toStdString();
  }

  const auto result = ant_ui::view::loadStlFile(path);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.format, QStringLiteral("stl-binary"));
  EXPECT_GT(result.mesh.triangleCount, 1000);

  // 生产模型是毫米：叉车约 1.6 × 0.9 × 1.9 m。这条断言能挡住"单位搞错"。
  const QVector3D size = result.mesh.size();
  EXPECT_NEAR(size.x() * ant_ui::view::kVehicleModelUnitScale, 1.64, 0.2);
  EXPECT_NEAR(size.y() * ant_ui::view::kVehicleModelUnitScale, 0.87, 0.2);
  EXPECT_NEAR(size.z() * ant_ui::view::kVehicleModelUnitScale, 1.90, 0.2);

  // 叉车01 的两根叉臂下方各有两只独立承重轮；base_link 锚点应取轮组中点，
  // 而不是整车包围盒中心（后者 x 偏到 519.67 mm 的车身侧）。
  ASSERT_TRUE(result.mesh.hasBaseLinkAnchor);
  EXPECT_NEAR(result.mesh.baseLinkAnchor.x(), 0.0f, 1.0f);
  EXPECT_NEAR(result.mesh.baseLinkAnchor.y(), 11.62f, 1.0f);

  // 顶点/索引数量一致，且法向不为零（零法向会被重算）。
  EXPECT_EQ(result.mesh.indices.size(), static_cast<size_t>(result.mesh.triangleCount * 3));
  EXPECT_FALSE(result.mesh.vertices.empty());
  bool anyNormal = false;
  for (size_t i = 3; i + 2 < result.mesh.vertices.size(); i += 6)
  {
    if (std::abs(result.mesh.vertices[i]) + std::abs(result.mesh.vertices[i + 1]) +
            std::abs(result.mesh.vertices[i + 2]) >
        1e-4f)
    {
      anyNormal = true;
      break;
    }
  }
  EXPECT_TRUE(anyNormal);
}

TEST(VehicleModel, LoadsAsciiAndRecomputesZeroNormal)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = writeAsciiStl(dir);
  ASSERT_FALSE(path.isEmpty());

  const auto result = ant_ui::view::loadStlFile(path);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.format, QStringLiteral("stl-ascii"));
  EXPECT_EQ(result.mesh.triangleCount, 2);

  // 第二个三角形的法向是 0，应按顶点重算为 (0,0,±1)。
  const float* last = &result.mesh.vertices[result.mesh.vertices.size() - 6];
  EXPECT_NEAR(std::abs(last[5]), 1.0f, 1e-3f) << "零法向必须按顶点重算";

  EXPECT_FLOAT_EQ(result.mesh.minCorner.z(), 0.0f);
  EXPECT_FLOAT_EQ(result.mesh.maxCorner.z(), 1000.0f);
}

TEST(VehicleModel, RejectsOverFaceLimit)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = writeBinaryStl(dir, 10);
  ASSERT_FALSE(path.isEmpty());

  const auto over = ant_ui::view::loadStlFile(path, 5);
  EXPECT_FALSE(over.ok);
  EXPECT_TRUE(over.error.contains(QStringLiteral("超过上限"))) << over.error.toStdString();

  const auto under = ant_ui::view::loadStlFile(path, 10);
  EXPECT_TRUE(under.ok) << under.error.toStdString();
  EXPECT_EQ(under.mesh.triangleCount, 10);
}

TEST(VehicleModel, MissingFileReportsChineseReason)
{
  const auto result = ant_ui::view::loadStlFile(QStringLiteral("/nonexistent/vehicle.STL"));
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(result.error.contains(QStringLiteral("不存在")));
}

TEST(VehicleModel, TransformMapsModelCenterToPoseAndMeters)
{
  // 构造 1000×1000×1000 mm 的盒体（中心 500,500,500；底面 z=0）。
  ant_ui::view::StlMesh mesh;
  mesh.minCorner = QVector3D(0.0f, 0.0f, 0.0f);
  mesh.maxCorner = QVector3D(1000.0f, 1000.0f, 1000.0f);

  ant_ui::view::VehicleModelAdjust adjust;  // 全默认：无偏移、scale=1
  const QMatrix4x4 identity =
      ant_ui::view::vehicleModelMatrix(mesh, adjust, 10.0, -5.0, 0.0);
  const QVector3D center = identity.map(mesh.center());
  EXPECT_NEAR(center.x(), 10.0f, 1e-4f) << "模型 XY 中心必须落在车体位姿上";
  EXPECT_NEAR(center.y(), -5.0f, 1e-4f);
  EXPECT_NEAR(center.z(), 0.5f, 1e-4f) << "1000 mm 高模型 ×0.001 后中心在 0.5 m";

  const QVector3D bottom = identity.map(QVector3D(500.0f, 500.0f, 0.0f));
  EXPECT_NEAR(bottom.z(), 0.0f, 1e-4f) << "底面必须贴 z=0";

  // 尺寸：1000 mm → 1 m
  const QVector3D cornerA = identity.map(mesh.minCorner);
  const QVector3D cornerB = identity.map(mesh.maxCorner);
  EXPECT_NEAR((cornerB - cornerA).length(), std::sqrt(3.0f), 1e-3f);
}

TEST(VehicleModel, TransformAlignsForkArmWheelMidpointToBaseLink)
{
  const QString path = sampleStl();
  if (!QFile::exists(path))
  {
    GTEST_SKIP() << "样例模型不存在：" << path.toStdString();
  }
  const auto result = ant_ui::view::loadStlFile(path);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  const ant_ui::view::StlMesh& mesh = result.mesh;
  ASSERT_TRUE(mesh.hasBaseLinkAnchor);

  ant_ui::view::VehicleModelAdjust adjust;
  const QMatrix4x4 matrix =
      ant_ui::view::vehicleModelMatrix(mesh, adjust, 10.0, -5.0, 0.0);
  // 用模型最低面高度映射锚点：Z 仍按底面贴地，不随锚点 Z 上移。
  const QVector3D anchor =
      matrix.map(QVector3D(mesh.baseLinkAnchor.x(), mesh.baseLinkAnchor.y(), mesh.minCorner.z()));
  EXPECT_NEAR(anchor.x(), 10.0f, 1e-3f) << "base_link 原点必须落在两叉臂轮中间";
  EXPECT_NEAR(anchor.y(), -5.0f, 1e-3f);
  EXPECT_NEAR(anchor.z(), 0.0f, 1e-3f) << "底面仍贴 z=0";

  const QVector3D boundsCenter = matrix.map(
      QVector3D(mesh.center().x(), mesh.center().y(), mesh.minCorner.z()));
  EXPECT_GT(std::abs(boundsCenter.x() - 10.0f), 0.4f)
      << "不得再把整车包围盒中心对齐 base_link";
}

TEST(VehicleModel, NonWheelMeshKeepsBoundsCenterFallback)
{
  const QString path = QStringLiteral(ANT_UI_TOOL_ROOT_DIR) +
                       QStringLiteral("/models/fork_gazebo.stl");
  if (!QFile::exists(path))
  {
    GTEST_SKIP() << "样例模型不存在：" << path.toStdString();
  }
  const auto result = ant_ui::view::loadStlFile(path);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_FALSE(result.mesh.hasBaseLinkAnchor) << "没有独立轮组时不应猜测锚点";
  EXPECT_EQ(result.mesh.anchor(), result.mesh.center());
}

TEST(VehicleModel, TransformAppliesAdjustmentsAndYaw)
{
  ant_ui::view::StlMesh mesh;
  mesh.minCorner = QVector3D(-500.0f, -500.0f, 0.0f);
  mesh.maxCorner = QVector3D(500.0f, 500.0f, 1000.0f);

  ant_ui::view::VehicleModelAdjust adjust;
  adjust.offsetX = 1.0;
  adjust.offsetY = 2.0;
  adjust.offsetZ = 0.3;
  adjust.scale = 2.0;          // 界面倍数 2 → 实际 2 mm/单位
  adjust.baseLinkScale = 1.5;  // 再乘 1.5

  // yaw = 90°：offset 在**车体坐标系**里，因此随车体一起旋转
  //   world offset = Rz(90°) · (1, 2, 0.3) = (-2, 1, 0.3)
  const QMatrix4x4 matrix = ant_ui::view::vehicleModelMatrix(mesh, adjust, 0.0, 0.0, M_PI / 2.0);
  const QVector3D center = matrix.map(mesh.center());
  EXPECT_NEAR(center.x(), -2.0f, 1e-3f) << "offset 是车体坐标系，需随 yaw 旋转";
  EXPECT_NEAR(center.y(), 1.0f, 1e-3f);
  // 只把底面抬到 z=0，不居中 Z：1000 mm 模型 ×0.003 = 3 m 高，中心在 1.5 m + offsetZ。
  EXPECT_NEAR(center.z(), 1.8f, 1e-3f);
  const QVector3D bottom = matrix.map(QVector3D(0.0f, 0.0f, 0.0f));
  EXPECT_NEAR(bottom.z(), 0.3f, 1e-3f) << "底面只抬到 offsetZ，不做 Z 居中";

  // 缩放倍数：0.001 × 2 × 1.5 = 0.003 → 1000 mm 的 X 尺寸变 3 m
  const QVector3D alongX = matrix.map(QVector3D(500.0f, 0.0f, 0.0f)) -
                           matrix.map(QVector3D(-500.0f, 0.0f, 0.0f));
  EXPECT_NEAR(alongX.length(), 3.0f, 1e-2f);
}

int main(int argc, char** argv)
{
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  QGuiApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
