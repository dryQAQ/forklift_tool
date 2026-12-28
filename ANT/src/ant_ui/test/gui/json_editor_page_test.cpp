/**
 * @file json_editor_page_test.cpp
 * @brief 部署工具页（工具编辑器原码）冒烟：打开 → 图元 → 保存 → 重载
 *
 * offscreen 运行：没有 GL 上下文时视图走降级路径，但数据/编辑/保存/图元
 * 发布链路仍然完整 —— 正好覆盖"渲染不可用不影响功能"这条要求。
 */
#include <gtest/gtest.h>

#include <QApplication>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <cstdio>
#include <functional>
#include <memory>

#include "ant_ui/tool/json_editor_page.h"
#include "ant_ui/tool/map_properties.h"
#include "ant_ui/tool/map_property_panel.h"
#include "ant_ui/tool/map_ruler_widget.h"
#include "ant_ui/tool/ndt_init_pose.h"
#include "ant_ui/tool/route_property_panel.h"
#include "ant_ui/tool/station_property_panel.h"
#include "ant_ui/tool/teleop_control_panel.h"
#include "ant_ui/teleop/teleop_types.h"
#include "ant_ui/ui/ant_input.h"
#include "ant_ui/ui/app_theme.h"
#include "ant_ui/ui/init_vehicle_pose_dialog.h"
#include "ant_ui/ui/shortcut_catalog.h"
#include "ant_ui/ui/vehicle_icon_adjust_popup.h"
#include "ant_ui/ui/vehicle_realtime_info_dialog.h"
#include "ant_ui/ui/shortcut_overview_dialog.h"
#include "ant_ui/view/camera.h"
#include "ant_ui/storage/config_store.h"
#include "ant_ui/storage/zip_archive.h"
#include "ant_ui/view/gl_map_view.h"
#include "ant_ui/view/marker_conversion.h"
#include "ant_ui/view/point_cloud_grid_export.h"
#include "ant_ui/view/ruler_ticks.h"
#include "ant_ui/view/text_layout.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <QAction>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QHeaderView>
#include <QGroupBox>
#include <QHash>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPair>
#include <QPointF>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QRectF>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSizeF>
#include <QSpinBox>
#include <QStringList>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextDocument>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVector>
#include <QWidget>

#include <QSet>
#include <QShortcut>

#include "forklift_nav_deploy/ui/editor_action_set.h"
#include "forklift_nav_deploy/ui/editor_log_widget.h"
#include "forklift_nav_deploy/ui/json_editor_widget.h"
#include "forklift_nav_deploy/ui/layout/editor_layout_manager.h"
#include "forklift_nav_deploy/ui/dialogs/editor_search_dialog.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"
#include "forklift_nav_deploy/ui/vehicle_model_selector.h"
#include "ant_ui/view/marker_sink.h"
#include "ant_ui/view/line_geometry.h"
#include "ant_ui/view/marker_store.h"
#include "ant_ui/view/marker_types.h"

#include "forklift_nav_deploy/json/json_map_document.h"
#include "forklift_nav_deploy/json/json_map_workspace.h"
#include "forklift_nav_deploy/json/json_types.h"
#include "forklift_nav_deploy/json/json_rviz_marker_builder.h"
#include "forklift_nav_deploy/utils/station_align.h"

#include "ant_ui/ui/vehicle_file_browser_dialog.h"
#include "ant_ui/view/point_cloud.h"
#include "ant_ui/storage/remote_fs.h"
#include "ant_ui/storage/remote_vehicle_fs.h"
#include "ant_ui/protocol/frame_queue.h"
#include "ant_ui/protocol/vehicle_client.h"
#include "ant_ui/protocol/vehicle_server.h"

#include "forklift_nav_deploy/bus/file_service.h"

#include "ant_ui/tool/vehicle_signal_config_io.h"
#include "ant_ui/tool/vehicle_perception_config_io.h"
#include "forklift_nav_deploy/ui/dialogs/signal_config_dialog.h"
#include "forklift_nav_deploy/ui/signal_config_validation.h"

#include <yaml-cpp/yaml.h>

#include "signal_config_fixtures.h"

#include <ros/marker_array_sink.h>
#include <visualization_msgs/MarkerArray.h>

#include <geometry_msgs/PoseStamped.h>
#include <ros/pose_sink.h>

namespace
{

QString sampleMapDirectory()
{
  // Windows 上 CMake 把含中文的样例地图路径写进 -D 宏后，命令行按 ANSI 解码会让
  // GCC 在宏展开时报「converting to execution character set: Illegal byte sequence」。
  // 这里改为从测试可执行文件所在目录逐级向上找样例目录；源文件里的中文按 UTF-8
  // 编译，不受命令行编码影响。也可用 ANT_UI_SAMPLE_JSON_MAP_DIR 显式覆盖。
  const QString fromEnv = qEnvironmentVariable("ANT_UI_SAMPLE_JSON_MAP_DIR");
  if (!fromEnv.isEmpty())
  {
    return fromEnv;
  }
  QDir dir(QCoreApplication::applicationDirPath());
  const QString relative = QStringLiteral("forklift_nav_deploy/schema/schema_v2/converted");
  for (;;)
  {
    const QString candidate = dir.filePath(relative);
    if (QDir(candidate).exists())
    {
      return candidate;
    }
    if (!dir.cdUp())
    {
      break;
    }
  }
  return QString();
}

bool copyJsonFiles(const QString& from, const QString& to)
{
  const QDir source(from);
  if (!source.exists())
  {
    return false;
  }
  QDir().mkpath(to);
  for (const QString& name : source.entryList({QStringLiteral("*.json")}, QDir::Files))
  {
    const QString target = QDir(to).filePath(name);
    QFile::remove(target);
    if (!QFile::copy(source.filePath(name), target))
    {
      return false;
    }
  }
  return true;
}

/** @brief 指定楼层站点的轴对齐包围盒（读取 nodes.json）。 */
QRectF nodeBoundsForFloor(const QString& directory, int floor)
{
  QFile file(QDir(directory).filePath(QStringLiteral("nodes.json")));
  if (!file.open(QIODevice::ReadOnly))
  {
    return QRectF();
  }
  const QJsonArray nodes =
      QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("nodes")).toArray();
  double minX = std::numeric_limits<double>::max();
  double minY = std::numeric_limits<double>::max();
  double maxX = std::numeric_limits<double>::lowest();
  double maxY = std::numeric_limits<double>::lowest();
  bool found = false;
  for (const QJsonValue& value : nodes)
  {
    const QJsonObject node = value.toObject();
    if (node.value(QStringLiteral("floor")).toInt(1) != floor)
    {
      continue;
    }
    const QJsonObject position = node.value(QStringLiteral("position")).toObject();
    minX = std::min(minX, position.value(QStringLiteral("x")).toDouble());
    minY = std::min(minY, position.value(QStringLiteral("y")).toDouble());
    maxX = std::max(maxX, position.value(QStringLiteral("x")).toDouble());
    maxY = std::max(maxY, position.value(QStringLiteral("y")).toDouble());
    found = true;
  }
  if (!found)
  {
    return QRectF();
  }
  return QRectF(QPointF(minX, minY), QPointF(maxX, maxY));
}

/** @brief 处理事件循环一段时间（Marker 发布走 50 ms 定时器）。 */
void pumpEvents(int milliseconds)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < milliseconds)
  {
    QApplication::processEvents();
    QThread::msleep(5);
  }
}

/** @brief 轮询等待条件成立（带超时），期间持续处理事件。 */
bool waitFor(const std::function<bool()>& predicate, int timeoutMs = 5000)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < timeoutMs)
  {
    if (predicate())
    {
      return true;
    }
    QApplication::processEvents();
    QThread::msleep(5);
  }
  return predicate();
}

QByteArray readFileBytes(const QString& path)
{
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

/** @brief 路线属性视图是带 1.3 倍行距的富文本；取出其可见纯文本做内容断言。 */
QString routePropertyPlainText(const QLabel* label)
{
  QTextDocument document;
  document.setHtml(label != nullptr ? label->text() : QString());
  return document.toPlainText();
}

/**
 * @brief 生成一份最小的 PNG 点云图 + pcd2grid 坐标 JSON。
 *
 * alpha=true 时是透明背景白色点图；false 时是白背景黑障碍（与现场 pcd2grid
 * 导出的 8 位灰度图一致）。固定 4×4、0.5 m/px、左下角 (-1,-2)，两个可见像素。
 */
bool writePngPointCloudFixture(const QString& directory, const QString& base, bool alpha,
                               QString* pngPath, QString* jsonPath)
{
  const int size = 4;
  QImage image(size, size, alpha ? QImage::Format_RGBA8888 : QImage::Format_Grayscale8);
  if (alpha)
  {
    image.fill(Qt::transparent);
    image.scanLine(1)[1 * 4 + 3] = 255;
    image.scanLine(2)[2 * 4 + 3] = 255;
  }
  else
  {
    image.fill(255);
    image.scanLine(1)[1] = 0;
    image.scanLine(2)[2] = 0;
  }
  const QString png = QDir(directory).filePath(base + QStringLiteral(".png"));
  if (!image.save(png, "PNG"))
  {
    return false;
  }

  QJsonObject metadata;
  metadata.insert(QStringLiteral("projection"),
                  QStringLiteral("XY; +X right, +Y up"));
  metadata.insert(QStringLiteral("width_px"), size);
  metadata.insert(QStringLiteral("height_px"), size);
  metadata.insert(QStringLiteral("resolution_m_per_pixel"), 0.5);
  metadata.insert(QStringLiteral("scale_pixels_per_meter"), 2.0);
  metadata.insert(QStringLiteral("size_m"), QJsonArray{2.0, 2.0});
  metadata.insert(QStringLiteral("origin_lower_left_xy_m"), QJsonArray{-1.0, -2.0});
  metadata.insert(QStringLiteral("bounds_world_xy_m"),
                  QJsonObject{{QStringLiteral("min"), QJsonArray{-1.0, -2.0}},
                              {QStringLiteral("max"), QJsonArray{1.0, 0.0}}});
  metadata.insert(QStringLiteral("image"), base + QStringLiteral(".png"));
  metadata.insert(QStringLiteral("colors"),
                  QJsonObject{{QStringLiteral("obstacle"), 0},
                              {QStringLiteral("background"), 255}});
  metadata.insert(QStringLiteral("occupied_pixels"), 2);
  metadata.insert(QStringLiteral("schema_version"), 1);
  const QString json = QDir(directory).filePath(base + QStringLiteral(".json"));
  QFile file(json);
  if (!file.open(QIODevice::WriteOnly) ||
      file.write(QJsonDocument(metadata).toJson(QJsonDocument::Indented)) <= 0 ||
      !file.flush())
  {
    return false;
  }
  file.close();
  if (pngPath != nullptr) *pngPath = png;
  if (jsonPath != nullptr) *jsonPath = json;
  return true;
}

/**
 * @brief 生成与「pcd转png」同格式的自包含 PNG（内嵌世界矩形 + 画布配色）。
 *
 * 4×4、0.5 m/px、左下角 (-1,-2)，白底上两个黑色点；只写 PNG，不写 JSON。
 */
bool writePcdToPngFixture(const QString& directory, const QString& base, QString* pngPath)
{
  const int size = 4;
  QImage image(size, size, QImage::Format_RGB32);
  image.fill(Qt::white);
  image.setPixel(1, 1, qRgb(0, 0, 0));
  image.setPixel(2, 2, qRgb(0, 0, 0));
  const QString png = QDir(directory).filePath(base + QStringLiteral(".png"));
  if (!ant_ui::view::savePointCloudPngWithWorldRect(
          image, QRectF(-1.0, -2.0, 2.0, 2.0), QColor(Qt::white), QColor(Qt::black), png,
          nullptr))
  {
    return false;
  }
  if (pngPath != nullptr) *pngPath = png;
  return true;
}

int countOpaquePixels(const QImage& image)
{
  if (image.isNull() || image.format() != QImage::Format_RGBA8888)
  {
    return -1;
  }
  int count = 0;
  for (int y = 0; y < image.height(); ++y)
  {
    const unsigned char* line = image.constScanLine(y);
    for (int x = 0; x < image.width(); ++x)
    {
      if (line[x * 4 + 3] != 0) ++count;
    }
  }
  return count;
}

int countRgbPixels(const QImage& image, const QColor& color)
{
  if (image.isNull() || !color.isValid())
  {
    return -1;
  }
  const QImage rgb = image.convertToFormat(QImage::Format_RGB32);
  const QRgb expected = qRgb(color.red(), color.green(), color.blue());
  int count = 0;
  for (int y = 0; y < rgb.height(); ++y)
  {
    const QRgb* line = reinterpret_cast<const QRgb*>(rgb.constScanLine(y));
    for (int x = 0; x < rgb.width(); ++x)
    {
      if (line[x] == expected) ++count;
    }
  }
  return count;
}

/** @brief 写一个只有 x/y/z 的极简 ASCII PCD，点数可控，便于验证“第一个 PCD”。 */
bool writeTestPcd(const QString& path, int pointCount)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly))
  {
    return false;
  }
  QByteArray data = "# .PCD v0.7\n"
                    "VERSION 0.7\n"
                    "FIELDS x y z\n"
                    "SIZE 4 4 4\n"
                    "TYPE F F F\n"
                    "COUNT 1 1 1\n"
                    "WIDTH ";
  data += QByteArray::number(pointCount);
  data += "\nHEIGHT 1\nPOINTS ";
  data += QByteArray::number(pointCount);
  data += "\nDATA ascii\n";
  for (int i = 0; i < pointCount; ++i)
  {
    data += QByteArray::number(i);
    data += " 0 0\n";
  }
  return file.write(data) == data.size();
}

/**
 * @brief 测试期间临时把点云抽稀系数设为指定值，析构自动恢复。
 *
 * 自动加载的“第一个 PCD”用显示点数来断言，抽稀系数必须稳定为 1；
 * 用 RAII 保证 ASSERT 提前返回时也不会污染后续用例。
 */
class ScopedPointCloudDecimation
{
public:
  explicit ScopedPointCloudDecimation(const QString& value)
      : previous_(ant_ui::view::ConfigStore::value(QStringLiteral("pointcloud_decimation"),
                                                   QStringLiteral("5")))
  {
    ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"), value);
  }
  ~ScopedPointCloudDecimation()
  {
    ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"), previous_);
  }

  ScopedPointCloudDecimation(const ScopedPointCloudDecimation&) = delete;
  ScopedPointCloudDecimation& operator=(const ScopedPointCloudDecimation&) = delete;

private:
  QString previous_;
};

/** @brief 临时覆盖 teleop 速度/泵速配置，析构恢复，避免污染后续 GUI 用例。 */
class ScopedTeleopSpeedConfig
{
public:
  explicit ScopedTeleopSpeedConfig(const QString& maxLinearKmh,
                                   const QString& liftPercent = QStringLiteral("50"),
                                   const QString& tiltPercent = QStringLiteral("50"))
      : previousLinear_(ant_ui::view::ConfigStore::value(
            QStringLiteral("max_linear_speed_kmh"), QStringLiteral("1.8"))),
        previousLift_(ant_ui::view::ConfigStore::value(
            QStringLiteral("lift_speed_percent"), QStringLiteral("50"))),
        previousTilt_(ant_ui::view::ConfigStore::value(
            QStringLiteral("tilt_speed_percent"), QStringLiteral("50")))
  {
    ant_ui::view::ConfigStore::setValue(QStringLiteral("max_linear_speed_kmh"), maxLinearKmh);
    ant_ui::view::ConfigStore::setValue(QStringLiteral("lift_speed_percent"), liftPercent);
    ant_ui::view::ConfigStore::setValue(QStringLiteral("tilt_speed_percent"), tiltPercent);
  }
  ~ScopedTeleopSpeedConfig()
  {
    ant_ui::view::ConfigStore::setValue(QStringLiteral("max_linear_speed_kmh"), previousLinear_);
    ant_ui::view::ConfigStore::setValue(QStringLiteral("lift_speed_percent"), previousLift_);
    ant_ui::view::ConfigStore::setValue(QStringLiteral("tilt_speed_percent"), previousTilt_);
  }

  ScopedTeleopSpeedConfig(const ScopedTeleopSpeedConfig&) = delete;
  ScopedTeleopSpeedConfig& operator=(const ScopedTeleopSpeedConfig&) = delete;

private:
  QString previousLinear_;
  QString previousLift_;
  QString previousTilt_;
};

/** @brief 临时覆盖 teleop 内部硬上限配置，析构恢复，避免污染后续 GUI 用例。 */
class ScopedTeleopHardMaxConfig
{
public:
  explicit ScopedTeleopHardMaxConfig(const QString& hardMaxKmh)
      : previous_(ant_ui::view::ConfigStore::value(
            QStringLiteral("hard_max_linear_speed_kmh"), QStringLiteral("6.5")))
  {
    ant_ui::view::ConfigStore::setValue(QStringLiteral("hard_max_linear_speed_kmh"),
                                        hardMaxKmh);
  }
  ~ScopedTeleopHardMaxConfig()
  {
    ant_ui::view::ConfigStore::setValue(QStringLiteral("hard_max_linear_speed_kmh"),
                                        previous_);
  }

  ScopedTeleopHardMaxConfig(const ScopedTeleopHardMaxConfig&) = delete;
  ScopedTeleopHardMaxConfig& operator=(const ScopedTeleopHardMaxConfig&) = delete;

private:
  QString previous_;
};

/**
 * @brief 进程内假网关：VehicleServer 收 fs 帧，交给工具现成的 FileService 处理。
 *
 * 这样不用连真实车体，也能覆盖「Ctrl+S 回写」「切换车体文件」「另存为切目录」
 * 的完整客户端链路（RemoteVehicleFs → 协议 → 沙箱/分块/冲突/备份）。
 */
class InProcessVehicleGateway
{
public:
  ~InProcessVehicleGateway() { stop(); }

  bool start(const QString& root, QString* error)
  {
    service_ = std::make_unique<forklift_nav::bus::FileService>(root);
    QObject::connect(
        &server_, &ant_ui::protocol::VehicleServer::frameReceived, &server_,
        [this](int connectionId, const QByteArray&, const QByteArray& body, quint16, int) {
          const QJsonDocument request = QJsonDocument::fromJson(body);
          if (!request.isObject())
          {
            return;
          }
          const QJsonObject envelope = request.object();
          if (envelope.value(QStringLiteral("op")).toString() != QStringLiteral("fs"))
          {
            return;
          }
          const QJsonObject content =
              service_->handle(envelope.value(QStringLiteral("content")).toObject());
          QJsonObject response;
          response.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/fs"));
          response.insert(QStringLiteral("op"), QStringLiteral("fs"));
          response.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/FsResponse"));
          response.insert(QStringLiteral("content"), content);
          QString sendError;
          server_.sendTo(connectionId,
                         QJsonDocument(response).toJson(QJsonDocument::Compact), 0,
                         &sendError);

          // 生产路径：收帧由 FrameQueue 接管，fs 响应经 FrameDispatcher 解码后
          // 投递到 RemoteVehicleFs，不再走 VehicleClient::frameReceived。
          if (decodedSink_)
          {
            const QByteArray binary =
                QByteArray::fromBase64(content.value(QStringLiteral("data")).toString().toLatin1());
            QJsonObject stripped = content;
            stripped.remove(QStringLiteral("data"));
            if (responseDelayMs_ > 0)
            {
              QTimer::singleShot(responseDelayMs_, &server_,
                                 [sink = decodedSink_, stripped, binary]() {
                                   sink(stripped, binary);
                                 });
            }
            else
            {
              decodedSink_(stripped, binary);
            }
          }
        });

    for (quint16 port = 19310; port < 19345; ++port)
    {
      QString startError;
      if (server_.start(QStringLiteral("127.0.0.1"), port, &startError))
      {
        port_ = port;
        break;
      }
    }
    if (port_ == 0)
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("没有可用的测试端口");
      }
      return false;
    }
    if (!client_.connectTo(QStringLiteral("127.0.0.1"), port_, error))
    {
      return false;
    }
    if (!waitFor([this]() { return client_.connected(); }, 5000))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("测试客户端未连接");
      }
      return false;
    }
    return true;
  }

  void stop()
  {
    client_.disconnectFromPeer();
    server_.stop();
    service_.reset();
  }

  ant_ui::protocol::VehicleClient* client() { return &client_; }

  /**
   * @brief 模拟生产非阻塞管线：收帧进 FrameQueue（不再 emit frameReceived），
   *        fs 响应改由 FrameDispatcher/宿主解码后调用 deliverDecodedResponse。
   */
  void enableDecodedResponsePipeline(ant_ui::view::RemoteVehicleFs* fs, int delayMs = 0)
  {
    client_.setInboundQueue(std::make_shared<ant_ui::protocol::FrameQueue>());
    responseDelayMs_ = delayMs;
    decodedSink_ = [fs](const QJsonObject& content, const QByteArray& binary) {
      if (fs != nullptr)
      {
        fs->deliverDecodedResponse(content, binary);
      }
    };
  }

private:
  ant_ui::protocol::VehicleServer server_;
  ant_ui::protocol::VehicleClient client_;
  std::unique_ptr<forklift_nav::bus::FileService> service_;
  std::function<void(const QJsonObject&, const QByteArray&)> decodedSink_;
  int responseDelayMs_{0};
  quint16 port_{0};
};

}  // namespace

// ============================================================================
// 需求 4/5 的测试注入：导入与保存每次都要先问「车体 / 本机」和文件名。
//
// 旧用例只想验证“内容/状态/落盘”，不想真的弹窗口；这里统一装选择器，
// 由用例决定“存到哪个 zip / 从哪个路径导入 / 直接取消”。真实对话框交互
// 由 VehicleFileBrowser / 各对话框自己的用例覆盖。
// ============================================================================
namespace
{

using PageScope = ant_ui::tool::JsonEditorPage::FileScope;
using MapSaveRequest = ant_ui::tool::JsonEditorPage::MapArchiveSaveRequest;
using MapImportRequest = ant_ui::tool::JsonEditorPage::MapImportRequest;

/** @brief 临时改一个配置值，析构恢复（避免污染后续 GUI 用例）。 */
class ScopedConfigValue
{
public:
  ScopedConfigValue(const QString& key, const QString& value)
      : key_(key)
      , hadPrevious_(ant_ui::view::ConfigStore::snapshot().contains(key))
      , previous_(ant_ui::view::ConfigStore::value(key))
  {
    ant_ui::view::ConfigStore::setValue(key_, value);
  }
  ~ScopedConfigValue()
  {
    if (hadPrevious_)
    {
      ant_ui::view::ConfigStore::setValue(key_, previous_);
    }
    else
    {
      // 原来不存在：删掉而不是留下一个空串/测试值，保证后续用例看到真正的默认值。
      ant_ui::view::ConfigStore::removeValue(key_);
    }
  }

  ScopedConfigValue(const ScopedConfigValue&) = delete;
  ScopedConfigValue& operator=(const ScopedConfigValue&) = delete;

private:
  QString key_;
  bool hadPrevious_{false};
  QString previous_;
};

/** @brief 给页面装“本机保存”选择器：保存到 path 指向的 .zip（不弹窗口）。 */
void useLocalSaveTarget(ant_ui::tool::JsonEditorPage& page, const QString& zipPath)
{
  page.setMapArchiveSaveChooser([zipPath](const MapSaveRequest& initial, MapSaveRequest* out) {
    *out = initial;
    out->location = PageScope::Local;
    out->localPath = zipPath;
    return true;
  });
}

/** @brief 保存选择器：车体，写到 remoteDirectory/archiveName（zip）。 */
void useVehicleSaveTarget(ant_ui::tool::JsonEditorPage& page, const QString& remoteDirectory,
                          const QString& archiveName)
{
  page.setMapArchiveSaveChooser([remoteDirectory, archiveName](const MapSaveRequest& initial,
                                                               MapSaveRequest* out) {
    *out = initial;
    out->location = PageScope::Vehicle;
    out->remoteDirectory = remoteDirectory;
    out->archiveName = archiveName;
    return true;
  });
}

/** @brief 保存选择器：用户取消（不写盘、保持 dirty）。 */
void useCancelledSaveTarget(ant_ui::tool::JsonEditorPage& page)
{
  page.setMapArchiveSaveChooser([](const MapSaveRequest&, MapSaveRequest*) { return false; });
}

/** @brief 导入选择器：本机目录 / 本机 zip / 车体目录 / 车体 zip。 */
void useImportTarget(ant_ui::tool::JsonEditorPage& page, PageScope location, bool archive,
                     const QString& localPath, const QString& remotePath)
{
  page.setMapImportChooser([location, archive, localPath,
                            remotePath](const MapImportRequest& initial, MapImportRequest* out) {
    *out = initial;
    out->location = location;
    out->archive = archive;
    out->localPath = localPath;
    out->remotePath = remotePath;
    return true;
  });
}

/** @brief 导入选择器：用户取消。 */
void useCancelledImportTarget(ant_ui::tool::JsonEditorPage& page)
{
  page.setMapImportChooser([](const MapImportRequest&, MapImportRequest*) { return false; });
}

/** @brief 导入位置选择器：固定返回 location（点云导入只有位置没有路径）。 */
void useImportLocation(ant_ui::tool::JsonEditorPage& page, PageScope location)
{
  page.setFileLocationChooser([location](PageScope, PageScope* chosen) {
    *chosen = location;
    return true;
  });
}

/** @brief 导入位置选择器：用户取消。 */
void useCancelledImportLocation(ant_ui::tool::JsonEditorPage& page)
{
  page.setFileLocationChooser([](PageScope, PageScope*) { return false; });
}

}  // namespace

TEST(JsonEditorPage, OpensSampleMap)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  ant_ui::tool::JsonEditorPage page;
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();

  EXPECT_GT(page.nodeCount(), 0);
  pumpEvents(300);
  EXPECT_GT(page.markerCount(), 0) << "打开后应通过工具发布器送来图元（不依赖 GL）";
}

TEST(JsonEditorPage, ImportMapFitsAndCentersCanvas)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(view, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);

  // 直接走工具的加载路径（顶部「导入地图」action 也走这里），
  // 不经过页面的 openDirectory()，以覆盖当前缺陷。
  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);

  const int floor = layoutManager->floorCombo()->currentData().toInt();
  const QRectF bounds = nodeBoundsForFloor(sample, floor);
  ASSERT_FALSE(bounds.isNull()) << "样例楼层没有站点";
  EXPECT_NEAR(view->camera().center().x(), bounds.center().x(), 0.01);
  EXPECT_NEAR(view->camera().center().y(), bounds.center().y(), 0.01);
  const QRectF visible = view->camera().visibleWorldRect();
  EXPECT_TRUE(visible.contains(bounds)) << "导入后地图应完整落在可视区内";

  // 切楼层同样应重新居中和适应（本次把取景逻辑收敛到工具里）。
  auto* combo = layoutManager->floorCombo();
  if (combo->count() > 1)
  {
    combo->setCurrentIndex((combo->currentIndex() + 1) % combo->count());
    pumpEvents(150);
    const int switchedFloor = combo->currentData().toInt();
    const QRectF switchedBounds = nodeBoundsForFloor(sample, switchedFloor);
    ASSERT_FALSE(switchedBounds.isNull());
    EXPECT_NEAR(view->camera().center().x(), switchedBounds.center().x(), 0.01);
    EXPECT_NEAR(view->camera().center().y(), switchedBounds.center().y(), 0.01);
  }
}

TEST(JsonEditorPage, FitViewActionCentersOnMapNotPointCloud)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(view, nullptr);
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);

  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(200);

  const int floor = layoutManager->floorCombo()->currentData().toInt();
  const QRectF bounds = nodeBoundsForFloor(sample, floor);
  ASSERT_FALSE(bounds.isNull()) << "样例楼层没有站点";

  // 远端导入点云会把相机吸到点云中心；「定位车体」随后必须把视角拉回地图。
  ant_ui::view::PointCloud cloud;
  cloud.points.push_back(ant_ui::view::Point3f{
      static_cast<float>(bounds.center().x() + 5000.0),
      static_cast<float>(bounds.center().y() + 5000.0), 0.0f, 0.0f});
  cloud.points.push_back(ant_ui::view::Point3f{
      static_cast<float>(bounds.center().x() + 5002.0),
      static_cast<float>(bounds.center().y() + 5002.0), 0.0f, 0.0f});
  canvas->setImportedPointCloud(cloud);
  pumpEvents(100);
  EXPECT_GT(std::abs(view->camera().center().x() - bounds.center().x()), 1000.0)
      << "点云导入后相机应先偏离地图中心";

  auto* fitViewAction = page.findChild<QAction*>(QStringLiteral("fitViewAction"));
  ASSERT_NE(fitViewAction, nullptr) << "缺少「定位车体」action";
  // 手动「定位车体」要求已连接车体；无位姿时也只在已连接后才回退到地图取景。
  page.setVehicleLinkState(true, QStringLiteral("192.168.1.100:9100"));
  fitViewAction->trigger();
  pumpEvents(100);

  EXPECT_NEAR(view->camera().center().x(), bounds.center().x(), 0.01)
      << "无位姿时定位车体应以地图为中心";
  EXPECT_NEAR(view->camera().center().y(), bounds.center().y(), 0.01);
  EXPECT_TRUE(view->camera().visibleWorldRect().contains(bounds))
      << "定位车体后整张当前楼层地图应可见";
}

TEST(JsonEditorPage, FitViewActionCentersOnVehiclePose)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(150);

  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  pumpEvents(200);

  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  auto* fitViewAction = page.findChild<QAction*>(QStringLiteral("fitViewAction"));
  ASSERT_NE(view, nullptr);
  ASSERT_NE(fitViewAction, nullptr) << "缺少「定位车体」action";

  const double vehicleX = 1234.5;
  const double vehicleY = -987.0;
  page.setVehicleLinkState(true, QStringLiteral("192.168.1.100:9100"));
  page.setVehiclePose(vehicleX, vehicleY, 0.4);

  QString statusText;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&statusText](const QString& text) { statusText = text; });
  fitViewAction->trigger();
  pumpEvents(100);

  EXPECT_NEAR(view->camera().center().x(), vehicleX, 0.01)
      << "有位姿时定位车体应以车体位置为中心";
  EXPECT_NEAR(view->camera().center().y(), vehicleY, 0.01);
  const QRectF visible = view->camera().visibleWorldRect();
  EXPECT_TRUE(visible.contains(QPointF(vehicleX, vehicleY)));
  EXPECT_LT(visible.width(), 60.0) << "应放大到车体附近，而不是整张地图";
  EXPECT_TRUE(statusText.contains(QStringLiteral("车体"))) << statusText.toStdString();
}

TEST(JsonEditorPage, FitViewActionPromptsWhenVehicleDisconnected)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(150);

  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  pumpEvents(200);

  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  auto* fitViewAction = page.findChild<QAction*>(QStringLiteral("fitViewAction"));
  ASSERT_NE(view, nullptr);
  ASSERT_NE(fitViewAction, nullptr);
  ASSERT_TRUE(fitViewAction->isEnabled()) << "未连接也要允许点击，才能弹出连接提示";
  EXPECT_TRUE(fitViewAction->toolTip().contains(QStringLiteral("未连接车体")))
      << fitViewAction->toolTip().toStdString();

  const double vehicleX = 1234.5;
  const double vehicleY = -987.0;
  page.setVehiclePose(vehicleX, vehicleY, 0.4);
  pumpEvents(30);
  const double beforeX = view->camera().center().x();
  const double beforeY = view->camera().center().y();
  ASSERT_GT(std::abs(beforeX - vehicleX), 100.0) << "测试前相机不应已在车体处";

  int promptRequests = 0;
  QString statusText;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::vehicleConnectionPromptRequested,
                   &page, [&promptRequests]() { ++promptRequests; });
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&statusText](const QString& text) { statusText = text; });

  fitViewAction->trigger();
  pumpEvents(80);

  EXPECT_EQ(promptRequests, 1) << "未连接车体时点击定位车体必须弹出连接提示";
  EXPECT_TRUE(statusText.contains(QStringLiteral("未连接车体"))) << statusText.toStdString();
  EXPECT_TRUE(statusText.contains(QStringLiteral("定位车体"))) << statusText.toStdString();
  EXPECT_NEAR(view->camera().center().x(), beforeX, 0.01)
      << "提示连接时不得把相机移到车体或地图";
  EXPECT_NEAR(view->camera().center().y(), beforeY, 0.01);

  page.setVehicleLinkState(true, QStringLiteral("192.168.1.100:9100"));
  pumpEvents(30);
  EXPECT_FALSE(fitViewAction->toolTip().contains(QStringLiteral("未连接车体")))
      << fitViewAction->toolTip().toStdString();
  fitViewAction->trigger();
  pumpEvents(80);

  EXPECT_EQ(promptRequests, 1) << "连接后点击定位车体不应再弹连接提示";
  EXPECT_NEAR(view->camera().center().x(), vehicleX, 0.01)
      << "连接后有车体位姿时定位车体应正常聚焦车体";
  EXPECT_NEAR(view->camera().center().y(), vehicleY, 0.01);
  EXPECT_TRUE(statusText.contains(QStringLiteral("以车体位置为中心"))) << statusText.toStdString();
}

TEST(JsonEditorPage, FitViewActionCentersOnVehiclePoseWithoutMap)
{
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(150);

  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  auto* fitViewAction = page.findChild<QAction*>(QStringLiteral("fitViewAction"));
  ASSERT_NE(view, nullptr);
  ASSERT_NE(fitViewAction, nullptr);

  page.setVehicleLinkState(true, QStringLiteral("192.168.1.100:9100"));
  page.setVehiclePose(-321.0, 456.0, 0.0);

  QString statusText;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&statusText](const QString& text) { statusText = text; });
  fitViewAction->trigger();
  pumpEvents(100);

  EXPECT_NEAR(view->camera().center().x(), -321.0, 0.01);
  EXPECT_NEAR(view->camera().center().y(), 456.0, 0.01);
  EXPECT_TRUE(statusText.contains(QStringLiteral("车体"))) << statusText.toStdString();
  EXPECT_FALSE(statusText.contains(QStringLiteral("尚未打开地图")));
}

TEST(JsonEditorPage, ToolMapLoadFitsToVehiclePoseWhenPoseValid)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(view, nullptr);

  const double vehicleX = -777.0;
  const double vehicleY = 888.0;
  page.setVehiclePose(vehicleX, vehicleY, 0.0);

  // 工具侧栏「导入地图」走这条路径（不经页面 openDirectory）：
  // 工具先按地图取景，页面收到 mapDirectoryChanged 后应补一次车体优先取景。
  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(250);

  EXPECT_NEAR(view->camera().center().x(), vehicleX, 0.01)
      << "工具自己打开地图后也应优先取景车体";
  EXPECT_NEAR(view->camera().center().y(), vehicleY, 0.01);
}

TEST(JsonEditorPage, FloorSwitchFitsToVehiclePoseWhenPoseValid)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(150);

  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  pumpEvents(200);

  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(view, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  auto* combo = layoutManager->floorCombo();
  if (combo->count() < 2)
  {
    GTEST_SKIP() << "样例地图只有一个楼层，无法覆盖切楼层取景";
  }

  const double vehicleX = 4321.0;
  const double vehicleY = -1234.0;
  page.setVehiclePose(vehicleX, vehicleY, 0.0);

  combo->setCurrentIndex((combo->currentIndex() + 1) % combo->count());
  pumpEvents(200);

  EXPECT_NEAR(view->camera().center().x(), vehicleX, 0.01)
      << "切楼层后工具会先按地图取景，页面应补回车体优先取景";
  EXPECT_NEAR(view->camera().center().y(), vehicleY, 0.01);
}

TEST(JsonEditorPage, EditAndSaveRoundTrip)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  const int nodesBefore = [&]() {
    ant_ui::tool::JsonEditorPage probe;
    QString error;
    EXPECT_TRUE(probe.openDirectory(temp.path(), &error)) << error.toStdString();
    return probe.nodeCount();
  }();
  ASSERT_GT(nodesBefore, 0);

  {
    ant_ui::tool::JsonEditorPage page;
    QString error;
    ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
    EXPECT_FALSE(page.isDirty());
    ASSERT_TRUE(page.save(&error)) << error.toStdString();
    EXPECT_FALSE(page.isDirty());
  }

  ant_ui::tool::JsonEditorPage reopened;
  QString error;
  ASSERT_TRUE(reopened.openDirectory(temp.path(), &error)) << error.toStdString();
  EXPECT_EQ(reopened.nodeCount(), nodesBefore);
}

TEST(JsonEditorPage, SaveActionTracksOpenMapAndSaves)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QApplication::processEvents();

  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  ASSERT_NE(saveAction, nullptr);
  EXPECT_FALSE(saveAction->isEnabled()) << "未打开地图时保存按钮应禁用";

  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  QApplication::processEvents();
  EXPECT_TRUE(saveAction->isEnabled()) << "打开地图后保存按钮应启用";

  // 需求 5：保存每次都先问「车体 / 本机」和文件名，最终只落盘一个 zip。
  const QString zipPath = temp.filePath(QStringLiteral("factory-a.zip"));
  useLocalSaveTarget(page, zipPath);

  QString status;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&status](const QString& text) { status = text; });

  const int nodesBefore = page.nodeCount();
  saveAction->trigger();
  QApplication::processEvents();
  EXPECT_TRUE(status.contains(QStringLiteral("已保存地图压缩包"))) << status.toStdString();
  EXPECT_FALSE(page.isDirty());
  ASSERT_TRUE(QFileInfo::exists(zipPath)) << "本机保存应写出一个 zip 压缩包";

  // zip 内是平铺的六个 JSON（meta.json / nodes.json 必需）。
  QFile archive(zipPath);
  ASSERT_TRUE(archive.open(QIODevice::ReadOnly));
  const QByteArray bytes = archive.readAll();
  archive.close();
  QHash<QString, QByteArray> entries;
  QString zipError;
  const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();
  ASSERT_TRUE(ant_ui::storage::readZipArchiveEntries(
      bytes, QStringList{mapFiles.at(0), mapFiles.at(1)},
      mapFiles.mid(2), &entries, &zipError))
      << zipError.toStdString();
  EXPECT_EQ(entries.size(), mapFiles.size()) << "zip 内应有平铺的六个地图 JSON";
  // 重新导入压缩包后节点数一致。
  ASSERT_TRUE(page.openMapArchiveFromLocal(zipPath, &error)) << error.toStdString();
  EXPECT_EQ(page.nodeCount(), nodesBefore);
}

TEST(JsonEditorPage, SaveActionWorksForNewMapWithoutDirectory)
{
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QApplication::processEvents();

  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  ASSERT_NE(saveAction, nullptr);
  EXPECT_FALSE(saveAction->isEnabled()) << "空白新地图没有改动时不必启用保存";

  // 新建地图还没有磁盘目录；添加站点后「保存」必须可用，否则只能靠 Ctrl+S。
  page.setVehiclePose(5.0, 5.0, 0.0);
  QString error;
  ASSERT_TRUE(page.addStationAtVehiclePose(&error)) << error.toStdString();
  QApplication::processEvents();
  ASSERT_TRUE(page.currentDirectory().isEmpty()) << "新建地图此时不应有保存目录";
  EXPECT_TRUE(page.isDirty());
  EXPECT_TRUE(saveAction->isEnabled()) << "新建地图有改动时保存按钮应启用";

  QString statusText;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&statusText](const QString& text) { statusText = text; });

  // 需求 5：取消保存（选择器返回 false）不写盘、不改状态。
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  useCancelledSaveTarget(page);
  saveAction->trigger();
  QApplication::processEvents();
  EXPECT_TRUE(page.currentDirectory().isEmpty());
  EXPECT_TRUE(page.isDirty()) << "取消保存后改动仍应处于未保存状态";
  EXPECT_TRUE(statusText.contains(QStringLiteral("取消"))) << statusText.toStdString();

  // 新建地图不再需要先建本机目录：直接选择本机 zip 就能落盘。
  const QString zipPath = temp.filePath(QStringLiteral("new-map.zip"));
  useLocalSaveTarget(page, zipPath);
  saveAction->trigger();
  QApplication::processEvents();
  EXPECT_FALSE(page.isDirty());
  EXPECT_TRUE(QFileInfo::exists(zipPath)) << "新建地图应能直接保存成 zip";
  EXPECT_TRUE(statusText.contains(QStringLiteral("已保存地图压缩包")))
      << statusText.toStdString();
}

TEST(JsonEditorPage, QuickAddStationTogglesAAndAddsAtVehiclePose)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QApplication::processEvents();

  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  QApplication::processEvents();

  auto* toggle = page.findChild<QAction*>(QStringLiteral("quickAddStationAction"));
  auto* shortcut = page.findChild<QShortcut*>(QStringLiteral("quickAddStationShortcut"));
  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* workspace = page.findChild<forklift_nav::jsonv2::JsonMapWorkspace*>();
  ASSERT_NE(toggle, nullptr);
  ASSERT_NE(shortcut, nullptr);
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(workspace, nullptr);
  EXPECT_FALSE(toggle->isChecked());
  EXPECT_FALSE(shortcut->isEnabled()) << "开关未打开时 P 不添站点";

  const auto enabledToolAShortcuts = [editor]() {
    int count = 0;
    for (auto* candidate : editor->findChildren<QShortcut*>())
    {
      if (candidate != nullptr &&
          candidate->objectName() != QStringLiteral("quickAddStationShortcut") &&
          candidate->key() == QKeySequence(Qt::Key_A) && candidate->isEnabled())
      {
        ++count;
      }
    }
    return count;
  };
  EXPECT_EQ(enabledToolAShortcuts(), 1) << "默认 A 仍是工具的逆时针旋转";

  const int nodesBefore = workspace->document().nodes.size();
  QString noPoseError;
  EXPECT_FALSE(page.addStationAtVehiclePose(&noPoseError));
  EXPECT_FALSE(noPoseError.isEmpty());
  EXPECT_EQ(workspace->document().nodes.size(), nodesBefore)
      << "无车体位姿时不得在原点偷偷建站";

  page.setVehiclePose(5.0, 5.0, 0.0);
  toggle->setChecked(true);
  QApplication::processEvents();
  EXPECT_TRUE(shortcut->isEnabled()) << "开关打开后 P 应可添加站点";
  EXPECT_EQ(enabledToolAShortcuts(), 1) << "快速添加已改 P，A 始终是逆时针旋转";

  QString addError;
  EXPECT_TRUE(page.addStationAtVehiclePose(&addError)) << addError.toStdString();
  EXPECT_EQ(workspace->document().nodes.size(), nodesBefore + 1);
  EXPECT_FALSE(editor->selectedNodeIds().isEmpty()) << "新站点应被选中";

  toggle->setChecked(false);
  QApplication::processEvents();
  EXPECT_FALSE(shortcut->isEnabled());
  EXPECT_EQ(enabledToolAShortcuts(), 1) << "关闭后 A 仍为逆时针旋转";
}

TEST(JsonEditorPage, VehicleControlActionDefaultsAndToggles)
{
  ScopedConfigValue showSwitch(QStringLiteral("show_file_scope_switch"), QStringLiteral("true"));
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QApplication::processEvents();

  auto* action = page.findChild<QAction*>(QStringLiteral("vehicleControlAction"));
  auto* switchAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  auto* bar = page.findChild<QToolBar*>(QStringLiteral("deployToolActionBar"));
  ASSERT_NE(action, nullptr);
  ASSERT_NE(switchAction, nullptr);
  ASSERT_NE(saveAction, nullptr);
  ASSERT_NE(bar, nullptr);

  EXPECT_EQ(action->text(), QStringLiteral("控制车辆"));
  EXPECT_FALSE(action->isChecked());
  EXPECT_TRUE(action->isEnabled()) << "未连接时按钮仍可点击，由 MainWindow 拒绝并回滚";

  const QList<QAction*> actions = bar->actions();
  const int switchIndex = actions.indexOf(switchAction);
  const int controlIndex = actions.indexOf(action);
  const int saveIndex = actions.indexOf(saveAction);
  ASSERT_GE(switchIndex, 0);
  ASSERT_GE(controlIndex, 0);
  ASSERT_GE(saveIndex, 0);
  EXPECT_LT(switchIndex, controlIndex) << "控制车辆应在切换本机文件右侧";
  EXPECT_LT(controlIndex, saveIndex) << "控制车辆应在保存左侧";

  int requested = 0;
  bool requestedActive = false;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::vehicleControlRequested,
                   [&](bool active) {
                     ++requested;
                     requestedActive = active;
                   });

  page.setVehicleLinkState(true);
  EXPECT_TRUE(action->isEnabled());
  action->trigger();
  QApplication::processEvents();
  ASSERT_EQ(requested, 1);
  EXPECT_TRUE(requestedActive);
  EXPECT_TRUE(action->isChecked());
  EXPECT_EQ(action->text(), QStringLiteral("失去控制"));

  page.setVehicleControlActive(true);
  EXPECT_EQ(action->text(), QStringLiteral("失去控制"));

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  const auto motionShortcuts = [editor]() {
    QList<QShortcut*> result;
    for (auto* shortcut : editor->findChildren<QShortcut*>())
    {
      const QKeySequence key = shortcut->key();
      if (key == QKeySequence(Qt::Key_W) || key == QKeySequence(Qt::Key_A) ||
          key == QKeySequence(Qt::Key_S) || key == QKeySequence(Qt::Key_D) ||
          key == QKeySequence(Qt::Key_1) || key == QKeySequence(Qt::Key_2) ||
          key == QKeySequence(Qt::Key_3) || key == QKeySequence(Qt::Key_4))
      {
        result.append(shortcut);
      }
    }
    return result;
  };
  const QList<QShortcut*> motion = motionShortcuts();
  ASSERT_FALSE(motion.isEmpty()) << "工具应有 W/A/S/D 站点快捷键";
  for (QShortcut* shortcut : motion)
  {
    EXPECT_FALSE(shortcut->isEnabled()) << shortcut->key().toString().toStdString();
  }

  QVector<bool> pageVisibility;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::teleopPageVisibilityChanged,
                   &page, [&](bool visible) { pageVisibility.append(visible); });
  page.hide();
  QApplication::processEvents();
  ASSERT_FALSE(pageVisibility.isEmpty());
  EXPECT_FALSE(pageVisibility.last()) << "切走页面应暂停键盘点动";
  EXPECT_TRUE(page.vehicleControlActive()) << "切走页面不应退出控制";
  EXPECT_EQ(action->text(), QStringLiteral("失去控制"));

  page.show();
  QApplication::processEvents();
  ASSERT_FALSE(pageVisibility.isEmpty());
  EXPECT_TRUE(pageVisibility.last()) << "页面恢复应重新允许键盘点动";
  EXPECT_TRUE(page.vehicleControlActive());
  page.setVehicleControlActive(false);
  EXPECT_FALSE(action->isChecked());
  EXPECT_EQ(action->text(), QStringLiteral("控制车辆"));
  for (QShortcut* shortcut : motion)
  {
    EXPECT_TRUE(shortcut->isEnabled()) << shortcut->key().toString().toStdString();
  }
}

TEST(JsonEditorPage, TeleopControlTabOnlyWhileControlling)
{
  ScopedTeleopSpeedConfig config(QStringLiteral("3.6"), QStringLiteral("80"),
                                 QStringLiteral("20"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  pumpEvents(50);

  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* panel = page.findChild<ant_ui::tool::TeleopControlPanel*>();
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(panel, nullptr) << "控制页应随页面创建（未进入控制时隐藏）";
  EXPECT_EQ(tabs->count(), 2) << "未控制时只有站点/路线（属性页已隐藏）";
  EXPECT_EQ(tabs->indexOf(panel), -1);

  // 先停在「路线」页：退出控制后应回到这里，而不是固定回站点页。
  tabs->setCurrentIndex(1);
  pumpEvents(20);

  page.setVehicleControlActive(true);
  pumpEvents(50);
  ASSERT_EQ(tabs->count(), 3);
  EXPECT_EQ(tabs->tabText(tabs->indexOf(panel)), QStringLiteral("控制"));
  EXPECT_EQ(tabs->currentWidget(), panel) << "进入控制应自动切到控制页";
  EXPECT_TRUE(panel->isVisible());

  auto* linearSpin = panel->findChild<QDoubleSpinBox*>(QStringLiteral("teleopLinearSpeedSpin"));
  auto* liftSpin = panel->findChild<QSpinBox*>(QStringLiteral("teleopLiftSpeedPercent"));
  auto* tiltSpin = panel->findChild<QSpinBox*>(QStringLiteral("teleopTiltSpeedPercent"));
  auto* tiltAngleSpin =
      panel->findChild<QDoubleSpinBox*>(QStringLiteral("teleopTiltAngleSpin"));
  auto* tiltAngleLabel =
      panel->findChild<QLabel*>(QStringLiteral("teleopTiltAngleLabel"));
  auto* kmhButton = panel->findChild<QPushButton*>(QStringLiteral("teleopUnitKmhButton"));
  auto* mpsButton = panel->findChild<QPushButton*>(QStringLiteral("teleopUnitMpsButton"));
  auto* stateLabel = panel->findChild<QLabel*>(QStringLiteral("teleopControlStateLabel"));
  auto* directionLabel = panel->findChild<QLabel*>(QStringLiteral("teleopDirectionLabel"));
  auto* steeringLabel = panel->findChild<QLabel*>(QStringLiteral("teleopSteeringLabel"));
  auto* currentLift = panel->findChild<QLabel*>(QStringLiteral("teleopCurrentLiftLabel"));
  auto* currentTilt = panel->findChild<QLabel*>(QStringLiteral("teleopCurrentTiltLabel"));
  auto* motionLabel = panel->findChild<QLabel*>(QStringLiteral("teleopMotionLabel"));
  ASSERT_NE(linearSpin, nullptr);
  ASSERT_NE(liftSpin, nullptr);
  ASSERT_NE(tiltSpin, nullptr);
  ASSERT_NE(tiltAngleSpin, nullptr);
  ASSERT_NE(tiltAngleLabel, nullptr);
  ASSERT_NE(kmhButton, nullptr);
  ASSERT_NE(mpsButton, nullptr);
  ASSERT_NE(stateLabel, nullptr);
  ASSERT_NE(directionLabel, nullptr);
  ASSERT_NE(steeringLabel, nullptr);
  ASSERT_NE(currentLift, nullptr);
  ASSERT_NE(currentTilt, nullptr);
  ASSERT_NE(motionLabel, nullptr);

  // 操作说明和速度上限/泵速说明均隐藏，但控件与动态文案仍然保留。
  auto* hintLabel = panel->findChild<QLabel*>(QStringLiteral("teleopHintLabel"));
  auto* maxHintLabel = panel->findChild<QLabel*>(QStringLiteral("teleopMaxHintLabel"));
  ASSERT_NE(hintLabel, nullptr);
  ASSERT_NE(maxHintLabel, nullptr);
  EXPECT_TRUE(hintLabel->isHidden());
  EXPECT_TRUE(maxHintLabel->isHidden());
  EXPECT_FALSE(hintLabel->text().isEmpty());
  EXPECT_TRUE(maxHintLabel->text().contains(QStringLiteral("3.60 km/h")));

  // 转向角度行与门架回零按钮已移除；门架角度不再是只读状态框，而是可填角度值、
  // 当前整行隐藏的输入框（不删除，以后可直接恢复显示）。
  EXPECT_EQ(panel->findChild<QLabel*>(QStringLiteral("teleopSteeringAngleLabel")), nullptr)
      << "转向角度行应隐藏/移除";
  EXPECT_EQ(panel->findChild<QPushButton*>(QStringLiteral("teleopTiltZeroButton")), nullptr)
      << "门架回零按钮应改为角度输入框";
  EXPECT_TRUE(tiltAngleSpin->isHidden());
  EXPECT_TRUE(tiltAngleLabel->isHidden());
  EXPECT_NEAR(tiltAngleSpin->value(), 0.0, 1e-9);
  EXPECT_GE(tiltAngleSpin->maximum(), 90.0);
  panel->setTiltAngleRowVisible(true);
  pumpEvents(20);
  EXPECT_TRUE(tiltAngleSpin->isVisible()) << "暂时隐藏的整行必须可以恢复显示";
  EXPECT_TRUE(tiltAngleLabel->isVisible());
  panel->setTiltAngleRowVisible(false);
  pumpEvents(20);
  EXPECT_TRUE(tiltAngleSpin->isHidden());

  // 配置上限 3.6 km/h、泵速 80/20；默认设置值等于配置，默认单位 km/h。
  EXPECT_NEAR(panel->maxLinearMps(), 1.0, 1e-9);
  EXPECT_NEAR(linearSpin->value(), 3.6, 1e-6);
  EXPECT_EQ(linearSpin->suffix().trimmed(), QStringLiteral("km/h"));
  EXPECT_EQ(panel->linearUnit(),
            ant_ui::tool::TeleopControlPanel::LinearUnit::KilometersPerHour);
  EXPECT_EQ(stateLabel->text(), QStringLiteral("控制中"));
  EXPECT_DOUBLE_EQ(panel->steeringAngleDegrees(), ant_ui::teleop::kSteeringAngleDegrees);
  EXPECT_EQ(liftSpin->value(), 80);
  EXPECT_EQ(tiltSpin->value(), 20);
  EXPECT_EQ(panel->liftSpeedPercent(), 80);
  EXPECT_EQ(panel->tiltSpeedPercent(), 20);
  EXPECT_EQ(panel->findChild<QDoubleSpinBox*>(QStringLiteral("teleopAngularSpeedSpin")), nullptr)
      << "不应再有旋转速度输入";

  // 控制中默认锁定设置：「编辑」可用、「保存设置」置灰，数值框与单位按钮不可改。
  auto* editButton = panel->findChild<QPushButton*>(QStringLiteral("teleopEditSettingsButton"));
  auto* saveButton = panel->findChild<QPushButton*>(QStringLiteral("teleopSaveSettingsButton"));
  auto* action = page.findChild<QAction*>(QStringLiteral("vehicleControlAction"));
  ASSERT_NE(editButton, nullptr);
  ASSERT_NE(saveButton, nullptr);
  ASSERT_NE(action, nullptr);
  EXPECT_TRUE(editButton->isEnabled());
  EXPECT_FALSE(saveButton->isEnabled());
  EXPECT_FALSE(linearSpin->isEnabled());
  EXPECT_FALSE(liftSpin->isEnabled());
  EXPECT_FALSE(tiltSpin->isEnabled());
  EXPECT_FALSE(tiltAngleSpin->isEnabled());
  EXPECT_FALSE(kmhButton->isEnabled());
  EXPECT_FALSE(mpsButton->isEnabled());

  int editRequests = 0;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::teleopSettingsEditRequested, &page,
                   [&]() { ++editRequests; });
  editButton->click();
  pumpEvents(20);
  EXPECT_EQ(editRequests, 1);
  EXPECT_FALSE(page.teleopSettingsEditing()) << "页面只发意图，由宿主暂停发送后回写";
  EXPECT_FALSE(linearSpin->isEnabled()) << "宿主回写前保持锁定";

  // 宿主暂停发送后回写编辑态：解锁输入，状态行标记「编辑中」，控制态与页签保持。
  page.setTeleopSettingsEditing(true);
  pumpEvents(20);
  EXPECT_TRUE(page.teleopSettingsEditing());
  EXPECT_TRUE(page.vehicleControlActive()) << "编辑不退出控制态";
  EXPECT_TRUE(action->isChecked());
  EXPECT_EQ(action->text(), QStringLiteral("失去控制"));
  EXPECT_NE(tabs->indexOf(panel), -1) << "编辑态控制页签必须保留";
  EXPECT_FALSE(editButton->isEnabled());
  EXPECT_TRUE(saveButton->isEnabled());
  EXPECT_TRUE(linearSpin->isEnabled());
  EXPECT_TRUE(liftSpin->isEnabled());
  EXPECT_TRUE(tiltSpin->isEnabled());
  EXPECT_TRUE(tiltAngleSpin->isEnabled());
  EXPECT_TRUE(kmhButton->isEnabled());
  EXPECT_TRUE(mpsButton->isEnabled());
  EXPECT_EQ(stateLabel->text(), QStringLiteral("编辑中（已暂停发送）"));

  // 移动速度设置会转成 SI 发出，并且单位切换不改变实际速度。
  int speedSignals = 0;
  double lastLinear = -1.0;
  int liftSignals = 0;
  int tiltSignals = 0;
  int lastLiftPercent = -1;
  int lastTiltPercent = -1;
  int focusRequests = 0;
  QVector<double> tiltAngleReads;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::teleopLinearSpeedChanged, &page,
                   [&](double linearMps) {
                     ++speedSignals;
                     lastLinear = linearMps;
                   });
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::teleopLiftSpeedPercentChanged,
                   &page, [&](int percent) {
                     ++liftSignals;
                     lastLiftPercent = percent;
                   });
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::teleopTiltSpeedPercentChanged,
                   &page, [&](int percent) {
                     ++tiltSignals;
                     lastTiltPercent = percent;
                   });
  QObject::connect(panel, &ant_ui::tool::TeleopControlPanel::keyboardFocusRequested,
                   panel, [&]() { ++focusRequests; });
  QObject::connect(panel, &ant_ui::tool::TeleopControlPanel::tiltAngleRead,
                   panel, [&](double degrees) { tiltAngleReads.append(degrees); });

  linearSpin->setValue(1.8);
  pumpEvents(20);
  ASSERT_EQ(speedSignals, 1);
  EXPECT_NEAR(lastLinear, 0.5, 1e-9);

  liftSpin->setValue(70);
  tiltSpin->setValue(30);
  pumpEvents(20);
  EXPECT_EQ(liftSignals, 1);
  EXPECT_EQ(tiltSignals, 1);
  EXPECT_EQ(lastLiftPercent, 70);
  EXPECT_EQ(lastTiltPercent, 30);
  EXPECT_EQ(panel->liftSpeedPercent(), 70);
  EXPECT_EQ(panel->tiltSpeedPercent(), 30);

  // 编辑态数值框可点击聚焦；按 Enter 后发信号把焦点交还画布。
  linearSpin->setFocus(Qt::OtherFocusReason);
  pumpEvents(20);
  EXPECT_TRUE(linearSpin->hasFocus()) << "编辑态数值框应可编辑";
  QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
  QCoreApplication::sendEvent(linearSpin, &enter);
  pumpEvents(20);
  EXPECT_EQ(focusRequests, 1);
  EXPECT_FALSE(linearSpin->hasFocus()) << "Enter 后键盘焦点应交还画布";

  mpsButton->click();
  pumpEvents(20);
  EXPECT_EQ(panel->linearUnit(), ant_ui::tool::TeleopControlPanel::LinearUnit::MetersPerSecond);
  EXPECT_EQ(linearSpin->suffix().trimmed(), QStringLiteral("m/s"));
  EXPECT_NEAR(linearSpin->value(), 0.5, 1e-9);
  EXPECT_EQ(speedSignals, 1) << "单位切换只换显示，不应重发速度设置";

  // 隐藏的门架角度值只在回零/固定角度状态切换时读取；编辑本身不触发读取。
  tiltAngleSpin->setValue(42.5);
  pumpEvents(20);
  EXPECT_TRUE(tiltAngleReads.isEmpty());

  page.setTeleopTelemetry(0.5, ant_ui::teleop::kSteeringAngleDegrees *
                                  ant_ui::teleop::kDegreesToRadians,
                          ant_ui::teleop::kLiftRaise, ant_ui::teleop::kTiltBackward);
  pumpEvents(20);
  EXPECT_EQ(directionLabel->text(), QStringLiteral("前进"));
  EXPECT_EQ(steeringLabel->text(), QStringLiteral("左转"));
  EXPECT_EQ(currentLift->text(), QStringLiteral("上升"));
  EXPECT_EQ(currentTilt->text(), QStringLiteral("后倾"));
  EXPECT_TRUE(motionLabel->text().contains(QStringLiteral("左转")))
      << motionLabel->text().toStdString();
  EXPECT_TRUE(tiltAngleReads.isEmpty()) << "倾斜前/后倾不读取门架角度";

  page.setTeleopTelemetry(0.0, 0.0, ant_ui::teleop::kLiftHold,
                          ant_ui::teleop::kTiltZero);
  pumpEvents(20);
  EXPECT_EQ(directionLabel->text(), QStringLiteral("静止"));
  EXPECT_EQ(steeringLabel->text(), QStringLiteral("直行"));
  ASSERT_EQ(tiltAngleReads.size(), 1) << "按下回零键应读取一次";
  EXPECT_DOUBLE_EQ(tiltAngleReads.last(), 42.5);
  EXPECT_DOUBLE_EQ(panel->lastReadTiltAngleDegrees(), 42.5);
  page.setTeleopTelemetry(0.0, 0.0, ant_ui::teleop::kLiftHold,
                          ant_ui::teleop::kTiltStop);
  ASSERT_EQ(tiltAngleReads.size(), 2) << "松开回零键进入固定角度应再读取一次";
  EXPECT_DOUBLE_EQ(tiltAngleReads.last(), 42.5);

  // 数值框允许点击聚焦以便输入；按钮仍不抢画布键盘。
  EXPECT_EQ(linearSpin->focusPolicy(), Qt::ClickFocus);
  EXPECT_EQ(liftSpin->focusPolicy(), Qt::ClickFocus);
  EXPECT_EQ(tiltSpin->focusPolicy(), Qt::ClickFocus);
  EXPECT_EQ(tiltAngleSpin->focusPolicy(), Qt::ClickFocus);
  EXPECT_EQ(kmhButton->focusPolicy(), Qt::NoFocus);
  EXPECT_EQ(mpsButton->focusPolicy(), Qt::NoFocus);

  // 宿主保存成功（内部重启）后重新锁定输入；控制态与页签不变。
  page.setTeleopSettingsEditing(false);
  pumpEvents(20);
  EXPECT_FALSE(page.teleopSettingsEditing());
  EXPECT_TRUE(page.vehicleControlActive());
  EXPECT_TRUE(editButton->isEnabled());
  EXPECT_FALSE(saveButton->isEnabled());
  EXPECT_FALSE(linearSpin->isEnabled());
  EXPECT_FALSE(liftSpin->isEnabled());
  EXPECT_FALSE(tiltSpin->isEnabled());
  EXPECT_FALSE(kmhButton->isEnabled());
  EXPECT_FALSE(mpsButton->isEnabled());
  EXPECT_EQ(stateLabel->text(), QStringLiteral("控制中"));

  page.setVehicleControlActive(false);
  pumpEvents(50);
  EXPECT_EQ(tabs->count(), 2);
  EXPECT_EQ(tabs->indexOf(panel), -1);
  EXPECT_EQ(tabs->currentIndex(), 1) << "退出控制应恢复进入前的「路线」页";
}

TEST(JsonEditorPage, TeleopEditUnlocksSaveAndShowsFeedback)
{
  ScopedTeleopSpeedConfig config(QStringLiteral("3.6"), QStringLiteral("80"),
                                 QStringLiteral("20"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  pumpEvents(50);
  page.setVehicleControlActive(true);
  pumpEvents(50);

  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* panel = page.findChild<ant_ui::tool::TeleopControlPanel*>();
  auto* linearSpin = page.findChild<QDoubleSpinBox*>(QStringLiteral("teleopLinearSpeedSpin"));
  auto* liftSpin = page.findChild<QSpinBox*>(QStringLiteral("teleopLiftSpeedPercent"));
  auto* tiltSpin = page.findChild<QSpinBox*>(QStringLiteral("teleopTiltSpeedPercent"));
  auto* tiltAngleSpin =
      page.findChild<QDoubleSpinBox*>(QStringLiteral("teleopTiltAngleSpin"));
  auto* kmhButton = page.findChild<QPushButton*>(QStringLiteral("teleopUnitKmhButton"));
  auto* mpsButton = page.findChild<QPushButton*>(QStringLiteral("teleopUnitMpsButton"));
  auto* saveButton = page.findChild<QPushButton*>(QStringLiteral("teleopSaveSettingsButton"));
  auto* saveStatus = page.findChild<QLabel*>(QStringLiteral("teleopSaveStatusLabel"));
  auto* action = page.findChild<QAction*>(QStringLiteral("vehicleControlAction"));
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(panel, nullptr);
  ASSERT_NE(linearSpin, nullptr);
  ASSERT_NE(liftSpin, nullptr);
  ASSERT_NE(tiltSpin, nullptr);
  ASSERT_NE(tiltAngleSpin, nullptr);
  ASSERT_NE(kmhButton, nullptr);
  ASSERT_NE(mpsButton, nullptr);
  ASSERT_NE(saveButton, nullptr);
  ASSERT_NE(saveStatus, nullptr);
  ASSERT_NE(action, nullptr);

  // 所有控制按钮/隐藏角度输入都有提示，避免现场只靠猜。
  EXPECT_FALSE(kmhButton->toolTip().isEmpty());
  EXPECT_FALSE(mpsButton->toolTip().isEmpty());
  EXPECT_FALSE(tiltAngleSpin->toolTip().isEmpty());
  EXPECT_TRUE(tiltAngleSpin->isHidden());
  EXPECT_FALSE(saveButton->toolTip().isEmpty());
  EXPECT_FALSE(linearSpin->toolTip().isEmpty());
  EXPECT_FALSE(liftSpin->toolTip().isEmpty());
  EXPECT_FALSE(tiltSpin->toolTip().isEmpty());
  EXPECT_FALSE(action->toolTip().isEmpty());

  auto* editButton = page.findChild<QPushButton*>(QStringLiteral("teleopEditSettingsButton"));
  ASSERT_NE(editButton, nullptr);
  EXPECT_FALSE(editButton->toolTip().isEmpty());

  // 控制中默认锁定：不能直接保存，先点「编辑」。
  EXPECT_EQ(saveStatus->text(), QStringLiteral("设置已生效"));
  EXPECT_TRUE(editButton->isEnabled());
  EXPECT_FALSE(saveButton->isEnabled());
  EXPECT_FALSE(linearSpin->isEnabled());

  int editRequests = 0;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::teleopSettingsEditRequested, &page,
                   [&editRequests]() { ++editRequests; });
  editButton->click();
  pumpEvents(20);
  EXPECT_EQ(editRequests, 1);
  EXPECT_TRUE(page.vehicleControlActive()) << "编辑请求不直接改变控制态";
  EXPECT_FALSE(page.teleopSettingsEditing()) << "页面只发意图，由宿主暂停发送后回写";

  // 宿主暂停发送（mode=0）后回写编辑态：解锁输入，顶栏/页签保持。
  page.setTeleopSettingsEditing(true);
  pumpEvents(20);
  EXPECT_TRUE(page.teleopSettingsEditing());
  EXPECT_TRUE(page.vehicleControlActive()) << "编辑态不退出控制";
  EXPECT_EQ(action->text(), QStringLiteral("失去控制"));
  EXPECT_TRUE(action->isChecked());
  EXPECT_NE(tabs->indexOf(panel), -1) << "编辑态控制页签必须保留";
  EXPECT_FALSE(editButton->isEnabled());
  EXPECT_TRUE(saveButton->isEnabled());
  EXPECT_TRUE(linearSpin->isEnabled());
  EXPECT_TRUE(liftSpin->isEnabled());
  EXPECT_TRUE(tiltSpin->isEnabled());
  EXPECT_TRUE(kmhButton->isEnabled());
  EXPECT_TRUE(mpsButton->isEnabled());
  EXPECT_TRUE(saveStatus->text().contains(QStringLiteral("失去控制")))
      << saveStatus->text().toStdString();
  EXPECT_TRUE(saveStatus->text().contains(QStringLiteral("保存设置")))
      << saveStatus->text().toStdString();

  int saveRequests = 0;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::teleopSettingsSaveRequested, &page,
                   [&saveRequests]() { ++saveRequests; });

  // 修改设置后提示尚未保存；保存按钮在编辑态可点。
  linearSpin->setValue(1.8);
  pumpEvents(20);
  EXPECT_TRUE(saveStatus->text().contains(QStringLiteral("保存设置")))
      << saveStatus->text().toStdString();

  saveButton->click();
  pumpEvents(20);
  EXPECT_EQ(saveRequests, 1);
  // 页面本身不改变控制态/编辑态；宿主内部重启成功后仍应保持「控制中」。
  EXPECT_TRUE(page.vehicleControlActive());
  EXPECT_TRUE(page.teleopSettingsEditing()) << "等待宿主重启结果";
  EXPECT_NE(tabs->indexOf(panel), -1);

  // 宿主保存成功：先退出编辑态重新锁定，再回写结果。
  page.setTeleopSettingsEditing(false);
  page.showTeleopSaveResult(true, QStringLiteral("设置已保存并生效"));
  pumpEvents(20);
  EXPECT_FALSE(page.teleopSettingsEditing());
  EXPECT_TRUE(editButton->isEnabled());
  EXPECT_FALSE(saveButton->isEnabled());
  EXPECT_FALSE(linearSpin->isEnabled());
  EXPECT_EQ(saveStatus->text(), QStringLiteral("设置已保存并生效"));

  page.showTeleopSaveResult(false, QStringLiteral("未连接车体"));
  pumpEvents(20);
  EXPECT_TRUE(saveStatus->text().contains(QStringLiteral("未连接车体")))
      << saveStatus->text().toStdString();

  page.setVehicleControlActive(false);
  pumpEvents(50);
  EXPECT_TRUE(saveStatus->text().isEmpty());
  EXPECT_FALSE(saveButton->isEnabled());
  EXPECT_FALSE(editButton->isEnabled());
  EXPECT_FALSE(page.teleopSettingsEditing());
}

TEST(JsonEditorPage, TeleopEditButtonSitsLeftOfSaveAndGatesInputs)
{
  ScopedTeleopSpeedConfig config(QStringLiteral("3.6"), QStringLiteral("80"),
                                 QStringLiteral("20"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  pumpEvents(50);
  page.setVehicleControlActive(true);
  pumpEvents(50);

  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* panel = page.findChild<ant_ui::tool::TeleopControlPanel*>();
  auto* editButton = page.findChild<QPushButton*>(QStringLiteral("teleopEditSettingsButton"));
  auto* saveButton = page.findChild<QPushButton*>(QStringLiteral("teleopSaveSettingsButton"));
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(panel, nullptr);
  ASSERT_NE(editButton, nullptr);
  ASSERT_NE(saveButton, nullptr);

  // 「编辑」在「保存设置」左侧且同一行。
  const QPoint editTopLeft = editButton->mapTo(panel, QPoint(0, 0));
  const QPoint saveTopLeft = saveButton->mapTo(panel, QPoint(0, 0));
  EXPECT_LT(editTopLeft.x(), saveTopLeft.x()) << "编辑按钮应位于保存设置左侧";
  EXPECT_EQ(editTopLeft.y(), saveTopLeft.y()) << "编辑与保存设置应在同一行";

  // 编辑态交换可用性，控制页签不消失。
  page.setTeleopSettingsEditing(true);
  pumpEvents(20);
  EXPECT_TRUE(page.teleopSettingsEditing());
  EXPECT_FALSE(editButton->isEnabled());
  EXPECT_TRUE(saveButton->isEnabled());
  EXPECT_NE(tabs->indexOf(panel), -1) << "编辑态控制页签必须保留";

  // 退出控制时强制清编辑态、隐藏页签并禁用两个按钮。
  page.setVehicleControlActive(false);
  pumpEvents(50);
  EXPECT_FALSE(page.teleopSettingsEditing());
  EXPECT_FALSE(editButton->isEnabled());
  EXPECT_FALSE(saveButton->isEnabled());
  EXPECT_EQ(tabs->indexOf(panel), -1);
}

TEST(JsonEditorPage, TeleopSpeedLimitsClampConfiguredMaximum)
{
  // 配置远超客户端硬上限：面板必须夹到 6.5 km/h（kHardMaxVx），不能把 100 写进求解器。
  ScopedTeleopSpeedConfig config(QStringLiteral("100"));

  ant_ui::tool::JsonEditorPage page;
  page.show();
  pumpEvents(50);
  page.setVehicleControlActive(true);
  pumpEvents(50);

  auto* panel = page.findChild<ant_ui::tool::TeleopControlPanel*>();
  auto* linearSpin = page.findChild<QDoubleSpinBox*>(QStringLiteral("teleopLinearSpeedSpin"));
  ASSERT_NE(panel, nullptr);
  ASSERT_NE(linearSpin, nullptr);
  EXPECT_NEAR(panel->maxLinearMps(), ant_ui::teleop::kHardMaxVx, 1e-9);
  EXPECT_NEAR(linearSpin->maximum(), ant_ui::teleop::kHardMaxVx * ant_ui::teleop::kKmhPerMps,
              1e-6);
  EXPECT_NEAR(panel->linearSpeedMps(), ant_ui::teleop::kHardMaxVx, 1e-9);
}

TEST(JsonEditorPage, TeleopHardMaxConfigCapsSelectableSpeed)
{
  // 内部硬上限配置为 4.0 km/h、控制页速度配成 100：面板必须夹到 4.0。
  ScopedTeleopSpeedConfig config(QStringLiteral("100"), QStringLiteral("80"),
                                 QStringLiteral("20"));
  ScopedTeleopHardMaxConfig hardMax(QStringLiteral("4.0"));

  ant_ui::tool::JsonEditorPage page;
  page.show();
  pumpEvents(50);
  page.setVehicleControlActive(true);
  pumpEvents(50);

  auto* panel = page.findChild<ant_ui::tool::TeleopControlPanel*>();
  auto* linearSpin = page.findChild<QDoubleSpinBox*>(QStringLiteral("teleopLinearSpeedSpin"));
  ASSERT_NE(panel, nullptr);
  ASSERT_NE(linearSpin, nullptr);
  const double expectedKmh = 4.0;
  EXPECT_NEAR(panel->hardMaxLinearMps(), expectedKmh / ant_ui::teleop::kKmhPerMps, 1e-9);
  EXPECT_NEAR(panel->maxLinearMps(), expectedKmh / ant_ui::teleop::kKmhPerMps, 1e-9);
  EXPECT_NEAR(panel->linearSpeedMps(), expectedKmh / ant_ui::teleop::kKmhPerMps, 1e-9);
  EXPECT_NEAR(linearSpin->maximum(), expectedKmh, 1e-6);
  EXPECT_NEAR(page.teleopHardMaxLinearMps(), expectedKmh / ant_ui::teleop::kKmhPerMps, 1e-9);
}

TEST(JsonEditorPage, TeleopSpeedLimitsFallBackOnInvalidConfig)
{
  ScopedTeleopSpeedConfig config(QStringLiteral("not-a-number"), QStringLiteral("-5"),
                                 QStringLiteral("150"));

  ant_ui::tool::JsonEditorPage page;
  page.setVehicleControlActive(true);

  auto* panel = page.findChild<ant_ui::tool::TeleopControlPanel*>();
  ASSERT_NE(panel, nullptr);
  EXPECT_NEAR(panel->maxLinearMps(), ant_ui::teleop::kDefaultMaxVx, 1e-9);
  EXPECT_EQ(panel->liftSpeedPercent(), ant_ui::teleop::kDefaultLiftSpeedPercent);
  EXPECT_EQ(panel->tiltSpeedPercent(), ant_ui::teleop::kDefaultTiltSpeedPercent);
}

TEST(JsonEditorPage, TeleopControlPageFitsNarrowSidebar)
{
  // 280px 的侧栏（station_route_panel_width 默认值）下「控制」页的所有控件
  // 都必须完整显示：和「路线」页一样，长行按可用宽度自动换行，而不是把内容
  // 撑得比视口还宽、然后被右侧边缘裁掉。
  ScopedTeleopSpeedConfig config(QStringLiteral("3.0"), QStringLiteral("50"),
                                 QStringLiteral("50"));
  ScopedConfigValue panelWidth(QStringLiteral("station_route_panel_width"),
                               QStringLiteral("280"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(80);
  page.setVehicleControlActive(true);
  pumpEvents(80);

  auto* panel = page.findChild<ant_ui::tool::TeleopControlPanel*>();
  ASSERT_NE(panel, nullptr);
  auto* scroll = panel->findChild<QScrollArea*>(QStringLiteral("teleopControlScroll"));
  ASSERT_NE(scroll, nullptr);
  ASSERT_NE(scroll->widget(), nullptr);
  EXPECT_LE(panel->width(), 300) << "用例应在 280px 窄侧栏下运行，实际宽度 "
                                 << panel->width();
  EXPECT_EQ(scroll->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);

  const auto expectFits = [&](const char* stage) {
    SCOPED_TRACE(stage);
    QWidget* view = scroll->viewport();
    EXPECT_LE(scroll->widget()->width(), view->width())
        << "内容宽度超过可视宽度会被裁掉：content=" << scroll->widget()->width()
        << " viewport=" << view->width();
    const QStringList names{
        QStringLiteral("teleopControlStateLabel"),
        QStringLiteral("teleopLinearSpeedSpin"),
        QStringLiteral("teleopUnitKmhButton"),
        QStringLiteral("teleopUnitMpsButton"),
        QStringLiteral("teleopLiftSpeedPercent"),
        QStringLiteral("teleopTiltSpeedPercent"),
        QStringLiteral("teleopEditSettingsButton"),
        QStringLiteral("teleopSaveSettingsButton"),
        QStringLiteral("teleopSaveStatusLabel"),
        QStringLiteral("teleopDirectionLabel"),
        QStringLiteral("teleopSteeringLabel"),
        QStringLiteral("teleopCurrentLiftLabel"),
        QStringLiteral("teleopCurrentTiltLabel"),
        QStringLiteral("teleopMotionLabel"),
        QStringLiteral("teleopDataHintLabel")};
    for (const QString& name : names)
    {
      QWidget* widget = panel->findChild<QWidget*>(name);
      ASSERT_NE(widget, nullptr) << name.toStdString();
      const QPoint topLeft = widget->mapTo(view, QPoint(0, 0));
      const int right = topLeft.x() + widget->width();
      EXPECT_GE(topLeft.x(), 0) << name.toStdString();
      EXPECT_LE(right, view->width())
          << name.toStdString() << " 右侧被裁：right=" << right
          << " viewport=" << view->width();
    }
  };

  expectFits("控制中");

  // 编辑态状态文案更长、还会出现竖向滚动条：仍不能把内容撑宽。
  page.setTeleopSettingsEditing(true);
  pumpEvents(80);
  expectFits("编辑中");
  auto* linearSpin =
      panel->findChild<QDoubleSpinBox*>(QStringLiteral("teleopLinearSpeedSpin"));
  ASSERT_NE(linearSpin, nullptr);
  auto* spinEdit = linearSpin->findChild<QLineEdit*>();
  ASSERT_NE(spinEdit, nullptr);
  EXPECT_GE(spinEdit->width(),
            spinEdit->fontMetrics().horizontalAdvance(spinEdit->text()))
      << "数值框文字（如 3.00 km/h）不能被箭头或右边框遮住";

  page.setTeleopSettingsEditing(false);
  pumpEvents(50);
  expectFits("重新锁定");
}

TEST(JsonEditorPage, ReportsErrorForMissingDirectory)
{
  ant_ui::tool::JsonEditorPage page;
  QString error;
  EXPECT_FALSE(page.openDirectory(QStringLiteral("/nonexistent/ant_ui/json-map"), &error));
  EXPECT_FALSE(error.isEmpty());
}

TEST(JsonEditorPage, VehiclePoseReachesPoseSink)
{
  int received = 0;
  // 测试自己也是一个“订阅者”：用 shared_ptr 令牌保证在 publishPose 期间有效。
  std::shared_ptr<char> alive = std::make_shared<char>(0);
  ::ant_ui::compat::addPoseSubscription(
      "/current_pose", alive, [&received](const geometry_msgs::PoseStamped& pose) {
        if (pose.pose.position.x > 0.0)
        {
          ++received;
        }
      });

  ant_ui::tool::JsonEditorPage page;
  page.setVehiclePose(1.0, 2.0, 0.3);
  EXPECT_EQ(received, 1);
  ::ant_ui::compat::clearPoseHandlers();
}

TEST(JsonEditorPage, InitVehiclePoseUpdatesSinkAndCanvas)
{
  double x = 0.0;
  double y = 0.0;
  double qz = 0.0;
  double qw = 0.0;
  std::shared_ptr<char> alive = std::make_shared<char>(0);
  ::ant_ui::compat::addPoseSubscription(
      "/current_pose", alive, [&](const geometry_msgs::PoseStamped& pose) {
        x = pose.pose.position.x;
        y = pose.pose.position.y;
        qz = pose.pose.orientation.z;
        qw = pose.pose.orientation.w;
      });

  QString status;
  ant_ui::tool::JsonEditorPage page;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&status](const QString& text) { status = text; });
  page.initializeVehiclePose(3.5, -2.0, 0.7);

  EXPECT_DOUBLE_EQ(x, 3.5);
  EXPECT_DOUBLE_EQ(y, -2.0);
  EXPECT_NEAR(qz, std::sin(0.7 * 0.5), 1e-9);
  EXPECT_NEAR(qw, std::cos(0.7 * 0.5), 1e-9);
  EXPECT_TRUE(status.contains(QStringLiteral("车辆位置已初始化"))) << status.toStdString();

  ::ant_ui::compat::clearPoseHandlers();
}

TEST(GlMapView, ContextMenuUsesQtGlobalPosition)
{
  ant_ui::view::GlMapView view;
  view.resize(400, 300);

  QPoint capturedGlobal(-1, -1);
  bool fired = false;
  QObject::connect(&view, &ant_ui::view::IMapView::contextMenuRequested, &view,
                   [&](const QPointF&, const QPoint& globalPos) {
                     capturedGlobal = globalPos;
                     fired = true;
                   });

  const QPoint local(120, 90);
  const QPoint global = view.mapToGlobal(local);
  QContextMenuEvent event(QContextMenuEvent::Mouse, local, global);
  QApplication::sendEvent(&view, &event);

  EXPECT_TRUE(fired);
  EXPECT_EQ(capturedGlobal, global) << "菜单必须用 Qt 给的 globalPos，不能二次换算";
}

TEST(GlMapView, CurveControlDragTakesCtrlLeftPriority)
{
  ant_ui::view::GlMapView view;
  view.resize(400, 300);
  view.camera().setViewport(QSizeF(view.width(), view.height()));
  view.setEditModeActive(true);
  view.setCurveControlModeActive(true);

  int cpClicks = 0;
  bool cpWithCtrl = false;
  int moves = 0;
  int ends = 0;
  int boxStarts = 0;
  int ctrlClicks = 0;
  QObject::connect(&view, &ant_ui::view::IMapView::curveControlPointClicked, &view,
                   [&](const QPointF&, bool withCtrl) {
                     ++cpClicks;
                     cpWithCtrl = withCtrl;
                     view.setCurveControlDragActive(true);
                   });
  QObject::connect(&view, &ant_ui::view::IMapView::curveControlMouseMoved, &view,
                   [&](const QPoint&) { ++moves; });
  QObject::connect(&view, &ant_ui::view::IMapView::curveControlDragEnded, &view, [&]() {
    ++ends;
    view.setCurveControlDragActive(false);
  });
  QObject::connect(&view, &ant_ui::view::IMapView::boxSelectStarted, &view,
                   [&](const QPoint&) { ++boxStarts; });
  QObject::connect(&view, &ant_ui::view::IMapView::ctrlClickSignal, &view,
                   [&](const QPointF&, const QPoint&) { ++ctrlClicks; });

  const QPoint start(200, 150);
  const QPoint end(260, 150);
  QMouseEvent press(QEvent::MouseButtonPress, start, view.mapToGlobal(start), Qt::LeftButton,
                    Qt::LeftButton, Qt::ControlModifier);
  QApplication::sendEvent(&view, &press);
  EXPECT_EQ(cpClicks, 1);
  EXPECT_TRUE(cpWithCtrl);
  EXPECT_TRUE(view.isCurveControlDragActive()) << "命中后工具应立即进入拖拽";

  QMouseEvent move(QEvent::MouseMove, end, view.mapToGlobal(end), Qt::NoButton, Qt::LeftButton,
                   Qt::ControlModifier);
  QApplication::sendEvent(&view, &move);
  EXPECT_EQ(moves, 1);
  EXPECT_EQ(boxStarts, 0) << "控制点拖拽期间不得升级为框选";

  QMouseEvent release(QEvent::MouseButtonRelease, end, view.mapToGlobal(end), Qt::LeftButton,
                      Qt::NoButton, Qt::ControlModifier);
  QApplication::sendEvent(&view, &release);
  EXPECT_EQ(ends, 1);
  EXPECT_EQ(ctrlClicks, 0) << "拖拽松手不能当作 Ctrl+单击";
  EXPECT_FALSE(view.isCurveControlDragActive());
}

TEST(GlMapView, BoxSelectionIsTemporarilyOverriddenWhileCurveEditing)
{
  ant_ui::view::GlMapView view;
  view.resize(400, 300);
  view.camera().setViewport(QSizeF(view.width(), view.height()));
  view.setEditModeActive(true);
  view.setCurveControlModeActive(true);

  int cpClicks = 0;
  int boxStarts = 0;
  int ctrlClicks = 0;
  QObject::connect(&view, &ant_ui::view::IMapView::curveControlPointClicked, &view,
                   [&](const QPointF&, bool) { ++cpClicks; });
  QObject::connect(&view, &ant_ui::view::IMapView::boxSelectStarted, &view,
                   [&](const QPoint&) { ++boxStarts; });
  QObject::connect(&view, &ant_ui::view::IMapView::ctrlClickSignal, &view,
                   [&](const QPointF&, const QPoint&) { ++ctrlClicks; });

  const auto sendMouse = [&view](QEvent::Type type, const QPoint& pos, Qt::MouseButton button,
                                 Qt::MouseButtons buttons) {
    QMouseEvent event(type, pos, view.mapToGlobal(pos), button, buttons, Qt::ControlModifier);
    QApplication::sendEvent(&view, &event);
  };

  const QPoint start(100, 100);
  const QPoint moved(170, 100);
  sendMouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
  sendMouse(QEvent::MouseMove, moved, Qt::NoButton, Qt::LeftButton);
  sendMouse(QEvent::MouseButtonRelease, moved, Qt::LeftButton, Qt::NoButton);
  EXPECT_EQ(cpClicks, 1) << "编辑期间 Ctrl+左键仍会先问控制点";
  EXPECT_EQ(boxStarts, 0) << "未命中控制点也不能回退到框选";
  EXPECT_EQ(ctrlClicks, 0) << "拖动超过阈值后不应再当单击";

  // 只单击不拖动：Ctrl+单击切换站点仍保留（被覆盖的只有框选拖动）。
  sendMouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
  sendMouse(QEvent::MouseButtonRelease, start, Qt::LeftButton, Qt::NoButton);
  EXPECT_EQ(boxStarts, 0);
  EXPECT_EQ(ctrlClicks, 1);

  // 结束路径编辑后，Ctrl+拖动恢复为框选。
  view.setCurveControlModeActive(false);
  sendMouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
  sendMouse(QEvent::MouseMove, moved, Qt::NoButton, Qt::LeftButton);
  sendMouse(QEvent::MouseButtonRelease, moved, Qt::LeftButton, Qt::NoButton);
  EXPECT_EQ(boxStarts, 1);
}

TEST(CanvasShim, ForwardsContextMenuGlobalPosition)
{
  forklift_nav::RvizEmbedWidget canvas;
  canvas.resize(300, 200);
  canvas.setEditModeActive(true);

  QPoint captured(-1, -1);
  QObject::connect(&canvas, &forklift_nav::RvizEmbedWidget::rightClickSignal, &canvas,
                   [&captured](const QPointF&, const QPoint& globalPos) {
                     captured = globalPos;
                   });

  auto* view = canvas.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(view, nullptr);

  const QPoint local(50, 40);
  const QPoint global = view->mapToGlobal(local);
  QContextMenuEvent event(QContextMenuEvent::Mouse, local, global);
  QApplication::sendEvent(view, &event);

  EXPECT_EQ(captured, global)
      << "工具约定第二个参数是全局坐标（它直接 menu.exec(globalPos)）";
}

namespace
{

QStringList sidebarButtonTexts(QWidget* page)
{
  QStringList texts;
  if (page == nullptr)
  {
    return texts;
  }
  auto* layout = qobject_cast<QVBoxLayout*>(page->layout());
  if (layout == nullptr)
  {
    return texts;
  }
  for (int i = 0; i < layout->count(); ++i)
  {
    if (auto* button = qobject_cast<QToolButton*>(layout->itemAt(i)->widget()))
    {
      // 显式隐藏的按钮（如「点云来源」）不在用户可见布局里，不参与文字断言。
      if (!button->isHidden())
      {
        texts.append(button->text());
      }
    }
  }
  return texts;
}

QToolButton* sidebarButton(QWidget* page, const QString& actionName)
{
  return page->findChild<QToolButton*>(
      QStringLiteral("toolSidebarButton_%1").arg(actionName));
}

QAction* pageAction(QWidget* page, const QString& objectName)
{
  return page->findChild<QAction*>(objectName);
}

}  // namespace

TEST(JsonEditorPage, LayoutMatchesDeployTool)
{
  // 本用例验证完整顶栏顺序（含来源切换），显式打开兼容按钮；默认隐藏由
  // FileScopeSwitchVisibilityFollowsConfig 单独覆盖。
  ScopedConfigValue showSwitch(QStringLiteral("show_file_scope_switch"), QStringLiteral("true"));
  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 820);
  page.show();
  QApplication::processEvents();

  // 顶部保留四个分组入口：站点路线 / 地图 / 视图 / 配置；配置右侧依次是
  // 「切换本机文件 / 切换车体文件」与「保存」；「图标调整」默认隐藏。
  auto* menuBar = page.findChild<QWidget*>(QStringLiteral("deployToolMenuBar"));
  ASSERT_NE(menuBar, nullptr) << "缺少顶部工具菜单栏";
  EXPECT_EQ(menuBar->y(), 0) << "工具菜单栏应贴页面顶边";
  EXPECT_EQ(menuBar->width(), page.width()) << "工具菜单栏应横贯整页";

  auto* toolbar = page.findChild<QToolBar*>(QStringLiteral("deployToolActionBar"));
  ASSERT_NE(toolbar, nullptr) << "缺少工具菜单栏里的分组工具栏";
  EXPECT_EQ(toolbar->parentWidget(), menuBar) << "分组工具栏应位于工具菜单栏内";
  EXPECT_EQ(toolbar->toolButtonStyle(), Qt::ToolButtonTextUnderIcon)
      << "分组入口图标应在文字上方";
  EXPECT_EQ(toolbar->actions().size(), 14)
      << "4 个分组 action + 切换文件来源 + 控制车辆 + 定位车体 + 搜索 + 操作日志 + 保存 + 4 条分隔线"
         "（图标调整默认隐藏）";

  QStringList groupTexts;
  QStringList groupObjects;
  int separatorCount = 0;
  for (QAction* action : toolbar->actions())
  {
    if (action->isSeparator())
    {
      ++separatorCount;
      continue;
    }
    // 保存、切换文件来源、控制车辆、定位车体与搜索不是分组入口，单独在下面断言。
    const QString name = action->objectName();
    if (name != QStringLiteral("saveMapAction") &&
        name != QStringLiteral("switchFileScopeAction") &&
        name != QStringLiteral("vehicleControlAction") &&
        name != QStringLiteral("fitViewAction") &&
        name != QStringLiteral("searchAction") &&
        name != QStringLiteral("logAction") &&
        name != QStringLiteral("vehicleIconAdjustAction"))
    {
      groupTexts.append(action->text());
      groupObjects.append(name);
      EXPECT_TRUE(action->isCheckable()) << "分组入口必须是 checkable："
                                         << action->text().toStdString();
    }
    EXPECT_FALSE(action->icon().isNull()) << "顶栏 action 缺少图标："
                                          << action->text().toStdString();
  }
  EXPECT_EQ(groupTexts, (QStringList{QStringLiteral("站点路线"), QStringLiteral("地图"),
                                     QStringLiteral("视图"), QStringLiteral("配置")}));
  EXPECT_EQ(groupObjects, (QStringList{QStringLiteral("toolGroupStationRouteAction"),
                                       QStringLiteral("toolGroupMapAction"),
                                       QStringLiteral("toolGroupViewAction"),
                                       QStringLiteral("toolGroupConfigAction")}));
  EXPECT_EQ(separatorCount, 4) << "四个分组入口 + 切换/保存之间应有 4 条分隔线";

  auto* saveAction = pageAction(&page, QStringLiteral("saveMapAction"));
  ASSERT_NE(saveAction, nullptr) << "缺少顶栏「保存」action";
  EXPECT_EQ(saveAction->text(), QStringLiteral("保存"));
  EXPECT_FALSE(saveAction->isCheckable());
  EXPECT_FALSE(saveAction->toolTip().isEmpty());
  EXPECT_FALSE(saveAction->isEnabled()) << "尚未打开地图时「保存」应禁用";
  const QList<QAction*> topActions = toolbar->actions();
  auto* switchAction = pageAction(&page, QStringLiteral("switchFileScopeAction"));
  ASSERT_NE(switchAction, nullptr) << "缺少「切换文件来源」action";
  auto* vehicleAction = pageAction(&page, QStringLiteral("vehicleControlAction"));
  ASSERT_NE(vehicleAction, nullptr) << "缺少顶栏「控制车辆」action";
  auto* locateAction = pageAction(&page, QStringLiteral("fitViewAction"));
  ASSERT_NE(locateAction, nullptr) << "缺少顶栏「定位车体」action";
  auto* searchAction = pageAction(&page, QStringLiteral("searchAction"));
  ASSERT_NE(searchAction, nullptr) << "缺少顶栏「搜索」action";
  auto* logAction = pageAction(&page, QStringLiteral("logAction"));
  ASSERT_NE(logAction, nullptr) << "缺少顶栏「操作日志」action";
  const int configIndex =
      topActions.indexOf(pageAction(&page, QStringLiteral("toolGroupConfigAction")));
  const int switchIndex = topActions.indexOf(switchAction);
  const int vehicleIndex = topActions.indexOf(vehicleAction);
  const int locateIndex = topActions.indexOf(locateAction);
  const int searchIndex = topActions.indexOf(searchAction);
  const int logIndex = topActions.indexOf(logAction);
  const int saveIndex = topActions.indexOf(saveAction);
  ASSERT_GE(configIndex, 0);
  ASSERT_GE(switchIndex, 0) << "切换 action 应位于顶栏";
  ASSERT_GE(vehicleIndex, 0) << "控制车辆 action 应位于顶栏";
  ASSERT_GE(locateIndex, 0) << "定位车体 action 应位于顶栏";
  ASSERT_GE(searchIndex, 0) << "搜索 action 应位于顶栏";
  ASSERT_GE(logIndex, 0) << "操作日志 action 应位于顶栏";
  ASSERT_GE(saveIndex, 0);
  EXPECT_EQ(page.findChild<QAction*>(QStringLiteral("deployVersionHelpAction")), nullptr);
  EXPECT_EQ(saveIndex, configIndex + 7) << "「保存」应位于配置 action 的右侧";
  EXPECT_EQ(switchIndex, saveIndex - 5) << "「切换文件来源」应位于保存左侧";
  EXPECT_EQ(vehicleIndex, saveIndex - 4) << "「控制车辆」应在定位车体左侧";
  EXPECT_EQ(locateIndex, saveIndex - 3)
      << "「定位车体」应在「搜索」左侧（控制车辆与搜索之间）";
  EXPECT_EQ(searchIndex, saveIndex - 2)
      << "「搜索」应位于配置与保存之间，且在操作日志左侧";
  EXPECT_EQ(logIndex, saveIndex - 1)
      << "需求 13：操作日志应紧挨「保存」左侧";
  EXPECT_EQ(locateAction->text(), QStringLiteral("定位车体"));
  EXPECT_FALSE(locateAction->isCheckable());
  EXPECT_FALSE(locateAction->toolTip().isEmpty());
  EXPECT_FALSE(locateAction->icon().isNull());
  EXPECT_EQ(searchAction->text(), QStringLiteral("搜索"));
  EXPECT_FALSE(searchAction->isCheckable());
  EXPECT_FALSE(searchAction->toolTip().isEmpty());
  EXPECT_FALSE(searchAction->icon().isNull());
  EXPECT_EQ(logAction->text(), QStringLiteral("操作日志"));
  EXPECT_FALSE(logAction->isCheckable());
  EXPECT_FALSE(logAction->toolTip().isEmpty());
  EXPECT_FALSE(logAction->icon().isNull());
  EXPECT_EQ(sidebarButton(&page, QStringLiteral("fitViewAction")), nullptr)
      << "定位车体应已从左侧「地图」分组移出";
  ASSERT_GT(switchIndex, 0);
  EXPECT_TRUE(topActions.at(switchIndex - 1)->isSeparator())
      << "配置与切换文件来源之间应有分隔线";

  // 「切换车体文件 / 切换本机文件」已从配置组左侧栏迁到顶栏「保存」旁边。
  EXPECT_EQ(switchAction->text(), QStringLiteral("切换本机文件"))
      << "默认来源是车体文件";
  EXPECT_FALSE(switchAction->isCheckable());
  EXPECT_TRUE(switchAction->isEnabled())
      << "默认车体文件模式下应允许切回本机文件";
  EXPECT_EQ(sidebarButton(&page, QStringLiteral("switchFileScopeAction")), nullptr)
      << "切换 action 应已移出配置组侧栏";

  auto* stationGroup = pageAction(&page, QStringLiteral("toolGroupStationRouteAction"));
  auto* mapGroup = pageAction(&page, QStringLiteral("toolGroupMapAction"));
  auto* viewGroup = pageAction(&page, QStringLiteral("toolGroupViewAction"));
  auto* configGroup = pageAction(&page, QStringLiteral("toolGroupConfigAction"));
  ASSERT_NE(stationGroup, nullptr);
  ASSERT_NE(mapGroup, nullptr);
  ASSERT_NE(viewGroup, nullptr);
  ASSERT_NE(configGroup, nullptr);
  EXPECT_TRUE(stationGroup->isChecked()) << "默认选中「站点路线」";
  EXPECT_FALSE(mapGroup->isChecked());
  EXPECT_FALSE(viewGroup->isChecked());
  EXPECT_FALSE(configGroup->isChecked());
  EXPECT_FALSE(stationGroup->toolTip().isEmpty());
  EXPECT_FALSE(mapGroup->toolTip().isEmpty());
  EXPECT_FALSE(viewGroup->toolTip().isEmpty());
  EXPECT_FALSE(configGroup->toolTip().isEmpty());

  // 组内动作不再出现在顶部工具栏（避免与左侧栏重复入口）。
  for (const QString& name :
       {QStringLiteral("addStationAction"), QStringLiteral("importMapAction"),
        QStringLiteral("pointCloudSourceAction"), QStringLiteral("vehicleConfigAction")})
  {
    QAction* action = pageAction(&page, name);
    ASSERT_NE(action, nullptr) << "缺少 action：" << name.toStdString();
    EXPECT_EQ(toolbar->actions().indexOf(action), -1)
        << "组内 action 不应再放进顶栏：" << name.toStdString();
  }

  // 左侧分组动作栏在菜单栏下方、画布左侧；与画布之间的 splitter handle 可拖动。
  auto* sidebar = page.findChild<QWidget*>(QStringLiteral("deployToolSidebar"));
  auto* stack = page.findChild<QStackedWidget*>(QStringLiteral("deployToolSidebarStack"));
  auto* mapSplitter = page.findChild<QSplitter*>(QStringLiteral("jsonEditorMapSide"));
  ASSERT_NE(sidebar, nullptr) << "缺少左侧分组动作栏";
  ASSERT_NE(stack, nullptr) << "缺少左侧栏分组页栈";
  ASSERT_NE(mapSplitter, nullptr) << "缺少侧栏/画布 splitter";
  EXPECT_EQ(mapSplitter->count(), 2);
  EXPECT_EQ(mapSplitter->handleWidth(), 0) << "左侧工具栏固定宽度，不提供可拖动 handle";
  EXPECT_FALSE(mapSplitter->childrenCollapsible());
  EXPECT_EQ(sidebar->minimumWidth(), 80);
  EXPECT_EQ(sidebar->maximumWidth(), 80);
  EXPECT_EQ(sidebar->width(), 80) << "左侧分组动作栏宽度固定为 80px";
  const int menuBottom = menuBar->mapTo(&page, QPoint(0, menuBar->height())).y();
  EXPECT_EQ(sidebar->mapTo(&page, QPoint(0, 0)).y(), menuBottom)
      << "侧栏应从工具菜单栏下方开始";
  EXPECT_EQ(stack->currentIndex(), 0) << "默认显示「站点路线」分组页";

  auto* canvas = page.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(canvas, nullptr) << "缺少地图画布";
  EXPECT_GE(canvas->mapTo(&page, QPoint(0, 0)).x(), sidebar->width())
      << "画布应在固定 80px 侧栏的右侧";

  auto* addStationAction = pageAction(&page, QStringLiteral("addStationAction"));
  auto* addRouteAction = pageAction(&page, QStringLiteral("addRouteAction"));
  auto* addCurvePathAction = pageAction(&page, QStringLiteral("addCurvePathAction"));
  auto* floorAction = pageAction(&page, QStringLiteral("floorAction"));
  auto* importMapAction = pageAction(&page, QStringLiteral("importMapAction"));
  auto* pointCloudSourceAction = pageAction(&page, QStringLiteral("pointCloudSourceAction"));
  auto* avoidanceAction = pageAction(&page, QStringLiteral("avoidancePreviewAction"));
  auto* vehicleConfigAction = pageAction(&page, QStringLiteral("vehicleConfigAction"));
  auto* initVehiclePoseAction = pageAction(&page, QStringLiteral("initVehiclePoseAction"));
  auto* quickAddStationAction = pageAction(&page, QStringLiteral("quickAddStationAction"));
  auto* fitViewAction = pageAction(&page, QStringLiteral("fitViewAction"));
  auto* alignStationsAction = pageAction(&page, QStringLiteral("alignStationsAction"));
  auto* measureAction = pageAction(&page, QStringLiteral("measureAction"));
  ASSERT_NE(addStationAction, nullptr);
  ASSERT_NE(addRouteAction, nullptr);
  ASSERT_NE(addCurvePathAction, nullptr);
  ASSERT_NE(floorAction, nullptr);
  ASSERT_NE(importMapAction, nullptr);
  ASSERT_NE(pointCloudSourceAction, nullptr);
  ASSERT_NE(avoidanceAction, nullptr);
  ASSERT_NE(vehicleConfigAction, nullptr);
  ASSERT_NE(initVehiclePoseAction, nullptr) << "配置组缺少「初始化位置」action";
  ASSERT_NE(quickAddStationAction, nullptr) << "视图组缺少「快速添加站点」action";
  ASSERT_NE(fitViewAction, nullptr) << "顶栏缺少「定位车体」action";
  ASSERT_NE(searchAction, nullptr) << "顶栏缺少「搜索」action";
  ASSERT_NE(alignStationsAction, nullptr) << "站点路线组缺少「对齐站点」action";
  ASSERT_NE(measureAction, nullptr) << "站点路线组缺少「标尺测距」action";
  EXPECT_EQ(initVehiclePoseAction->text(), QStringLiteral("初始化位置"));
  EXPECT_FALSE(initVehiclePoseAction->isCheckable());
  EXPECT_FALSE(initVehiclePoseAction->toolTip().isEmpty());
  EXPECT_TRUE(initVehiclePoseAction->toolTip().contains(QStringLiteral("ndt_init_pose.yaml")))
      << "初始化位置应说明会写车体 ndt_init_pose.yaml";
  EXPECT_EQ(quickAddStationAction->text(), QStringLiteral("快速添加站点"));
  EXPECT_TRUE(quickAddStationAction->isCheckable());
  EXPECT_FALSE(quickAddStationAction->isChecked()) << "快速添加站点默认关闭（进入控制时自动打开）";
  EXPECT_FALSE(quickAddStationAction->toolTip().isEmpty());
  EXPECT_EQ(fitViewAction->text(), QStringLiteral("定位车体"));
  EXPECT_FALSE(fitViewAction->isCheckable());
  EXPECT_FALSE(fitViewAction->toolTip().isEmpty());
  EXPECT_FALSE(fitViewAction->icon().isNull());
  EXPECT_EQ(alignStationsAction->text(), QStringLiteral("对齐站点"));
  EXPECT_FALSE(alignStationsAction->isCheckable());
  EXPECT_FALSE(alignStationsAction->toolTip().isEmpty());
  EXPECT_FALSE(alignStationsAction->icon().isNull());
  EXPECT_FALSE(alignStationsAction->isEnabled()) << "尚未打开地图时「对齐站点」应禁用";
  EXPECT_EQ(measureAction->text(), QStringLiteral("标尺测距"));
  EXPECT_TRUE(measureAction->isCheckable());
  EXPECT_FALSE(measureAction->isChecked()) << "需求 13：标尺测距默认抬起";
  EXPECT_FALSE(measureAction->toolTip().isEmpty());
  EXPECT_FALSE(measureAction->icon().isNull());

  EXPECT_EQ(addRouteAction->text(), QStringLiteral("添加直线"))
      << "需求 3：嵌入页把「添加路径」显示为「添加直线」";
  EXPECT_EQ(addCurvePathAction->text(), QStringLiteral("添加曲线"))
      << "需求 3：嵌入页把「添加曲线路径」显示为「添加曲线」";
  EXPECT_TRUE(addStationAction->isCheckable());
  EXPECT_FALSE(addRouteAction->isCheckable());
  EXPECT_FALSE(vehicleConfigAction->isCheckable());
  EXPECT_FALSE(vehicleConfigAction->toolTip().isEmpty());

  auto* addStationButton = sidebarButton(&page, QStringLiteral("addStationAction"));
  auto* addRouteButton = sidebarButton(&page, QStringLiteral("addRouteAction"));
  auto* addCurveButton = sidebarButton(&page, QStringLiteral("addCurvePathAction"));
  auto* importMapButton = sidebarButton(&page, QStringLiteral("importMapAction"));
  auto* sourceButton = sidebarButton(&page, QStringLiteral("pointCloudSourceAction"));
  auto* avoidanceButton = sidebarButton(&page, QStringLiteral("avoidancePreviewAction"));
  auto* configButton = sidebarButton(&page, QStringLiteral("vehicleConfigAction"));
  auto* initPoseButton = sidebarButton(&page, QStringLiteral("initVehiclePoseAction"));
  auto* quickAddButton = sidebarButton(&page, QStringLiteral("quickAddStationAction"));
  auto* alignStationsButton = sidebarButton(&page, QStringLiteral("alignStationsAction"));
  auto* measureButton = sidebarButton(&page, QStringLiteral("measureAction"));
  ASSERT_NE(addStationButton, nullptr);
  ASSERT_NE(addRouteButton, nullptr);
  ASSERT_NE(addCurveButton, nullptr);
  ASSERT_NE(importMapButton, nullptr);
  ASSERT_NE(sourceButton, nullptr);
  ASSERT_NE(avoidanceButton, nullptr);
  ASSERT_NE(configButton, nullptr);
  ASSERT_NE(initPoseButton, nullptr) << "配置组缺少「初始化位置」按钮";
  ASSERT_NE(quickAddButton, nullptr) << "视图组缺少「快速添加站点」按钮";
  ASSERT_NE(alignStationsButton, nullptr) << "站点路线组缺少「对齐站点」按钮";
  ASSERT_NE(measureButton, nullptr) << "站点路线组缺少「标尺测距」按钮";

  EXPECT_TRUE(addStationButton->isVisible());
  EXPECT_TRUE(addRouteButton->isVisible());
  EXPECT_TRUE(addCurveButton->isVisible());
  EXPECT_TRUE(alignStationsButton->isVisible());
  EXPECT_TRUE(measureButton->isVisible());
  EXPECT_TRUE(measureButton->isCheckable());
  EXPECT_FALSE(measureButton->isChecked()) << "需求 13：标尺测距默认抬起";
  EXPECT_EQ(measureButton->defaultAction(), measureAction);
  EXPECT_EQ(alignStationsButton->defaultAction(), alignStationsAction);
  EXPECT_FALSE(alignStationsButton->isEnabled()) << "未打开地图时侧栏按钮应禁用";
  EXPECT_TRUE(addStationButton->isCheckable());
  EXPECT_EQ(addStationButton->toolButtonStyle(), Qt::ToolButtonTextUnderIcon)
      << "侧栏图标应在文字上方";
  EXPECT_GE(addStationButton->iconSize().width(), 20) << "侧栏图标应放大到 24px";
  EXPECT_GE(addStationButton->minimumHeight(), 60) << "图标在上时按钮应有足够高度";
  EXPECT_EQ(addStationButton->defaultAction(), addStationAction);
  EXPECT_NE(addStationAction->menu(), nullptr)
      << "「添加站点」应由 action 自带菜单（侧栏 InstantPopup），不再 exec";
  EXPECT_EQ(addStationButton->popupMode(), QToolButton::InstantPopup)
      << "「添加站点」按钮点击直接弹菜单";
  EXPECT_FALSE(importMapButton->isVisible()) << "地图页未激活时其按钮应隐藏";
  EXPECT_EQ(sidebarButtonTexts(stack->widget(0)),
            (QStringList{QStringLiteral("添加站点"), QStringLiteral("添加直线"),
                         QStringLiteral("添加曲线"), QStringLiteral("对齐站点"),
                         QStringLiteral("标尺测距"), QStringLiteral("区域站点")}));

  // 画布上的原按钮/楼层/模型/视角控件全部隐藏，入口只在左侧栏。
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->toolStationFrame(), nullptr);
  ASSERT_NE(layoutManager->toolRouteFrame(), nullptr);
  ASSERT_NE(layoutManager->toolCurvePathFrame(), nullptr);
  ASSERT_NE(layoutManager->toolAlignFrame(), nullptr)
      << "JSON 编辑页应创建画布「对齐站点」浮动按钮";
  ASSERT_NE(layoutManager->addAlignStationsAction(), nullptr);
  EXPECT_EQ(layoutManager->addAlignStationsAction(), alignStationsAction)
      << "页面侧栏应接管工具创建的同一个对齐 action";
  EXPECT_TRUE(layoutManager->toolAlignFrame()->isHidden());
  EXPECT_GT(layoutManager->toolAlignFrame()->y(),
            layoutManager->toolCurvePathFrame()->y())
      << "对齐站点按钮应位于添加曲线路径下方";
  ASSERT_NE(layoutManager->floatFloorFrame(), nullptr);
  EXPECT_TRUE(layoutManager->toolStationFrame()->isHidden());
  EXPECT_TRUE(layoutManager->toolRouteFrame()->isHidden());
  EXPECT_TRUE(layoutManager->toolCurvePathFrame()->isHidden());
  EXPECT_TRUE(layoutManager->floatFloorFrame()->isHidden());
  EXPECT_FALSE(layoutManager->floorCombo()->isVisible());
  EXPECT_FALSE(layoutManager->modelCombo()->isVisible());
  EXPECT_FALSE(layoutManager->adjustModelBtn()->isVisible());
  EXPECT_FALSE(layoutManager->viewCombo()->isVisible());
  EXPECT_TRUE(layoutManager->vehicleInfoBtn()->isHidden())
      << "原左下角车体实时信息按钮应隐藏（入口在属性页底部）";

  // 「退出编辑」仍保留但隐藏，且已从工具左上栏移除。
  auto* exitAction = layoutManager->exitEditAction();
  ASSERT_NE(exitAction, nullptr);
  EXPECT_FALSE(exitAction->isVisible()) << "退出编辑入口应隐藏（隐藏不是删除）";
  auto* toolBar = page.findChild<QToolBar*>(QStringLiteral("editorTopLeftToolBar"));
  ASSERT_NE(toolBar, nullptr) << "工具左上工具栏对象应保留";
  EXPECT_TRUE(toolBar->actions().isEmpty()) << "action 应已迁到左侧栏";
  ASSERT_NE(toolBar->parentWidget(), nullptr);
  EXPECT_TRUE(toolBar->parentWidget()->isHidden()) << "工具左上浮层面板应隐藏";

  // 原点云来源/避障页头行已隐藏，画布直接位于菜单栏下方。
  auto* header = page.findChild<QWidget*>(QStringLiteral("jsonEditorHeader"));
  ASSERT_NE(header, nullptr) << "原点云来源页头对象应保留";
  EXPECT_TRUE(header->isHidden()) << "原点云来源/避障页头行应隐藏";
  EXPECT_GE(canvas->mapTo(&page, QPoint(0, 0)).y(), menuBottom)
      << "画布应直接位于工具菜单栏下方（页头行不占位）";

  // ---- 地图分组 ----
  mapGroup->trigger();
  QApplication::processEvents();
  EXPECT_EQ(stack->currentIndex(), 1);
  EXPECT_TRUE(mapGroup->isChecked());
  EXPECT_FALSE(stationGroup->isChecked());
  EXPECT_FALSE(addStationButton->isVisible());
  EXPECT_TRUE(importMapButton->isVisible());
  auto* eraseAction = page.findChild<QAction*>(QStringLiteral("erasePointsAction"));
  ASSERT_NE(eraseAction, nullptr) << "地图组缺少「橡皮擦」action";
  auto* eraseButton = sidebarButton(&page, QStringLiteral("erasePointsAction"));
  ASSERT_NE(eraseButton, nullptr) << "地图组缺少「橡皮擦」按钮";
  EXPECT_EQ(eraseAction->text(), QStringLiteral("橡皮擦"));
  EXPECT_TRUE(eraseAction->isCheckable());
  EXPECT_FALSE(eraseAction->isChecked());
  EXPECT_FALSE(eraseAction->isEnabled()) << "没有点图时橡皮擦应禁用";
  EXPECT_FALSE(eraseAction->icon().isNull());
  ASSERT_NE(eraseAction->menu(), nullptr) << "橡皮擦应有笔刷/撤销菜单";
  EXPECT_EQ(eraseButton->popupMode(), QToolButton::MenuButtonPopup)
      << "主区域切换橡皮擦，箭头弹笔刷菜单";
  EXPECT_EQ(eraseButton->defaultAction(), eraseAction);
  EXPECT_FALSE(eraseAction->isVisible()) << "橡皮擦按钮默认隐藏";
  // 定位车体已移到顶栏；橡皮擦默认隐藏、导出入口默认显示，
  // 「pcd转png」紧跟导出地图，且不依赖地图是否打开。
  EXPECT_EQ(sidebarButtonTexts(stack->widget(1)),
            (QStringList{QStringLiteral("导入地图"), QStringLiteral("导出地图"),
                         QStringLiteral("pcd转png"), QStringLiteral("导入点云"),
                         QStringLiteral("导出点云")}));
  auto* exportCanvasButton = sidebarButton(&page, QStringLiteral("exportCanvasAction"));
  ASSERT_NE(exportCanvasButton, nullptr) << "「导出点云」按钮应保留";
  EXPECT_TRUE(exportCanvasButton->isVisible()) << "「导出点云」入口默认显示";
  EXPECT_EQ(exportCanvasButton->parentWidget(), stack->widget(1))
      << "导出按钮应在地图分组页";
  auto* exportCanvasAction = pageAction(&page, QStringLiteral("exportCanvasAction"));
  ASSERT_NE(exportCanvasAction, nullptr);
  EXPECT_EQ(exportCanvasAction->menu(), nullptr)
      << "「导出点云」不再挂菜单（只保留导出点云）";
  EXPECT_TRUE(exportCanvasAction->toolTip().contains(QStringLiteral("当前画布范围")))
      << "导出提示应说明按当前画布范围导出";
  EXPECT_TRUE(exportCanvasAction->toolTip().contains(QStringLiteral("1 m = 80 px")))
      << "俯视导出提示应写明 1 m 标准比例";
  auto* exportMapAction = pageAction(&page, QStringLiteral("exportMapAction"));
  ASSERT_NE(exportMapAction, nullptr) << "地图组缺少「导出地图」";
  auto* exportMapButton = sidebarButton(&page, QStringLiteral("exportMapAction"));
  ASSERT_NE(exportMapButton, nullptr);
  EXPECT_TRUE(exportMapButton->isVisible());
  EXPECT_FALSE(exportMapAction->isEnabled()) << "未打开地图时导出地图应与保存同灰";
  auto* pcdToPngAction = pageAction(&page, QStringLiteral("pcdToPngAction"));
  ASSERT_NE(pcdToPngAction, nullptr) << "地图组缺少「pcd转png」";
  auto* pcdToPngButton = sidebarButton(&page, QStringLiteral("pcdToPngAction"));
  ASSERT_NE(pcdToPngButton, nullptr);
  EXPECT_TRUE(pcdToPngButton->isVisible());
  EXPECT_TRUE(pcdToPngAction->isEnabled()) << "文件转换不应依赖是否打开地图";
  const QImage pcdToPngIcon = pcdToPngAction->icon().pixmap(32, 32).toImage();
  const QImage rotateIcon =
      QIcon(QStringLiteral(":/icons/fa-rotate.svg")).pixmap(32, 32).toImage();
  const QImage fileImageIcon =
      QIcon(QStringLiteral(":/icons/fa-file-image.svg")).pixmap(32, 32).toImage();
  EXPECT_FALSE(pcdToPngIcon.isNull());
  EXPECT_EQ(pcdToPngIcon, rotateIcon)
      << "pcd转png 应使用双箭头圆形首尾相接的循环图标";
  EXPECT_NE(pcdToPngIcon, fileImageIcon)
      << "pcd转png 不应继续使用普通图片图标";
  EXPECT_EQ(pageAction(&page, QStringLiteral("exportPointCloudGridAction")), nullptr)
      << "「导出点云栅格图」菜单项应已移除";
  EXPECT_EQ(sidebarButton(&page, QStringLiteral("exportPcdImageAction")), nullptr)
      << "旧 pcd2grid 导出按钮不应再出现在侧栏";

  // ---- 视图分组：楼层 / 避障 / 快速添加站点（点云来源按钮已隐藏） ----
  viewGroup->trigger();
  QApplication::processEvents();
  EXPECT_EQ(stack->currentIndex(), 2);
  EXPECT_EQ(sidebarButtonTexts(stack->widget(2)),
            (QStringList{floorAction->text(), avoidanceAction->text(),
                         quickAddStationAction->text()}));
  EXPECT_TRUE(sourceButton->isHidden()) << "点云来源按钮应隐藏（来源固定默认「自动」）";
  EXPECT_FALSE(sourceButton->isVisible());
  EXPECT_EQ(sourceButton->parentWidget(), stack->widget(2))
      << "隐藏不是删除：按钮仍应保留在视图分组页";
  EXPECT_TRUE(avoidanceButton->isVisible());
  EXPECT_TRUE(quickAddButton->isVisible());
  EXPECT_TRUE(quickAddButton->isCheckable());
  EXPECT_EQ(quickAddButton->defaultAction(), quickAddStationAction);
  EXPECT_FALSE(quickAddStationAction->isChecked());
  EXPECT_EQ(floorAction->text().startsWith(QStringLiteral("楼层：")), true);
  EXPECT_EQ(sourceButton->defaultAction(), pointCloudSourceAction);
  EXPECT_EQ(sourceButton->popupMode(), QToolButton::InstantPopup)
      << "点云来源按钮点击即弹出菜单";
  ASSERT_NE(sourceButton->defaultAction()->menu(), nullptr);
  EXPECT_EQ(sourceButton->defaultAction()->menu(), pointCloudSourceAction->menu());
  auto* floorButton = sidebarButton(&page, QStringLiteral("floorAction"));
  ASSERT_NE(floorButton, nullptr);
  EXPECT_EQ(floorButton->defaultAction(), floorAction);
  EXPECT_EQ(floorButton->popupMode(), QToolButton::InstantPopup)
      << "楼层按钮点击即弹出菜单";
  ASSERT_NE(floorButton->defaultAction()->menu(), nullptr);
  EXPECT_EQ(floorButton->defaultAction()->menu(), floorAction->menu());
  EXPECT_EQ(pointCloudSourceAction->text(), QStringLiteral("点云来源：自动"))
      << "点云来源默认显示“自动”";
  QMenu* sourceMenu = pointCloudSourceAction->menu();
  ASSERT_NE(sourceMenu, nullptr) << "点云来源 action 应带菜单";
  QStringList modeTexts;
  QAction* autoMode = nullptr;
  QAction* hiddenMode = nullptr;
  for (QAction* mode : sourceMenu->actions())
  {
    modeTexts.append(mode->text());
    EXPECT_TRUE(mode->isCheckable());
    if (mode->objectName() == QStringLiteral("pointCloudMode_auto"))
    {
      autoMode = mode;
    }
    if (mode->objectName() == QStringLiteral("pointCloudMode_hidden"))
    {
      hiddenMode = mode;
    }
  }
  EXPECT_EQ(modeTexts, (QStringList{QStringLiteral("自动"), QStringLiteral("外部"),
                                    QStringLiteral("导入"), QStringLiteral("同时"),
                                    QStringLiteral("隐藏")}));
  ASSERT_NE(autoMode, nullptr);
  ASSERT_NE(hiddenMode, nullptr);
  EXPECT_TRUE(autoMode->isChecked()) << "菜单默认勾选“自动”";

  auto* combo = page.findChild<QComboBox*>(QStringLiteral("pointCloudSource"));
  ASSERT_NE(combo, nullptr) << "原点云来源下拉框应保留（状态载体）";
  EXPECT_FALSE(combo->isVisible()) << "原点云来源下拉框应隐藏";
  EXPECT_EQ(combo->currentData().toString(), QStringLiteral("auto")) << "点云来源默认自动";

  hiddenMode->trigger();
  QApplication::processEvents();
  EXPECT_EQ(combo->currentData().toString(), QStringLiteral("hidden"));
  EXPECT_EQ(pointCloudSourceAction->text(), QStringLiteral("点云来源：隐藏"));
  EXPECT_EQ(sourceButton->text(), QStringLiteral("点云来源：隐藏"));
  autoMode->trigger();
  QApplication::processEvents();
  EXPECT_EQ(combo->currentData().toString(), QStringLiteral("auto"));
  EXPECT_EQ(sourceButton->text(), QStringLiteral("点云来源：自动"));

  // 避障范围显示：checkable action，按下即显示（与隐藏的旧复选框同步）。
  auto* avoidanceCheck = page.findChild<QCheckBox*>(QStringLiteral("avoidancePreviewCheck"));
  ASSERT_NE(avoidanceCheck, nullptr) << "原避障复选框应保留（状态载体）";
  EXPECT_FALSE(avoidanceCheck->isVisible()) << "原避障复选框应隐藏";
  EXPECT_TRUE(avoidanceAction->isCheckable());
  EXPECT_FALSE(avoidanceAction->isChecked()) << "默认未按下";
  avoidanceAction->trigger();
  QApplication::processEvents();
  EXPECT_TRUE(avoidanceAction->isChecked()) << "按下即显示";
  EXPECT_TRUE(avoidanceButton->isChecked()) << "侧栏按钮应同步按下";
  EXPECT_TRUE(avoidanceCheck->isChecked()) << "旧复选框应同步按下";
  avoidanceAction->trigger();
  QApplication::processEvents();
  EXPECT_FALSE(avoidanceAction->isChecked()) << "再按一次取消";
  EXPECT_FALSE(avoidanceButton->isChecked());
  EXPECT_FALSE(avoidanceCheck->isChecked());

  // ---- 配置分组 ----
  configGroup->trigger();
  QApplication::processEvents();
  EXPECT_EQ(stack->currentIndex(), 3);
  EXPECT_TRUE(configButton->isVisible());
  EXPECT_EQ(configButton->text(), QStringLiteral("车体配置"));
  EXPECT_FALSE(configButton->isCheckable());
  EXPECT_FALSE(configButton->toolTip().isEmpty());
  EXPECT_TRUE(initPoseButton->isVisible());
  EXPECT_EQ(initPoseButton->text(), QStringLiteral("初始化位置"));
  EXPECT_FALSE(initPoseButton->isCheckable());
  EXPECT_EQ(sidebarButtonTexts(stack->widget(3)),
            (QStringList{QStringLiteral("车体配置"), QStringLiteral("初始化位置"),
                         QStringLiteral("车体实时信息")}));

  // 其它基础控件仍在。
  EXPECT_NE(page.findChild<QComboBox*>(), nullptr) << "缺少楼层/视角/模型下拉框";
  EXPECT_NE(page.findChild<forklift_nav::EditorLogWidget*>(), nullptr)
      << "缺少操作日志面板";
}

TEST(JsonEditorPage, IconSizesComeFromDisplayConfig)
{
  using ant_ui::view::ConfigStore;

  // 默认（不写键）：需求 17 口径 —— 顶栏 44px、侧栏 36px。
  {
    ant_ui::tool::JsonEditorPage page;
    auto* toolbar = page.findChild<QToolBar*>(QStringLiteral("deployToolActionBar"));
    ASSERT_NE(toolbar, nullptr);
    EXPECT_EQ(toolbar->iconSize(), QSize(44, 44)) << "顶栏图标默认 44px";
    auto* addStationButton = sidebarButton(&page, QStringLiteral("addStationAction"));
    ASSERT_NE(addStationButton, nullptr);
    EXPECT_EQ(addStationButton->iconSize(), QSize(36, 36)) << "侧栏图标默认 36px";
    EXPECT_EQ(addStationButton->minimumHeight(), 76) << "36 + 40 的按钮高度";
  }

  // 两个键各自独立生效：只改尺寸，不动其它配置。
  ConfigStore::setValue(QStringLiteral("icon_size"), QStringLiteral("32"));
  ConfigStore::setValue(QStringLiteral("toolbar_icon_size"), QStringLiteral("20"));
  {
    ant_ui::tool::JsonEditorPage page;
    page.resize(1280, 820);
    page.show();
    QApplication::processEvents();

    auto* toolbar = page.findChild<QToolBar*>(QStringLiteral("deployToolActionBar"));
    ASSERT_NE(toolbar, nullptr);
    EXPECT_EQ(toolbar->iconSize(), QSize(20, 20))
        << "顶部图标应独立采用 display.toolbar_icon_size，不再被侧栏图标抬升";

    // 四个分组页的动作按钮都跟随 icon_size（含未激活页上的按钮）。
    const QStringList actions{QStringLiteral("addStationAction"),
                              QStringLiteral("addRouteAction"),
                              QStringLiteral("importMapAction"),
                              QStringLiteral("erasePointsAction"),
                              QStringLiteral("vehicleConfigAction")};
    for (const QString& actionName : actions)
    {
      auto* button = sidebarButton(&page, actionName);
      ASSERT_NE(button, nullptr) << actionName.toStdString();
      EXPECT_EQ(button->iconSize(), QSize(32, 32))
          << "display.icon_size 应作用于侧栏按钮：" << actionName.toStdString();
      EXPECT_GE(button->minimumHeight(), 32 + 40)
          << "图标放大后按钮高度要跟随，避免文字被挤掉";
    }
  }

  // 非法值回退默认：0 = 默认；越界/非整数只告警，不阻断启动。
  ConfigStore::setValue(QStringLiteral("icon_size"), QStringLiteral("0"));
  ConfigStore::setValue(QStringLiteral("toolbar_icon_size"), QStringLiteral("1000"));
  {
    ant_ui::tool::JsonEditorPage page;
    auto* toolbar = page.findChild<QToolBar*>(QStringLiteral("deployToolActionBar"));
    ASSERT_NE(toolbar, nullptr);
    EXPECT_EQ(toolbar->iconSize(), QSize(44, 44)) << "越界值应回退默认 44px";
    auto* addStationButton = sidebarButton(&page, QStringLiteral("addStationAction"));
    ASSERT_NE(addStationButton, nullptr);
    EXPECT_EQ(addStationButton->iconSize(), QSize(36, 36)) << "0 表示默认 36px";
  }

  // paramStore 是进程级：恢复默认，避免影响后续用例。
  ConfigStore::setValue(QStringLiteral("icon_size"), QStringLiteral("36"));
  ConfigStore::setValue(QStringLiteral("toolbar_icon_size"), QStringLiteral("44"));
}

TEST(EditorSearchDialogContract, TableClickCentersAtTwoMeterRulerStep)
{
  forklift_nav::RvizEmbedWidget canvas;
  canvas.resize(900, 620);
  canvas.show();
  QApplication::processEvents();

  QVector<forklift_nav::EditorSearchRecord> records;
  forklift_nav::EditorSearchRecord first;
  first.id = QStringLiteral("N010");
  first.name = QStringLiteral("充电位");
  first.category = QStringLiteral("充电点");
  first.x = 12.5;
  first.y = -3.25;
  forklift_nav::EditorSearchRecord second;
  second.id = QStringLiteral("N011");
  second.name = QStringLiteral("接驳位");
  second.category = QStringLiteral("对接点");
  second.x = -8.0;
  second.y = 9.0;
  forklift_nav::EditorSearchRecord unnamed;
  unnamed.id = QStringLiteral("N012");
  unnamed.category = QStringLiteral("普通点");
  unnamed.x = 1.0;
  unnamed.y = 2.0;
  forklift_nav::EditorSearchRecord longName;
  longName.id = QStringLiteral("N099");
  longName.name = QStringLiteral("这是一个用于验证搜索窗体宽度自适应的很长站点名称");
  longName.category = QStringLiteral("普通点");
  records << first << second << unnamed << longName;

  forklift_nav::EditorSearchDialog dialog(&canvas, records);
  auto* table = dialog.findChild<QTableWidget*>(QStringLiteral("editorSearchResultTable"));
  ASSERT_NE(table, nullptr);
  ASSERT_EQ(table->columnCount(), 3);
  EXPECT_EQ(table->horizontalHeaderItem(0)->text(), QStringLiteral("ID"));
  EXPECT_EQ(table->horizontalHeaderItem(1)->text(), QStringLiteral("站点名称"));
  EXPECT_EQ(table->horizontalHeaderItem(2)->text(), QStringLiteral("点类型"));
  EXPECT_EQ(table->horizontalHeader()->sectionResizeMode(1), QHeaderView::ResizeToContents)
      << "站点名称列应随名称内容自适应宽度";
  EXPECT_EQ(table->horizontalHeader()->sectionResizeMode(2), QHeaderView::Stretch)
      << "点类型列应占满右侧空白，作为填充列";

  dialog.onSearchTextChanged(QStringLiteral("充电"));
  ASSERT_EQ(table->rowCount(), 1);
  EXPECT_EQ(table->item(0, 0)->text(), QStringLiteral("N010"));
  EXPECT_EQ(table->item(0, 1)->text(), QStringLiteral("充电位"));
  EXPECT_EQ(table->item(0, 2)->text(), QStringLiteral("充电点"));

  dialog.onSearchTextChanged(QStringLiteral("N012"));
  ASSERT_EQ(table->rowCount(), 1);
  EXPECT_EQ(table->item(0, 0)->text(), QStringLiteral("N012"));
  EXPECT_TRUE(table->item(0, 1)->text().isEmpty())
      << "站点名称直接取站点属性原文，不能用 ID 回填";

  const int shortContentWidth = dialog.width();
  dialog.onSearchTextChanged(QStringLiteral("很长站点名称"));
  ASSERT_EQ(table->rowCount(), 1);
  EXPECT_GT(dialog.width(), shortContentWidth)
      << "长站点名称应把整列和整个搜索窗体一起撑宽";
  dialog.onSearchTextChanged(QStringLiteral("充电"));
  ASSERT_EQ(table->rowCount(), 1);

  int selectedCount = 0;
  QString selectedId;
  QObject::connect(&dialog, &forklift_nav::EditorSearchDialog::recordSelected,
                   [&](const QString& id, double, double, double, double) {
                     ++selectedCount;
                     selectedId = id;
                   });
  dialog.onSearchResultClicked(0, 2);
  EXPECT_EQ(selectedCount, 1);
  EXPECT_EQ(selectedId, QStringLiteral("N010"));

  ASSERT_NE(canvas.mapView(), nullptr);
  const ant_ui::view::Camera& camera = canvas.mapView()->camera();
  EXPECT_NEAR(camera.center().x(), first.x, 1e-6);
  EXPECT_NEAR(camera.center().y(), first.y, 1e-6);
  EXPECT_EQ(camera.mode(), ant_ui::view::ViewMode::TopDownOrtho);
  EXPECT_NEAR(camera.planeRotationDegrees(), 0.0, 1e-9);
  EXPECT_NEAR(camera.scale(), 40.0, 1e-6);

  const ant_ui::view::RulerTicks ticks = ant_ui::view::buildRulerTicks(
      camera, Qt::Horizontal, std::max(1, canvas.mapView()->width()));
  QVector<double> majors;
  for (const ant_ui::view::RulerTick& tick : ticks.ticks)
  {
    if (tick.major && tick.label.size() > 0)
    {
      majors.append(tick.world);
    }
  }
  ASSERT_GE(majors.size(), 2);
  for (int i = 1; i < majors.size(); ++i)
  {
    EXPECT_NEAR(std::abs(majors.at(i) - majors.at(i - 1)), 2.0, 1e-6);
  }
}

TEST(JsonEditorPage, MapImportExportLabelsComeFromDeploymentConfig)
{
  ScopedConfigValue importMap(QStringLiteral("button_import_map"),
                              QStringLiteral("载入底图"));
  ScopedConfigValue exportMap(QStringLiteral("button_export_map"),
                              QStringLiteral("另存底图"));
  ScopedConfigValue importCloud(QStringLiteral("button_import_pcd"),
                                QStringLiteral("载入点云"));
  ScopedConfigValue exportCloud(QStringLiteral("button_export_pointcloud"),
                                QStringLiteral("导出点云图"));
  ScopedConfigValue pcdToPng(QStringLiteral("button_pcd_to_png"),
                             QStringLiteral("点云出图"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 820);
  page.show();
  QApplication::processEvents();

  const QList<QPair<QString, QString>> labels{
      {QStringLiteral("importMapAction"), QStringLiteral("载入底图")},
      {QStringLiteral("exportMapAction"), QStringLiteral("另存底图")},
      {QStringLiteral("importPcdAction"), QStringLiteral("载入点云")},
      {QStringLiteral("exportCanvasAction"), QStringLiteral("导出点云图")},
      {QStringLiteral("pcdToPngAction"), QStringLiteral("点云出图")},
  };
  for (const auto& label : labels)
  {
    auto* action = pageAction(&page, label.first);
    ASSERT_NE(action, nullptr) << label.first.toStdString();
    EXPECT_EQ(action->text(), label.second) << label.first.toStdString();
    auto* button = sidebarButton(&page, label.first);
    if (button != nullptr)
    {
      EXPECT_EQ(button->text(), label.second) << label.first.toStdString();
    }
  }
}

TEST(JsonEditorPage, ToolbarMetricsApplyAndReloadFromThemeValues)
{
  using ant_ui::view::ConfigStore;
  ConfigStore::setValue(QStringLiteral("toolbar_height"), QStringLiteral("150"));
  ConfigStore::setValue(QStringLiteral("toolbar_icon_size"), QStringLiteral("28"));
  ConfigStore::setValue(QStringLiteral("toolbar_text_size"), QStringLiteral("16"));
  ConfigStore::setValue(QStringLiteral("icon_size"), QStringLiteral("24"));
  ConfigStore::setValue(QStringLiteral("sidebar_text_size"), QStringLiteral("15"));
  ConfigStore::setValue(QStringLiteral("sidebar_width"), QStringLiteral("230"));
  ConfigStore::setValue(QStringLiteral("property_tab_height"), QStringLiteral("44"));
  ConfigStore::setValue(QStringLiteral("property_tab_min_width"), QStringLiteral("96"));
  ConfigStore::setValue(QStringLiteral("property_tab_text_size"), QStringLiteral("16"));
  ConfigStore::setValue(QStringLiteral("station_route_panel_width"), QStringLiteral("520"));
  {
    ant_ui::tool::JsonEditorPage page;
    page.resize(1360, 860);
    page.show();
    QApplication::processEvents();
    auto* top = page.findChild<QWidget*>(QStringLiteral("deployToolMenuBar"));
    ASSERT_NE(top, nullptr);
    EXPECT_GE(top->minimumHeight(), 150);
    auto* toolbar = page.findChild<QToolBar*>(QStringLiteral("deployToolActionBar"));
    ASSERT_NE(toolbar, nullptr);
    EXPECT_EQ(toolbar->iconSize(), QSize(28, 28));
    auto* addStationSidebarButton = sidebarButton(&page, QStringLiteral("addStationAction"));
    ASSERT_NE(addStationSidebarButton, nullptr);
    EXPECT_EQ(addStationSidebarButton->iconSize(), QSize(24, 24));
    auto* sidebar = page.findChild<QWidget*>(QStringLiteral("deployToolSidebar"));
    ASSERT_NE(sidebar, nullptr);
    EXPECT_EQ(sidebar->width(), 230) << "配置文件 sidebar_width=230 应生效";
    auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
    ASSERT_NE(tabs, nullptr);
    EXPECT_EQ(tabs->tabBar()->height(), 44);
    auto* host = page.findChild<QWidget*>(QStringLiteral("deployPropertyHost"));
    ASSERT_NE(host, nullptr);
    EXPECT_GE(host->width(), 480);

    // 仅改运行期值后刷新主题，也必须应用新尺寸；不再被顶部/左侧图标联动覆盖。
    ConfigStore::setValue(QStringLiteral("toolbar_icon_size"), QStringLiteral("20"));
    ConfigStore::setValue(QStringLiteral("toolbar_height"), QStringLiteral("132"));
    ConfigStore::setValue(QStringLiteral("sidebar_width"), QStringLiteral("360"));
    page.refreshUiTheme();
    QApplication::processEvents();
    EXPECT_EQ(toolbar->iconSize(), QSize(20, 20));
    EXPECT_GE(top->minimumHeight(), 132);
    EXPECT_EQ(sidebar->width(), 360)
        << "sidebar_width 可在配置中改为超过旧 320px 上限的值并刷新生效";
  }

  for (const ant_ui::ui::ToolbarMetricOption& option : ant_ui::ui::toolbarMetricOptions())
  {
    ConfigStore::setValue(option.key, QString::number(option.defaultValue));
  }
  ConfigStore::setValue(QStringLiteral("sidebar_width"), QStringLiteral("80"));
}

TEST(JsonEditorPage, SidebarLabelsWrapToFitWidthWithoutElision)
{
  using ant_ui::view::ConfigStore;
  ScopedConfigValue sidebarWidth(QStringLiteral("sidebar_width"), QStringLiteral("80"));
  ScopedConfigValue sidebarTextSize(QStringLiteral("sidebar_text_size"), QStringLiteral("13"));
  ScopedConfigValue iconSize(QStringLiteral("icon_size"), QStringLiteral("30"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 820);
  page.show();
  QApplication::processEvents();
  QAction* viewGroup = pageAction(&page, QStringLiteral("toolGroupViewAction"));
  ASSERT_NE(viewGroup, nullptr);
  viewGroup->trigger();
  QApplication::processEvents();

  const QStringList actionNames{QStringLiteral("floorAction"),
                                QStringLiteral("avoidancePreviewAction"),
                                QStringLiteral("quickAddStationAction")};
  QList<QToolButton*> buttons;
  for (const QString& name : actionNames)
  {
    QToolButton* button = sidebarButton(&page, name);
    ASSERT_NE(button, nullptr) << name.toStdString();
    buttons.append(button);
    EXPECT_TRUE(button->hasHeightForWidth())
        << "侧栏按钮应按可用宽度折行：" << name.toStdString();
    // 文案保持完整：没有把 Qt 的内置省略结果写回按钮/action。
    EXPECT_EQ(button->text(), button->defaultAction()->text());
    EXPECT_EQ(button->text(), pageAction(&page, name)->text());
    const int narrowHeight = button->heightForWidth(64);
    const int wideHeight = button->heightForWidth(400);
    EXPECT_GT(narrowHeight, wideHeight)
        << "窄侧栏折行后需要的高度应大于宽侧栏单行：" << name.toStdString();
    // 实际布局高度必须跟随折行后的 heightForWidth（可能被单行最小高度托底）。
    EXPECT_EQ(button->height(),
              std::max(button->minimumHeight(), button->heightForWidth(button->width())))
        << "按钮实际高度应容纳折行文字：" << name.toStdString();
  }
  for (QToolButton* button : buttons)
  {
    EXPECT_GT(button->height(), button->minimumHeight())
        << "80px 窄侧栏下三个文案都要折成多行并把按钮撑高";
  }

  // 加宽侧栏：文字放得下就回到单行最小高度，不保留窄栏的多余高度。
  ConfigStore::setValue(QStringLiteral("sidebar_width"), QStringLiteral("400"));
  page.refreshUiTheme();
  QApplication::processEvents();
  for (QToolButton* button : buttons)
  {
    EXPECT_LE(button->heightForWidth(400), button->minimumHeight())
        << "宽侧栏单行所需高度不超过单行最小高度";
    EXPECT_EQ(button->height(), button->minimumHeight())
        << "宽侧栏时按钮应回到单行高度";
  }
}

TEST(JsonEditorPage, AddStationMenuIsNonBlockingPopup)
{
  // 提示文本列表先于 page 声明：page 析构时连接随之断开，不能留下悬空引用。
  QStringList statusMessages;
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QApplication::processEvents();

  auto* addStationAction = pageAction(&page, QStringLiteral("addStationAction"));
  auto* addStationButton = sidebarButton(&page, QStringLiteral("addStationAction"));
  ASSERT_NE(addStationAction, nullptr);
  ASSERT_NE(addStationButton, nullptr);

  QMenu* menu = addStationAction->menu();
  ASSERT_NE(menu, nullptr) << "「添加站点」缺少 action 自带菜单";
  EXPECT_EQ(menu->objectName(), QStringLiteral("addNodeMenu"));
  EXPECT_EQ(addStationButton->popupMode(), QToolButton::InstantPopup);

  const auto menuAction = [menu](const QString& objectName) -> QAction* {
    for (QAction* action : menu->actions())
    {
      if (action != nullptr && action->objectName() == objectName)
      {
        return action;
      }
    }
    return nullptr;
  };
  QAction* vehicleAction = menuAction(QStringLiteral("addNodeActionVehicle"));
  QAction* batchAction = menuAction(QStringLiteral("addNodeActionBatch"));
  QAction* manualAction = menuAction(QStringLiteral("addNodeActionManual"));
  ASSERT_NE(vehicleAction, nullptr);
  ASSERT_NE(batchAction, nullptr);
  ASSERT_NE(manualAction, nullptr);
  EXPECT_EQ(vehicleAction->text(), QStringLiteral("基于车辆位姿添加站点"));
  EXPECT_EQ(batchAction->text(), QStringLiteral("批量添加站点..."));
  EXPECT_EQ(manualAction->text(), QStringLiteral("手动点击添加站点"));
  EXPECT_FALSE(vehicleAction->isCheckable());
  EXPECT_FALSE(manualAction->isCheckable());

  // 旧实现：addStationAction->toggle() 会走隐藏按钮 → toolStationToggled →
  // QMenu::exec()，测试会在这里永远卡住。现在必须立刻返回。
  QElapsedTimer toggleTimer;
  toggleTimer.start();
  addStationAction->toggle();
  QApplication::processEvents();
  addStationAction->toggle();
  QApplication::processEvents();
  EXPECT_LT(toggleTimer.elapsed(), 1000) << "「添加站点」不应再进入阻塞式菜单循环";

  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&statusMessages](const QString& text) { statusMessages.append(text); });

  // 菜单以 popup 方式打开（非 exec），取消后不留下"手动加点"状态。
  menu->popup(page.mapToGlobal(QPoint(40, 40)));
  QApplication::processEvents();
  EXPECT_TRUE(menu->isVisible());
  menu->hide();
  QApplication::processEvents();
  EXPECT_FALSE(addStationAction->isChecked()) << "取消菜单不应点亮「添加站点」";

  // 「手动点击添加站点」：延迟执行，结束后点亮按钮；全程不弹模态框。
  manualAction->trigger();
  QApplication::processEvents();
  EXPECT_TRUE(addStationAction->isChecked()) << "手动模式应点亮「添加站点」";
  EXPECT_TRUE(addStationButton->isChecked());
  EXPECT_EQ(QApplication::activeModalWidget(), nullptr);

  // 再次弹菜单并取消：与旧行为一致，取消会退出手动模式（按钮不再亮）。
  menu->popup(page.mapToGlobal(QPoint(40, 40)));
  QApplication::processEvents();
  menu->hide();
  QApplication::processEvents();
  EXPECT_FALSE(addStationAction->isChecked()) << "取消菜单应退出手动模式";

  // 「基于车辆位姿添加站点」：没有 `/current_pose` 时只发状态提示，不弹模态框。
  vehicleAction->trigger();
  QApplication::processEvents();
  EXPECT_EQ(QApplication::activeModalWidget(), nullptr)
      << "缺位姿不应从菜单路径弹模态询问框";
  EXPECT_FALSE(addStationAction->isChecked());
  EXPECT_FALSE(statusMessages.isEmpty()) << "失败原因应交给状态栏";
}

TEST(JsonEditorPage, ToolSidebarIconsAndStateSync)
{
  ant_ui::tool::JsonEditorPage page;
  page.show();
  QApplication::processEvents();

  const QList<QPair<QString, QString>> actionIcons{
      {QStringLiteral("addStationAction"), QStringLiteral("location-dot")},
      {QStringLiteral("addRouteAction"), QStringLiteral("arrows-left-right")},
      {QStringLiteral("addCurvePathAction"), QStringLiteral("route")},
      {QStringLiteral("alignStationsAction"), QStringLiteral("align-center")},
      {QStringLiteral("importMapAction"), QStringLiteral("file-import")},
      {QStringLiteral("importPcdAction"), QStringLiteral("cloud")},
      {QStringLiteral("erasePointsAction"), QStringLiteral("eraser")},
      {QStringLiteral("exportCanvasAction"), QStringLiteral("file-image")},
      {QStringLiteral("floorAction"), QStringLiteral("building")},
      {QStringLiteral("pointCloudSourceAction"), QStringLiteral("rotate")},
      {QStringLiteral("avoidancePreviewAction"), QStringLiteral("shield-halved")},
      {QStringLiteral("vehicleConfigAction"), QStringLiteral("gear")},
      {QStringLiteral("initVehiclePoseAction"), QStringLiteral("location-crosshairs")},
      {QStringLiteral("quickAddStationAction"), QStringLiteral("circle-plus")}};

  const bool svgSupported = QImageReader::supportedImageFormats().contains("svg");
  for (const auto& entry : actionIcons)
  {
    QAction* action = pageAction(&page, entry.first);
    ASSERT_NE(action, nullptr) << "缺少 action：" << entry.first.toStdString();
    EXPECT_FALSE(action->icon().isNull())
        << "缺少图标：" << entry.first.toStdString();
    auto* button = sidebarButton(&page, entry.first);
    ASSERT_NE(button, nullptr) << "缺少侧栏按钮：" << entry.first.toStdString();
    EXPECT_FALSE(button->icon().isNull())
        << "侧栏按钮缺少图标：" << entry.first.toStdString();
    EXPECT_EQ(button->defaultAction(), action);
    EXPECT_EQ(button->toolButtonStyle(), Qt::ToolButtonTextUnderIcon);
    EXPECT_GE(button->iconSize().width(), 20);

    const QString path = QStringLiteral(":/icons/fa-%1.svg").arg(entry.second);
    EXPECT_TRUE(QFile::exists(path)) << "缺少图标资源：" << path.toStdString();
    if (svgSupported)
    {
      EXPECT_FALSE(QIcon(path).pixmap(16, 16).isNull())
          << "SVG 图标无法渲染：" << path.toStdString();
    }
  }

  // 定位车体在顶栏，不再是左侧栏按钮；图标/默认动作仍可访问。
  QAction* fitViewAction = pageAction(&page, QStringLiteral("fitViewAction"));
  ASSERT_NE(fitViewAction, nullptr);
  EXPECT_FALSE(fitViewAction->icon().isNull());
  EXPECT_EQ(sidebarButton(&page, QStringLiteral("fitViewAction")), nullptr);

  const QList<QPair<QString, QString>> groupIcons{
      {QStringLiteral("toolGroupStationRouteAction"), QStringLiteral("map-location-dot")},
      {QStringLiteral("toolGroupMapAction"), QStringLiteral("map")},
      {QStringLiteral("toolGroupViewAction"), QStringLiteral("eye")},
      {QStringLiteral("toolGroupConfigAction"), QStringLiteral("sliders")}};
  for (const auto& entry : groupIcons)
  {
    QAction* action = pageAction(&page, entry.first);
    ASSERT_NE(action, nullptr);
    EXPECT_FALSE(action->icon().isNull());
    const QString path = QStringLiteral(":/icons/fa-%1.svg").arg(entry.second);
    EXPECT_TRUE(QFile::exists(path)) << "缺少图标资源：" << path.toStdString();
  }

  // 顶栏「切换文件来源」「保存」不在侧栏，但同样要有图标。
  auto* switchAction = pageAction(&page, QStringLiteral("switchFileScopeAction"));
  ASSERT_NE(switchAction, nullptr);
  EXPECT_FALSE(switchAction->icon().isNull()) << "顶栏切换文件来源 action 缺少图标";

  auto* saveAction = pageAction(&page, QStringLiteral("saveMapAction"));
  ASSERT_NE(saveAction, nullptr);
  EXPECT_FALSE(saveAction->icon().isNull()) << "顶栏保存 action 缺少图标";
  EXPECT_TRUE(QFile::exists(QStringLiteral(":/icons/fa-floppy-disk.svg")))
      << "缺少保存图标资源";

  // action 状态变化要能同步到侧栏按钮（checkable 用避障 action，避免触发添加站点模态菜单）。
  auto* avoidanceAction = pageAction(&page, QStringLiteral("avoidancePreviewAction"));
  auto* avoidanceButton = sidebarButton(&page, QStringLiteral("avoidancePreviewAction"));
  ASSERT_NE(avoidanceAction, nullptr);
  ASSERT_NE(avoidanceButton, nullptr);
  avoidanceAction->setChecked(true);
  EXPECT_TRUE(avoidanceButton->isChecked());
  avoidanceAction->setChecked(false);
  EXPECT_FALSE(avoidanceButton->isChecked());
  avoidanceAction->setEnabled(false);
  EXPECT_FALSE(avoidanceButton->isEnabled());
  avoidanceAction->setEnabled(true);
  EXPECT_TRUE(avoidanceButton->isEnabled());

  auto* routeAction = pageAction(&page, QStringLiteral("addRouteAction"));
  auto* routeButton = sidebarButton(&page, QStringLiteral("addRouteAction"));
  ASSERT_NE(routeAction, nullptr);
  ASSERT_NE(routeButton, nullptr);
  routeAction->setText(QStringLiteral("添加直线（测试）"));
  EXPECT_EQ(routeButton->text(), QStringLiteral("添加直线（测试）"));
  routeAction->setText(QStringLiteral("添加直线"));
  EXPECT_EQ(routeButton->text(), QStringLiteral("添加直线"));
}

TEST(JsonEditorPage, CaptureGroupPreviews)
{
  const QString captureDir = qEnvironmentVariable("ANT_UI_CAPTURE_DIR");
  if (captureDir.isEmpty())
  {
    GTEST_SKIP() << "未设置 ANT_UI_CAPTURE_DIR，跳过分组截图";
  }
  QDir().mkpath(captureDir);

  ant_ui::tool::JsonEditorPage page;
  page.resize(1600, 950);
  page.show();
  QApplication::processEvents();

  if (QDir(sampleMapDirectory()).exists())
  {
    QString error;
    EXPECT_TRUE(page.openDirectory(sampleMapDirectory(), &error)) << error.toStdString();
    QApplication::processEvents();
  }

  struct CaptureState
  {
    const char* actionName;
    const char* fileName;
  };
  const CaptureState states[] = {
      {"toolGroupStationRouteAction", "tool-groups-station.png"},
      {"toolGroupMapAction", "tool-groups-map.png"},
      {"toolGroupViewAction", "tool-groups-view.png"},
      {"toolGroupConfigAction", "tool-groups-config.png"}};
  for (const CaptureState& state : states)
  {
    QAction* action = pageAction(&page, QString::fromLatin1(state.actionName));
    ASSERT_NE(action, nullptr) << "缺少分组 action：" << state.actionName;
    action->trigger();
    QApplication::processEvents();
    QThread::msleep(30);
    QApplication::processEvents();
    const QString path = QDir(captureDir).filePath(QString::fromLatin1(state.fileName));
    EXPECT_TRUE(page.grab().save(path)) << "截图失败：" << path.toStdString();
    EXPECT_TRUE(QFile::exists(path));
  }
}

TEST(EditorLayoutManagerToolbar, ActionsKeepSignalsAndHideExit)
{
  QWidget canvas;
  canvas.resize(800, 600);
  QWidget background(&canvas);

  forklift_nav::EditorLayoutManager manager;
  manager.initialize(&canvas, &background, forklift_nav::EditorLayoutManager::LayoutParams());

  auto* toolbar = manager.topLeftToolBar();
  ASSERT_NE(toolbar, nullptr);
  EXPECT_EQ(toolbar->objectName(), QStringLiteral("editorTopLeftToolBar"));
  EXPECT_EQ(toolbar->toolButtonStyle(), Qt::ToolButtonTextOnly);
  EXPECT_FALSE(toolbar->isMovable());
  EXPECT_FALSE(toolbar->isFloatable());
  ASSERT_EQ(toolbar->actions().size(), 4) << "应保留 4 个 action（含隐藏的退出编辑）";

  auto* exitAction = manager.exitEditAction();
  ASSERT_NE(exitAction, nullptr);
  EXPECT_EQ(exitAction->objectName(), QStringLiteral("exitEditAction"));
  EXPECT_EQ(exitAction->text(), QStringLiteral("退出编辑"));
  EXPECT_FALSE(exitAction->isVisible()) << "退出编辑入口应隐藏（隐藏不是删除）";
  EXPECT_EQ(manager.importPcdAction()->objectName(), QStringLiteral("importPcdAction"));
  EXPECT_EQ(manager.exportPcdImageAction()->objectName(), QStringLiteral("exportPcdImageAction"));
  EXPECT_EQ(manager.importMapAction()->objectName(), QStringLiteral("importMapAction"));
  EXPECT_TRUE(manager.importPcdAction()->icon().isNull());
  EXPECT_TRUE(manager.exportPcdImageAction()->icon().isNull());
  EXPECT_TRUE(manager.importMapAction()->icon().isNull());

  // 画布控件对应的 action：与按钮/楼层下拉框保持同步，供嵌入页搬到菜单栏。
  auto* addStationAction = manager.addStationAction();
  auto* addRouteAction = manager.addRouteAction();
  auto* addCurvePathAction = manager.addCurvePathAction();
  auto* floorAction = manager.floorAction();
  ASSERT_NE(addStationAction, nullptr);
  ASSERT_NE(addRouteAction, nullptr);
  ASSERT_NE(addCurvePathAction, nullptr);
  ASSERT_NE(floorAction, nullptr);
  EXPECT_EQ(addStationAction->objectName(), QStringLiteral("addStationAction"));
  EXPECT_EQ(addRouteAction->objectName(), QStringLiteral("addRouteAction"));
  EXPECT_EQ(addCurvePathAction->objectName(), QStringLiteral("addCurvePathAction"));
  EXPECT_EQ(floorAction->objectName(), QStringLiteral("floorAction"));
  EXPECT_TRUE(addStationAction->isCheckable());
  // TXT 编辑页不创建「对齐站点」按钮/action。
  EXPECT_EQ(manager.toolAlignFrame(), nullptr);
  EXPECT_EQ(manager.toolAlignBtn(), nullptr);
  EXPECT_EQ(manager.addAlignStationsAction(), nullptr);

  int stationToggleCount = 0;
  int routeClickCount = 0;
  int curveClickCount = 0;
  QObject::connect(&manager, &forklift_nav::EditorLayoutManager::toolStationToggled, &manager,
                   [&stationToggleCount](bool) { ++stationToggleCount; });
  QObject::connect(&manager, &forklift_nav::EditorLayoutManager::toolRouteClicked, &manager,
                   [&routeClickCount]() { ++routeClickCount; });
  QObject::connect(&manager, &forklift_nav::EditorLayoutManager::toolCurvePathClicked, &manager,
                   [&curveClickCount]() { ++curveClickCount; });

  addStationAction->toggle();
  EXPECT_TRUE(manager.toolStationBtn()->isChecked()) << "action 应同步画布按钮";
  EXPECT_EQ(stationToggleCount, 1);
  addStationAction->toggle();
  EXPECT_FALSE(manager.toolStationBtn()->isChecked());
  EXPECT_EQ(stationToggleCount, 2);

  manager.addRouteAction()->trigger();
  manager.addCurvePathAction()->trigger();
  EXPECT_EQ(routeClickCount, 1);
  EXPECT_EQ(curveClickCount, 1);

  // 楼层 action：菜单项来自楼层下拉框，选择后回写下拉框并更新文字。
  manager.floorCombo()->clear();
  manager.floorCombo()->addItem(QStringLiteral("1楼"), 1);
  manager.floorCombo()->addItem(QStringLiteral("2楼"), 2);
  manager.floorCombo()->setCurrentIndex(0);
  manager.refreshFloorAction();
  EXPECT_EQ(floorAction->text(), QStringLiteral("楼层：1楼"));
  ASSERT_NE(manager.floorMenu(), nullptr);
  ASSERT_EQ(manager.floorMenu()->actions().size(), 2);
  EXPECT_TRUE(manager.floorMenu()->actions().at(0)->isChecked());
  manager.floorMenu()->actions().at(1)->trigger();
  EXPECT_EQ(manager.floorCombo()->currentIndex(), 1);
  EXPECT_EQ(floorAction->text(), QStringLiteral("楼层：2楼"));

  // 画布控件隐藏开关：默认显示，调用后隐藏，可恢复。
  manager.setCanvasToolButtonsVisible(false);
  EXPECT_TRUE(manager.toolStationFrame()->isHidden());
  EXPECT_TRUE(manager.toolRouteFrame()->isHidden());
  EXPECT_TRUE(manager.toolCurvePathFrame()->isHidden());
  manager.setCanvasToolButtonsVisible(true);
  EXPECT_FALSE(manager.toolStationFrame()->isHidden());

  manager.setFloorViewControlsVisible(false);
  EXPECT_TRUE(manager.floatFloorFrame()->isHidden());
  manager.setFloorViewControlsVisible(true);
  EXPECT_FALSE(manager.floatFloorFrame()->isHidden());

  // 车体实时信息按钮：独立工具默认显示；嵌入部署工具页时隐藏。
  ASSERT_NE(manager.vehicleInfoBtn(), nullptr);
  EXPECT_FALSE(manager.vehicleInfoBtn()->isHidden());
  manager.setVehicleInfoButtonVisible(false);
  EXPECT_TRUE(manager.vehicleInfoBtn()->isHidden());
  manager.setVehicleInfoButtonVisible(true);
  EXPECT_FALSE(manager.vehicleInfoBtn()->isHidden());

  int importPcdCount = 0;
  int exportImageCount = 0;
  int importMapCount = 0;
  int exitEditCount = 0;
  QObject::connect(&manager, &forklift_nav::EditorLayoutManager::importPcdClicked, &manager,
                   [&importPcdCount]() { ++importPcdCount; });
  QObject::connect(&manager, &forklift_nav::EditorLayoutManager::exportPcdImageClicked, &manager,
                   [&exportImageCount]() { ++exportImageCount; });
  QObject::connect(&manager, &forklift_nav::EditorLayoutManager::importMapClicked, &manager,
                   [&importMapCount]() { ++importMapCount; });
  QObject::connect(&manager, &forklift_nav::EditorLayoutManager::exitEditClicked, &manager,
                   [&exitEditCount]() { ++exitEditCount; });

  manager.importPcdAction()->trigger();
  manager.exportPcdImageAction()->trigger();
  manager.importMapAction()->trigger();
  exitAction->trigger();
  EXPECT_EQ(importPcdCount, 1);
  EXPECT_EQ(exportImageCount, 1);
  EXPECT_EQ(importMapCount, 1);
  EXPECT_EQ(exitEditCount, 1) << "隐藏的退出编辑 action 仍应保留业务信号";

  // 嵌入页会隐藏左上面板并让下方按钮贴顶；开关可逆，且不删除 action。
  ASSERT_NE(manager.topLeftFrame(), nullptr);
  ASSERT_NE(manager.toolStationFrame(), nullptr);
  EXPECT_FALSE(manager.topLeftFrame()->isHidden());
  manager.setTopLeftPanelVisible(false);
  EXPECT_TRUE(manager.topLeftFrame()->isHidden());
  EXPECT_EQ(manager.toolStationFrame()->y(), manager.params().margin);
  manager.setTopLeftPanelVisible(true);
  EXPECT_FALSE(manager.topLeftFrame()->isHidden());
  EXPECT_EQ(manager.toolStationFrame()->y(),
            manager.params().margin + manager.topLeftFrame()->height() + manager.params().margin);
  EXPECT_EQ(toolbar->actions().size(), 4) << "隐藏面板不应删除 action";
}

TEST(JsonEditorPage, HasRightPropertyPanelAndRulers)
{
  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QApplication::processEvents();

  auto* panel = page.findChild<ant_ui::tool::MapPropertyPanel*>();
  ASSERT_NE(panel, nullptr) << "部署工具页仍应保留属性面板对象";
  EXPECT_TRUE(panel->isHidden()) << "需求 14：属性面板不再显示";
  EXPECT_NE(panel->findChild<QLabel*>(QStringLiteral("value_nodes")), nullptr);
  EXPECT_NE(panel->findChild<QLabel*>(QStringLiteral("value_cursorX")), nullptr);
  // 按当前界面配置隐藏的字段不应再创建，保留的字段仍在。
  EXPECT_EQ(panel->findChild<QLabel*>(QStringLiteral("value_version")), nullptr);
  EXPECT_EQ(panel->findChild<QLabel*>(QStringLiteral("value_resolution")), nullptr);
  EXPECT_EQ(panel->findChild<QLabel*>(QStringLiteral("value_zones")), nullptr);
  EXPECT_EQ(panel->findChild<QLabel*>(QStringLiteral("value_landmarks")), nullptr);
  EXPECT_EQ(panel->findChild<QLabel*>(QStringLiteral("value_reflectors")), nullptr);
  EXPECT_EQ(panel->findChild<QLabel*>(QStringLiteral("value_qrcodes")), nullptr);
  EXPECT_NE(panel->findChild<QLabel*>(QStringLiteral("value_unit")), nullptr);
  EXPECT_NE(panel->findChild<QLabel*>(QStringLiteral("value_floors")), nullptr);
  EXPECT_NE(panel->findChild<QLabel*>(QStringLiteral("value_stock")), nullptr);
  EXPECT_NE(panel->findChild<QLabel*>(QStringLiteral("value_bindings")), nullptr);

  const auto rulers = page.findChildren<ant_ui::tool::MapRulerWidget*>();
  ASSERT_EQ(rulers.size(), 2) << "应有一横一竖两个标尺";
  bool foundTop = false;
  bool foundLeft = false;
  for (auto* ruler : rulers)
  {
    if (ruler->orientation() == Qt::Horizontal)
    {
      foundTop = true;
      EXPECT_GT(ruler->width(), 200);
      EXPECT_EQ(ruler->height(), 26);
    }
    else
    {
      foundLeft = true;
      EXPECT_EQ(ruler->width(), 32) << "左侧竖标尺宽度收窄到 32px";
      EXPECT_GT(ruler->height(), 200);
    }
  }
  EXPECT_TRUE(foundTop);
  EXPECT_TRUE(foundLeft);
  auto* rulerCorner = page.findChild<QLabel*>(QStringLiteral("rulerCorner"));
  ASSERT_NE(rulerCorner, nullptr);
  EXPECT_EQ(rulerCorner->width(), 32) << "左上角标尺角标应与竖标尺同宽";
}

namespace
{

/** @brief 数一数标尺里"次刻度色"的像素；0 表示只画了底条+边框（旧行为的空白状态）。 */
int countRulerMinorTickPixels(QWidget* ruler)
{
  if (ruler == nullptr)
  {
    return 0;
  }
  const QImage image = ruler->grab().toImage();
  const QColor minorTick(0x6f, 0x7b, 0x86);
  int count = 0;
  for (int y = 0; y < image.height(); ++y)
  {
    for (int x = 0; x < image.width(); ++x)
    {
      if (image.pixelColor(x, y) == minorTick)
      {
        ++count;
      }
    }
  }
  return count;
}

/** @brief 在画布上模拟一次 Alt+左键拖动（dx>0 顺时针）。 */
void altDragCanvas(ant_ui::view::GlMapView* view, int dx)
{
  if (view == nullptr)
  {
    return;
  }
  const QPointF start(200.0, 200.0);
  const QPointF end(200.0 + dx, 200.0);
  QMouseEvent press(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton,
                    Qt::AltModifier);
  QApplication::sendEvent(view, &press);
  QMouseEvent move(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
  QApplication::sendEvent(view, &move);
  QMouseEvent release(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton,
                      Qt::AltModifier);
  QApplication::sendEvent(view, &release);
  QApplication::processEvents();
}

}  // namespace

TEST(JsonEditorPage, RulerPaintsTicksInAnyViewState)
{
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QApplication::processEvents();

  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(view, nullptr) << "页面应内嵌 GlMapView";
  const auto rulers = page.findChildren<ant_ui::tool::MapRulerWidget*>();
  ASSERT_EQ(rulers.size(), 2) << "应有一横一竖两个标尺";
  auto* corner = page.findChild<QLabel*>(QStringLiteral("rulerCorner"));
  ASSERT_NE(corner, nullptr) << "缺少标尺角标";

  // 0°：基准
  EXPECT_GT(countRulerMinorTickPixels(rulers.at(0)), 0);
  EXPECT_GT(countRulerMinorTickPixels(rulers.at(1)), 0);
  EXPECT_EQ(corner->text(), QStringLiteral("m"));

  // 平面旋转 20°：不再隐藏刻度；角标显示角度。
  altDragCanvas(view, -50);
  EXPECT_NEAR(view->camera().planeRotationDegrees(), 20.0, 0.05);
  EXPECT_GT(countRulerMinorTickPixels(rulers.at(0)), 0);
  EXPECT_GT(countRulerMinorTickPixels(rulers.at(1)), 0);
  EXPECT_TRUE(corner->text().contains(QStringLiteral("°"))) << corner->text().toStdString();

  // 再转到 270°（90° 的等价态）：世界轴与标尺几乎平行，退化成比例尺但仍有刻度。
  altDragCanvas(view, 275);
  EXPECT_NEAR(view->camera().planeRotationDegrees(), 270.0, 0.05);
  EXPECT_GT(countRulerMinorTickPixels(rulers.at(0)), 0);
  EXPECT_GT(countRulerMinorTickPixels(rulers.at(1)), 0);
  EXPECT_TRUE(corner->text().contains(QStringLiteral("270")))
      << corner->text().toStdString();

  // 双击标尺复位：角度归零、角标回到 m。
  QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(10.0, 10.0), Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(rulers.at(0), &doubleClick);
  QApplication::processEvents();
  EXPECT_DOUBLE_EQ(view->camera().planeRotationDegrees(), 0.0);
  EXPECT_EQ(corner->text(), QStringLiteral("m"));

  // 透视：同样有刻度，角标显示 3D。
  view->setViewType(QStringLiteral("rviz/XYOrbit"));
  EXPECT_GT(countRulerMinorTickPixels(rulers.at(0)), 0);
  EXPECT_GT(countRulerMinorTickPixels(rulers.at(1)), 0);
  EXPECT_TRUE(corner->text().contains(QStringLiteral("3D")))
      << corner->text().toStdString();
}

TEST(MapRulerWidget, ResolvesViewLazily)
{
  // 首帧视图未就绪时，标尺靠解析器延迟绑定，避免"一进页面就没有刻度"。
  ant_ui::view::GlMapView view;
  view.resize(800, 600);

  ant_ui::tool::MapRulerWidget ruler(Qt::Horizontal);
  ruler.resize(400, 26);
  EXPECT_FALSE(ruler.hasView());

  ruler.setViewResolver([&view]() -> ant_ui::view::IMapView* { return &view; });
  EXPECT_TRUE(ruler.hasView());
}

TEST(JsonEditorPage, CaptureRulerStates)
{
  const QString captureDir = qEnvironmentVariable("ANT_UI_CAPTURE_DIR");
  if (captureDir.isEmpty())
  {
    GTEST_SKIP() << "未设置 ANT_UI_CAPTURE_DIR，跳过标尺截图";
  }
  QDir().mkpath(captureDir);

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QApplication::processEvents();
  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(view, nullptr);

  const auto capture = [&page, &captureDir](const QString& name) {
    QApplication::processEvents();
    EXPECT_TRUE(page.grab().save(QDir(captureDir).filePath(name)));
  };

  capture(QStringLiteral("ruler-0deg.png"));
  altDragCanvas(view, -50);
  capture(QStringLiteral("ruler-20deg.png"));
  altDragCanvas(view, 275);
  capture(QStringLiteral("ruler-90deg.png"));
  view->setViewType(QStringLiteral("rviz/XYOrbit"));
  capture(QStringLiteral("ruler-perspective.png"));
}

TEST(JsonEditorPage, PropertyPanelTracksOpenMap)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QApplication::processEvents();

  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  QApplication::processEvents();

  auto* panel = page.findChild<ant_ui::tool::MapPropertyPanel*>();
  ASSERT_NE(panel, nullptr);
  // 需求 14：属性页隐藏后 refreshProperties 提前返回，面板不再刷新统计。
  auto* nodes = panel->findChild<QLabel*>(QStringLiteral("value_nodes"));
  ASSERT_NE(nodes, nullptr);
  EXPECT_EQ(nodes->text(), QStringLiteral("—"));
  EXPECT_TRUE(panel->isHidden());
}

TEST(MapPropertyPanel, UpdatesValuesAndCursor)
{
  ant_ui::tool::MapPropertyPanel panel;
  auto* nodes = panel.findChild<QLabel*>(QStringLiteral("value_nodes"));
  ASSERT_NE(nodes, nullptr);
  EXPECT_EQ(nodes->text(), QStringLiteral("—"));

  ant_ui::tool::MapProperties properties;
  properties.hasDocument = true;
  properties.name = QStringLiteral("测试地图");
  properties.nodeCount = 7;
  properties.edgeCount = 3;
  panel.setProperties(properties);
  EXPECT_EQ(nodes->text(), QStringLiteral("7"));
  EXPECT_EQ(panel.findChild<QLabel*>(QStringLiteral("value_edges"))->text(),
            QStringLiteral("3"));

  panel.setCursorPosition(QPointF(1.25, -2.5), true);
  EXPECT_EQ(panel.findChild<QLabel*>(QStringLiteral("value_cursorX"))->text(),
            QStringLiteral("1.250 m"));
  EXPECT_EQ(panel.findChild<QLabel*>(QStringLiteral("value_cursorY"))->text(),
            QStringLiteral("-2.500 m"));
}

TEST(MapProperties, AggregatesCountsBoundsAndLabels)
{
  forklift_nav::jsonv2::JsonMapDocument document;
  document.meta.name = QStringLiteral("测试地图");
  document.meta.version = QStringLiteral("2.0");
  document.meta.coordinateSystem.insert(QStringLiteral("unit"), QStringLiteral("米"));

  forklift_nav::jsonv2::JsonNode node;
  node.id = QStringLiteral("N1");
  node.floor = 1;
  node.position.x = -2.0;
  node.position.y = 1.5;
  document.nodes.append(node);

  forklift_nav::jsonv2::JsonNode other = node;
  other.id = QStringLiteral("N2");
  other.floor = 2;
  other.position.x = 4.0;
  other.position.y = -3.5;
  document.nodes.append(other);

  forklift_nav::jsonv2::JsonEdge edge;
  edge.from = QStringLiteral("N1");
  edge.to = QStringLiteral("N2");
  document.edges.append(edge);

  forklift_nav::jsonv2::JsonZone zone;
  zone.id = QStringLiteral("Z1");
  zone.name = QStringLiteral("Z1");
  document.zones.append(zone);

  forklift_nav::jsonv2::JsonBinding stock;
  stock.type = QStringLiteral("STOCK");
  stock.payload = forklift_nav::jsonv2::JsonStockBinding();
  document.bindings.append(stock);

  forklift_nav::jsonv2::JsonBinding action;
  action.type = QStringLiteral("ACTION");
  document.bindings.append(action);

  forklift_nav::jsonv2::JsonLandmark reflector;
  reflector.id = QStringLiteral("L1");
  reflector.type = QStringLiteral("REFLECTOR");
  reflector.nodeId = QStringLiteral("N1");
  document.landmarks.append(reflector);

  forklift_nav::jsonv2::JsonLandmark qr = reflector;
  qr.id = QStringLiteral("L2");
  qr.type = QStringLiteral("QRCODE");
  qr.nodeId = QStringLiteral("N2");
  document.landmarks.append(qr);

  const ant_ui::tool::MapProperties properties =
      ant_ui::tool::mapPropertiesFrom(document, QStringLiteral("/tmp/sample-map"));

  EXPECT_TRUE(properties.hasDocument);
  EXPECT_EQ(properties.name, QStringLiteral("测试地图"));
  EXPECT_EQ(properties.version, QStringLiteral("2.0"));
  EXPECT_EQ(properties.unit, QStringLiteral("米"));
  EXPECT_EQ(properties.resolution, QStringLiteral("—"));
  EXPECT_EQ(properties.nodeCount, 2);
  EXPECT_EQ(properties.edgeCount, 1);
  EXPECT_EQ(properties.zoneCount, 1);
  EXPECT_EQ(properties.bindingCount, 2);
  EXPECT_EQ(properties.stockCount, 1);
  EXPECT_EQ(properties.landmarkCount, 2);
  EXPECT_EQ(properties.reflectorCount, 1);
  EXPECT_EQ(properties.qrCodeCount, 1);
  EXPECT_EQ(properties.floorCount, 2);

  EXPECT_TRUE(properties.hasBounds);
  EXPECT_DOUBLE_EQ(properties.minX, -2.0);
  EXPECT_DOUBLE_EQ(properties.maxX, 4.0);
  EXPECT_DOUBLE_EQ(properties.minY, -3.5);
  EXPECT_DOUBLE_EQ(properties.maxY, 1.5);
  EXPECT_DOUBLE_EQ(properties.width(), 6.0);
  EXPECT_DOUBLE_EQ(properties.height(), 5.0);
  EXPECT_DOUBLE_EQ(properties.area(), 30.0);
}

TEST(JsonEditorPage, WiresEveryToolShortcut)
{
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QApplication::processEvents();

  QSet<QString> registered;
  int disabled = 0;
  int replacedSaveShortcuts = 0;
  QShortcut* quickAddShortcut = nullptr;
  for (auto* shortcut : page.findChildren<QShortcut*>())
  {
    registered.insert(shortcut->key().toString());
    if (shortcut->objectName() == QStringLiteral("quickAddStationShortcut"))
    {
      quickAddShortcut = shortcut;
      continue;
    }
    // 其余页面自有快捷键按设计默认关闭：Ctrl+Z / Esc 只在橡皮擦激活时启用
    //（P 只在「快速添加站点」开关打开时启用），不属于“工具快捷键”的统计范围。
    if (shortcut->objectName() == QStringLiteral("eraserUndoShortcut") ||
        shortcut->objectName() == QStringLiteral("eraserCancelShortcut"))
    {
      continue;
    }
    if (!shortcut->isEnabled())
    {
      // Save/SaveAs 由页面接管：工具自带的两条被禁用，页面的两条替代（见
      // ToolSaveShortcutsAreReplacedByPage），其余工具快捷键必须保持启用。
      const QKeySequence key = shortcut->key();
      if (key == QKeySequence(QKeySequence::Save) ||
          key == QKeySequence(QKeySequence::SaveAs))
      {
        ++replacedSaveShortcuts;
      }
      else
      {
        ++disabled;
      }
    }
  }
  EXPECT_EQ(disabled, 0) << "除 Save/SaveAs 外页面可见时工具快捷键必须全部启用";
  EXPECT_EQ(replacedSaveShortcuts, 2)
      << "工具 Ctrl+S / Ctrl+Shift+S 应被页面接管（工具只写本地，不能感知车体回写）";
  ASSERT_NE(quickAddShortcut, nullptr) << "缺少 P 键快速添加快捷键";
  EXPECT_EQ(quickAddShortcut->key(), QKeySequence(Qt::Key_P));
  EXPECT_FALSE(quickAddShortcut->isEnabled()) << "快速添加站点默认关闭，P 不应被占用";

  // 工具的键位表（EditorActionSet::descriptors）必须逐项出现在页面上。
  for (const auto& descriptor : forklift_nav::EditorActionSet::descriptors())
  {
    for (const QKeySequence& sequence : descriptor.shortcuts)
    {
      EXPECT_TRUE(registered.contains(sequence.toString()))
          << "缺少快捷键：" << descriptor.name.toStdString() << " "
          << sequence.toString().toStdString();
    }
  }
}

TEST(JsonEditorPage, RoutesMarkersToSeparateLayers)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  ant_ui::tool::JsonEditorPage page;
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  pumpEvents(300);

  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(view, nullptr);
  const int base = view->markerCount(ant_ui::view::MarkerLayer::Base);
  ASSERT_GT(base, 0);

  // 另外两个发布会话各自以 DELETEALL 开头：必须各自清空自己那层，
  // 不能把底图（站点/路径）一起清掉。
  visualization_msgs::MarkerArray clearOverlay;
  visualization_msgs::Marker overlayClear;
  overlayClear.action = visualization_msgs::Marker::DELETEALL;
  overlayClear.ns = QStringLiteral("json_v2_editor").toStdString();
  clearOverlay.markers.push_back(overlayClear);
  ant_ui::compat::markerArrayHandler()("/forklift_nav_editor/json/overlay_markers", clearOverlay);

  visualization_msgs::MarkerArray clearCurve;
  visualization_msgs::Marker curveClear;
  curveClear.action = visualization_msgs::Marker::DELETEALL;
  curveClear.ns = QStringLiteral("curve_preview").toStdString();
  clearCurve.markers.push_back(curveClear);
  ant_ui::compat::markerArrayHandler()("/curve_preview_markers", clearCurve);

  EXPECT_EQ(view->markerCount(ant_ui::view::MarkerLayer::Base), base)
      << "叠加层/曲线预览层的 DELETEALL 不得清掉底图";
  EXPECT_EQ(view->markerCount(ant_ui::view::MarkerLayer::Overlay), 0);
  EXPECT_EQ(view->markerCount(ant_ui::view::MarkerLayer::Preview), 0);

  // 标尺测距话题必须落到独立的测距层，并在画布上可见（之前被当未知话题丢弃）。
  visualization_msgs::MarkerArray ruler;
  visualization_msgs::Marker rulerLine;
  rulerLine.action = visualization_msgs::Marker::ADD;
  rulerLine.ns = QStringLiteral("ruler_line").toStdString();
  rulerLine.id = 3;
  rulerLine.type = visualization_msgs::Marker::LINE_STRIP;
  geometry_msgs::Point firstPoint;
  firstPoint.x = 0.0;
  firstPoint.y = 0.0;
  geometry_msgs::Point secondPoint;
  secondPoint.x = 3.0;
  secondPoint.y = 4.0;
  rulerLine.points.push_back(firstPoint);
  rulerLine.points.push_back(secondPoint);
  rulerLine.scale.x = 0.05;
  rulerLine.color.r = 0.0f;
  rulerLine.color.g = 1.0f;
  rulerLine.color.b = 0.0f;
  rulerLine.color.a = 1.0f;
  ruler.markers.push_back(rulerLine);
  ant_ui::compat::markerArrayHandler()("ruler_measure_markers", ruler);
  EXPECT_EQ(view->markerCount(ant_ui::view::MarkerLayer::Measure), 1)
      << "标尺测距 Marker 应进入 Measure 层";
  EXPECT_EQ(view->markerCount(ant_ui::view::MarkerLayer::Base), base)
      << "测距 Marker 不得影响底图";
  EXPECT_EQ(view->markerCount(ant_ui::view::MarkerLayer::Overlay), 0);
  EXPECT_EQ(view->markerCount(ant_ui::view::MarkerLayer::Preview), 0);
}

/** @brief 从 nodes.json 取当前楼层前两个站点（世界坐标）。 */
bool firstTwoNodes(const QString& directory, QPointF* first, QPointF* second)
{
  QFile file(QDir(directory).filePath(QStringLiteral("nodes.json")));
  if (!file.open(QIODevice::ReadOnly))
  {
    return false;
  }
  const QJsonArray nodes =
      QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("nodes")).toArray();
  int found = 0;
  for (const QJsonValue& value : nodes)
  {
    const QJsonObject node = value.toObject();
    if (node.value(QStringLiteral("floor")).toInt(1) != 1)
    {
      continue;
    }
    const QJsonObject position = node.value(QStringLiteral("position")).toObject();
    const QPointF point(position.value(QStringLiteral("x")).toDouble(),
                        position.value(QStringLiteral("y")).toDouble());
    if (found == 0)
    {
      *first = point;
    }
    else if (found == 1)
    {
      *second = point;
      return true;
    }
    ++found;
  }
  return false;
}

/** @brief 按 nodes.json 顺序返回前 count 个站点 ID（供站点属性页测试选中）。 */
QStringList firstNodeIds(const QString& directory, int count)
{
  QStringList ids;
  QFile file(QDir(directory).filePath(QStringLiteral("nodes.json")));
  if (!file.open(QIODevice::ReadOnly))
  {
    return ids;
  }
  const QJsonArray nodes =
      QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("nodes")).toArray();
  for (const QJsonValue& value : nodes)
  {
    const QString id = value.toObject().value(QStringLiteral("id")).toString();
    if (id.isEmpty())
    {
      continue;
    }
    ids.push_back(id);
    if (ids.size() >= count)
    {
      break;
    }
  }
  return ids;
}

/** @brief 按 nodes.json 顺序返回指定楼层的前 count 个站点 ID。 */
QStringList nodeIdsForFloor(const QString& directory, int floor, int count)
{
  QStringList ids;
  QFile file(QDir(directory).filePath(QStringLiteral("nodes.json")));
  if (!file.open(QIODevice::ReadOnly))
  {
    return ids;
  }
  const QJsonArray nodes =
      QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("nodes")).toArray();
  for (const QJsonValue& value : nodes)
  {
    const QJsonObject node = value.toObject();
    if (node.value(QStringLiteral("floor")).toInt(1) != floor)
    {
      continue;
    }
    const QString id = node.value(QStringLiteral("id")).toString();
    if (id.isEmpty())
    {
      continue;
    }
    ids.push_back(id);
    if (ids.size() >= count)
    {
      break;
    }
  }
  return ids;
}

/** @brief 读取地图目录下的 edges.json 边数组（路线页测试共用）。 */
QJsonArray edgesArrayForDirectory(const QString& directory)
{
  QFile file(QDir(directory).filePath(QStringLiteral("edges.json")));
  if (!file.open(QIODevice::ReadOnly))
  {
    return QJsonArray();
  }
  return QJsonDocument::fromJson(file.readAll())
      .object()
      .value(QStringLiteral("edges"))
      .toArray();
}

int edgeCountForDirectory(const QString& directory)
{
  return edgesArrayForDirectory(directory).size();
}

/** @brief 任一端点命中 nodeIds 的边数量，与路线页“关联路线”语义一致。 */
int edgeCountTouchingNodes(const QString& directory, const QStringList& nodeIds)
{
  QSet<QString> selected;
  for (const QString& id : nodeIds)
  {
    selected.insert(id);
  }
  int count = 0;
  for (const QJsonValue& value : edgesArrayForDirectory(directory))
  {
    const QJsonObject edge = value.toObject();
    if (selected.contains(edge.value(QStringLiteral("from")).toString()) ||
        selected.contains(edge.value(QStringLiteral("to")).toString()))
    {
      ++count;
    }
  }
  return count;
}

/** @brief 第一条端点命中 nodeId 的边记录；没有返回空对象。 */
QJsonObject firstEdgeTouchingNode(const QString& directory, const QString& nodeId)
{
  for (const QJsonValue& value : edgesArrayForDirectory(directory))
  {
    const QJsonObject edge = value.toObject();
    if (edge.value(QStringLiteral("from")).toString() == nodeId ||
        edge.value(QStringLiteral("to")).toString() == nodeId)
    {
      return edge;
    }
  }
  return QJsonObject();
}

/** @brief edges.json 的 id 文本（整数/字符串路线 ID 均可）。 */
QString edgeIdTextFromRecord(const QJsonObject& edge)
{
  const QJsonValue id = edge.value(QStringLiteral("id"));
  return id.isString() ? id.toString() : QString::number(id.toInt());
}

/** @brief nodes.json 编码记录里的 yaw（弧度），用于核对相对方向对齐。 */
double nodeYawRadians(const QJsonObject& record)
{
  const QJsonObject quaternion = record.value(QStringLiteral("quaternion")).toObject();
  forklift_nav::jsonv2::JsonQuaternion q;
  q.x = quaternion.value(QStringLiteral("x")).toDouble();
  q.y = quaternion.value(QStringLiteral("y")).toDouble();
  q.z = quaternion.value(QStringLiteral("z")).toDouble();
  q.w = quaternion.value(QStringLiteral("w")).toDouble(1.0);
  return forklift_nav::jsonv2::jsonQuaternionYaw(q);
}

/** @brief nodes.json 编码记录的 XY 坐标。 */
QPointF nodePosition(const QJsonObject& record)
{
  const QJsonObject position = record.value(QStringLiteral("position")).toObject();
  return QPointF(position.value(QStringLiteral("x")).toDouble(),
                 position.value(QStringLiteral("y")).toDouble());
}

/** @brief nodes.json 编码记录的 Z 坐标。 */
double nodeZ(const QJsonObject& record)
{
  return record.value(QStringLiteral("position")).toObject()
      .value(QStringLiteral("z")).toDouble();
}

/** @brief 通过站点属性写回接口把测试站点摆到指定 XY（用于几何排序/间隔测试构造）。 */
bool setNodePosition(forklift_nav::JsonEditorWidget* editor, const QString& nodeId,
                     double x, double y, QString* error)
{
  if (editor == nullptr)
  {
    return false;
  }
  QJsonObject record = editor->nodeRecord(nodeId);
  if (record.isEmpty())
  {
    return false;
  }
  QJsonObject position = record.value(QStringLiteral("position")).toObject();
  position.insert(QStringLiteral("x"), x);
  position.insert(QStringLiteral("y"), y);
  record.insert(QStringLiteral("position"), position);
  return editor->applyStationRecord(nodeId, record, error);
}

/** @brief bindings.json 中第一个带属性的站点 ID；没有返回空。 */
QString firstBoundNodeId(const QString& directory)
{
  QFile file(QDir(directory).filePath(QStringLiteral("bindings.json")));
  if (!file.open(QIODevice::ReadOnly))
  {
    return QString();
  }
  const QJsonArray bindings = QJsonDocument::fromJson(file.readAll())
                                  .object()
                                  .value(QStringLiteral("bindings"))
                                  .toArray();
  for (const QJsonValue& value : bindings)
  {
    const QString pointId = value.toObject().value(QStringLiteral("pointId")).toString();
    if (!pointId.isEmpty())
    {
      return pointId;
    }
  }
  return QString();
}

TEST(CanvasShim, ForwardsTabKey)
{
  forklift_nav::RvizEmbedWidget canvas;
  canvas.resize(300, 200);

  int key = 0;
  QObject::connect(&canvas, &forklift_nav::RvizEmbedWidget::keyPressedSignal, &canvas,
                   [&key](int pressed, Qt::KeyboardModifiers) { key = pressed; });

  auto* view = canvas.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(view, nullptr);

  // Tab 必须先被替身拦下（否则 Qt 会拿去切焦点，工具的快速建路径就失效）。
  QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  QApplication::sendEvent(view, &tab);
  EXPECT_EQ(key, static_cast<int>(Qt::Key_Tab));
}

TEST(JsonEditorPage, TabCreatesStraightPathsBetweenSelectedNodes)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QPointF first;
  QPointF second;
  ASSERT_TRUE(firstTwoNodes(sample, &first, &second));

  // 先复制到临时目录：整个用例只打开一次地图（再次打开会因未保存改动弹模态框）。
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  QFile original(QDir(sample).filePath(QStringLiteral("edges.json")));
  ASSERT_TRUE(original.open(QIODevice::ReadOnly));
  const int baseline = QJsonDocument::fromJson(original.readAll())
                           .object()
                           .value(QStringLiteral("edges"))
                           .toArray()
                           .size();
  original.close();

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(200);

  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(view, nullptr);

  // 让两个站点都落在可视区，再用 Ctrl+左键逐个选中（工具的“自定义选择”）。
  view->camera().setCenter((first.x() + second.x()) * 0.5, (first.y() + second.y()) * 0.5);
  view->camera().setScale(4.0);
  const QPoint a = view->camera().worldToScreen(first).toPoint();
  const QPoint b = view->camera().worldToScreen(second).toPoint();
  ASSERT_TRUE(view->rect().contains(a));
  ASSERT_TRUE(view->rect().contains(b));

  const auto ctrlClick = [view](const QPoint& pos) {
    QMouseEvent press(QEvent::MouseButtonPress, pos, view->mapToGlobal(pos), Qt::LeftButton,
                      Qt::LeftButton, Qt::ControlModifier);
    QApplication::sendEvent(view, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, pos, view->mapToGlobal(pos), Qt::LeftButton,
                        Qt::NoButton, Qt::ControlModifier);
    QApplication::sendEvent(view, &release);
  };
  ctrlClick(a);
  ctrlClick(b);
  pumpEvents(100);

  // 选中 ≥2 个站点后按 Tab：工具立刻建立一条直线路径。
  QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  QApplication::sendEvent(view, &tab);
  pumpEvents(200);

  ASSERT_TRUE(page.save(&error)) << error.toStdString();

  QFile edges(QDir(temp.path()).filePath(QStringLiteral("edges.json")));
  ASSERT_TRUE(edges.open(QIODevice::ReadOnly));
  const int after = QJsonDocument::fromJson(edges.readAll())
                        .object()
                        .value(QStringLiteral("edges"))
                        .toArray()
                        .size();
  EXPECT_GT(after, baseline) << "按 Tab 后应新增一条直线路径";
}

TEST(JsonEditorPage, CurveControlDragMovesControlPointWithoutBoxSelection)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  pumpEvents(200);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  auto* manager = editor->findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(manager, nullptr);
  ASSERT_NE(manager->addCurvePathAction(), nullptr);
  manager->addCurvePathAction()->trigger();
  pumpEvents(200);

  auto* panel = editor->findChild<QFrame*>(QStringLiteral("jsonCurvePanel"));
  ASSERT_NE(panel, nullptr) << "缺少曲线路径编辑面板";
  ASSERT_TRUE(panel->isVisible()) << "触发添加曲线路径后面板应可见";

  // 面板里唯一标题以“控制点”开头的组：网格第 0/1 行分别是 CP1/CP2，第 2/4 列是 X/Y。
  QDoubleSpinBox* cp1x = nullptr;
  QDoubleSpinBox* cp1y = nullptr;
  for (QGroupBox* group : panel->findChildren<QGroupBox*>())
  {
    if (!group->title().startsWith(QStringLiteral("控制点")))
    {
      continue;
    }
    auto* grid = qobject_cast<QGridLayout*>(group->layout());
    if (grid == nullptr)
    {
      continue;
    }
    const auto spinAt = [grid](int row, int column) -> QDoubleSpinBox* {
      QLayoutItem* item = grid->itemAtPosition(row, column);
      return item != nullptr ? qobject_cast<QDoubleSpinBox*>(item->widget()) : nullptr;
    };
    cp1x = spinAt(0, 2);
    cp1y = spinAt(0, 4);
    break;
  }
  ASSERT_NE(cp1x, nullptr) << "缺少控制点 1 的 X 输入框";
  ASSERT_NE(cp1y, nullptr) << "缺少控制点 1 的 Y 输入框";

  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(view, nullptr);
  ASSERT_GT(view->width(), 200);
  ASSERT_TRUE(view->isCurveControlModeActive()) << "面板打开时视图应处于曲线编辑模式";

  auto* cancel = panel->findChild<QPushButton*>(QStringLiteral("cancelBtn"));
  ASSERT_NE(cancel, nullptr);

  view->camera().setViewport(QSizeF(view->width(), view->height()));
  const QPointF cp1(cp1x->value(), cp1y->value());
  const QPointF target(cp1.x() + 2.0, cp1.y());
  view->camera().setScale(40.0);
  view->camera().setCenter(cp1.x(), cp1.y());
  const QPoint start = view->camera().worldToScreen(cp1).toPoint();
  const QPoint end = view->camera().worldToScreen(target).toPoint();
  ASSERT_TRUE(view->rect().contains(start)) << "控制点应落在可视区内";
  ASSERT_TRUE(view->rect().contains(end)) << "拖动目标应落在可视区内";

  int boxStarts = 0;
  QObject::connect(view, &ant_ui::view::IMapView::boxSelectStarted, view,
                   [&boxStarts](const QPoint&) { ++boxStarts; });

  const auto sendMouse = [view](QEvent::Type type, const QPoint& pos, Qt::MouseButton button,
                                Qt::MouseButtons buttons) {
    QMouseEvent event(type, pos, view->mapToGlobal(pos), button, buttons, Qt::ControlModifier);
    QApplication::sendEvent(view, &event);
  };

  // Ctrl+左键拖 CP1：视图应把本次手势交给控制点，而不是升级为框选。
  sendMouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
  EXPECT_TRUE(view->isCurveControlDragActive()) << "控制点命中后应立即进入拖拽";
  sendMouse(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
  sendMouse(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);
  pumpEvents(50);

  EXPECT_EQ(boxStarts, 0) << "控制点拖拽不得触发框选";
  EXPECT_FALSE(view->isCurveControlDragActive()) << "松手后拖拽状态应清理";
  EXPECT_NEAR(cp1x->value(), target.x(), 0.1) << "面板 X 坐标应跟随拖拽";
  EXPECT_NEAR(cp1y->value(), cp1.y(), 0.1);

  // 取消曲线编辑后，同一 Ctrl+拖动恢复为框选站点。
  cancel->click();
  pumpEvents(100);
  EXPECT_TRUE(panel->isHidden());
  EXPECT_FALSE(view->isCurveControlModeActive());
  const QPoint empty = view->rect().center() + QPoint(40, 40);
  sendMouse(QEvent::MouseButtonPress, empty, Qt::LeftButton, Qt::LeftButton);
  sendMouse(QEvent::MouseMove, empty + QPoint(60, 0), Qt::NoButton, Qt::LeftButton);
  sendMouse(QEvent::MouseButtonRelease, empty + QPoint(60, 0), Qt::LeftButton, Qt::NoButton);
  EXPECT_EQ(boxStarts, 1) << "结束路径编辑后框选快捷键应恢复";
}

TEST(MarkerBuilder, SelectionHighlightIsCompactAndMuted)
{
  using namespace forklift_nav::jsonv2;
  JsonMapDocument document;
  JsonNode node;
  node.id = QStringLiteral("N1");
  node.floor = 1;
  node.position.x = 1.0;
  node.position.y = 2.0;
  document.nodes.append(node);

  JsonRenderOverlay overlay;
  overlay.selectedNodeIds = QStringList{QStringLiteral("N1")};
  const auto array = buildEditorMarkers(document, 1, ros::Time(), overlay,
                                       JsonMarkerRenderMode::Batched);

  bool found = false;
  for (const auto& marker : array.markers)
  {
    if (marker.ns != "json_v2_editor_selection")
    {
      continue;
    }
    found = true;
    EXPECT_LE(marker.scale.x, 0.31) << "选中高亮球不能再盖住相邻站点（原来是 0.5）";
    EXPECT_GT(marker.scale.x, 0.15) << "也不要小到看不见";
    EXPECT_LT(marker.color.g + marker.color.b, 0.6f) << "红球不能是纯亮红";
    EXPECT_GT(marker.color.r, 0.6f) << "仍需保持“红色=选中”的语义";
  }
  EXPECT_TRUE(found) << "选中站点必须产生高亮图元";
}

TEST(MarkerBuilder, SelectionHighlightSizeIsConfigurable)
{
  using namespace forklift_nav::jsonv2;
  // 测试内改的是进程级样式，退出时无条件恢复，避免影响后续用例。
  struct StyleScope
  {
    explicit StyleScope(const JsonMarkerStyle& value) : saved(value) {}
    ~StyleScope() { setMarkerStyle(saved); }
    JsonMarkerStyle saved;
  } restore(markerStyle());

  JsonMapDocument document;
  JsonNode node;
  node.id = QStringLiteral("N1");
  node.floor = 1;
  node.position.x = 1.0;
  node.position.y = 2.0;
  document.nodes.append(node);

  JsonRenderOverlay overlay;
  overlay.selectedNodeIds = QStringList{QStringLiteral("N1")};

  const auto findHighlight = [](const visualization_msgs::MarkerArray& array)
      -> const visualization_msgs::Marker* {
    for (const auto& marker : array.markers)
    {
      if (marker.ns == "json_v2_editor_selection")
      {
        return &marker;
      }
    }
    return nullptr;
  };

  JsonMarkerStyle style = markerStyle();
  style.nodeDiameter = 0.2;
  style.selectionDiameter = 0.8;
  setMarkerStyle(style);

  const auto overlayMarkers =
      buildEditorOverlayMarkers(document, 1, ros::Time(), overlay);
  const visualization_msgs::Marker* highlight = findHighlight(overlayMarkers);
  ASSERT_NE(highlight, nullptr);
  EXPECT_NEAR(highlight->scale.x, 0.8, 1e-6) << "选中高亮球应使用 selectionDiameter";
  EXPECT_NEAR(highlight->scale.y, 0.8, 1e-6);
  EXPECT_NEAR(highlight->scale.z, 0.8, 1e-6);
  EXPECT_GT(highlight->color.r, 0.6f) << "配置尺寸不能改变红色选中语义";
  EXPECT_LT(highlight->color.g + highlight->color.b, 0.6f);

  // selectionDiameter 为 0 时回到 2.5 × 站点直径的自动比例。
  style.selectionDiameter = 0.0;
  setMarkerStyle(style);
  const auto batchedMarkers = buildEditorMarkers(
      document, 1, ros::Time(), overlay, JsonMarkerRenderMode::Batched);
  highlight = findHighlight(batchedMarkers);
  ASSERT_NE(highlight, nullptr);
  EXPECT_NEAR(highlight->scale.x, 0.5, 1e-6) << "未配置时应自动取 2.5 × station_size";
}

TEST(MarkerBuilder, GroupRotatePreviewIsGreyAndSmall)
{
  using namespace forklift_nav::jsonv2;
  JsonMapDocument document;
  JsonRenderOverlay overlay;
  overlay.groupRotateCenterVisible = true;
  overlay.groupRotateOriginPositions.append(JsonPoint{1.0, 2.0, 0.0});
  overlay.groupRotateOriginQuaternions.append(JsonQuaternion());

  // 旋转预览属于叠加层（overlay 话题），不在底图里。
  const auto array = buildEditorOverlayMarkers(document, 1, ros::Time(), overlay);
  bool found = false;
  for (const auto& marker : array.markers)
  {
    if (marker.ns != "json_v2_group_rotate_origin" ||
        marker.type != visualization_msgs::Marker::SPHERE)
    {
      continue;
    }
    found = true;
    // 灰色：三通道接近且都不高；不能是艳蓝/艳红。
    EXPECT_NEAR(marker.color.r, marker.color.g, 0.02f);
    EXPECT_NEAR(marker.color.g, marker.color.b, 0.02f);
    EXPECT_LT(marker.color.r, 0.75f);
    EXPECT_LE(marker.scale.x, 0.2) << "预览点要比站点小球更小";
  }
  EXPECT_TRUE(found) << "整体旋转必须画出原位置预览点";
}

TEST(MarkerBuilder, StockGeometryIsLightAndTranslucent)
{
  using namespace forklift_nav::jsonv2;
  JsonMapDocument document;
  JsonNode node;
  node.id = QStringLiteral("N1");
  node.floor = 1;
  document.nodes.append(node);

  JsonBinding binding;
  binding.pointId = QStringLiteral("N1");
  JsonStockBinding stock;
  JsonGeometry geometry;
  geometry.size.x = 1.0;
  geometry.size.y = 1.0;
  geometry.size.z = 1.0;
  stock.geometry = geometry;
  binding.payload = stock;
  document.bindings.append(binding);

  const auto array = buildEditorMarkers(document, 1, ros::Time(), JsonRenderOverlay(),
                                       JsonMarkerRenderMode::Batched);
  bool found = false;
  for (const auto& marker : array.markers)
  {
    if (marker.ns != "json_v2_editor_stock_geometry")
    {
      continue;
    }
    found = true;
    EXPECT_LT(marker.color.a, 0.3f) << "库位填充要半透明，不能盖住站点与路径";
    EXPECT_GT(marker.color.r + marker.color.g, 1.1f) << "库位要用浅色（原来接近纯蓝）";
    EXPECT_GT(marker.color.b, marker.color.r) << "仍保持偏蓝的库位语义";
  }
  EXPECT_TRUE(found) << "库位绑定必须产生填充图元";
}

TEST(MarkerBuilder, ConnectBoxReachesRendererAsTranslucentOrangeSquare)
{
  using namespace forklift_nav::jsonv2;
  JsonMapDocument document;
  JsonNode node;
  node.id = QStringLiteral("N1");
  node.floor = 1;
  node.position.x = 2.0;
  node.position.y = -1.0;
  document.nodes.append(node);

  JsonBinding binding;
  binding.pointId = QStringLiteral("N1");
  binding.type = QStringLiteral("CONNECT");
  JsonConnectBinding connect;
  JsonConnectModule module;
  module.code = QStringLiteral("door_12");
  module.type = QStringLiteral("door");
  connect.modules.append(module);
  binding.payload = connect;
  document.bindings.append(binding);

  const auto array = buildEditorMarkers(document, 1, ros::Time(), JsonRenderOverlay(),
                                        JsonMarkerRenderMode::Batched);
  const auto markers = ant_ui::view::fromRosMarkerArray(array);
  ant_ui::view::MarkerStore store;
  store.apply(markers);
  const ant_ui::view::MarkerGeometry geometry = store.build();

  ASSERT_EQ(geometry.boxes.size(), 1) << "CONNECT 站点必须生成可绘制的橙色方框";
  const auto& box = geometry.boxes.at(0);
  EXPECT_NEAR(box.color.a, 0.25f, 1e-6f) << "方框必须半透明";
  EXPECT_GT(box.color.r, box.color.g) << "保持橙色（红>绿>蓝）";
  EXPECT_GT(box.color.g, box.color.b);
  const QVector3D center = box.transform.map(QVector3D(0.0f, 0.0f, 0.0f));
  EXPECT_NEAR(center.x(), 2.0f, 1e-5f) << "方框以站点为中心";
  EXPECT_NEAR(center.y(), -1.0f, 1e-5f);
  EXPECT_NEAR(center.z(), 0.02f, 1e-5f);
  EXPECT_NEAR(box.transform.column(0).toVector3D().length(), 1.2f, 1e-5f);
  EXPECT_NEAR(box.transform.column(1).toVector3D().length(), 1.2f, 1e-5f);
  EXPECT_NEAR(box.transform.column(2).toVector3D().length(), 0.05f, 1e-5f);
}

namespace
{

struct EdgeDoc
{
  forklift_nav::jsonv2::JsonMapDocument document;
};

/** 两个站点 + 一条 5 m 直线路径（沿 +X），便于按坐标判断箭头几何。 */
EdgeDoc makeEdgeDoc()
{
  using namespace forklift_nav::jsonv2;
  EdgeDoc result;
  JsonNode from;
  from.id = QStringLiteral("A");
  from.floor = 1;
  JsonNode to;
  to.id = QStringLiteral("B");
  to.floor = 1;
  to.position.x = 5.0;
  result.document.nodes.append(from);
  result.document.nodes.append(to);

  JsonEdge edge;
  edge.from = QStringLiteral("A");
  edge.to = QStringLiteral("B");
  edge.direction = QStringLiteral("ONE");
  result.document.edges.append(edge);
  return result;
}

}  // namespace

TEST(MarkerBuilder, AvoidancePreviewDrawsRangeWithoutNumericLabels)
{
  using namespace forklift_nav::jsonv2;
  EdgeDoc doc = makeEdgeDoc();
  doc.document.edges[0].id = qint64(7);
  JsonAvoidance avoidance;
  avoidance.enabled = true;
  avoidance.left = 0.3;
  avoidance.right = 0.2;
  avoidance.front = 1.0;
  avoidance.rear = 0.4;
  doc.document.edges[0].avoidance = avoidance;
  JsonRenderOverlay overlay;
  overlay.avoidancePreviewEdgeIds.append(edgeIdKey(doc.document.edges[0].id));
  const auto markers = buildEditorOverlayMarkers(doc.document, 1, ros::Time(), overlay);

  int rangeMarkers = 0;
  for (const auto& marker : markers.markers)
  {
    EXPECT_NE(marker.ns, "json_v2_avoidance_preview_labels")
        << "避障范围预览不应再生成数值文字标记";
    if (marker.ns == "json_v2_avoidance_preview")
    {
      ++rangeMarkers;
      EXPECT_EQ(marker.type, static_cast<int>(visualization_msgs::Marker::LINE_LIST));
      EXPECT_FALSE(marker.points.empty());
    }
  }
  EXPECT_GT(rangeMarkers, 0) << "避障范围几何不能一起被删掉";
}

TEST(MarkerBuilder, BatchedArrowShaftMatchesLineWidth)
{
  using namespace forklift_nav::jsonv2;
  EdgeDoc doc = makeEdgeDoc();
  const auto array = buildEditorMarkers(doc.document, 1, ros::Time(), JsonRenderOverlay(),
                                       JsonMarkerRenderMode::Batched);

  double nodeDiameter = -1.0;
  double lineWidth = -1.0;
  const visualization_msgs::Marker* direction = nullptr;
  for (const auto& marker : array.markers)
  {
    if (marker.ns == "json_v2_editor_nodes") nodeDiameter = marker.scale.x;
    else if (marker.ns == "json_v2_editor_edges") lineWidth = marker.scale.x;
    else if (marker.ns == "json_v2_editor_edge_directions") direction = &marker;
  }
  ASSERT_GT(nodeDiameter, 0.0);
  ASSERT_GT(lineWidth, 0.0);
  ASSERT_NE(direction, nullptr) << "单向路径必须画出方向箭头";
  ASSERT_EQ(direction->type, static_cast<int>(visualization_msgs::Marker::TRIANGLE_LIST));
  ASSERT_FALSE(direction->points.empty());

  // 路径沿 +X 从 0 到 5，箭头落在 0.42..0.58 区间内。
  // 头部最宽处的 |y| = 箭头半径；箭体处的 |y| = 箭体半径。
  double maxAbsY = 0.0;
  double shaftMaxAbsY = 0.0;
  double maxX = 0.0;
  for (const auto& point : direction->points)
  {
    maxX = std::max(maxX, point.x);
    maxAbsY = std::max(maxAbsY, std::abs(point.y));
  }
  const double headRadius = maxAbsY;
  // 箭头长度 = 0.78 × 外径（比例取自部署工具实测），据此找箭体起点。
  const double headLength = headRadius * 2.0 * 0.78;
  const double neckX = maxX - headLength;
  for (const auto& point : direction->points)
  {
    if (point.x < neckX - 1e-6)
    {
      shaftMaxAbsY = std::max(shaftMaxAbsY, std::abs(point.y));
    }
  }

  const double headDiameter = headRadius * 2.0;
  const double shaftDiameter = shaftMaxAbsY * 2.0;
  // 比例取自部署工具（rviz）实测：外径 ≈ 1.08 × 站点，路线 ≈ 0.20 × 站点。
  // 箭体不单独画：路线本身就是箭体（`kDirectionArrowShaftWidth = 0`），
  // 因此"箭体与路线等宽"由几何保证，而不是靠两条独立图元对齐。
  EXPECT_NEAR(nodeDiameter, 0.12, 0.005);
  EXPECT_NEAR(headDiameter, nodeDiameter * 1.08, 0.01);
  EXPECT_NEAR(lineWidth, nodeDiameter * 0.20, 0.005);
  EXPECT_NEAR(shaftDiameter, 0.0, 1e-4)
      << "箭头只画三角头，箭体由路线（世界线宽的四边形）承担";
}

TEST(MarkerBuilder, LegacyArrowShaftMatchesLineWidth)
{
  using namespace forklift_nav::jsonv2;
  EdgeDoc doc = makeEdgeDoc();
  const auto array = buildEditorMarkers(doc.document, 1, ros::Time(), JsonRenderOverlay(),
                                       JsonMarkerRenderMode::Legacy);

  double nodeDiameter = -1.0;
  double lineWidth = -1.0;
  double shaftDiameter = -1.0;
  double headDiameter = -1.0;
  double headLength = -1.0;
  for (const auto& marker : array.markers)
  {
    if (marker.ns == "json_v2_editor_nodes") nodeDiameter = marker.scale.x;
    else if (marker.ns == "json_v2_editor_edges") lineWidth = marker.scale.x;
    else if (marker.ns == "json_v2_editor_edge_directions" &&
             marker.type == static_cast<int>(visualization_msgs::Marker::ARROW))
    {
      // ARROW: x = 箭体直径，y = 箭头直径，z = 箭头长度
      shaftDiameter = marker.scale.x;
      headDiameter = marker.scale.y;
      headLength = marker.scale.z;
    }
  }
  ASSERT_GT(nodeDiameter, 0.0);
  ASSERT_GT(lineWidth, 0.0);
  ASSERT_GT(headDiameter, 0.0);
  EXPECT_NEAR(headDiameter, nodeDiameter * 1.08, 0.01) << "外径与部署工具实测比例一致";
  EXPECT_NEAR(headLength, headDiameter * 0.78, 0.01) << "长度/外径 = 0.78（工具实测）";
  EXPECT_NEAR(shaftDiameter, 0.0, 1e-6)
      << "ARROW 的箭体直径为 0：路线四边形就是箭体，天然等宽";
}

TEST(MarkerBuilder, CurvedArrowDoesNotDrawAnOversizedShaft)
{
  using namespace forklift_nav::jsonv2;
  EdgeDoc doc = makeEdgeDoc();
  JsonCurve curve;
  curve.sampleDistance = 0.2;
  curve.controlPoints = QVector<JsonPoint>{JsonPoint{1.5, 1.2, 0.0},
                                           JsonPoint{3.5, 1.2, 0.0}};
  doc.document.edges[0].curve = curve;

  for (const JsonMarkerRenderMode mode :
       {JsonMarkerRenderMode::Batched, JsonMarkerRenderMode::Legacy})
  {
    const auto array = buildEditorMarkers(
        doc.document, 1, ros::Time(), JsonRenderOverlay(), mode);
    const visualization_msgs::Marker* head = nullptr;
    for (const auto& marker : array.markers)
    {
      if (marker.ns == "json_v2_editor_edge_direction_shafts")
      {
        EXPECT_TRUE(marker.points.empty())
            << "曲线箭体由路线承担；零宽箭体不能输出线段，否则画布会回退成 0.05 m 粗线";
      }
      if (marker.ns == "json_v2_editor_edge_directions" &&
          marker.type == static_cast<int>(visualization_msgs::Marker::TRIANGLE_LIST))
      {
        head = &marker;
      }
    }
    ASSERT_NE(head, nullptr) << "曲线方向箭头的三角头仍须存在";
    ASSERT_FALSE(head->points.empty());

    // 端到端：MarkerArray → MarkerStore。零宽箭体不再变成一条 0.05 m 宽的紫线；
    // 曲线路径本身仍以 LINE_STRIP 存在（route_color、路线线宽）。
    ant_ui::view::MarkerStore store;
    store.apply(ant_ui::view::fromRosMarkerArray(array));
    const ant_ui::view::MarkerGeometry geometry = store.build();
    EXPECT_TRUE(geometry.lineList.isEmpty())
        << "曲线箭头不应额外生成 LINE_LIST 箭体（路线四边形/折线才是箭体）";
    EXPECT_FALSE(geometry.lineStrips.isEmpty()) << "曲线路线本身不能消失";
    EXPECT_FALSE(geometry.triangles.isEmpty()) << "曲线箭头三角头不能消失";
  }
}

TEST(MarkerBuilder, ConfigurableStationLineAndLabelSizes)
{
  using namespace forklift_nav::jsonv2;
  const JsonMarkerStyle previous = markerStyle();
  JsonMarkerStyle style;
  style.nodeDiameter = 0.24;
  style.edgeLineWidth = 0.06;
  style.labelTextHeight = 0.7;
  setMarkerStyle(style);

  EdgeDoc doc = makeEdgeDoc();
  const auto array = buildEditorMarkers(doc.document, 1, ros::Time(), JsonRenderOverlay(),
                                        JsonMarkerRenderMode::Batched);
  double nodeDiameter = -1.0;
  double lineWidth = -1.0;
  double labelHeight = -1.0;
  for (const auto& marker : array.markers)
  {
    if (marker.ns == "json_v2_editor_nodes") nodeDiameter = marker.scale.x;
    else if (marker.ns == "json_v2_editor_edges") lineWidth = marker.scale.x;
    else if (marker.ns == "json_v2_editor_labels") labelHeight = marker.scale.z;
  }
  EXPECT_NEAR(nodeDiameter, 0.24, 1e-6) << "站点大小来自 JsonMarkerStyle";
  EXPECT_NEAR(lineWidth, 0.06, 1e-6) << "路线线宽来自 JsonMarkerStyle";
  EXPECT_NEAR(labelHeight, 0.7, 1e-6) << "标签文字高度来自 JsonMarkerStyle";

  setMarkerStyle(previous);
}

TEST(MarkerBuilder, StationLabelsShowIdAndName)
{
  using namespace forklift_nav::jsonv2;
  EdgeDoc doc = makeEdgeDoc();
  doc.document.nodes[0].name = QStringLiteral("站点A");
  doc.document.nodes[1].name = QStringLiteral("B");  // 名称与 ID 相同，不重复显示

  const auto array = buildEditorMarkers(doc.document, 1, ros::Time(), JsonRenderOverlay(),
                                        JsonMarkerRenderMode::Batched);
  QStringList labels;
  for (const auto& marker : array.markers)
  {
    if (marker.ns == "json_v2_editor_labels")
    {
      labels.append(QString::fromStdString(marker.text));
    }
  }
  EXPECT_TRUE(labels.contains(QStringLiteral("A(站点A)")))
      << "有名称时画布标签应同时显示站点 ID";
  EXPECT_TRUE(labels.contains(QStringLiteral("B")))
      << "名称与 ID 相同时只显示一次";
}

TEST(MarkerBuilder, StationLabelsSurviveAllZooms)
{
  // 端到端：站点标签从 Marker 生成器一路走到屏幕排版，缩到全景也不能消失。
  using namespace forklift_nav::jsonv2;
  EdgeDoc doc = makeEdgeDoc();
  const auto array = buildEditorMarkers(doc.document, 1, ros::Time(), JsonRenderOverlay(),
                                        JsonMarkerRenderMode::Batched);
  const auto markers = ant_ui::view::fromRosMarkerArray(array);
  ant_ui::view::MarkerStore store;
  store.apply(markers);
  const ant_ui::view::MarkerGeometry geometry = store.build();

  ASSERT_EQ(geometry.texts.size(), 2) << "两个站点都必须产生文字标签";
  bool sawA = false;
  bool sawB = false;
  for (const auto& text : geometry.texts)
  {
    sawA = sawA || text.text == QStringLiteral("A");
    sawB = sawB || text.text == QStringLiteral("B");
  }
  EXPECT_TRUE(sawA);
  EXPECT_TRUE(sawB);

  // ≈ 5.5 px/m × 0.35 m ≈ 1.9 px 世界字高：必须被抬到 10 px 绘制，而不是丢弃。
  ant_ui::view::Camera wide;
  wide.setViewport(QSizeF(800.0, 600.0));
  wide.focusOnRegion(QRectF(-50.0, -50.0, 110.0, 110.0), 0.0);
  ant_ui::view::clearTextMetricsCache();
  const auto widePlacements =
      ant_ui::view::layoutTexts(geometry.texts, wide, QRect(0, 0, 800, 600), 1.0);
  ASSERT_EQ(widePlacements.size(), 2) << "全景下站点 ID 不能消失";
  for (const auto& placement : widePlacements)
  {
    EXPECT_EQ(placement.pixelSize, ant_ui::view::kMinTextPixelSize);
    EXPECT_FALSE(placement.text.isEmpty());
  }

  // 放大后字号应大于下限，证明下限只在缩小时生效。
  ant_ui::view::Camera close;
  close.setViewport(QSizeF(800.0, 600.0));
  close.focusOnRegion(QRectF(-1.0, -1.0, 7.0, 7.0), 0.0);
  const auto closePlacements =
      ant_ui::view::layoutTexts(geometry.texts, close, QRect(0, 0, 800, 600), 1.0);
  ASSERT_EQ(closePlacements.size(), 2);
  for (const auto& placement : closePlacements)
  {
    EXPECT_GT(placement.pixelSize, ant_ui::view::kMinTextPixelSize);
  }
}

TEST(CanvasShim, LineWidthReachesGeometry)
{
  // rviz 用 scale.x 表示线宽；渲染层必须把它带到顶点上，
  // 否则路线与箭头箭体无法等宽。
  ant_ui::view::MapMarker marker;
  marker.ns = QStringLiteral("test");
  marker.id = 1;
  marker.shape = ant_ui::view::MarkerShape::LineList;
  marker.scale = QVector3D(0.08f, 0.08f, 0.08f);
  marker.points = {QVector3D(0, 0, 0), QVector3D(1, 0, 0)};

  ant_ui::view::MarkerStore store;
  store.apply({marker});
  const ant_ui::view::MarkerGeometry geometry = store.build();
  ASSERT_EQ(geometry.lineList.size(), 2);
  for (const auto& vertex : geometry.lineList)
  {
    EXPECT_FLOAT_EQ(vertex.width, 0.08f);
  }
}

TEST(GlMapView, HidesTinyArrowsAtWideZoom)
{
  using ant_ui::view::GlMapView;
  // 一枚 0.08 m 箭头、0.04 m 箭头长（0.42..0.58 之间约 0.8 m 的段）
  const double head = 0.08;
  const double length = 0.6;

  // 全景（约 5 px/m）：箭头只有 0.4 px —— 应该隐藏。
  EXPECT_FALSE(GlMapView::arrowVisibleAtScale(head, length, 5.0));
  // 中等缩放（50 px/m）：头 4 px、长 30 px —— 应该画出来。
  EXPECT_TRUE(GlMapView::arrowVisibleAtScale(head, length, 50.0));
  // 放大（200 px/m）：显然要画。
  EXPECT_TRUE(GlMapView::arrowVisibleAtScale(head, length, 200.0));
  // 退化输入不应意外显示。
  EXPECT_FALSE(GlMapView::arrowVisibleAtScale(0.0, length, 100.0));
  EXPECT_FALSE(GlMapView::arrowVisibleAtScale(head, 0.0, 100.0));
  EXPECT_FALSE(GlMapView::arrowVisibleAtScale(head, length, 0.0));
}

TEST(LineGeometry, ExpandsSegmentIntoTwoTriangles)
{
  ant_ui::view::LineVertex a;
  a.position = QVector3D(0.0f, 0.0f, 0.0f);
  a.color = ant_ui::view::Rgba{0.2f, 0.9f, 0.3f, 1.0f};
  a.width = 0.1f;
  ant_ui::view::LineVertex b;
  b.position = QVector3D(2.0f, 0.0f, 0.0f);
  b.color = a.color;
  b.width = 0.1f;

  ant_ui::view::LineExpandOptions options;
  options.extendCap = false;
  QVector<ant_ui::view::TriangleVertex> out;
  ant_ui::view::appendLineListQuads({a, b}, options, &out);

  ASSERT_EQ(out.size(), 6) << "一段线 = 两个三角形";
  // 线宽 0.1 → 半宽 0.05，法向沿 ±Y；端点不外扩时 x 恰为 0 与 2。
  float maxAbsY = 0.0f;
  for (const auto& vertex : out)
  {
    maxAbsY = std::max(maxAbsY, std::abs(vertex.position.y()));
    EXPECT_GE(vertex.position.x(), -1e-5f);
    EXPECT_LE(vertex.position.x(), 2.0f + 1e-5f);
  }
  EXPECT_NEAR(maxAbsY, 0.05f, 1e-5f) << "四边形的半宽必须等于线宽的一半";
}

TEST(LineGeometry, CapExtensionFillsCorners)
{
  ant_ui::view::LineVertex a;
  a.position = QVector3D(0.0f, 0.0f, 0.0f);
  a.width = 0.2f;
  ant_ui::view::LineVertex b;
  b.position = QVector3D(1.0f, 0.0f, 0.0f);
  b.width = 0.2f;

  ant_ui::view::LineExpandOptions options;
  options.extendCap = true;
  QVector<ant_ui::view::TriangleVertex> out;
  ant_ui::view::appendLineListQuads({a, b}, options, &out);

  ASSERT_EQ(out.size(), 6);
  float minX = 1e9f;
  float maxX = -1e9f;
  for (const auto& vertex : out)
  {
    minX = std::min(minX, vertex.position.x());
    maxX = std::max(maxX, vertex.position.x());
  }
  // 外扩半个线宽 0.1，因此 x 覆盖 [-0.1, 1.1]，拐角处不会露缝。
  EXPECT_NEAR(minX, -0.1f, 1e-5f);
  EXPECT_NEAR(maxX, 1.1f, 1e-5f);
}

TEST(LineGeometry, HonorsMinimumWidthAndSkipsDegenerate)
{
  ant_ui::view::LineVertex a;
  a.position = QVector3D(0.0f, 0.0f, 0.0f);
  a.width = 0.0f;  // 未给出线宽
  ant_ui::view::LineVertex b;
  b.position = QVector3D(1.0f, 1.0f, 0.0f);
  b.width = 0.0f;

  ant_ui::view::LineExpandOptions options;
  options.minWorldWidth = 0.04f;  // 全景时按像素下限抬到 4 cm
  QVector<ant_ui::view::TriangleVertex> out;
  ant_ui::view::appendLineListQuads({a, b}, options, &out);
  ASSERT_EQ(out.size(), 6);
  float maxDist = 0.0f;
  for (const auto& vertex : out)
  {
    // 半宽 0.02，法向垂直于 (1,1)/√2
    const float dx = vertex.position.x() - 0.5f;
    const float dy = vertex.position.y() - 0.5f;
    maxDist = std::max(maxDist, std::hypot(dx, dy));
  }
  EXPECT_GT(maxDist, 0.0f) << "即使上游没给线宽，也要按下限画出可见的线";

  // 零长度线段不产生几何（避免退化三角形）。
  QVector<ant_ui::view::TriangleVertex> degenerate;
  ant_ui::view::appendLineListQuads({a, a}, options, &degenerate);
  EXPECT_TRUE(degenerate.isEmpty());
}

// ------------------------------------------------- 车体回写（冲突检测）--

namespace
{

/** @brief 准备“车体目录 + 本地缓存目录”各一份相同的地图文件。 */
bool prepareMirrorDirectories(const QString& sample, QTemporaryDir* remote, QTemporaryDir* cache)
{
  if (!QDir(sample).exists() || !remote->isValid() || !cache->isValid())
  {
    return false;
  }
  return copyJsonFiles(sample, remote->path()) && copyJsonFiles(sample, cache->path());
}

QHash<QString, QByteArray> snapshotOf(const QString& directory)
{
  QHash<QString, QByteArray> snapshot;
  for (const QString& name : forklift_nav::jsonv2::JsonMapWorkspace::fileNames())
  {
    QFile file(QDir(directory).filePath(name));
    snapshot.insert(name, file.open(QIODevice::ReadOnly)
                               ? QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256)
                               : QByteArray());
  }
  return snapshot;
}

}  // namespace

TEST(JsonEditorPage, RemoteUploadSendsOnlyChangedFiles)
{
  const QString sample = sampleMapDirectory();
  QTemporaryDir remote;
  QTemporaryDir cache;
  if (!prepareMirrorDirectories(sample, &remote, &cache))
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QHash<QString, QByteArray> snapshot = snapshotOf(cache.path());

  const QString changed = QStringLiteral("nodes.json");
  const QByteArray original = [&]() {
    QFile file(QDir(cache.path()).filePath(changed));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
  }();
  ASSERT_FALSE(original.isEmpty());

  const QByteArray edited = original + QByteArrayLiteral("\n");
  {
    QFile file(QDir(cache.path()).filePath(changed));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(edited);
  }

  ant_ui::view::LocalFs fs(remote.path());
  const auto result = ant_ui::tool::JsonEditorPage::uploadChangedFilesTo(
      &fs, remote.path(), cache.path(), &snapshot);
  EXPECT_TRUE(result.error.isEmpty()) << result.error.toStdString();
  EXPECT_TRUE(result.conflictFile.isEmpty());
  EXPECT_EQ(result.written, 1) << "只应回写改动过的文件";

  {
    QFile file(QDir(remote.path()).filePath(changed));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), edited);
  }
  // 快照必须跟上，否则下次保存会重复回写（并把自己判成冲突）。
  EXPECT_EQ(snapshot.value(changed),
            QCryptographicHash::hash(edited, QCryptographicHash::Sha256));
}

TEST(JsonEditorPage, RemoteUploadSupportsRootDirectory)
{
  // bus.yaml 的 fs_root 本身可能就是一张地图：remoteDirectory 允许为空，
  // 此时回写路径是相对 fs_root 的纯文件名，不能拼成 "/nodes.json"。
  const QString sample = sampleMapDirectory();
  QTemporaryDir remote;
  QTemporaryDir cache;
  if (!prepareMirrorDirectories(sample, &remote, &cache))
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QHash<QString, QByteArray> snapshot = snapshotOf(cache.path());
  const QString changed = QStringLiteral("nodes.json");
  QByteArray edited;
  {
    QFile file(QDir(cache.path()).filePath(changed));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    edited = file.readAll() + QByteArrayLiteral("\n");
  }
  {
    QFile file(QDir(cache.path()).filePath(changed));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(edited);
  }

  ant_ui::view::LocalFs fs(remote.path());
  const auto result = ant_ui::tool::JsonEditorPage::uploadChangedFilesTo(
      &fs, QString(), cache.path(), &snapshot);
  EXPECT_TRUE(result.error.isEmpty()) << result.error.toStdString();
  EXPECT_EQ(result.written, 1);

  QFile file(QDir(remote.path()).filePath(changed));
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_EQ(file.readAll(), edited);
}

TEST(JsonEditorPage, RemoteUploadDetectsConflict)
{
  const QString sample = sampleMapDirectory();
  QTemporaryDir remote;
  QTemporaryDir cache;
  if (!prepareMirrorDirectories(sample, &remote, &cache))
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QHash<QString, QByteArray> snapshot = snapshotOf(cache.path());

  const QString name = QStringLiteral("edges.json");
  // 车体侧被别人改过
  const QByteArray remoteEdited = QByteArrayLiteral("{\"edges\":[],\"note\":\"别人改的\"}");
  {
    QFile file(QDir(remote.path()).filePath(name));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(remoteEdited);
  }
  // 本地也改了
  const QByteArray localEdited = QByteArrayLiteral("{\"edges\":[],\"note\":\"我改的\"}");
  {
    QFile file(QDir(cache.path()).filePath(name));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(localEdited);
  }

  ant_ui::view::LocalFs fs(remote.path());
  const auto result = ant_ui::tool::JsonEditorPage::uploadChangedFilesTo(
      &fs, remote.path(), cache.path(), &snapshot);
  EXPECT_EQ(result.conflictFile, name) << "必须拒绝覆盖车体侧已经变化的文件";
  EXPECT_EQ(result.written, 0);
  EXPECT_TRUE(result.error.isEmpty()) << "冲突不是普通失败，要能区分";

  // 车体内容保持不变（本地改动留在缓存里等用户处理）
  {
    QFile file(QDir(remote.path()).filePath(name));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), remoteEdited);
  }
  // 快照不前进，下次保存仍会报冲突而不是静默覆盖
  EXPECT_NE(snapshot.value(name),
            QCryptographicHash::hash(localEdited, QCryptographicHash::Sha256));
}

// --------------------------- 切换文件来源（Ctrl+S / 另存为 / 打开导入）--

TEST(JsonEditorPage, SwitchFileScopeActionTogglesOffline)
{
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(80);

  auto* action = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  ASSERT_NE(action, nullptr) << "缺少「切换车体文件/切换本机文件」action";
  EXPECT_EQ(action->text(), QStringLiteral("切换本机文件"))
      << "默认来源是车体文件";
  EXPECT_FALSE(action->isCheckable());
  EXPECT_TRUE(action->isEnabled());
  // 需求 2：默认隐藏（deployment.show_file_scope_switch=false）：不把 action
  // 放进顶栏；action 本身保持可用，程序化切换/测试照常工作。
  auto* bar = page.findChild<QToolBar*>(QStringLiteral("deployToolActionBar"));
  ASSERT_NE(bar, nullptr);
  EXPECT_EQ(bar->widgetForAction(action), nullptr) << "来源切换按钮默认必须隐藏";

  // 未连接车体也必须能连续切换：只切来源，暂不选择车体目录。
  action->trigger();
  pumpEvents(20);
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Local);
  EXPECT_EQ(action->text(), QStringLiteral("切换车体文件"));
  EXPECT_TRUE(action->isEnabled());

  action->trigger();
  pumpEvents(20);
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Vehicle);
  EXPECT_EQ(action->text(), QStringLiteral("切换本机文件"));
  EXPECT_TRUE(action->isEnabled());

  action->trigger();
  pumpEvents(20);
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Local);
  EXPECT_EQ(action->text(), QStringLiteral("切换车体文件"));
  EXPECT_TRUE(action->isEnabled());

  // 打开本机地图后仍可离线切到车体，再立即切回本机，不弹目录/不重复另存。
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir local;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));
  QString error;
  ASSERT_TRUE(page.openDirectory(local.path(), &error)) << error.toStdString();
  EXPECT_EQ(action->text(), QStringLiteral("切换车体文件"));

  action->trigger();
  pumpEvents(20);
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Vehicle);
  EXPECT_EQ(action->text(), QStringLiteral("切换本机文件"));
  EXPECT_TRUE(action->isEnabled());

  action->trigger();
  pumpEvents(20);
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Local);
  EXPECT_EQ(action->text(), QStringLiteral("切换车体文件"));
  EXPECT_TRUE(action->isEnabled());
  EXPECT_EQ(QDir::cleanPath(page.currentDirectory()), QDir::cleanPath(local.path()));
}

TEST(JsonEditorPage, FileScopeSwitchVisibilityFollowsConfig)
{
  // 需求 2：deployment.show_file_scope_switch 决定顶栏「切换本机文件/切换车体文件」
  // 的显隐，默认 false（隐藏）；文件来源默认仍是车体文件。
  {
    ant_ui::tool::JsonEditorPage page;
    page.resize(1200, 800);
    page.show();
    pumpEvents(50);
    auto* action = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
    auto* bar = page.findChild<QToolBar*>(QStringLiteral("deployToolActionBar"));
    ASSERT_NE(action, nullptr);
    ASSERT_NE(bar, nullptr);
    EXPECT_EQ(bar->widgetForAction(action), nullptr)
        << "默认不把来源切换按钮放进顶栏";
    EXPECT_TRUE(action->isEnabled()) << "隐藏入口不应把内部 action 禁用";
    EXPECT_EQ(page.fileScope(), PageScope::Vehicle) << "默认文件来源仍是车体文件";
  }
  {
    ScopedConfigValue flag(QStringLiteral("show_file_scope_switch"), QStringLiteral("true"));
    ant_ui::tool::JsonEditorPage page;
    page.resize(1200, 800);
    page.show();
    pumpEvents(50);
    auto* action = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
    auto* bar = page.findChild<QToolBar*>(QStringLiteral("deployToolActionBar"));
    ASSERT_NE(action, nullptr);
    ASSERT_NE(bar, nullptr);
    EXPECT_NE(bar->widgetForAction(action), nullptr)
        << "配置为 true 时应把来源切换按钮放进顶栏";
    EXPECT_TRUE(bar->actions().contains(action));
    EXPECT_TRUE(action->isVisible());
    EXPECT_TRUE(action->isEnabled());
    EXPECT_EQ(page.fileScope(), PageScope::Vehicle) << "显示按钮不改变默认来源";
  }
}

TEST(JsonEditorPage, EraserAndExportImageVisibilityFollowConfig)
{
  // 需求 4/5：导出图片默认显示（代码默认 true）；橡皮擦默认隐藏。
  // show_export_image=false 时 action 与侧栏按钮一起收起；导出图片不再挂 pcd2grid 菜单。
  {
    ant_ui::tool::JsonEditorPage page;
    page.resize(1200, 800);
    page.show();
    pumpEvents(50);
    auto* mapGroup = pageAction(&page, QStringLiteral("toolGroupMapAction"));
    ASSERT_NE(mapGroup, nullptr);
    mapGroup->trigger();
    pumpEvents(30);
    auto* eraser = pageAction(&page, QStringLiteral("erasePointsAction"));
    auto* exportAction = pageAction(&page, QStringLiteral("exportCanvasAction"));
    ASSERT_NE(eraser, nullptr);
    ASSERT_NE(exportAction, nullptr);
    EXPECT_FALSE(eraser->isVisible()) << "橡皮擦默认隐藏";
    EXPECT_TRUE(exportAction->isVisible()) << "导出图片默认显示";
    EXPECT_EQ(exportAction->menu(), nullptr) << "导出图片只保留画布导出，不再挂菜单";
    auto* exportButton = sidebarButton(&page, QStringLiteral("exportCanvasAction"));
    ASSERT_NE(exportButton, nullptr);
    EXPECT_TRUE(exportButton->isVisible());
  }
  {
    ScopedConfigValue eraserFlag(QStringLiteral("show_eraser"), QStringLiteral("true"));
    ScopedConfigValue exportFlag(QStringLiteral("show_export_image"), QStringLiteral("false"));
    ant_ui::tool::JsonEditorPage page;
    page.resize(1200, 800);
    page.show();
    pumpEvents(50);
    auto* mapGroup = pageAction(&page, QStringLiteral("toolGroupMapAction"));
    ASSERT_NE(mapGroup, nullptr);
    mapGroup->trigger();
    pumpEvents(30);

    auto* eraser = pageAction(&page, QStringLiteral("erasePointsAction"));
    auto* exportAction = pageAction(&page, QStringLiteral("exportCanvasAction"));
    ASSERT_NE(eraser, nullptr);
    ASSERT_NE(exportAction, nullptr);
    EXPECT_TRUE(eraser->isVisible()) << "配置 true 后橡皮擦应显示";
    EXPECT_FALSE(exportAction->isVisible()) << "配置 false 后导出图片应隐藏";
    auto* eraserButton = sidebarButton(&page, QStringLiteral("erasePointsAction"));
    auto* exportButton = sidebarButton(&page, QStringLiteral("exportCanvasAction"));
    ASSERT_NE(eraserButton, nullptr);
    ASSERT_NE(exportButton, nullptr);
    EXPECT_TRUE(eraserButton->isVisible());
    EXPECT_FALSE(exportButton->isVisible()) << "隐藏配置下侧栏按钮也应收起";
  }
}

TEST(JsonEditorPage, VehicleControlAutoOpensQuickAddStation)
{
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(50);

  auto* action = pageAction(&page, QStringLiteral("quickAddStationAction"));
  auto* shortcut = page.findChild<QShortcut*>(QStringLiteral("quickAddStationShortcut"));
  ASSERT_NE(action, nullptr);
  ASSERT_NE(shortcut, nullptr);
  EXPECT_FALSE(action->isChecked());
  EXPECT_FALSE(shortcut->isEnabled());

  // 进入控制：自动勾选并启用 P。
  page.setVehicleControlActive(true);
  pumpEvents(30);
  EXPECT_TRUE(action->isChecked()) << "控制车辆时快速添加站点应默认打开";
  EXPECT_TRUE(shortcut->isEnabled()) << "P 快捷键应随开关启用";

  // 退出控制：恢复进入前状态（默认关闭）。
  page.setVehicleControlActive(false);
  pumpEvents(30);
  EXPECT_FALSE(action->isChecked()) << "退出控制应恢复进入前状态";
  EXPECT_FALSE(shortcut->isEnabled());

  // 进入控制前本来就打开：退出后仍应保持打开。
  action->setChecked(true);
  pumpEvents(10);
  page.setVehicleControlActive(true);
  pumpEvents(20);
  page.setVehicleControlActive(false);
  pumpEvents(20);
  EXPECT_TRUE(action->isChecked()) << "进入前已勾选时退出不应擅自关闭";
}

TEST(JsonEditorPage, SaveInteractiveAsksFileLocation)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(80);
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(80);
  // 先制造一处未保存改动，验证取消保存后 dirty 保持。
  page.setVehiclePose(1.0, 2.0, 0.0);
  ASSERT_TRUE(page.addStationAtVehiclePose(&error)) << error.toStdString();
  pumpEvents(30);
  ASSERT_TRUE(page.isDirty());

  auto* saveAction = pageAction(&page, QStringLiteral("saveMapAction"));
  ASSERT_NE(saveAction, nullptr);
  QString status;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&status](const QString& text) { status = text; });

  // 位置选择取消：不写盘、保持 dirty。
  bool locationAsked = false;
  PageScope defaultScope = PageScope::Local;
  page.setFileLocationChooser([&](PageScope initial, PageScope*) {
    locationAsked = true;
    defaultScope = initial;
    return false;
  });
  saveAction->trigger();
  pumpEvents(60);
  EXPECT_TRUE(locationAsked) << "默认保存路径必须先询问车体/本机";
  EXPECT_EQ(defaultScope, PageScope::Local)
      << "刚刚从本机打开地图，默认应选中上次的本机位置";
  EXPECT_TRUE(page.isDirty());
  EXPECT_TRUE(status.contains(QStringLiteral("取消"))) << status.toStdString();

  // 选车体但未连接：只提示连接，不打开文件选择、不写盘。
  locationAsked = false;
  int promptRequests = 0;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::vehicleConnectionPromptRequested,
                   &page, [&promptRequests]() { ++promptRequests; });
  page.setFileLocationChooser([&](PageScope, PageScope* chosen) {
    locationAsked = true;
    *chosen = PageScope::Vehicle;
    return true;
  });
  saveAction->trigger();
  pumpEvents(60);
  EXPECT_TRUE(locationAsked);
  EXPECT_EQ(promptRequests, 1) << "未连接选车体必须请求连接提示";
  EXPECT_TRUE(page.isDirty()) << "未连接保存失败不能清 dirty";
}

TEST(JsonEditorPage, ConnectionBadgeReflectsLinkState)
{
  // 需求 1：画布左上角常驻连接状态角标（放大加粗、未连接写明当前来源）。
  ant_ui::tool::JsonEditorPage page;
  page.resize(1000, 700);
  page.show();
  pumpEvents(80);

  auto* badge = page.findChild<QWidget*>(QStringLiteral("canvasConnectionBadge"));
  auto* icon = page.findChild<QLabel*>(QStringLiteral("canvasConnectionIcon"));
  auto* text = page.findChild<QLabel*>(QStringLiteral("canvasConnectionText"));
  ASSERT_NE(badge, nullptr) << "画布宿主缺少连接状态角标";
  ASSERT_NE(icon, nullptr);
  ASSERT_NE(text, nullptr);

  // 初始（未连接）：红色图标 + 放大加粗的来源文案。
  EXPECT_FALSE(badge->property("vehicleLinked").toBool());
  EXPECT_TRUE(text->isVisible()) << "未连接时必须显示「未连接车体」文字";
  EXPECT_EQ(text->text(), QStringLiteral("未连接车体 · 当前本机文件"));
  EXPECT_GE(text->font().pixelSize(), 20)
      << "需求 1：角标字号不小于 20px（display.canvas_hint_font_size 默认 20）";
  EXPECT_TRUE(text->font().bold()) << "需求 1：角标文字应加粗";

  // 已连接：绿色图标 + 端点文案（不再隐藏文字）。
  page.setVehicleLinkState(true, QStringLiteral("192.168.1.100:9100"));
  pumpEvents(30);
  EXPECT_TRUE(badge->property("vehicleLinked").toBool());
  EXPECT_TRUE(text->isVisible()) << "已连接时应显示端点文案";
  EXPECT_EQ(text->text(), QStringLiteral("已连接 192.168.1.100:9100"));

  // 端点未知（旧调用/测试）：回退为「已连接车体」。
  page.setVehicleLinkState(true);
  pumpEvents(30);
  EXPECT_EQ(text->text(), QStringLiteral("已连接车体"));

  // 再次断开：恢复红色 + 来源文案，且清掉上一次的端点。
  page.setVehicleLinkState(false);
  pumpEvents(30);
  EXPECT_FALSE(badge->property("vehicleLinked").toBool());
  EXPECT_TRUE(text->isVisible());
  EXPECT_EQ(text->text(), QStringLiteral("未连接车体 · 当前本机文件"));
}

TEST(JsonEditorPage, ConnectionBadgeFontSizeFollowsConfig)
{
  // 需求 1：字号走 display.canvas_hint_font_size（10–40，越界夹取）。
  ScopedConfigValue hintSize(QStringLiteral("canvas_hint_font_size"), QStringLiteral("28"));
  ant_ui::tool::JsonEditorPage page;
  page.show();
  pumpEvents(60);

  auto* text = page.findChild<QLabel*>(QStringLiteral("canvasConnectionText"));
  ASSERT_NE(text, nullptr);
  EXPECT_EQ(text->font().pixelSize(), 28) << "配置字号应作用到角标文字";
  EXPECT_TRUE(text->font().bold());
}

TEST(JsonEditorPage, SaveInVehicleModeWithoutTargetGivesGuidance)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir local;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(local.path(), &error)) << error.toStdString();

  auto* switchAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  ASSERT_NE(switchAction, nullptr);
  ASSERT_NE(saveAction, nullptr);

  QString lastStatus;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&lastStatus](const QString& text) { lastStatus = text; });

  // 未连接也允许切到车体文件（无目标），保存时先选车体位置再给出明确操作指引。
  switchAction->trigger();
  pumpEvents(20);
  ASSERT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Vehicle);
  page.setFileLocationChooser([](PageScope, PageScope* chosen) {
    *chosen = PageScope::Vehicle;
    return true;
  });
  lastStatus.clear();
  saveAction->trigger();
  pumpEvents(20);
  EXPECT_TRUE(lastStatus.contains(QStringLiteral("未连接车体")) ||
              lastStatus.contains(QStringLiteral("车体保存目录未就绪")))
      << lastStatus.toStdString();
  EXPECT_TRUE(switchAction->isEnabled());
  switchAction->trigger();
  pumpEvents(20);
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Local);
}

TEST(JsonEditorPage, ToolSaveShortcutsAreReplacedByPage)
{
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  auto* pageSave = page.findChild<QShortcut*>(QStringLiteral("pageSaveShortcut"));
  auto* pageSaveAs = page.findChild<QShortcut*>(QStringLiteral("pageSaveAsShortcut"));
  ASSERT_NE(pageSave, nullptr) << "缺少页面 Ctrl+S";
  ASSERT_NE(pageSaveAs, nullptr) << "缺少页面 Ctrl+Shift+S";
  EXPECT_EQ(pageSave->key(), QKeySequence(QKeySequence::Save));
  EXPECT_EQ(pageSaveAs->key(), QKeySequence(QKeySequence::SaveAs));
  EXPECT_EQ(pageSave->context(), Qt::WidgetWithChildrenShortcut);
  EXPECT_TRUE(pageSave->isEnabled());
  EXPECT_TRUE(pageSaveAs->isEnabled());

  const auto assertToolSaveDisabled = [&]() {
    int disabledSave = 0;
    int disabledSaveAs = 0;
    for (QShortcut* shortcut : editor->findChildren<QShortcut*>())
    {
      if (shortcut == pageSave || shortcut == pageSaveAs)
      {
        continue;
      }
      if (shortcut->key() == QKeySequence(QKeySequence::Save))
      {
        ++disabledSave;
        EXPECT_FALSE(shortcut->isEnabled()) << "工具自带 Ctrl+S 必须被页面接管";
      }
      else if (shortcut->key() == QKeySequence(QKeySequence::SaveAs))
      {
        ++disabledSaveAs;
        EXPECT_FALSE(shortcut->isEnabled()) << "工具自带 Ctrl+Shift+S 必须被页面接管";
      }
    }
    EXPECT_GE(disabledSave, 1);
    EXPECT_GE(disabledSaveAs, 1);
  };
  assertToolSaveDisabled();

  // activateSession 会重新 enable 工具快捷键；页面再次显示后必须仍是页面接管。
  editor->activateSession();
  page.hide();
  page.show();
  pumpEvents(50);
  assertToolSaveDisabled();
}

TEST(RemoteVehicleFs, SyncWriteWorksWithDecodedPipeline)
{
  // 回归：非阻塞收帧启用后 VehicleClient 不再 emit frameReceived，同步写必须
  // 通过 FileServiceClient 的请求表接收解码后的响应，而不是等一个永远不会来的信号。
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();

  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  // 300 ms 延迟同时覆盖现场高 RTT：响应到达后同步请求应正常返回，而不是 10 s 超时。
  gateway.enableDecodedResponsePipeline(&fs, 300);

  QElapsedTimer timer;
  timer.start();
  QString error;
  const QByteArray payload = QByteArrayLiteral("{\"version\":2}");
  ASSERT_TRUE(fs.writeAtomically(QStringLiteral("nodes.json"), payload, {}, &error))
      << error.toStdString();
  EXPECT_GE(timer.elapsed(), 250);
  EXPECT_LT(timer.elapsed(), 3000) << "同步写不应等到 10 s 超时";

  EXPECT_EQ(readFileBytes(QDir(remote.path()).filePath(QStringLiteral("nodes.json"))), payload);
}

TEST(RemoteVehicleFs, SyncReadWorksWithDecodedPipeline)
{
  // 回归：FrameDispatcher 会把 data 从 content 中移出并单独交给 binary；
  // 同步 read 必须使用这份原始字节，否则生产路径会读到空内容。
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  const QString relative = QStringLiteral("MAPS/load/large.bin");
  ASSERT_TRUE(QDir(remote.path()).mkpath(QStringLiteral("MAPS/load")));
  const QString absolute = QDir(remote.path()).filePath(relative);
  const QByteArray payload(ant_ui::view::RemoteVehicleFs::kChunkSize + 1024, 'r');
  {
    QFile file(absolute);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(payload), payload.size());
  }

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  QString error;
  EXPECT_EQ(fs.read(relative, &error), payload) << error.toStdString();
  EXPECT_TRUE(error.isEmpty());

  ant_ui::view::FileEntry entry;
  ASSERT_TRUE(fs.stat(relative, &entry)) << fs.lastError().toStdString();
  EXPECT_EQ(entry.size, payload.size());
}

TEST(JsonEditorPage, CtrlSWritesBackToVehicle)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, remote.path()));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  // 与生产一致：收帧由队列接管，fs 响应走解码后的投递路径。
  gateway.enableDecodedResponsePipeline(&fs);

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  bool opened = false;
  QString openError;
  page.openFromVehicleAsync(&fs, QString(),
                            [&opened, &openError](bool ok, const QString& error) {
                              opened = ok;
                              openError = error;
                            });
  ASSERT_TRUE(waitFor([&opened]() { return opened; }, 8000))
      << "从车体打开地图超时：" << openError.toStdString();
  ASSERT_TRUE(opened) << openError.toStdString();
  pumpEvents(120);
  ASSERT_TRUE(page.isRemoteSource());
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Vehicle);
  auto* scopeAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  ASSERT_NE(scopeAction, nullptr);
  EXPECT_EQ(scopeAction->text(), QStringLiteral("切换本机文件"));

  const QString nodesPath = QDir(remote.path()).filePath(QStringLiteral("nodes.json"));
  const QByteArray nodesBefore = readFileBytes(nodesPath);

  page.setVehiclePose(1.0, 2.0, 0.0);
  QString addError;
  ASSERT_TRUE(page.addStationAtVehiclePose(&addError)) << addError.toStdString();
  pumpEvents(50);

  // 需求 5：Ctrl+S 也先问「车体/本机 + 文件名」，车体只写一个 zip（不再写六个 JSON）。
  useVehicleSaveTarget(page, QString(), QStringLiteral("ctrl-s-map.zip"));
  auto* saveShortcut = page.findChild<QShortcut*>(QStringLiteral("pageSaveShortcut"));
  ASSERT_NE(saveShortcut, nullptr);
  QMetaObject::invokeMethod(saveShortcut, "activated", Qt::DirectConnection);

  const QString zipPath = QDir(remote.path()).filePath(QStringLiteral("ctrl-s-map.zip"));
  EXPECT_TRUE(waitFor([&zipPath]() { return QFileInfo::exists(zipPath); }, 8000))
      << "Ctrl+S 必须把地图压缩包写到车体（旧实现写六个 JSON 目录）";
  EXPECT_TRUE(waitFor([&page]() { return !page.isDirty(); }, 8000));
  EXPECT_TRUE(page.isRemoteSource()) << "保存到车体后来源仍是车体";
  // 车体目录里的六文件不再被改写（旧目标已弃用）。
  EXPECT_EQ(readFileBytes(nodesPath), nodesBefore) << "新的保存模型不应再写六个 JSON";

  // zip 内容包含这次新增的站点。
  const QByteArray archiveBytes = readFileBytes(zipPath);
  const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();
  QHash<QString, QByteArray> entries;
  QString zipError;
  ASSERT_TRUE(ant_ui::storage::readZipArchiveEntries(
      archiveBytes, QStringList{mapFiles.at(0), mapFiles.at(1)}, mapFiles.mid(2), &entries,
      &zipError))
      << zipError.toStdString();
  EXPECT_EQ(entries.size(), mapFiles.size());
  const QJsonArray nodes =
      QJsonDocument::fromJson(entries.value(QStringLiteral("nodes.json")))
          .object()
          .value(QStringLiteral("nodes"))
          .toArray();
  EXPECT_GT(nodes.size(), 0) << "压缩包内的 nodes.json 必须有站点";
}

TEST(JsonEditorPage, VehicleImportAppliesMapTransformsYaml)
{
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  const QString pointCloudDir = QDir(remote.path()).filePath(QStringLiteral("pointcloud_map"));
  ASSERT_TRUE(QDir().mkpath(pointCloudDir));
  {
    QFile pcd(QDir(pointCloudDir).filePath(QStringLiteral("floor10.pcd")));
    ASSERT_TRUE(pcd.open(QIODevice::WriteOnly));
    pcd.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 2\n"
        "HEIGHT 1\n"
        "POINTS 2\n"
        "DATA ascii\n"
        "0 0 0\n"
        "1 2 3\n");
  }
  {
    QFile yaml(QDir(pointCloudDir).filePath(QStringLiteral("map_transforms.yaml")));
    ASSERT_TRUE(yaml.open(QIODevice::WriteOnly));
    yaml.write(
        "transforms:\n"
        "  - from: \"floor10\"\n"
        "    floor: 10\n"
        "    translation: [0.0, -200.0, 0.0]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n");
  }

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  bool imported = false;
  QString importError;
  page.importVehiclePointCloudAsync(
      QStringLiteral("pointcloud_map/floor10.pcd"),
      [&imported, &importError](bool ok, const QString& error) {
        imported = ok;
        importError = error;
      });
  ASSERT_TRUE(waitFor([&imported]() { return imported; }, 10000))
      << "从车体导入点云超时";
  ASSERT_TRUE(imported) << importError.toStdString();
  pumpEvents(150);

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  // 车体 pointcloud_map 同目录的 map_transforms.yaml 必须被读到并应用。
  const auto transform = canvas->importedPointCloudTransform(10);
  ASSERT_TRUE(transform.enabled) << "车体 map_transforms.yaml 的偏移未应用";
  EXPECT_NEAR(transform.dy, -200.0, 1e-9);
  EXPECT_TRUE(canvas->importedPointCloudAvailableForFloor(10));
  auto* log = page.findChild<forklift_nav::EditorLogWidget*>();
  ASSERT_NE(log, nullptr);
  const QString logText = log->logView() != nullptr ? log->logView()->toPlainText() : QString();
  EXPECT_TRUE(logText.contains(QStringLiteral("点云偏移"))) << logText.toStdString();
}

TEST(JsonEditorPage, VehicleImportBringsDirectorySiblingsByYamlFrom)
{
  const ScopedPointCloudDecimation decimation(QStringLiteral("1"));
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  const QString pointCloudDir = QDir(remote.path()).filePath(QStringLiteral("pointcloud_map"));
  ASSERT_TRUE(QDir().mkpath(pointCloudDir));
  ASSERT_TRUE(writeTestPcd(QDir(pointCloudDir).filePath(QStringLiteral("floor1.pcd")), 2));
  ASSERT_TRUE(writeTestPcd(QDir(pointCloudDir).filePath(QStringLiteral("floor10.pcd")), 3));
  ASSERT_TRUE(writeTestPcd(QDir(pointCloudDir).filePath(QStringLiteral("orphan.pcd")), 4));
  {
    QFile yaml(QDir(pointCloudDir).filePath(QStringLiteral("map_transforms.yaml")));
    ASSERT_TRUE(yaml.open(QIODevice::WriteOnly));
    yaml.write(
        "transforms:\n"
        "  - from: \"floor1\"\n"
        "    floor: 1\n"
        "    translation: [0.0, 0.0, 0.0]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n"
        "  - from: \"floor10\"\n"
        "    floor: 10\n"
        "    translation: [0.0, -200.0, 0.0]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n");
  }

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);
  forklift_nav::PointCloudManager::instance().setCurrentFloor(1);

  bool imported = false;
  QString importError;
  page.importVehiclePointCloudAsync(
      QStringLiteral("pointcloud_map/floor1.pcd"),
      [&imported, &importError](bool ok, const QString& error) {
        imported = ok;
        importError = error;
      });
  ASSERT_TRUE(waitFor([&imported]() { return imported; }, 10000))
      << "从车体导入点云超时";
  ASSERT_TRUE(imported) << importError.toStdString();
  pumpEvents(150);

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  EXPECT_TRUE(canvas->importedPointCloudAvailableForFloor(1));
  EXPECT_TRUE(canvas->importedPointCloudAvailableForFloor(10))
      << "同目录 yaml 中带 floor 的 floor10.pcd 应自动一并导入";
  EXPECT_FALSE(canvas->importedPointCloudAvailableForFloor(2));
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), std::size_t{2})
      << "当前 F1 只应显示 floor1.pcd；无 yaml 归属的 orphan.pcd 不自动导入";
  QPointF low;
  QPointF high;
  ASSERT_TRUE(canvas->importedPointCloudBounds(10, &low, &high));
  EXPECT_NEAR(low.y(), -200.0, 1e-4);
  EXPECT_NEAR(high.x(), 2.0, 1e-4);
}

TEST(JsonEditorPage, SwitchToVehicleKeepsContentAndWritesRemote)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir local;
  QTemporaryDir remote;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("deploy"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(local.path(), &error)) << error.toStdString();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setVehicleDirectoryChooser(
      [](const QString&, QString* directory) {
        *directory = QStringLiteral("deploy");
        return true;
      });
  pumpEvents(80);

  QString lastStatus;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&lastStatus](const QString& text) { lastStatus = text; });

  const auto nodesBeforeSwitch = page.nodeCount();
  const QString localNodes = QDir(local.path()).filePath(QStringLiteral("nodes.json"));
  const QString remoteNodes =
      QDir(remote.path()).filePath(QStringLiteral("deploy/nodes.json"));

  auto* switchAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  ASSERT_NE(switchAction, nullptr);
  ASSERT_TRUE(switchAction->isEnabled());
  lastStatus.clear();
  switchAction->trigger();

  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Vehicle;
  }, 8000)) << "切换车体文件超时：" << lastStatus.toStdString();
  EXPECT_EQ(switchAction->text(), QStringLiteral("切换本机文件"));
  EXPECT_EQ(QDir::cleanPath(page.currentDirectory()), QDir::cleanPath(local.path()))
      << "切换来源只能改读写目标，当前地图内容仍留在本机目录";
  EXPECT_EQ(page.nodeCount(), nodesBeforeSwitch);
  EXPECT_FALSE(page.isRemoteSource()) << "内容仍来自本机，只是保存目标变成车体";
  ASSERT_TRUE(waitFor([&remoteNodes]() { return QFile::exists(remoteNodes); }, 8000))
      << "切换车体后应立即把当前地图写入车体：" << lastStatus.toStdString();
  EXPECT_EQ(readFileBytes(remoteNodes), readFileBytes(localNodes));

  page.setVehiclePose(3.0, 4.0, 0.0);
  QString addError;
  ASSERT_TRUE(page.addStationAtVehiclePose(&addError)) << addError.toStdString();
  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  ASSERT_NE(saveAction, nullptr);
  // 需求 5：保存改为每次先选位置/文件名，车体只写一个 zip；旧六文件目录保持不变。
  useVehicleSaveTarget(page, QStringLiteral("deploy"), QStringLiteral("switch-save.zip"));
  lastStatus.clear();
  saveAction->trigger();
  const QString saveZip = QDir(remote.path()).filePath(QStringLiteral("deploy/switch-save.zip"));
  ASSERT_TRUE(waitFor([&saveZip]() { return QFileInfo::exists(saveZip); }, 8000))
      << "切到车体后保存应写出压缩包：" << lastStatus.toStdString();
  EXPECT_TRUE(QFileInfo::exists(saveZip));
  EXPECT_EQ(readFileBytes(remoteNodes), readFileBytes(localNodes))
      << "新保存模型不应再改写旧六文件目录";
}

TEST(JsonEditorPage, SaveAsSwitchesVehicleTarget)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir local;
  QTemporaryDir remote;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("first"))));
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("copy"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(local.path(), &error)) << error.toStdString();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setVehicleDirectoryChooser(
      [](const QString&, QString* directory) {
        *directory = QStringLiteral("first");
        return true;
      });
  pumpEvents(80);

  QString lastStatus;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&lastStatus](const QString& text) { lastStatus = text; });

  auto* switchAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  ASSERT_NE(switchAction, nullptr);
  lastStatus.clear();
  switchAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Vehicle;
  }, 8000)) << "切换车体文件超时：" << lastStatus.toStdString();
  const QString firstNodes = QDir(remote.path()).filePath(QStringLiteral("first/nodes.json"));
  ASSERT_TRUE(waitFor([&firstNodes]() {
    return QFile::exists(firstNodes) && !readFileBytes(firstNodes).isEmpty();
  }, 8000));
  const QByteArray firstBefore = readFileBytes(firstNodes);

  page.setVehiclePose(1.0, 1.0, 0.0);
  QString addError;
  ASSERT_TRUE(page.addStationAtVehiclePose(&addError)) << addError.toStdString();
  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  ASSERT_NE(saveAction, nullptr);

  // 需求 5：每次保存都重新选择位置和文件名，车体只写一个 zip。
  useVehicleSaveTarget(page, QStringLiteral("first"), QStringLiteral("first.zip"));
  lastStatus.clear();
  saveAction->trigger();
  const QString firstZip = QDir(remote.path()).filePath(QStringLiteral("first/first.zip"));
  ASSERT_TRUE(waitFor([&firstZip]() { return QFileInfo::exists(firstZip); }, 8000))
      << lastStatus.toStdString();
  ASSERT_TRUE(waitFor([&lastStatus]() {
    return lastStatus.contains(QStringLiteral("已保存地图压缩包到车体"));
  }, 8000)) << "第一次保存应写出车体压缩包：" << lastStatus.toStdString();
  const QByteArray firstBeforeNext = readFileBytes(firstZip);
  // 旧六文件目标不再被写：切换时写进去的 nodes.json 保持原样。
  EXPECT_EQ(readFileBytes(firstNodes), firstBefore) << "新的保存模型不再写六个 JSON";

  // 「另存为」= 同一条保存链路，只是这次换到第二个车体目录。
  page.setVehicleDirectoryChooser(
      [](const QString&, QString* directory) {
        *directory = QStringLiteral("copy");
        return true;
      });
  useVehicleSaveTarget(page, QStringLiteral("copy"), QStringLiteral("copy.zip"));
  auto* saveAsShortcut = page.findChild<QShortcut*>(QStringLiteral("pageSaveAsShortcut"));
  ASSERT_NE(saveAsShortcut, nullptr);
  lastStatus.clear();
  QMetaObject::invokeMethod(saveAsShortcut, "activated", Qt::DirectConnection);

  const QString copyZip = QDir(remote.path()).filePath(QStringLiteral("copy/copy.zip"));
  ASSERT_TRUE(waitFor([&copyZip]() { return QFileInfo::exists(copyZip); }, 8000))
      << "Ctrl+Shift+S 应把压缩包写到选定的车体目录：" << lastStatus.toStdString();
  ASSERT_TRUE(waitFor([&lastStatus]() {
    return lastStatus.contains(QStringLiteral("已保存地图压缩包到车体"));
  }, 8000)) << lastStatus.toStdString();
  EXPECT_EQ(readFileBytes(firstZip), firstBeforeNext) << "另存为不应改动上一个压缩包";

  // 另存为不覆盖 previous：记录 copy.zip 内容，后面再保存到新目标时它不能变。
  const QByteArray copyBeforeNext = readFileBytes(copyZip);

  // 再改一个站点，继续保存到另一个新目标：旧压缩包保持不变。
  // 同目标再次保存会先弹“确认覆盖”，这里换文件名避开交互。
  page.setVehiclePose(9.0, 9.0, 0.0);
  ASSERT_TRUE(page.addStationAtVehiclePose(&addError)) << addError.toStdString();
  useVehicleSaveTarget(page, QStringLiteral("copy"), QStringLiteral("copy-2.zip"));
  lastStatus.clear();
  saveAction->trigger();
  const QString secondZip =
      QDir(remote.path()).filePath(QStringLiteral("copy/copy-2.zip"));
  ASSERT_TRUE(waitFor([&secondZip]() { return QFileInfo::exists(secondZip); }, 8000))
      << "保存应写出当前选定的压缩包：" << lastStatus.toStdString();
  ASSERT_TRUE(waitFor([&lastStatus]() {
    return lastStatus.contains(QStringLiteral("已保存地图压缩包到车体"));
  }, 8000)) << lastStatus.toStdString();
  EXPECT_EQ(readFileBytes(firstZip), firstBeforeNext) << "旧目标不应再被写";
  EXPECT_EQ(readFileBytes(copyZip), copyBeforeNext)
      << "同目录其它压缩包不应被本次保存改写";
}

TEST(JsonEditorPage, SourceSwitchFlushesOldVehicleTarget)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir remote;
  QTemporaryDir local;
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, remote.path()));
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  bool opened = false;
  page.openFromVehicleAsync(&fs, QString(),
                            [&opened](bool ok, const QString&) { opened = ok; });
  ASSERT_TRUE(waitFor([&opened]() { return opened; }, 8000));
  pumpEvents(120);

  const QString nodesPath = QDir(remote.path()).filePath(QStringLiteral("nodes.json"));
  const QByteArray before = readFileBytes(nodesPath);
  page.setVehiclePose(7.0, 8.0, 0.0);
  QString addError;
  ASSERT_TRUE(page.addStationAtVehiclePose(&addError)) << addError.toStdString();

  // 模拟工具在替换文档前的“未保存修改→保存”：confirmReplaceDocument() 里就是
  // 直接调 editor->saveSession()。这次保存只写本地缓存，页面应在随后的换图
  // 时把旧车体目标的改动补传，而不是把缓存丢掉。
  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_TRUE(editor->saveSession());

  QString error;
  const bool switched = page.openDirectory(local.path(), &error);
  ASSERT_TRUE(switched) << error.toStdString();

  EXPECT_TRUE(waitFor([&nodesPath, &before]() {
    return readFileBytes(nodesPath) != before;
  }, 8000)) << "切换地图前应把旧车体地图的已保存改动补传回车体";
  EXPECT_FALSE(page.isRemoteSource());
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Local);
  EXPECT_EQ(QDir::cleanPath(page.currentDirectory()), QDir::cleanPath(local.path()));
}

// ------------------------------------------- 文件来源切换（车体/本机）--

TEST(JsonEditorPage, SwitchToLocalCopiesMapAndStopsRemoteWrites)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir remote;
  QTemporaryDir localTarget;
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(localTarget.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, remote.path()));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  bool opened = false;
  page.openFromVehicleAsync(&fs, QString(),
                            [&opened](bool ok, const QString&) { opened = ok; });
  ASSERT_TRUE(waitFor([&opened]() { return opened; }, 8000));
  pumpEvents(120);
  ASSERT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Vehicle);

  page.setVehiclePose(7.0, 8.0, 0.0);
  QString addError;
  ASSERT_TRUE(page.addStationAtVehiclePose(&addError)) << addError.toStdString();

  page.setLocalDirectoryChooser(
      [&localTarget](const QString&, QString* directory) {
        *directory = localTarget.path();
        return true;
      });
  QString lastStatus;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&lastStatus](const QString& text) { lastStatus = text; });

  const QString remoteNodes = QDir(remote.path()).filePath(QStringLiteral("nodes.json"));
  const QByteArray remoteBeforeSwitch = readFileBytes(remoteNodes);

  auto* switchAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  ASSERT_NE(switchAction, nullptr);
  switchAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Local;
  }, 8000)) << "切换本机文件超时：" << lastStatus.toStdString();
  EXPECT_EQ(switchAction->text(), QStringLiteral("切换车体文件"));
  EXPECT_EQ(QDir::cleanPath(page.currentDirectory()), QDir::cleanPath(localTarget.path()))
      << "切换后当前地图应落到所选本机目录";

  const QString localNodes = QDir(localTarget.path()).filePath(QStringLiteral("nodes.json"));
  ASSERT_TRUE(QFile::exists(localNodes));

  // 旧车体目标在切换时同步补传；完成后记录基线。
  ASSERT_TRUE(waitFor([&remoteNodes, &remoteBeforeSwitch]() {
    return readFileBytes(remoteNodes) != remoteBeforeSwitch;
  }, 8000)) << "切换本机前应把旧车体改动补传回车体";
  const QByteArray remoteAfterSwitch = readFileBytes(remoteNodes);
  EXPECT_EQ(readFileBytes(localNodes), remoteAfterSwitch)
      << "本机副本与切换时补传的车体内容应一致";

  page.setVehiclePose(9.0, 10.0, 0.0);
  ASSERT_TRUE(page.addStationAtVehiclePose(&addError)) << addError.toStdString();
  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  ASSERT_NE(saveAction, nullptr);
  const QString localZip = QDir(localTarget.path()).filePath(QStringLiteral("local-save.zip"));
  useLocalSaveTarget(page, localZip);
  saveAction->trigger();
  ASSERT_TRUE(waitFor([&localZip]() { return QFileInfo::exists(localZip); }, 8000))
      << "切换本机后保存应写出本机压缩包";
  pumpEvents(300);
  EXPECT_EQ(readFileBytes(remoteNodes), remoteAfterSwitch)
      << "切换本机后保存不应再写车体";
}

TEST(JsonEditorPage, SwitchFileScopeTogglesRepeatedlyWithConnection)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir local;
  QTemporaryDir localCopy;
  QTemporaryDir remote;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(localCopy.isValid());
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("a"))));
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("b"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(local.path(), &error)) << error.toStdString();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setVehicleDirectoryChooser(
      [](const QString&, QString* directory) {
        *directory = QStringLiteral("a");
        return true;
      });
  page.setLocalDirectoryChooser(
      [&localCopy](const QString&, QString* directory) {
        *directory = localCopy.path();
        return true;
      });
  pumpEvents(50);

  auto* action = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  ASSERT_NE(action, nullptr);

  // 本机 → 车体，再车体 → 本机，再本机 → 车体：每一步都必须重新可点。
  action->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Vehicle;
  }, 8000)) << "第一次切车体失败";
  EXPECT_EQ(action->text(), QStringLiteral("切换本机文件"));
  EXPECT_TRUE(action->isEnabled());
  EXPECT_TRUE(QFile::exists(QDir(remote.path()).filePath(QStringLiteral("a/nodes.json"))));

  action->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Local;
  }, 8000)) << "切回本机失败";
  EXPECT_EQ(action->text(), QStringLiteral("切换车体文件"));
  EXPECT_TRUE(action->isEnabled());
  EXPECT_TRUE(QFile::exists(QDir(localCopy.path()).filePath(QStringLiteral("nodes.json"))));

  page.setVehicleDirectoryChooser(
      [](const QString&, QString* directory) {
        *directory = QStringLiteral("b");
        return true;
      });
  action->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Vehicle;
  }, 8000)) << "第二次切车体失败";
  EXPECT_EQ(action->text(), QStringLiteral("切换本机文件"));
  EXPECT_TRUE(action->isEnabled());
  EXPECT_TRUE(QFile::exists(QDir(remote.path()).filePath(QStringLiteral("b/nodes.json"))));
}

TEST(JsonEditorPage, SwitchFileScopeKeepsImportedPointCloud)
{
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString pcdPath = QDir(temp.path()).filePath(QStringLiteral("floor.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 2\n"
        "HEIGHT 1\n"
        "POINTS 2\n"
        "DATA ascii\n"
        "0 0 0\n"
        "1 2 3\n");
  }

  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"), QStringLiteral("1"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QString error;
  ASSERT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Vehicle)
      << "默认来源是车体文件";
  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_TRUE(canvas->importedPointCloudAvailable());
  const std::size_t displayedPoints = canvas->importedPointCloudDisplayCount();
  ASSERT_GT(displayedPoints, std::size_t{0});
  auto* combo = page.findChild<QComboBox*>(QStringLiteral("pointCloudSource"));
  ASSERT_NE(combo, nullptr);
  EXPECT_EQ(combo->currentData().toString(), QStringLiteral("imported"));

  auto* switchAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  ASSERT_NE(switchAction, nullptr);
  // 默认车体 → 切本机：点云是独立显示层，必须保留。
  switchAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Local;
  }, 8000));
  EXPECT_TRUE(canvas->importedPointCloudAvailable())
      << "切换文件来源不能清空已导入点云";
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), displayedPoints);
  EXPECT_TRUE(canvas->importedPointCloudDisplayEnabled());
  EXPECT_EQ(combo->currentData().toString(), QStringLiteral("imported"));

  // 本机 → 切车体：同样保留，来源不回退为「自动」。
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("deploy"))));
  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setVehicleDirectoryChooser(
      [](const QString&, QString* directory) {
        *directory = QStringLiteral("deploy");
        return true;
      });
  pumpEvents(50);

  switchAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Vehicle;
  }, 8000));
  EXPECT_TRUE(canvas->importedPointCloudAvailable());
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), displayedPoints);
  EXPECT_TRUE(canvas->importedPointCloudDisplayEnabled());
  EXPECT_EQ(combo->currentData().toString(), QStringLiteral("imported"));

  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"),
                                      QStringLiteral("5"));
}

TEST(JsonEditorPage, ImportMapKeepsImportedPointCloud)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString pcdPath = QDir(temp.path()).filePath(QStringLiteral("floor.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 2\n"
        "HEIGHT 1\n"
        "POINTS 2\n"
        "DATA ascii\n"
        "0 0 0\n"
        "1 2 3\n");
  }

  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"), QStringLiteral("1"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(80);

  QString error;
  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_TRUE(canvas->importedPointCloudAvailable());
  const std::size_t displayedPoints = canvas->importedPointCloudDisplayCount();
  auto* combo = page.findChild<QComboBox*>(QStringLiteral("pointCloudSource"));
  ASSERT_NE(combo, nullptr);
  ASSERT_EQ(combo->currentData().toString(), QStringLiteral("imported"));

  // 工具自身的加载路径（侧栏/快捷键最终也走 mapDirectoryChanged）：
  // 加载地图会把来源打回本机，但绝不能顺手清掉已导入点云。
  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(200);
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Local);
  EXPECT_TRUE(canvas->importedPointCloudAvailable())
      << "导入地图不能清空已导入点云";
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), displayedPoints);
  EXPECT_TRUE(canvas->importedPointCloudDisplayEnabled());
  EXPECT_EQ(combo->currentData().toString(), QStringLiteral("imported"));

  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"),
                                      QStringLiteral("5"));
}

TEST(JsonEditorPage, VehicleMapImportKeepsImportedPointCloud)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString pcdPath = QDir(temp.path()).filePath(QStringLiteral("floor.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 2\n"
        "HEIGHT 1\n"
        "POINTS 2\n"
        "DATA ascii\n"
        "0 0 0\n"
        "1 2 3\n");
  }

  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, remote.path()));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"), QStringLiteral("1"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  // 先切到本机（加载本机样例地图），再导入点云；随后从车体导入地图，
  // 来源会从 Local 变回 Vehicle——这正是此前把点云清掉的路径。
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  ASSERT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Local);
  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_TRUE(canvas->importedPointCloudAvailable());
  const std::size_t displayedPoints = canvas->importedPointCloudDisplayCount();
  auto* combo = page.findChild<QComboBox*>(QStringLiteral("pointCloudSource"));
  ASSERT_NE(combo, nullptr);
  ASSERT_EQ(combo->currentData().toString(), QStringLiteral("imported"));

  bool opened = false;
  QString openError;
  page.openFromVehicleAsync(&fs, QString(),
                            [&opened, &openError](bool ok, const QString& message) {
                              opened = ok;
                              openError = message;
                            });
  ASSERT_TRUE(waitFor([&opened]() { return opened; }, 8000))
      << "从车体导入地图超时：" << openError.toStdString();
  ASSERT_TRUE(opened) << openError.toStdString();
  pumpEvents(120);
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Vehicle);
  EXPECT_TRUE(page.isRemoteSource());
  EXPECT_TRUE(canvas->importedPointCloudAvailable())
      << "从车体导入地图不能清空已导入点云";
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), displayedPoints);
  EXPECT_TRUE(canvas->importedPointCloudDisplayEnabled());
  EXPECT_EQ(combo->currentData().toString(), QStringLiteral("imported"));

  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"),
                                      QStringLiteral("5"));
}

// 连接车体后自动读取默认地图与第一个 PCD：地图走车体来源，点云来源保持「自动」。
TEST(JsonEditorPage, AutoLoadsVehicleMapAndFirstPcd)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  const QString remoteRoot = remote.path();
  ASSERT_TRUE(copyJsonFiles(sample, QDir(remoteRoot).filePath(QStringLiteral("MAPS/load"))));
  const QString cloudDir = QDir(remoteRoot).filePath(QStringLiteral("pointcloud_map"));
  ASSERT_TRUE(QDir().mkpath(cloudDir));
  ASSERT_TRUE(writeTestPcd(QDir(cloudDir).filePath(QStringLiteral("a.pcd")), 2));
  ASSERT_TRUE(writeTestPcd(QDir(cloudDir).filePath(QStringLiteral("b.pcd")), 3));
  // 后缀像 PCD 的目录不能被当成点云文件。
  ASSERT_TRUE(QDir().mkpath(QDir(cloudDir).filePath(QStringLiteral("sub.pcd"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remoteRoot, &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  ScopedPointCloudDecimation decimation(QStringLiteral("1"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QStringList statusMessages;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusBarMessage, &page,
                   [&statusMessages](const QString& text) { statusMessages.append(text); });
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  ASSERT_TRUE(page.autoLoadVehicleFiles()) << "空白页面 + 已连接时应启动自动加载";
  ASSERT_TRUE(waitFor([&page]() { return page.isRemoteSource() && page.nodeCount() > 0; }, 8000))
      << "自动加载地图超时";
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_TRUE(waitFor([canvas]() { return canvas->importedPointCloudAvailable(); }, 8000))
      << "自动加载点云超时";
  ASSERT_TRUE(waitFor(
      [&statusMessages]() {
        return !statusMessages.isEmpty() &&
               statusMessages.last().contains(QStringLiteral("已自动加载车体文件"));
      },
      8000))
      << (statusMessages.isEmpty() ? "没有状态消息"
                                  : statusMessages.join(QStringLiteral(" | ")).toStdString());

  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Vehicle);
  EXPECT_GT(page.nodeCount(), 0);
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), std::size_t{2})
      << "应取车体目录里按名称排序的第一个 .pcd（a.pcd）";
  auto* combo = page.findChild<QComboBox*>(QStringLiteral("pointCloudSource"));
  ASSERT_NE(combo, nullptr);
  EXPECT_EQ(combo->currentData().toString(), QStringLiteral("auto"))
      << "自动加载不能把点云来源从“自动”改成“导入”";
  auto* sourceAction = page.findChild<QAction*>(QStringLiteral("pointCloudSourceAction"));
  ASSERT_NE(sourceAction, nullptr);
  EXPECT_EQ(sourceAction->text(), QStringLiteral("点云来源：自动"));
  EXPECT_FALSE(page.autoLoadVehicleFiles()) << "同一链路只尝试一次";
}

// 车体 bus.yaml 仍是默认 fs_root=~/work/MAPS 时，相对路径是 load/pointcloud_map。
TEST(JsonEditorPage, AutoLoadsVehicleMapArchiveWhenOnlyZipPresent)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  const QString remoteRoot = remote.path();
  const QString loadDirectory = QDir(remoteRoot).filePath(QStringLiteral("MAPS/load"));
  ASSERT_TRUE(QDir().mkpath(loadDirectory));
  // 需求 6：MAPS/load 下只有一个 zip（没有六文件目录）时也要自动加载。
  {
    const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();
    QByteArray archive;
    QString zipError;
    ASSERT_TRUE(ant_ui::storage::zipFilesFromDirectory(sample, mapFiles, &archive, &zipError))
        << zipError.toStdString();
    QFile file(QDir(loadDirectory).filePath(QStringLiteral("factory.zip")));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(archive), archive.size());
  }

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remoteRoot, &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QStringList statusMessages;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusBarMessage, &page,
                   [&statusMessages](const QString& text) { statusMessages.append(text); });
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  ASSERT_TRUE(page.autoLoadVehicleFiles()) << "空白页面 + 已连接时应启动自动加载";
  ASSERT_TRUE(waitFor([&page]() { return page.isRemoteSource() && page.nodeCount() > 0; }, 8000))
      << (statusMessages.isEmpty() ? "自动加载地图压缩包超时"
                                   : statusMessages.join(QStringLiteral(" | ")).toStdString());
  EXPECT_TRUE(page.currentDirectory().contains(QStringLiteral("map-imports")))
      << "zip 自动加载应解压到缓存的地图导入目录";
  EXPECT_GT(page.nodeCount(), 0);
  EXPECT_TRUE(statusMessages.join(QStringLiteral(" | "))
                  .contains(QStringLiteral("地图压缩包")))
      << "状态/日志应说明加载的是地图压缩包";
}

// 车体 bus.yaml 仍是默认 fs_root=~/work/MAPS 时，相对路径是 load/pointcloud_map。
TEST(JsonEditorPage, AutoLoadsVehicleFilesWithFsRootAtMaps)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  const QString remoteRoot = remote.path();
  ASSERT_TRUE(copyJsonFiles(sample, QDir(remoteRoot).filePath(QStringLiteral("load"))));
  const QString cloudDir = QDir(remoteRoot).filePath(QStringLiteral("pointcloud_map"));
  ASSERT_TRUE(QDir().mkpath(cloudDir));
  ASSERT_TRUE(writeTestPcd(QDir(cloudDir).filePath(QStringLiteral("floor1.pcd")), 2));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remoteRoot, &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  ScopedPointCloudDecimation decimation(QStringLiteral("1"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  ASSERT_TRUE(page.autoLoadVehicleFiles());
  ASSERT_TRUE(waitFor([&page]() { return page.isRemoteSource() && page.nodeCount() > 0; }, 8000))
      << "fs_root=~/work/MAPS 时地图应回退到 load 候选";
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_TRUE(waitFor([canvas]() { return canvas->importedPointCloudAvailable(); }, 8000));
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), std::size_t{2});
}

// 点云目录不在 fs_root 根下时回退 MAPS/pointcloud_map（旧 launch 默认布局）。
TEST(JsonEditorPage, AutoLoadsPointCloudFromMapsPointcloudFallback)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  const QString remoteRoot = remote.path();
  ASSERT_TRUE(copyJsonFiles(sample, QDir(remoteRoot).filePath(QStringLiteral("MAPS/load"))));
  const QString cloudDir =
      QDir(remoteRoot).filePath(QStringLiteral("MAPS/pointcloud_map"));
  ASSERT_TRUE(QDir().mkpath(cloudDir));
  ASSERT_TRUE(writeTestPcd(QDir(cloudDir).filePath(QStringLiteral("site.pcd")), 2));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remoteRoot, &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  ScopedPointCloudDecimation decimation(QStringLiteral("1"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QStringList statusMessages;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusBarMessage, &page,
                   [&statusMessages](const QString& text) { statusMessages.append(text); });
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  ASSERT_TRUE(page.autoLoadVehicleFiles());
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_TRUE(waitFor([canvas]() { return canvas->importedPointCloudAvailable(); }, 8000))
      << "点云应回退到 MAPS/pointcloud_map："
      << (statusMessages.isEmpty() ? "" : statusMessages.join(QStringLiteral(" | ")).toStdString());
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), std::size_t{2});
  ASSERT_TRUE(waitFor(
      [&statusMessages]() {
        return !statusMessages.isEmpty() &&
               statusMessages.last().contains(QStringLiteral("已自动加载车体文件"));
      },
      8000));
  EXPECT_TRUE(statusMessages.last().contains(QStringLiteral("MAPS/pointcloud_map/site.pcd")));
}

// 已有地图时不自动替换用户内容。
TEST(JsonEditorPage, AutoLoadDoesNotReplaceOpenMap)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("MAPS/load"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  pumpEvents(50);

  const QString before = page.currentDirectory();
  const int nodesBefore = page.nodeCount();
  EXPECT_FALSE(page.autoLoadVehicleFiles()) << "已有地图时不应自动读取车体文件";
  pumpEvents(200);
  EXPECT_EQ(QDir::cleanPath(page.currentDirectory()), QDir::cleanPath(before));
  EXPECT_EQ(page.nodeCount(), nodesBefore);
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  EXPECT_FALSE(canvas->importedPointCloudAvailable());
}

// 已导入点云时不自动替换用户内容。
TEST(JsonEditorPage, AutoLoadDoesNotReplaceImportedPointCloud)
{
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString localPcd = QDir(temp.path()).filePath(QStringLiteral("local.pcd"));
  ASSERT_TRUE(writeTestPcd(localPcd, 2));

  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  ScopedPointCloudDecimation decimation(QStringLiteral("1"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QString error;
  ASSERT_TRUE(page.importPointCloudFile(localPcd, &error)) << error.toStdString();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_TRUE(canvas->importedPointCloudAvailable());
  const std::size_t before = canvas->importedPointCloudDisplayCount();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(50);

  EXPECT_FALSE(page.autoLoadVehicleFiles()) << "已有导入点云时不应自动读取车体文件";
  pumpEvents(200);
  EXPECT_TRUE(page.currentDirectory().isEmpty()) << "不应打开车体地图";
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), before);
}

// 车体上两个默认目录都不存在：只提示，不弹框、不改变空白页面。
TEST(JsonEditorPage, AutoLoadWithoutVehicleDirsKeepsBlank)
{
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QStringList statusMessages;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusBarMessage, &page,
                   [&statusMessages](const QString& text) { statusMessages.append(text); });
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  ASSERT_TRUE(page.autoLoadVehicleFiles());
  ASSERT_TRUE(waitFor(
      [&statusMessages]() {
        return !statusMessages.isEmpty() &&
               statusMessages.last().contains(QStringLiteral("自动加载车体文件未完成"));
      },
      8000))
      << (statusMessages.isEmpty() ? "没有状态消息"
                                  : statusMessages.join(QStringLiteral(" | ")).toStdString());
  EXPECT_FALSE(page.isRemoteSource());
  EXPECT_TRUE(page.currentDirectory().isEmpty());
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  EXPECT_FALSE(canvas->importedPointCloudAvailable());
  EXPECT_TRUE(statusMessages.last().contains(QStringLiteral("未找到车体地图")));
  EXPECT_TRUE(statusMessages.last().contains(QStringLiteral("未找到车体点云")));
}

TEST(JsonEditorPage, SwitchFileScopeCancelKeepsMode)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir local;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));

  ant_ui::protocol::VehicleClient client;
  ant_ui::view::RemoteVehicleFs fs(&client);
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(local.path(), &error)) << error.toStdString();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setVehicleDirectoryChooser(
      [](const QString&, QString*) { return false; });
  pumpEvents(50);

  auto* switchAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  ASSERT_NE(switchAction, nullptr);
  switchAction->trigger();
  pumpEvents(30);
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Local);
  EXPECT_EQ(switchAction->text(), QStringLiteral("切换车体文件"));
}

// 新建站点地图（「新建」后的空白文档）先切到车体文件、再新增第一个站点：来源不能
// 悄悄切回本机，第一次保存必须写入车体。旧实现按“当前目录为空”判断换图，而新建地图
// 在第一次保存前恒为空，新增站点/站点属性写回就会把 FileScope 打回 Local。
TEST(JsonEditorPage, NewMapSwitchToVehicleSurvivesFirstStationAndSave)
{
  QTemporaryDir local;
  QTemporaryDir remote;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("deploy"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setVehicleDirectoryChooser([](const QString&, QString* directory) {
    *directory = QStringLiteral("deploy");
    return true;
  });
  pumpEvents(80);

  auto* switchAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  ASSERT_NE(switchAction, nullptr);
  ASSERT_NE(saveAction, nullptr);
  QString lastStatus;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&lastStatus](const QString& text) { lastStatus = text; });

  // 新建站点地图（等价工具「新建」/Ctrl+N）：空白文档、没有本机目录。
  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_TRUE(QMetaObject::invokeMethod(editor, "newDocument", Qt::DirectConnection));
  pumpEvents(30);
  ASSERT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Local);

  // 切到车体文件：还没有站点，只提交目标（不弹本机目录）。
  lastStatus.clear();
  switchAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Vehicle;
  }, 8000)) << "切换车体文件超时：" << lastStatus.toStdString();
  EXPECT_EQ(switchAction->text(), QStringLiteral("切换本机文件"));

  // 新增第一个站点：只发 documentChanged，不能把来源/目标清回本机。
  page.setVehiclePose(2.0, 3.0, 0.0);
  QString addError;
  ASSERT_TRUE(page.addStationAtVehiclePose(&addError)) << addError.toStdString();
  pumpEvents(50);
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Vehicle)
      << "新增站点后来源不能切回本机";
  EXPECT_EQ(switchAction->text(), QStringLiteral("切换本机文件"));

  // 站点页保持编辑态（不点面板「保存」）：第一次地图保存的 writeLocalSession()
  // 会先提交这份草稿，这一步以前同样会触发 documentChanged 把来源打回本机。
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* panel = page.findChild<ant_ui::tool::StationPropertyPanel*>();
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(panel, nullptr);
  tabs->setCurrentIndex(0);
  pumpEvents(30);
  auto* nameEdit = panel->findChild<QLineEdit*>(QStringLiteral("stationNameEdit"));
  auto* editBtn = panel->findChild<QPushButton*>(QStringLiteral("stationEditBtn"));
  ASSERT_NE(nameEdit, nullptr);
  ASSERT_NE(editBtn, nullptr);
  editBtn->click();
  pumpEvents(20);
  nameEdit->setText(QStringLiteral("首次保存站点"));

  // 第一次保存：先选车体目录与文件名，再写一个 zip。
  useVehicleSaveTarget(page, QStringLiteral("deploy"), QStringLiteral("first-save.zip"));
  saveAction->trigger();

  const QString firstZip =
      QDir(remote.path()).filePath(QStringLiteral("deploy/first-save.zip"));
  ASSERT_TRUE(waitFor([&firstZip]() { return QFileInfo::exists(firstZip); }, 8000))
      << "第一次保存必须写出车体压缩包：" << lastStatus.toStdString();
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Vehicle)
      << "保存后来源必须仍是车体文件";
  EXPECT_EQ(switchAction->text(), QStringLiteral("切换本机文件"));
}

// 工具「新建」换文档时必须清退旧车体目标并回到本机来源，避免新图误写进旧站点目录。
TEST(JsonEditorPage, NewDocumentWhileVehicleScopeResetsToLocalAndStopsRemoteWrites)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir source;
  QTemporaryDir fresh;
  QTemporaryDir remote;
  ASSERT_TRUE(source.isValid());
  ASSERT_TRUE(fresh.isValid());
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, source.path()));
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("deploy"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(source.path(), &error)) << error.toStdString();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setVehicleDirectoryChooser([](const QString&, QString* directory) {
    *directory = QStringLiteral("deploy");
    return true;
  });
  pumpEvents(80);

  auto* switchAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  ASSERT_NE(switchAction, nullptr);
  ASSERT_NE(saveAction, nullptr);
  QString lastStatus;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&lastStatus](const QString& text) { lastStatus = text; });

  // 切到车体文件：当前本机地图同步写入 deploy，并建立冲突基线。
  ASSERT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Local);
  switchAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Vehicle;
  }, 8000)) << "切换车体文件超时：" << lastStatus.toStdString();
  const QString remoteNodes = QDir(remote.path()).filePath(QStringLiteral("deploy/nodes.json"));
  ASSERT_TRUE(QFile::exists(remoteNodes));
  const QByteArray remoteBeforeNew = readFileBytes(remoteNodes);

  // 工具「新建」/Ctrl+N：旧目标先补传再清退，来源回到本机文件。
  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_TRUE(QMetaObject::invokeMethod(editor, "newDocument", Qt::DirectConnection));
  pumpEvents(50);
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Local)
      << "工具「新建」后来源应回到本机文件";
  EXPECT_EQ(switchAction->text(), QStringLiteral("切换车体文件"));

  // 新地图加站点并保存：只写本机 zip，不能再写旧车体目标。
  page.setVehiclePose(4.0, 5.0, 0.0);
  QString addError;
  ASSERT_TRUE(page.addStationAtVehiclePose(&addError)) << addError.toStdString();
  const QString freshZip = QDir(fresh.path()).filePath(QStringLiteral("fresh-map.zip"));
  useLocalSaveTarget(page, freshZip);
  saveAction->trigger();
  pumpEvents(100);
  ASSERT_TRUE(QFileInfo::exists(freshZip)) << "新建地图保存应写出本机压缩包";
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Local);
  EXPECT_EQ(readFileBytes(remoteNodes), remoteBeforeNew)
      << "工具「新建」后保存不能再写旧车体目标";
}

TEST(JsonEditorPage, ImportMapActionFollowsFileScope)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir local;
  QTemporaryDir remote;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));
  // 目标车体目录留空：切换到车体时会把当前本机地图写进去，不会触发覆盖确认。
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("second"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setLocalDirectoryChooser(
      [&local](const QString&, QString* directory) {
        *directory = local.path();
        return true;
      });
  page.setVehicleDirectoryChooser(
      [](const QString&, QString* directory) {
        *directory = QStringLiteral("second");
        return true;
      });
  pumpEvents(50);

  QString lastStatus;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&lastStatus](const QString& text) { lastStatus = text; });

  auto* importMapAction = page.findChild<QAction*>(QStringLiteral("importMapAction"));
  ASSERT_NE(importMapAction, nullptr);

  // 需求 4：导入地图每次都先问「车体 / 本机」，与当前来源无关。
  useImportTarget(page, PageScope::Local, false, local.path(), QString());
  importMapAction->trigger();
  ASSERT_TRUE(waitFor([&page, &local]() {
    return QDir::cleanPath(page.currentDirectory()) == QDir::cleanPath(local.path());
  }, 8000)) << "选本机时导入地图应走本机目录";
  EXPECT_EQ(page.fileScope(), PageScope::Local);

  // 同一次会话里再选车体：同一个入口改从车体目录加载（不依赖当前来源）。
  useImportTarget(page, PageScope::Vehicle, false, QString(), QStringLiteral("second"));
  importMapAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.isRemoteSource() &&
           page.currentDirectory().contains(QStringLiteral("vehicle-maps"));
  }, 8000)) << "选车体时导入地图应走车体缓存：" << lastStatus.toStdString();
}

TEST(JsonEditorPage, ImportMapAsksLocationAndSupportsZip)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir local;
  QTemporaryDir remote;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));

  // 先在本机做一份“地图压缩包”（六文件平铺），作为 zip 导入的输入。
  const QString localZip = local.filePath(QStringLiteral("packed-map.zip"));
  {
    const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();
    QByteArray archive;
    QString zipError;
    ASSERT_TRUE(ant_ui::storage::zipFilesFromDirectory(local.path(), mapFiles, &archive,
                                                       &zipError))
        << zipError.toStdString();
    QFile file(localZip);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(archive), archive.size());
  }
  // 车体端也放一份压缩包（相对 fs_root）。
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("MAPS/load"))));
  const QString remoteZip = QStringLiteral("MAPS/load/factory.zip");
  ASSERT_TRUE(QFile::copy(localZip, QDir(remote.path()).filePath(remoteZip)));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  QString lastStatus;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&lastStatus](const QString& text) { lastStatus = text; });
  auto* importMapAction = page.findChild<QAction*>(QStringLiteral("importMapAction"));
  ASSERT_NE(importMapAction, nullptr);

  const int sampleNodes = [&]() {
    ant_ui::tool::JsonEditorPage probe;
    QString error;
    EXPECT_TRUE(probe.openDirectory(sample, &error)) << error.toStdString();
    return probe.nodeCount();
  }();
  ASSERT_GT(sampleNodes, 0);

  // 1) 本机压缩包：自动解压六个 JSON 再加载。
  useImportTarget(page, PageScope::Local, true, localZip, QString());
  importMapAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.currentDirectory().contains(QStringLiteral("map-imports"));
  }, 8000)) << lastStatus.toStdString();
  EXPECT_EQ(page.nodeCount(), sampleNodes) << "zip 导入后节点数应与原目录一致";
  EXPECT_TRUE(lastStatus.contains(QStringLiteral("已导入地图压缩包")))
      << lastStatus.toStdString();

  // 2) 车体压缩包：按后缀分派到 zip 导入，从车体读缓存后解压。
  useImportTarget(page, PageScope::Vehicle, true, QString(), remoteZip);
  importMapAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.isRemoteSource() &&
           page.currentDirectory().contains(QStringLiteral("map-imports"));
  }, 8000)) << lastStatus.toStdString();
  EXPECT_EQ(page.nodeCount(), sampleNodes);
  EXPECT_TRUE(lastStatus.contains(QStringLiteral("已从车体导入地图压缩包")))
      << lastStatus.toStdString();

  // 3) 取消选择：不改当前地图。
  const QString keptDirectory = page.currentDirectory();
  useCancelledImportTarget(page);
  lastStatus.clear();
  importMapAction->trigger();
  pumpEvents(30);
  EXPECT_EQ(page.currentDirectory(), keptDirectory) << "取消导入不应换图";
  EXPECT_TRUE(lastStatus.contains(QStringLiteral("取消"))) << lastStatus.toStdString();
}

TEST(JsonEditorPage, ImportMapStillWorksWhenOldCacheFileIsLocked)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QTemporaryDir cacheRoot;
  QTemporaryDir work;
  ASSERT_TRUE(cacheRoot.isValid());
  ASSERT_TRUE(work.isValid());

  // 这次测试自己独占一份缓存根，避免碰用户真实的 map-imports 目录。
  const QByteArray previousCacheRoot = qgetenv("ANT_UI_CACHE_ROOT");
  qputenv("ANT_UI_CACHE_ROOT", QDir::toNativeSeparators(cacheRoot.path()).toUtf8());
  struct CacheRootGuard
  {
    QByteArray previous;
    ~CacheRootGuard()
    {
      if (previous.isNull())
      {
        qunsetenv("ANT_UI_CACHE_ROOT");
      }
      else
      {
        qputenv("ANT_UI_CACHE_ROOT", previous);
      }
    }
  } cacheRootGuard{previousCacheRoot};

  const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();
  QByteArray zipBytes;
  QString zipError;
  ASSERT_TRUE(ant_ui::storage::zipFilesFromDirectory(sample, mapFiles, &zipBytes, &zipError))
      << zipError.toStdString();
  const QString zipPath = work.filePath(QStringLiteral("same-map.zip"));
  {
    QFile file(zipPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(zipBytes), zipBytes.size());
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QApplication::processEvents();

  QString error;
  ASSERT_TRUE(page.openMapArchiveFromLocal(zipPath, &error)) << error.toStdString();
  const QString canonical = QDir(page.currentDirectory()).absolutePath();
  EXPECT_EQ(QFileInfo(canonical).fileName(),
            QString::fromLatin1(QCryptographicHash::hash(zipBytes, QCryptographicHash::Sha256)
                                    .toHex()
                                    .left(16)));
  const int nodes = page.nodeCount();

  // 模拟旧缓存里的 meta.json 正被预览/杀毒/另一个实例占用。
  QFile lock(QDir(canonical).filePath(QStringLiteral("meta.json")));
  ASSERT_TRUE(lock.open(QIODevice::ReadOnly));
  error.clear();
  ASSERT_TRUE(page.openMapArchiveFromLocal(zipPath, &error))
      << "旧缓存文件被占用时重新导入不应失败：" << error.toStdString();
  EXPECT_EQ(page.nodeCount(), nodes);
  EXPECT_TRUE(page.currentDirectory().contains(QStringLiteral("map-imports")));
#ifdef Q_OS_WIN
  // Windows 上打不开的文件连目录改名都挡：这次必须落到本次独占的导入目录。
  const QString fallback = QDir(page.currentDirectory()).absolutePath();
  EXPECT_NE(fallback, canonical);
  for (const QString& name : mapFiles)
  {
    EXPECT_TRUE(QFileInfo::exists(QDir(fallback).filePath(name))) << name.toStdString();
  }
#endif

  // 占用解除后（下次导入），固定目录可继续复用。
  lock.close();
  error.clear();
  ASSERT_TRUE(page.openMapArchiveFromLocal(zipPath, &error)) << error.toStdString();
  EXPECT_EQ(QDir(page.currentDirectory()).absolutePath(), canonical);
  EXPECT_EQ(page.nodeCount(), nodes);
}

TEST(JsonEditorPage, CtrlOFollowsFileScope)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir local;
  QTemporaryDir remote;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));
  // 目标车体目录留空：切换到车体时会把当前本机地图写进去，不会触发覆盖确认。
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("second"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setLocalDirectoryChooser(
      [&local](const QString&, QString* directory) {
        *directory = local.path();
        return true;
      });
  page.setVehicleDirectoryChooser(
      [](const QString&, QString* directory) {
        *directory = QStringLiteral("second");
        return true;
      });
  pumpEvents(50);

  // 默认来源是车体；需求 4 后 Ctrl+O 也先问「车体 / 本机」。
  QString openError;
  ASSERT_TRUE(page.openDirectory(local.path(), &openError)) << openError.toStdString();
  EXPECT_EQ(page.fileScope(), PageScope::Local);

  QString lastStatus;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&lastStatus](const QString& text) { lastStatus = text; });

  QShortcut* openShortcut = nullptr;
  for (QShortcut* shortcut : page.findChildren<QShortcut*>())
  {
    if (shortcut->key() == QKeySequence(QKeySequence::Open))
    {
      openShortcut = shortcut;
      break;
    }
  }
  ASSERT_NE(openShortcut, nullptr) << "缺少 Ctrl+O 快捷键";

  useImportTarget(page, PageScope::Local, false, local.path(), QString());
  QMetaObject::invokeMethod(openShortcut, "activated", Qt::DirectConnection);
  ASSERT_TRUE(waitFor([&page, &local]() {
    return QDir::cleanPath(page.currentDirectory()) == QDir::cleanPath(local.path());
  }, 8000)) << "选本机时 Ctrl+O 应打开本机目录";
  EXPECT_EQ(page.fileScope(), PageScope::Local);

  lastStatus.clear();
  useImportTarget(page, PageScope::Vehicle, false, QString(), QStringLiteral("second"));
  QMetaObject::invokeMethod(openShortcut, "activated", Qt::DirectConnection);
  ASSERT_TRUE(waitFor([&page]() {
    return page.isRemoteSource() &&
           page.currentDirectory().contains(QStringLiteral("vehicle-maps"));
  }, 8000)) << "选车体时 Ctrl+O 应打开车体地图；当前目录="
            << page.currentDirectory().toStdString()
            << " remote=" << page.isRemoteSource()
            << " status=" << lastStatus.toStdString();
}

TEST(JsonEditorPage, ImportPointCloudActionFollowsFileScope)
{
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString localPcd = QDir(temp.path()).filePath(QStringLiteral("local.pcd"));
  const QByteArray pcdBytes(
      "# .PCD v0.7\n"
      "VERSION 0.7\n"
      "FIELDS x y z\n"
      "SIZE 4 4 4\n"
      "TYPE F F F\n"
      "COUNT 1 1 1\n"
      "WIDTH 2\n"
      "HEIGHT 1\n"
      "POINTS 2\n"
      "DATA ascii\n"
      "0 0 0\n"
      "1 2 3\n");
  {
    QFile file(localPcd);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(pcdBytes);
  }

  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  const QString remotePcd = QDir(remote.path()).filePath(QStringLiteral("floor.pcd"));
  {
    QFile file(remotePcd);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(pcdBytes);
  }

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setVehicleFileChooser(
      [](const QString&, QString* path) {
        *path = QStringLiteral("floor.pcd");
        return true;
      });
  pumpEvents(50);
  EXPECT_EQ(page.fileScope(), ant_ui::tool::JsonEditorPage::FileScope::Vehicle)
      << "默认来源是车体文件";

  auto* importPcdAction = page.findChild<QAction*>(QStringLiteral("importPcdAction"));
  ASSERT_NE(importPcdAction, nullptr);
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);

  // 需求 4：导入点云也先问「车体 / 本机」，默认仍是上次的位置（首次车体）。
  PageScope askedDefault = PageScope::Local;
  page.setFileLocationChooser([&askedDefault](PageScope defaultScope, PageScope* chosen) {
    askedDefault = defaultScope;
    *chosen = PageScope::Vehicle;
    return true;
  });
  importPcdAction->trigger();
  EXPECT_EQ(askedDefault, PageScope::Vehicle) << "首次导入点云的默认位置应是车体";
  ASSERT_TRUE(waitFor([&canvas]() { return canvas->importedPointCloudAvailable(); }, 8000))
      << "选车体时导入点云应从车体读取";
  EXPECT_GT(canvas->importedPointCloudDisplayCount(), std::size_t{0});

  // 选本机时同一个入口读本机文件（不再受当前文件来源影响）。
  canvas->clearImportedPointCloud();
  ASSERT_FALSE(canvas->importedPointCloudAvailable());
  page.setFileLocationChooser([](PageScope, PageScope* chosen) {
    *chosen = PageScope::Local;
    return true;
  });
  page.setLocalFileChooser([&localPcd](const QString&, QStringList* paths) {
    *paths = QStringList{localPcd};
    return true;
  });
  importPcdAction->trigger();
  ASSERT_TRUE(waitFor([&canvas]() { return canvas->importedPointCloudAvailable(); }, 8000))
      << "选本机时应导入本机点云文件";
}

TEST(JsonEditorPage, LocalPointCloudActionImportsAllChosenFiles)
{
  const ScopedPointCloudDecimation decimation(QStringLiteral("1"));
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString first = QDir(temp.path()).filePath(QStringLiteral("first.pcd"));
  const QString second = QDir(temp.path()).filePath(QStringLiteral("second.pcd"));
  ASSERT_TRUE(writeTestPcd(first, 2));
  ASSERT_TRUE(writeTestPcd(second, 3));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(80);
  page.setFileLocationChooser([](PageScope, PageScope* chosen) {
    *chosen = PageScope::Local;
    return true;
  });
  page.setLocalFileChooser([&first, &second](const QString&, QStringList* paths) {
    *paths = QStringList{first, second};
    return true;
  });
  auto* action = page.findChild<QAction*>(QStringLiteral("importPcdAction"));
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(action, nullptr);
  ASSERT_NE(canvas, nullptr);

  action->trigger();
  ASSERT_TRUE(waitFor([&canvas]() { return canvas->importedPointCloudAvailable(); }, 8000));
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), std::size_t{5})
      << "一次选择两份 PCD 应全部导入，而不是只取第一个路径";
  EXPECT_TRUE(QFileInfo(first).isFile());
  EXPECT_TRUE(QFileInfo(second).isFile());
}

TEST(JsonEditorPage, ImportPointCloudPromptsWhenVehicleDisconnected)
{
  // 需求 4：选车体但未连接时只弹提示窗（发信号），不继续导入、不改状态。
  ant_ui::tool::JsonEditorPage page;
  page.resize(1000, 700);
  page.show();
  pumpEvents(50);

  int promptRequests = 0;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::vehicleConnectionPromptRequested,
                   &page, [&promptRequests]() { ++promptRequests; });
  bool fileChooserCalled = false;
  page.setVehicleFileChooser([&fileChooserCalled](const QString&, QString* path) {
    fileChooserCalled = true;
    *path = QStringLiteral("floor.pcd");
    return true;
  });
  page.setFileLocationChooser([](PageScope, PageScope* chosen) {
    *chosen = PageScope::Vehicle;
    return true;
  });

  auto* importPcdAction = page.findChild<QAction*>(QStringLiteral("importPcdAction"));
  ASSERT_NE(importPcdAction, nullptr);
  importPcdAction->trigger();
  pumpEvents(30);

  EXPECT_EQ(promptRequests, 1) << "未连接选车体必须请求未连接提示";
  EXPECT_FALSE(fileChooserCalled) << "未连接时不能发起车体文件选择/读取";
}

// ------------------------------------------- 点云来源（导入数据可用性）--

TEST(CanvasShim, AutoModeKeepsImportedPointCloud)
{
  ant_ui::view::PointCloud cloud;
  cloud.points.push_back(ant_ui::view::Point3f{1.0f, 2.0f, 3.0f, 0.0f});

  forklift_nav::RvizEmbedWidget canvas;
  canvas.setImportedPointCloud(cloud);
  ASSERT_TRUE(canvas.importedPointCloudAvailable()) << "导入后必须报告可用";

  // 页面把真实可用性传进来；Auto 应选“导入”而不是退回“外部”。
  canvas.setPointCloudDisplayMode(forklift_nav::PointCloudDisplayMode::Auto,
                                  canvas.importedPointCloudAvailable());
  EXPECT_TRUE(canvas.importedPointCloudDisplayEnabled());
  EXPECT_FALSE(canvas.externalPointCloudDisplayEnabled());
}

TEST(CanvasShim, ImportedPointCloudUsesDecimationFactor)
{
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"), QStringLiteral("2"));

  ant_ui::view::PointCloud cloud;
  for (int i = 0; i < 10; ++i)
  {
    cloud.points.push_back(
        ant_ui::view::Point3f{static_cast<float>(i), static_cast<float>(i * 2), 0.0f, 0.0f});
  }

  forklift_nav::RvizEmbedWidget canvas;
  canvas.setImportedPointCloud(cloud);
  const std::size_t displayed = canvas.importedPointCloudDisplayCount();

  // 恢复默认，避免影响后续用例
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"),
                                      QStringLiteral("5"));

  EXPECT_EQ(displayed, 5u) << "系数 2 时应保留第 0/2/4/6/8 点";
  EXPECT_TRUE(canvas.importedPointCloudAvailable());
}

TEST(CanvasShim, ImportedPointCloudIsCentered)
{
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"), QStringLiteral("1"));

  ant_ui::view::PointCloud cloud;
  cloud.points.push_back(ant_ui::view::Point3f{1234.0f, 5678.0f, 0.0f, 0.0f});
  cloud.points.push_back(ant_ui::view::Point3f{1240.0f, 5684.0f, 0.0f, 0.0f});

  forklift_nav::RvizEmbedWidget canvas;
  canvas.resize(800, 600);
  canvas.setImportedPointCloud(cloud);

  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"),
                                      QStringLiteral("5"));

  auto* view = canvas.mapView();
  ASSERT_NE(view, nullptr);
  EXPECT_NEAR(view->camera().center().x(), 1237.0, 0.01);
  EXPECT_NEAR(view->camera().center().y(), 5681.0, 0.01);
}

TEST(JsonEditorPage, SwitchingPointCloudSourceKeepsImportedCloud)
{
  ant_ui::tool::JsonEditorPage page;
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr) << "页面必须承载工具画布替身";

  ant_ui::view::PointCloud cloud;
  cloud.points.push_back(ant_ui::view::Point3f{0.5f, 0.5f, 0.5f, 0.0f});
  canvas->setImportedPointCloud(cloud);

  auto* combo = page.findChild<QComboBox*>(QStringLiteral("pointCloudSource"));
  ASSERT_NE(combo, nullptr) << "缺少点云来源下拉框";

  // 外部 → 自动：Auto 在有导入数据时应重新选中“导入”。
  const int autoIndex = combo->findData(QStringLiteral("auto"));
  const int externalIndex = combo->findData(QStringLiteral("external"));
  ASSERT_GE(autoIndex, 0);
  ASSERT_GE(externalIndex, 0);
  combo->setCurrentIndex(externalIndex);
  EXPECT_FALSE(canvas->importedPointCloudDisplayEnabled());
  combo->setCurrentIndex(autoIndex);
  EXPECT_TRUE(canvas->importedPointCloudDisplayEnabled())
      << "「自动」不能丢掉已导入的点云";
}

// ------------------------------------------------------ 断网补存（N4b）--

TEST(JsonEditorPage, PendingQueueRoundTripRejectsPathTraversal)
{
  QTemporaryDir cache;
  ASSERT_TRUE(cache.isValid());

  EXPECT_TRUE(ant_ui::tool::JsonEditorPage::readPendingQueue(cache.path()).isEmpty());
  EXPECT_TRUE(ant_ui::tool::JsonEditorPage::writePendingQueue(
      cache.path(), {QStringLiteral("nodes.json"), QStringLiteral("edges.json")}));

  const QStringList read = ant_ui::tool::JsonEditorPage::readPendingQueue(cache.path());
  EXPECT_EQ(read.size(), 2);
  EXPECT_TRUE(read.contains(QStringLiteral("nodes.json")));

  // 队列文件是本地状态：非法条目必须被丢弃，不能变成对任意路径的写操作。
  {
    QFile file(ant_ui::tool::JsonEditorPage::pendingQueuePath(cache.path()));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(R"({"version":1,"files":["ok.json","../escape.json","/etc/passwd","dir/x.json"]})");
  }
  const QStringList filtered = ant_ui::tool::JsonEditorPage::readPendingQueue(cache.path());
  EXPECT_EQ(filtered, QStringList{QStringLiteral("ok.json")});

  ant_ui::tool::JsonEditorPage::clearPendingQueue(cache.path());
  EXPECT_TRUE(ant_ui::tool::JsonEditorPage::readPendingQueue(cache.path()).isEmpty());
}

TEST(JsonEditorPage, FailedUploadLeavesRecoverableQueue)
{
  // 用一个"写就失败"的文件系统模拟断网：必须留下待回传记录，
  // 且本地缓存文件（改动本身）不能被破坏。
  class FailingFs : public ant_ui::view::IRemoteFs
  {
  public:
    bool isLocal() const override { return false; }
    QString root() const override { return QStringLiteral("vehicle:/"); }
    bool exists(const QString&) const override { return false; }
    bool stat(const QString&, ant_ui::view::FileEntry*) const override { return false; }
    QStringList list(const QString&) const override { return {}; }
    QByteArray read(const QString&, QString*) const override { return {}; }
    bool writeAtomically(const QString&, const QByteArray&, const QByteArray&,
                         QString* error) override
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("网络不可达");
      }
      return false;
    }
    bool backupDirectory(const QString&, const QString&, QString*) override { return false; }
  };

  const QString sample = sampleMapDirectory();
  QTemporaryDir remote;
  QTemporaryDir cache;
  if (!prepareMirrorDirectories(sample, &remote, &cache))
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QHash<QString, QByteArray> snapshot = snapshotOf(cache.path());
  const QString changed = QStringLiteral("nodes.json");
  const QByteArray edited = [&]() {
    QFile file(QDir(cache.path()).filePath(changed));
    if (!file.open(QIODevice::ReadOnly))
    {
      return QByteArray();
    }
    return file.readAll() + QByteArrayLiteral("\n");
  }();
  ASSERT_FALSE(edited.isEmpty());
  {
    QFile file(QDir(cache.path()).filePath(changed));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(edited);
  }

  FailingFs fs;
  const auto result = ant_ui::tool::JsonEditorPage::uploadChangedFilesTo(
      &fs, remote.path(), cache.path(), &snapshot);
  EXPECT_FALSE(result.error.isEmpty());
  EXPECT_EQ(result.pending, QStringList{changed}) << "失败的文件必须进入待回传队列";
  EXPECT_EQ(result.written, 0);

  // 本地缓存仍是用户改过的内容（补传的数据来源）
  QFile file(QDir(cache.path()).filePath(changed));
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_EQ(file.readAll(), edited);
}

// ------------------------------------------------- 外部点云（N2）--

TEST(CanvasShim, ExternalPointCloudShowsInBothMode)
{
  forklift_nav::RvizEmbedWidget canvas;
  ant_ui::view::PointCloud imported;
  imported.points.push_back(ant_ui::view::Point3f{1.0f, 0.0f, 0.0f, 0.0f});
  canvas.setImportedPointCloud(imported);

  EXPECT_FALSE(canvas.externalPointCloudAvailable()) << "没有数据时可用性必须为 false";
  canvas.setPointCloudDisplayMode(forklift_nav::PointCloudDisplayMode::External,
                                  canvas.importedPointCloudAvailable());
  // 这两个 Enabled 查询表达的是"当前模式下是否选中该来源"（与工具 rviz 的
  // Display::isEnabled 语义一致），真正有没有数据要看 *Available()。
  EXPECT_TRUE(canvas.externalPointCloudDisplayEnabled());
  EXPECT_FALSE(canvas.externalPointCloudAvailable());

  ant_ui::view::PointCloud external;
  external.points.push_back(ant_ui::view::Point3f{0.0f, 1.0f, 0.0f, 0.0f});
  external.points.push_back(ant_ui::view::Point3f{0.0f, 2.0f, 0.0f, 0.0f});
  canvas.setExternalPointCloud(external);
  EXPECT_TRUE(canvas.externalPointCloudAvailable());
  EXPECT_EQ(canvas.externalPointCloudSummary(), QStringLiteral("vehicle:2 点"));

  canvas.setPointCloudDisplayMode(forklift_nav::PointCloudDisplayMode::Both,
                                  canvas.importedPointCloudAvailable());
  EXPECT_TRUE(canvas.externalPointCloudDisplayEnabled());
  EXPECT_TRUE(canvas.importedPointCloudDisplayEnabled());

  // 清空外部来源后，`同时` 只剩导入
  canvas.setExternalPointCloud(ant_ui::view::PointCloud());
  EXPECT_FALSE(canvas.externalPointCloudAvailable());
  EXPECT_TRUE(canvas.externalPointCloudSummary().isEmpty());
}

// ------------------------------------------------- 右侧「站点」属性页 --

TEST(JsonEditorPage, PropertyTabsHasMapAndStationPages)
{
  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QApplication::processEvents();

  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  ASSERT_NE(tabs, nullptr) << "右侧缺少站点/路线标签页";
  ASSERT_EQ(tabs->count(), 2);
  EXPECT_EQ(tabs->tabText(0), QStringLiteral("站点"));
  EXPECT_EQ(tabs->tabText(1), QStringLiteral("路线"));
  EXPECT_EQ(tabs->currentIndex(), 0) << "默认显示站点页";
  auto* propertyPanel = page.findChild<ant_ui::tool::MapPropertyPanel*>();
  ASSERT_NE(propertyPanel, nullptr);
  EXPECT_EQ(tabs->indexOf(propertyPanel), -1) << "需求 14：属性页不得加入页签";
  EXPECT_TRUE(propertyPanel->isHidden());
  EXPECT_NE(page.findChild<ant_ui::tool::StationPropertyPanel*>(), nullptr);
  EXPECT_NE(page.findChild<ant_ui::tool::RoutePropertyPanel*>(), nullptr);
}

TEST(JsonEditorPage, OperationLogInNonModalDialog)
{
  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  pumpEvents(150);

  auto* panel = page.findChild<ant_ui::tool::MapPropertyPanel*>();
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* log = page.findChild<forklift_nav::EditorLogWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  auto* dialog = page.findChild<QDialog*>(QStringLiteral("operationLogDialog"));
  auto* logAction = page.findChild<QAction*>(QStringLiteral("logAction"));
  ASSERT_NE(panel, nullptr) << "缺少地图属性页对象";
  ASSERT_NE(tabs, nullptr) << "缺少站点/路线页签";
  ASSERT_NE(log, nullptr) << "缺少操作日志控件";
  ASSERT_NE(layoutManager, nullptr) << "缺少编辑器布局管理器";
  ASSERT_NE(dialog, nullptr) << "缺少非模态日志窗口";
  ASSERT_NE(logAction, nullptr) << "缺少顶栏操作日志 action";

  EXPECT_EQ(tabs->indexOf(panel), -1) << "需求 14：属性页不再加入页签";
  EXPECT_FALSE(panel->isAncestorOf(log)) << "日志不应再挂在属性页底部";
  EXPECT_TRUE(dialog->isAncestorOf(log)) << "日志控件应挂在单例日志窗口内";
  EXPECT_FALSE(dialog->isVisible()) << "日志窗口默认关闭";
  EXPECT_EQ(log->getDisplayMode(), forklift_nav::EditorLogWidget::EXPANDED);
  auto* floatFrame = layoutManager->floatLogFrame();
  ASSERT_NE(floatFrame, nullptr);
  EXPECT_TRUE(floatFrame->isHidden()) << "画布上的日志浮层应隐藏";
  auto* logView = log->logView();
  ASSERT_NE(logView, nullptr);
  EXPECT_EQ(logView->focusPolicy(), Qt::NoFocus) << "日志不应抢画布快捷键";

  const int logWidgetCount = page.findChildren<forklift_nav::EditorLogWidget*>().size();
  logAction->trigger();
  pumpEvents(80);
  EXPECT_TRUE(dialog->isVisible()) << "点顶栏按钮应打开非模态日志窗口";
  EXPECT_GT(log->height(), 100) << "日志窗口内应有实际高度";

  log->clearLog();
  log->log(forklift_nav::ELogOperation::OTHER, QStringLiteral("测试日志"));
  pumpEvents(20);
  auto* count = log->findChild<QLabel*>(QStringLiteral("countLabel"));
  ASSERT_NE(count, nullptr);
  EXPECT_EQ(count->text(), QStringLiteral("1 条"));

  // Ant 风格日志窗口：搜索/类型过滤/复制/清空入口齐全；过滤不改变日志数据。
  auto* search = dialog->findChild<QLineEdit*>(QStringLiteral("operationLogSearchInput"));
  auto* typeFilter = dialog->findChild<QComboBox*>(QStringLiteral("operationLogTypeFilter"));
  auto* copyButton = dialog->findChild<QPushButton*>(QStringLiteral("operationLogCopyButton"));
  auto* clearLogButton = dialog->findChild<QPushButton*>(QStringLiteral("operationLogClearButton"));
  ASSERT_NE(search, nullptr) << "缺少日志搜索框";
  ASSERT_NE(typeFilter, nullptr) << "缺少日志类型过滤下拉框";
  ASSERT_NE(copyButton, nullptr) << "缺少复制日志按钮";
  ASSERT_NE(clearLogButton, nullptr) << "缺少清空日志按钮";
  EXPECT_TRUE(clearLogButton->isHidden()) << "需求 5：清空日志按钮仅隐藏不删除";
  EXPECT_TRUE(search->isVisible());
  EXPECT_GE(typeFilter->count(), 2);
  search->setText(QStringLiteral("不存在的关键字"));
  pumpEvents(20);
  EXPECT_EQ(log->visibleLogCount(), 0);
  EXPECT_TRUE(log->logView()->toPlainText().contains(QStringLiteral("没有匹配的日志")));
  search->clear();
  pumpEvents(20);
  EXPECT_EQ(log->visibleLogCount(), 1);
  EXPECT_EQ(count->text(), QStringLiteral("1 条"));

  dialog->hide();
  pumpEvents(20);
  EXPECT_FALSE(dialog->isVisible());
  logAction->trigger();
  pumpEvents(80);
  EXPECT_TRUE(dialog->isVisible()) << "关闭后应能再次打开";
  EXPECT_EQ(page.findChildren<forklift_nav::EditorLogWidget*>().size(), logWidgetCount)
      << "反复开关不得新增日志控件";
  EXPECT_EQ(count->text(), QStringLiteral("1 条")) << "关闭窗口不应清空日志历史";

  log->setDisplayMode(forklift_nav::EditorLogWidget::COLLAPSED);
  pumpEvents(50);
  EXPECT_TRUE(logView->isHidden()) << "折叠后只保留标题栏";
  log->setDisplayMode(forklift_nav::EditorLogWidget::EXPANDED);
  pumpEvents(50);
  EXPECT_FALSE(logView->isHidden());

  auto* clear = log->clearButton();
  ASSERT_NE(clear, nullptr) << "缺少日志清空按钮";
  clear->click();
  pumpEvents(20);
  EXPECT_EQ(log->getLogCount(), 0);
  EXPECT_EQ(count->text(), QStringLiteral("0 条"));
}

TEST(JsonEditorPage, OperationLogOmitsJsonSchemaV2)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(120);
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);

  auto* log = page.findChild<forklift_nav::EditorLogWidget*>();
  ASSERT_NE(log, nullptr);
  ASSERT_NE(log->logView(), nullptr);
  const QString logText = log->logView()->toPlainText();
  EXPECT_TRUE(logText.contains(QStringLiteral("加载地图")))
      << "打开地图应仍写入操作日志：" << logText.toStdString();
  EXPECT_FALSE(logText.contains(QStringLiteral("JSON schema_v2")))
      << "日志不应再显示 JSON schema_v2 文案：" << logText.toStdString();
}

TEST(JsonEditorPage, VehicleSaveAppendsOperationLog)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir local;
  QTemporaryDir remote;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("deploy"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(local.path(), &error)) << error.toStdString();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setVehicleDirectoryChooser(
      [](const QString&, QString* directory) {
        *directory = QStringLiteral("deploy");
        return true;
      });
  pumpEvents(50);

  auto* switchAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  auto* log = page.findChild<forklift_nav::EditorLogWidget*>();
  ASSERT_NE(switchAction, nullptr);
  ASSERT_NE(saveAction, nullptr);
  ASSERT_NE(log, nullptr);

  switchAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Vehicle;
  }, 8000));
  ASSERT_TRUE(waitFor([&remote]() {
    return QFile::exists(QDir(remote.path()).filePath(QStringLiteral("deploy/nodes.json")));
  }, 8000));

  // 清掉切换/首次写入日志，只验证显式保存追加的车体侧记录。
  log->clearLog();
  page.setVehiclePose(1.0, 2.0, 0.0);
  QString addError;
  ASSERT_TRUE(page.addStationAtVehiclePose(&addError)) << addError.toStdString();
  // 需求 5：显式保存写一个车体 zip，日志描述为「保存地图压缩包」。
  useVehicleSaveTarget(page, QStringLiteral("deploy"), QStringLiteral("log-save.zip"));
  saveAction->trigger();
  const QString remoteZip =
      QDir(remote.path()).filePath(QStringLiteral("deploy/log-save.zip"));
  ASSERT_TRUE(waitFor([&remoteZip]() { return QFileInfo::exists(remoteZip); }, 8000))
      << "车体保存应写出压缩包";
  ASSERT_TRUE(waitFor(
      [&log]() {
        return log->logView() != nullptr &&
               log->logView()->toPlainText().contains(QStringLiteral("保存地图压缩包"));
      },
      8000))
      << "保存后应追加车体侧操作日志";
  const QString text = log->logView() != nullptr ? log->logView()->toPlainText() : QString();
  EXPECT_TRUE(text.contains(QStringLiteral("保存地图压缩包"))) << text.toStdString();
  EXPECT_TRUE(text.contains(QStringLiteral("位置: 车体"))) << text.toStdString();
  EXPECT_TRUE(text.contains(QStringLiteral("log-save.zip"))) << text.toStdString();
  EXPECT_FALSE(text.contains(QStringLiteral("保存地图压缩包到车体失败")))
      << text.toStdString();

  // 再保存一次：换一个目标名（同目标会先弹“确认覆盖”），仍应正常写车体并记录日志。
  log->clearLog();
  useVehicleSaveTarget(page, QStringLiteral("deploy"), QStringLiteral("log-save-2.zip"));
  saveAction->trigger();
  const QString secondZip =
      QDir(remote.path()).filePath(QStringLiteral("deploy/log-save-2.zip"));
  ASSERT_TRUE(waitFor([&secondZip]() { return QFileInfo::exists(secondZip); }, 8000));
  ASSERT_TRUE(waitFor(
      [&log]() {
        return log->logView() != nullptr &&
               log->logView()->toPlainText().contains(QStringLiteral("保存地图压缩包"));
      },
      8000));
  const QString secondText =
      log->logView() != nullptr ? log->logView()->toPlainText() : QString();
  EXPECT_TRUE(secondText.contains(QStringLiteral("位置: 车体"))) << secondText.toStdString();
}

TEST(JsonEditorPage, VehicleInfoActionInConfigGroup)
{
  // 本用例同时核对「图标调整」在保存右侧的顺序，需显式开启（默认隐藏）。
  ScopedConfigValue showIconAdjust(QStringLiteral("show_vehicle_icon_adjust"),
                                   QStringLiteral("true"));
  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  pumpEvents(150);

  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  auto* action = page.findChild<QAction*>(QStringLiteral("vehicleInfoAction"));
  auto* button = sidebarButton(&page, QStringLiteral("vehicleInfoAction"));
  auto* stack = page.findChild<QStackedWidget*>(QStringLiteral("deployToolSidebarStack"));
  ASSERT_NE(layoutManager, nullptr) << "缺少编辑器布局管理器";
  ASSERT_NE(action, nullptr) << "缺少车体实时信息 action";
  ASSERT_NE(button, nullptr) << "配置组缺少车体实时信息按钮";
  ASSERT_NE(stack, nullptr);

  EXPECT_EQ(action->text(), QStringLiteral("车体实时信息"));
  EXPECT_EQ(button->defaultAction(), action);
  EXPECT_FALSE(button->toolTip().isEmpty()) << "车体实时信息按钮应有提示文字";
  EXPECT_TRUE(button->parentWidget() == stack->widget(3))
      << "车体实时信息应位于配置分组页";
  EXPECT_EQ(sidebarButtonTexts(stack->widget(3)),
            (QStringList{QStringLiteral("车体配置"), QStringLiteral("初始化位置"),
                         QStringLiteral("车体实时信息")}));
  EXPECT_EQ(page.findChild<QPushButton*>(QStringLiteral("vehicleInfoButton")), nullptr)
      << "旧的属性页底部按钮应已删除";
  ASSERT_NE(layoutManager->vehicleInfoBtn(), nullptr);
  EXPECT_TRUE(layoutManager->vehicleInfoBtn()->isHidden())
      << "原左下角按钮继续隐藏，避免重复入口";
  EXPECT_TRUE(action->toolTip().contains(QStringLiteral("声光")));

  // 「保存」右侧紧邻「图标调整」，不能插入到保存左侧。
  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  auto* iconAdjustAction =
      page.findChild<QAction*>(QStringLiteral("vehicleIconAdjustAction"));
  auto* topBar = page.findChild<QToolBar*>(QStringLiteral("deployToolActionBar"));
  ASSERT_NE(saveAction, nullptr);
  ASSERT_NE(iconAdjustAction, nullptr) << "缺少车体图标调整 action";
  ASSERT_NE(topBar, nullptr);
  const QList<QAction*> barActions = topBar->actions();
  const int saveIndex = barActions.indexOf(saveAction);
  const int adjustIndex = barActions.indexOf(iconAdjustAction);
  ASSERT_GE(saveIndex, 0);
  ASSERT_GE(adjustIndex, 0);
  EXPECT_EQ(adjustIndex, saveIndex + 1) << "图标调整应紧邻保存右侧";
  EXPECT_EQ(iconAdjustAction->text(), QStringLiteral("图标调整"));

  // 先断开展示槽（避免无头测试弹出旧位姿信息框），再用计数器验证 action
  // 不会再走旧 vehicleInfoClicked；点击应打开新的声光实时信息弹窗。
  ASSERT_TRUE(layoutManager->disconnect(SIGNAL(vehicleInfoClicked())))
      << "应先断开 showVehicleInfo，避免无头测试被模态框阻塞";
  int oldEmitted = 0;
  QObject::connect(layoutManager, &forklift_nav::EditorLayoutManager::vehicleInfoClicked,
                   layoutManager, [&oldEmitted]() { ++oldEmitted; });

  QString openedDialogName;
  bool dialogInspected = false;
  QTimer poller;
  QObject::connect(&poller, &QTimer::timeout, [&]() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (dialog == nullptr)
    {
      return;
    }
    openedDialogName = dialog->objectName();
    poller.stop();
    if (dialog->objectName() != QStringLiteral("vehicleRealtimeInfoDialog"))
    {
      ADD_FAILURE() << "车体实时信息打开了错误弹窗：" << openedDialogName.toStdString();
      dialog->reject();
      return;
    }
    dialogInspected = true;
    auto* heading = dialog->findChild<QLabel*>(QStringLiteral("vehicleRealtimeHeading"));
    auto* connection =
        dialog->findChild<QLabel*>(QStringLiteral("vehicleRealtimeConnectionLabel"));
    auto* code = dialog->findChild<QLabel*>(QStringLiteral("vehicleRealtimeCodeLabel"));
    auto* level = dialog->findChild<QLabel*>(QStringLiteral("vehicleRealtimeLevelLabel"));
    auto* source = dialog->findChild<QLabel*>(QStringLiteral("vehicleRealtimeSourceLabel"));
    auto* config = dialog->findChild<QLabel*>(QStringLiteral("vehicleRealtimeConfigLabel"));
    auto* received = dialog->findChild<QLabel*>(QStringLiteral("vehicleRealtimeReceivedLabel"));
    ASSERT_NE(heading, nullptr);
    EXPECT_EQ(heading->text(), QStringLiteral("声光控制实时状态"));
    ASSERT_NE(connection, nullptr);
    EXPECT_EQ(connection->text(), QStringLiteral("未连接"));
    ASSERT_NE(code, nullptr);
    EXPECT_EQ(code->text(), QStringLiteral("—"));
    ASSERT_NE(level, nullptr);
    EXPECT_EQ(level->text(), QStringLiteral("未连接"));
    ASSERT_NE(source, nullptr);
    EXPECT_EQ(source->text(), QStringLiteral("—"));
    ASSERT_NE(config, nullptr);
    EXPECT_TRUE(config->text().contains(QStringLiteral("signal_outputs")));
    ASSERT_NE(received, nullptr);
    EXPECT_EQ(received->text(), QStringLiteral("尚未收到数据"));
    EXPECT_NE(dialog->findChild<QPushButton*>(QStringLiteral("vehicleRealtimeCloseButton")),
              nullptr);
    dialog->reject();
  });
  poller.start(10);
  action->trigger();
  pumpEvents(20);
  poller.stop();
  EXPECT_EQ(oldEmitted, 0) << "新入口不应再触发工具旧位姿弹窗";
  EXPECT_TRUE(dialogInspected) << "未打开声光实时信息弹窗：" << openedDialogName.toStdString();
}

TEST(JsonEditorPage, VehicleIconAdjustVisibilityFollowsConfig)
{
  // 缺省（没有该键）：默认隐藏，action 保留供程序内调用，但不加入顶栏。
  {
    ant_ui::tool::JsonEditorPage page;
    page.resize(1280, 820);
    page.show();
    pumpEvents(80);
    auto* toolbar =
        page.findChild<QToolBar*>(QStringLiteral("deployToolActionBar"));
    auto* action =
        page.findChild<QAction*>(QStringLiteral("vehicleIconAdjustAction"));
    ASSERT_NE(toolbar, nullptr);
    ASSERT_NE(action, nullptr);
    EXPECT_EQ(toolbar->actions().indexOf(action), -1)
        << "默认不应显示图标调整按钮";
    EXPECT_EQ(toolbar->widgetForAction(action), nullptr);
  }

  // 显式 true：显示，且紧邻保存右侧。
  {
    ScopedConfigValue show(QStringLiteral("show_vehicle_icon_adjust"), QStringLiteral("true"));
    ant_ui::tool::JsonEditorPage page;
    page.resize(1280, 820);
    page.show();
    pumpEvents(80);
    auto* toolbar =
        page.findChild<QToolBar*>(QStringLiteral("deployToolActionBar"));
    auto* action =
        page.findChild<QAction*>(QStringLiteral("vehicleIconAdjustAction"));
    auto* save = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
    ASSERT_NE(toolbar, nullptr);
    ASSERT_NE(action, nullptr);
    ASSERT_NE(save, nullptr);
    EXPECT_EQ(toolbar->actions().indexOf(action), toolbar->actions().indexOf(save) + 1)
        << "show_vehicle_icon_adjust=true 时应显示在保存右侧";
  }
}

TEST(JsonEditorPage, VehicleIconAdjustPopupStepsAndResets)
{
  ScopedConfigValue showIconAdjust(QStringLiteral("show_vehicle_icon_adjust"),
                                   QStringLiteral("true"));
  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  pumpEvents(150);

  auto* action = page.findChild<QAction*>(QStringLiteral("vehicleIconAdjustAction"));
  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(action, nullptr);
  ASSERT_NE(view, nullptr);
  ASSERT_TRUE(view->hasVehicleImage()) << "默认应加载内置 PNG 图标";
  EXPECT_NEAR(view->vehicleImageAnchorNormalized().x(), 0.8, 1e-6);
  EXPECT_NEAR(view->vehicleImageAnchorNormalized().y(), 0.5, 1e-6);

  action->trigger();
  pumpEvents(50);
  auto* popup =
      page.findChild<ant_ui::ui::VehicleIconAdjustPopup*>(QStringLiteral("vehicleIconAdjustPopup"));
  ASSERT_NE(popup, nullptr);
  EXPECT_TRUE(popup->isVisible());
  auto* rotateRight =
      popup->findChild<QPushButton*>(QStringLiteral("vehicleIconRotateRightButton"));
  auto* forward =
      popup->findChild<QPushButton*>(QStringLiteral("vehicleIconMoveForwardButton"));
  auto* left = popup->findChild<QPushButton*>(QStringLiteral("vehicleIconMoveLeftButton"));
  auto* reset = popup->findChild<QPushButton*>(QStringLiteral("vehicleIconResetButton"));
  ASSERT_NE(rotateRight, nullptr);
  ASSERT_NE(forward, nullptr);
  ASSERT_NE(left, nullptr);
  ASSERT_NE(reset, nullptr);
  EXPECT_FALSE(reset->isEnabled()) << "默认值下重置无意义";

  // 面板只发出步进请求；页面按 5°/0.05 m 累计，并立即推给当前画布视图。
  rotateRight->click();
  forward->click();
  left->click();
  EXPECT_DOUBLE_EQ(page.vehicleImageAdjust().rotationDeg,
                   ant_ui::view::kVehicleIconRotateStepDegrees);
  EXPECT_DOUBLE_EQ(page.vehicleImageAdjust().offsetForwardMeters,
                   ant_ui::view::kVehicleIconMoveStepMeters);
  EXPECT_DOUBLE_EQ(page.vehicleImageAdjust().offsetLeftMeters,
                   ant_ui::view::kVehicleIconMoveStepMeters);
  EXPECT_DOUBLE_EQ(view->vehicleImageAdjust().rotationDeg,
                   ant_ui::view::kVehicleIconRotateStepDegrees);
  EXPECT_DOUBLE_EQ(view->vehicleImageAdjust().offsetForwardMeters,
                   ant_ui::view::kVehicleIconMoveStepMeters);
  auto* rotationLabel =
      popup->findChild<QLabel*>(QStringLiteral("vehicleIconRotationLabel"));
  ASSERT_NE(rotationLabel, nullptr);
  EXPECT_EQ(rotationLabel->text(), QStringLiteral("5.0°"));
  EXPECT_TRUE(reset->isEnabled());
  EXPECT_TRUE(popup->isVisible()) << "点击面板内按钮不应收起面板";

  reset->click();
  EXPECT_DOUBLE_EQ(page.vehicleImageAdjust().rotationDeg, 0.0);
  EXPECT_DOUBLE_EQ(page.vehicleImageAdjust().offsetForwardMeters, 0.0);
  EXPECT_DOUBLE_EQ(page.vehicleImageAdjust().offsetLeftMeters, 0.0);
  EXPECT_DOUBLE_EQ(view->vehicleImageAdjust().rotationDeg, 0.0);
  EXPECT_FALSE(reset->isEnabled());
  EXPECT_TRUE(popup->isVisible());

  // 再次点击顶栏 action：已打开则收起。
  action->trigger();
  pumpEvents(30);
  EXPECT_FALSE(popup->isVisible());
}

TEST(JsonEditorPage, VehicleRealtimeInfoLoadsVehicleConfig)
{
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  const QString configDir =
      QDir(remote.path()).filePath(QStringLiteral("workspace/config/sensor"));
  ASSERT_TRUE(QDir().mkpath(configDir));
  QString outputs = ant_ui::test::signalOutputsYaml();
  outputs.replace(
      QStringLiteral("C2500007: {rank: 1, light_mode: 1, horn_sound: 1, description: 测试}"),
      QStringLiteral("C1121002: {rank: 1, light_mode: 1, horn_sound: 1, "
                     "description: 叉车防撞条触发}"));
  QFile configFile(QDir(configDir).filePath(QStringLiteral("signal_outputs_light_strip.yaml")));
  ASSERT_TRUE(configFile.open(QIODevice::WriteOnly));
  ASSERT_EQ(configFile.write(outputs.toUtf8()), outputs.toUtf8().size());
  configFile.close();

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);
  ScopedConfigValue timeout(QStringLiteral("active_code_timeout_ms"), QStringLiteral("10000"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true, QStringLiteral("127.0.0.1:19310"));
  page.setVehicleActiveCode(QStringLiteral("C1121002"));
  pumpEvents(30);

  auto* action = page.findChild<QAction*>(QStringLiteral("vehicleInfoAction"));
  ASSERT_NE(action, nullptr);

  bool inspected = false;
  QString lastSource;
  QString lastDescription;
  QElapsedTimer deadline;
  deadline.start();
  QTimer poller;
  QObject::connect(&poller, &QTimer::timeout, [&]() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (dialog == nullptr ||
        dialog->objectName() != QStringLiteral("vehicleRealtimeInfoDialog"))
    {
      return;
    }
    auto* source =
        dialog->findChild<QLabel*>(QStringLiteral("vehicleRealtimeSourceLabel"));
    auto* description =
        dialog->findChild<QLabel*>(QStringLiteral("vehicleRealtimeDescriptionLabel"));
    auto* name = dialog->findChild<QLabel*>(QStringLiteral("vehicleRealtimeNameLabel"));
    auto* code = dialog->findChild<QLabel*>(QStringLiteral("vehicleRealtimeCodeLabel"));
    auto* level = dialog->findChild<QLabel*>(QStringLiteral("vehicleRealtimeLevelLabel"));
    if (source == nullptr || description == nullptr || name == nullptr ||
        code == nullptr || level == nullptr)
    {
      return;
    }
    lastSource = source->text();
    lastDescription = description->text();
    if (lastSource == QStringLiteral("outputs.C1121002"))
    {
      inspected = true;
      poller.stop();
      EXPECT_EQ(code->text(), QStringLiteral("C1121002"));
      EXPECT_EQ(level->text(), QStringLiteral("ERROR"));
      EXPECT_EQ(name->text(), QStringLiteral("叉车防撞条触发"));
      EXPECT_EQ(description->text(), QStringLiteral("叉车防撞条触发"));
      dialog->reject();
      return;
    }
    if (deadline.elapsed() > 6000)
    {
      poller.stop();
      ADD_FAILURE() << "异步读取车体声光配置超时，source=" << lastSource.toStdString()
                    << " description=" << lastDescription.toStdString();
      dialog->reject();
    }
  });
  poller.start(50);
  action->trigger();
  pumpEvents(30);
  poller.stop();
  EXPECT_TRUE(inspected) << "未在弹窗内读到车体信号配置：" << lastSource.toStdString()
                         << " / " << lastDescription.toStdString();
}

TEST(JsonEditorPage, VehicleRealtimeInfoDialogShowsStatusFields)
{
  auto outputs = ant_ui::test::signalOutputsYaml();
  outputs.replace(
      QStringLiteral("C2500007: {rank: 1, light_mode: 1, horn_sound: 1, description: 测试}"),
      QStringLiteral("C1121002: {rank: 1, light_mode: 1, horn_sound: 1, "
                     "description: 叉车防撞条触发}"));
  const forklift_nav::VehicleErrorCatalog catalog =
      forklift_nav::makeVehicleErrorCatalog(outputs.toUtf8());
  ASSERT_TRUE(catalog.configError.isEmpty()) << catalog.configError.toStdString();

  ant_ui::ui::VehicleRealtimeInfoSnapshot snapshot;
  snapshot.state = forklift_nav::resolveVehicleErrorState(
      true, QStringLiteral("C1121002"), catalog, 2000);
  snapshot.state.receivedAt = QDateTime::fromString(
      QStringLiteral("2026-12-15 14:25:09.465"), QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
  snapshot.configPath =
      QStringLiteral("/home/wel/work/workspace/config/sensor/signal_outputs_light_strip.yaml");
  ant_ui::ui::VehicleRealtimeInfoDialog dialog([&snapshot]() { return snapshot; });

  auto labelText = [&dialog](const char* name) {
    auto* label = dialog.findChild<QLabel*>(QString::fromLatin1(name));
    return label != nullptr ? label->text() : QStringLiteral("<missing>");
  };
  EXPECT_EQ(labelText("vehicleRealtimeHeading"), QStringLiteral("声光控制实时状态"));
  EXPECT_EQ(labelText("vehicleRealtimeConnectionLabel"), QStringLiteral("已连接"));
  EXPECT_EQ(labelText("vehicleRealtimeCodeLabel"), QStringLiteral("C1121002"));
  EXPECT_EQ(labelText("vehicleRealtimeLevelLabel"), QStringLiteral("ERROR"));
  EXPECT_EQ(labelText("vehicleRealtimeNameLabel"), QStringLiteral("叉车防撞条触发"));
  EXPECT_EQ(labelText("vehicleRealtimeDescriptionLabel"), QStringLiteral("叉车防撞条触发"));
  EXPECT_EQ(labelText("vehicleRealtimeSourceLabel"), QStringLiteral("outputs.C1121002"));
  EXPECT_EQ(labelText("vehicleRealtimeConfigLabel"), snapshot.configPath);
  EXPECT_EQ(labelText("vehicleRealtimeReceivedLabel"),
            QStringLiteral("2026-12-15 14:25:09.465"));

  // 读取配置期间：连接与 code 已是实时值，等级/名称/来源先占位，不误报未知状态。
  snapshot.loadingConfig = true;
  dialog.refreshNow();
  EXPECT_EQ(labelText("vehicleRealtimeConnectionLabel"), QStringLiteral("已连接"));
  EXPECT_EQ(labelText("vehicleRealtimeCodeLabel"), QStringLiteral("C1121002"));
  EXPECT_EQ(labelText("vehicleRealtimeLevelLabel"), QStringLiteral("—"));
  EXPECT_EQ(labelText("vehicleRealtimeNameLabel"), QStringLiteral("正在读取配置…"));
  EXPECT_EQ(labelText("vehicleRealtimeSourceLabel"), QStringLiteral("—"));

  // 配置读取失败/无效时显示配置错误说明，而不是空白或停在读取中。
  snapshot.loadingConfig = false;
  forklift_nav::VehicleErrorCatalog failed;
  failed.configError = QStringLiteral("读取车体声光配置失败：连接超时");
  snapshot.state = forklift_nav::resolveVehicleErrorState(
      true, QStringLiteral("C1121002"), failed, 2000);
  dialog.refreshNow();
  EXPECT_EQ(labelText("vehicleRealtimeLevelLabel"), QStringLiteral("UNKNOWN"));
  EXPECT_EQ(labelText("vehicleRealtimeNameLabel"), QStringLiteral("声光配置错误"));
  EXPECT_EQ(labelText("vehicleRealtimeDescriptionLabel"), failed.configError);
}

TEST(JsonEditorPage, StationPanelShowsSelectedStationLocked)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* panel = page.findChild<ant_ui::tool::StationPropertyPanel*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(panel, nullptr);

  const QStringList ids = firstNodeIds(temp.path(), 1);
  ASSERT_FALSE(ids.isEmpty());
  editor->selectNodes(ids);
  pumpEvents(50);
  EXPECT_EQ(editor->selectedNodeIds(), ids);

  tabs->setCurrentIndex(0);
  pumpEvents(50);

  auto* idEdit = panel->findChild<QLineEdit*>(QStringLiteral("stationIdEdit"));
  auto* nameEdit = panel->findChild<QLineEdit*>(QStringLiteral("stationNameEdit"));
  auto* xSpin = panel->findChild<QDoubleSpinBox*>(QStringLiteral("stationX"));
  auto* floorSpin = panel->findChild<QSpinBox*>(QStringLiteral("stationFloor"));
  auto* editBtn = panel->findChild<QPushButton*>(QStringLiteral("stationEditBtn"));
  auto* saveBtn = panel->findChild<QPushButton*>(QStringLiteral("stationSaveBtn"));
  auto* cancelBtn = panel->findChild<QPushButton*>(QStringLiteral("stationCancelBtn"));
  ASSERT_NE(idEdit, nullptr);
  ASSERT_NE(nameEdit, nullptr);
  ASSERT_NE(xSpin, nullptr);
  ASSERT_NE(floorSpin, nullptr);
  ASSERT_NE(editBtn, nullptr);
  ASSERT_NE(saveBtn, nullptr);
  ASSERT_NE(cancelBtn, nullptr);

  const QJsonObject record = editor->nodeRecord(ids.front());
  const QJsonObject position = record.value(QStringLiteral("position")).toObject();
  EXPECT_EQ(idEdit->text(), ids.front());
  EXPECT_EQ(nameEdit->text(), record.value(QStringLiteral("name")).toString());
  EXPECT_NEAR(xSpin->value(), position.value(QStringLiteral("x")).toDouble(), 1e-6);
  EXPECT_EQ(floorSpin->value(), record.value(QStringLiteral("floor")).toInt(1));

  // 需求 15：Qx–Qw 四行（输入框与标签）隐藏，但控件/写回逻辑仍保留。
  for (const QString& fieldName : {QStringLiteral("stationQx"), QStringLiteral("stationQy"),
                                   QStringLiteral("stationQz"), QStringLiteral("stationQw")})
  {
    auto* spin = panel->findChild<QDoubleSpinBox*>(fieldName);
    ASSERT_NE(spin, nullptr) << fieldName.toStdString();
    EXPECT_TRUE(spin->isHidden()) << fieldName.toStdString();
  }
  for (QLabel* label : panel->findChildren<QLabel*>())
  {
    if (label->text() == QStringLiteral("Qx") || label->text() == QStringLiteral("Qy") ||
        label->text() == QStringLiteral("Qz") || label->text() == QStringLiteral("Qw"))
    {
      EXPECT_TRUE(label->isHidden()) << label->text().toStdString();
    }
  }

  // 站点信息按只读展示：状态文字与修改、保存、取消按钮全部隐藏。
  EXPECT_TRUE(nameEdit->isReadOnly());
  EXPECT_TRUE(xSpin->isReadOnly());
  EXPECT_TRUE(editBtn->isHidden());
  EXPECT_EQ(editBtn->text(), QStringLiteral("修改"));
  EXPECT_TRUE(saveBtn->isHidden());
  EXPECT_TRUE(cancelBtn->isHidden());

  // 站点操作：隐藏「修改站点属性」，加入「关联区域」操作列表。
  auto* modifyStationBtn = panel->findChild<QPushButton*>(QStringLiteral("stationModifyBtn"));
  ASSERT_NE(modifyStationBtn, nullptr);
  EXPECT_TRUE(modifyStationBtn->isHidden());
  EXPECT_EQ(panel->findChild<QPushButton*>(QStringLiteral("stationEditRecordBtn")), nullptr);
  auto* regionBtn = panel->findChild<QToolButton*>(QStringLiteral("stationRegionBtn"));
  ASSERT_NE(regionBtn, nullptr);
  ASSERT_NE(regionBtn->menu(), nullptr);
  ASSERT_TRUE(regionBtn->isEnabled());
  editor->populateStationRegionMenu(regionBtn->menu());
  QStringList regionTexts;
  for (QAction* action : regionBtn->menu()->actions())
  {
    regionTexts.push_back(action->text());
  }
  EXPECT_EQ(regionTexts,
            (QStringList{QStringLiteral("添加到区域"), QStringLiteral("从区域移除"),
                         QStringLiteral("移除整个区域"),
                         QStringLiteral("新建关联区域并添加...")}));
}

TEST(JsonEditorPage, StationPanelEditSaveRoundTrip)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* panel = page.findChild<ant_ui::tool::StationPropertyPanel*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(panel, nullptr);
  const QStringList ids = firstNodeIds(temp.path(), 1);
  ASSERT_FALSE(ids.isEmpty());
  editor->selectNodes(ids);
  tabs->setCurrentIndex(0);
  pumpEvents(50);

  auto* nameEdit = panel->findChild<QLineEdit*>(QStringLiteral("stationNameEdit"));
  auto* xSpin = panel->findChild<QDoubleSpinBox*>(QStringLiteral("stationX"));
  auto* floorSpin = panel->findChild<QSpinBox*>(QStringLiteral("stationFloor"));
  auto* editBtn = panel->findChild<QPushButton*>(QStringLiteral("stationEditBtn"));
  auto* saveBtn = panel->findChild<QPushButton*>(QStringLiteral("stationSaveBtn"));
  auto* cancelBtn = panel->findChild<QPushButton*>(QStringLiteral("stationCancelBtn"));
  ASSERT_NE(nameEdit, nullptr);
  ASSERT_NE(xSpin, nullptr);
  ASSERT_NE(floorSpin, nullptr);
  ASSERT_NE(editBtn, nullptr);
  ASSERT_NE(saveBtn, nullptr);
  ASSERT_NE(cancelBtn, nullptr);

  // UI 不显示修改/保存入口；程序化触发原入口仍可走通既有写回路径。
  EXPECT_TRUE(editBtn->isHidden());
  editBtn->click();
  pumpEvents(20);
  EXPECT_FALSE(nameEdit->isReadOnly());
  EXPECT_FALSE(xSpin->isReadOnly());
  EXPECT_TRUE(saveBtn->isHidden());
  EXPECT_TRUE(editBtn->isHidden());

  nameEdit->setText(QStringLiteral("测试站点"));
  xSpin->setValue(123.456789);
  floorSpin->setValue(7);
  saveBtn->click();
  pumpEvents(100);

  // 保存后立即回到只读，按钮仍保持隐藏。
  EXPECT_TRUE(nameEdit->isReadOnly());
  EXPECT_TRUE(editBtn->isHidden());
  EXPECT_TRUE(saveBtn->isHidden());
  const QJsonObject updated = editor->nodeRecord(ids.front());
  EXPECT_EQ(updated.value(QStringLiteral("name")).toString(), QStringLiteral("测试站点"));
  EXPECT_NEAR(updated.value(QStringLiteral("position")).toObject()
                  .value(QStringLiteral("x")).toDouble(),
              123.456789, 1e-6);
  EXPECT_EQ(updated.value(QStringLiteral("floor")).toInt(), 7);
  EXPECT_TRUE(page.isDirty());

  // 「保存」只提交到内存地图；写盘仍是页面顶部/工具栏保存。
  const QString nodesPath = QDir(temp.path()).filePath(QStringLiteral("nodes.json"));
  {
    QFile file(nodesPath);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_FALSE(QString::fromUtf8(file.readAll()).contains(QStringLiteral("测试站点")));
  }
  ASSERT_TRUE(page.save(&error)) << error.toStdString();
  {
    QFile file(nodesPath);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_TRUE(QString::fromUtf8(file.readAll()).contains(QStringLiteral("测试站点")));
  }
}

TEST(JsonEditorPage, StationPanelSaveCommitsTypedValue)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* panel = page.findChild<ant_ui::tool::StationPropertyPanel*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(panel, nullptr);

  const QStringList ids = firstNodeIds(temp.path(), 1);
  ASSERT_FALSE(ids.isEmpty());
  editor->selectNodes(ids);
  tabs->setCurrentIndex(0);
  pumpEvents(50);

  auto* floorSpin = panel->findChild<QSpinBox*>(QStringLiteral("stationFloor"));
  auto* editBtn = panel->findChild<QPushButton*>(QStringLiteral("stationEditBtn"));
  auto* saveBtn = panel->findChild<QPushButton*>(QStringLiteral("stationSaveBtn"));
  ASSERT_NE(floorSpin, nullptr);
  ASSERT_NE(editBtn, nullptr);
  ASSERT_NE(saveBtn, nullptr);
  auto* spinEdit = floorSpin->findChild<QLineEdit*>();
  ASSERT_NE(spinEdit, nullptr) << "QSpinBox 内部应有一个输入框";

  editBtn->click();
  pumpEvents(20);
  const int originalFloor =
      editor->nodeRecord(ids.front()).value(QStringLiteral("floor")).toInt(1);
  // 面板里的数字框都关了键盘跟踪：文字只落在输入框里，value() 还是旧值。
  // 用户「输入完不回车、直接点保存」时就是这一状态。
  spinEdit->setText(QString::number(originalFloor + 1));
  ASSERT_EQ(floorSpin->value(), originalFloor) << "前提：文字尚未提交给数字框";

  saveBtn->click();
  pumpEvents(50);

  EXPECT_EQ(editor->nodeRecord(ids.front()).value(QStringLiteral("floor")).toInt(),
            originalFloor + 1)
      << "「保存」必须先提交输入框里的文字，否则楼层只会退回原值";
  EXPECT_EQ(floorSpin->value(), originalFloor + 1);
}

TEST(JsonEditorPage, StationPanelSaveShortcutCommitsAndWrites)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* panel = page.findChild<ant_ui::tool::StationPropertyPanel*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(panel, nullptr);

  const QStringList ids = firstNodeIds(temp.path(), 1);
  ASSERT_FALSE(ids.isEmpty());
  editor->selectNodes(ids);
  tabs->setCurrentIndex(0);
  pumpEvents(50);

  auto* floorSpin = panel->findChild<QSpinBox*>(QStringLiteral("stationFloor"));
  auto* editBtn = panel->findChild<QPushButton*>(QStringLiteral("stationEditBtn"));
  ASSERT_NE(floorSpin, nullptr);
  ASSERT_NE(editBtn, nullptr);
  auto* spinEdit = floorSpin->findChild<QLineEdit*>();
  ASSERT_NE(spinEdit, nullptr);

  editBtn->click();
  pumpEvents(20);
  const int originalFloor =
      editor->nodeRecord(ids.front()).value(QStringLiteral("floor")).toInt(1);
  spinEdit->setText(QString::number(originalFloor + 1));

  // 工具自带的 Ctrl+S 挂在编辑器上（WidgetWithChildren），站点页是它的兄弟，
  // 焦点在站点页时收不到；站点页必须有自己的同键快捷键，且不能与工具冲突。
  QShortcut* saveShortcut = nullptr;
  for (auto* shortcut : panel->findChildren<QShortcut*>())
  {
    if (shortcut->key() == QKeySequence(QKeySequence::Save))
    {
      saveShortcut = shortcut;
      break;
    }
  }
  ASSERT_NE(saveShortcut, nullptr) << "站点页需要自己的 Ctrl+S";
  EXPECT_EQ(saveShortcut->context(), Qt::WidgetWithChildrenShortcut)
      << "只在站点页获得焦点时接管，避免与工具自带 Ctrl+S 冲突";
  // 需求 5：站点页保存也走“每次问位置/文件名 + 单个 zip”。
  const QString archivePath = temp.filePath(QStringLiteral("station-save.zip"));
  useLocalSaveTarget(page, archivePath);
  QMetaObject::invokeMethod(saveShortcut, "activated", Qt::DirectConnection);
  pumpEvents(100);

  EXPECT_EQ(editor->nodeRecord(ids.front()).value(QStringLiteral("floor")).toInt(),
            originalFloor + 1)
      << "Ctrl+S 应先把站点属性页的草稿写回地图";

  // 落盘结果在压缩包的 nodes.json 里（六个 JSON 平铺，不再写目录）。
  QFile archive(archivePath);
  ASSERT_TRUE(archive.open(QIODevice::ReadOnly)) << "站点页 Ctrl+S 应写出地图压缩包";
  const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();
  QHash<QString, QByteArray> entries;
  QString zipError;
  ASSERT_TRUE(ant_ui::storage::readZipArchiveEntries(
      archive.readAll(), QStringList{mapFiles.at(0), mapFiles.at(1)}, mapFiles.mid(2), &entries,
      &zipError))
      << zipError.toStdString();
  const QJsonArray nodes =
      QJsonDocument::fromJson(entries.value(QStringLiteral("nodes.json")))
          .object()
          .value(QStringLiteral("nodes"))
          .toArray();
  bool found = false;
  int savedFloor = -1;
  for (const QJsonValue& value : nodes)
  {
    const QJsonObject node = value.toObject();
    if (node.value(QStringLiteral("id")).toString() == ids.front())
    {
      found = true;
      savedFloor = node.value(QStringLiteral("floor")).toInt(1);
      break;
    }
  }
  EXPECT_TRUE(found);
  EXPECT_EQ(savedFloor, originalFloor + 1) << "Ctrl+S 应把楼层一路写进压缩包";
}

TEST(JsonEditorPage, StationPanelCancelRestores)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* panel = page.findChild<ant_ui::tool::StationPropertyPanel*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(panel, nullptr);
  const QStringList ids = firstNodeIds(temp.path(), 1);
  ASSERT_FALSE(ids.isEmpty());
  editor->selectNodes(ids);
  tabs->setCurrentIndex(0);
  pumpEvents(50);

  auto* nameEdit = panel->findChild<QLineEdit*>(QStringLiteral("stationNameEdit"));
  auto* editBtn = panel->findChild<QPushButton*>(QStringLiteral("stationEditBtn"));
  auto* cancelBtn = panel->findChild<QPushButton*>(QStringLiteral("stationCancelBtn"));
  ASSERT_NE(nameEdit, nullptr);
  ASSERT_NE(editBtn, nullptr);
  ASSERT_NE(cancelBtn, nullptr);
  const QString original = nameEdit->text();

  editBtn->click();
  pumpEvents(20);
  nameEdit->setText(QStringLiteral("不会保存"));
  cancelBtn->click();
  pumpEvents(50);

  EXPECT_EQ(nameEdit->text(), original);
  EXPECT_TRUE(nameEdit->isReadOnly());
  EXPECT_EQ(editor->nodeRecord(ids.front()).value(QStringLiteral("name")).toString(), original);
  EXPECT_FALSE(page.isDirty());
}

TEST(JsonEditorPage, StationPanelMultiSelectionDisablesEditing)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* panel = page.findChild<ant_ui::tool::StationPropertyPanel*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(panel, nullptr);
  const QStringList ids = firstNodeIds(temp.path(), 2);
  ASSERT_EQ(ids.size(), 2);
  editor->selectNodes(ids);
  tabs->setCurrentIndex(0);
  pumpEvents(50);

  auto* editBtn = panel->findChild<QPushButton*>(QStringLiteral("stationEditBtn"));
  auto* nameEdit = panel->findChild<QLineEdit*>(QStringLiteral("stationNameEdit"));
  auto* status = panel->findChild<QLabel*>(QStringLiteral("stationStateLabel"));
  auto* deleteBtn = panel->findChild<QPushButton*>(QStringLiteral("stationDeleteBtn"));
  auto* modifyStationBtn = panel->findChild<QPushButton*>(QStringLiteral("stationModifyBtn"));
  auto* floorBtn = panel->findChild<QPushButton*>(QStringLiteral("stationFloorBtn"));
  auto* straightPathBtn =
      panel->findChild<QPushButton*>(QStringLiteral("stationStraightPathBtn"));
  auto* curvePathBtn =
      panel->findChild<QPushButton*>(QStringLiteral("stationCurvePathBtn"));
  auto* alignPrePointBtn =
      panel->findChild<QPushButton*>(QStringLiteral("stationAlignPrePointBtn"));
  auto* addAttributeBtn =
      panel->findChild<QPushButton*>(QStringLiteral("stationAddAttribute_ACTION"));
  ASSERT_NE(editBtn, nullptr);
  ASSERT_NE(nameEdit, nullptr);
  ASSERT_NE(status, nullptr);
  ASSERT_NE(deleteBtn, nullptr);
  ASSERT_NE(modifyStationBtn, nullptr);
  ASSERT_NE(floorBtn, nullptr);
  ASSERT_NE(straightPathBtn, nullptr);
  ASSERT_NE(curvePathBtn, nullptr);
  ASSERT_NE(alignPrePointBtn, nullptr);
  ASSERT_NE(addAttributeBtn, nullptr);
  EXPECT_GE(curvePathBtn->height(), curvePathBtn->sizeHint().height())
      << "两行「创建/编辑曲线路径」按钮不能被行高压掉第二行";
  EXPECT_GE(alignPrePointBtn->height(), alignPrePointBtn->sizeHint().height())
      << "两行「按库位 yaw 调整前点」按钮不能被行高压掉第二行";
  EXPECT_TRUE(editBtn->isHidden());
  EXPECT_FALSE(editBtn->isEnabled());
  EXPECT_FALSE(nameEdit->isEnabled());
  EXPECT_TRUE(status->text().contains(QStringLiteral("2")));
  EXPECT_TRUE(deleteBtn->isEnabled()) << "多选可以批量删除站点";
  EXPECT_TRUE(floorBtn->isEnabled()) << "多选可以批量修改楼层";
  EXPECT_TRUE(straightPathBtn->isEnabled()) << "多选可以创建直线路径";
  EXPECT_TRUE(modifyStationBtn->isHidden());
  EXPECT_FALSE(modifyStationBtn->isEnabled()) << "修改站点属性只对单选开放";
  EXPECT_TRUE(addAttributeBtn->isEnabled())
      << "属性操作按钮允许点击；无单选站点时点击给提示、不写数据";
}

TEST(JsonEditorPage, StationPanelFlatAttributeButtons)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  const QString nodeId = firstBoundNodeId(temp.path());
  if (nodeId.isEmpty())
  {
    GTEST_SKIP() << "样例地图没有 binding";
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* panel = page.findChild<ant_ui::tool::StationPropertyPanel*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(panel, nullptr);
  editor->selectNodes(QStringList{nodeId});
  tabs->setCurrentIndex(0);
  pumpEvents(50);

  QStringList addLabels;
  const auto buttons = panel->findChildren<QPushButton*>();
  for (QPushButton* button : buttons)
  {
    if (button->objectName().startsWith(QStringLiteral("stationAddAttribute_")))
    {
      addLabels.push_back(button->text());
      EXPECT_TRUE(button->isEnabled()) << button->text().toStdString();
    }
  }
  const QStringList expected{QStringLiteral("动作"), QStringLiteral("前置点"),
                             QStringLiteral("充电点"), QStringLiteral("停止点"),
                             QStringLiteral("识别点"), QStringLiteral("对接点"),
                             QStringLiteral("等待点"), QStringLiteral("库位")};
  EXPECT_EQ(addLabels, expected);

  auto* listHost = panel->findChild<QWidget*>(QStringLiteral("stationAttributeList"));
  ASSERT_NE(listHost, nullptr);
  // 已配置属性并入「站点信息」分区展示。
  QWidget* sectionBody = listHost->parentWidget();
  ASSERT_NE(sectionBody, nullptr);
  QWidget* section = sectionBody->parentWidget();
  ASSERT_NE(section, nullptr);
  auto* sectionTitle = section->findChild<QLabel*>(QStringLiteral("stationSectionTitle"));
  ASSERT_NE(sectionTitle, nullptr);
  EXPECT_EQ(sectionTitle->text(), QStringLiteral("站点信息"));
  const auto rows = listHost->findChildren<QWidget*>(QStringLiteral("stationAttributeRow"));
  ASSERT_FALSE(rows.isEmpty()) << "样例绑定站点应至少有一条已配置属性";
  auto* modifyBtn =
      rows.first()->findChild<QPushButton*>(QStringLiteral("stationAttributeModify"));
  auto* removeBtn =
      rows.first()->findChild<QPushButton*>(QStringLiteral("stationAttributeRemove"));
  ASSERT_NE(modifyBtn, nullptr);
  ASSERT_NE(removeBtn, nullptr);
  EXPECT_TRUE(modifyBtn->isEnabled());
  EXPECT_TRUE(removeBtn->isEnabled());
}

TEST(JsonEditorPage, StationSelectionAutoShowsStationPage)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* stationPanel = page.findChild<ant_ui::tool::StationPropertyPanel*>();
  auto* routePanel = page.findChild<ant_ui::tool::RoutePropertyPanel*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(stationPanel, nullptr);
  ASSERT_NE(routePanel, nullptr);
  EXPECT_EQ(tabs->currentIndex(), 0) << "默认显示地图属性页";

  const QStringList ids = firstNodeIds(temp.path(), 1);
  ASSERT_FALSE(ids.isEmpty());
  editor->selectNodes(ids);
  pumpEvents(50);
  EXPECT_EQ(tabs->currentWidget(), stationPanel) << "选中单站点应自动显示站点页";

  tabs->setCurrentWidget(routePanel);
  pumpEvents(30);
  EXPECT_EQ(tabs->currentWidget(), routePanel);

  const QStringList two = firstNodeIds(temp.path(), 2);
  ASSERT_EQ(two.size(), 2);
  editor->selectNodes(two);
  pumpEvents(50);
  EXPECT_EQ(tabs->currentWidget(), stationPanel) << "多选站点也应自动显示站点页";
  auto* state = stationPanel->findChild<QLabel*>(QStringLiteral("stationStateLabel"));
  ASSERT_NE(state, nullptr);
  EXPECT_TRUE(state->text().contains(QStringLiteral("2"))) << state->text().toStdString();

  // 再点一次同一批站点（选区没有变化）也要切回站点页。
  tabs->setCurrentWidget(routePanel);
  pumpEvents(30);
  editor->selectNodes(two);
  pumpEvents(30);
  EXPECT_EQ(tabs->currentWidget(), stationPanel)
      << "重复选中同一批站点同样应回到站点页";

  // 清空选区不强制切页，路线页可以留在前台。
  tabs->setCurrentWidget(routePanel);
  pumpEvents(30);
  editor->selectNodes(QStringList());
  pumpEvents(30);
  EXPECT_EQ(tabs->currentWidget(), routePanel) << "清空选区不应强制切页";
}

TEST(JsonEditorPage, RoutePanelShowsAssociatedRoutesForSelectedStation)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* routePanel = page.findChild<ant_ui::tool::RoutePropertyPanel*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(routePanel, nullptr);

  // 取一个确实有边的站点：样例地图 nodes.json 的第一个站点不一定带路线
  // （也不能对 firstNodeIds(...) 的临时列表直接 front()，空列表会越界）。
  QString nodeId;
  for (const QString& id : firstNodeIds(temp.path(), 1000))
  {
    if (!firstEdgeTouchingNode(temp.path(), id).isEmpty())
    {
      nodeId = id;
      break;
    }
  }
  ASSERT_FALSE(nodeId.isEmpty()) << "样例地图中没有带路线的站点";
  const QJsonObject expectedEdge = firstEdgeTouchingNode(temp.path(), nodeId);
  ASSERT_FALSE(expectedEdge.isEmpty());
  const int expectedCount = edgeCountTouchingNodes(temp.path(), QStringList{nodeId});
  ASSERT_GT(expectedCount, 0);

  editor->selectNodes(QStringList{nodeId});
  pumpEvents(50);
  tabs->setCurrentWidget(routePanel);
  pumpEvents(80);

  auto* scope = routePanel->findChild<QComboBox*>(QStringLiteral("routeScopeCombo"));
  auto* list = routePanel->findChild<QListWidget*>(QStringLiteral("routeList"));
  auto* state = routePanel->findChild<QLabel*>(QStringLiteral("routeStateLabel"));
  auto* idValue = routePanel->findChild<QLabel*>(QStringLiteral("routeIdValue"));
  auto* fromValue = routePanel->findChild<QLabel*>(QStringLiteral("routeFromValue"));
  auto* toValue = routePanel->findChild<QLabel*>(QStringLiteral("routeToValue"));
  auto* speedValue = routePanel->findChild<QLabel*>(QStringLiteral("routeSpeedValue"));
  auto* modifyBtn = routePanel->findChild<QPushButton*>(QStringLiteral("routeModifyBtn"));
  auto* curveBtn = routePanel->findChild<QPushButton*>(QStringLiteral("routeCurveBtn"));
  auto* deleteBtn = routePanel->findChild<QPushButton*>(QStringLiteral("routeDeleteBtn"));
  ASSERT_NE(scope, nullptr);
  ASSERT_NE(list, nullptr);
  ASSERT_NE(state, nullptr);
  ASSERT_NE(idValue, nullptr);
  ASSERT_NE(fromValue, nullptr);
  ASSERT_NE(toValue, nullptr);
  ASSERT_NE(speedValue, nullptr);
  ASSERT_NE(modifyBtn, nullptr);
  ASSERT_NE(curveBtn, nullptr);
  ASSERT_NE(deleteBtn, nullptr);
  EXPECT_EQ(list->minimumHeight(), 90) << "路线列表默认高度为配置值 90px";
  EXPECT_EQ(list->maximumHeight(), 90) << "路线列表固定为配置高度，不再撑到 300px";

  EXPECT_EQ(scope->currentIndex(), 0) << "有站点选区时默认只看关联路线";
  EXPECT_TRUE(scope->isHidden()) << "需求 16：范围筛选入口隐藏";
  EXPECT_EQ(list->count(), expectedCount);
  EXPECT_TRUE(state->text().contains(QStringLiteral("关联路线")))
      << state->text().toStdString();
  EXPECT_TRUE(state->isVisible()) << "有选区时保留关联路线数量提示";
  ASSERT_GT(list->count(), 0);

  EXPECT_EQ(idValue->text(), edgeIdTextFromRecord(expectedEdge));
  EXPECT_EQ(fromValue->text(),
            expectedEdge.value(QStringLiteral("from")).toString());
  EXPECT_EQ(toValue->text(), expectedEdge.value(QStringLiteral("to")).toString());
  EXPECT_TRUE(speedValue->text().contains(
      QString::number(expectedEdge.value(QStringLiteral("maxSpeed")).toDouble(), 'f', 2)))
      << speedValue->text().toStdString();
  EXPECT_TRUE(modifyBtn->isEnabled());
  EXPECT_TRUE(curveBtn->isEnabled());
  EXPECT_TRUE(deleteBtn->isEnabled());

  // 路线属性是单一文本显示视图：只读、无内嵌表单/编辑保存按钮，未设置字段不显示。
  auto* propertyText = routePanel->findChild<QLabel*>(QStringLiteral("routePropertyText"));
  ASSERT_NE(propertyText, nullptr) << "路线页缺少路线属性文本视图";
  EXPECT_EQ(routePanel->findChildren<QLabel*>(QStringLiteral("routePropertyText")).size(), 1)
      << "路线属性只应有一个显示视图";
  EXPECT_FALSE(propertyText->isHidden()) << "路线属性文本视图应可见";
  EXPECT_EQ(propertyText->textFormat(), Qt::RichText);
  EXPECT_TRUE(propertyText->text().contains(QStringLiteral("line-height:130%")))
      << "路线属性每行之间应空出 0.3 倍行";
  EXPECT_EQ(routePanel->findChild<QWidget*>(QStringLiteral("routeRecordView")), nullptr)
      << "路线属性不再嵌入结构化表单";
  EXPECT_EQ(routePanel->findChild<QPushButton*>(QStringLiteral("routeEditPropsBtn")), nullptr)
      << "路线属性不再提供页内编辑按钮";
  EXPECT_EQ(routePanel->findChild<QPushButton*>(QStringLiteral("routeSavePropsBtn")), nullptr)
      << "路线属性不再提供页内保存按钮";
  EXPECT_EQ(routePanel->findChild<QLabel*>(QStringLiteral("routePropertyStateLabel")), nullptr);
  QStringList sectionTitles;
  for (QLabel* label : routePanel->findChildren<QLabel*>(QStringLiteral("routeSectionTitle")))
  {
    sectionTitles << label->text();
  }
  EXPECT_TRUE(sectionTitles.contains(QStringLiteral("路线属性")))
      << "路线页分区应命名为「路线属性」";
  EXPECT_FALSE(sectionTitles.contains(QStringLiteral("结构化属性")));
  const QString propertyTextValue = routePropertyPlainText(propertyText);
  EXPECT_TRUE(propertyTextValue.contains(
      QStringLiteral("ID：") + edgeIdTextFromRecord(expectedEdge)))
      << propertyTextValue.toStdString();
  EXPECT_TRUE(propertyTextValue.contains(
      QStringLiteral("起点：") + expectedEdge.value(QStringLiteral("from")).toString()));
  EXPECT_TRUE(propertyTextValue.contains(
      QStringLiteral("终点：") + expectedEdge.value(QStringLiteral("to")).toString()));
  EXPECT_TRUE(propertyTextValue.contains(
      QStringLiteral("最大速度：") +
      QString::number(expectedEdge.value(QStringLiteral("maxSpeed")).toDouble())))
      << propertyTextValue.toStdString();
  const QString expectedName = expectedEdge.value(QStringLiteral("name")).toString().trimmed();
  if (expectedName.isEmpty())
  {
    EXPECT_FALSE(propertyTextValue.contains(QStringLiteral("名称：")))
        << "未设置名称时不应显示名称行";
  }
  else
  {
    EXPECT_TRUE(propertyTextValue.contains(QStringLiteral("名称：") + expectedName));
  }
  // 样例边没有这些可选属性时，文本里不应冒出对应的字段行。
  for (const auto& field : {qMakePair(QStringLiteral("maxAcceleration"), QStringLiteral("最大加速度")),
                            qMakePair(QStringLiteral("maxDeceleration"), QStringLiteral("最大减速度")),
                            qMakePair(QStringLiteral("maxLoad"), QStringLiteral("最大负载")),
                            qMakePair(QStringLiteral("allowedVehicles"), QStringLiteral("允许车辆")),
                            qMakePair(QStringLiteral("perception"), QStringLiteral("感知配置")),
                            qMakePair(QStringLiteral("curve"), QStringLiteral("曲线采样间距"))})
  {
    if (!expectedEdge.contains(field.first))
    {
      EXPECT_FALSE(propertyTextValue.contains(field.second + QStringLiteral("：")))
          << "未设置的字段不应显示：" << field.second.toStdString();
    }
  }

  // 多选：关联列表取并集，状态行显示站点数量。
  const QStringList two = firstNodeIds(temp.path(), 2);
  ASSERT_EQ(two.size(), 2);
  const int expectedUnion = edgeCountTouchingNodes(temp.path(), two);
  editor->selectNodes(two);
  pumpEvents(50);
  tabs->setCurrentWidget(routePanel);
  pumpEvents(80);
  EXPECT_EQ(scope->currentIndex(), 0) << "站点选区变化后回到关联路线";
  EXPECT_EQ(list->count(), expectedUnion);
  EXPECT_TRUE(state->text().contains(QStringLiteral("2")))
      << state->text().toStdString();

  // 切到全部路线可以看到整张地图的路线（用户确认的“全部楼层路线”范围）。
  scope->setCurrentIndex(1);
  pumpEvents(80);
  EXPECT_EQ(list->count(), edgeCountForDirectory(temp.path()));
}

TEST(JsonEditorPage, RoutePanelAllRoutesAndFilters)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* routePanel = page.findChild<ant_ui::tool::RoutePropertyPanel*>();
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(routePanel, nullptr);
  tabs->setCurrentWidget(routePanel);
  pumpEvents(80);

  auto* list = routePanel->findChild<QListWidget*>(QStringLiteral("routeList"));
  auto* floorCombo = routePanel->findChild<QComboBox*>(QStringLiteral("routeFloorFilter"));
  auto* search = routePanel->findChild<QLineEdit*>(QStringLiteral("routeSearchEdit"));
  auto* scope = routePanel->findChild<QComboBox*>(QStringLiteral("routeScopeCombo"));
  auto* state = routePanel->findChild<QLabel*>(QStringLiteral("routeStateLabel"));
  auto* idValue = routePanel->findChild<QLabel*>(QStringLiteral("routeIdValue"));
  ASSERT_NE(list, nullptr);
  ASSERT_NE(floorCombo, nullptr);
  ASSERT_NE(search, nullptr);
  ASSERT_NE(scope, nullptr);
  ASSERT_NE(state, nullptr);
  ASSERT_NE(idValue, nullptr);

  // 需求 16：范围/筛选/楼层筛选入口隐藏；无选区时不显示「未选中站点…」提示。
  EXPECT_TRUE(scope->isHidden());
  EXPECT_TRUE(search->isHidden());
  EXPECT_TRUE(floorCombo->isHidden());
  EXPECT_TRUE(state->isHidden()) << "未选中站点时不显示范围提示";
  QLabel* infoTitle = nullptr;
  for (QLabel* label : routePanel->findChildren<QLabel*>())
  {
    if (label->text() == QStringLiteral("路线信息"))
    {
      infoTitle = label;
      break;
    }
  }
  ASSERT_NE(infoTitle, nullptr) << "路线信息分区对象应保留";
  EXPECT_FALSE(infoTitle->isVisible()) << "需求 16：路线信息区整块隐藏";

  EXPECT_EQ(list->count(), edgeCountForDirectory(temp.path()))
      << "未选中站点时默认列出全部路线";
  QListWidgetItem* firstItem = list->item(0);
  ASSERT_NE(firstItem, nullptr);
  EXPECT_TRUE(firstItem->text().contains(QStringLiteral("→")))
      << firstItem->text().toStdString();
  EXPECT_TRUE(firstItem->text().contains(QStringLiteral("·")))
      << firstItem->text().toStdString();
  EXPECT_FALSE(firstItem->text().contains(QStringLiteral("\n")))
      << "列表应只保留单行站点名+方向";

  const QJsonArray edges = edgesArrayForDirectory(temp.path());
  ASSERT_FALSE(edges.isEmpty());
  const QString from = edges.at(0).toObject().value(QStringLiteral("from")).toString();
  const int expectedSearch = edgeCountTouchingNodes(temp.path(), QStringList{from});
  search->setText(from);
  pumpEvents(50);
  EXPECT_EQ(list->count(), expectedSearch) << "关键字筛选按路线 ID/端点/名称/类型匹配";
  for (int row = 0; row < list->count(); ++row)
  {
    EXPECT_TRUE(list->item(row)->text().contains(from))
        << list->item(row)->text().toStdString();
  }

  search->clear();
  pumpEvents(30);
  EXPECT_EQ(list->count(), edgeCountForDirectory(temp.path()))
      << "清空关键字后恢复全部路线";
  ASSERT_GT(list->count(), 0);
  EXPECT_NE(idValue->text(), QStringLiteral("—"))
      << "默认第一条路线应自动填充详情";

  // 楼层筛选行已按 UI 要求隐藏：控件保留（便于以后恢复），但不显示、默认不参与过滤。
  EXPECT_TRUE(floorCombo->isHidden()) << "路线页不应再显示楼层筛选行";
  EXPECT_FALSE(floorCombo->isVisible());
}

TEST(JsonEditorPage, RoutePanelDeleteRouteRefreshes)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* routePanel = page.findChild<ant_ui::tool::RoutePropertyPanel*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(routePanel, nullptr);

  const QString nodeId = firstNodeIds(temp.path(), 1).front();
  const int expectedCount = edgeCountTouchingNodes(temp.path(), QStringList{nodeId});
  editor->selectNodes(QStringList{nodeId});
  pumpEvents(50);
  tabs->setCurrentWidget(routePanel);
  pumpEvents(80);

  auto* list = routePanel->findChild<QListWidget*>(QStringLiteral("routeList"));
  ASSERT_NE(list, nullptr);
  ASSERT_EQ(list->count(), expectedCount);
  ASSERT_GT(list->count(), 0);
  const QString key = list->item(0)->data(Qt::UserRole).toString();
  ASSERT_FALSE(key.isEmpty());
  const int before = list->count();

  QString deleteError;
  ASSERT_TRUE(editor->deleteRoute(key, &deleteError)) << deleteError.toStdString();
  pumpEvents(100);
  EXPECT_EQ(list->count(), before - 1);
  EXPECT_TRUE(editor->routeRecord(key).isEmpty());
  EXPECT_NE(routePanel->findChild<QLabel*>(QStringLiteral("routeIdValue"))->text(),
            QStringLiteral("—"));
}

TEST(JsonEditorPage, RoutePanelCurveEditTargetsRoute)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* routePanel = page.findChild<ant_ui::tool::RoutePropertyPanel*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(routePanel, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  const int currentFloor = layoutManager->floorCombo()->currentData().toInt();

  forklift_nav::JsonEditorWidget::RouteInfo target;
  for (const auto& info : editor->routeInfos())
  {
    if (info.endpointsValid && info.fromFloor == currentFloor &&
        info.toFloor == currentFloor)
    {
      target = info;
      break;
    }
  }
  if (target.key.isEmpty())
  {
    GTEST_SKIP() << "当前楼层没有可编辑曲线的路线";
  }

  editor->selectNodes(QStringList{target.from});
  pumpEvents(50);
  tabs->setCurrentWidget(routePanel);
  pumpEvents(80);

  auto* list = routePanel->findChild<QListWidget*>(QStringLiteral("routeList"));
  auto* curveBtn = routePanel->findChild<QPushButton*>(QStringLiteral("routeCurveBtn"));
  ASSERT_NE(list, nullptr);
  ASSERT_NE(curveBtn, nullptr);
  int targetRow = -1;
  for (int row = 0; row < list->count(); ++row)
  {
    if (list->item(row)->data(Qt::UserRole).toString() == target.key)
    {
      targetRow = row;
      break;
    }
  }
  ASSERT_GE(targetRow, 0) << "目标路线应在选中站点的关联列表里";
  list->setCurrentRow(targetRow);
  pumpEvents(30);
  ASSERT_TRUE(curveBtn->isEnabled());

  curveBtn->click();
  pumpEvents(120);
  auto* curvePanel = editor->findChild<QFrame*>(QStringLiteral("jsonCurvePanel"));
  ASSERT_NE(curvePanel, nullptr);
  EXPECT_TRUE(curvePanel->isVisible());

  QGroupBox* stationGroup = nullptr;
  for (QGroupBox* group : curvePanel->findChildren<QGroupBox*>())
  {
    if (group->title() == QStringLiteral("站点选择"))
    {
      stationGroup = group;
      break;
    }
  }
  ASSERT_NE(stationGroup, nullptr) << "曲线面板缺少站点选择分组";
  const QList<QComboBox*> combos = stationGroup->findChildren<QComboBox*>();
  ASSERT_EQ(combos.size(), 2);
  EXPECT_EQ(combos.at(0)->currentData().toString(), target.from);
  EXPECT_EQ(combos.at(1)->currentData().toString(), target.to);

  auto* cancel = curvePanel->findChild<QPushButton*>(QStringLiteral("cancelBtn"));
  ASSERT_NE(cancel, nullptr);
  cancel->click();
  pumpEvents(80);
  EXPECT_TRUE(curvePanel->isHidden());
}

TEST(JsonEditorPage, RoutePanelPropertyTextShowsOnlySetFieldsReadOnly)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  // 两条路线：0 号设置全部可选属性，1 号只保留 schema 必填属性。
  // 端点 N000/N001/N002 在样例地图 nodes.json 中存在。
  const QJsonObject completeAvoidance{
      {QStringLiteral("enabled"), false},
      {QStringLiteral("left"), 0.1},
      {QStringLiteral("right"), 0.2},
      {QStringLiteral("front"), 0.9},
      {QStringLiteral("rear"), 0.4}};
  const QJsonObject completeEdge{
      {QStringLiteral("id"), 0},
      {QStringLiteral("from"), QStringLiteral("N000")},
      {QStringLiteral("to"), QStringLiteral("N002")},
      {QStringLiteral("name"), QStringLiteral("文本路线")},
      {QStringLiteral("type"),
       QJsonArray{QStringLiteral("narrow"), QStringLiteral("tight_turn")}},
      {QStringLiteral("maxSpeed"), 4.5},
      {QStringLiteral("direction"), QStringLiteral("ONE")},
      {QStringLiteral("rotationAllowed"), true},
      {QStringLiteral("maxAcceleration"), 0.3},
      {QStringLiteral("maxDeceleration"), 0.5},
      {QStringLiteral("maxLoad"), 1200.0},
      {QStringLiteral("allowedVehicles"),
       QJsonArray{QStringLiteral("车A"), QStringLiteral("车B"), QStringLiteral("车C")}},
      {QStringLiteral("avoidance"), completeAvoidance},
      {QStringLiteral("perception"),
       QJsonObject{{QStringLiteral("name"), QStringLiteral("narrow")},
                   {QStringLiteral("disabledSensors"),
                    QJsonArray{QStringLiteral("top_radar")}}}},
      {QStringLiteral("curve"),
       QJsonObject{{QStringLiteral("sampleDistance"), 0.2},
                   {QStringLiteral("points"),
                    QJsonArray{
                        QJsonObject{{QStringLiteral("x"), 0.0},
                                    {QStringLiteral("y"), 0.0},
                                    {QStringLiteral("z"), 0.0}},
                        QJsonObject{{QStringLiteral("x"), 1.0},
                                    {QStringLiteral("y"), 1.0},
                                    {QStringLiteral("z"), 0.0}}}}}},
      {QStringLiteral("owner"), QStringLiteral("运维组")},
      {QStringLiteral("tags"),
       QJsonArray{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")}}};
  const QJsonObject minimalEdge{
      {QStringLiteral("id"), 1},
      {QStringLiteral("from"), QStringLiteral("N000")},
      {QStringLiteral("to"), QStringLiteral("N001")},
      {QStringLiteral("type"), QJsonArray{QStringLiteral("standard")}},
      {QStringLiteral("maxSpeed"), 6.5},
      {QStringLiteral("direction"), QStringLiteral("BOTH")},
      {QStringLiteral("rotationAllowed"), false},
      {QStringLiteral("avoidance"),
       QJsonObject{{QStringLiteral("enabled"), true},
                   {QStringLiteral("left"), 0.3},
                   {QStringLiteral("right"), 0.3},
                   {QStringLiteral("front"), 1.0},
                   {QStringLiteral("rear"), 0.5}}}};
  QJsonObject edgesRoot;
  edgesRoot.insert(QStringLiteral("edges"), QJsonArray{completeEdge, minimalEdge});
  QFile edgesFile(QDir(temp.path()).filePath(QStringLiteral("edges.json")));
  ASSERT_TRUE(edgesFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
  edgesFile.write(QJsonDocument(edgesRoot).toJson(QJsonDocument::Indented));
  edgesFile.close();

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("deployPropertyTabs"));
  auto* routePanel = page.findChild<ant_ui::tool::RoutePropertyPanel*>();
  ASSERT_NE(tabs, nullptr);
  ASSERT_NE(routePanel, nullptr);
  tabs->setCurrentWidget(routePanel);
  pumpEvents(80);

  auto* list = routePanel->findChild<QListWidget*>(QStringLiteral("routeList"));
  auto* propertyText = routePanel->findChild<QLabel*>(QStringLiteral("routePropertyText"));
  ASSERT_NE(list, nullptr);
  ASSERT_NE(propertyText, nullptr);
  ASSERT_EQ(list->count(), 2);
  EXPECT_EQ(routePanel->findChild<QPushButton*>(QStringLiteral("routeEditPropsBtn")), nullptr)
      << "路线属性不能有页内编辑按钮";
  EXPECT_EQ(routePanel->findChild<QPushButton*>(QStringLiteral("routeSavePropsBtn")), nullptr)
      << "路线属性不能有页内保存按钮";
  EXPECT_EQ(routePanel->findChild<QWidget*>(QStringLiteral("routeRecordView")), nullptr)
      << "路线属性不能再嵌入结构化表单";

  list->setCurrentRow(0);
  pumpEvents(30);
  const QString fullText = routePropertyPlainText(propertyText);
  const QString subIndent = QStringLiteral("\u3000\u3000");
  const QStringList expectedFullLines{
      QStringLiteral("ID：0"),
      QStringLiteral("名称：文本路线"),
      QStringLiteral("起点：N000"),
      QStringLiteral("终点：N002"),
      QStringLiteral("边类型：窄道、急转弯"),
      QStringLiteral("最大速度：4.5 km/h"),
      QStringLiteral("方向：单向（ONE）"),
      QStringLiteral("允许旋转：是"),
      QStringLiteral("允许车辆："),
      subIndent + QStringLiteral("车A"),
      subIndent + QStringLiteral("车B"),
      subIndent + QStringLiteral("车C"),
      QStringLiteral("最大加速度：0.3 m/s²"),
      QStringLiteral("最大减速度：0.5 m/s²"),
      QStringLiteral("最大负载：1200 kg"),
      QStringLiteral("启用避障：否"),
      subIndent + QStringLiteral("左避障：0.1 m"),
      subIndent + QStringLiteral("右避障：0.2 m"),
      subIndent + QStringLiteral("前避障：0.9 m"),
      subIndent + QStringLiteral("后避障：0.4 m"),
      QStringLiteral("感知配置：narrow"),
      QStringLiteral("禁用传感器：top_radar"),
      QStringLiteral("曲线采样间距：0.2 m"),
      QStringLiteral(
          "曲线控制点：2 个（控制点 1：x=0，y=0，z=0；控制点 2：x=1，y=1，z=0）"),
      QStringLiteral("owner：运维组"),
      QStringLiteral("tags："),
      subIndent + QStringLiteral("A"),
      subIndent + QStringLiteral("B"),
      subIndent + QStringLiteral("C")};
  const QString expectedFullText = expectedFullLines.join(QLatin1Char('\n'));
  EXPECT_EQ(fullText, expectedFullText) << "文本：\n" << fullText.toStdString();
  EXPECT_FALSE(fullText.contains(QStringLiteral("\n\n"))) << "字段/分组之间不应有空行";
  EXPECT_FALSE(fullText.contains(QStringLiteral("【"))) << "不应显示模块标题";
  EXPECT_FALSE(fullText.contains(QStringLiteral("narrow）")))
      << "边类型只显示中文名，不应附带英文 key";
  EXPECT_FALSE(fullText.contains(QStringLiteral("tight_turn")))
      << "边类型只显示中文名，不应附带英文 key";
  EXPECT_FALSE(fullText.startsWith(QLatin1Char('\n')));
  EXPECT_FALSE(fullText.endsWith(QLatin1Char('\n')));

  list->setCurrentRow(1);
  pumpEvents(30);
  const QString minimalText = routePropertyPlainText(propertyText);
  const QStringList expectedMinimalLines{
      QStringLiteral("ID：1"),
      QStringLiteral("起点：N000"),
      QStringLiteral("终点：N001"),
      QStringLiteral("边类型：标准"),
      QStringLiteral("最大速度：6.5 km/h"),
      QStringLiteral("方向：双向（BOTH）"),
      QStringLiteral("允许旋转：否"),
      QStringLiteral("启用避障：是"),
      subIndent + QStringLiteral("左避障：0.3 m"),
      subIndent + QStringLiteral("右避障：0.3 m"),
      subIndent + QStringLiteral("前避障：1 m"),
      subIndent + QStringLiteral("后避障：0.5 m")};
  EXPECT_EQ(minimalText, expectedMinimalLines.join(QLatin1Char('\n')))
      << "最简路线：\n" << minimalText.toStdString();
  EXPECT_FALSE(minimalText.contains(QStringLiteral("\n\n"))) << "未设置字段不应留下空行";
  for (const QString& label : {QStringLiteral("名称："), QStringLiteral("最大加速度："),
                               QStringLiteral("最大减速度："), QStringLiteral("最大负载："),
                               QStringLiteral("允许车辆："), QStringLiteral("感知配置："),
                               QStringLiteral("禁用传感器："), QStringLiteral("曲线采样间距："),
                               QStringLiteral("曲线控制点：")})
  {
    EXPECT_FALSE(minimalText.contains(label))
        << "未设置的属性不应显示：" << label.toStdString()
        << "\n文本：\n" << minimalText.toStdString();
  }
}

TEST(JsonEditorPage, JsonEditorWidgetSelectionBridge)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  const QStringList ids = firstNodeIds(temp.path(), 1);
  ASSERT_FALSE(ids.isEmpty());

  QStringList received;
  int selectionSignals = 0;
  int documentSignals = 0;
  QObject::connect(editor, &forklift_nav::JsonEditorWidget::selectionChanged, editor,
                   [&received, &selectionSignals](const QStringList& selected) {
                     received = selected;
                     ++selectionSignals;
                   });
  QObject::connect(editor, &forklift_nav::JsonEditorWidget::documentChanged, editor,
                   [&documentSignals]() { ++documentSignals; });

  editor->selectNodes(ids);
  pumpEvents(20);
  EXPECT_EQ(received, ids);
  EXPECT_GE(selectionSignals, 1);

  QJsonObject record = editor->nodeRecord(ids.front());
  ASSERT_FALSE(record.isEmpty());
  record[QStringLiteral("name")] = QStringLiteral("桥接改名");
  EXPECT_TRUE(editor->applyStationRecord(ids.front(), record, &error))
      << error.toStdString();
  EXPECT_GE(documentSignals, 1);
  EXPECT_EQ(editor->nodeRecord(ids.front()).value(QStringLiteral("name")).toString(),
            QStringLiteral("桥接改名"));
}

// ------------------------------------------------- 车体文件浏览/导入（W7）--

TEST(RemoteVehicleFs, ParseListResponseBuildsRelativePaths)
{
  QJsonObject entryDir;
  entryDir.insert(QStringLiteral("name"), QStringLiteral("load"));
  entryDir.insert(QStringLiteral("dir"), true);
  entryDir.insert(QStringLiteral("size"), 0.0);
  entryDir.insert(QStringLiteral("mtime_ms"), 1600000000000.0);

  QJsonObject entryFile;
  entryFile.insert(QStringLiteral("name"), QStringLiteral("nodes.json"));
  entryFile.insert(QStringLiteral("dir"), false);
  entryFile.insert(QStringLiteral("size"), 1234.0);
  entryFile.insert(QStringLiteral("mtime_ms"), 1600000001000.0);

  QJsonArray entries;
  entries.append(entryDir);
  entries.append(entryFile);
  for (const QString& bad : {QStringLiteral(".."), QStringLiteral("../escape.json"),
                             QStringLiteral("a/b.json"), QStringLiteral("back\\slash")})
  {
    QJsonObject entry;
    entry.insert(QStringLiteral("name"), bad);
    entry.insert(QStringLiteral("dir"), false);
    entries.append(entry);
  }

  QJsonObject response;
  response.insert(QStringLiteral("entries"), entries);

  const QList<ant_ui::view::FileEntry> root =
      ant_ui::view::RemoteVehicleFs::parseListResponse(response, QString());
  ASSERT_EQ(root.size(), 2) << "非法名称必须被过滤";
  EXPECT_EQ(root.at(0).path, QStringLiteral("load"));
  EXPECT_TRUE(root.at(0).isDirectory);
  EXPECT_EQ(root.at(1).path, QStringLiteral("nodes.json"));
  EXPECT_FALSE(root.at(1).isDirectory);
  EXPECT_EQ(root.at(1).size, 1234);
  EXPECT_EQ(root.at(1).modified.toMSecsSinceEpoch(), 1600000001000LL);
  EXPECT_TRUE(root.at(1).sha256.isEmpty());

  const QList<ant_ui::view::FileEntry> nested =
      ant_ui::view::RemoteVehicleFs::parseListResponse(response, QStringLiteral("maps/load/"));
  ASSERT_EQ(nested.size(), 2);
  EXPECT_EQ(nested.at(0).path, QStringLiteral("maps/load/load"));
  EXPECT_EQ(nested.at(1).path, QStringLiteral("maps/load/nodes.json"));
}

TEST(RemoteVehicleFs, VerifiesFinalWriteHash)
{
  const QByteArray content = QByteArrayLiteral("signal outputs");
  const QByteArray hash = QCryptographicHash::hash(content, QCryptographicHash::Sha256);

  QJsonObject response;
  response.insert(QStringLiteral("ok"), true);
  response.insert(QStringLiteral("partial"), false);
  response.insert(QStringLiteral("sha256"), QString::fromLatin1(hash.toHex()));

  QString error;
  EXPECT_TRUE(ant_ui::view::RemoteVehicleFs::verifyWriteResponse(response, hash, &error))
      << error.toStdString();

  // 旧网关没有 partial/sha256 字段：保持兼容，不能因为缺字段就判失败。
  QJsonObject legacy;
  legacy.insert(QStringLiteral("ok"), true);
  EXPECT_TRUE(ant_ui::view::RemoteVehicleFs::verifyWriteResponse(legacy, hash, &error))
      << error.toStdString();

  // 网关只确认了部分分块。
  QJsonObject partial = response;
  partial.insert(QStringLiteral("partial"), true);
  error.clear();
  EXPECT_FALSE(ant_ui::view::RemoteVehicleFs::verifyWriteResponse(partial, hash, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("部分分块"))) << error.toStdString();

  // 末块返回的整文件哈希与提交内容不一致。
  QJsonObject wrongHash = response;
  wrongHash.insert(QStringLiteral("sha256"),
                   QString::fromLatin1(
                       QCryptographicHash::hash(QByteArrayLiteral("other"),
                                                QCryptographicHash::Sha256)
                           .toHex()));
  error.clear();
  EXPECT_FALSE(ant_ui::view::RemoteVehicleFs::verifyWriteResponse(wrongHash, hash, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("SHA-256"))) << error.toStdString();
}

TEST(VehicleFileBrowser, StaticPathAndSelectionRules)
{
  using Purpose = ant_ui::ui::VehicleFileBrowserDialog::Purpose;

  EXPECT_EQ(ant_ui::ui::VehicleFileBrowserDialog::normalizeRemotePath(
                QStringLiteral(" load/maps/ ")),
            QStringLiteral("load/maps"));
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::normalizeRemotePath(
                  QStringLiteral("../escape"))
                  .isEmpty());
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::normalizeRemotePath(
                  QStringLiteral("/etc/passwd"))
                  .isEmpty());
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::normalizeRemotePath(
                  QStringLiteral("a\\b"))
                  .isEmpty());
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::normalizeRemotePath(
                  QStringLiteral("load/../other"))
                  .isEmpty());
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::normalizeRemotePath(
                  QStringLiteral("."))
                  .isEmpty());

  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(Purpose::ImportMap,
                                                                QString(), true));
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(Purpose::ImportMap,
                                                                QStringLiteral("load"), true));
  EXPECT_FALSE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportMap, QStringLiteral("load"), false));
  // 新的保存模型只产生单个 .zip：导入地图时压缩包也算合法选择。
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportMap, QStringLiteral("x.zip"), false));
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportMap, QStringLiteral("MAPS/load/factory.ZIP"), false));
  EXPECT_FALSE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportMap, QStringLiteral("nodes.json"), false));
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportModel, QStringLiteral("forklift.STL"), false));
  EXPECT_FALSE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportModel, QStringLiteral("forklift.stl"), true));
  EXPECT_FALSE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportModel, QStringLiteral("forklift.obj"), false));
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportPointCloud, QStringLiteral("floor.PCD"), false));
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportPointCloud, QStringLiteral("floor.ply"), false));
  EXPECT_FALSE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportPointCloud, QStringLiteral("floor.pcd"), true));

  // 「切换车体文件」的目标只能是目录；空选择/根目录合法（等同当前目录）。
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::SelectDirectory, QString(), true));
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::SelectDirectory, QStringLiteral("load"), true));
  EXPECT_FALSE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::SelectDirectory, QStringLiteral("nodes.json"), false));

  // 保存地图压缩包：只选目录（文件名由调用方另问），压缩包文件本身不可当目录。
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::SaveMapArchive, QString(), true));
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::SaveMapArchive, QStringLiteral("load"), true));
  EXPECT_FALSE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::SaveMapArchive, QStringLiteral("factory.zip"), false));

  // 感知配置包：导入接受 .zip 文件或文件夹；导出只选择保存目录（文件名由调用方另问）。
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportPerceptionBundle, QStringLiteral("perception-config.zip"), false));
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportPerceptionBundle, QStringLiteral("backups/PERCEPTION.ZIP"), false));
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportPerceptionBundle, QStringLiteral("workspace/config/perception"), true));
  EXPECT_FALSE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::ImportPerceptionBundle, QStringLiteral("runtime.yaml"), false));
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::SavePerceptionBundle, QString(), true));
  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::SavePerceptionBundle, QStringLiteral("backups"), true));
  EXPECT_FALSE(ant_ui::ui::VehicleFileBrowserDialog::isImportable(
      Purpose::SavePerceptionBundle, QStringLiteral("perception-config.zip"), false));

  ant_ui::protocol::VehicleClient client;
  ant_ui::view::RemoteVehicleFs fs(&client);
  ant_ui::ui::VehicleFileBrowserDialog dialog(&fs, Purpose::SelectDirectory, QString(), nullptr);
  EXPECT_TRUE(dialog.windowTitle().contains(QStringLiteral("切换")));
  auto* importButton =
      dialog.findChild<QPushButton*>(QStringLiteral("vehicleFileImportButton"));
  ASSERT_NE(importButton, nullptr);
  EXPECT_EQ(importButton->text(), QStringLiteral("切换到当前目录"));
  EXPECT_TRUE(dialog.importPath().isEmpty()) << "未加载/未选择时目标应为当前目录（根目录）";

  EXPECT_TRUE(ant_ui::ui::VehicleFileBrowserDialog::isPreviewableText(
      QStringLiteral("nodes.json"), 100));
  EXPECT_FALSE(ant_ui::ui::VehicleFileBrowserDialog::isPreviewableText(
      QStringLiteral("nodes.json"), 600 * 1024));
  EXPECT_FALSE(ant_ui::ui::VehicleFileBrowserDialog::isPreviewableText(
      QStringLiteral("floor.pcd"), 100));
}

TEST(JsonEditorPage, ImportPointCloudFileShowsImportedSource)
{
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString pcdPath = QDir(temp.path()).filePath(QStringLiteral("floor.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 2\n"
        "HEIGHT 1\n"
        "POINTS 2\n"
        "DATA ascii\n"
        "0 0 0\n"
        "1 2 3\n");
  }

  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"), QStringLiteral("1"));

  ant_ui::tool::JsonEditorPage page;
  QString error;
  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  EXPECT_TRUE(canvas->importedPointCloudAvailable());
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), std::size_t{2});

  // 恢复默认，避免影响后续用例。
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"),
                                      QStringLiteral("5"));

  auto* combo = page.findChild<QComboBox*>(QStringLiteral("pointCloudSource"));
  ASSERT_NE(combo, nullptr);
  EXPECT_EQ(combo->currentData().toString(), QStringLiteral("imported"));

  const QString brokenPath = QDir(temp.path()).filePath(QStringLiteral("broken.pcd"));
  {
    QFile file(brokenPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("not a point cloud");
  }
  error.clear();
  EXPECT_FALSE(page.importPointCloudFile(brokenPath, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(canvas->importedPointCloudAvailable()) << "失败不能清掉已导入的点云";
}

TEST(JsonEditorPage, ImportVehicleModelFileValidatesStl)
{
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString stlPath = QDir(temp.path()).filePath(QStringLiteral("forklift.stl"));
  {
    QFile file(stlPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "solid test\n"
        "  facet normal 0 0 1\n"
        "    outer loop\n"
        "      vertex 0 0 0\n"
        "      vertex 1000 0 0\n"
        "      vertex 0 1000 0\n"
        "    endloop\n"
        "  endfacet\n"
        "endsolid test\n");
  }

  ant_ui::tool::JsonEditorPage page;
  QString error;
  ASSERT_TRUE(page.importVehicleModelFile(stlPath, &error)) << error.toStdString();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  EXPECT_EQ(canvas->vehicleModelFile(), stlPath);

  const QString brokenPath = QDir(temp.path()).filePath(QStringLiteral("broken.stl"));
  {
    QFile file(brokenPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("not a model");
  }
  error.clear();
  EXPECT_FALSE(page.importVehicleModelFile(brokenPath, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_EQ(canvas->vehicleModelFile(), stlPath)
      << "解析失败不能覆盖当前车体模型";
}

namespace
{

/** @brief 内存车体文件系统：验证车体配置的预载/读取/写回链路。 */
class FakeSignalRemoteFs : public ant_ui::view::IRemoteFs
{
public:
  QHash<QString, QByteArray> files;
  QHash<QString, QByteArray> writes;
  QHash<QString, QByteArray> expectedHashes;
  QString readError;
  QString writeError;

  bool isLocal() const override { return false; }
  QString root() const override { return QStringLiteral("vehicle:/"); }
  bool exists(const QString& path) const override { return files.contains(path); }
  bool stat(const QString& path, ant_ui::view::FileEntry* entry) const override
  {
    if (!files.contains(path))
    {
      return false;
    }
    if (entry != nullptr)
    {
      entry->path = path;
      entry->size = files.value(path).size();
    }
    return true;
  }
  QStringList list(const QString&) const override { return {}; }
  QByteArray read(const QString& path, QString* error) const override
  {
    if (!readError.isEmpty())
    {
      if (error != nullptr)
      {
        *error = readError;
      }
      return {};
    }
    return files.value(path);
  }
  bool writeAtomically(const QString& path, const QByteArray& content,
                       const QByteArray& expectedHash, QString* error) override
  {
    if (!writeError.isEmpty())
    {
      if (error != nullptr)
      {
        *error = writeError;
      }
      return false;
    }
    writes.insert(path, content);
    expectedHashes.insert(path, expectedHash);
    files.insert(path, content);
    return true;
  }
  bool backupDirectory(const QString&, const QString&, QString*) override { return true; }
};

bool writeFileBytes(const QString& path, const QByteArray& bytes)
{
  QFile file(path);
  return file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
         file.write(bytes) == bytes.size();
}

QPushButton* signalDialogButton(forklift_nav::SignalConfigDialog* dialog, const QString& text)
{
  for (QPushButton* button : dialog->findChildren<QPushButton*>())
  {
    if (button->text() == text)
    {
      return button;
    }
  }
  return nullptr;
}

/** @brief 勾选「编辑」并改第一条声光输出的描述，让保存按钮可用。 */
bool dirtySignalDialog(forklift_nav::SignalConfigDialog* dialog, const QString& description)
{
  auto* editing = dialog->findChild<QCheckBox*>(QStringLiteral("signalEditing"));
  if (editing == nullptr)
  {
    return false;
  }
  editing->setChecked(true);
  auto* outputs = dialog->findChild<QTableWidget*>(QStringLiteral("signalOutputsTable"));
  if (outputs == nullptr || outputs->rowCount() == 0 || outputs->item(0, 1) == nullptr)
  {
    return false;
  }
  outputs->item(0, 1)->setText(description);
  return true;
}

/**
 * @brief 点保存；若保存失败弹出模态警告，延迟关闭它，避免测试卡在嵌套事件循环。
 *
 * 只关闭该对话框自己的模态子窗口；保存成功时定时器随对话框析构而取消。
 */
void clickSignalDialogSave(forklift_nav::SignalConfigDialog* dialog, QPushButton* save)
{
  QPointer<forklift_nav::SignalConfigDialog> guard(dialog);
  QTimer::singleShot(50, dialog, [guard]() {
    if (!guard)
    {
      return;
    }
    QWidget* modal = QApplication::activeModalWidget();
    if (modal != nullptr && guard->isAncestorOf(modal))
    {
      modal->close();
    }
  });
  save->click();
}

}  // namespace

TEST(VehicleSignalConfig, ConstraintsUseVehicleSafetyInputSchema)
{
  const YAML::Node signal = YAML::Load(ant_ui::test::signalOutputsYaml().toStdString());
  const YAML::Node constraints = YAML::Load(ant_ui::test::stateConstraintsYaml().toStdString());
  QString error;
  EXPECT_TRUE(forklift_nav::validateSignalConfiguration(signal, constraints, &error))
      << error.toStdString();
  EXPECT_TRUE(constraints["topics"]["/safety/detailed_command"].IsDefined());
  EXPECT_TRUE(constraints["topics"]["/safe/perceptions"].IsDefined());
  EXPECT_FALSE(constraints["topics"]["/forklift_perception/safety_feedback"].IsDefined());
  EXPECT_FALSE(constraints["topics"]["/forklift_perception/trajectory_avoidance_status"].IsDefined());
}

TEST(VehicleSignalConfig, ConstraintsReportRenamedProtectionFeedbackFields)
{
  const YAML::Node signal = YAML::Load(ant_ui::test::signalOutputsYaml().toStdString());
  const QStringList oldNames{QStringLiteral("protection_feedback_stale_timeout_ms"),
                             QStringLiteral("protection_feedback_startup_grace_ms")};
  const QStringList newNames{QStringLiteral("safety_input_stale_timeout_ms"),
                             QStringLiteral("safety_input_startup_grace_ms")};
  for (int index = 0; index < oldNames.size(); ++index)
  {
    QString text = ant_ui::test::stateConstraintsYaml();
    ASSERT_TRUE(text.contains(newNames[index])) << newNames[index].toStdString();
    text.replace(newNames[index], oldNames[index]);
    const YAML::Node constraints = YAML::Load(text.toStdString());
    QString error;
    EXPECT_FALSE(forklift_nav::validateSignalConfiguration(signal, constraints, &error))
        << oldNames[index].toStdString();
    EXPECT_TRUE(error.contains(oldNames[index])) << error.toStdString();
    EXPECT_TRUE(error.contains(newNames[index])) << error.toStdString();
    EXPECT_TRUE(error.contains(QStringLiteral("legacy_state_constraints.yaml"))) << error.toStdString();
  }
}

TEST(VehicleSignalConfig, SafetyInputTimeoutRanges)
{
  const YAML::Node signal = YAML::Load(ant_ui::test::signalOutputsYaml().toStdString());
  QString text = ant_ui::test::stateConstraintsYaml();
  {
    const YAML::Node constraints = YAML::Load(text.toStdString());
    QString error;
    EXPECT_TRUE(forklift_nav::validateSignalConfiguration(signal, constraints, &error))
        << "启动宽限允许为 0：" << error.toStdString();
  }
  ASSERT_NE(text.indexOf(QStringLiteral("safety_input_stale_timeout_ms: 1000")), -1);
  text.replace(QStringLiteral("safety_input_stale_timeout_ms: 1000"),
               QStringLiteral("safety_input_stale_timeout_ms: 0"));
  const YAML::Node constraints = YAML::Load(text.toStdString());
  QString error;
  EXPECT_FALSE(forklift_nav::validateSignalConfiguration(signal, constraints, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("safety_input_stale_timeout_ms"))) << error.toStdString();
}

TEST(VehicleSignalConfig, ParsesPongPaths)
{
  QJsonObject signalConfig;
  signalConfig.insert(QStringLiteral("outputs"), QStringLiteral("/vehicle/a.yaml"));
  signalConfig.insert(QStringLiteral("constraints"), QStringLiteral("/vehicle/b.yaml"));
  QJsonObject content;
  content.insert(QStringLiteral("signal_config"), signalConfig);
  const ant_ui::tool::VehicleSignalConfigFiles files =
      ant_ui::tool::parseVehicleSignalConfig(content);
  EXPECT_TRUE(files.valid());
  EXPECT_EQ(files.outputs, QStringLiteral("/vehicle/a.yaml"));
  EXPECT_EQ(files.constraints, QStringLiteral("/vehicle/b.yaml"));

  QJsonObject partialConfig;
  partialConfig.insert(QStringLiteral("outputs"), QStringLiteral("/vehicle/a.yaml"));
  QJsonObject partial;
  partial.insert(QStringLiteral("signal_config"), partialConfig);
  EXPECT_FALSE(ant_ui::tool::parseVehicleSignalConfig(partial).valid());
  EXPECT_FALSE(ant_ui::tool::parseVehicleSignalConfig(QJsonObject()).valid());
}

TEST(VehicleSignalConfig, AccessPrefersPreloadThenRemote)
{
  FakeSignalRemoteFs fs;
  const QString outputs = QStringLiteral("/vehicle/a.yaml");
  const QString constraints = QStringLiteral("/vehicle/b.yaml");
  fs.files.insert(outputs, QByteArray("remote-a"));
  fs.files.insert(constraints, QByteArray("remote-b"));
  auto cache = std::make_shared<QHash<QString, QByteArray>>();
  (*cache)[outputs] = QByteArray("preloaded-a");

  forklift_nav::SignalConfigFileAccess access =
      ant_ui::tool::makeVehicleSignalConfigAccess(&fs, cache);
  ASSERT_TRUE(access.valid());
  QByteArray bytes;
  QString error;
  ASSERT_TRUE(access.read(outputs, &bytes, &error)) << error.toStdString();
  EXPECT_EQ(bytes, QByteArray("preloaded-a"));
  ASSERT_TRUE(access.read(constraints, &bytes, &error)) << error.toStdString();
  EXPECT_EQ(bytes, QByteArray("remote-b"));

  cache->clear();
  ASSERT_TRUE(access.read(outputs, &bytes, &error)) << error.toStdString();
  EXPECT_EQ(bytes, QByteArray("remote-a"));

  const QByteArray expected =
      QCryptographicHash::hash(QByteArray("remote-a"), QCryptographicHash::Sha256);
  ASSERT_TRUE(access.write(outputs, QByteArray("new-a"), expected, &error)) << error.toStdString();
  EXPECT_EQ(fs.writes.value(outputs), QByteArray("new-a"));
  EXPECT_EQ(fs.expectedHashes.value(outputs), expected);
}

TEST(VehicleSignalConfig, AccessPropagatesReadError)
{
  FakeSignalRemoteFs fs;
  fs.readError = QStringLiteral("not-found");
  forklift_nav::SignalConfigFileAccess access =
      ant_ui::tool::makeVehicleSignalConfigAccess(&fs);
  QByteArray bytes;
  QString error;
  EXPECT_FALSE(access.read(QStringLiteral("/vehicle/missing.yaml"), &bytes, &error));
  EXPECT_EQ(error, QStringLiteral("not-found"));
}

TEST(VehicleSignalConfig, AccessInvalidWithoutFileSystem)
{
  // 「车体配置」入口据此 fail-closed：access 无效时不能构造对话框，否则工具会按本机模式
  // 打开并保存到笔记本上的同名路径。
  EXPECT_FALSE(ant_ui::tool::makeVehicleSignalConfigAccess(nullptr).valid());
}

TEST(VehicleSignalConfig, DialogSaveWritesVehicleNotLocal)
{
  QTemporaryDir localRoot;
  ASSERT_TRUE(localRoot.isValid());
  const QString directory = QDir(localRoot.path()).filePath(QStringLiteral("workspace/config/sensor"));
  ASSERT_TRUE(QDir().mkpath(directory));
  const QString outputs =
      QDir(directory).filePath(QStringLiteral("signal_outputs_light_strip.yaml"));
  const QString constraints =
      QDir(directory).filePath(QStringLiteral("legacy_state_constraints.yaml"));
  const QByteArray outputsBytes = ant_ui::test::signalOutputsYaml().toUtf8();
  const QByteArray constraintsBytes = ant_ui::test::stateConstraintsYaml().toUtf8();
  ASSERT_TRUE(writeFileBytes(outputs, outputsBytes));
  ASSERT_TRUE(writeFileBytes(constraints, constraintsBytes));

  // 车体内容与“本机同名路径”故意用同一组路径：如果保存退回本机 QFile，
  // 下面两个 EXPECT_EQ 会立刻失败；如果走注入的车体访问，读写的才是 fake 里的内容。
  FakeSignalRemoteFs fs;
  fs.files.insert(outputs, outputsBytes);
  fs.files.insert(constraints, constraintsBytes);
  forklift_nav::SignalConfigFileAccess access =
      ant_ui::tool::makeVehicleSignalConfigAccess(&fs);
  ASSERT_TRUE(access.valid());

  forklift_nav::SignalConfigDialog dialog(outputs, constraints, nullptr, access);
  auto* tabs = dialog.findChild<QTabWidget*>();
  ASSERT_NE(tabs, nullptr);
  ASSERT_GT(tabs->count(), 0) << "应能从车体内容构建页面";

  const QString description = QStringLiteral("测试：保存写回车体");
  ASSERT_TRUE(dirtySignalDialog(&dialog, description));
  QPushButton* save = signalDialogButton(&dialog, QStringLiteral("保存"));
  ASSERT_NE(save, nullptr);
  ASSERT_TRUE(save->isEnabled()) << "修改后保存应可用";
  clickSignalDialogSave(&dialog, save);

  ASSERT_TRUE(fs.writes.contains(outputs)) << "保存必须走车体文件访问，而不是本机 QFile";
  EXPECT_TRUE(QString::fromUtf8(fs.writes.value(outputs)).contains(description));
  EXPECT_EQ(fs.expectedHashes.value(outputs),
            QCryptographicHash::hash(outputsBytes, QCryptographicHash::Sha256));
  EXPECT_EQ(readFileBytes(outputs), outputsBytes) << "本机同名文件不能被修改";
  EXPECT_EQ(readFileBytes(constraints), constraintsBytes)
      << "未修改的业务约束本机文件同样不能被改动";
}

TEST(VehicleSignalConfig, DialogSaveMapsFsRootRelativePath)
{
  // 网关没上报 signal_config 时：界面显示 ~/work/...，文件服务请求用 fs_root 相对路径。
  const ant_ui::tool::VehicleSignalConfigFiles defaults =
      ant_ui::tool::defaultVehicleSignalConfigFiles();
  const QString outputsRequest =
      QStringLiteral("workspace/config/sensor/signal_outputs_light_strip.yaml");
  const QString constraintsRequest =
      QStringLiteral("workspace/config/sensor/legacy_state_constraints.yaml");

  FakeSignalRemoteFs fs;
  fs.files.insert(outputsRequest, ant_ui::test::signalOutputsYaml().toUtf8());
  fs.files.insert(constraintsRequest, ant_ui::test::stateConstraintsYaml().toUtf8());
  QHash<QString, QString> requestPaths;
  requestPaths.insert(defaults.outputs, outputsRequest);
  requestPaths.insert(defaults.constraints, constraintsRequest);
  forklift_nav::SignalConfigFileAccess access =
      ant_ui::tool::makeVehicleSignalConfigAccess(&fs, {}, requestPaths);
  ASSERT_TRUE(access.valid());

  forklift_nav::SignalConfigDialog dialog(defaults.outputs, defaults.constraints, nullptr, access);
  auto* tabs = dialog.findChild<QTabWidget*>();
  ASSERT_NE(tabs, nullptr);
  ASSERT_GT(tabs->count(), 0) << "应能通过显示路径→请求路径映射读到车体内容";

  const QString description = QStringLiteral("测试：fs_root 相对路径写回车体");
  ASSERT_TRUE(dirtySignalDialog(&dialog, description));
  QPushButton* save = signalDialogButton(&dialog, QStringLiteral("保存"));
  ASSERT_NE(save, nullptr);
  ASSERT_TRUE(save->isEnabled());
  clickSignalDialogSave(&dialog, save);

  EXPECT_TRUE(fs.writes.contains(outputsRequest))
      << "写请求必须换成 fs_root 相对路径";
  EXPECT_FALSE(fs.writes.contains(defaults.outputs))
      << "不能把界面上的 ~/work/... 直接当成车体请求路径";
  EXPECT_TRUE(QString::fromUtf8(fs.writes.value(outputsRequest)).contains(description));
}

TEST(VehicleSignalConfig, DialogSaveThroughInProcessGateway)
{
  // 真实协议 + 工具 FileService：经 RemoteVehicleFs 完成一次车体侧保存，
  // 断言车体目录里的文件内容真的变化、覆盖前产生 backups。
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString directory = QDir(root.path()).filePath(QStringLiteral("workspace/config/sensor"));
  ASSERT_TRUE(QDir().mkpath(directory));
  const QString outputs =
      QDir(directory).filePath(QStringLiteral("signal_outputs_light_strip.yaml"));
  const QString constraints =
      QDir(directory).filePath(QStringLiteral("legacy_state_constraints.yaml"));
  ASSERT_TRUE(writeFileBytes(outputs, ant_ui::test::signalOutputsYaml().toUtf8()));
  ASSERT_TRUE(writeFileBytes(constraints, ant_ui::test::stateConstraintsYaml().toUtf8()));

  InProcessVehicleGateway gateway;
  QString startError;
  ASSERT_TRUE(gateway.start(root.path(), &startError)) << startError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  forklift_nav::SignalConfigFileAccess access =
      ant_ui::tool::makeVehicleSignalConfigAccess(&fs);
  ASSERT_TRUE(access.valid());

  forklift_nav::SignalConfigDialog dialog(outputs, constraints, nullptr, access);
  auto* tabs = dialog.findChild<QTabWidget*>();
  ASSERT_NE(tabs, nullptr);
  ASSERT_GT(tabs->count(), 0);

  const QString description = QStringLiteral("测试：真实文件服务保存");
  ASSERT_TRUE(dirtySignalDialog(&dialog, description));
  QPushButton* save = signalDialogButton(&dialog, QStringLiteral("保存"));
  ASSERT_NE(save, nullptr);
  ASSERT_TRUE(save->isEnabled());
  clickSignalDialogSave(&dialog, save);

  const QByteArray saved = readFileBytes(outputs);
  EXPECT_TRUE(QString::fromUtf8(saved).contains(description)) << "车体文件内容必须更新";
  EXPECT_FALSE(readFileBytes(constraints).isEmpty())
      << "未修改的业务约束车体文件不应被清空";

  const QDir backups(QDir(root.path()).filePath(QStringLiteral("backups")));
  EXPECT_TRUE(backups.exists()) << "覆盖前应在 <fs_root>/backups 生成备份";
  EXPECT_FALSE(backups
                   .entryList({QStringLiteral("signal_outputs_light_strip.yaml-*")},
                              QDir::Files)
                   .isEmpty())
      << "声光输出覆盖前应有备份";
}

TEST(VehicleSignalConfig, DialogUsesVehiclePathsAndRemoteOnlyControls)
{
  FakeSignalRemoteFs fs;
  const QString outputs =
      QStringLiteral("/home/robot/work/workspace/config/sensor/signal_outputs_light_strip.yaml");
  const QString constraints =
      QStringLiteral("/home/robot/work/workspace/config/sensor/legacy_state_constraints.yaml");
  fs.files.insert(outputs, ant_ui::test::signalOutputsYaml().toUtf8());
  fs.files.insert(constraints, ant_ui::test::stateConstraintsYaml().toUtf8());
  auto cache = std::make_shared<QHash<QString, QByteArray>>(fs.files);
  forklift_nav::SignalConfigFileAccess access =
      ant_ui::tool::makeVehicleSignalConfigAccess(&fs, cache);

  forklift_nav::SignalConfigDialog dialog(outputs, constraints, nullptr, access);
  EXPECT_TRUE(dialog.windowTitle().contains(QStringLiteral("车体")));
  EXPECT_EQ(dialog.signalPath(), outputs) << "两条路径必须是车体路径";
  EXPECT_EQ(dialog.constraintsPath(), constraints);

  auto* tabs = dialog.findChild<QTabWidget*>();
  ASSERT_NE(tabs, nullptr);
  EXPECT_GT(tabs->count(), 0) << "应从车体内容构建页面";

  QPushButton* reload = nullptr;
  QPushButton* importButton = nullptr;
  QPushButton* deployButton = nullptr;
  for (QPushButton* button : dialog.findChildren<QPushButton*>())
  {
    if (button->text() == QStringLiteral("重新读取")) reload = button;
    if (button->text() == QStringLiteral("导入")) importButton = button;
    if (button->objectName() == QStringLiteral("signalDeploymentCheck")) deployButton = button;
  }
  ASSERT_NE(reload, nullptr) << "车体模式应把「打开配置」改为「重新读取」";
  ASSERT_NE(importButton, nullptr);
  EXPECT_TRUE(importButton->isHidden()) << "车体模式不应允许本机选文件";
  ASSERT_NE(deployButton, nullptr);
  EXPECT_FALSE(deployButton->isEnabled()) << "部署校验需要车体本机运行环境";

  QStringList labelTexts;
  for (auto* label : dialog.findChildren<QLabel*>()) labelTexts << label->text();
  EXPECT_TRUE(labelTexts.contains(QStringLiteral("安全输入超时 / ms"))) << "全局约束应显示安全输入超时";
  EXPECT_TRUE(labelTexts.contains(QStringLiteral("安全输入启动宽限 / ms"))) << "全局约束应显示安全输入启动宽限";

  auto* topics = dialog.findChild<QTableWidget*>(QStringLiteral("signalTopicsTable"));
  ASSERT_NE(topics, nullptr);
  ASSERT_EQ(topics->rowCount(), 2) << "车体配置应有两路安全输入话题";
  QHash<QString, QString> behaviors;
  for (int row = 0; row < topics->rowCount(); ++row)
  {
    const QString topic = topics->item(row, 0)->text();
    auto* combo = qobject_cast<QComboBox*>(topics->cellWidget(row, 1));
    ASSERT_NE(combo, nullptr) << topic.toStdString();
    behaviors.insert(topic, combo->currentText());
    auto* hold = qobject_cast<QDoubleSpinBox*>(topics->cellWidget(row, 2));
    ASSERT_NE(hold, nullptr) << topic.toStdString();
    EXPECT_TRUE(hold->isHidden()) << "CONTINUOUS 话题不应显示固定保持时间";
  }
  EXPECT_EQ(behaviors.value(QStringLiteral("/safety/detailed_command")), QStringLiteral("CONTINUOUS"));
  EXPECT_EQ(behaviors.value(QStringLiteral("/safe/perceptions")), QStringLiteral("CONTINUOUS"));
}

TEST(VehicleSignalConfig, DefaultPathsUseVehicleWorkspaceLayout)
{
  // ant_ui 不跑 roslaunch：对话框默认路径必须来自工具的车体统一布局解析，
  // 不能是 <构建目录>/signal_controller/... 之类的包目录旁猜测路径。
  // 若本机存在旧布局（~/work/signal_control_ws/src 的完整一对），解析会优先
  // 命中它，这是保留的兼容行为，跳过本用例。
  const QDir home(QDir::homePath());
  const QString legacy = home.filePath(QStringLiteral("work/signal_control_ws/src"));
  if (QFile::exists(
          QDir(legacy).absoluteFilePath(QStringLiteral("signal_controller/config/signal_outputs_light_strip.yaml"))) &&
      QFile::exists(
          QDir(legacy).absoluteFilePath(QStringLiteral("business_status/config/legacy_state_constraints.yaml"))))
  {
    GTEST_SKIP() << "本机存在旧布局，默认解析会命中旧布局";
  }

  EXPECT_EQ(forklift_nav::SignalConfigDocument::resolveSignalPath(),
            home.absoluteFilePath(
                QStringLiteral("work/workspace/config/sensor/signal_outputs_light_strip.yaml")));
  EXPECT_EQ(forklift_nav::SignalConfigDocument::resolveConstraintsPath(),
            home.absoluteFilePath(
                QStringLiteral("work/workspace/config/sensor/legacy_state_constraints.yaml")));
}

TEST(VehicleSignalConfig, DefaultsUseVehicleWorkspaceHomePaths)
{
  // 客户端不再把车体路径展开成本机 HOME：界面显示 ~/work/...，由车体/文件服务解析。
  const ant_ui::tool::VehicleSignalConfigFiles files =
      ant_ui::tool::defaultVehicleSignalConfigFiles();
  EXPECT_TRUE(files.valid());
  EXPECT_EQ(files.outputs,
            QStringLiteral("~/work/workspace/config/sensor/signal_outputs_light_strip.yaml"));
  EXPECT_EQ(files.constraints,
            QStringLiteral("~/work/workspace/config/sensor/legacy_state_constraints.yaml"));
}

TEST(VehicleSignalConfig, PlanUsesGatewayPathsWhenReported)
{
  const ant_ui::tool::VehicleSignalConfigFiles reported{
      QStringLiteral("/home/robot/work/workspace/config/sensor/a.yaml"),
      QStringLiteral("/home/robot/work/workspace/config/sensor/b.yaml")};
  const ant_ui::tool::VehicleSignalConfigPlan plan =
      ant_ui::tool::planVehicleSignalConfig(reported, true, true);
  EXPECT_TRUE(plan.remote);
  EXPECT_TRUE(plan.gatewayReported);
  EXPECT_EQ(plan.outputs, reported.outputs);
  EXPECT_EQ(plan.constraints, reported.constraints);
  EXPECT_EQ(plan.requestOutputs, reported.outputs);
  EXPECT_EQ(plan.requestConstraints, reported.constraints);
}

TEST(VehicleSignalConfig, PlanFallsBackToVehicleLayoutWhenGatewaySilent)
{
  // 旧网关不上报 signal_config 时也不能落到笔记本本机路径：显示 ~/work/...，
  // 文件服务按 fs_root 相对路径请求（fs_root=~/work 时落到同一文件）。
  const ant_ui::tool::VehicleSignalConfigPlan plan =
      ant_ui::tool::planVehicleSignalConfig(ant_ui::tool::VehicleSignalConfigFiles{}, true, true);
  const ant_ui::tool::VehicleSignalConfigFiles defaults =
      ant_ui::tool::defaultVehicleSignalConfigFiles();
  EXPECT_TRUE(plan.remote);
  EXPECT_FALSE(plan.gatewayReported);
  EXPECT_EQ(plan.outputs, defaults.outputs);
  EXPECT_EQ(plan.constraints, defaults.constraints);
  EXPECT_EQ(plan.requestOutputs,
            QStringLiteral("workspace/config/sensor/signal_outputs_light_strip.yaml"));
  EXPECT_EQ(plan.requestConstraints,
            QStringLiteral("workspace/config/sensor/legacy_state_constraints.yaml"));
}

TEST(VehicleSignalConfig, PlanRequiresConnectionAndFileSystem)
{
  const ant_ui::tool::VehicleSignalConfigPlan offline =
      ant_ui::tool::planVehicleSignalConfig(ant_ui::tool::VehicleSignalConfigFiles{}, false, true);
  EXPECT_FALSE(offline.remote);
  EXPECT_EQ(offline.outputs, ant_ui::tool::defaultVehicleSignalConfigFiles().outputs);
  EXPECT_TRUE(offline.requestOutputs.isEmpty()) << "未连接时不应产生文件服务请求路径";

  // 只有文件系统、没有链路时同样不能走车体。
  EXPECT_FALSE(
      ant_ui::tool::planVehicleSignalConfig(ant_ui::tool::VehicleSignalConfigFiles{}, true, false)
          .remote);
}

TEST(VehicleSignalConfig, AccessMapsDisplayPathsToFsRootRelativeRequests)
{
  FakeSignalRemoteFs fs;
  const QString display = QStringLiteral("~/work/workspace/config/sensor/a.yaml");
  const QString request = QStringLiteral("workspace/config/sensor/a.yaml");
  fs.files.insert(request, QByteArray("remote-a"));
  QHash<QString, QString> requestPaths;
  requestPaths.insert(display, request);
  forklift_nav::SignalConfigFileAccess access =
      ant_ui::tool::makeVehicleSignalConfigAccess(&fs, {}, requestPaths);
  ASSERT_TRUE(access.valid());

  QByteArray bytes;
  QString error;
  ASSERT_TRUE(access.read(display, &bytes, &error)) << error.toStdString();
  EXPECT_EQ(bytes, QByteArray("remote-a"));

  const QByteArray expected =
      QCryptographicHash::hash(QByteArray("remote-a"), QCryptographicHash::Sha256);
  ASSERT_TRUE(access.write(display, QByteArray("new-a"), expected, &error)) << error.toStdString();
  EXPECT_TRUE(fs.writes.contains(request)) << "写请求必须换成 fs_root 相对路径";
  EXPECT_FALSE(fs.writes.contains(display));
  EXPECT_EQ(fs.expectedHashes.value(request), expected);
}

TEST(VehicleSignalConfig, DialogShowsVehicleLayoutPathsWhenGatewaySilent)
{
  const ant_ui::tool::VehicleSignalConfigFiles defaults =
      ant_ui::tool::defaultVehicleSignalConfigFiles();
  const QString outputsRequest =
      QStringLiteral("workspace/config/sensor/signal_outputs_light_strip.yaml");
  const QString constraintsRequest =
      QStringLiteral("workspace/config/sensor/legacy_state_constraints.yaml");
  FakeSignalRemoteFs fs;
  fs.files.insert(outputsRequest, ant_ui::test::signalOutputsYaml().toUtf8());
  fs.files.insert(constraintsRequest, ant_ui::test::stateConstraintsYaml().toUtf8());
  QHash<QString, QString> requestPaths;
  requestPaths.insert(defaults.outputs, outputsRequest);
  requestPaths.insert(defaults.constraints, constraintsRequest);

  forklift_nav::SignalConfigFileAccess access =
      ant_ui::tool::makeVehicleSignalConfigAccess(&fs, {}, requestPaths);
  forklift_nav::SignalConfigDialog dialog(defaults.outputs, defaults.constraints, nullptr, access);
  EXPECT_TRUE(dialog.windowTitle().contains(QStringLiteral("车体")));
  EXPECT_EQ(dialog.signalPath(), defaults.outputs);
  EXPECT_EQ(dialog.constraintsPath(), defaults.constraints);

  QStringList edits;
  for (auto* edit : dialog.findChildren<QLineEdit*>()) edits << edit->text();
  EXPECT_TRUE(edits.contains(defaults.outputs)) << "路径框必须显示车体写法，而不是本机展开路径";
  EXPECT_TRUE(edits.contains(defaults.constraints));

  auto* tabs = dialog.findChild<QTabWidget*>();
  ASSERT_NE(tabs, nullptr);
  EXPECT_GT(tabs->count(), 0) << "应能通过显示路径→请求路径映射读到车体内容";
}

TEST(EditorActionSetTest, ReentrantShortcutIsIgnored)
{
  QWidget page;
  page.setFocusPolicy(Qt::StrongFocus);
  QWidget canvas(&page);
  canvas.setFocusPolicy(Qt::StrongFocus);
  page.resize(400, 300);
  page.show();
  page.activateWindow();
  QApplication::processEvents();
  page.setFocus(Qt::OtherFocusReason);
  QApplication::processEvents();

  forklift_nav::EditorActionSet actions(&page, &canvas, &page);
  QShortcut* saveShortcut = nullptr;
  for (auto* shortcut : page.findChildren<QShortcut*>())
  {
    if (shortcut->key() == QKeySequence(QKeySequence::Save))
    {
      saveShortcut = shortcut;
      break;
    }
  }
  ASSERT_NE(saveShortcut, nullptr);

  int calls = 0;
  actions.bind(forklift_nav::EditorActionId::Save, [&]() {
    ++calls;
    // 模拟保存对话框嵌套事件循环里又收到一次 Ctrl+S。
    QMetaObject::invokeMethod(saveShortcut, "activated", Qt::DirectConnection);
  });
  QMetaObject::invokeMethod(saveShortcut, "activated", Qt::DirectConnection);
  EXPECT_EQ(calls, 1) << "保存快捷键重入必须被忽略（避免嵌套弹窗）";
}

namespace
{

/** @brief 初始化位置弹窗的假文件：读/写都由测试直接回调，不碰真实车体/磁盘。 */
struct FakeInitPoseFile
{
  bool readOk{true};
  QByteArray readData;
  QString readError;
  QByteArray written;
  QByteArray expectedHash;
  QString writeError;
  int writes{0};
};

const QByteArray kNdtInitPoseSample =
    "position:\n"
    "  x: 9.0\n"
    "  y: 2.0\n"
    "  z: 0.0\n"
    "orientation:\n"
    "  x: 0.0\n"
    "  y: 0.0\n"
    "  z: 0.0\n"
    "  w: 1.0\n";

}  // namespace

TEST(NdtInitPoseYaml, ParsesNestedAndPreservesExtraKeys)
{
  const QByteArray original =
      "# generated by test\n"
      "map_name: demo\n"
      "position:\n"
      "  x: 1.0\n"
      "  y: 2.0\n"
      "  z: 0.0\n"
      "orientation:\n"
      "  x: 0.0\n"
      "  y: 0.0\n"
      "  z: 0.0\n"
      "  w: 1.0\n";

  ant_ui::tool::NdtInitPose pose;
  QString error;
  ASSERT_TRUE(ant_ui::tool::parseNdtInitPoseYaml(original, &pose, &error))
      << error.toStdString();
  EXPECT_DOUBLE_EQ(pose.x, 1.0);
  EXPECT_DOUBLE_EQ(pose.y, 2.0);
  EXPECT_DOUBLE_EQ(pose.qw, 1.0);

  pose.x = 9.0;
  pose.y = -2.5;
  pose.z = 0.4;
  pose.qx = 0.1;
  pose.qy = -0.2;
  pose.qz = 0.3;
  pose.qw = 0.9;

  QByteArray output;
  ASSERT_TRUE(ant_ui::tool::buildNdtInitPoseYaml(original, pose, &output, &error))
      << error.toStdString();
  EXPECT_TRUE(output.contains("map_name: demo")) << "不得丢掉 position/orientation 之外的数据";
  EXPECT_TRUE(output.contains("# generated by test")) << "应尽量保留原文件注释";

  ant_ui::tool::NdtInitPose reparsed;
  ASSERT_TRUE(ant_ui::tool::parseNdtInitPoseYaml(output, &reparsed, &error))
      << error.toStdString();
  EXPECT_DOUBLE_EQ(reparsed.x, 9.0);
  EXPECT_DOUBLE_EQ(reparsed.y, -2.5);
  EXPECT_DOUBLE_EQ(reparsed.z, 0.4);
  EXPECT_DOUBLE_EQ(reparsed.qx, 0.1);
  EXPECT_DOUBLE_EQ(reparsed.qy, -0.2);
  EXPECT_DOUBLE_EQ(reparsed.qz, 0.3);
  EXPECT_DOUBLE_EQ(reparsed.qw, 0.9);
}

TEST(NdtInitPoseYaml, MissingFileCreatesCanonical)
{
  ant_ui::tool::NdtInitPose pose;
  pose.x = 7.5;
  pose.y = -3.25;
  pose.z = 0.125;
  pose.qx = 0.5;
  pose.qy = -0.5;
  pose.qz = 0.5;
  pose.qw = 0.5;

  QByteArray output;
  QString error;
  ASSERT_TRUE(ant_ui::tool::buildNdtInitPoseYaml(QByteArray(), pose, &output, &error))
      << error.toStdString();
  EXPECT_TRUE(output.contains("position:")) << output.constData();
  EXPECT_TRUE(output.contains("orientation:")) << output.constData();
  EXPECT_TRUE(output.endsWith('\n'));

  ant_ui::tool::NdtInitPose reparsed;
  ASSERT_TRUE(ant_ui::tool::parseNdtInitPoseYaml(output, &reparsed, &error))
      << error.toStdString();
  EXPECT_DOUBLE_EQ(reparsed.x, 7.5);
  EXPECT_DOUBLE_EQ(reparsed.y, -3.25);
  EXPECT_DOUBLE_EQ(reparsed.z, 0.125);
  EXPECT_DOUBLE_EQ(reparsed.qw, 0.5);
}

TEST(NdtInitPoseYaml, AddsMissingMapsToExistingFile)
{
  const QByteArray original = "map_name: demo\n";
  ant_ui::tool::NdtInitPose pose;
  pose.x = 1.5;
  pose.y = -2.5;
  pose.qw = 1.0;

  QByteArray output;
  QString error;
  ASSERT_TRUE(ant_ui::tool::buildNdtInitPoseYaml(original, pose, &output, &error))
      << error.toStdString();
  EXPECT_TRUE(output.contains("map_name: demo")) << "原有键必须保留";

  ant_ui::tool::NdtInitPose reparsed;
  ASSERT_TRUE(ant_ui::tool::parseNdtInitPoseYaml(output, &reparsed, &error))
      << error.toStdString();
  EXPECT_DOUBLE_EQ(reparsed.x, 1.5);
  EXPECT_DOUBLE_EQ(reparsed.y, -2.5);
}

TEST(NdtInitPoseYaml, RejectsInvalidYamlAndZeroQuaternion)
{
  ant_ui::tool::NdtInitPose pose;
  QString error;
  EXPECT_FALSE(ant_ui::tool::parseNdtInitPoseYaml(QByteArray("position: [\n"), &pose, &error));
  EXPECT_FALSE(error.isEmpty());

  error.clear();
  EXPECT_FALSE(ant_ui::tool::parseNdtInitPoseYaml(QByteArray("position: 3\n"), &pose, &error));
  EXPECT_FALSE(error.isEmpty());

  ant_ui::tool::NdtInitPose zero;
  zero.qw = 0.0;
  error.clear();
  EXPECT_FALSE(ant_ui::tool::validateNdtInitPose(zero, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("四元数"))) << error.toStdString();

  // 原文件结构不合法时不得生成“覆盖版”。
  ant_ui::tool::NdtInitPose valid;
  QByteArray output;
  error.clear();
  EXPECT_FALSE(ant_ui::tool::buildNdtInitPoseYaml(QByteArray("position: 3\n"), valid, &output,
                                                  &error));
}

TEST(NdtInitPosePath, PlansVehicleAndLocalLocations)
{
  const QString relative = QStringLiteral("workspace/param/ndt_init_pose.yaml");

  // 旧网关没有 fs_root：按相对路径请求，界面显示 ~/work/...（与「初始化位置」弹窗一致）。
  const ant_ui::tool::NdtInitPoseLocation noRoot =
      ant_ui::tool::resolveNdtInitPoseLocation(QString(), true);
  EXPECT_TRUE(noRoot.remote);
  EXPECT_EQ(noRoot.requestPath, relative);
  EXPECT_EQ(noRoot.displayPath, QStringLiteral("~/work/") + relative);

  // 上报了 fs_root：绝对路径，尾部斜杠要归一化，显示与请求同一路径。
  const ant_ui::tool::NdtInitPoseLocation withRoot =
      ant_ui::tool::resolveNdtInitPoseLocation(QStringLiteral("/home/robot/work/"), true);
  EXPECT_TRUE(withRoot.remote);
  EXPECT_EQ(withRoot.requestPath, QStringLiteral("/home/robot/work/") + relative);
  EXPECT_EQ(withRoot.displayPath, withRoot.requestPath);

  // 未连接车体：本机 HOME 下的同一相对位置；显示用本地分隔符。
  QTemporaryDir home;
  ASSERT_TRUE(home.isValid());
  const ant_ui::tool::NdtInitPoseLocation local =
      ant_ui::tool::resolveNdtInitPoseLocation(QString(), false, home.path());
  EXPECT_FALSE(local.remote);
  EXPECT_EQ(local.requestPath,
            QDir(home.path()).filePath(QStringLiteral("work/workspace/param/ndt_init_pose.yaml")));
  EXPECT_EQ(local.displayPath, QDir::toNativeSeparators(local.requestPath));
}

TEST(InitVehiclePoseDialog, LoadsValuesAndSaves)
{
  auto io = std::make_shared<FakeInitPoseFile>();
  io->readData = kNdtInitPoseSample;

  ant_ui::tool::NdtInitPose initial;
  initial.x = 1.0;
  initial.y = 1.0;
  initial.qw = 1.0;

  ant_ui::tool::NdtInitPose latest;
  latest.x = 5.0;
  latest.y = -6.0;
  latest.z = 0.75;
  latest.qx = 0.1;
  latest.qy = 0.2;
  latest.qz = 0.3;
  latest.qw = 0.9;

  auto readFn = [io](ant_ui::ui::InitVehiclePoseDialog::ReadCallback callback) {
    callback(io->readOk, io->readData, io->readError);
  };
  auto writeFn = [io](const QByteArray& content, const QByteArray& expectedHash,
                      ant_ui::ui::InitVehiclePoseDialog::WriteCallback callback) {
    ++io->writes;
    io->written = content;
    io->expectedHash = expectedHash;
    callback(io->writeError.isEmpty(), io->writeError);
  };

  ant_ui::ui::InitVehiclePoseDialog dialog(
      QStringLiteral("~/work/workspace/param/ndt_init_pose.yaml"), readFn, writeFn, initial,
      [&latest](ant_ui::tool::NdtInitPose* pose) {
        *pose = latest;
        return true;
      });
  pumpEvents(50);

  auto* path = dialog.findChild<QLabel*>(QStringLiteral("initPosePathLabel"));
  ASSERT_NE(path, nullptr);
  EXPECT_TRUE(path->text().contains(QStringLiteral("ndt_init_pose.yaml")));

  auto* px = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPosePositionX"));
  auto* py = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPosePositionY"));
  auto* pz = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPosePositionZ"));
  auto* ox = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPoseOrientationX"));
  auto* oy = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPoseOrientationY"));
  auto* oz = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPoseOrientationZ"));
  auto* ow = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPoseOrientationW"));
  ASSERT_NE(px, nullptr);
  ASSERT_NE(py, nullptr);
  ASSERT_NE(pz, nullptr);
  ASSERT_NE(ox, nullptr);
  ASSERT_NE(oy, nullptr);
  ASSERT_NE(oz, nullptr);
  ASSERT_NE(ow, nullptr);
  EXPECT_DOUBLE_EQ(px->value(), 9.0) << "应从原文件回显";
  EXPECT_DOUBLE_EQ(py->value(), 2.0);
  EXPECT_DOUBLE_EQ(ow->value(), 1.0);

  auto* fill = dialog.findChild<QPushButton*>(QStringLiteral("initPoseFillButton"));
  ASSERT_NE(fill, nullptr);
  EXPECT_TRUE(fill->styleSheet().contains(QStringLiteral("background:#dbeafe"),
                                          Qt::CaseInsensitive))
      << "「使用当前车辆位姿填入」应为浅蓝色背景";
  fill->click();
  EXPECT_DOUBLE_EQ(px->value(), 5.0) << "应填入完整当前位姿";
  EXPECT_DOUBLE_EQ(py->value(), -6.0);
  EXPECT_DOUBLE_EQ(pz->value(), 0.75);
  EXPECT_DOUBLE_EQ(oy->value(), 0.2);

  auto* save = dialog.findChild<QPushButton*>(QStringLiteral("initPoseSaveButton"));
  ASSERT_NE(save, nullptr);
  ASSERT_TRUE(save->isEnabled());
  save->click();
  EXPECT_EQ(dialog.result(), QDialog::Accepted);
  EXPECT_EQ(io->writes, 1);
  EXPECT_FALSE(io->expectedHash.isEmpty()) << "写入时必须带读取时的哈希做冲突检测";

  ant_ui::tool::NdtInitPose written;
  QString error;
  ASSERT_TRUE(ant_ui::tool::parseNdtInitPoseYaml(io->written, &written, &error))
      << error.toStdString();
  EXPECT_DOUBLE_EQ(written.x, 5.0);
  EXPECT_DOUBLE_EQ(written.y, -6.0);
  EXPECT_DOUBLE_EQ(written.z, 0.75);
  EXPECT_DOUBLE_EQ(written.qx, 0.1);
  EXPECT_DOUBLE_EQ(written.qy, 0.2);
  EXPECT_DOUBLE_EQ(written.qz, 0.3);
  EXPECT_DOUBLE_EQ(written.qw, 0.9);
}

TEST(InitVehiclePoseDialog, MissingFileStartsFromPoseAndCreates)
{
  auto io = std::make_shared<FakeInitPoseFile>();
  io->readOk = false;
  io->readError = QStringLiteral("not-found");

  ant_ui::tool::NdtInitPose initial;
  initial.x = 7.5;
  initial.y = 8.25;
  initial.qw = 1.0;

  auto readFn = [io](ant_ui::ui::InitVehiclePoseDialog::ReadCallback callback) {
    callback(io->readOk, io->readData, io->readError);
  };
  auto writeFn = [io](const QByteArray& content, const QByteArray& expectedHash,
                      ant_ui::ui::InitVehiclePoseDialog::WriteCallback callback) {
    ++io->writes;
    io->written = content;
    io->expectedHash = expectedHash;
    callback(true, QString());
  };

  ant_ui::ui::InitVehiclePoseDialog dialog(
      QStringLiteral("~/work/workspace/param/ndt_init_pose.yaml"), readFn, writeFn, initial,
      [](ant_ui::tool::NdtInitPose*) { return false; });
  pumpEvents(50);

  auto* px = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPosePositionX"));
  auto* save = dialog.findChild<QPushButton*>(QStringLiteral("initPoseSaveButton"));
  ASSERT_NE(px, nullptr);
  ASSERT_NE(save, nullptr);
  EXPECT_DOUBLE_EQ(px->value(), 7.5) << "文件不存在时应保留预填位姿";
  ASSERT_TRUE(save->isEnabled()) << "文件不存在不应阻止保存";
  save->click();
  EXPECT_EQ(dialog.result(), QDialog::Accepted);
  EXPECT_TRUE(io->expectedHash.isEmpty()) << "新建文件不带 expect_sha256";

  ant_ui::tool::NdtInitPose written;
  QString error;
  ASSERT_TRUE(ant_ui::tool::parseNdtInitPoseYaml(io->written, &written, &error))
      << error.toStdString();
  EXPECT_DOUBLE_EQ(written.x, 7.5);
  EXPECT_DOUBLE_EQ(written.y, 8.25);
}

TEST(InitVehiclePoseDialog, ReadErrorDisablesSave)
{
  auto io = std::make_shared<FakeInitPoseFile>();
  io->readOk = false;
  io->readError = QStringLiteral("[1001] 通用连接异常 未连接车体");

  ant_ui::tool::NdtInitPose initial;
  auto readFn = [io](ant_ui::ui::InitVehiclePoseDialog::ReadCallback callback) {
    callback(io->readOk, io->readData, io->readError);
  };
  auto writeFn = [io](const QByteArray&, const QByteArray&,
                      ant_ui::ui::InitVehiclePoseDialog::WriteCallback callback) {
    callback(true, QString());
  };

  ant_ui::ui::InitVehiclePoseDialog dialog(
      QStringLiteral("vehicle:/workspace/param/ndt_init_pose.yaml"), readFn, writeFn, initial,
      [](ant_ui::tool::NdtInitPose*) { return false; });
  pumpEvents(50);

  auto* save = dialog.findChild<QPushButton*>(QStringLiteral("initPoseSaveButton"));
  auto* status = dialog.findChild<QLabel*>(QStringLiteral("initPoseStatusLabel"));
  ASSERT_NE(save, nullptr);
  ASSERT_NE(status, nullptr);
  EXPECT_FALSE(save->isEnabled()) << "没读到原文件时不能盲写覆盖";
  EXPECT_TRUE(status->text().contains(QStringLiteral("读取失败"))) << status->text().toStdString();
}

TEST(InitVehiclePoseDialog, WriteConflictKeepsDialogOpen)
{
  auto io = std::make_shared<FakeInitPoseFile>();
  io->readData = kNdtInitPoseSample;
  io->writeError = QStringLiteral("conflict：车体文件已被改动");

  ant_ui::tool::NdtInitPose initial;
  auto readFn = [io](ant_ui::ui::InitVehiclePoseDialog::ReadCallback callback) {
    callback(io->readOk, io->readData, io->readError);
  };
  auto writeFn = [io](const QByteArray& content, const QByteArray& expectedHash,
                      ant_ui::ui::InitVehiclePoseDialog::WriteCallback callback) {
    ++io->writes;
    io->written = content;
    io->expectedHash = expectedHash;
    callback(false, io->writeError);
  };

  ant_ui::ui::InitVehiclePoseDialog dialog(
      QStringLiteral("~/work/workspace/param/ndt_init_pose.yaml"), readFn, writeFn, initial,
      [](ant_ui::tool::NdtInitPose*) { return false; });
  pumpEvents(50);

  auto* save = dialog.findChild<QPushButton*>(QStringLiteral("initPoseSaveButton"));
  auto* status = dialog.findChild<QLabel*>(QStringLiteral("initPoseStatusLabel"));
  ASSERT_NE(save, nullptr);
  ASSERT_NE(status, nullptr);
  save->click();
  EXPECT_NE(dialog.result(), QDialog::Accepted) << "写入失败时弹窗不能关闭";
  EXPECT_EQ(io->writes, 1);
  EXPECT_TRUE(status->text().contains(QStringLiteral("已被改动"))) << status->text().toStdString();
}

TEST(InitVehiclePoseDialog, FillUsesLatestFullPose)
{
  auto io = std::make_shared<FakeInitPoseFile>();
  io->readData = kNdtInitPoseSample;

  ant_ui::tool::NdtInitPose latest;
  latest.x = 3.5;
  latest.y = 4.5;
  latest.z = 0.25;
  latest.qx = 0.5;
  latest.qy = 0.25;
  latest.qz = 0.125;
  latest.qw = 0.8;

  auto readFn = [io](ant_ui::ui::InitVehiclePoseDialog::ReadCallback callback) {
    callback(io->readOk, io->readData, io->readError);
  };
  auto writeFn = [io](const QByteArray&, const QByteArray&,
                      ant_ui::ui::InitVehiclePoseDialog::WriteCallback callback) {
    callback(true, QString());
  };

  ant_ui::ui::InitVehiclePoseDialog dialog(
      QStringLiteral("~/work/workspace/param/ndt_init_pose.yaml"), readFn, writeFn, latest,
      [&latest](ant_ui::tool::NdtInitPose* pose) {
        *pose = latest;
        return true;
      });
  pumpEvents(50);

  auto* pz = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPosePositionZ"));
  auto* ox = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPoseOrientationX"));
  auto* oy = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPoseOrientationY"));
  auto* oz = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPoseOrientationZ"));
  auto* ow = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("initPoseOrientationW"));
  auto* fill = dialog.findChild<QPushButton*>(QStringLiteral("initPoseFillButton"));
  ASSERT_NE(pz, nullptr);
  ASSERT_NE(ox, nullptr);
  ASSERT_NE(oy, nullptr);
  ASSERT_NE(oz, nullptr);
  ASSERT_NE(ow, nullptr);
  ASSERT_NE(fill, nullptr);
  fill->click();
  EXPECT_DOUBLE_EQ(pz->value(), 0.25);
  EXPECT_DOUBLE_EQ(ox->value(), 0.5);
  EXPECT_DOUBLE_EQ(oy->value(), 0.25);
  EXPECT_DOUBLE_EQ(oz->value(), 0.125);
  EXPECT_DOUBLE_EQ(ow->value(), 0.8);
}

TEST(JsonEditorPage, FullPoseReachesSink)
{
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
  double qx = 0.0;
  double qy = 0.0;
  double qz = 0.0;
  double qw = 0.0;
  std::shared_ptr<char> alive = std::make_shared<char>(0);
  ::ant_ui::compat::addPoseSubscription(
      "/current_pose", alive, [&](const geometry_msgs::PoseStamped& pose) {
        x = pose.pose.position.x;
        y = pose.pose.position.y;
        z = pose.pose.position.z;
        qx = pose.pose.orientation.x;
        qy = pose.pose.orientation.y;
        qz = pose.pose.orientation.z;
        qw = pose.pose.orientation.w;
      });

  ant_ui::tool::JsonEditorPage page;
  page.setVehiclePoseFull(1.5, -2.5, 0.75, 0.1, 0.2, 0.3, 0.9);

  EXPECT_DOUBLE_EQ(x, 1.5);
  EXPECT_DOUBLE_EQ(y, -2.5);
  EXPECT_DOUBLE_EQ(z, 0.75) << "z 不能丢";
  EXPECT_DOUBLE_EQ(qx, 0.1) << "四元数必须原样进 pose sink";
  EXPECT_DOUBLE_EQ(qy, 0.2);
  EXPECT_DOUBLE_EQ(qz, 0.3);
  EXPECT_DOUBLE_EQ(qw, 0.9);

  ::ant_ui::compat::clearPoseHandlers();
}

namespace
{

/**
 * @brief 测试用 /current_pose 采集。
 *
 * 析构时清空订阅：断言失败提前返回时也得清掉，否则后续用例 publishPose 会回调到
 * 已销毁的测试栈变量。
 */
class PoseCapture
{
public:
  PoseCapture()
  {
    token_ = std::make_shared<char>(0);
    ::ant_ui::compat::addPoseSubscription(
        "/current_pose", token_, [this](const geometry_msgs::PoseStamped& pose) {
          ++count;
          valid = true;
          x = pose.pose.position.x;
          y = pose.pose.position.y;
          z = pose.pose.position.z;
          qx = pose.pose.orientation.x;
          qy = pose.pose.orientation.y;
          qz = pose.pose.orientation.z;
          qw = pose.pose.orientation.w;
        });
  }
  ~PoseCapture() { ::ant_ui::compat::clearPoseHandlers(); }
  PoseCapture(const PoseCapture&) = delete;
  PoseCapture& operator=(const PoseCapture&) = delete;

  int count{0};
  bool valid{false};
  double x{0.0};
  double y{0.0};
  double z{0.0};
  double qx{0.0};
  double qy{0.0};
  double qz{0.0};
  double qw{0.0};

private:
  std::shared_ptr<char> token_;
};

/** @brief 在车体沙箱根下写 workspace/param/ndt_init_pose.yaml（车体统一布局）。 */
bool writeInitPoseFile(const QString& root, const QByteArray& content)
{
  const QString directory = QDir(root).filePath(QStringLiteral("workspace/param"));
  if (!QDir().mkpath(directory))
  {
    return false;
  }
  QFile file(QDir(directory).filePath(QStringLiteral("ndt_init_pose.yaml")));
  if (!file.open(QIODevice::WriteOnly))
  {
    return false;
  }
  return file.write(content) == content.size();
}

/** @brief 带 z 与 yaw（非单位分量）的启动位姿，验证完整四元数被原样带出。 */
const QByteArray kStartupInitPoseYaml =
    "position:\n"
    "  x: 9.5\n"
    "  y: -2.5\n"
    "  z: 1.25\n"
    "orientation:\n"
    "  x: 0.0\n"
    "  y: 0.0\n"
    "  z: 0.258819045102521\n"
    "  w: 0.965925826289068\n";

}  // namespace

TEST(JsonEditorPage, AppliesInitPoseFromVehicleFile)
{
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(writeInitPoseFile(remote.path(), kStartupInitPoseYaml));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  PoseCapture capture;
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QStringList statusMessages;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusBarMessage, &page,
                   [&statusMessages](const QString& text) { statusMessages.append(text); });
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  ASSERT_TRUE(page.loadVehicleInitPose()) << "无实时位姿时应读取车体 ndt_init_pose.yaml";
  // 文件位姿只摆画布：取景以车体（9.5, -2.5）为中心即为应用成功，
  // 同时进程内 /current_pose 必须保持干净（不能被启动文件值改写）。
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr) << "部署页缺少画布";
  auto* view = canvas->mapView();
  ASSERT_NE(view, nullptr) << "画布缺少地图视图";
  ASSERT_TRUE(waitFor(
      [view]() {
        const QPointF center = view->viewCenter();
        return std::abs(center.x() - 9.5) < 0.01 && std::abs(center.y() + 2.5) < 0.01;
      },
      8000))
      << "车体初始化位置读取/取景超时";
  EXPECT_EQ(capture.count, 0) << "启动文件位姿不能写入 /current_pose 话题数据";

  bool mentioned = false;
  for (const QString& text : statusMessages)
  {
    if (text.contains(QStringLiteral("ndt_init_pose.yaml")))
    {
      mentioned = true;
    }
  }
  EXPECT_TRUE(mentioned) << "成功应用后状态栏应说明来自 ndt_init_pose.yaml";

  // 真实 /current_pose 到达后仍照常写话题并覆盖显示值（topic 只由真实位姿驱动）。
  page.setVehiclePoseFull(1.0, 2.0, 0.5, 0.0, 0.0, 0.0, 1.0);
  EXPECT_EQ(capture.count, 1) << "真实位姿必须写入 /current_pose";
  EXPECT_DOUBLE_EQ(capture.x, 1.0);
  EXPECT_DOUBLE_EQ(capture.y, 2.0);
  EXPECT_DOUBLE_EQ(capture.z, 0.5);

  EXPECT_FALSE(page.loadVehicleInitPose()) << "同一链路只尝试一次";
}

TEST(JsonEditorPage, InitPoseKeepsLivePose)
{
  ant_ui::tool::JsonEditorPage page;
  page.setVehiclePoseFull(1.0, 2.0, 0.5, 0.0, 0.0, 0.3826834323650898, 0.9238795325112867);
  EXPECT_FALSE(page.loadVehicleInitPose())
      << "已有实时/手工位姿时不得读 ndt_init_pose.yaml 覆盖";
}

TEST(JsonEditorPage, InitPoseIgnoresBrokenFile)
{
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(writeInitPoseFile(remote.path(), QByteArray("position: 3\n")));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  PoseCapture capture;
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  ASSERT_TRUE(page.loadVehicleInitPose());
  // 读取与解析都在异步回调里：等操作日志出现失败结论再断言没有产生位姿。
  ASSERT_TRUE(waitFor(
      [&page]() {
        auto* log = page.findChild<forklift_nav::EditorLogWidget*>();
        const QString text = log != nullptr && log->logView() != nullptr
                                 ? log->logView()->toPlainText()
                                 : QString();
        return text.contains(QStringLiteral("初始化位置"));
      },
      8000))
      << "损坏的初始化位置文件应写一条操作日志";
  EXPECT_EQ(capture.count, 0) << "损坏的文件不能产生车体位姿";
}

TEST(JsonEditorPage, InitPoseRetriesAfterReconnect)
{
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  PoseCapture capture;
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(80);

  ASSERT_TRUE(page.loadVehicleInitPose()) << "第一次：车体还没有初始化位置文件";
  pumpEvents(300);  // 让第一次读取（not-found）结束

  ASSERT_TRUE(writeInitPoseFile(remote.path(), kStartupInitPoseYaml));

  // 重连：在途回调作废，新链路允许再读一次车体文件。
  page.setVehicleLinkState(false);
  page.setVehicleLinkState(true);
  ASSERT_TRUE(page.loadVehicleInitPose()) << "重连后应允许重新读取车体位姿";
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr) << "部署页缺少画布";
  auto* view = canvas->mapView();
  ASSERT_NE(view, nullptr) << "画布缺少地图视图";
  ASSERT_TRUE(waitFor(
      [view]() {
        const QPointF center = view->viewCenter();
        return std::abs(center.x() - 9.5) < 0.01 && std::abs(center.y() + 2.5) < 0.01;
      },
      8000))
      << "重连后的车体初始化位置读取/取景超时";
  EXPECT_EQ(capture.count, 0) << "重连重试同样只摆画布，不写 /current_pose";
}

namespace
{

/** @brief 造一份沿 x 排列的点云（点数 = count）。 */
ant_ui::view::PointCloud floorTestCloud(int count, float offsetX)
{
  ant_ui::view::PointCloud cloud;
  for (int i = 0; i < count; ++i)
  {
    cloud.points.push_back(
        ant_ui::view::Point3f{offsetX + static_cast<float>(i), 0.0f, 0.0f, 0.0f});
  }
  return cloud;
}

/** @brief 把抽稀系数固定成 1，避免用例里的点数被默认 5 整除掉。 */
void forceNoDecimation()
{
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"),
                                      QStringLiteral("1"));
}

void restoreDefaultDecimation()
{
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_decimation"),
                                      QStringLiteral("5"));
}

/**
 * @brief 用例期间把抽稀系数固定为 1，析构时恢复默认值。
 *
 * 用 RAII 而不是"写完再改回来"：`ASSERT_*` 失败会直接 return，
 * 收尾语句不会执行，会把 ConfigStore 留在非默认值上影响后续用例。
 */
struct DecimationGuard
{
  DecimationGuard() { forceNoDecimation(); }
  ~DecimationGuard() { restoreDefaultDecimation(); }
  DecimationGuard(const DecimationGuard&) = delete;
  DecimationGuard& operator=(const DecimationGuard&) = delete;
};

}  // namespace

TEST(JsonEditorPage, PointCloudsFollowFloorAndBothSurvive)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  const DecimationGuard decimationGuard;

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(view, nullptr);

  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);

  auto* combo = layoutManager->floorCombo();
  ASSERT_NE(combo, nullptr);
  ASSERT_GE(combo->count(), 2) << "样例地图应至少两层";
  const int floorA = combo->itemData(0).toInt();
  const int floorB = combo->itemData(1).toInt();
  ASSERT_NE(floorA, floorB);

  // F1 导入 2 点
  combo->setCurrentIndex(0);
  pumpEvents(100);
  canvas->setImportedPointCloud(floorTestCloud(2, 0.0f), floorA);
  pumpEvents(60);
  EXPECT_EQ(canvas->displayedPointCloudPointCount(), std::size_t{2});

  // 切到 F2：本层没有点云 → 不显示 F1 那份，但地图图元必须还在
  combo->setCurrentIndex(1);
  pumpEvents(120);
  EXPECT_EQ(canvas->displayedPointCloudPointCount(), std::size_t{0})
      << "F2 没有点云时不该继续显示 F1 的";
  EXPECT_GT(view->markerCount(ant_ui::view::MarkerLayer::Base), 0)
      << "切楼层不能把地图清掉";
  EXPECT_TRUE(canvas->importedPointCloudAvailableForFloor(floorA))
      << "F1 的点云不能因为切楼层而丢失";

  // F2 导入 3 点：不能覆盖 F1
  canvas->setImportedPointCloud(floorTestCloud(3, 100.0f), floorB);
  pumpEvents(60);
  EXPECT_EQ(canvas->displayedPointCloudPointCount(), std::size_t{3});
  EXPECT_TRUE(canvas->importedPointCloudAvailableForFloor(floorA))
      << "在 F2 导入不能顶掉 F1 的点云";

  // 切回 F1：恢复 2 点
  combo->setCurrentIndex(0);
  pumpEvents(120);
  EXPECT_EQ(canvas->displayedPointCloudPointCount(), std::size_t{2})
      << "切回 F1 必须恢复原来的点云";


}

TEST(RvizEmbedWidget, ImageLayersReplaceImportedPointsPerFloor)
{
  const DecimationGuard decimationGuard;
  forklift_nav::PointCloudManager::instance().setCurrentFloor(1);

  forklift_nav::RvizEmbedWidget canvas;
  canvas.resize(800, 600);
  auto* view = canvas.mapView();
  ASSERT_NE(view, nullptr);

  const int floorA = 1;
  const int floorB = 2;
  canvas.setImportedPointCloud(floorTestCloud(2, 0.0f), floorA);
  canvas.setPointCloudDisplayMode(forklift_nav::PointCloudDisplayMode::Imported, true);
  EXPECT_EQ(canvas.displayedPointCloudPointCount(), std::size_t{2});
  EXPECT_FALSE(canvas.hasImportedPointCloudImage(floorA));

  const auto makeLayer = [](const QRectF& rect) {
    ant_ui::view::MapImageLayer layer;
    layer.id = ant_ui::view::nextMapImageLayerId();
    QImage image(8, 8, QImage::Format_Grayscale8);
    image.fill(255);
    image.scanLine(0)[0] = 0;
    layer.image = image;
    layer.worldRect = rect;
    return layer;
  };

  const ant_ui::view::MapImageLayer layerA = makeLayer(QRectF(-1.0, -2.0, 10.0, 6.0));
  canvas.setImportedPointCloudImage(floorA, layerA);
  ASSERT_TRUE(canvas.hasImportedPointCloudImage(floorA));
  EXPECT_EQ(canvas.displayedPointCloudPointCount(), std::size_t{0})
      << "有栅格图后不应再绘制导入点云";
  EXPECT_TRUE(view->hasImageLayers());
  ASSERT_EQ(view->imageLayers().size(), 1);
  EXPECT_EQ(view->imageLayers().at(0).worldRect, layerA.worldRect);

  QPointF low;
  QPointF high;
  ASSERT_TRUE(canvas.displayedLayerBounds(&low, &high));
  EXPECT_NEAR(low.x(), -1.0, 1e-6);
  EXPECT_NEAR(low.y(), -2.0, 1e-6);
  EXPECT_NEAR(high.x(), 9.0, 1e-6);
  EXPECT_NEAR(high.y(), 4.0, 1e-6);

  // 切楼层：F2 没有图/点 → 都清空；切回 F1 图恢复。
  forklift_nav::PointCloudManager::instance().setCurrentFloor(floorB);
  EXPECT_FALSE(canvas.hasImportedPointCloudImage(floorB));
  EXPECT_FALSE(view->hasImageLayers());
  forklift_nav::PointCloudManager::instance().setCurrentFloor(floorA);
  EXPECT_TRUE(view->hasImageLayers());
  EXPECT_EQ(canvas.displayedPointCloudPointCount(), std::size_t{0});

  // 隐藏模式清图，切回导入恢复（数据不丢）。
  canvas.setPointCloudDisplayMode(forklift_nav::PointCloudDisplayMode::Hidden, true);
  EXPECT_FALSE(view->hasImageLayers());
  canvas.setPointCloudDisplayMode(forklift_nav::PointCloudDisplayMode::Imported, true);
  EXPECT_TRUE(view->hasImageLayers());

  // 多图层预留：两张图同时存在、按 id 更新矩形、删除后恢复点云。
  const ant_ui::view::MapImageLayer layerB = makeLayer(QRectF(20.0, 20.0, 5.0, 5.0));
  canvas.setImportedPointCloudImages(floorA, {layerA, layerB});
  ASSERT_EQ(canvas.importedPointCloudImages(floorA).size(), 2);
  EXPECT_EQ(view->imageLayers().size(), 2);

  ant_ui::view::MapImageLayer moved = layerA;
  moved.worldRect.translate(3.0, 4.0);
  moved.touch();
  moved.userModified = true;
  canvas.updateImportedPointCloudImage(floorA, moved);
  EXPECT_TRUE(canvas.importedPointCloudImagesUserModified(floorA));
  const auto updated = canvas.importedPointCloudImages(floorA);
  ASSERT_EQ(updated.size(), 2);
  EXPECT_EQ(updated.at(0).worldRect, moved.worldRect)
      << "按 id upsert 应更新同一图层而不是追加";
  EXPECT_EQ(updated.at(0).revision, moved.revision);

  ASSERT_TRUE(canvas.displayedLayerBounds(&low, &high));
  EXPECT_NEAR(low.x(), 2.0, 1e-6) << "并集应覆盖移动后的图层";
  EXPECT_NEAR(high.x(), 25.0, 1e-6);
  EXPECT_NEAR(high.y(), 25.0, 1e-6);

  canvas.removeImportedPointCloudImage(floorA, moved.id);
  ASSERT_TRUE(canvas.hasImportedPointCloudImage(floorA));
  canvas.removeImportedPointCloudImage(floorA, layerB.id);
  EXPECT_FALSE(canvas.hasImportedPointCloudImage(floorA));
  EXPECT_EQ(canvas.displayedPointCloudPointCount(), std::size_t{2})
      << "删空栅格图后应回退显示导入点云";

  forklift_nav::PointCloudManager::instance().setCurrentFloor(1);
}

TEST(RvizEmbedWidget, UserModifiedImageSurvivesTransformChange)
{
  const DecimationGuard decimationGuard;
  forklift_nav::PointCloudManager::instance().setCurrentFloor(1);

  forklift_nav::RvizEmbedWidget canvas;
  canvas.resize(800, 600);
  canvas.setImportedPointCloud(floorTestCloud(4, 0.0f),
                               forklift_nav::PointCloudManager::kAllFloors);

  QImage image(8, 8, QImage::Format_Grayscale8);
  image.fill(255);
  image.scanLine(0)[0] = 0;
  ant_ui::view::MapImageLayer edited;
  edited.id = ant_ui::view::nextMapImageLayerId();
  edited.image = image;
  edited.worldRect = QRectF(-1.0, -2.0, 10.0, 6.0);
  edited.userModified = true;
  canvas.setImportedPointCloudImage(forklift_nav::PointCloudManager::kAllFloors, edited);

  int transformSignals = 0;
  QObject::connect(&canvas,
                   &forklift_nav::RvizEmbedWidget::importedPointCloudTransformChanged, &canvas,
                   [&transformSignals](int) { ++transformSignals; });

  ant_ui::view::PointCloudDisplayTransform transform;
  transform.enabled = true;
  transform.dx = 5.0;
  transform.dy = 2.0;
  canvas.setImportedPointCloudTransform(forklift_nav::PointCloudManager::kAllFloors, transform);

  EXPECT_TRUE(canvas.hasImportedPointCloudImage(
      forklift_nav::PointCloudManager::kAllFloors))
      << "已编辑图层不能因为点云变换被清掉";
  const auto images =
      canvas.importedPointCloudImages(forklift_nav::PointCloudManager::kAllFloors);
  ASSERT_EQ(images.size(), 1);
  EXPECT_EQ(images.at(0).id, edited.id);
  EXPECT_EQ(images.at(0).worldRect, edited.worldRect);
  EXPECT_EQ(transformSignals, 0)
      << "有用户编辑图层时不应请求页面自动重生成";

  // 未编辑图层：变换变化应清图并请求重生成。
  ant_ui::view::MapImageLayer generated = edited;
  generated.id = ant_ui::view::nextMapImageLayerId();
  generated.userModified = false;
  canvas.setImportedPointCloudImage(forklift_nav::PointCloudManager::kAllFloors, generated);
  ant_ui::view::PointCloudDisplayTransform second;
  second.enabled = true;
  second.dx = 8.0;
  canvas.setImportedPointCloudTransform(forklift_nav::PointCloudManager::kAllFloors, second);
  EXPECT_FALSE(canvas.hasImportedPointCloudImage(
      forklift_nav::PointCloudManager::kAllFloors))
      << "未编辑图层应作废，等待按新变换重生成";
  EXPECT_EQ(transformSignals, 1);

  forklift_nav::PointCloudManager::instance().setCurrentFloor(1);
}

TEST(JsonEditorPage, PointCloudImportGeneratesRasterImage)
{
  const DecimationGuard decimationGuard;
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());

  const QString pcdPath = QDir(temp.path()).filePath(QStringLiteral("obstacle.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    QByteArray data = "# .PCD v0.7\n"
                      "VERSION 0.7\n"
                      "FIELDS x y z\n"
                      "SIZE 4 4 4\n"
                      "TYPE F F F\n"
                      "COUNT 1 1 1\n";
    const int groundCount = 11 * 11;
    const int obstacleCount = 5;
    const int highCount = 2;
    data += "WIDTH " + QByteArray::number(groundCount + obstacleCount + highCount) +
            "\nHEIGHT 1\nPOINTS " +
            QByteArray::number(groundCount + obstacleCount + highCount) +
            "\nDATA ascii\n";
    // 0..5 m 地面网格（z=0）+ 一个 0.2 m 高的障碍（落在 0.10–0.40 m 显示带内）
    // + 两个 1.0 m 高点（应被高度上限过滤），确保去地面后仍有障碍像素。
    for (int ix = 0; ix <= 10; ++ix)
    {
      for (int iy = 0; iy <= 10; ++iy)
      {
        data += QByteArray::number(ix * 0.5) + " " + QByteArray::number(iy * 0.5) + " 0\n";
      }
    }
    for (int i = 0; i < obstacleCount; ++i)
    {
      data += "2.5 2.5 0.2\n";
    }
    for (int i = 0; i < highCount; ++i)
    {
      data += "1.0 1.0 1.0\n";
    }
    ASSERT_EQ(file.write(data), data.size());
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);

  QStringList statusMessages;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&statusMessages](const QString& text) { statusMessages.append(text); });

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(view, nullptr);

  QString error;
  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  ASSERT_TRUE(waitFor([&canvas]() { return canvas->hasImportedPointCloudImage(1); }, 20000))
      << "导入后应自动生成栅格图";

  EXPECT_EQ(canvas->displayedPointCloudPointCount(), std::size_t{0})
      << "有栅格图后不再绘制导入点云";
  EXPECT_TRUE(view->hasImageLayers());
  const auto images = canvas->importedPointCloudImages(1);
  ASSERT_EQ(images.size(), 1);
  EXPECT_TRUE(images.at(0).worldRect.isValid());
  EXPECT_FALSE(images.at(0).image.isNull());
  EXPECT_TRUE(images.at(0).image.hasAlphaChannel())
      << "画布点图应为透明背景 RGBA";
  EXPECT_FALSE(images.at(0).userModified)
      << "自动生成的基础图不应被标记为用户编辑";

  QPointF low;
  QPointF high;
  ASSERT_TRUE(canvas->importedPointCloudBounds(1, &low, &high));
  EXPECT_TRUE(images.at(0).worldRect.adjusted(-0.1, -0.1, 0.1, 0.1)
                  .contains(QRectF(low, high)))
      << "图片世界矩形应覆盖点云范围";

  ASSERT_TRUE(waitFor(
      [&statusMessages]() {
        return !statusMessages.isEmpty() &&
               statusMessages.last().contains(QStringLiteral("点云图已显示"));
      },
      5000))
      << (statusMessages.isEmpty() ? "没有状态消息"
                                  : statusMessages.join(QStringLiteral(" | ")).toStdString());

  // 不写任何 PNG/JSON：临时目录里只有输入 PCD。
  const QStringList entries = QDir(temp.path()).entryList(
      QDir::Files | QDir::NoDotAndDotDot);
  EXPECT_EQ(entries, (QStringList{QStringLiteral("obstacle.pcd")}))
      << "自动出图不得写 PNG/JSON";

  forklift_nav::PointCloudManager::instance().setCurrentFloor(1);
}

TEST(JsonEditorPage, PointCloudImageFailureFallsBackToPoints)
{
  const DecimationGuard decimationGuard;
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString pcdPath = QDir(temp.path()).filePath(QStringLiteral("ground.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 4\n"
        "HEIGHT 1\n"
        "POINTS 4\n"
        "DATA ascii\n"
        "0 0 0\n"
        "1 0 0\n"
        "1 1 0\n"
        "0 1 0\n");
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);
  QStringList statusMessages;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&statusMessages](const QString& text) { statusMessages.append(text); });

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  QString error;
  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  ASSERT_TRUE(waitFor(
      [&statusMessages]() {
        return !statusMessages.isEmpty() &&
               statusMessages.last().contains(QStringLiteral("点云图生成失败"));
      },
      20000))
      << (statusMessages.isEmpty() ? "没有状态消息"
                                  : statusMessages.join(QStringLiteral(" | ")).toStdString());

  EXPECT_FALSE(canvas->hasImportedPointCloudImage(1))
      << "只有地面时不应生成空图";
  EXPECT_GT(canvas->displayedPointCloudPointCount(), std::size_t{0})
      << "转换失败应回退显示原有点云";
  forklift_nav::PointCloudManager::instance().setCurrentFloor(1);
}

TEST(JsonEditorPage, FloorSwitchAutoFitKeepsNearPointCloudVisible)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  const DecimationGuard decimationGuard;

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(view, nullptr);

  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);

  auto* combo = layoutManager->floorCombo();
  ASSERT_NE(combo, nullptr);
  ASSERT_GE(combo->count(), 2);
  const int floorA = combo->itemData(0).toInt();

  // 在 F1 放一份与地图同坐标系的点云（样例 F1 站点包围盒包含原点）。
  ant_ui::view::PointCloud nearCloud;
  nearCloud.points.push_back(ant_ui::view::Point3f{0.0f, 0.0f, 0.0f, 0.0f});
  nearCloud.points.push_back(ant_ui::view::Point3f{2.0f, 2.0f, 0.0f, 0.0f});
  combo->setCurrentIndex(0);
  pumpEvents(100);
  canvas->setImportedPointCloud(nearCloud, floorA);
  pumpEvents(100);

  // 切到 F2 再切回 F1：自动取景把同帧点云一起框进来。
  combo->setCurrentIndex(1);
  pumpEvents(120);
  combo->setCurrentIndex(0);
  pumpEvents(180);

  const QRectF visible = view->camera().visibleWorldRect();
  EXPECT_TRUE(visible.contains(QPointF(1.0, 1.0))) << "切回 F1 后同帧点云必须在视野内";
  const QRectF bounds = nodeBoundsForFloor(sample, floorA);
  ASSERT_FALSE(bounds.isNull()) << "样例楼层没有站点";
  EXPECT_TRUE(visible.contains(bounds.center())) << "地图也要同时在视野内";
}

TEST(JsonEditorPage, FloorSwitchAutoFitIgnoresForeignPointCloud)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  const DecimationGuard decimationGuard;

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(view, nullptr);

  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);

  auto* combo = layoutManager->floorCombo();
  ASSERT_NE(combo, nullptr);
  ASSERT_GE(combo->count(), 2);
  const int floorA = combo->itemData(0).toInt();

  // 在 F1 放一份 5 km 外的点云：与地图不同坐标帧。
  ant_ui::view::PointCloud farCloud;
  farCloud.points.push_back(ant_ui::view::Point3f{5000.0f, 5000.0f, 0.0f, 0.0f});
  farCloud.points.push_back(ant_ui::view::Point3f{5002.0f, 5002.0f, 0.0f, 0.0f});
  combo->setCurrentIndex(0);
  pumpEvents(100);
  canvas->setImportedPointCloud(farCloud, floorA);
  pumpEvents(100);

  combo->setCurrentIndex(1);
  pumpEvents(120);
  combo->setCurrentIndex(0);
  pumpEvents(180);

  // 跨坐标系的点云不再参与并集取景：地图保持可读，远处的点云不被框进来。
  const QRectF visible = view->camera().visibleWorldRect();
  EXPECT_FALSE(visible.contains(QPointF(5001.0, 5001.0)))
      << "跨坐标系点云不应把地图缩成一个点";
  const QRectF bounds = nodeBoundsForFloor(sample, floorA);
  ASSERT_FALSE(bounds.isNull()) << "样例楼层没有站点";
  EXPECT_TRUE(visible.contains(bounds.center())) << "地图仍应是取景依据";

  auto* verdict = page.findChild<QLabel*>(QStringLiteral("value_cloudVerdict"));
  ASSERT_NE(verdict, nullptr);
  EXPECT_EQ(verdict->property("role").toString(), QStringLiteral("warn"));
  EXPECT_TRUE(verdict->text().contains(QStringLiteral("距本层")))
      << verdict->text().toStdString();
}

TEST(JsonEditorPage, ExternalPointCloudVisibleOnEveryFloor)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  const DecimationGuard decimationGuard;

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);

  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);

  auto* sourceCombo = page.findChild<QComboBox*>(QStringLiteral("pointCloudSource"));
  ASSERT_NE(sourceCombo, nullptr);
  const int externalIndex = sourceCombo->findData(QStringLiteral("external"));
  ASSERT_GE(externalIndex, 0);
  sourceCombo->setCurrentIndex(externalIndex);
  pumpEvents(60);

  canvas->setExternalPointCloud(floorTestCloud(4, 0.0f));
  pumpEvents(60);
  ASSERT_EQ(canvas->displayedPointCloudPointCount(), std::size_t{4});

  auto* combo = layoutManager->floorCombo();
  ASSERT_NE(combo, nullptr);
  for (int index = 0; index < combo->count(); ++index)
  {
    combo->setCurrentIndex(index);
    pumpEvents(100);
    EXPECT_EQ(canvas->displayedPointCloudPointCount(), std::size_t{4})
        << "外部实时点云不分楼层，切到第 " << index << " 项后仍应可见";
  }


}

TEST(JsonEditorPage, PointCloudFrameMismatchIsReportedOnImport)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  const DecimationGuard decimationGuard;
  // 样例 converted 图：F1 在 y≈0，F2 在 y≈-200。用 F1 附近的两点云在 F2 导入，
  // 复现“明明是同一层却相差两百米”的现场。
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString pcdPath = QDir(temp.path()).filePath(QStringLiteral("floor1_scan.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 2\n"
        "HEIGHT 1\n"
        "POINTS 2\n"
        "DATA ascii\n"
        "0 0 0\n"
        "1 2 3\n");
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(canvas, nullptr);

  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);

  auto* floorCombo = layoutManager->floorCombo();
  ASSERT_NE(floorCombo, nullptr);
  const int otherIndex = floorCombo->findData(2);
  ASSERT_GE(otherIndex, 0) << "样例地图应有 F2";
  floorCombo->setCurrentIndex(otherIndex);
  pumpEvents(120);

  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  pumpEvents(120);

  auto* verdict = page.findChild<QLabel*>(QStringLiteral("value_cloudVerdict"));
  ASSERT_NE(verdict, nullptr);
  EXPECT_TRUE(verdict->text().contains(QStringLiteral("相距")))
      << verdict->text().toStdString();
  EXPECT_TRUE(verdict->text().contains(QStringLiteral("F1")))
      << "应指出更像 F1：" << verdict->text().toStdString();
  EXPECT_EQ(verdict->property("role").toString(), QStringLiteral("warn"))
      << "判定文字应使用警示色";

  auto* log = page.findChild<forklift_nav::EditorLogWidget*>();
  ASSERT_NE(log, nullptr);
  const QString logText = log->logView() != nullptr ? log->logView()->toPlainText() : QString();
  EXPECT_TRUE(logText.contains(QStringLiteral("点云坐标系")))
      << "跨帧导入要写一条操作日志：" << logText.toStdString();

  // 只提示，不改归档/坐标：导入数据仍归到导入楼层（点云图异步生成，不在本断言范围）。
  EXPECT_TRUE(canvas->importedPointCloudAvailableForFloor(2));
  EXPECT_GT(canvas->importedPointCloudDisplayCount(), std::size_t{0});
}

TEST(JsonEditorPage, PointCloudFrameSameFloorHasNoWarning)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  const DecimationGuard decimationGuard;

  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString pcdPath = QDir(temp.path()).filePath(QStringLiteral("floor1_scan.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 2\n"
        "HEIGHT 1\n"
        "POINTS 2\n"
        "DATA ascii\n"
        "0 0 0\n"
        "1 2 3\n");
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);

  auto* floorCombo = layoutManager->floorCombo();
  ASSERT_NE(floorCombo, nullptr);
  const int f1Index = floorCombo->findData(1);
  ASSERT_GE(f1Index, 0);
  floorCombo->setCurrentIndex(f1Index);
  pumpEvents(120);

  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  pumpEvents(120);

  auto* verdict = page.findChild<QLabel*>(QStringLiteral("value_cloudVerdict"));
  ASSERT_NE(verdict, nullptr);
  EXPECT_TRUE(verdict->text().contains(QStringLiteral("一致")))
      << verdict->text().toStdString();
  EXPECT_NE(verdict->property("role").toString(), QStringLiteral("warn"))
      << "同帧不应出现警示色";

  auto* log = page.findChild<forklift_nav::EditorLogWidget*>();
  ASSERT_NE(log, nullptr);
  const QString logText = log->logView() != nullptr ? log->logView()->toPlainText() : QString();
  EXPECT_FALSE(logText.contains(QStringLiteral("点云坐标系")))
      << "同帧导入不该写坐标系告警：" << logText.toStdString();
}

TEST(JsonEditorPage, PointCloudAlignDialogPreviewAutoResetCancel)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  const DecimationGuard decimationGuard;

  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString pcdPath = QDir(temp.path()).filePath(QStringLiteral("floor1_scan.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 2\n"
        "HEIGHT 1\n"
        "POINTS 2\n"
        "DATA ascii\n"
        "0 0 0\n"
        "1 2 3\n");
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(canvas, nullptr);

  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);
  auto* floorCombo = layoutManager->floorCombo();
  ASSERT_NE(floorCombo, nullptr);
  const int f2Index = floorCombo->findData(2);
  ASSERT_GE(f2Index, 0);
  floorCombo->setCurrentIndex(f2Index);
  pumpEvents(120);
  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  pumpEvents(120);

  auto* alignAction = page.findChild<QAction*>(QStringLiteral("alignPointCloudAction"));
  ASSERT_NE(alignAction, nullptr);
  ASSERT_TRUE(alignAction->isEnabled()) << "本层有导入点云时应可打开对齐";
  alignAction->trigger();
  pumpEvents(120);

  auto* dialog = page.findChild<QDialog*>(QStringLiteral("pointCloudAlignDialog"));
  ASSERT_NE(dialog, nullptr);
  auto* dx = dialog->findChild<QDoubleSpinBox*>(QStringLiteral("alignDx"));
  auto* dy = dialog->findChild<QDoubleSpinBox*>(QStringLiteral("alignDy"));
  auto* yaw = dialog->findChild<QDoubleSpinBox*>(QStringLiteral("alignYaw"));
  auto* autoButton = dialog->findChild<QPushButton*>(QStringLiteral("alignAutoButton"));
  auto* resetButton = dialog->findChild<QPushButton*>(QStringLiteral("alignResetButton"));
  auto* cancelButton = dialog->findChild<QPushButton*>(QStringLiteral("alignCancelButton"));
  ASSERT_NE(dx, nullptr);
  ASSERT_NE(dy, nullptr);
  ASSERT_NE(yaw, nullptr);
  ASSERT_NE(autoButton, nullptr);
  ASSERT_NE(resetButton, nullptr);
  ASSERT_NE(cancelButton, nullptr);
  EXPECT_DOUBLE_EQ(dx->value(), 0.0);
  EXPECT_DOUBLE_EQ(dy->value(), 0.0);
  EXPECT_DOUBLE_EQ(yaw->value(), 0.0);

  // 手动平移：实时预览只改显示范围。
  dx->setValue(100.0);
  dy->setValue(-50.0);
  pumpEvents(100);
  auto preview = canvas->importedPointCloudTransform(2);
  EXPECT_TRUE(preview.enabled);
  EXPECT_NEAR(preview.dx, 100.0, 1e-6);
  EXPECT_NEAR(preview.dy, -50.0, 1e-6);
  QPointF low;
  QPointF high;
  ASSERT_TRUE(canvas->importedPointCloudBounds(2, &low, &high));
  EXPECT_NEAR(low.x(), 100.0, 1e-3);
  EXPECT_NEAR(high.x(), 101.0, 1e-3);
  EXPECT_NEAR(low.y(), -50.0, 1e-3);

  // 自动对齐：点云中心 = 本层站点中心。
  ASSERT_TRUE(autoButton->isEnabled());
  autoButton->click();
  pumpEvents(100);
  const QRectF stationBounds = nodeBoundsForFloor(sample, 2);
  ASSERT_FALSE(stationBounds.isNull());
  const auto aligned = canvas->importedPointCloudTransform(2);
  EXPECT_NEAR(aligned.dx, stationBounds.center().x() - 0.5, 1e-3);
  EXPECT_NEAR(aligned.dy, stationBounds.center().y() - 1.0, 1e-3);

  // 恢复原始坐标。
  resetButton->click();
  pumpEvents(80);
  EXPECT_FALSE(canvas->importedPointCloudTransform(2).enabled);
  EXPECT_DOUBLE_EQ(dx->value(), 0.0);

  // 修改后取消：恢复打开时的变换（原始、未变换）。
  dx->setValue(12.0);
  yaw->setValue(30.0);
  pumpEvents(80);
  EXPECT_TRUE(canvas->importedPointCloudTransform(2).enabled);
  cancelButton->click();
  pumpEvents(150);
  EXPECT_FALSE(canvas->importedPointCloudTransform(2).enabled)
      << "取消应恢复打开时的变换";
}

TEST(JsonEditorPage, DisplayTransformDoesNotModifyPointCloudFile)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  const DecimationGuard decimationGuard;

  QTemporaryDir mapDir;
  ASSERT_TRUE(mapDir.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, mapDir.path()));

  QTemporaryDir cloudDir;
  ASSERT_TRUE(cloudDir.isValid());
  const QString pcdPath = QDir(cloudDir.path()).filePath(QStringLiteral("scan.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 2\n"
        "HEIGHT 1\n"
        "POINTS 2\n"
        "DATA ascii\n"
        "0 -200 0\n"
        "1 -198 0\n");
  }
  {
    QFile yaml(QDir(cloudDir.path()).filePath(QStringLiteral("map_transforms.yaml")));
    ASSERT_TRUE(yaml.open(QIODevice::WriteOnly));
    yaml.write(
        "transforms:\n"
        "  - from: \"scan\"\n"
        "    floor: 1\n"
        "    translation: [10.0, 20.0, 0.0]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n");
  }
  const auto fileHash = [](const QString& path) -> QByteArray {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
      return QByteArray();
    }
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
  };
  const QByteArray before = fileHash(pcdPath);
  ASSERT_FALSE(before.isEmpty());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);
  QString error;
  ASSERT_TRUE(page.openDirectory(mapDir.path(), &error)) << error.toStdString();
  pumpEvents(150);

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  pumpEvents(150);
  const auto yamlTransform = canvas->importedPointCloudTransform(1);
  ASSERT_TRUE(yamlTransform.enabled) << "应按同目录 map_transforms.yaml 应用偏移";
  EXPECT_NEAR(yamlTransform.dx, 10.0, 1e-6);
  EXPECT_NEAR(yamlTransform.dy, 20.0, 1e-6);

  canvas->setImportedPointCloudTransform(
      1, ant_ui::view::PointCloudDisplayTransform{true, 12.5, -3.5, 0.0, 0.25});
  ASSERT_TRUE(page.save(&error)) << error.toStdString();
  pumpEvents(100);

  EXPECT_EQ(fileHash(pcdPath), before) << "显示变换/保存不得修改 PCD 文件";
  EXPECT_TRUE(QDir(mapDir.path())
                  .entryList(QStringList{QStringLiteral("*.pcd")}, QDir::Files)
                  .isEmpty())
      << "地图目录不应出现点云文件";
}

TEST(JsonEditorPage, PointCloudTransformYamlAppliedOnImport)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  const DecimationGuard decimationGuard;

  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString pcdPath = QDir(temp.path()).filePath(QStringLiteral("floor10.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 2\n"
        "HEIGHT 1\n"
        "POINTS 2\n"
        "DATA ascii\n"
        "0 0 0\n"
        "1 2 3\n");
  }
  {
    QFile yaml(QDir(temp.path()).filePath(QStringLiteral("map_transforms.yaml")));
    ASSERT_TRUE(yaml.open(QIODevice::WriteOnly));
    yaml.write(
        "transforms:\n"
        "  - from: \"floor10\"\n"
        "    floor: 2\n"
        "    translation: [0.0, -200.0, 1.5]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n");
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(canvas, nullptr);
  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);

  QStringList statusMessages;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&statusMessages](const QString& text) { statusMessages.append(text); });

  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  pumpEvents(150);

  // 配置来自 PCD 同目录的 map_transforms.yaml：平移 (0,-200,1.5)，并归到 F2。
  const auto transform = canvas->importedPointCloudTransform(2);
  ASSERT_TRUE(transform.enabled);
  EXPECT_NEAR(transform.dx, 0.0, 1e-9);
  EXPECT_NEAR(transform.dy, -200.0, 1e-9);
  EXPECT_NEAR(transform.dz, 1.5, 1e-9);
  QPointF low;
  QPointF high;
  ASSERT_TRUE(canvas->importedPointCloudBounds(2, &low, &high));
  EXPECT_NEAR(low.x(), 0.0, 1e-4);
  EXPECT_NEAR(high.x(), 1.0, 1e-4);
  EXPECT_NEAR(low.y(), -200.0, 1e-4);
  EXPECT_NEAR(high.y(), -198.0, 1e-4);
  EXPECT_TRUE(canvas->importedPointCloudAvailableForFloor(2));
  EXPECT_FALSE(canvas->importedPointCloudAvailableForFloor(1))
      << "配置里的 floor 应把点云归到 F2，而不是导入时所在的 F1";

  auto* log = page.findChild<forklift_nav::EditorLogWidget*>();
  ASSERT_NE(log, nullptr);
  const QString logText = log->logView() != nullptr ? log->logView()->toPlainText() : QString();
  EXPECT_TRUE(logText.contains(QStringLiteral("点云偏移"))) << logText.toStdString();
  EXPECT_TRUE(logText.contains(QStringLiteral("map_transforms.yaml")))
      << logText.toStdString();

  ASSERT_FALSE(statusMessages.isEmpty());
  EXPECT_TRUE(statusMessages.last().contains(QStringLiteral("F2")))
      << statusMessages.last().toStdString();
  auto* imported = page.findChild<QLabel*>(QStringLiteral("value_cloudImported"));
  ASSERT_NE(imported, nullptr);
  EXPECT_TRUE(imported->text().contains(QStringLiteral("F2")))
      << imported->text().toStdString();
}

TEST(JsonEditorPage, PointCloudBatchImportGroupsByYamlFrom)
{
  const ScopedPointCloudDecimation decimation(QStringLiteral("1"));
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());

  const QString floor1 = QDir(temp.path()).filePath(QStringLiteral("floor1.pcd"));
  const QString floor10 = QDir(temp.path()).filePath(QStringLiteral("floor10.pcd"));
  const QString floorMinus1 = QDir(temp.path()).filePath(QStringLiteral("floor-1.pcd"));
  const QString orphan = QDir(temp.path()).filePath(QStringLiteral("orphan.pcd"));
  ASSERT_TRUE(writeTestPcd(floor1, 2));
  ASSERT_TRUE(writeTestPcd(floor10, 3));
  ASSERT_TRUE(writeTestPcd(floorMinus1, 4));
  ASSERT_TRUE(writeTestPcd(orphan, 5));

  {
    QFile yaml(QDir(temp.path()).filePath(QStringLiteral("map_transforms.yaml")));
    ASSERT_TRUE(yaml.open(QIODevice::WriteOnly));
    yaml.write(
        "transforms:\n"
        "  - from: \"floor1\"\n"
        "    floor: 1\n"
        "    translation: [0.0, 0.0, 0.0]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n"
        "  - from: \"floor10\"\n"
        "    floor: 10\n"
        "    translation: [100.0, -200.0, 1.5]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n"
        "  - from: \"floor-1\"\n"
        "    floor: -1\n"
        "    translation: [0.0, 300.0, 0.0]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n");
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(150);
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  forklift_nav::PointCloudManager::instance().setCurrentFloor(1);

  // 明确选择三份 PCD：只导入这三份（未选中的 orphan.pcd 不得自动带入）。
  QStringList errors;
  const int imported = page.importPointCloudFilesByFloor(
      QStringList{floor1, floor10, floorMinus1}, &errors);
  EXPECT_EQ(imported, 3) << "只应导入明确选中的三份点云";
  EXPECT_TRUE(errors.isEmpty()) << errors.join(QStringLiteral("\n")).toStdString();
  EXPECT_TRUE(canvas->importedPointCloudAvailableForFloor(1));
  EXPECT_TRUE(canvas->importedPointCloudAvailableForFloor(10));
  EXPECT_TRUE(canvas->importedPointCloudAvailableForFloor(-1));
  EXPECT_FALSE(canvas->importedPointCloudAvailableForFloor(2));
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), std::size_t{2})
      << "当前 F1 只应显示 floor1.pcd；orphan.pcd 没有 yaml 楼层归属，不能自动塞进 F1";

  // floor10 的平移来自 yaml，确认归层与显示偏移同时生效。
  QPointF low;
  QPointF high;
  ASSERT_TRUE(canvas->importedPointCloudBounds(10, &low, &high));
  EXPECT_NEAR(low.x(), 100.0, 1e-4);
  EXPECT_NEAR(high.x(), 102.0, 1e-4);
  EXPECT_NEAR(low.y(), -200.0, 1e-4);
  EXPECT_NEAR(high.y(), -200.0, 1e-4);
  ASSERT_TRUE(canvas->importedPointCloudBounds(-1, &low, &high));
  EXPECT_NEAR(low.y(), 300.0, 1e-4);

  // 直接选中的文件即使没有 yaml 归属也导入当前楼层；同目录未选文件仍然不能带入。
  canvas->clearImportedPointCloud();
  errors.clear();
  const int orphanImported =
      page.importPointCloudFilesByFloor(QStringList{orphan}, &errors);
  EXPECT_EQ(orphanImported, 1) << "只应导入直接选择的 orphan.pcd";
  EXPECT_TRUE(errors.isEmpty()) << errors.join(QStringLiteral("\n")).toStdString();
  EXPECT_TRUE(canvas->importedPointCloudAvailableForFloor(1));
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), std::size_t{5})
      << "只选中 orphan.pcd 时 F1 不应混入未选中的 floor1.pcd";
}

TEST(JsonEditorPage, PointCloudBatchUsesEachSelectedFilesOwnDirectoryYaml)
{
  const ScopedPointCloudDecimation decimation(QStringLiteral("1"));
  QTemporaryDir dirA;
  QTemporaryDir dirB;
  ASSERT_TRUE(dirA.isValid());
  ASSERT_TRUE(dirB.isValid());

  const QString a = QDir(dirA.path()).filePath(QStringLiteral("a.pcd"));
  const QString b = QDir(dirB.path()).filePath(QStringLiteral("b.pcd"));
  const QString unselected = QDir(dirA.path()).filePath(QStringLiteral("unselected.pcd"));
  ASSERT_TRUE(writeTestPcd(a, 2));        // (0,0) (1,0)
  ASSERT_TRUE(writeTestPcd(b, 1));        // (0,0)
  ASSERT_TRUE(writeTestPcd(unselected, 3));
  {
    QFile yaml(QDir(dirA.path()).filePath(QStringLiteral("map_transforms.yaml")));
    ASSERT_TRUE(yaml.open(QIODevice::WriteOnly));
    yaml.write(
        "transforms:\n"
        "  - from: \"a\"\n"
        "    floor: 2\n"
        "    translation: [10.0, 2.0, 0.5]\n"
        "    rotation: [0.0, 0.0, 0.7071067811865476, 0.7071067811865476]\n"
        "  - from: \"unselected\"\n"
        "    floor: 3\n"
        "    translation: [0.0, 300.0, 0.0]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n");
  }
  {
    QFile yaml(QDir(dirB.path()).filePath(QStringLiteral("map_transforms.yaml")));
    ASSERT_TRUE(yaml.open(QIODevice::WriteOnly));
    yaml.write(
        "transforms:\n"
        "  - from: \"b\"\n"
        "    floor: 2\n"
        "    translation: [0.0, 5.0, 0.0]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n");
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  forklift_nav::PointCloudManager::instance().setCurrentFloor(2);

  QStringList errors;
  const int imported = page.importPointCloudFilesByFloor(QStringList{a, b}, &errors);
  EXPECT_EQ(imported, 2) << "只应导入 a、b，unselected 不能自动被带入";
  EXPECT_TRUE(errors.isEmpty()) << errors.join(QStringLiteral("\n")).toStdString();
  EXPECT_TRUE(canvas->importedPointCloudAvailableForFloor(2));
  EXPECT_FALSE(canvas->importedPointCloudAvailableForFloor(3));
  EXPECT_FALSE(canvas->importedPointCloudAvailableForFloor(1));

  // a 的点先绕原点转 90° 再平移 (10,2)：x=10 的点变为 y=2/3；
  // b 用另一个目录的 YAML，只做 (0,5) 平移。两份都不应用对方的配置。
  QPointF low;
  QPointF high;
  ASSERT_TRUE(canvas->importedPointCloudBounds(2, &low, &high));
  EXPECT_NEAR(low.x(), 0.0, 1e-4);
  EXPECT_NEAR(high.x(), 10.0, 1e-4);
  EXPECT_NEAR(low.y(), 2.0, 1e-4);
  EXPECT_NEAR(high.y(), 5.0, 1e-4);
  EXPECT_EQ(canvas->importedPointCloudDisplayCount(), std::size_t{3});
}

TEST(JsonEditorPage, PointCloudYamlWarningsDoNotInvalidateOtherEntries)
{
  const ScopedPointCloudDecimation decimation(QStringLiteral("1"));
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString badTranslation = QDir(dir.path()).filePath(QStringLiteral("bad_translation.pcd"));
  const QString tilted = QDir(dir.path()).filePath(QStringLiteral("tilted.pcd"));
  const QString good = QDir(dir.path()).filePath(QStringLiteral("good.pcd"));
  const QString duplicate = QDir(dir.path()).filePath(QStringLiteral("duplicate.pcd"));
  ASSERT_TRUE(writeTestPcd(badTranslation, 1));
  ASSERT_TRUE(writeTestPcd(tilted, 1));
  ASSERT_TRUE(writeTestPcd(good, 2));
  ASSERT_TRUE(writeTestPcd(duplicate, 1));
  {
    QFile yaml(QDir(dir.path()).filePath(QStringLiteral("map_transforms.yaml")));
    ASSERT_TRUE(yaml.open(QIODevice::WriteOnly));
    yaml.write(
        "transforms:\n"
        "  - from: \"bad_translation\"\n"
        "    floor: 2\n"
        "    translation: [not-a-number, 2.0, 0.0]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n"
        "  - from: \"tilted\"\n"
        "    floor: 3\n"
        "    translation: [50.0, 0.0, 0.0]\n"
        "    rotation: [0.13052619222005157, 0.0, 0.0, 0.9914448613738104]\n"
        "  - from: \"good\"\n"
        "    floor: 4\n"
        "    translation: [7.0, 8.0, 0.0]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n"
        "  - from: \"duplicate\"\n"
        "    floor: 5\n"
        "    translation: [1.0, 0.0, 0.0]\n"
        "  - from: \"duplicate\"\n"
        "    floor: 6\n"
        "    translation: [2.0, 0.0, 0.0]\n");
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  forklift_nav::PointCloudManager::instance().setCurrentFloor(1);

  QStringList warnings;
  const int imported =
      page.importPointCloudFilesByFloor(QStringList{badTranslation, tilted, good, duplicate},
                                        &warnings);
  EXPECT_EQ(imported, 4) << "坏条目只回退自己的位置/楼层，不能阻断其它文件";
  const QString warningText = warnings.join(QStringLiteral("\n"));
  EXPECT_TRUE(warningText.contains(QStringLiteral("translation"))) << warningText.toStdString();
  EXPECT_TRUE(warningText.contains(QStringLiteral("roll/pitch"))) << warningText.toStdString();
  EXPECT_TRUE(warningText.contains(QStringLiteral("重复"))) << warningText.toStdString();

  // 无效平移仍保留可用 floor；按原始坐标进 F2。
  QPointF low;
  QPointF high;
  ASSERT_TRUE(canvas->importedPointCloudBounds(2, &low, &high));
  EXPECT_NEAR(low.x(), 0.0, 1e-4);
  // 倾斜旋转不应用部分 yaw 或平移，按原始坐标进 F3。
  ASSERT_TRUE(canvas->importedPointCloudBounds(3, &low, &high));
  EXPECT_NEAR(low.x(), 0.0, 1e-4);
  EXPECT_NEAR(high.x(), 0.0, 1e-4);
  // 同一条 YAML 中其它有效条目照常应用。
  ASSERT_TRUE(canvas->importedPointCloudBounds(4, &low, &high));
  EXPECT_NEAR(low.x(), 7.0, 1e-4);
  EXPECT_NEAR(high.x(), 8.0, 1e-4);
  // 重复 from 不猜第一条：禁用楼层/变换后回退当前 F1，原始 x 0..0。
  ASSERT_TRUE(canvas->importedPointCloudBounds(1, &low, &high));
  EXPECT_NEAR(low.x(), 0.0, 1e-4);
}

TEST(JsonEditorPage, PointCloudTransformYamlMalformedOrMissingMatchKeepsRaw)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  const DecimationGuard decimationGuard;

  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString pcdPath = QDir(temp.path()).filePath(QStringLiteral("scan.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 2\n"
        "HEIGHT 1\n"
        "POINTS 2\n"
        "DATA ascii\n"
        "0 0 0\n"
        "1 2 3\n");
  }
  const QString yamlPath = QDir(temp.path()).filePath(QStringLiteral("map_transforms.yaml"));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);
  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(canvas, nullptr);
  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);

  // 1) 配置损坏：不能影响导入，也不能崩。
  {
    QFile yaml(yamlPath);
    ASSERT_TRUE(yaml.open(QIODevice::WriteOnly));
    yaml.write("transforms: [unclosed\n");
  }
  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  pumpEvents(120);
  EXPECT_FALSE(canvas->importedPointCloudTransform(1).enabled);
  QPointF low;
  QPointF high;
  ASSERT_TRUE(canvas->importedPointCloudBounds(1, &low, &high));
  EXPECT_NEAR(low.x(), 0.0, 1e-4);
  EXPECT_NEAR(high.y(), 2.0, 1e-4);

  // 2) 合法配置但没有这份点云的 from：仍按原始坐标。
  {
    QFile yaml(yamlPath);
    ASSERT_TRUE(yaml.open(QIODevice::WriteOnly));
    yaml.write(
        "transforms:\n"
        "  - from: \"other\"\n"
        "    floor: 2\n"
        "    translation: [5.0, 5.0, 0.0]\n"
        "    rotation: [0.0, 0.0, 0.0, 1.0]\n");
  }
  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  pumpEvents(120);
  EXPECT_FALSE(canvas->importedPointCloudTransform(1).enabled);
  ASSERT_TRUE(canvas->importedPointCloudBounds(1, &low, &high));
  EXPECT_NEAR(low.x(), 0.0, 1e-4);
  EXPECT_NEAR(high.x(), 1.0, 1e-4);
  EXPECT_NEAR(high.y(), 2.0, 1e-4);

  auto* log = page.findChild<forklift_nav::EditorLogWidget*>();
  ASSERT_NE(log, nullptr);
  const QString logText = log->logView() != nullptr ? log->logView()->toPlainText() : QString();
  EXPECT_TRUE(logText.contains(QStringLiteral("没有与 scan.pcd 匹配")))
      << logText.toStdString();
}

TEST(JsonEditorPage, FloorSwitchRefreshesPointCloudFrameVerdict)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  const DecimationGuard decimationGuard;

  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  const QString pcdPath = QDir(temp.path()).filePath(QStringLiteral("floor1_scan.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\n"
        "VERSION 0.7\n"
        "FIELDS x y z\n"
        "SIZE 4 4 4\n"
        "TYPE F F F\n"
        "COUNT 1 1 1\n"
        "WIDTH 2\n"
        "HEIGHT 1\n"
        "POINTS 2\n"
        "DATA ascii\n"
        "0 0 0\n"
        "1 2 3\n");
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1280, 800);
  page.show();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  QString error;
  ASSERT_TRUE(editor->loadDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);

  auto* floorCombo = layoutManager->floorCombo();
  ASSERT_NE(floorCombo, nullptr);
  const int f1Index = floorCombo->findData(1);
  const int f2Index = floorCombo->findData(2);
  ASSERT_GE(f1Index, 0);
  ASSERT_GE(f2Index, 0);

  // 在 F2 导入 F1 坐标系的点云 → 告警；切到 F1 后该点云不属于本层 → 只报
  // “本层无（已导入 F2）”；再切回 F2 → 告警恢复。
  floorCombo->setCurrentIndex(f2Index);
  pumpEvents(100);
  ASSERT_TRUE(page.importPointCloudFile(pcdPath, &error)) << error.toStdString();
  pumpEvents(120);

  auto* verdict = page.findChild<QLabel*>(QStringLiteral("value_cloudVerdict"));
  auto* imported = page.findChild<QLabel*>(QStringLiteral("value_cloudImported"));
  ASSERT_NE(verdict, nullptr);
  ASSERT_NE(imported, nullptr);
  EXPECT_EQ(verdict->property("role").toString(), QStringLiteral("warn"));

  floorCombo->setCurrentIndex(f1Index);
  pumpEvents(150);
  EXPECT_NE(verdict->property("role").toString(), QStringLiteral("warn"))
      << "切到没有该点云的楼层后不该继续告警";
  EXPECT_TRUE(imported->text().contains(QStringLiteral("本层无")))
      << imported->text().toStdString();
  EXPECT_TRUE(imported->text().contains(QStringLiteral("F2")))
      << imported->text().toStdString();

  floorCombo->setCurrentIndex(f2Index);
  pumpEvents(150);
  EXPECT_EQ(verdict->property("role").toString(), QStringLiteral("warn"))
      << "切回导入楼层后告警应恢复";
  EXPECT_TRUE(verdict->text().contains(QStringLiteral("相距")))
      << verdict->text().toStdString();
}

TEST(CanvasShim, ImportedPointCloudTransformMovesDisplayOnly)
{
  const DecimationGuard decimationGuard;
  ant_ui::view::PointCloud cloud;
  cloud.points.push_back(ant_ui::view::Point3f{0.0f, 0.0f, 1.0f, 0.0f});
  cloud.points.push_back(ant_ui::view::Point3f{10.0f, 0.0f, 2.0f, 0.0f});
  cloud.points.push_back(ant_ui::view::Point3f{10.0f, 10.0f, 3.0f, 0.0f});
  cloud.points.push_back(ant_ui::view::Point3f{0.0f, 10.0f, 4.0f, 0.0f});

  forklift_nav::RvizEmbedWidget canvas;
  ant_ui::view::PointCloudDisplayTransform transform;
  transform.enabled = true;
  transform.dx = 100.0;
  transform.dy = -50.0;
  canvas.setImportedPointCloud(cloud, forklift_nav::PointCloudManager::kAllFloors, transform);

  QPointF low;
  QPointF high;
  ASSERT_TRUE(canvas.importedPointCloudBounds(
      forklift_nav::PointCloudManager::kAllFloors, &low, &high));
  EXPECT_NEAR(low.x(), 100.0, 1e-4);
  EXPECT_NEAR(high.x(), 110.0, 1e-4);
  EXPECT_NEAR(low.y(), -50.0, 1e-4);
  EXPECT_NEAR(high.y(), -40.0, 1e-4);

  ASSERT_TRUE(canvas.importedPointCloudRawBounds(
      forklift_nav::PointCloudManager::kAllFloors, &low, &high));
  EXPECT_NEAR(low.x(), 0.0, 1e-4);
  EXPECT_NEAR(high.x(), 10.0, 1e-4);
  EXPECT_NEAR(low.y(), 0.0, 1e-4);
  EXPECT_NEAR(high.y(), 10.0, 1e-4);

  const auto current = canvas.importedPointCloudTransform(
      forklift_nav::PointCloudManager::kAllFloors);
  EXPECT_TRUE(current.enabled);
  EXPECT_NEAR(current.dx, 100.0, 1e-9);
  EXPECT_NEAR(current.dy, -50.0, 1e-9);
  EXPECT_EQ(canvas.importedPointCloudDisplayCount(), std::size_t{4})
      << "显示变换不能增删点";

  canvas.setImportedPointCloudTransform(forklift_nav::PointCloudManager::kAllFloors, {});
  ASSERT_TRUE(canvas.importedPointCloudBounds(
      forklift_nav::PointCloudManager::kAllFloors, &low, &high));
  EXPECT_NEAR(low.x(), 0.0, 1e-4);
  EXPECT_NEAR(high.x(), 10.0, 1e-4);
  EXPECT_FALSE(canvas.importedPointCloudTransform(
                   forklift_nav::PointCloudManager::kAllFloors)
                   .enabled);
}

TEST(CanvasShim, PointCloudForExportUsesFullCloudAndDisplayTransform)
{
  ScopedPointCloudDecimation decimation(QStringLiteral("2"));
  ant_ui::view::PointCloud cloud;
  for (int i = 0; i < 6; ++i)
  {
    cloud.points.push_back(
        ant_ui::view::Point3f{static_cast<float>(i), 0.0f, 1.0f, 0.0f});
  }

  forklift_nav::RvizEmbedWidget canvas;
  ant_ui::view::PointCloudDisplayTransform transform;
  transform.enabled = true;
  transform.dx = 100.0;
  transform.dy = 5.0;
  canvas.setImportedPointCloud(cloud, forklift_nav::PointCloudManager::kAllFloors, transform);

  EXPECT_EQ(canvas.importedPointCloudDisplayCount(), std::size_t{3})
      << "画布显示仍按 pointcloud_decimation 抽稀";

  ant_ui::view::PointCloud snapshot;
  QString source;
  ASSERT_TRUE(canvas.pointCloudForExport(
      forklift_nav::PointCloudManager::kAllFloors, &snapshot, &source));
  EXPECT_EQ(snapshot.size(), std::size_t{6}) << "导出应使用抽稀前完整点云";
  EXPECT_TRUE(source.contains(QStringLiteral("导入")));
  ASSERT_FALSE(snapshot.points.empty());
  EXPECT_NEAR(snapshot.points.front().x, 100.0, 1e-4)
      << "导出坐标应包含 map_transforms.yaml 的仅显示平移";
  EXPECT_NEAR(snapshot.points.front().y, 5.0, 1e-4);
}

TEST(CanvasShim, ImportedPointCloudReimportResetsTransform)
{
  const DecimationGuard decimationGuard;
  ant_ui::view::PointCloud first;
  first.points.push_back(ant_ui::view::Point3f{0.0f, 0.0f, 0.0f, 0.0f});
  first.points.push_back(ant_ui::view::Point3f{10.0f, 10.0f, 0.0f, 0.0f});

  forklift_nav::RvizEmbedWidget canvas;
  ant_ui::view::PointCloudDisplayTransform transform;
  transform.enabled = true;
  transform.dx = 5.0;
  transform.dy = 7.0;
  canvas.setImportedPointCloud(first, forklift_nav::PointCloudManager::kAllFloors, transform);
  EXPECT_TRUE(canvas.importedPointCloudTransform(
                   forklift_nav::PointCloudManager::kAllFloors)
                   .enabled);

  ant_ui::view::PointCloud second;
  second.points.push_back(ant_ui::view::Point3f{0.0f, 0.0f, 0.0f, 0.0f});
  canvas.setImportedPointCloud(second);  // 重新导入默认不变换
  EXPECT_FALSE(canvas.importedPointCloudTransform(
                   forklift_nav::PointCloudManager::kAllFloors)
                   .enabled);
}

TEST(CanvasShim, ImportedPointCloudTransformFocusesDisplayedCloud)
{
  const DecimationGuard decimationGuard;
  ant_ui::view::PointCloud cloud;
  cloud.points.push_back(ant_ui::view::Point3f{1234.0f, 5678.0f, 0.0f, 0.0f});
  cloud.points.push_back(ant_ui::view::Point3f{1240.0f, 5684.0f, 0.0f, 0.0f});

  forklift_nav::RvizEmbedWidget canvas;
  canvas.resize(800, 600);
  ant_ui::view::PointCloudDisplayTransform transform;
  transform.enabled = true;
  transform.dx = -1237.0;
  transform.dy = -5681.0;
  canvas.setImportedPointCloud(cloud, forklift_nav::PointCloudManager::kAllFloors, transform);

  auto* view = canvas.mapView();
  ASSERT_NE(view, nullptr);
  EXPECT_NEAR(view->camera().center().x(), 0.0, 0.01)
      << "导入后相机应对准对齐后的显示点云";
  EXPECT_NEAR(view->camera().center().y(), 0.0, 0.01);
}

TEST(JsonEditorPage, StationAlignHelpers)
{
  using forklift_nav::jsonv2::JsonBatchNodeDirection;

  const QStringList parsed = forklift_nav::JsonEditorWidget::parseStationIdInput(
      QStringLiteral(" N001, N002，N003 N004、N005;N006\nN002 "));
  EXPECT_EQ(parsed, (QStringList{QStringLiteral("N001"), QStringLiteral("N002"),
                                 QStringLiteral("N003"), QStringLiteral("N004"),
                                 QStringLiteral("N005"), QStringLiteral("N006")}));

  constexpr double kPi = 3.14159265358979323846;
  EXPECT_NEAR(forklift_nav::station_align::lineAngleRadians(
                  0.0, JsonBatchNodeDirection::Forward, 0.0),
              0.0, 1e-12);
  EXPECT_NEAR(forklift_nav::station_align::lineAngleRadians(
                  0.0, JsonBatchNodeDirection::Backward, 0.0),
              kPi, 1e-12);
  EXPECT_NEAR(forklift_nav::station_align::lineAngleRadians(
                  0.0, JsonBatchNodeDirection::Left, 0.0),
              kPi / 2.0, 1e-12);
  EXPECT_NEAR(forklift_nav::station_align::lineAngleRadians(
                  0.0, JsonBatchNodeDirection::Right, 0.0),
              -kPi / 2.0, 1e-12);
  EXPECT_NEAR(forklift_nav::station_align::lineAngleRadians(
                  0.0, JsonBatchNodeDirection::ForwardLeft, 0.0),
              kPi / 4.0, 1e-12);
  EXPECT_NEAR(forklift_nav::station_align::lineAngleRadians(
                  0.0, JsonBatchNodeDirection::ForwardRight, 0.0),
              -kPi / 4.0, 1e-12);
  EXPECT_NEAR(forklift_nav::station_align::lineAngleRadians(
                  0.0, JsonBatchNodeDirection::BackwardLeft, 0.0),
              3.0 * kPi / 4.0, 1e-12);
  EXPECT_NEAR(forklift_nav::station_align::lineAngleRadians(
                  0.0, JsonBatchNodeDirection::BackwardRight, 0.0),
              -3.0 * kPi / 4.0, 1e-12);
  EXPECT_NEAR(forklift_nav::station_align::lineAngleRadians(
                  0.0, JsonBatchNodeDirection::CustomAngle, 30.0),
              kPi / 6.0, 1e-12);

  double x = 1.0;
  double y = 2.0;
  forklift_nav::station_align::projectPointOntoLine(x, y, 0.0, 0.0, 0.0);
  EXPECT_NEAR(x, 1.0, 1e-12);
  EXPECT_NEAR(y, 0.0, 1e-12);

  x = 1.0;
  y = 2.0;
  forklift_nav::station_align::projectPointOntoLine(x, y, 0.0, 0.0, kPi / 2.0);
  EXPECT_NEAR(x, 0.0, 1e-12);
  EXPECT_NEAR(y, 2.0, 1e-12);

  x = 1.0;
  y = 2.0;
  forklift_nav::station_align::projectPointOntoLine(x, y, 0.0, 0.0, kPi / 4.0);
  EXPECT_NEAR(x, 1.5, 1e-12);
  EXPECT_NEAR(y, 1.5, 1e-12);

  // 沿线距离与「放到指定沿线距离」纯函数：水平/垂直/斜向。
  EXPECT_NEAR(forklift_nav::station_align::alongDistance(1.0, 2.0, 0.0, 0.0, 0.0),
              1.0, 1e-12);
  EXPECT_NEAR(forklift_nav::station_align::alongDistance(1.0, 2.0, 0.0, 0.0, kPi / 2.0),
              2.0, 1e-12);
  EXPECT_NEAR(forklift_nav::station_align::alongDistance(1.0, 2.0, 0.0, 0.0, kPi / 4.0),
              3.0 / std::sqrt(2.0), 1e-12);

  x = 1.0;
  y = 2.0;
  forklift_nav::station_align::placeAtAlongDistance(x, y, 0.0, 0.0, 5.0, 0.0, false);
  EXPECT_NEAR(x, 5.0, 1e-12);
  EXPECT_NEAR(y, 0.0, 1e-12);

  x = 1.0;
  y = 2.0;
  forklift_nav::station_align::placeAtAlongDistance(x, y, 0.0, 0.0, 5.0, 0.0, true);
  EXPECT_NEAR(x, 5.0, 1e-12);
  EXPECT_NEAR(y, 2.0, 1e-12);

  x = 1.0;
  y = 2.0;
  forklift_nav::station_align::placeAtAlongDistance(
      x, y, 0.0, 0.0, 3.0, kPi / 2.0, true);
  EXPECT_NEAR(x, 1.0, 1e-12);
  EXPECT_NEAR(y, 3.0, 1e-12);

  x = 1.0;
  y = 2.0;
  forklift_nav::station_align::placeAtAlongDistance(
      x, y, 0.0, 0.0, 5.0, kPi / 4.0, false);
  EXPECT_NEAR(x, 5.0 / std::sqrt(2.0), 1e-12);
  EXPECT_NEAR(y, 5.0 / std::sqrt(2.0), 1e-12);

  x = 1.0;
  y = 2.0;
  forklift_nav::station_align::placeAtAlongDistance(
      x, y, 0.0, 0.0, 5.0, kPi / 4.0, true);
  EXPECT_NEAR(x, 3.0355339059327378, 1e-12);
  EXPECT_NEAR(y, 4.0355339059327378, 1e-12);
}

TEST(JsonEditorPage, StationAlignByInputMovesTargetsToReferenceLine)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);

  const QStringList floorIds = nodeIdsForFloor(temp.path(), 1, 4);
  ASSERT_GE(floorIds.size(), 4);
  const QString anchorId = floorIds.at(0);
  const QStringList targetIds = floorIds.mid(1, 3);
  const QJsonObject anchorBefore = editor->nodeRecord(anchorId);
  ASSERT_FALSE(anchorBefore.isEmpty());
  const double anchorYaw = nodeYawRadians(anchorBefore);

  QHash<QString, QJsonObject> before;
  for (const QString& id : targetIds)
  {
    before.insert(id, editor->nodeRecord(id));
  }

  const QString input = QStringLiteral("%1, %2，%3")
                            .arg(targetIds.at(0), targetIds.at(1), targetIds.at(2));
  ASSERT_TRUE(editor->alignStationsByInput(
      anchorId, input, forklift_nav::jsonv2::JsonBatchNodeDirection::Left, 0.0, &error))
      << error.toStdString();
  pumpEvents(50);

  const QJsonObject anchorAfter = editor->nodeRecord(anchorId);
  const double anchorX = anchorAfter.value(QStringLiteral("position"))
                             .toObject()
                             .value(QStringLiteral("x"))
                             .toDouble();
  const double anchorY = anchorAfter.value(QStringLiteral("position"))
                             .toObject()
                             .value(QStringLiteral("y"))
                             .toDouble();
  EXPECT_NEAR(anchorX,
              anchorBefore.value(QStringLiteral("position"))
                  .toObject()
                  .value(QStringLiteral("x"))
                  .toDouble(),
              1e-9);
  EXPECT_NEAR(anchorY,
              anchorBefore.value(QStringLiteral("position"))
                  .toObject()
                  .value(QStringLiteral("y"))
                  .toDouble(),
              1e-9);

  const double lineAngle = anchorYaw + M_PI / 2.0;
  const double ux = std::cos(lineAngle);
  const double uy = std::sin(lineAngle);
  bool moved = false;
  for (const QString& id : targetIds)
  {
    const QJsonObject afterRecord = editor->nodeRecord(id);
    const QJsonObject beforeRecord = before.value(id);
    const QJsonObject afterPosition = afterRecord.value(QStringLiteral("position")).toObject();
    const QJsonObject beforePosition = beforeRecord.value(QStringLiteral("position")).toObject();
    const double x = afterPosition.value(QStringLiteral("x")).toDouble();
    const double y = afterPosition.value(QStringLiteral("y")).toDouble();
    const double z = afterPosition.value(QStringLiteral("z")).toDouble();
    EXPECT_NEAR(z, beforePosition.value(QStringLiteral("z")).toDouble(), 1e-9)
        << id.toStdString();
    EXPECT_EQ(afterRecord.value(QStringLiteral("floor")).toInt(1),
              beforeRecord.value(QStringLiteral("floor")).toInt(1))
        << id.toStdString();

    const double dx = x - anchorX;
    const double dy = y - anchorY;
    EXPECT_NEAR(-uy * dx + ux * dy, 0.0, 1e-6)
        << "目标站点应落在基准方向的直线上：" << id.toStdString();
    const double beforeDx = beforePosition.value(QStringLiteral("x")).toDouble() - anchorX;
    const double beforeDy = beforePosition.value(QStringLiteral("y")).toDouble() - anchorY;
    EXPECT_NEAR(ux * dx + uy * dy, ux * beforeDx + uy * beforeDy, 1e-6)
        << "沿线距离应保持不变：" << id.toStdString();
    if (std::abs(dx - beforeDx) > 1e-9 || std::abs(dy - beforeDy) > 1e-9)
    {
      moved = true;
    }
  }
  EXPECT_TRUE(moved);
  EXPECT_TRUE(page.isDirty());

  // 已在该线上时不再产生实际位移：返回 false 且不改文档。
  error.clear();
  EXPECT_FALSE(editor->alignStations(
      anchorId, targetIds, forklift_nav::jsonv2::JsonBatchNodeDirection::Left, 0.0, &error));
  EXPECT_FALSE(error.isEmpty());

  // 非法输入：未知站点、跨楼层、空目标。
  error.clear();
  EXPECT_FALSE(editor->alignStations(
      QStringLiteral("NO_SUCH_NODE"), targetIds,
      forklift_nav::jsonv2::JsonBatchNodeDirection::Forward, 0.0, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("不存在"))) << error.toStdString();

  const QStringList floor2Ids = nodeIdsForFloor(temp.path(), 2, 1);
  ASSERT_FALSE(floor2Ids.isEmpty());
  error.clear();
  EXPECT_FALSE(editor->alignStations(
      anchorId, QStringList{floor2Ids.front()},
      forklift_nav::jsonv2::JsonBatchNodeDirection::Forward, 0.0, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("同一楼层"))) << error.toStdString();

  error.clear();
  EXPECT_FALSE(editor->alignStations(
      anchorId, QStringList(), forklift_nav::jsonv2::JsonBatchNodeDirection::Forward, 0.0,
      &error));
  EXPECT_FALSE(error.isEmpty());
}

TEST(JsonEditorPage, StationAlignSpacingSortsByDistanceThenAzimuth)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  const QStringList ids = nodeIdsForFloor(temp.path(), 1, 5);
  ASSERT_GE(ids.size(), 5);
  const QString anchorId = ids.at(0);
  const QString target1 = ids.at(1);
  const QString target2 = ids.at(2);
  const QString target3 = ids.at(3);
  const QString target4 = ids.at(4);
  const QJsonObject anchorBefore = editor->nodeRecord(anchorId);
  ASSERT_FALSE(anchorBefore.isEmpty());
  const QPointF anchor = nodePosition(anchorBefore);
  using forklift_nav::jsonv2::JsonBatchNodeDirection;

  QString setError;
  const auto setPosition = [&](const QString& id, double x, double y) {
    setError.clear();
    return setNodePosition(editor, id, x, y, &setError);
  };

  // 第一阶段：距离 2/3/4 三个目标，输入顺序故意反转；应按近到远排成 1/2/3。
  ASSERT_TRUE(setPosition(target1, anchor.x() + 2.0, anchor.y())) << setError.toStdString();
  ASSERT_TRUE(setPosition(target2, anchor.x(), anchor.y() + 3.0)) << setError.toStdString();
  ASSERT_TRUE(setPosition(target3, anchor.x() - 4.0, anchor.y())) << setError.toStdString();
  const QJsonObject target1Before = editor->nodeRecord(target1);
  const QJsonObject target2Before = editor->nodeRecord(target2);
  const QJsonObject target3Before = editor->nodeRecord(target3);
  error.clear();
  ASSERT_TRUE(editor->alignStations(
      anchorId, QStringList{target3, target2, target1},
      JsonBatchNodeDirection::Right, 123.0, &error, /*alignEnabled=*/false,
      /*uniformSpacing=*/true, /*intervalMeters=*/1.5))
      << error.toStdString();
  EXPECT_EQ(editor->nodeRecord(anchorId), anchorBefore);
  EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).x(), anchor.x() + 1.5, 1e-6)
      << "最近目标应排在第 1 个间隔";
  EXPECT_NEAR(nodePosition(editor->nodeRecord(target2)).x(), anchor.x() + 3.0, 1e-6)
      << "次近目标应排在第 2 个间隔";
  EXPECT_NEAR(nodePosition(editor->nodeRecord(target3)).x(), anchor.x() + 4.5, 1e-6)
      << "最远目标应排在第 3 个间隔";
  for (const QString& id : {target1, target2, target3})
  {
    EXPECT_NEAR(nodePosition(editor->nodeRecord(id)).y(), anchor.y(), 1e-6)
        << "统一间隔应排在最近目标实际方向上：" << id.toStdString();
  }
  EXPECT_NEAR(nodeZ(editor->nodeRecord(target1)), nodeZ(target1Before), 1e-9);
  EXPECT_NEAR(nodeZ(editor->nodeRecord(target2)), nodeZ(target2Before), 1e-9);
  EXPECT_NEAR(nodeZ(editor->nodeRecord(target3)), nodeZ(target3Before), 1e-9);

  // 第二阶段：四个目标等距（5 m），应按地图方位角 0/90/180/270 排序；
  // 输入再反转一次，结果仍按几何顺序落在 +X 的 1/2/3/4 个间隔。
  ASSERT_TRUE(setPosition(target1, anchor.x() + 5.0, anchor.y())) << setError.toStdString();
  ASSERT_TRUE(setPosition(target2, anchor.x(), anchor.y() + 5.0)) << setError.toStdString();
  ASSERT_TRUE(setPosition(target3, anchor.x() - 5.0, anchor.y())) << setError.toStdString();
  ASSERT_TRUE(setPosition(target4, anchor.x(), anchor.y() - 5.0)) << setError.toStdString();
  error.clear();
  ASSERT_TRUE(editor->alignStations(
      anchorId, QStringList{target3, target4, target2, target1},
      JsonBatchNodeDirection::Forward, 0.0, &error, /*alignEnabled=*/false,
      /*uniformSpacing=*/true, /*intervalMeters=*/2.0))
      << error.toStdString();
  EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).x(), anchor.x() + 2.0, 1e-6);
  EXPECT_NEAR(nodePosition(editor->nodeRecord(target2)).x(), anchor.x() + 4.0, 1e-6);
  EXPECT_NEAR(nodePosition(editor->nodeRecord(target3)).x(), anchor.x() + 6.0, 1e-6);
  EXPECT_NEAR(nodePosition(editor->nodeRecord(target4)).x(), anchor.x() + 8.0, 1e-6);
  for (const QString& id : {target1, target2, target3, target4})
  {
    EXPECT_NEAR(nodePosition(editor->nodeRecord(id)).y(), anchor.y(), 1e-6)
        << "等距目标应沿最近目标方向统一排布：" << id.toStdString();
  }
}

TEST(JsonEditorPage, StationAlignSpacingValidationAndMutualExclusion)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  const QStringList ids = nodeIdsForFloor(temp.path(), 1, 3);
  ASSERT_GE(ids.size(), 3);
  const QString anchorId = ids.at(0);
  const QString target1 = ids.at(1);
  const QString target2 = ids.at(2);
  const QPointF anchor = nodePosition(editor->nodeRecord(anchorId));
  using forklift_nav::jsonv2::JsonBatchNodeDirection;

  QString setError;
  ASSERT_TRUE(setNodePosition(editor, target1, anchor.x() + 2.0, anchor.y(), &setError))
      << setError.toStdString();
  ASSERT_TRUE(setNodePosition(editor, target2, anchor.x(), anchor.y() + 3.0, &setError))
      << setError.toStdString();
  const QJsonObject target1Before = editor->nodeRecord(target1);
  const QJsonObject target2Before = editor->nodeRecord(target2);

  // 互斥：两项同时开启时明确返回「只允许一次操作」，且不改文档。
  error.clear();
  EXPECT_FALSE(editor->alignStations(
      anchorId, QStringList{target1, target2}, JsonBatchNodeDirection::Forward, 0.0, &error,
      /*alignEnabled=*/true, /*uniformSpacing=*/true, /*intervalMeters=*/2.0));
  EXPECT_EQ(error, QStringLiteral("只允许一次操作"));
  EXPECT_EQ(editor->nodeRecord(target1), target1Before);
  EXPECT_EQ(editor->nodeRecord(target2), target2Before);

  error.clear();
  EXPECT_FALSE(editor->alignStations(
      anchorId, QStringList{target1, target2}, JsonBatchNodeDirection::Forward, 0.0, &error,
      /*alignEnabled=*/false, /*uniformSpacing=*/false, /*intervalMeters=*/0.0));
  EXPECT_TRUE(error.contains(QStringLiteral("至少需要开启一项"))) << error.toStdString();

  error.clear();
  EXPECT_FALSE(editor->alignStations(
      anchorId, QStringList{target1, target2}, JsonBatchNodeDirection::Forward, 0.0, &error,
      /*alignEnabled=*/false, /*uniformSpacing=*/true, /*intervalMeters=*/0.0));
  EXPECT_TRUE(error.contains(QStringLiteral("有限正数"))) << error.toStdString();

  error.clear();
  EXPECT_FALSE(editor->alignStations(
      anchorId, QStringList{target1, target2}, JsonBatchNodeDirection::Forward, 0.0, &error,
      /*alignEnabled=*/false, /*uniformSpacing=*/true, /*intervalMeters=*/-1.0));
  EXPECT_TRUE(error.contains(QStringLiteral("有限正数"))) << error.toStdString();

  // 统一间隔目标不得与基准点重合。
  ASSERT_TRUE(setNodePosition(editor, target1, anchor.x(), anchor.y(), &setError))
      << setError.toStdString();
  error.clear();
  EXPECT_FALSE(editor->alignStations(
      anchorId, QStringList{target1, target2}, JsonBatchNodeDirection::Forward, 0.0, &error,
      /*alignEnabled=*/false, /*uniformSpacing=*/true, /*intervalMeters=*/2.0));
  EXPECT_TRUE(error.contains(QStringLiteral("重合"))) << error.toStdString();
  EXPECT_EQ(editor->nodeRecord(target2), target2Before);

  // 对齐模式下的自定义角度无效仍应校验。
  error.clear();
  EXPECT_FALSE(editor->alignStations(
      anchorId, QStringList{target1, target2}, JsonBatchNodeDirection::CustomAngle,
      std::numeric_limits<double>::quiet_NaN(), &error, /*alignEnabled=*/true,
      /*uniformSpacing=*/false, /*intervalMeters=*/0.0));
  EXPECT_TRUE(error.contains(QStringLiteral("自定义角度"))) << error.toStdString();
}

TEST(JsonEditorPage, StationAlignDialogMutualExclusionAndPreviews)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* action = page.findChild<QAction*>(QStringLiteral("alignStationsAction"));
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(action, nullptr);
  const QStringList ids = nodeIdsForFloor(temp.path(), 1, 4);
  ASSERT_GE(ids.size(), 4);
  const QString anchorId = ids.at(0);
  const QString target1 = ids.at(1);
  const QString target2 = ids.at(2);
  const QString target3 = ids.at(3);
  const QPointF anchor = nodePosition(editor->nodeRecord(anchorId));
  const double anchorYaw = nodeYawRadians(editor->nodeRecord(anchorId));

  QString setError;
  ASSERT_TRUE(setNodePosition(editor, target1, anchor.x() + 2.0, anchor.y() + 2.0,
                              &setError))
      << setError.toStdString();
  ASSERT_TRUE(setNodePosition(editor, target2, anchor.x() + 8.0, anchor.y() + 2.0,
                              &setError))
      << setError.toStdString();
  ASSERT_TRUE(setNodePosition(editor, target3, anchor.x() + 14.0, anchor.y() + 2.0,
                              &setError))
      << setError.toStdString();
  editor->selectNodes(QStringList{anchorId, target3, target2, target1});
  pumpEvents(30);

  bool passed = false;
  QTimer poller;
  QObject::connect(&poller, &QTimer::timeout, [&]() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (dialog == nullptr || dialog->objectName() != QStringLiteral("stationAlignDialog"))
    {
      return;
    }
    poller.stop();
    auto* enable = dialog->findChild<QCheckBox*>(QStringLiteral("stationAlignEnableCheck"));
    auto* spacing = dialog->findChild<QCheckBox*>(QStringLiteral("stationAlignSpacingCheck"));
    auto* spacingEdit =
        dialog->findChild<QDoubleSpinBox*>(QStringLiteral("stationAlignSpacingEdit"));
    auto* alignPreview =
        dialog->findChild<QCheckBox*>(QStringLiteral("stationAlignPreviewCheck"));
    auto* spacingPreview = dialog->findChild<QCheckBox*>(
        QStringLiteral("stationAlignSpacingPreviewCheck"));
    auto* direction =
        dialog->findChild<QComboBox*>(QStringLiteral("stationAlignDirectionCombo"));
    auto* validation =
        dialog->findChild<QLabel*>(QStringLiteral("stationAlignValidationLabel"));
    auto* apply = dialog->findChild<QPushButton*>(QStringLiteral("stationAlignApplyButton"));
    if (enable == nullptr || spacing == nullptr || spacingEdit == nullptr ||
        alignPreview == nullptr || spacingPreview == nullptr || direction == nullptr ||
        validation == nullptr || apply == nullptr)
    {
      ADD_FAILURE() << "互斥/预览弹窗控件缺失";
      dialog->reject();
      return;
    }

    // 对齐预览：启用对齐后选左侧，目标投影到过基准点的左侧参考线；关掉预览回原位。
    enable->setChecked(true);
    alignPreview->setChecked(true);
    using forklift_nav::jsonv2::JsonBatchNodeDirection;
    const int leftIndex = direction->findData(static_cast<int>(JsonBatchNodeDirection::Left));
    if (leftIndex < 0)
    {
      ADD_FAILURE() << "方向下拉缺少左侧";
      dialog->reject();
      return;
    }
    direction->setCurrentIndex(leftIndex);
    const double lineAngle = forklift_nav::station_align::lineAngleRadians(
        anchorYaw, JsonBatchNodeDirection::Left, 0.0);
    const auto perpendicularDistance = [&](const QPointF& position) {
      const double dx = position.x() - anchor.x();
      const double dy = position.y() - anchor.y();
      return -std::sin(lineAngle) * dx + std::cos(lineAngle) * dy;
    };
    EXPECT_NEAR(perpendicularDistance(nodePosition(editor->nodeRecord(target1))), 0.0,
                1e-6)
        << "默认应预览对齐结果";
    alignPreview->setChecked(false);
    EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).x(), anchor.x() + 2.0, 1e-6)
        << "关闭对齐预览应恢复原位";
    EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).y(), anchor.y() + 2.0, 1e-6);
    alignPreview->setChecked(true);

    // 两项同时勾选：校验提示「只允许一次操作」，应用按钮仍可点击；
    // 点击后再次提示并阻止提交。
    spacing->setChecked(true);
    EXPECT_TRUE(validation->text().contains(QStringLiteral("只允许一次操作")))
        << validation->text().toStdString();
    EXPECT_TRUE(apply->isEnabled()) << "互斥状态仍应可点击应用以得到明确提示";
    EXPECT_FALSE(alignPreview->isEnabled());
    EXPECT_FALSE(spacingPreview->isEnabled());
    EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).y(), anchor.y() + 2.0, 1e-6)
        << "互斥状态不应产生预览";

    apply->click();
    EXPECT_EQ(validation->text(), QStringLiteral("只允许一次操作"));
    EXPECT_TRUE(dialog->isVisible()) << "阻止提交后弹窗应保持打开";
    EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).y(), anchor.y() + 2.0, 1e-6)
        << "阻止提交后不应移动站点";

    // 只启用统一间隔：方向下拉仍可见但不再参与间隔方向；间隔方向取基准到最近目标（+45°）。
    enable->setChecked(false);
    EXPECT_TRUE(direction->isEnabled()) << "方向下拉始终可用";
    EXPECT_TRUE(spacingEdit->isEnabled());
    EXPECT_FALSE(alignPreview->isEnabled());
    EXPECT_TRUE(spacingPreview->isEnabled());
    EXPECT_FALSE(spacingPreview->isChecked());
    spacingPreview->setChecked(true);
    const double diagonal = 2.0 / std::sqrt(2.0);
    EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).x(), anchor.x() + diagonal,
                1e-6)
        << "最近目标应沿实际 +45° 方向排到第 1 个间隔";
    EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).y(), anchor.y() + diagonal,
                1e-6);

    spacingPreview->setChecked(false);
    EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).x(), anchor.x() + 2.0, 1e-6)
        << "关闭间隔预览应恢复原位";
    spacingPreview->setChecked(true);
    EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).x(), anchor.x() + diagonal,
                1e-6);

    passed = true;
    dialog->reject();
  });
  poller.start(10);
  action->trigger();
  poller.stop();

  EXPECT_TRUE(passed);
  EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).x(), anchor.x() + 2.0, 1e-6)
      << "取消后应恢复打开弹窗时的位置";
  EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).y(), anchor.y() + 2.0, 1e-6);
}

TEST(JsonEditorPage, StationAlignDialogMode2AndApply)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  auto* action = page.findChild<QAction*>(QStringLiteral("alignStationsAction"));
  ASSERT_NE(editor, nullptr);
  ASSERT_NE(action, nullptr);
  const QStringList ids = nodeIdsForFloor(temp.path(), 1, 3);
  ASSERT_GE(ids.size(), 3);
  const QString anchorId = ids.at(0);
  const QString target1 = ids.at(1);
  const QString target2 = ids.at(2);
  const QJsonObject anchorBefore = editor->nodeRecord(anchorId);
  ASSERT_FALSE(anchorBefore.isEmpty());
  const QPointF anchor = nodePosition(anchorBefore);
  const double anchorYaw = nodeYawRadians(anchorBefore);
  using forklift_nav::jsonv2::JsonBatchNodeDirection;
  const double leftLineAngle = forklift_nav::station_align::lineAngleRadians(
      anchorYaw, JsonBatchNodeDirection::Left, 0.0);
  const auto perpendicularToLeftLine = [&](const QPointF& position) {
    const double dx = position.x() - anchor.x();
    const double dy = position.y() - anchor.y();
    return -std::sin(leftLineAngle) * dx + std::cos(leftLineAngle) * dy;
  };
  editor->selectNodes(QStringList{anchorId, target1, target2});
  pumpEvents(30);
  ASSERT_TRUE(action->isEnabled());
  EXPECT_FALSE(page.isDirty());

  QHash<QString, QJsonObject> before;
  for (const QString& id : ids)
  {
    before.insert(id, editor->nodeRecord(id));
  }

  // 第一次：默认值/模式2 预填，取消后完全还原且不标脏。
  bool sawDialog = false;
  bool prefillChecked = false;
  QTimer cancelPoller;
  QObject::connect(&cancelPoller, &QTimer::timeout, [&]() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (dialog == nullptr || dialog->objectName() != QStringLiteral("stationAlignDialog"))
    {
      return;
    }
    cancelPoller.stop();
    sawDialog = true;
    auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("stationAlignModeTabs"));
    auto* reference =
        dialog->findChild<QLineEdit*>(QStringLiteral("stationAlignReferenceEdit"));
    auto* targets =
        dialog->findChild<QLineEdit*>(QStringLiteral("stationAlignTargetsEdit"));
    auto* enable = dialog->findChild<QCheckBox*>(QStringLiteral("stationAlignEnableCheck"));
    auto* spacing = dialog->findChild<QCheckBox*>(QStringLiteral("stationAlignSpacingCheck"));
    auto* spacingEdit =
        dialog->findChild<QDoubleSpinBox*>(QStringLiteral("stationAlignSpacingEdit"));
    auto* alignPreview =
        dialog->findChild<QCheckBox*>(QStringLiteral("stationAlignPreviewCheck"));
    auto* spacingPreview = dialog->findChild<QCheckBox*>(
        QStringLiteral("stationAlignSpacingPreviewCheck"));
    auto* direction =
        dialog->findChild<QComboBox*>(QStringLiteral("stationAlignDirectionCombo"));
    if (tabs == nullptr || reference == nullptr || targets == nullptr || enable == nullptr ||
        spacing == nullptr || spacingEdit == nullptr || alignPreview == nullptr ||
        spacingPreview == nullptr || direction == nullptr)
    {
      ADD_FAILURE() << "站点对齐弹窗基础控件缺失";
      dialog->reject();
      return;
    }
    EXPECT_FALSE(enable->isChecked()) << "启用对齐默认不勾选";
    EXPECT_FALSE(spacing->isChecked()) << "统一间隔默认关闭";
    EXPECT_TRUE(direction->isEnabled()) << "方向下拉始终可用";
    EXPECT_FALSE(spacingEdit->isEnabled());
    EXPECT_FALSE(alignPreview->isChecked());
    EXPECT_FALSE(alignPreview->isEnabled()) << "未启用对齐时对齐预览禁用";
    EXPECT_FALSE(spacingPreview->isChecked());
    EXPECT_FALSE(spacingPreview->isEnabled());

    // 模式2 首次切过去用当前选区预填（第一个为基准，其余为目标）。
    tabs->setCurrentIndex(1);
    EXPECT_EQ(reference->text(), anchorId);
    EXPECT_EQ(targets->text(), QStringLiteral("%1, %2").arg(target1, target2));
    prefillChecked = reference->text() == anchorId &&
                    targets->text() == QStringLiteral("%1, %2").arg(target1, target2);
    dialog->reject();
  });
  cancelPoller.start(10);
  action->trigger();
  cancelPoller.stop();
  EXPECT_TRUE(sawDialog);
  EXPECT_TRUE(prefillChecked);
  EXPECT_FALSE(page.isDirty()) << "取消预览不应标脏";
  for (const QString& id : ids)
  {
    EXPECT_EQ(editor->nodeRecord(id), before.value(id))
        << "取消后位置应完全还原：" << id.toStdString();
  }

  // 第二次：把目标摆到左侧参考线外，选左侧对齐后应全部落到该线上。
  QString setError;
  ASSERT_TRUE(setNodePosition(editor, target1, anchor.x() + 3.0, anchor.y() + 5.0,
                              &setError))
      << setError.toStdString();
  ASSERT_TRUE(setNodePosition(editor, target2, anchor.x() + 6.0, anchor.y() - 4.0,
                              &setError))
      << setError.toStdString();
  bool applied = false;
  QTimer applyPoller;
  QObject::connect(&applyPoller, &QTimer::timeout, [&]() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (dialog == nullptr || dialog->objectName() != QStringLiteral("stationAlignDialog"))
    {
      return;
    }
    applyPoller.stop();
    auto* direction =
        dialog->findChild<QComboBox*>(QStringLiteral("stationAlignDirectionCombo"));
    auto* enable = dialog->findChild<QCheckBox*>(QStringLiteral("stationAlignEnableCheck"));
    auto* apply = dialog->findChild<QPushButton*>(QStringLiteral("stationAlignApplyButton"));
    if (direction == nullptr || enable == nullptr || apply == nullptr)
    {
      ADD_FAILURE() << "对齐应用控件缺失";
      dialog->reject();
      return;
    }
    enable->setChecked(true);
    const int leftIndex = direction->findData(static_cast<int>(JsonBatchNodeDirection::Left));
    if (leftIndex < 0)
    {
      ADD_FAILURE() << "方向下拉缺少左侧";
      dialog->reject();
      return;
    }
    direction->setCurrentIndex(leftIndex);
    EXPECT_TRUE(apply->isEnabled());
    apply->click();
    applied = true;
  });
  applyPoller.start(10);
  action->trigger();
  applyPoller.stop();
  EXPECT_TRUE(applied);
  EXPECT_TRUE(page.isDirty());
  EXPECT_EQ(editor->nodeRecord(anchorId), anchorBefore);
  for (const QString& id : {target1, target2})
  {
    EXPECT_NEAR(perpendicularToLeftLine(nodePosition(editor->nodeRecord(id))), 0.0, 1e-6)
        << "左侧对齐后应落在左侧参考线上：" << id.toStdString();
  }

  // 第三次：模式2 输入（中文/英文逗号混合），效果与模式1一致。
  ASSERT_TRUE(setNodePosition(editor, target1, anchor.x() + 4.0, anchor.y() + 3.0,
                              &setError))
      << setError.toStdString();
  ASSERT_TRUE(setNodePosition(editor, target2, anchor.x() + 9.0, anchor.y() - 2.0,
                              &setError))
      << setError.toStdString();
  bool mode2Applied = false;
  QTimer mode2Poller;
  QObject::connect(&mode2Poller, &QTimer::timeout, [&]() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (dialog == nullptr || dialog->objectName() != QStringLiteral("stationAlignDialog"))
    {
      return;
    }
    mode2Poller.stop();
    auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("stationAlignModeTabs"));
    auto* reference =
        dialog->findChild<QLineEdit*>(QStringLiteral("stationAlignReferenceEdit"));
    auto* targets =
        dialog->findChild<QLineEdit*>(QStringLiteral("stationAlignTargetsEdit"));
    auto* direction =
        dialog->findChild<QComboBox*>(QStringLiteral("stationAlignDirectionCombo"));
    auto* enable = dialog->findChild<QCheckBox*>(QStringLiteral("stationAlignEnableCheck"));
    auto* apply = dialog->findChild<QPushButton*>(QStringLiteral("stationAlignApplyButton"));
    if (tabs == nullptr || reference == nullptr || targets == nullptr ||
        direction == nullptr || enable == nullptr || apply == nullptr)
    {
      ADD_FAILURE() << "模式2 控件缺失";
      dialog->reject();
      return;
    }
    enable->setChecked(true);
    tabs->setCurrentIndex(1);
    reference->setText(anchorId);
    targets->setText(QStringLiteral("%1，%2").arg(target1, target2));
    const int leftIndex = direction->findData(static_cast<int>(JsonBatchNodeDirection::Left));
    if (leftIndex < 0)
    {
      ADD_FAILURE() << "方向下拉缺少左侧";
      dialog->reject();
      return;
    }
    direction->setCurrentIndex(leftIndex);
    EXPECT_TRUE(apply->isEnabled());
    apply->click();
    mode2Applied = true;
  });
  mode2Poller.start(10);
  action->trigger();
  mode2Poller.stop();
  EXPECT_TRUE(mode2Applied);
  EXPECT_TRUE(page.isDirty());
  EXPECT_EQ(editor->nodeRecord(anchorId), anchorBefore);
  for (const QString& id : {target1, target2})
  {
    EXPECT_NEAR(perpendicularToLeftLine(nodePosition(editor->nodeRecord(id))), 0.0, 1e-6)
        << "模式2 左侧对齐后应落在参考线上：" << id.toStdString();
  }

  // 一次撤销应完整还原本次对齐（提交只写一条撤销记录）。
  auto* workspace = page.findChild<forklift_nav::jsonv2::JsonMapWorkspace*>();
  ASSERT_NE(workspace, nullptr);
  ASSERT_TRUE(workspace->undoStack()->canUndo());
  workspace->undoStack()->undo();
  pumpEvents(30);
  EXPECT_EQ(editor->nodeRecord(anchorId), anchorBefore);
  EXPECT_NEAR(nodePosition(editor->nodeRecord(target1)).y(), anchor.y() + 3.0, 1e-6);
  EXPECT_NEAR(nodePosition(editor->nodeRecord(target2)).y(), anchor.y() - 2.0, 1e-6);
}

TEST(JsonEditorPage, EraserActionBrushMenuAndAvailability)
{
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);

  auto* action = page.findChild<QAction*>(QStringLiteral("erasePointsAction"));
  auto* button = sidebarButton(&page, QStringLiteral("erasePointsAction"));
  ASSERT_NE(action, nullptr);
  ASSERT_NE(button, nullptr);
  EXPECT_TRUE(action->isCheckable());
  EXPECT_FALSE(action->isEnabled()) << "没有点图时橡皮擦应禁用";
  EXPECT_EQ(button->popupMode(), QToolButton::MenuButtonPopup);
  ASSERT_NE(action->menu(), nullptr);
  auto* small = action->menu()->findChild<QAction*>(QStringLiteral("eraserSizeSmallAction"));
  auto* medium = action->menu()->findChild<QAction*>(QStringLiteral("eraserSizeMediumAction"));
  auto* large = action->menu()->findChild<QAction*>(QStringLiteral("eraserSizeLargeAction"));
  auto* undo = action->menu()->findChild<QAction*>(QStringLiteral("eraserUndoAction"));
  auto* exit = action->menu()->findChild<QAction*>(QStringLiteral("eraserExitAction"));
  ASSERT_NE(small, nullptr);
  ASSERT_NE(medium, nullptr);
  ASSERT_NE(large, nullptr);
  ASSERT_NE(undo, nullptr);
  ASSERT_NE(exit, nullptr);
  EXPECT_FALSE(small->isChecked());
  EXPECT_TRUE(medium->isChecked()) << "默认中档 12 px";
  EXPECT_FALSE(large->isChecked());
  EXPECT_FALSE(undo->isEnabled());
  EXPECT_FALSE(exit->isEnabled());
  large->trigger();
  pumpEvents(20);
  EXPECT_TRUE(large->isChecked());
  EXPECT_FALSE(medium->isChecked());

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  forklift_nav::PointCloudManager::instance().setCurrentFloor(0);
  canvas->setImportedPointCloud(floorTestCloud(4, 0.0f), 0);
  canvas->setPointCloudDisplayMode(forklift_nav::PointCloudDisplayMode::Imported, true);

  ant_ui::view::MapImageLayer layer;
  layer.id = ant_ui::view::nextMapImageLayerId();
  layer.revision = 1;
  layer.worldRect = QRectF(-10.0, -10.0, 20.0, 20.0);
  QImage image(64, 64, QImage::Format_RGBA8888);
  image.fill(0);
  for (int y = 8; y < 56; ++y)
  {
    unsigned char* line = image.scanLine(y);
    for (int x = 8; x < 56; ++x)
    {
      unsigned char* pixel = line + x * 4;
      pixel[0] = pixel[1] = pixel[2] = pixel[3] = 255;
    }
  }
  layer.image = image;
  canvas->setImportedPointCloudImage(0, layer);
  pumpEvents(50);
  EXPECT_TRUE(action->isEnabled()) << "有点图后橡皮擦应可用";

  auto* combo = page.findChild<QComboBox*>(QStringLiteral("pointCloudSource"));
  ASSERT_NE(combo, nullptr);
  const int hiddenIndex = combo->findData(QStringLiteral("hidden"));
  ASSERT_GE(hiddenIndex, 0);
  combo->setCurrentIndex(hiddenIndex);
  pumpEvents(50);
  EXPECT_FALSE(action->isEnabled()) << "点云来源隐藏时不可擦除";
  EXPECT_FALSE(action->isChecked());

  const int importedIndex = combo->findData(QStringLiteral("imported"));
  ASSERT_GE(importedIndex, 0);
  combo->setCurrentIndex(importedIndex);
  pumpEvents(50);
  EXPECT_TRUE(action->isEnabled());
}

TEST(JsonEditorPage, EraserDragErasesAndUndoRestores)
{
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);

  auto* action = page.findChild<QAction*>(QStringLiteral("erasePointsAction"));
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(action, nullptr);
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(view, nullptr);
  ASSERT_NE(editor, nullptr);

  auto* large = action->menu()->findChild<QAction*>(QStringLiteral("eraserSizeLargeAction"));
  ASSERT_NE(large, nullptr);
  large->trigger();

  forklift_nav::PointCloudManager::instance().setCurrentFloor(0);
  canvas->setImportedPointCloud(floorTestCloud(4, 0.0f), 0);
  canvas->setPointCloudDisplayMode(forklift_nav::PointCloudDisplayMode::Imported, true);

  ant_ui::view::MapImageLayer layer;
  layer.id = ant_ui::view::nextMapImageLayerId();
  layer.revision = 1;
  layer.worldRect = QRectF(-10.0, -10.0, 20.0, 20.0);
  QImage image(64, 64, QImage::Format_RGBA8888);
  image.fill(0);
  for (int y = 0; y < image.height(); ++y)
  {
    unsigned char* line = image.scanLine(y);
    for (int x = 0; x < image.width(); ++x)
    {
      unsigned char* pixel = line + x * 4;
      pixel[0] = pixel[1] = pixel[2] = pixel[3] = 255;
    }
  }
  layer.image = image;
  canvas->setImportedPointCloudImage(0, layer);
  view->focusOnRegion(-10.0, -10.0, 10.0, 10.0);
  pumpEvents(80);

  const auto countOpaque = [](const QImage& source) {
    int count = 0;
    for (int y = 0; y < source.height(); ++y)
    {
      const unsigned char* line = source.constScanLine(y);
      for (int x = 0; x < source.width(); ++x)
      {
        if (line[x * 4 + 3] != 0)
        {
          ++count;
        }
      }
    }
    return count;
  };

  const auto beforeImages = canvas->importedPointCloudImages(0);
  ASSERT_EQ(beforeImages.size(), 1);
  const int beforeOpaque = countOpaque(beforeImages.at(0).image);
  const quint64 beforeRevision = beforeImages.at(0).revision;
  ASSERT_GT(beforeOpaque, 0);
  ASSERT_TRUE(action->isEnabled());

  action->setChecked(true);
  pumpEvents(30);
  ASSERT_TRUE(action->isChecked());

  const QPoint start = view->rect().center();
  const QPoint end = start + QPoint(40, 0);
  QMouseEvent press(QEvent::MouseButtonPress, QPointF(start), view->mapToGlobal(start),
                    Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view, &press);
  QMouseEvent move(QEvent::MouseMove, QPointF(end), view->mapToGlobal(end), Qt::NoButton,
                   Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view, &move);
  QMouseEvent release(QEvent::MouseButtonRelease, QPointF(end), view->mapToGlobal(end),
                      Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
  QApplication::sendEvent(view, &release);
  pumpEvents(80);

  const auto erasedImages = canvas->importedPointCloudImages(0);
  ASSERT_EQ(erasedImages.size(), 1);
  const int erasedOpaque = countOpaque(erasedImages.at(0).image);
  EXPECT_LT(erasedOpaque, beforeOpaque) << "拖动擦除应减少点像素";
  EXPECT_TRUE(erasedImages.at(0).userModified);
  EXPECT_GT(erasedImages.at(0).revision, beforeRevision);
  EXPECT_TRUE(action->isChecked()) << "擦除一笔后仍保持橡皮擦模式";

  const auto toolUndoShortcuts = [editor]() {
    QList<QShortcut*> result;
    for (auto* shortcut : editor->findChildren<QShortcut*>())
    {
      if (shortcut != nullptr && shortcut->key() == QKeySequence::Undo &&
          shortcut->objectName() != QStringLiteral("eraserUndoShortcut"))
      {
        result.append(shortcut);
      }
    }
    return result;
  };
  for (QShortcut* shortcut : toolUndoShortcuts())
  {
    EXPECT_FALSE(shortcut->isEnabled()) << "橡皮擦激活时工具 Undo 应让位";
  }
  auto* undoShortcut = page.findChild<QShortcut*>(QStringLiteral("eraserUndoShortcut"));
  ASSERT_NE(undoShortcut, nullptr);
  EXPECT_TRUE(undoShortcut->isEnabled());
  undoShortcut->activated();
  pumpEvents(80);

  const auto restoredImages = canvas->importedPointCloudImages(0);
  ASSERT_EQ(restoredImages.size(), 1);
  EXPECT_EQ(countOpaque(restoredImages.at(0).image), beforeOpaque)
      << "撤销应恢复擦除前的全部点像素";
  EXPECT_TRUE(restoredImages.at(0).userModified);
  EXPECT_GT(restoredImages.at(0).revision, erasedImages.at(0).revision);

  action->setChecked(false);
  pumpEvents(50);
  EXPECT_FALSE(action->isChecked());
  for (QShortcut* shortcut : toolUndoShortcuts())
  {
    EXPECT_TRUE(shortcut->isEnabled()) << "退出橡皮擦后工具 Undo 应恢复";
  }
}

TEST(JsonEditorPage, SaveAlsoWritesEditedPointCloudImage)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  const int floor = layoutManager->floorCombo()->currentData().toInt();

  QStringList statusMessages;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&statusMessages](const QString& text) { statusMessages.append(text); });

  // 先改一个站点，确保地图 JSON 确实需要落盘；随后在 PNG 选择器回调里验证
  // zip 里的 nodes.json 已经是修改后的内容，证明“先保存地图、再提示点云图”。
  const QString nodesPath = QDir(temp.path()).filePath(QStringLiteral("nodes.json"));
  const QByteArray nodesBefore = readFileBytes(nodesPath);
  page.setVehiclePose(2.0, 2.0, 0.0);
  ASSERT_TRUE(page.addStationAtVehiclePose(&error)) << error.toStdString();
  pumpEvents(50);

  // 需求 5：顶栏保存先问位置/文件名，这里注入“本机 + temp 下的 zip”。
  const QString archivePath = temp.filePath(QStringLiteral("edited-map.zip"));
  useLocalSaveTarget(page, archivePath);

  ant_ui::view::MapImageLayer layer;
  layer.id = ant_ui::view::nextMapImageLayerId();
  layer.revision = 3;
  layer.worldRect = QRectF(-1.0, -1.0, 2.0, 2.0);
  layer.userModified = true;
  QImage image(8, 8, QImage::Format_RGBA8888);
  image.fill(Qt::transparent);
  for (int y = 2; y < 6; ++y)
  {
    unsigned char* line = image.scanLine(y);
    for (int x = 2; x < 6; ++x)
    {
      unsigned char* pixel = line + x * 4;
      pixel[0] = pixel[1] = pixel[2] = pixel[3] = 255;
    }
  }
  layer.image = image;
  canvas->setImportedPointCloudImage(floor, layer);
  pumpEvents(50);

  const QString target = QDir(temp.path()).filePath(QStringLiteral("edited_layer.png"));
  QString initialSeen;
  QString statusAtChooser;
  QByteArray nodesAtChooser;
  bool chooserCalled = false;
  page.setEditedPointCloudImageChooser(
      [&](const QString& initial, QString* chosen) {
        chooserCalled = true;
        initialSeen = initial;
        statusAtChooser = statusMessages.isEmpty() ? QString() : statusMessages.last();
        // 压缩包在提示点云图之前就已写好：这里直接读 zip 里的 nodes.json。
        QFile archive(archivePath);
        if (archive.open(QIODevice::ReadOnly))
        {
          const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();
          QHash<QString, QByteArray> entries;
          QString zipError;
          if (ant_ui::storage::readZipArchiveEntries(
                  archive.readAll(), QStringList{mapFiles.at(0), mapFiles.at(1)},
                  mapFiles.mid(2), &entries, &zipError))
          {
            nodesAtChooser = entries.value(QStringLiteral("nodes.json"));
          }
        }
        *chosen = target;
        return true;
      });

  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  ASSERT_NE(saveAction, nullptr);
  ASSERT_TRUE(saveAction->isEnabled());
  saveAction->trigger();  // 真实顶栏保存路径：saveFromToolbar -> saveInteractive
  pumpEvents(50);

  ASSERT_TRUE(chooserCalled) << "顶栏保存后应弹出编辑点云图另存";
  EXPECT_TRUE(statusAtChooser.contains(QStringLiteral("已保存地图压缩包")))
      << "点云图对话框打开前应先发布地图保存状态：" << statusAtChooser.toStdString();
  ASSERT_TRUE(QFileInfo::exists(archivePath)) << "保存应写出一个地图压缩包";
  EXPECT_NE(nodesAtChooser, nodesBefore)
      << "点云图对话框打开前地图站点 JSON 应已写入压缩包";
  ASSERT_TRUE(QFileInfo::exists(target)) << "保存地图后应另行写出编辑点云 PNG";
  EXPECT_TRUE(statusMessages.last().contains(QStringLiteral("编辑点云图")))
      << "PNG 结果应拼到保存状态后：" << statusMessages.last().toStdString();
  EXPECT_EQ(QFileInfo(initialSeen).absolutePath(),
            QFileInfo(QCoreApplication::applicationDirPath()).absolutePath())
      << "编辑点云 PNG 默认路径应在 exe 目录下";
  EXPECT_TRUE(QFileInfo(initialSeen).fileName().endsWith(QStringLiteral("_edited.png")));

  const QImage saved(target);
  ASSERT_FALSE(saved.isNull());
  EXPECT_EQ(saved.size(), image.size());
  EXPECT_EQ(qAlpha(saved.pixel(2, 2)), 255);
  EXPECT_EQ(qAlpha(saved.pixel(0, 0)), 0);
}

TEST(JsonEditorPage, SaveDoesNotPromptWithoutEditedPointCloudImage)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, temp.path()));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  QString error;
  ASSERT_TRUE(page.openDirectory(temp.path(), &error)) << error.toStdString();
  pumpEvents(100);

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  const int floor = layoutManager->floorCombo()->currentData().toInt();

  // 自动出图/未编辑图（userModified=false）不应触发保存后的另存对话框。
  ant_ui::view::MapImageLayer layer;
  layer.id = ant_ui::view::nextMapImageLayerId();
  layer.revision = 1;
  layer.worldRect = QRectF(-1.0, -1.0, 2.0, 2.0);
  layer.userModified = false;
  QImage image(4, 4, QImage::Format_RGBA8888);
  image.fill(Qt::transparent);
  layer.image = image;
  canvas->setImportedPointCloudImage(floor, layer);
  pumpEvents(50);

  int chooserCalls = 0;
  page.setEditedPointCloudImageChooser([&chooserCalls](const QString&, QString*) {
    ++chooserCalls;
    return false;
  });
  // 需求 5：保存先选位置/文件名（本机 + temp 下的 zip）。
  useLocalSaveTarget(page, temp.filePath(QStringLiteral("no-image.zip")));
  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  ASSERT_NE(saveAction, nullptr);
  saveAction->trigger();
  pumpEvents(50);
  EXPECT_EQ(chooserCalls, 0) << "未编辑的点云图不应弹另存对话框";
}

TEST(JsonEditorPage, PcdToPngRoundTripsPlacementWithoutChangingCanvas)
{
  QTemporaryDir fixture;
  ASSERT_TRUE(fixture.isValid());
  const QString pcdPath = QDir(fixture.path()).filePath(QStringLiteral("cloud.pcd"));
  {
    QFile file(pcdPath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(
        "# .PCD v0.7\nVERSION 0.7\nFIELDS x y z\nSIZE 4 4 4\nTYPE F F F\n"
        "COUNT 1 1 1\nWIDTH 4\nHEIGHT 1\nPOINTS 4\nDATA ascii\n"
        "-2 -1 0\n2 1 0\n0 0 0.2\n0 0 1.0\n");
  }
  {
    QFile yaml(QDir(fixture.path()).filePath(QStringLiteral("map_transforms.yaml")));
    ASSERT_TRUE(yaml.open(QIODevice::WriteOnly));
    yaml.write(
        "transforms:\n"
        "  - from: \"cloud.pcd\"\n"
        "    floor: 1\n"
        "    translation: [10.0, 20.0, 0.0]\n"
        "    rotation: [0.0, 0.0, 0.7071067811865476, 0.7071067811865476]\n");
  }

  const ant_ui::view::PointCloudLoadResult loaded =
      ant_ui::view::loadPointCloudFile(pcdPath);
  ASSERT_TRUE(loaded.ok) << loaded.error.toStdString();
  ant_ui::view::PointCloudDisplayTransform transform;
  transform.enabled = true;
  transform.dx = 10.0;
  transform.dy = 20.0;
  transform.yawRad = 1.5707963267948966;
  const ant_ui::view::PointCloud displayCloud =
      ant_ui::view::applyPointCloudDisplayTransform(loaded.cloud, transform);
  ant_ui::view::PointCloudGridOptions options =
      ant_ui::view::pointCloudDisplayGridOptions();
  options = ant_ui::view::fitPointCloudGridOptionsToExtent(displayCloud, options, 8192);
  ant_ui::view::PointCloudGridResult expected;
  QString referenceError;
  ASSERT_TRUE(ant_ui::view::buildPointCloudGrid(
                  displayCloud, options, QStringLiteral("cloud.png"), &expected,
                  &referenceError))
      << referenceError.toStdString();
  const QRectF expectedRect =
      ant_ui::view::pointCloudGridWorldRect(expected.summary);
  ASSERT_TRUE(expectedRect.isValid());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  auto* action = page.findChild<QAction*>(QStringLiteral("pcdToPngAction"));
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(view, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  ASSERT_NE(action, nullptr);
  const int floor = layoutManager->floorCombo()->currentData().toInt();
  ASSERT_TRUE(canvas->importedPointCloudImages(floor).isEmpty());
  const ant_ui::view::Camera cameraBefore = view->camera();
  const QColor expectedBackground = view->canvasBackground();
  const QColor expectedPointColor = view->pointCloudDisplayColors().image;

  QString lastStatus;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&lastStatus](const QString& text) { lastStatus = text; });
  page.setPcdToPngFileChooser([pcdPath](const QString&, QString* chosen) {
    *chosen = pcdPath;
    return true;
  });
  QString suggestedSavePath;
  const QString chosenDirectory = QDir(fixture.path()).filePath(QStringLiteral("chosen"));
  ASSERT_TRUE(QDir().mkpath(chosenDirectory));
  const QString chosenWithoutSuffix =
      QDir(chosenDirectory).filePath(QStringLiteral("renamed-output"));
  page.setPcdToPngSaveFileChooser(
      [&suggestedSavePath, chosenWithoutSuffix](const QString& initial, QString* chosen) {
        suggestedSavePath = initial;
        *chosen = chosenWithoutSuffix;
        return true;
      });
  action->trigger();
  const QString pngPath = chosenWithoutSuffix + QStringLiteral(".png");
  ASSERT_TRUE(waitFor(
      [&]() { return action->isEnabled() && QFileInfo::exists(pngPath); }, 8000))
      << lastStatus.toStdString();
  EXPECT_EQ(suggestedSavePath, QDir(fixture.path()).filePath(QStringLiteral("cloud.png")))
      << "保存框默认仍建议 PCD 同目录同名";
  EXPECT_FALSE(QFileInfo::exists(
      QDir(fixture.path()).filePath(QStringLiteral("cloud.png"))))
      << "实际保存位置和名称应使用用户选择，而不是固定写到 PCD 同目录";
  EXPECT_TRUE(lastStatus.contains(QStringLiteral("pcd转png 完成")))
      << lastStatus.toStdString();
  EXPECT_FALSE(QFileInfo::exists(chosenWithoutSuffix + QStringLiteral(".json")))
      << "转换只写 PNG，不生成同名 JSON";
  EXPECT_EQ(view->camera().center(), cameraBefore.center())
      << "文件转换不能移动画布相机";
  EXPECT_NEAR(view->camera().scale(), cameraBefore.scale(), 1e-12);
  EXPECT_TRUE(canvas->importedPointCloudImages(floor).isEmpty())
      << "文件转换不能把结果自动导入画布";

  QImage decoded;
  QString embedded;
  QString embeddedColors;
  {
    QImageReader reader(pngPath);
    reader.setDecideFormatFromContent(true);
    embedded = reader.text(QStringLiteral("ant_ui.world_rect_m"));
    embeddedColors = reader.text(QStringLiteral("ant_ui.point_cloud_colors"));
    decoded = reader.read();
  }
  ASSERT_FALSE(decoded.isNull());
  QRectF actualRect;
  double resolution = 0.0;
  QString parseError;
  ASSERT_TRUE(ant_ui::view::parsePointCloudPngWorldRect(
      embedded, decoded.size(), &actualRect, &resolution, &parseError))
      << parseError.toStdString();
  EXPECT_NEAR(actualRect.x(), expectedRect.x(), 1e-6);
  EXPECT_NEAR(actualRect.y(), expectedRect.y(), 1e-6);
  EXPECT_NEAR(actualRect.width(), expectedRect.width(), 1e-6);
  EXPECT_NEAR(actualRect.height(), expectedRect.height(), 1e-6);
  QColor parsedBackground;
  QColor parsedPointColor;
  parseError.clear();
  ASSERT_TRUE(ant_ui::view::parsePointCloudPngColors(
      embeddedColors, &parsedBackground, &parsedPointColor, &parseError))
      << parseError.toStdString();
  EXPECT_EQ(parsedBackground.rgb(), expectedBackground.rgb());
  EXPECT_EQ(parsedPointColor.rgb(), expectedPointColor.rgb());
  EXPECT_EQ(countRgbPixels(decoded, expectedPointColor),
            static_cast<int>(expected.summary.occupiedPixels))
      << "最终 PNG 的点像素应使用当前点云颜色";
  EXPECT_GT(countRgbPixels(decoded, expectedBackground), 0)
      << "最终 PNG 应铺满当前画布底色";
  EXPECT_FALSE(decoded.hasAlphaChannel())
      << "保存的 PNG 应是不透明图，而不是透明掩码";

  // 自包含 PNG 不能被附近的同名旧 JSON 带偏；只选图片仍回到转换时的世界矩形。
  {
    QFile stale(chosenWithoutSuffix + QStringLiteral(".json"));
    ASSERT_TRUE(stale.open(QIODevice::WriteOnly));
    stale.write(
        "{\"origin_lower_left_xy_m\":[500.0,600.0],"
        "\"resolution_m_per_pixel\":99.0}\n");
  }
  QString importError;
  ASSERT_TRUE(page.importPointCloudFile(pngPath, &importError))
      << importError.toStdString();
  pumpEvents(80);
  const auto images = canvas->importedPointCloudImages(floor);
  ASSERT_EQ(images.size(), 1);
  EXPECT_EQ(images.first().worldRect, expectedRect)
      << "转换结果导入后应覆盖转换时点云所在的世界范围";
  EXPECT_EQ(images.first().sourceLabel, QStringLiteral("renamed-output.png"));
  EXPECT_EQ(countOpaquePixels(images.first().image),
            static_cast<int>(expected.summary.occupiedPixels))
      << "带画布配色的 PNG 重导入后应精确恢复点掩码";

  // 覆盖确认取消：旧 PNG 字节保持不变，也不启动新转换。
  QFile oldPng(pngPath);
  ASSERT_TRUE(oldPng.open(QIODevice::ReadOnly));
  const QByteArray oldPngBytes = oldPng.readAll();
  oldPng.close();
  int confirmCalls = 0;
  page.setPcdToPngOverwriteConfirmer([&confirmCalls](const QString&) {
    ++confirmCalls;
    return false;
  });
  action->trigger();
  pumpEvents(80);
  EXPECT_EQ(confirmCalls, 1);
  EXPECT_TRUE(action->isEnabled());
  oldPng.open(QIODevice::ReadOnly);
  EXPECT_EQ(oldPng.readAll(), oldPngBytes) << "取消覆盖不得改动已有 PNG";
}

TEST(JsonEditorPage, ImportBitmapWithSidecarAndRejectUnpositionedImage)
{
  QTemporaryDir fixture;
  ASSERT_TRUE(fixture.isValid());
  QImage bitmap(4, 4, QImage::Format_RGB32);
  bitmap.fill(Qt::white);
  bitmap.setPixel(1, 1, qRgb(0, 0, 0));
  bitmap.setPixel(2, 2, qRgb(0, 0, 0));
  const QString imagePath =
      QDir(fixture.path()).filePath(QStringLiteral("floorplan.bmp"));
  ASSERT_TRUE(bitmap.save(imagePath, "BMP"));
  QJsonObject metadata;
  metadata.insert(QStringLiteral("width_px"), 4);
  metadata.insert(QStringLiteral("height_px"), 4);
  metadata.insert(QStringLiteral("resolution_m_per_pixel"), 0.5);
  metadata.insert(QStringLiteral("origin_lower_left_xy_m"), QJsonArray{-1.0, -2.0});
  metadata.insert(QStringLiteral("image"), QStringLiteral("floorplan.bmp"));
  metadata.insert(QStringLiteral("colors"),
                  QJsonObject{{QStringLiteral("obstacle"), 0},
                              {QStringLiteral("background"), 255}});
  {
    QFile json(QDir(fixture.path()).filePath(QStringLiteral("floorplan.json")));
    ASSERT_TRUE(json.open(QIODevice::WriteOnly));
    json.write(QJsonDocument(metadata).toJson(QJsonDocument::Indented));
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  const int floor = layoutManager->floorCombo()->currentData().toInt();
  QString error;
  ASSERT_TRUE(page.importPointCloudFile(imagePath, &error)) << error.toStdString();
  pumpEvents(80);
  auto images = canvas->importedPointCloudImages(floor);
  ASSERT_EQ(images.size(), 1);
  EXPECT_EQ(images.first().worldRect, QRectF(-1.0, -2.0, 2.0, 2.0));
  EXPECT_EQ(images.first().sourceLabel, QStringLiteral("floorplan.bmp"));
  EXPECT_GT(countOpaquePixels(images.first().image), 0);

  const QString plainPath =
      QDir(fixture.path()).filePath(QStringLiteral("plain.bmp"));
  ASSERT_TRUE(bitmap.save(plainPath, "BMP"));
  error.clear();
  EXPECT_FALSE(page.importPointCloudFile(plainPath, &error));
  EXPECT_TRUE(error.contains(QStringLiteral("未找到 PNG 内嵌坐标")))
      << error.toStdString();
  images = canvas->importedPointCloudImages(floor);
  ASSERT_EQ(images.size(), 1);
  EXPECT_EQ(images.first().sourceLabel, QStringLiteral("floorplan.bmp"))
      << "缺坐标图片失败时必须保留原图层";
}

TEST(JsonEditorPage, ImportPngJsonAsPointCloudImage)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir fixture;
  ASSERT_TRUE(fixture.isValid());
  QString pngPath;
  QString jsonPath;
  ASSERT_TRUE(writePngPointCloudFixture(fixture.path(), QStringLiteral("cloud"), false,
                                        &pngPath, &jsonPath));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  pumpEvents(100);

  QString lastStatus;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&lastStatus](const QString& text) { lastStatus = text; });

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  auto* view = page.findChild<ant_ui::view::GlMapView*>();
  auto* eraseAction = page.findChild<QAction*>(QStringLiteral("erasePointsAction"));
  auto* combo = page.findChild<QComboBox*>(QStringLiteral("pointCloudSource"));
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  ASSERT_NE(view, nullptr);
  ASSERT_NE(eraseAction, nullptr);
  ASSERT_NE(combo, nullptr);
  const int floor = layoutManager->floorCombo()->currentData().toInt();

  ASSERT_TRUE(page.importPointCloudFile(pngPath, &error)) << error.toStdString();
  pumpEvents(80);

  auto images = canvas->importedPointCloudImages(floor);
  ASSERT_EQ(images.size(), 1);
  EXPECT_EQ(images.first().worldRect, QRectF(-1.0, -2.0, 2.0, 2.0));
  EXPECT_EQ(images.first().sourceLabel, QStringLiteral("cloud.png"));
  EXPECT_EQ(countOpaquePixels(images.first().image), 2)
      << "白背景黑障碍应转为透明背景白色点图";
  EXPECT_TRUE(canvas->importedVisualAvailableForFloor(floor));
  EXPECT_FALSE(canvas->importedPointCloudAvailableForFloor(floor))
      << "PNG 点云图没有点云点数据";
  EXPECT_TRUE(canvas->importedPointCloudDisplayEnabled());
  EXPECT_EQ(view->imageLayers().size(), 1);
  EXPECT_TRUE(eraseAction->isEnabled()) << "PNG 点云图应可用橡皮擦编辑";
  EXPECT_EQ(combo->currentData().toString(), QStringLiteral("imported"));
  EXPECT_TRUE(lastStatus.contains(QStringLiteral("已导入点云图")))
      << lastStatus.toStdString();

  // 只选 JSON：按 image 字段找同目录 PNG。
  ASSERT_TRUE(page.importPointCloudFile(jsonPath, &error)) << error.toStdString();
  pumpEvents(80);
  images = canvas->importedPointCloudImages(floor);
  ASSERT_EQ(images.size(), 1);
  EXPECT_EQ(images.first().worldRect, QRectF(-1.0, -2.0, 2.0, 2.0));
  EXPECT_EQ(images.first().sourceLabel, QStringLiteral("cloud.png"));
}

TEST(JsonEditorPage, PngBatchImportsMultipleLayersAndIsAtomicOnFailure)
{
  QTemporaryDir fixture;
  ASSERT_TRUE(fixture.isValid());
  QString aPng;
  QString aJson;
  QString bPng;
  QString bJson;
  ASSERT_TRUE(writePngPointCloudFixture(fixture.path(), QStringLiteral("batch_a"), false,
                                        &aPng, &aJson));
  ASSERT_TRUE(writePngPointCloudFixture(fixture.path(), QStringLiteral("batch_b"), true,
                                        &bPng, &bJson));

  // 给第二张不同的世界矩形，确认两张图各自保留坐标，不是拼成同一图层。
  {
    QFile file(bJson);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    object.insert(QStringLiteral("origin_lower_left_xy_m"), QJsonArray{5.0, 7.0});
    ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
  }

  const QString whitePng = QDir(fixture.path()).filePath(QStringLiteral("all_white.png"));
  QImage white(4, 4, QImage::Format_Grayscale8);
  white.fill(255);
  ASSERT_TRUE(white.save(whitePng, "PNG"));  // 无坐标、无可见像素，必定失败

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  ASSERT_NE(canvas, nullptr);
  forklift_nav::PointCloudManager::instance().setCurrentFloor(1);

  QStringList errors;
  ASSERT_TRUE(page.importPngPointCloudSelectionBatch(QStringList{bPng, aPng}, true, &errors))
      << errors.join(QStringLiteral("\n")).toStdString();
  QVector<ant_ui::view::MapImageLayer> layers = canvas->importedPointCloudImages(1);
  ASSERT_EQ(layers.size(), 2);
  EXPECT_EQ(layers.at(0).sourceLabel, QStringLiteral("batch_b.png"));
  EXPECT_EQ(layers.at(1).sourceLabel, QStringLiteral("batch_a.png"));
  EXPECT_EQ(layers.at(0).worldRect, QRectF(5.0, 7.0, 2.0, 2.0));
  EXPECT_EQ(layers.at(1).worldRect, QRectF(-1.0, -2.0, 2.0, 2.0));
  EXPECT_EQ(countOpaquePixels(layers.at(0).image), 2);
  EXPECT_EQ(countOpaquePixels(layers.at(1).image), 2);
  EXPECT_TRUE(canvas->importedPointCloudDisplayEnabled());

  const quint64 firstId = layers.at(0).id;
  const quint64 secondId = layers.at(1).id;
  errors.clear();
  EXPECT_FALSE(page.importPngPointCloudSelectionBatch(QStringList{aPng, whitePng}, true,
                                                      &errors));
  EXPECT_FALSE(errors.isEmpty());
  layers = canvas->importedPointCloudImages(1);
  ASSERT_EQ(layers.size(), 2) << "任一张图片校验失败时，旧的两层必须原样保留";
  EXPECT_EQ(layers.at(0).id, firstId);
  EXPECT_EQ(layers.at(1).id, secondId);
  EXPECT_EQ(layers.at(0).worldRect, QRectF(5.0, 7.0, 2.0, 2.0));
  EXPECT_EQ(layers.at(1).worldRect, QRectF(-1.0, -2.0, 2.0, 2.0));

  // 显式选择和 JSON 成对：仍是两张独立图层，按选择首次出现的顺序排列。
  errors.clear();
  ASSERT_TRUE(page.importPngPointCloudSelectionBatch(QStringList{aJson, bJson}, true, &errors))
      << errors.join(QStringLiteral("\n")).toStdString();
  layers = canvas->importedPointCloudImages(1);
  ASSERT_EQ(layers.size(), 2);
  EXPECT_EQ(layers.at(0).sourceLabel, QStringLiteral("batch_a.png"));
  EXPECT_EQ(layers.at(1).sourceLabel, QStringLiteral("batch_b.png"));
  EXPECT_EQ(layers.at(0).worldRect, QRectF(-1.0, -2.0, 2.0, 2.0));
  EXPECT_EQ(layers.at(1).worldRect, QRectF(5.0, 7.0, 2.0, 2.0));
}

TEST(JsonEditorPage, ImportPngFromVehicleJson)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir fixture;
  QTemporaryDir remote;
  ASSERT_TRUE(fixture.isValid());
  ASSERT_TRUE(remote.isValid());
  QString pngPath;
  QString jsonPath;
  ASSERT_TRUE(writePngPointCloudFixture(fixture.path(), QStringLiteral("vehicle_cloud"), true,
                                        &pngPath, &jsonPath));
  ASSERT_TRUE(QFile::copy(pngPath, QDir(remote.path()).filePath(QStringLiteral("vehicle_cloud.png"))));
  ASSERT_TRUE(QFile::copy(jsonPath, QDir(remote.path()).filePath(QStringLiteral("vehicle_cloud.json"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(100);

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  const int floor = layoutManager->floorCombo()->currentData().toInt();

  bool done = false;
  bool ok = false;
  QString importError;
  page.importVehiclePointCloudAsync(
      QStringLiteral("vehicle_cloud.png"), [&](bool success, const QString& message) {
        done = true;
        ok = success;
        importError = message;
      });
  ASSERT_TRUE(waitFor([&done]() { return done; }, 8000)) << "车体 PNG 导入回调超时";
  ASSERT_TRUE(ok) << importError.toStdString();
  auto images = canvas->importedPointCloudImages(floor);
  ASSERT_EQ(images.size(), 1);
  EXPECT_EQ(images.first().worldRect, QRectF(-1.0, -2.0, 2.0, 2.0));
  EXPECT_EQ(countOpaquePixels(images.first().image), 2);

  done = false;
  ok = false;
  importError.clear();
  page.importVehiclePointCloudAsync(
      QStringLiteral("vehicle_cloud.json"), [&](bool success, const QString& message) {
        done = true;
        ok = success;
        importError = message;
      });
  ASSERT_TRUE(waitFor([&done]() { return done; }, 8000)) << "车体 JSON 导入回调超时";
  ASSERT_TRUE(ok) << importError.toStdString();
  images = canvas->importedPointCloudImages(floor);
  ASSERT_EQ(images.size(), 1);
  EXPECT_EQ(images.first().worldRect, QRectF(-1.0, -2.0, 2.0, 2.0));
}

TEST(JsonEditorPage, VehiclePointCloudImportFormatOneAcceptsOnlyPcdToPngPng)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  QString convertedPng;
  ASSERT_TRUE(writePcdToPngFixture(remote.path(), QStringLiteral("converted"), &convertedPng));
  QString plainPng;
  QString plainJson;
  ASSERT_TRUE(writePngPointCloudFixture(remote.path(), QStringLiteral("plain"), false,
                                        &plainPng, &plainJson));
  const QString pcdPath = QDir(remote.path()).filePath(QStringLiteral("floor.pcd"));
  ASSERT_TRUE(writeTestPcd(pcdPath, 2));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  pumpEvents(100);
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  const int floor = layoutManager->floorCombo()->currentData().toInt();

  const auto importRemote = [&page](const QString& path, QString* message) {
    bool done = false;
    bool ok = false;
    page.importVehiclePointCloudAsync(path, [&](bool success, const QString& text) {
      done = true;
      ok = success;
      if (message != nullptr) *message = text;
    });
    EXPECT_TRUE(waitFor([&done]() { return done; }, 8000)) << "车体导入回调超时";
    return ok;
  };

  {
    ScopedConfigValue format(QStringLiteral("pointcloud_image_import_format"),
                             QStringLiteral("1"));
    QString message;
    EXPECT_FALSE(importRemote(QStringLiteral("floor.pcd"), &message));
    EXPECT_TRUE(message.contains(QStringLiteral("pcd转png"))) << message.toStdString();
    message.clear();
    EXPECT_FALSE(importRemote(QStringLiteral("plain.json"), &message));
    EXPECT_TRUE(message.contains(QStringLiteral("pcd转png"))) << message.toStdString();
    message.clear();
    EXPECT_FALSE(importRemote(QStringLiteral("plain.png"), &message));
    EXPECT_TRUE(message.contains(QStringLiteral("pcd转png"))) << message.toStdString();
    EXPECT_TRUE(canvas->importedPointCloudImages(floor).isEmpty())
        << "格式=1 拒绝的车体文件不得改动画布";

    message.clear();
    ASSERT_TRUE(importRemote(QStringLiteral("converted.png"), &message))
        << message.toStdString();
    pumpEvents(80);
    auto images = canvas->importedPointCloudImages(floor);
    ASSERT_EQ(images.size(), 1);
    EXPECT_EQ(images.first().worldRect, QRectF(-1.0, -2.0, 2.0, 2.0));
    EXPECT_EQ(countOpaquePixels(images.first().image), 2);
  }
}

TEST(JsonEditorPage, ImportPngRejectsInvalidPairing)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir fixture;
  ASSERT_TRUE(fixture.isValid());
  QString pngPath;
  QString jsonPath;
  ASSERT_TRUE(writePngPointCloudFixture(fixture.path(), QStringLiteral("bad"), false,
                                        &pngPath, &jsonPath));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  pumpEvents(100);

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  const int floor = layoutManager->floorCombo()->currentData().toInt();

  ASSERT_TRUE(page.importPointCloudFile(pngPath, &error)) << error.toStdString();
  pumpEvents(50);
  const auto baseline = canvas->importedPointCloudImages(floor);
  ASSERT_EQ(baseline.size(), 1);

  // 尺寸不一致：拒绝，且不能清掉已有图层。
  QFile badJson(jsonPath);
  ASSERT_TRUE(badJson.open(QIODevice::ReadOnly));
  QJsonObject object = QJsonDocument::fromJson(badJson.readAll()).object();
  badJson.close();
  object.insert(QStringLiteral("width_px"), 5);
  ASSERT_TRUE(badJson.open(QIODevice::WriteOnly | QIODevice::Truncate));
  badJson.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
  badJson.close();
  QString badError;
  EXPECT_FALSE(page.importPointCloudFile(pngPath, &badError));
  EXPECT_FALSE(badError.isEmpty());
  auto after = canvas->importedPointCloudImages(floor);
  ASSERT_EQ(after.size(), 1);
  EXPECT_EQ(after.first().worldRect, baseline.first().worldRect);

  // 全白 PNG + 合法 JSON：没有可见像素，拒绝。
  const QString whitePng = QDir(fixture.path()).filePath(QStringLiteral("white.png"));
  QImage white(4, 4, QImage::Format_Grayscale8);
  white.fill(255);
  ASSERT_TRUE(white.save(whitePng, "PNG"));
  object.insert(QStringLiteral("width_px"), 4);
  object.insert(QStringLiteral("image"), QStringLiteral("white.png"));
  const QString whiteJson = QDir(fixture.path()).filePath(QStringLiteral("white.json"));
  ASSERT_TRUE(badJson.open(QIODevice::WriteOnly | QIODevice::Truncate));
  badJson.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
  badJson.close();
  badError.clear();
  EXPECT_FALSE(page.importPointCloudFile(whitePng, &badError));
  EXPECT_TRUE(badError.contains(QStringLiteral("没有可见像素")))
      << badError.toStdString();

  // 缺少 PNG 的 JSON：拒绝。
  const QString missingJson = QDir(fixture.path()).filePath(QStringLiteral("missing.json"));
  QJsonObject missing = object;
  missing.insert(QStringLiteral("image"), QStringLiteral("missing.png"));
  ASSERT_TRUE(badJson.open(QIODevice::WriteOnly | QIODevice::Truncate));
  badJson.write(QJsonDocument(missing).toJson(QJsonDocument::Indented));
  badJson.close();
  badError.clear();
  EXPECT_FALSE(page.importPointCloudFile(missingJson, &badError));
  EXPECT_FALSE(badError.isEmpty());
}

TEST(JsonEditorPage, PointCloudImportFormatOneAcceptsOnlyPcdToPngPng)
{
  QTemporaryDir fixture;
  ASSERT_TRUE(fixture.isValid());
  QString pcdToPngPath;
  ASSERT_TRUE(writePcdToPngFixture(fixture.path(), QStringLiteral("converted"), &pcdToPngPath));
  // 与 pcd转png 输出同名的旧 JSON 必须被忽略：格式=1 只信 PNG 内嵌坐标。
  {
    QFile stale(QDir(fixture.path()).filePath(QStringLiteral("converted.json")));
    ASSERT_TRUE(stale.open(QIODevice::WriteOnly));
    stale.write("{\"origin_lower_left_xy_m\":[500.0,600.0],"
                "\"resolution_m_per_pixel\":99.0}\n");
  }
  QString plainPng;
  QString plainJson;
  ASSERT_TRUE(writePngPointCloudFixture(fixture.path(), QStringLiteral("plain"), false,
                                        &plainPng, &plainJson));
  const QString bmpPath = QDir(fixture.path()).filePath(QStringLiteral("plain.bmp"));
  {
    QImage bmp(4, 4, QImage::Format_RGB32);
    bmp.fill(Qt::white);
    bmp.setPixel(1, 1, qRgb(0, 0, 0));
    ASSERT_TRUE(bmp.save(bmpPath, "BMP"));
  }
  const QString pcdPath = QDir(fixture.path()).filePath(QStringLiteral("floor.pcd"));
  ASSERT_TRUE(writeTestPcd(pcdPath, 2));

  // 判定函数：同时带 world_rect_m 与 point_cloud_colors 的 PNG 才是 pcd转png 产物。
  EXPECT_TRUE(ant_ui::view::isPointCloudPngConversionImage(pcdToPngPath));
  EXPECT_FALSE(ant_ui::view::isPointCloudPngConversionImage(plainPng));
  EXPECT_FALSE(ant_ui::view::isPointCloudPngConversionImage(bmpPath));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  const int floor = layoutManager->floorCombo()->currentData().toInt();

  {
    ScopedConfigValue format(QStringLiteral("pointcloud_image_import_format"),
                             QStringLiteral("1"));

    QString error;
    EXPECT_FALSE(page.importPointCloudFile(pcdPath, &error));
    EXPECT_TRUE(error.contains(QStringLiteral("pcd转png"))) << error.toStdString();
    error.clear();
    EXPECT_FALSE(page.importPointCloudFile(plainPng, &error));
    EXPECT_TRUE(error.contains(QStringLiteral("pcd转png"))) << error.toStdString();
    error.clear();
    EXPECT_FALSE(page.importPointCloudFile(plainJson, &error));
    EXPECT_TRUE(error.contains(QStringLiteral("pcd转png"))) << error.toStdString();
    error.clear();
    EXPECT_FALSE(page.importPointCloudFile(bmpPath, &error));
    EXPECT_TRUE(error.contains(QStringLiteral("pcd转png"))) << error.toStdString();
    EXPECT_TRUE(canvas->importedPointCloudImages(floor).isEmpty())
        << "被拒绝的非 pcd转png 文件不得改动当前楼层图层";

    QStringList errors;
    EXPECT_EQ(page.importPointCloudFilesByFloor(QStringList{pcdPath}, &errors), 0);
    EXPECT_FALSE(errors.isEmpty());

    errors.clear();
    EXPECT_FALSE(page.importPngPointCloudSelectionBatch(QStringList{plainPng, pcdToPngPath},
                                                        true, &errors));
    EXPECT_FALSE(errors.isEmpty());
    EXPECT_TRUE(canvas->importedPointCloudImages(floor).isEmpty())
        << "同一批里有非 pcd转png 文件时必须整批拒绝";

    errors.clear();
    ASSERT_TRUE(page.importPngPointCloudSelectionBatch(QStringList{pcdToPngPath}, true,
                                                       &errors))
        << errors.join(QStringLiteral("\n")).toStdString();
    pumpEvents(50);
    auto images = canvas->importedPointCloudImages(floor);
    ASSERT_EQ(images.size(), 1);
    EXPECT_EQ(images.first().worldRect, QRectF(-1.0, -2.0, 2.0, 2.0))
        << "格式=1 只能使用 pcd转png PNG 的内嵌坐标，不能被同名旧 JSON 带偏";
    EXPECT_EQ(countOpaquePixels(images.first().image), 2);

    error.clear();
    ASSERT_TRUE(page.importPointCloudFile(pcdToPngPath, &error)) << error.toStdString();
    pumpEvents(50);
    ASSERT_EQ(canvas->importedPointCloudImages(floor).size(), 1);
    EXPECT_EQ(canvas->importedPointCloudImages(floor).first().worldRect,
              QRectF(-1.0, -2.0, 2.0, 2.0));

    errors.clear();
    EXPECT_FALSE(page.importPngPointCloudSelectionBatch(QStringList{pcdToPngPath, plainPng},
                                                        true, &errors));
    EXPECT_EQ(canvas->importedPointCloudImages(floor).size(), 1)
        << "整批拒绝失败时必须保留原图层";

    using ant_ui::ui::VehicleFileBrowserDialog;
    EXPECT_TRUE(VehicleFileBrowserDialog::isImportable(
        VehicleFileBrowserDialog::Purpose::ImportPointCloud, QStringLiteral("a.png"), false));
    EXPECT_FALSE(VehicleFileBrowserDialog::isImportable(
        VehicleFileBrowserDialog::Purpose::ImportPointCloud, QStringLiteral("a.pcd"), false));
    EXPECT_FALSE(VehicleFileBrowserDialog::isImportable(
        VehicleFileBrowserDialog::Purpose::ImportPointCloud, QStringLiteral("a.json"), false));
    EXPECT_FALSE(VehicleFileBrowserDialog::isImportable(
        VehicleFileBrowserDialog::Purpose::ImportPointCloud, QStringLiteral("a.jpg"), false));
  }

  // 切回 0：现有逻辑（普通 PNG + 同名 JSON）重新可用。
  QString error;
  ASSERT_TRUE(page.importPointCloudFile(plainPng, &error)) << error.toStdString();
  pumpEvents(50);
  ASSERT_EQ(canvas->importedPointCloudImages(floor).size(), 1);
  EXPECT_EQ(canvas->importedPointCloudImages(floor).first().worldRect,
            QRectF(-1.0, -2.0, 2.0, 2.0));
}

TEST(JsonEditorPage, SaveEditedPngWritesSidecarForReimport)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir mapDir;
  ASSERT_TRUE(mapDir.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, mapDir.path()));
  QTemporaryDir fixture;
  ASSERT_TRUE(fixture.isValid());
  QString pngPath;
  QString jsonPath;
  ASSERT_TRUE(writePngPointCloudFixture(fixture.path(), QStringLiteral("edited"), true,
                                        &pngPath, &jsonPath));

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  QString error;
  ASSERT_TRUE(page.openDirectory(mapDir.path(), &error)) << error.toStdString();
  pumpEvents(100);
  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  const int floor = layoutManager->floorCombo()->currentData().toInt();

  ASSERT_TRUE(page.importPointCloudFile(pngPath, &error)) << error.toStdString();
  pumpEvents(50);
  auto images = canvas->importedPointCloudImages(floor);
  ASSERT_EQ(images.size(), 1);
  ant_ui::view::MapImageLayer edited = images.first();
  edited.userModified = true;
  edited.touch();
  canvas->updateImportedPointCloudImage(floor, edited);
  pumpEvents(30);

  const QString savedPng = QDir(mapDir.path()).filePath(QStringLiteral("edited_saved.png"));
  page.setEditedPointCloudImageChooser(
      [&savedPng](const QString&, QString* chosen) {
        *chosen = savedPng;
        return true;
      });
  ASSERT_TRUE(page.save(&error)) << error.toStdString();
  pumpEvents(80);
  ASSERT_TRUE(QFileInfo::exists(savedPng));
  const QString savedJson = QDir(mapDir.path()).filePath(QStringLiteral("edited_saved.json"));
  ASSERT_TRUE(QFileInfo::exists(savedJson)) << "编辑 PNG 应同时写同名坐标 JSON";

  ASSERT_TRUE(page.importPointCloudFile(savedPng, &error)) << error.toStdString();
  pumpEvents(80);
  images = canvas->importedPointCloudImages(floor);
  ASSERT_EQ(images.size(), 1);
  EXPECT_EQ(images.first().worldRect, QRectF(-1.0, -2.0, 2.0, 2.0));
}

TEST(JsonEditorPage, SaveAsPromptsEditedPointCloudImage)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir local;
  QTemporaryDir remote;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("first"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(local.path(), &error)) << error.toStdString();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setVehicleDirectoryChooser(
      [](const QString&, QString* directory) {
        *directory = QStringLiteral("first");
        return true;
      });
  pumpEvents(80);

  QString lastStatus;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&lastStatus](const QString& text) { lastStatus = text; });

  auto* switchAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  ASSERT_NE(switchAction, nullptr);
  switchAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Vehicle;
  }, 8000)) << lastStatus.toStdString();
  const QString firstNodes = QDir(remote.path()).filePath(QStringLiteral("first/nodes.json"));
  ASSERT_TRUE(waitFor([&firstNodes]() { return QFile::exists(firstNodes); }, 8000));
  ASSERT_TRUE(waitFor([&lastStatus]() {
    return lastStatus.contains(QStringLiteral("已切换为车体文件"));
  }, 8000)) << "切换车体文件应完成并发布状态：" << lastStatus.toStdString();

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  const int floor = layoutManager->floorCombo()->currentData().toInt();

  ant_ui::view::MapImageLayer layer;
  layer.id = ant_ui::view::nextMapImageLayerId();
  layer.revision = 2;
  layer.worldRect = QRectF(-1.0, -1.0, 2.0, 2.0);
  layer.userModified = true;
  QImage image(8, 8, QImage::Format_RGBA8888);
  image.fill(Qt::transparent);
  image.scanLine(3)[3 * 4 + 3] = 255;
  layer.image = image;
  canvas->setImportedPointCloudImage(floor, layer);
  pumpEvents(50);

  const QString target = QDir(local.path()).filePath(QStringLiteral("saveas_edited.png"));
  QString statusAtChooser;
  bool chooserCalled = false;
  page.setEditedPointCloudImageChooser(
      [&](const QString&, QString* chosen) {
        chooserCalled = true;
        statusAtChooser = lastStatus;
        *chosen = target;
        return true;
      });

  // 需求 5：另存为也是“每次问位置/文件名”，这里选车体目录 first。
  useVehicleSaveTarget(page, QStringLiteral("first"), QStringLiteral("saveas.zip"));
  auto* saveAsShortcut = page.findChild<QShortcut*>(QStringLiteral("pageSaveAsShortcut"));
  ASSERT_NE(saveAsShortcut, nullptr);
  QMetaObject::invokeMethod(saveAsShortcut, "activated", Qt::DirectConnection);
  pumpEvents(80);

  ASSERT_TRUE(chooserCalled) << "另存为保存成功后应弹出编辑点云图另存";
  EXPECT_TRUE(statusAtChooser.contains(QStringLiteral("已保存地图压缩包到车体")))
      << "点云图对话框打开前应先发布另存结果：" << statusAtChooser.toStdString();
  EXPECT_TRUE(QFileInfo::exists(QDir(remote.path()).filePath(QStringLiteral("first/saveas.zip"))))
      << "另存为应把压缩包写到选定的车体目录";
  ASSERT_TRUE(QFileInfo::exists(target));
  EXPECT_TRUE(lastStatus.contains(QStringLiteral("编辑点云图")))
      << "PNG 结果应拼到另存状态后：" << lastStatus.toStdString();
}

TEST(JsonEditorPage, FileScopeSwitchPromptsEditedPointCloudImage)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  QTemporaryDir local;
  QTemporaryDir remote;
  QTemporaryDir localCopy;
  ASSERT_TRUE(local.isValid());
  ASSERT_TRUE(remote.isValid());
  ASSERT_TRUE(localCopy.isValid());
  ASSERT_TRUE(copyJsonFiles(sample, local.path()));
  ASSERT_TRUE(QDir().mkpath(QDir(remote.path()).filePath(QStringLiteral("first"))));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());

  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(local.path(), &error)) << error.toStdString();
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  page.setVehicleDirectoryChooser(
      [](const QString&, QString* directory) {
        *directory = QStringLiteral("first");
        return true;
      });
  pumpEvents(80);

  auto* canvas = page.findChild<forklift_nav::RvizEmbedWidget*>();
  auto* layoutManager = page.findChild<forklift_nav::EditorLayoutManager*>();
  ASSERT_NE(canvas, nullptr);
  ASSERT_NE(layoutManager, nullptr);
  ASSERT_NE(layoutManager->floorCombo(), nullptr);
  const int floor = layoutManager->floorCombo()->currentData().toInt();

  ant_ui::view::MapImageLayer layer;
  layer.id = ant_ui::view::nextMapImageLayerId();
  layer.revision = 2;
  layer.worldRect = QRectF(-1.0, -1.0, 2.0, 2.0);
  layer.userModified = true;
  QImage image(8, 8, QImage::Format_RGBA8888);
  image.fill(Qt::transparent);
  image.scanLine(3)[3 * 4 + 3] = 255;
  layer.image = image;
  canvas->setImportedPointCloudImage(floor, layer);
  pumpEvents(50);

  QStringList statusMessages;
  QObject::connect(&page, &ant_ui::tool::JsonEditorPage::statusMessage, &page,
                   [&statusMessages](const QString& text) { statusMessages.append(text); });

  QStringList pngTargets;
  QStringList statusAtChooser;
  page.setEditedPointCloudImageChooser(
      [&](const QString&, QString* chosen) {
        statusAtChooser.append(statusMessages.isEmpty() ? QString()
                                                        : statusMessages.last());
        const QString target =
            QDir(localCopy.path())
                .filePath(QStringLiteral("switch_%1.png").arg(pngTargets.size()));
        pngTargets.append(target);
        *chosen = target;
        return true;
      });

  auto* switchAction = page.findChild<QAction*>(QStringLiteral("switchFileScopeAction"));
  ASSERT_NE(switchAction, nullptr);
  switchAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Vehicle;
  }, 8000));
  ASSERT_TRUE(waitFor([&pngTargets]() { return pngTargets.size() == 1; }, 8000))
      << "切换车体文件成功后应弹出编辑点云图另存";
  EXPECT_TRUE(statusAtChooser.value(0).contains(QStringLiteral("已切换为车体文件")))
      << "点云图对话框打开前应先发布切换/保存结果："
      << statusAtChooser.value(0).toStdString();
  EXPECT_TRUE(QFileInfo::exists(pngTargets.value(0)));

  page.setLocalDirectoryChooser(
      [&localCopy](const QString&, QString* directory) {
        *directory = localCopy.path();
        return true;
      });
  switchAction->trigger();
  ASSERT_TRUE(waitFor([&page]() {
    return page.fileScope() == ant_ui::tool::JsonEditorPage::FileScope::Local;
  }, 8000));
  ASSERT_TRUE(waitFor([&pngTargets]() { return pngTargets.size() == 2; }, 8000))
      << "切换本机文件成功后应弹出编辑点云图另存";
  EXPECT_TRUE(statusAtChooser.value(1).contains(QStringLiteral("已切换为本机文件")))
      << "点云图对话框打开前应先发布切换/保存结果："
      << statusAtChooser.value(1).toStdString();
  EXPECT_TRUE(QFileInfo::exists(pngTargets.value(1)));
}

TEST(JsonEditorPage, LocalImportDialogsDefaultToExeDirectory)
{
  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }
  ant_ui::tool::JsonEditorPage page;
  page.resize(1200, 800);
  page.show();
  pumpEvents(100);
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();

  const QString exeDirectory =
      QFileInfo(QCoreApplication::applicationDirPath()).absolutePath();

  // 本机保存的默认文件名：map + 本地年月日时分秒（例如 map20261215_132102.zip）。
  QString seenSavePath;
  page.setMapArchiveSaveChooser([&seenSavePath](const MapSaveRequest& initial,
                                                MapSaveRequest*) {
    seenSavePath = initial.localPath;
    return false;  // 取消保存，只验证默认路径
  });

  // 需求 4：本机导入的默认起始目录也是 exe 目录。
  QString seenImportPath;
  page.setMapImportChooser([&seenImportPath](const MapImportRequest& initial,
                                             MapImportRequest*) {
    seenImportPath = initial.localPath;
    return false;  // 取消导入
  });

  auto* saveAction = page.findChild<QAction*>(QStringLiteral("saveMapAction"));
  ASSERT_NE(saveAction, nullptr);
  saveAction->trigger();
  pumpEvents(50);
  ASSERT_FALSE(seenSavePath.isEmpty()) << "保存前应先经过选择器";
  EXPECT_EQ(QFileInfo(seenSavePath).absolutePath(), exeDirectory)
      << "本机保存对话框默认应从 exe 目录开始";
  const QString defaultArchiveFileName = QFileInfo(seenSavePath).fileName();
  EXPECT_TRUE(QRegularExpression(QStringLiteral("^map\\d{8}_\\d{6}\\.zip$"))
                  .match(defaultArchiveFileName)
                  .hasMatch())
      << "保存地图默认文件名应为 map + yyyyMMdd_HHmmss + .zip："
      << defaultArchiveFileName.toStdString();
  EXPECT_TRUE(defaultArchiveFileName.endsWith(QStringLiteral(".zip")));

  auto* importMapAction = page.findChild<QAction*>(QStringLiteral("importMapAction"));
  ASSERT_NE(importMapAction, nullptr);
  importMapAction->trigger();
  pumpEvents(50);
  ASSERT_FALSE(seenImportPath.isEmpty()) << "导入前应先经过选择器";
  EXPECT_EQ(QDir::cleanPath(seenImportPath), QDir::cleanPath(exeDirectory))
      << "本机导入默认应从 exe 目录开始";
}

TEST(ShortcutCatalogTest, CoversEditorActionSet)
{
  const QVector<ant_ui::ui::ShortcutCatalogEntry>& catalog = ant_ui::ui::shortcutCatalog();
  for (const auto& descriptor : forklift_nav::EditorActionSet::descriptors())
  {
    for (const QKeySequence& sequence : descriptor.shortcuts)
    {
      bool found = false;
      for (const auto& entry : catalog)
      {
        if (entry.sequences.contains(sequence))
        {
          found = true;
          break;
        }
      }
      EXPECT_TRUE(found) << "一览/文档漏登记工具键位：" << descriptor.name.toStdString() << " "
                         << sequence.toString().toStdString();
    }
  }
}

TEST(ShortcutCatalogTest, ConflictsAreDocumented)
{
  const QVector<ant_ui::ui::ShortcutCatalogEntry>& catalog = ant_ui::ui::shortcutCatalog();
  const auto documented = [](const QString& condition) {
    return condition.contains(QStringLiteral("让位")) ||
           condition.contains(QStringLiteral("互斥")) ||
           condition.contains(QStringLiteral("双作用域"));
  };
  for (int i = 0; i < catalog.size(); ++i)
  {
    for (int j = i + 1; j < catalog.size(); ++j)
    {
      bool overlaps = false;
      for (const QKeySequence& sequence : catalog.at(i).sequences)
      {
        if (catalog.at(j).sequences.contains(sequence))
        {
          overlaps = true;
          break;
        }
      }
      if (!overlaps)
      {
        continue;
      }
      EXPECT_TRUE(documented(catalog.at(i).condition))
          << catalog.at(i).action.toStdString() << " 的重复键位没写明让位/互斥";
      EXPECT_TRUE(documented(catalog.at(j).condition))
          << catalog.at(j).action.toStdString() << " 的重复键位没写明让位/互斥";
    }
  }
}

TEST(ShortcutCatalogTest, GroupsAndRowsAreStable)
{
  const QVector<ant_ui::ui::ShortcutCatalogEntry>& catalog = ant_ui::ui::shortcutCatalog();
  // 行数与 docs/shortcuts.md §7.7.4 一致：新增/删除键位时三处要一起改。
  EXPECT_EQ(catalog.size(), 31);
  int withKeys = 0;
  for (const auto& entry : catalog)
  {
    if (!entry.keys.isEmpty())
    {
      ++withKeys;
    }
    EXPECT_FALSE(entry.action.isEmpty());
    EXPECT_FALSE(entry.context.isEmpty());
    EXPECT_FALSE(entry.condition.isEmpty());
    EXPECT_TRUE(ant_ui::ui::shortcutCatalogGroups().contains(entry.group))
        << entry.action.toStdString() << " 的分组不在 shortcutCatalogGroups() 里";
    // 键位展示与机器序列一一对应；鼠标手势只有展示文本、没有 QKeySequence。
    if (!entry.sequences.isEmpty())
    {
      EXPECT_EQ(entry.keys.size(), entry.sequences.size())
          << entry.action.toStdString() << " 的 keys/sequences 数量不一致";
    }
  }
  EXPECT_EQ(withKeys, 27);
  EXPECT_EQ(ant_ui::ui::shortcutCatalogGroups(),
            QStringList({QStringLiteral("文件"), QStringLiteral("编辑"), QStringLiteral("工具"),
                         QStringLiteral("视图"), QStringLiteral("控制")}));
}
TEST(ShortcutOverviewDialogTest, ReportsCatalogWithFilters)
{
  ant_ui::ui::ShortcutOverviewDialog dialog;
  const QVector<ant_ui::ui::ShortcutCatalogEntry>& catalog = ant_ui::ui::shortcutCatalog();

  // 搜索框必须是 AntInput（带放大镜按钮的开源组件本地化实现）。
  auto* search = dialog.findChild<ant_ui::ui::AntInput*>(QStringLiteral("shortcutSearchInput"));
  ASSERT_NE(search, nullptr) << "搜索框应为 AntInput";
  ASSERT_NE(search->searchButton(), nullptr) << "AntInput 缺少放大镜按钮";
  EXPECT_EQ(search->searchButton()->objectName(), QStringLiteral("antInputSearchButton"));

  // 初始就是全量，且不依赖 show()（窗口是参考卡，测试只查模型）。
  EXPECT_EQ(dialog.visibleRowCount(), catalog.size());
  const QStringList first = dialog.rowValues(0);
  ASSERT_EQ(first.size(), 5);
  EXPECT_EQ(first.at(0), QStringLiteral("文件"));
  EXPECT_EQ(first.at(1), QStringLiteral("新建地图"));
  EXPECT_EQ(first.at(2),
            QKeySequence(QKeySequence::New).toString(QKeySequence::NativeText));
  EXPECT_FALSE(first.at(3).isEmpty());
  EXPECT_FALSE(first.at(4).isEmpty());
  EXPECT_TRUE(dialog.rowValues(-1).isEmpty());
  EXPECT_TRUE(dialog.rowValues(9999).isEmpty());

  // 键位搜索：命中行必须真的含 Ctrl（大小写不敏感）。
  dialog.applyFilter(QStringLiteral("ctrl"));
  EXPECT_GT(dialog.visibleRowCount(), 0);
  EXPECT_LT(dialog.visibleRowCount(), catalog.size());
  for (int row = 0; row < dialog.visibleRowCount(); ++row)
  {
    const QString joined = dialog.rowValues(row).join(QStringLiteral(" "));
    EXPECT_TRUE(joined.contains(QStringLiteral("Ctrl"), Qt::CaseInsensitive))
        << "搜索 ctrl 后出现不含 Ctrl 的行：" << dialog.rowValues(row).at(1).toStdString();
  }

  // 语义搜索：动作/条件两列都参与匹配。搜「撤销」命中 3 行 ——
  // 「撤销」「撤销擦除」，以及条件写着「只改相机，不进撤销栈」的平面旋转画布。
  dialog.applyFilter(QStringLiteral("撤销"));
  ASSERT_EQ(dialog.visibleRowCount(), 3);
  EXPECT_EQ(dialog.rowValues(0).at(1), QStringLiteral("撤销"));
  EXPECT_EQ(dialog.rowValues(1).at(1), QStringLiteral("撤销擦除"));
  EXPECT_EQ(dialog.rowValues(2).at(1), QStringLiteral("平面旋转画布"));

  // 分组过滤与搜索是“与”关系。
  dialog.applyFilter(QString(), QStringLiteral("工具"));
  EXPECT_GT(dialog.visibleRowCount(), 0);
  for (int row = 0; row < dialog.visibleRowCount(); ++row)
  {
    EXPECT_EQ(dialog.rowValues(row).at(0), QStringLiteral("工具"));
  }

  // 空态 + 复位。
  dialog.applyFilter(QStringLiteral("zzz"));
  EXPECT_EQ(dialog.visibleRowCount(), 0);
  dialog.applyFilter(QString());
  EXPECT_EQ(dialog.visibleRowCount(), catalog.size());
}

TEST(VehiclePerceptionConfig, ParsesPongPathAndPlansFallback)
{
  using ant_ui::tool::planVehiclePerceptionConfig;
  using ant_ui::tool::parseVehiclePerceptionConfig;

  QJsonObject object;
  object.insert(QStringLiteral("path"),
                QStringLiteral("/home/robot/work/workspace/config/perception/runtime.yaml"));
  QJsonObject content;
  content.insert(QStringLiteral("perception_config"), object);
  EXPECT_EQ(parseVehiclePerceptionConfig(content),
            QStringLiteral("/home/robot/work/workspace/config/perception/runtime.yaml"));

  QJsonObject plain;
  plain.insert(QStringLiteral("perception_config"),
               QStringLiteral("/opt/robot/perception/runtime.yaml"));
  EXPECT_EQ(parseVehiclePerceptionConfig(plain),
            QStringLiteral("/opt/robot/perception/runtime.yaml"));

  QJsonObject relative;
  relative.insert(QStringLiteral("perception_config"),
                  QStringLiteral("workspace/config/perception/runtime.yaml"));
  EXPECT_TRUE(parseVehiclePerceptionConfig(relative).isEmpty());
  EXPECT_TRUE(parseVehiclePerceptionConfig(QJsonObject()).isEmpty());

  ant_ui::tool::VehiclePerceptionConfigPlan plan =
      planVehiclePerceptionConfig(QString(), QString(), true, true);
  EXPECT_TRUE(plan.remote);
  EXPECT_FALSE(plan.gatewayReported);
  EXPECT_EQ(plan.requestPath, QStringLiteral("workspace/config/perception/runtime.yaml"));
  EXPECT_EQ(plan.displayPath,
            QStringLiteral("~/work/workspace/config/perception/runtime.yaml"));

  plan = planVehiclePerceptionConfig(QString(), QStringLiteral("config/perception.yaml"),
                                     true, true);
  EXPECT_TRUE(plan.configuredUsed);
  EXPECT_EQ(plan.requestPath, QStringLiteral("config/perception.yaml"));
  EXPECT_EQ(plan.displayPath, QStringLiteral("~/work/config/perception.yaml"));

  plan = planVehiclePerceptionConfig(QString(), QStringLiteral("/opt/perception.yaml"),
                                     true, true);
  EXPECT_TRUE(plan.configuredUsed);
  EXPECT_EQ(plan.requestPath, QStringLiteral("/opt/perception.yaml"));

  plan = planVehiclePerceptionConfig(QStringLiteral("/home/robot/runtime.yaml"),
                                     QStringLiteral("config/ignored.yaml"), true, true);
  EXPECT_TRUE(plan.gatewayReported);
  EXPECT_FALSE(plan.configuredUsed);
  EXPECT_EQ(plan.requestPath, QStringLiteral("/home/robot/runtime.yaml"));

  plan = planVehiclePerceptionConfig(QString(), QStringLiteral("~/work/runtime.yaml"), true, true);
  EXPECT_TRUE(plan.invalidConfigured);
  EXPECT_EQ(plan.requestPath, QStringLiteral("workspace/config/perception/runtime.yaml"));

  plan = planVehiclePerceptionConfig(QString(), QString(), false, false);
  EXPECT_FALSE(plan.remote);
}

TEST(JsonEditorWidget, HostPerceptionProfileOverrideFailsClosed)
{
  ant_ui::tool::JsonEditorPage page;
  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);

  QString error;
  EXPECT_FALSE(editor->setPerceptionProfileYaml(QByteArray(), &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_TRUE(editor->perceptionProfileOverrideActive());
  EXPECT_EQ(editor->perceptionProfileIds(), QStringList() << QStringLiteral("default"));

  const QByteArray yaml =
      QByteArrayLiteral("business:\n"
                        "  route_profile_selection:\n"
                        "    profiles:\n"
                        "      - profile_id: host_fast\n"
                        "      - profile_id: host_slow\n");
  ASSERT_TRUE(editor->setPerceptionProfileYaml(yaml, &error)) << error.toStdString();
  EXPECT_TRUE(editor->perceptionProfileIds().contains(QStringLiteral("host_fast")));
  EXPECT_TRUE(editor->perceptionProfileIds().contains(QStringLiteral("host_slow")));

  editor->clearPerceptionProfileSource();
  EXPECT_FALSE(editor->perceptionProfileOverrideActive());
}

TEST(JsonEditorPage, LoadsPerceptionProfilesFromVehicleFs)
{
  using ant_ui::view::ConfigStore;
  ConfigStore::reset();
  QTemporaryDir remote;
  ASSERT_TRUE(remote.isValid());
  const QDir root(remote.path());
  ASSERT_TRUE(root.mkpath(QStringLiteral("custom/perception")));
  ASSERT_TRUE(root.mkpath(QStringLiteral("reported")));
  ASSERT_TRUE(writeFileBytes(root.filePath(QStringLiteral("custom/perception/runtime.yaml")),
                             QByteArrayLiteral("business:\n"
                                               "  route_profile_selection:\n"
                                               "    profiles:\n"
                                               "      - profile_id: configured_fast\n"
                                               "      - profile_id: configured_slow\n")));
  ASSERT_TRUE(writeFileBytes(root.filePath(QStringLiteral("reported/runtime.yaml")),
                             QByteArrayLiteral("business:\n"
                                               "  route_profile_selection:\n"
                                               "    profiles:\n"
                                               "      - profile_id: reported_fast\n")));
  ConfigStore::setValue(QStringLiteral("perception_profile_vehicle_path"),
                        QStringLiteral("custom/perception/runtime.yaml"));

  InProcessVehicleGateway gateway;
  QString gatewayError;
  ASSERT_TRUE(gateway.start(remote.path(), &gatewayError)) << gatewayError.toStdString();
  ant_ui::view::RemoteVehicleFs fs(gateway.client());
  gateway.enableDecodedResponsePipeline(&fs);

  ant_ui::tool::JsonEditorPage page;
  page.setVehicleFileSystem(&fs);
  page.setVehicleLinkState(true);
  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  EXPECT_TRUE(editor->perceptionProfileOverrideActive())
      << "连接车体后应先进入 fail-closed 覆盖态";

  page.refreshVehiclePerceptionProfiles(true);
  ASSERT_TRUE(waitFor(
      [editor]() { return editor->perceptionProfileIds().contains(QStringLiteral("configured_fast")); },
      8000))
      << "未读到 ant_ui.json 配置的车体路径";
  EXPECT_TRUE(editor->perceptionProfileIds().contains(QStringLiteral("configured_slow")));

  // An in-flight refresh must not swallow the refresh caused by showing the page.
  page.refreshVehiclePerceptionProfiles(true);
  ASSERT_TRUE(writeFileBytes(root.filePath(QStringLiteral("custom/perception/runtime.yaml")),
                            QByteArrayLiteral("business:\n"
                                              "  route_profile_selection:\n"
                                              "    profiles:\n"
                                              "      outdoor_low_speed:\n"
                                              "        version: 2\n"
                                              "        profile_id: outdoor_low_speed\n")));
  page.show();
  ASSERT_TRUE(waitFor([editor]() {
    return editor->perceptionProfileIds().contains(QStringLiteral("outdoor_low_speed"));
  }, 8000));
  EXPECT_TRUE(gateway.client()->connected());

  // pong 上报路径优先于 ant_ui.json 配置。
  page.setVehiclePerceptionConfig(root.filePath(QStringLiteral("reported/runtime.yaml")));
  ASSERT_TRUE(waitFor(
      [editor]() { return editor->perceptionProfileIds().contains(QStringLiteral("reported_fast")); },
      8000))
      << "pong 上报路径应优先";

  page.setVehicleLinkState(false);
  EXPECT_FALSE(editor->perceptionProfileOverrideActive());
  ConfigStore::reset();
}

TEST(JsonEditorPage, PerceptionProfileComboUsesConfiguredLocalFile)
{
  using ant_ui::view::ConfigStore;
  ConfigStore::reset();
  QTemporaryDir local;
  ASSERT_TRUE(local.isValid());
  const QString localPath = QDir(local.path()).filePath(QStringLiteral("runtime.yaml"));
  ASSERT_TRUE(writeFileBytes(localPath,
                             QByteArrayLiteral("business:\n"
                                               "  route_profile_selection:\n"
                                               "    profiles:\n"
                                               "      - profile_id: local_fast\n"
                                               "      - profile_id: local_slow\n")));
  ConfigStore::setValue(QStringLiteral("perception_profile_local_path"), localPath);

  const QString sample = sampleMapDirectory();
  if (!QDir(sample).exists())
  {
    GTEST_SKIP() << "样例地图不存在：" << sample.toStdString();
  }

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  pumpEvents(100);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  EXPECT_FALSE(editor->perceptionProfileOverrideActive());
  EXPECT_EQ(editor->perceptionProfileLocalPath(), QDir::cleanPath(localPath));
  EXPECT_TRUE(editor->perceptionProfileIds().contains(QStringLiteral("local_fast")))
      << "未连接车体时应读 ant_ui.json 配置的本机文件";

  QString routeKey;
  for (const auto& info : editor->routeInfos())
  {
    if (!info.key.isEmpty())
    {
      routeKey = info.key;
      break;
    }
  }
  ASSERT_FALSE(routeKey.isEmpty()) << "样例地图没有可修改的路线";

  bool sawCombo = false;
  QTimer poller;
  QObject::connect(&poller, &QTimer::timeout, [&]() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (dialog == nullptr)
    {
      return;
    }
    auto* combo = dialog->findChild<QComboBox*>(QStringLiteral("perceptionProfileCombo"));
    if (combo == nullptr)
    {
      return;
    }
    poller.stop();
    sawCombo = true;
    EXPECT_GE(combo->findText(QStringLiteral("local_fast")), 0);
    EXPECT_GE(combo->findText(QStringLiteral("local_slow")), 0);
    EXPECT_GE(combo->findText(QStringLiteral("自定义…")), 0);
    combo->setCurrentText(QStringLiteral("local_fast"));
    EXPECT_TRUE(editor->setPerceptionProfileYaml(
        QByteArrayLiteral("business: {route_profile_selection: {profiles: "
                          "{outdoor_low_speed: {version: 2, profile_id: outdoor_low_speed}}}}")));
    EXPECT_GE(combo->findText(QStringLiteral("outdoor_low_speed")), 0);
    EXPECT_EQ(combo->currentText(), QStringLiteral("local_fast"));
    EXPECT_FALSE(editor->setPerceptionProfileYaml(QByteArrayLiteral("["), nullptr, true));
    EXPECT_GE(combo->findText(QStringLiteral("outdoor_low_speed")), 0);
    dialog->reject();
  });
  poller.start(20);
  editor->showRouteProperties(routeKey);
  poller.stop();
  EXPECT_TRUE(sawCombo) << "没有打开带感知配置下拉的路线属性对话框";
  ConfigStore::reset();
}

TEST(JsonEditorPage, BatchRouteAvoidanceInputsUseTwoRows)
{
  const QString sample = sampleMapDirectory();
  ASSERT_FALSE(sample.isEmpty());
  ASSERT_TRUE(QDir(sample).exists()) << "样例地图不存在：" << sample.toStdString();

  ant_ui::tool::JsonEditorPage page;
  page.resize(1400, 900);
  page.show();
  QString error;
  ASSERT_TRUE(page.openDirectory(sample, &error)) << error.toStdString();
  pumpEvents(150);

  auto* editor = page.findChild<forklift_nav::JsonEditorWidget*>();
  ASSERT_NE(editor, nullptr);
  const QStringList nodeIds = firstNodeIds(sample, 3);
  ASSERT_EQ(nodeIds.size(), 3);
  editor->selectNodes(nodeIds);
  ASSERT_EQ(editor->selectedNodeIds().size(), 3);

  bool inspected = false;
  bool controlsPresent = false;
  bool topRowValid = false;
  bool bottomRowValid = false;
  bool belowValid = false;
  bool columnsAligned = false;
  bool valuesMatch = false;
  QTimer poller;
  QObject::connect(&poller, &QTimer::timeout, [&]() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if (dialog == nullptr)
    {
      return;
    }
    auto* avoidance =
        dialog->findChild<QWidget*>(QStringLiteral("batchAvoidanceEditor"));
    if (avoidance == nullptr)
    {
      return;
    }
    poller.stop();
    inspected = true;
    auto* left =
        avoidance->findChild<QDoubleSpinBox*>(QStringLiteral("avoidanceLeftSpin"));
    auto* right =
        avoidance->findChild<QDoubleSpinBox*>(QStringLiteral("avoidanceRightSpin"));
    auto* front =
        avoidance->findChild<QDoubleSpinBox*>(QStringLiteral("avoidanceFrontSpin"));
    auto* rear =
        avoidance->findChild<QDoubleSpinBox*>(QStringLiteral("avoidanceRearSpin"));
    controlsPresent = left != nullptr && right != nullptr && front != nullptr &&
                      rear != nullptr;
    if (controlsPresent)
    {
      const auto rectIn = [avoidance](QWidget* widget) {
        return QRect(widget->mapTo(avoidance, QPoint(0, 0)), widget->size());
      };
      const QRect leftRect = rectIn(left);
      const QRect rightRect = rectIn(right);
      const QRect frontRect = rectIn(front);
      const QRect rearRect = rectIn(rear);
      topRowValid = std::abs(leftRect.top() - rightRect.top()) <= 1 &&
                    leftRect.right() < rightRect.left();
      bottomRowValid = std::abs(frontRect.top() - rearRect.top()) <= 1 &&
                       frontRect.right() < rearRect.left();
      belowValid = frontRect.top() > leftRect.bottom() &&
                   rearRect.top() > rightRect.bottom();
      columnsAligned =
          std::abs(frontRect.left() - leftRect.left()) <= 1 &&
          std::abs(frontRect.right() - leftRect.right()) <= 1 &&
          std::abs(rearRect.left() - rightRect.left()) <= 1 &&
          std::abs(rearRect.right() - rightRect.right()) <= 1;
      valuesMatch = std::abs(left->value() - 0.3) < 1e-9 &&
                    std::abs(right->value() - 0.3) < 1e-9 &&
                    std::abs(front->value() - 1.0) < 1e-9 &&
                    std::abs(rear->value() - 0.5) < 1e-9;
    }
    dialog->reject();
  });
  poller.start(20);
  editor->showModifyStationPathsMenu(QPoint(40, 40));
  poller.stop();

  ASSERT_TRUE(inspected) << "没有打开批量修改路径属性对话框";
  ASSERT_TRUE(controlsPresent) << "避障配置缺少左/右/前/后输入框";
  EXPECT_TRUE(topRowValid) << "上排应为左、右且左在右左侧";
  EXPECT_TRUE(bottomRowValid) << "下排应为前、后且前在后左侧";
  EXPECT_TRUE(belowValid) << "前、后必须位于左、右下方";
  EXPECT_TRUE(columnsAligned) << "前与左、后与右的输入框应上下按列对齐";
  EXPECT_TRUE(valuesMatch) << "调整位置后方向数值仍须对应 left/right/front/rear";
}

TEST(JsonEditorPage, PointCloudExportDefaultNameAndDirectory)
{
  const QDateTime localTime(QDate(2026, 12, 17), QTime(9, 12, 8));
  EXPECT_EQ(ant_ui::tool::JsonEditorPage::pointCloudExportFileName(localTime),
            QStringLiteral("png20261217_091208.png"));
  EXPECT_TRUE(ant_ui::tool::JsonEditorPage::pointCloudExportFileName(QDateTime()).isEmpty());

  QTemporaryDir directory;
  ASSERT_TRUE(directory.isValid());
  QSettings settings;
  const QString key = QStringLiteral("deployTool/lastPointCloudExportDirectory");
  const bool hadValue = settings.contains(key);
  const QVariant previous = settings.value(key);

  settings.setValue(key, directory.path());
  settings.sync();
  EXPECT_EQ(QDir(ant_ui::tool::JsonEditorPage::pointCloudExportDirectory()).absolutePath(),
            QDir(directory.path()).absolutePath());

  // 目录被删除后回退到应用默认对话框目录，不返回已失效路径。
  settings.setValue(key, directory.filePath(QStringLiteral("does-not-exist")));
  settings.sync();
  const QString fallback =
      QDir(QCoreApplication::applicationDirPath()).exists()
          ? QDir(QCoreApplication::applicationDirPath()).absolutePath()
          : QDir::homePath();
  EXPECT_EQ(QDir(ant_ui::tool::JsonEditorPage::pointCloudExportDirectory()).absolutePath(),
            fallback);

  if (hadValue)
  {
    settings.setValue(key, previous);
  }
  else
  {
    settings.remove(key);
  }
  settings.sync();
}

int main(int argc, char** argv)
{
  // 常规 CI 冒烟固定 offscreen；截图模式保留调用方指定的平台，否则离屏平台没有
  // 系统字体，抓出来的中文会缺失。  if (qEnvironmentVariable("ANT_UI_CAPTURE_DIR").isEmpty())
  {
    qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    qputenv("ANT_UI_DISABLE_GL", QByteArrayLiteral("1"));
  }
  QApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  // 本文件大量用例覆盖 pointcloud_image_import_format=0 的现有导入逻辑；
  // 生产默认值是 1（只接收 pcd转png 生成的 PNG）。这里把旧逻辑固定为测试基线，
  // 格式=1 的用例在用例内用 ScopedConfigValue 临时切换并在析构时恢复。
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_image_import_format"),
                                      QStringLiteral("0"));
  return RUN_ALL_TESTS();
}
