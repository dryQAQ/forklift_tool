/**
 * @file vehicle_model_state_test.cpp
 * @brief 车体模型「记住/恢复」状态：QSettings 记录、缓存校验与目录规则
 */
#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>

#include "ant_ui/view/vehicle_model_state.h"

namespace
{

/** @brief 测试专用的独立配置：IniFormat + 临时目录，不碰真实注册表。 */
class TempSettings
{
public:
  explicit TempSettings(const QTemporaryDir& dir)
    : file_(dir.filePath(QStringLiteral("vehicle-model.ini")))
    , settings_(file_, QSettings::IniFormat)
  {
  }

  QSettings& get() { return settings_; }
  const QString& file() const { return file_; }

private:
  QString file_;
  QSettings settings_;
};

QString writeFile(const QTemporaryDir& dir, const QString& name, const QByteArray& content)
{
  const QString path = dir.filePath(name);
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly))
  {
    return QString();
  }
  file.write(content);
  file.close();
  return path;
}

}  // namespace

TEST(VehicleModelState, SaveLoadRoundTrip)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  TempSettings temp(dir);

  ant_ui::view::VehicleModelRecord record;
  record.remotePath = QStringLiteral("PARAM/叉车01.STL");
  record.localPath = QStringLiteral("C:/cache/vehicle-files/vehicle-abcdef.stl");
  record.displayName = QStringLiteral("叉车01.STL");
  ant_ui::view::saveVehicleModelRecord(temp.get(), record);

  // 用另一个 QSettings 实例重新读，确认真的落盘（而不是只改了内存）。
  QSettings reloaded(temp.file(), QSettings::IniFormat);
  const ant_ui::view::VehicleModelRecord loaded =
      ant_ui::view::loadVehicleModelRecord(reloaded);
  EXPECT_EQ(loaded.remotePath, record.remotePath);
  EXPECT_EQ(loaded.localPath, record.localPath);
  EXPECT_EQ(loaded.displayName, record.displayName);

  // 缓存被清理时的写法：只清 localPath，车体路径/文件名保留（重启后仍能提示去 PARAM）。
  record.localPath.clear();
  ant_ui::view::saveVehicleModelRecord(reloaded, record);
  QSettings afterClear(temp.file(), QSettings::IniFormat);
  const ant_ui::view::VehicleModelRecord clearedCache =
      ant_ui::view::loadVehicleModelRecord(afterClear);
  EXPECT_TRUE(clearedCache.localPath.isEmpty());
  EXPECT_EQ(clearedCache.remotePath, record.remotePath);
  EXPECT_EQ(clearedCache.displayName, record.displayName);

  ant_ui::view::clearVehicleModelRecord(reloaded);
  QSettings empty(temp.file(), QSettings::IniFormat);
  const ant_ui::view::VehicleModelRecord cleared =
      ant_ui::view::loadVehicleModelRecord(empty);
  EXPECT_TRUE(cleared.remotePath.isEmpty());
  EXPECT_TRUE(cleared.localPath.isEmpty());
  EXPECT_TRUE(cleared.displayName.isEmpty());
}

TEST(VehicleModelState, DisplayNameFallsBackToRemoteFileName)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  TempSettings temp(dir);
  temp.get().setValue(QStringLiteral("vehicleModel/remotePath"),
                      QStringLiteral("PARAM/叉车01.STL"));
  temp.get().sync();

  QSettings reloaded(temp.file(), QSettings::IniFormat);
  const ant_ui::view::VehicleModelRecord record =
      ant_ui::view::loadVehicleModelRecord(reloaded);
  EXPECT_EQ(record.remotePath, QStringLiteral("PARAM/叉车01.STL"));
  EXPECT_EQ(record.displayName, QStringLiteral("叉车01.STL"));
}

TEST(VehicleModelState, CacheUsability)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  const QString valid = writeFile(dir, QStringLiteral("model.stl"), QByteArrayLiteral("solid x"));
  ASSERT_FALSE(valid.isEmpty());
  EXPECT_TRUE(ant_ui::view::isUsableVehicleModelCache(valid));

  EXPECT_FALSE(ant_ui::view::isUsableVehicleModelCache(QString()));
  EXPECT_FALSE(ant_ui::view::isUsableVehicleModelCache(QStringLiteral("   ")));
  EXPECT_FALSE(ant_ui::view::isUsableVehicleModelCache(dir.filePath(QStringLiteral("missing.stl"))));
  EXPECT_FALSE(ant_ui::view::isUsableVehicleModelCache(dir.path()))
      << "目录不能被当成模型缓存";

  const QString empty = writeFile(dir, QStringLiteral("empty.stl"), QByteArray());
  ASSERT_FALSE(empty.isEmpty());
  EXPECT_FALSE(ant_ui::view::isUsableVehicleModelCache(empty));
}

TEST(VehicleModelState, InitialDirectoryRules)
{
  // 没记住过 → 车体统一布局的 PARAM。
  EXPECT_EQ(ant_ui::view::vehicleModelInitialDirectory(QString()), QStringLiteral("PARAM"));
  EXPECT_EQ(ant_ui::view::vehicleModelInitialDirectory(QStringLiteral("   ")),
            QStringLiteral("PARAM"));
  // 记住的正常目录原样使用。
  EXPECT_EQ(ant_ui::view::vehicleModelInitialDirectory(QStringLiteral("PARAM")),
            QStringLiteral("PARAM"));
  EXPECT_EQ(ant_ui::view::vehicleModelInitialDirectory(QStringLiteral(" MAPS/pointcloud_map ")),
            QStringLiteral("MAPS/pointcloud_map"));
  // 非法值一律回退 PARAM：绝对路径、反斜杠、越界、只有点。
  EXPECT_EQ(ant_ui::view::vehicleModelInitialDirectory(QStringLiteral("/PARAM")),
            QStringLiteral("PARAM"));
  EXPECT_EQ(ant_ui::view::vehicleModelInitialDirectory(QStringLiteral("a\\b")),
            QStringLiteral("PARAM"));
  EXPECT_EQ(ant_ui::view::vehicleModelInitialDirectory(QStringLiteral("..")),
            QStringLiteral("PARAM"));
  EXPECT_EQ(ant_ui::view::vehicleModelInitialDirectory(QStringLiteral("PARAM/../MAPS")),
            QStringLiteral("PARAM"));
  EXPECT_EQ(ant_ui::view::vehicleModelInitialDirectory(QStringLiteral(".")),
            QStringLiteral("PARAM"));
}

TEST(VehicleModelState, DirectoryOfRemotePath)
{
  EXPECT_EQ(ant_ui::view::vehicleModelDirectoryOf(QStringLiteral("PARAM/叉车01.STL")),
            QStringLiteral("PARAM"));
  EXPECT_EQ(ant_ui::view::vehicleModelDirectoryOf(QStringLiteral("PARAM/sub/叉车01.STL")),
            QStringLiteral("PARAM/sub"));
  EXPECT_EQ(ant_ui::view::vehicleModelDirectoryOf(QStringLiteral("叉车01.STL")), QString());
  EXPECT_EQ(ant_ui::view::vehicleModelDirectoryOf(QString()), QString());
  EXPECT_EQ(ant_ui::view::vehicleModelDirectoryOf(QStringLiteral("../叉车01.STL")), QString());
}
