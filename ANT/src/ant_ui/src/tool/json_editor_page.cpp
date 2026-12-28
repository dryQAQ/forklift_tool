#include "ant_ui/tool/json_editor_page.h"

#include <QAction>
#include <QActionGroup>
#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHash>
#include <QIcon>
#include <QImageReader>
#include <QImageWriter>
#include <QInputDialog>
#include <QColor>
#include <QMessageBox>
#include <QSaveFile>
#include <QScreen>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSize>
#include <QSizePolicy>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyleOptionToolButton>
#include <QTabBar>
#include <QTabWidget>
#include <QTextLayout>
#include <QTextOption>
#include <QTextEdit>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QToolTip>
#include <QUuid>
#include <QVariant>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <exception>
#include <iterator>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#include <yaml-cpp/yaml.h>

#include "ant_ui/tool/map_properties.h"
#include "ant_ui/tool/map_property_panel.h"
#include "ant_ui/tool/map_ruler_widget.h"
#include "ant_ui/tool/ndt_init_pose.h"
#include "ant_ui/ui/app_theme.h"
#include "ant_ui/tool/raster_eraser.h"
#include "ant_ui/tool/route_property_panel.h"
#include "ant_ui/tool/station_property_panel.h"
#include "ant_ui/tool/teleop_control_panel.h"
#include "ant_ui/tool/vehicle_signal_config_io.h"
#include "ant_ui/tool/vehicle_perception_config_io.h"
#include "ant_ui/ui/init_vehicle_pose_dialog.h"
#include "ant_ui/ui/point_cloud_transfer_progress_dialog.h"
#include "ant_ui/ui/operation_log_dialog.h"
#include "ant_ui/ui/vehicle_file_browser_dialog.h"
#include "ant_ui/ui/vehicle_icon_adjust_popup.h"
#include "ant_ui/ui/vehicle_realtime_info_dialog.h"
#include "ant_ui/ui/zone_station_dialog.h"
#include "ant_ui/storage/config_store.h"
#include "ant_ui/storage/zip_archive.h"
#include "ant_ui/teleop/teleop_types.h"
#include "ant_ui/view/map_image_layer.h"
#include "ant_ui/view/map_view.h"
#include "ant_ui/view/gl_map_view.h"
#include "ant_ui/view/font_settings.h"
#include "ant_ui/view/marker_types.h"
#include "ant_ui/view/marker_sink.h"
#include "ant_ui/view/point_cloud.h"
#include "ant_ui/view/point_cloud_grid_export.h"
#include "ant_ui/view/point_cloud_grid_export_worker.h"
#include "ant_ui/view/point_cloud_worker.h"
#include "ant_ui/storage/remote_fs.h"
#include "ant_ui/storage/remote_vehicle_fs.h"
#include "ant_ui/view/stl_mesh.h"
#include "ant_ui/view/viewport_image_export_job.h"

#include "forklift_nav_deploy/json/json_map_workspace.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/ui/dialogs/signal_config_dialog.h"
#include "forklift_nav_deploy/ui/editor_action_set.h"
#include "forklift_nav_deploy/ui/editor_log_widget.h"
#include "forklift_nav_deploy/ui/editor_point_cloud_controller.h"
#include "forklift_nav_deploy/ui/json_editor_widget.h"
#include "forklift_nav_deploy/ui/layout/editor_layout_manager.h"
#include "forklift_nav_deploy/ui/point_cloud_display_mode.h"
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"

#include <geometry_msgs/PoseStamped.h>
#include <ros/pose_sink.h>

namespace ant_ui
{
namespace tool
{
namespace
{

const QString kMapTopic = QStringLiteral("/forklift_nav_editor/json/map_markers");
const QString kOverlayTopic = QStringLiteral("/forklift_nav_editor/json/overlay_markers");
const QString kCurveTopic = QStringLiteral("/curve_preview_markers");
// RulerMeasureHandler 在工具里 advertise 的话题名（无前导斜杠，见 ruler_measure_handler.cpp）。
const QString kRulerTopic = QStringLiteral("ruler_measure_markers");

/**
 * @brief 「适应视图」优先车体时的取景半边长（米）。
 *
 * 取景框 16 m；Camera::focusOnRegion 再留 10% 边距 → 短边可见约 19 m，
 * 符合“10–20 m 视野”。2 m 长的车体在 1200×800 画布上约占 100 px，
 * 朝向清晰可辨。需要更近/更远时只改这一处。
 */
constexpr double kVehicleFitHalfSpanMeters = 8.0;

/**
 * @brief 区域站点圆形高亮的默认参数（config 缺键/非法时回退）。
 *
 * 用户需求：站点为圆心的圆形区域，半透明黑色闪烁，颜色可调并放在配置文件。
 * 直径仍按 station_size 的倍数放大（默认 3.2 × 0.12 m ≈ 0.38 m），暗态为亮态
 * 透明度的 1/4，周期由 display.zone_flash_period_ms 控制。
 */
constexpr double kDefaultZoneHighlightScale = 3.2;
constexpr double kDefaultZoneHighlightAlpha = 0.4;
constexpr float kZoneFlashLowFactor = 0.25f;
constexpr int kZoneCircleSegments = 64;
/** @brief 圆盘略抬高，避免与地面/点云共面导致深度测试闪烁。 */
constexpr double kZoneCircleZLift = 0.01;
const QString kDefaultZoneHighlightColor = QStringLiteral("#000000");
/** @brief 区域站点菜单两个快捷亮起对应的区域子类型（与新建区域对话框一致）。 */
constexpr int kDefaultToolbarIconSize = 44;
constexpr int kDefaultSidebarIconSize = 36;
/** @brief 左侧分组动作栏默认宽度（px）；可由配置文件 display.sidebar_width 覆盖。 */
constexpr int kDefaultSidebarWidth = 80;

int configuredSidebarWidth()
{
  const QString text = view::ConfigStore::value(QStringLiteral("sidebar_width")).trimmed();
  if (text.isEmpty())
  {
    return kDefaultSidebarWidth;
  }
  bool ok = false;
  const int value = text.toInt(&ok);
  if (!ok || value < 0)
  {
    qWarning().noquote()
        << QStringLiteral("显示配置 display.sidebar_width=%1 无效，使用默认 %2 px")
               .arg(text)
               .arg(kDefaultSidebarWidth);
    return kDefaultSidebarWidth;
  }
  // 0 表示默认；正整数不设上限。宽度只在配置文件中调整，页面内不提供拖动条或设置项。
  return value == 0 ? kDefaultSidebarWidth : value;
}

int sidebarButtonMinimumHeight(int iconPixels, int textPixels)
{
  return std::max(64, iconPixels + textPixels + 28);
}

/**
 * @brief 右侧「站点/路线」页的宽度范围（px）。
 *
 * 原实现把 280–420 写死在 propertyHost 上、初始宽度 300。按要求把宽度移入
 * display.station_route_panel_width：缺省/非法回退最小值 280，
 * 仍可拖动调整，但限制在上述最小/最大宽度内。
 */
constexpr int kStationRoutePanelMinWidth = 280;
constexpr int kStationRoutePanelMaxWidth = 640;
constexpr int kStationRoutePanelDefaultWidth = kStationRoutePanelMinWidth;

QString pointCloudLoadedFilesMessage(const QStringList& paths)
{
  QStringList shown;
  constexpr int kMaxShown = 8;
  for (int i = 0; i < paths.size() && i < kMaxShown; ++i)
  {
    shown.append(paths.at(i));
  }
  QString message = QStringLiteral("已加载点云文件：\n") + shown.join(QLatin1Char('\n'));
  if (paths.size() > kMaxShown)
  {
    message += QStringLiteral("\n…另有 %1 个文件（共 %2 个）")
                   .arg(paths.size() - kMaxShown)
                   .arg(paths.size());
  }
  return message;
}

/**
 * @brief 读取 deployment.button_* 的地图组按钮文案。
 *
 * 空串/缺省/只有空白时回退内置中文，旧配置没有这些键时行为不变。
 */
QString buttonLabel(const char* key, const QString& fallback)
{
  const QString text = view::ConfigStore::value(QString::fromLatin1(key), fallback).trimmed();
  return text.isEmpty() ? fallback : text;
}

/** @brief 读取 display 段的数值配置；缺键/非数字/非有限值回退，越界夹到范围内。 */
double displayNumber(const QString& key, double fallback, double minimum, double maximum)
{
  bool ok = false;
  const double value =
      view::ConfigStore::value(key, QString::number(fallback)).toDouble(&ok);
  if (!ok || !std::isfinite(value))
  {
    return fallback;
  }
  return qBound(minimum, value, maximum);
}

/** @brief 深色菜单：楼层/点云来源等侧栏下拉菜单统一使用。 */
const QString kDarkMenuStyle = QStringLiteral(
    "QMenu { color: #f0f0f0; background: #2f2f2f; border: 1px solid #666666; }"
    "QMenu::item { padding: 4px 22px; }"
    "QMenu::item:selected { background: #4a90d9; color: #ffffff; }");

/** @brief 工具栏图标统一从 :/icons 资源取白色 SVG。 */
QIcon faIcon(const char* name)
{
  return QIcon(QStringLiteral(":/icons/fa-%1.svg").arg(QString::fromLatin1(name)));
}

QByteArray sha256OfFile(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    return QByteArray();
  }
  return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

/** @brief 缓存根：可用 ANT_UI_CACHE_ROOT 覆盖，便于受限环境/便携测试。 */
QString cacheRootPath()
{
  const QString override = qEnvironmentVariable("ANT_UI_CACHE_ROOT");
  return override.isEmpty()
             ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
             : override;
}

/** @brief 文件对话框默认目录：exe 所在目录；极端情况下回退用户目录。 */
QString applicationDialogDirectory()
{
  const QString appDir = QCoreApplication::applicationDirPath();
  return QDir(appDir).exists() ? appDir : QDir::homePath();
}

const QString kPointCloudExportDirectoryKey =
    QStringLiteral("deployTool/lastPointCloudExportDirectory");

// ---- 连接车体后自动读取默认地图/点云 -------------------------------------
//
// 车体统一布局：fs_root=~/work 时地图在 MAPS/load、点云在 pointcloud_map；
// 默认 bus.yaml 的 fs_root=~/work/MAPS 时相对路径分别是 load、pointcloud_map。
// 候选都写成 fs_root 相对路径，网关会按自己的沙箱根解析，两种现场都成立。
const QStringList kAutoLoadMapDirectories = {QStringLiteral("MAPS/load"),
                                             QStringLiteral("load"), QString()};
const QStringList kAutoLoadPointCloudDirectories = {QStringLiteral("pointcloud_map"),
                                                    QStringLiteral("MAPS/pointcloud_map")};

/** @brief 目录项里是否同时有 JSON v2 地图必需的 meta.json / nodes.json。 */
bool looksLikeJsonMapDirectory(const QList<ant_ui::view::FileEntry>& entries)
{
  bool hasMeta = false;
  bool hasNodes = false;
  for (const ant_ui::view::FileEntry& entry : entries)
  {
    if (entry.isDirectory)
    {
      continue;
    }
    const QString name = QFileInfo(entry.path).fileName();
    if (name == QLatin1String("meta.json"))
    {
      hasMeta = true;
    }
    else if (name == QLatin1String("nodes.json"))
    {
      hasNodes = true;
    }
  }
  return hasMeta && hasNodes;
}

/**
 * @brief 车体目录列表里第一个非目录 .pcd（保持车体返回顺序）。
 *
 * 网关用 QDir::Name 排序；客户端不再按自己的规则重排，避免"第一个"与
 * 车体文件浏览器/现场看到的顺序不一致。
 */
QString firstPointCloudPath(const QList<ant_ui::view::FileEntry>& entries)
{
  for (const ant_ui::view::FileEntry& entry : entries)
  {
    if (entry.isDirectory)
    {
      continue;
    }
    if (QFileInfo(entry.path).suffix().compare(QStringLiteral("pcd"), Qt::CaseInsensitive) == 0)
    {
      return entry.path;
    }
  }
  return {};
}

/** @brief 状态栏显示：网关上报 fs_root 时拼绝对路径，否则显示 fs_root 相对路径。 */
QString displayRemoteDirectory(const QString& fsRoot, const QString& relative)
{
  if (relative.isEmpty())
  {
    return fsRoot.isEmpty() ? QStringLiteral("车体 fs_root 根目录") : fsRoot;
  }
  return fsRoot.isEmpty() ? relative : fsRoot + QLatin1Char('/') + relative;
}

/**
 * @brief 「初始化位置」文件（ndt_init_pose.yaml）的读写通道。
 *
 * 弹窗与启动时的位姿初始化共用：同一套路径规则、同一种“文件不存在=not-found”
 * 语义，避免两个入口读写到不同文件或对缺失文件给出不同结论。
 */
struct InitPoseIo
{
  QString displayPath;
  ui::InitVehiclePoseDialog::ReadFn read;
  ui::InitVehiclePoseDialog::WriteFn write;
};

InitPoseIo makeInitPoseIo(view::RemoteVehicleFs* fs, bool linked, const QString& fsRoot)
{
  const bool remote = linked && fs != nullptr;
  const NdtInitPoseLocation location = resolveNdtInitPoseLocation(fsRoot, remote);

  InitPoseIo io;
  io.displayPath = location.displayPath;
  if (remote)
  {
    // 网关上报了 fs_root 时优先用绝对路径：界面显示与截图一致，请求也更容易诊断。
    // 旧网关没有 fs_root：按相对路径读写，只要车体 fs_root 是 ~/work 就落到同一文件。
    io.read = [fs, path = location.requestPath](ui::InitVehiclePoseDialog::ReadCallback callback) {
      fs->readAsync(path, std::move(callback));
    };
    io.write = [fs, path = location.requestPath](
                   const QByteArray& content, const QByteArray& expectedHash,
                   ui::InitVehiclePoseDialog::WriteCallback callback) {
      fs->writeAtomicallyAsync(path, content, expectedHash, std::move(callback));
    };
    return io;
  }

  // 未连接车体：ant_ui 跑在车体上时就是车体文件；跑在笔记本上时明确是本机文件。
  const QString localPath = location.requestPath;
  auto localFs = std::make_shared<view::LocalFs>();
  io.read = [localFs, localPath](ui::InitVehiclePoseDialog::ReadCallback callback) {
    if (!QFileInfo::exists(localPath))
    {
      callback(false, QByteArray(), QStringLiteral("not-found"));
      return;
    }
    QString error;
    const QByteArray content = localFs->read(localPath, &error);
    callback(error.isEmpty(), content, error);
  };
  io.write = [localFs, localPath](const QByteArray& content, const QByteArray& expectedHash,
                                  ui::InitVehiclePoseDialog::WriteCallback callback) {
    QString error;
    const bool ok = localFs->writeAtomically(localPath, content, expectedHash, &error);
    callback(ok, error);
  };
  return io;
}

/**
 * @brief 按候选顺序找第一个满足 pick 的车体目录/文件。
 *
 * not-found 视为该候选不存在，继续下一个；其它错误（超时/沙箱越界/未连接）
 * 立即结束，避免在断链或 fs_root 配错时把每个候选都等一遍超时。
 *
 * @param pick 返回 true 表示命中；match 初始为候选目录，点云阶段可改成目录里的
 *             第一个 .pcd 路径。回调 done 最多触发一次。
 */
void resolveVehicleDirectory(
    ant_ui::view::RemoteVehicleFs* fs, const QStringList& candidates, int index,
    std::function<bool(const QList<ant_ui::view::FileEntry>&, QString* match)> pick,
    std::function<void(bool ok, const QString& match, const QString& error)> done)
{
  if (fs == nullptr || index >= candidates.size())
  {
    if (done)
    {
      done(false, QString(), QString());
    }
    return;
  }

  const QString candidate = candidates.at(index);
  fs->listEntriesAsync(
      candidate,
      [fs, candidates, index, candidate, pick, done](bool ok,
                                                     const QList<ant_ui::view::FileEntry>& entries,
                                                     const QString& error) {
        if (!ok)
        {
          if (error.contains(QStringLiteral("not-found")))
          {
            resolveVehicleDirectory(fs, candidates, index + 1, pick, done);
            return;
          }
          if (done)
          {
            done(false, QString(), error);
          }
          return;
        }
        QString match = candidate;
        if (pick && pick(entries, &match))
        {
          if (done)
          {
            done(true, match, QString());
          }
          return;
        }
        resolveVehicleDirectory(fs, candidates, index + 1, pick, done);
      });
}

// ---- 点云坐标系（“同一层却不在同一点”的判定基础）---------------------------
//
// JSON v2 地图一个文件可包含多个楼层，各楼层使用**各自独立的坐标帧**
// （样例 load 图三层分别位于 y≈+300 / y≈0 / y≈-197，整个文件 42.5 m × 502 m）。
// 导入点云沿用 PCD 原始坐标，本程序不做平移/旋转/换帧，所以“同一楼层”不等于
// “同一坐标系”。这里只在显示层把差异量化出来，不移动、不重挂任何数据。
constexpr double kPointCloudFrameToleranceMeters = 5.0;

/** @brief 从文档统计每层站点的 XY 包围盒；没有站点的楼层不出现。 */
QMap<int, ant_ui::view::XyBounds> floorNodeBounds(
    const forklift_nav::jsonv2::JsonMapDocument& document)
{
  QMap<int, ant_ui::view::XyBounds> bounds;
  for (const forklift_nav::jsonv2::JsonNode& node : document.nodes)
  {
    auto it = bounds.find(node.floor);
    if (it == bounds.end())
    {
      ant_ui::view::XyBounds fresh;
      fresh.valid = true;
      fresh.minX = fresh.maxX = node.position.x;
      fresh.minY = fresh.maxY = node.position.y;
      bounds.insert(node.floor, fresh);
      continue;
    }
    ant_ui::view::XyBounds& current = it.value();
    current.minX = std::min(current.minX, node.position.x);
    current.maxX = std::max(current.maxX, node.position.x);
    current.minY = std::min(current.minY, node.position.y);
    current.maxY = std::max(current.maxY, node.position.y);
  }
  return bounds;
}

/** @brief 把画布返回的两角点转成纯几何包围盒（顺序不敏感）。 */
ant_ui::view::XyBounds boundsFromCorners(const QPointF& first, const QPointF& second)
{
  ant_ui::view::XyBounds bounds;
  bounds.valid = true;
  bounds.minX = std::min(first.x(), second.x());
  bounds.maxX = std::max(first.x(), second.x());
  bounds.minY = std::min(first.y(), second.y());
  bounds.maxY = std::max(first.y(), second.y());
  return bounds;
}

/** @brief "X -10.4..23.3  Y -35.5..24.6"。 */
QString formatXyRange(const ant_ui::view::XyBounds& bounds)
{
  return QStringLiteral("X %1..%2  Y %3..%4")
      .arg(QString::number(bounds.minX, 'f', 1), QString::number(bounds.maxX, 'f', 1),
           QString::number(bounds.minY, 'f', 1), QString::number(bounds.maxY, 'f', 1));
}

/** @brief 米数；0.05 m 以下归零，避免显示 "-0.0 m"。 */
QString formatFrameMeters(double value)
{
  const double normalized = std::abs(value) < 0.05 ? 0.0 : value;
  return QStringLiteral("%1 m").arg(QString::number(normalized, 'f', 1));
}

/** @brief 楼层号列表 → "F1、F10"；exclude 用于排除当前层。 */
QString floorListText(const QList<int>& floors, int exclude = std::numeric_limits<int>::min())
{
  QStringList parts;
  for (int floor : floors)
  {
    if (floor == exclude)
    {
      continue;
    }
    parts << QStringLiteral("F%1").arg(floor);
  }
  return parts.join(QStringLiteral("、"));
}

constexpr double kRadiansToDegrees = 57.295779513082320876798154814105;

/** @brief `map_transforms.yaml` 的一条 transform（与工具 ROS 版同一格式）。 */
struct PointCloudYamlEntry
{
  QString from;
  bool hasFloor{false};
  int floor{0};
  ant_ui::view::PointCloudDisplayTransform transform;
  QStringList warnings;
};

/**
 * @brief 解析 `map_transforms.yaml` 的 `transforms` 序列。
 *
 * 每项：`from`（点云名，不含扩展名）、`floor`、`translation: [x,y,z]`、
 * `rotation: [qx,qy,qz,qw]`；`init_poses` 等字段忽略。
 * 平面画布只取绕 Z 的 yaw。条目之间互不影响：某条字段无效时只回退该条，
 * 不使其它有效条目一起失效。解析失败返回空列表并写 error（按"无配置"处理）。
 */
QList<PointCloudYamlEntry> parsePointCloudTransformYaml(const QByteArray& content,
                                                        QString* error)
{
  QList<PointCloudYamlEntry> entries;
  try
  {
    const YAML::Node root = YAML::Load(content.toStdString());
    const YAML::Node transforms = root["transforms"];
    if (!transforms || !transforms.IsSequence())
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("缺少 transforms 序列");
      }
      return entries;
    }

    for (const YAML::Node& node : transforms)
    {
      const YAML::Node from = node["from"];
      if (!from || !from.IsScalar())
      {
        continue;
      }
      PointCloudYamlEntry entry;
      entry.from = QString::fromStdString(from.as<std::string>()).trimmed();
      if (entry.from.isEmpty())
      {
        continue;
      }

      const YAML::Node floor = node["floor"];
      if (floor && !floor.IsNull())
      {
        if (floor.IsScalar())
        {
          try
          {
            entry.floor = floor.as<int>();
            entry.hasFloor = true;
          }
          catch (const std::exception&)
          {
            entry.warnings.append(QStringLiteral("floor 不是有效整数，改用当前楼层"));
          }
        }
        else
        {
          entry.warnings.append(QStringLiteral("floor 不是有效整数，改用当前楼层"));
        }
      }

      bool placementValid = true;
      double tx = 0.0;
      double ty = 0.0;
      double tz = 0.0;
      const YAML::Node translation = node["translation"];
      if (translation && !translation.IsNull())
      {
        if (translation.IsSequence() && translation.size() >= 3)
        {
          try
          {
            tx = translation[0].as<double>();
            ty = translation[1].as<double>();
            tz = translation[2].as<double>();
          }
          catch (const std::exception&)
          {
            placementValid = false;
            entry.warnings.append(QStringLiteral("translation 含无效数值，按原始坐标显示"));
          }
        }
        else
        {
          placementValid = false;
          entry.warnings.append(QStringLiteral("translation 不是 [x,y,z]，按原始坐标显示"));
        }
        if (!std::isfinite(tx) || !std::isfinite(ty) || !std::isfinite(tz))
        {
          placementValid = false;
          entry.warnings.append(QStringLiteral("translation 含非有限数值，按原始坐标显示"));
        }
      }

      double qx = 0.0;
      double qy = 0.0;
      double qz = 0.0;
      double qw = 1.0;
      const YAML::Node rotation = node["rotation"];
      if (rotation && !rotation.IsNull())
      {
        if (rotation.IsSequence() && rotation.size() >= 4)
        {
          try
          {
            qx = rotation[0].as<double>();
            qy = rotation[1].as<double>();
            qz = rotation[2].as<double>();
            qw = rotation[3].as<double>();
          }
          catch (const std::exception&)
          {
            placementValid = false;
            entry.warnings.append(QStringLiteral("rotation 含无效数值，按原始坐标显示"));
          }
        }
        else
        {
          placementValid = false;
          entry.warnings.append(QStringLiteral("rotation 不是 [qx,qy,qz,qw]，按原始坐标显示"));
        }
        if (!std::isfinite(qx) || !std::isfinite(qy) || !std::isfinite(qz) ||
            !std::isfinite(qw))
        {
          placementValid = false;
          entry.warnings.append(QStringLiteral("rotation 含非有限数值，按原始坐标显示"));
        }
      }
      double yaw = 0.0;
      if (placementValid)
      {
        const double norm = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
        if (!(norm > 1e-12) || !std::isfinite(norm))
        {
          placementValid = false;
          entry.warnings.append(QStringLiteral("rotation 四元数为零或无效，按原始坐标显示"));
        }
        else
        {
          qx /= norm;
          qy /= norm;
          qz /= norm;
          qw /= norm;
          // 平面画布只支持绕 Z 的 yaw。明显带 roll/pitch 时不能悄悄丢掉倾斜量，
          // 否则点云看似应用了偏移，实际仍会错位。
          const double zAxisZ = 1.0 - 2.0 * (qx * qx + qy * qy);
          if (std::abs(zAxisZ - 1.0) > 1e-5)
          {
            placementValid = false;
            entry.warnings.append(
                QStringLiteral("rotation 含 roll/pitch 倾斜，平面画布不支持，按原始坐标显示"));
          }
          else
          {
            yaw = std::atan2(2.0 * (qw * qz + qx * qy),
                             1.0 - 2.0 * (qy * qy + qz * qz));
          }
        }
      }

      if (placementValid)
      {
        entry.transform.dx = tx;
        entry.transform.dy = ty;
        entry.transform.dz = tz;
        entry.transform.yawRad = yaw;
        entry.transform.enabled = std::abs(tx) >= 5e-3 || std::abs(ty) >= 5e-3 ||
                                  std::abs(tz) >= 5e-3 || std::abs(yaw) >= 1e-6;
      }
      entries.append(entry);
    }

    // 同一个 from 命中多条时无法判断该用哪一条：不猜第一条，将所有重复项标记为
    // 不可用并回退原始坐标/当前楼层，同时保留警告供导入结果展示。
    QHash<QString, QList<int>> indexesByFrom;
    for (int i = 0; i < entries.size(); ++i)
    {
      indexesByFrom[entries.at(i).from.toCaseFolded()].append(i);
    }
    for (auto it = indexesByFrom.cbegin(); it != indexesByFrom.cend(); ++it)
    {
      if (it.value().size() <= 1)
      {
        continue;
      }
      for (int index : it.value())
      {
        PointCloudYamlEntry& entry = entries[index];
        entry.hasFloor = false;
        entry.transform = {};
        entry.warnings.append(
            QStringLiteral("from \"%1\" 在配置中重复，无法确定使用哪一条，按原始坐标和当前楼层导入")
                .arg(entry.from));
      }
    }
  }
  catch (const std::exception& ex)
  {
    if (error != nullptr)
    {
      *error = QString::fromUtf8(ex.what());
    }
  }
  return entries;
}

/** @brief 按点云文件名（不含扩展名、大小写不敏感）找 `from` 对应项。 */
const PointCloudYamlEntry* findPointCloudTransformEntry(
    const QList<PointCloudYamlEntry>& entries, const QString& fileName)
{
  const QFileInfo info(fileName);
  const QString base = info.completeBaseName();
  for (const PointCloudYamlEntry& entry : entries)
  {
    if (entry.from.compare(base, Qt::CaseInsensitive) == 0 ||
        entry.from.compare(info.fileName(), Qt::CaseInsensitive) == 0)
    {
      return &entry;
    }
  }
  return nullptr;
}

/** @brief 读 PCD 同目录的 `map_transforms.yaml`（每次导入都重读，改完即生效）。 */
QByteArray readLocalPointCloudTransformYaml(const QString& pcdPath, QString* yamlPath)
{
  const QString path =
      QDir(QFileInfo(pcdPath).absolutePath()).filePath(QStringLiteral("map_transforms.yaml"));
  if (yamlPath != nullptr)
  {
    *yamlPath = path;
  }
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    return QByteArray();
  }
  return file.readAll();
}

/** @brief 显示变换的简短描述（属性页/日志共用）。 */
QString pointCloudTransformSummary(const ant_ui::view::PointCloudDisplayTransform& transform)
{
  if (!transform.enabled)
  {
    return QStringLiteral("未变换（原始坐标）");
  }
  QString text = QStringLiteral("已应用配置偏移：平移 (%1, %2, %3) m")
                     .arg(QString::number(transform.dx, 'f', 1),
                          QString::number(transform.dy, 'f', 1),
                          QString::number(transform.dz, 'f', 1));
  if (std::abs(transform.yawRad) > 1e-6)
  {
    text += QStringLiteral("，旋转 %1°")
                .arg(QString::number(transform.yawRad * kRadiansToDegrees, 'f', 1));
  }
  return text + QStringLiteral("（仅显示）");
}

/** @brief 点云图层/状态文案里的楼层标签：0=全部楼层。 */
QString pointCloudFloorLabel(int floor)
{
  return floor > 0 ? QStringLiteral("F%1").arg(floor) : QStringLiteral("全部楼层");
}

/** @brief PNG+JSON 点云替代图层的数据（只用于 GUI 线程导入）。 */
struct PngPointCloudData
{
  QImage image;
  QRectF worldRect;
  double resolution{0.0};
  QString sourceLabel;
  QString metadataSource;
  qint64 expectedOccupiedPixels{-1};
  qint64 visiblePixels{0};
  int obstacleColor{0};
  int backgroundColor{255};
  bool hasColorHint{false};
  /** pcd转png 写入的最终画布配色；用于精确恢复点掩码，优先于明暗推断。 */
  bool hasCanvasColors{false};
  QColor canvasBackground;
  QColor canvasPointColor;
};

bool jsonNumberArray2(const QJsonValue& value, double* first, double* second)
{
  if (!value.isArray())
  {
    return false;
  }
  const QJsonArray array = value.toArray();
  if (array.size() < 2)
  {
    return false;
  }
  const double a = array.at(0).toDouble(std::numeric_limits<double>::quiet_NaN());
  const double b = array.at(1).toDouble(std::numeric_limits<double>::quiet_NaN());
  if (!std::isfinite(a) || !std::isfinite(b))
  {
    return false;
  }
  if (first != nullptr) *first = a;
  if (second != nullptr) *second = b;
  return true;
}

bool readFileBytes(const QString& path, QByteArray* bytes, QString* error)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("读取文件失败：%1（%2）").arg(path, file.errorString());
    }
    return false;
  }
  if (bytes != nullptr)
  {
    *bytes = file.readAll();
  }
  return true;
}

/** @brief deployment.pointcloud_image_import_format == 1：只接收 pcd转png 的 PNG。 */
bool pointCloudImageImportPngOnly()
{
  return ant_ui::view::ConfigStore::pointCloudImageImportFormat() == 1;
}

/**
 * @brief 点云图导入格式=1 时的逐文件准入校验；空串=允许，否则是中文拒绝原因。
 *
 * 只检查后缀与 PNG 内嵌元数据（不解码像素）；真正的完整解码/归一化仍在导入时进行。
 * displayName 非空时用于错误文案（车体导入的本地缓存文件名带内容哈希）。
 */
QString pointCloudPngOnlyRejection(const QString& path,
                                   const QString& displayName = QString())
{
  const QFileInfo info(path);
  const QString shownName =
      displayName.trimmed().isEmpty() ? info.fileName() : displayName.trimmed();
  if (info.suffix().compare(QStringLiteral("png"), Qt::CaseInsensitive) != 0)
  {
    return QStringLiteral("%1：点云图导入格式=1，只能接收由 pcd转png 生成的 PNG 图片")
        .arg(shownName);
  }
  QString detail;
  if (ant_ui::view::isPointCloudPngConversionImage(path, &detail))
  {
    return {};
  }
  return QStringLiteral("%1：点云图导入格式=1，只能接收由 pcd转png 生成的 PNG 图片（%2）")
      .arg(shownName, detail);
}

/**
 * @brief 解析 pcd2grid metadata JSON，得到 PNG 的世界矩形。
 *
 * 只依赖 `origin_lower_left_xy_m`、`resolution_m_per_pixel` 和图片实际尺寸；
 * `width_px`/`height_px` 存在时必须与图片一致。缺 origin/res 时回退到
 * `bounds_world_xy_m`（第三方导出常见）。
 */
bool parsePngSidecarJson(const QByteArray& jsonBytes, const QString& source,
                         const QSize& imageSize, PngPointCloudData* data,
                         QString* imageName, QString* error)
{
  if (data == nullptr || imageSize.width() <= 0 || imageSize.height() <= 0)
  {
    if (error != nullptr) *error = QStringLiteral("点云图图片尺寸无效");
    return false;
  }

  QJsonParseError parseError;
  const QJsonDocument document = QJsonDocument::fromJson(jsonBytes, &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("解析点云图坐标 JSON 失败（%1）：%2")
                   .arg(source, parseError.errorString());
    }
    return false;
  }
  const QJsonObject root = document.object();

  const auto checkDimension = [&](const QString& key, int actual) -> bool {
    if (!root.contains(key)) return true;
    const int value = root.value(key).toInt(-1);
    if (value <= 0 || value != actual)
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("JSON %1 为 %2，与图片宽度/高度不一致（图片 %3×%4）")
                     .arg(key)
                     .arg(value)
                     .arg(imageSize.width())
                     .arg(imageSize.height());
      }
      return false;
    }
    return true;
  };
  if (!checkDimension(QStringLiteral("width_px"), imageSize.width()) ||
      !checkDimension(QStringLiteral("height_px"), imageSize.height()))
  {
    return false;
  }

  double originX = 0.0;
  double originY = 0.0;
  bool hasOrigin = jsonNumberArray2(root.value(QStringLiteral("origin_lower_left_xy_m")),
                                    &originX, &originY);
  double resolution = root.value(QStringLiteral("resolution_m_per_pixel"))
                          .toDouble(std::numeric_limits<double>::quiet_NaN());
  if (!(resolution > 0.0) || !std::isfinite(resolution))
  {
    resolution = std::numeric_limits<double>::quiet_NaN();
  }

  // 缺少 origin/res 时用 bounds_world_xy_m：min 作为左下角，像素尺寸换算分辨率。
  if (!hasOrigin || !(resolution > 0.0))
  {
    const QJsonObject bounds = root.value(QStringLiteral("bounds_world_xy_m")).toObject();
    double minX = 0.0;
    double minY = 0.0;
    double maxX = 0.0;
    double maxY = 0.0;
    if (jsonNumberArray2(bounds.value(QStringLiteral("min")), &minX, &minY) &&
        jsonNumberArray2(bounds.value(QStringLiteral("max")), &maxX, &maxY) &&
        maxX > minX && maxY > minY)
    {
      if (!hasOrigin)
      {
        originX = minX;
        originY = minY;
        hasOrigin = true;
      }
      if (!(resolution > 0.0))
      {
        resolution = (maxX - minX) / static_cast<double>(imageSize.width());
      }
    }
  }

  if (!hasOrigin || !(resolution > 0.0) || !std::isfinite(originX) ||
      !std::isfinite(originY))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("JSON 缺少有效 origin_lower_left_xy_m / "
                              "resolution_m_per_pixel（%1）")
                   .arg(source);
    }
    return false;
  }

  const QRectF worldRect(originX, originY,
                         static_cast<double>(imageSize.width()) * resolution,
                         static_cast<double>(imageSize.height()) * resolution);
  if (!worldRect.isValid() || !std::isfinite(worldRect.width()) ||
      !std::isfinite(worldRect.height()) || worldRect.width() <= 0.0 ||
      worldRect.height() <= 0.0)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("JSON 换算出的世界矩形无效（%1）").arg(source);
    }
    return false;
  }

  if (imageName != nullptr)
  {
    *imageName = root.value(QStringLiteral("image")).toString().trimmed();
  }
  data->worldRect = worldRect;
  data->resolution = resolution;

  const QJsonObject colors = root.value(QStringLiteral("colors")).toObject();
  if (!colors.isEmpty())
  {
    const double obstacle = colors.value(QStringLiteral("obstacle")).toDouble(-1.0);
    const double background = colors.value(QStringLiteral("background")).toDouble(-1.0);
    if (obstacle >= 0.0 && obstacle <= 255.0)
    {
      data->obstacleColor = static_cast<int>(obstacle);
      data->hasColorHint = true;
    }
    if (background >= 0.0 && background <= 255.0)
    {
      data->backgroundColor = static_cast<int>(background);
      data->hasColorHint = true;
    }
  }
  const QJsonValue occupied = root.value(QStringLiteral("occupied_pixels"));
  if (occupied.isDouble())
  {
    data->expectedOccupiedPixels = static_cast<qint64>(occupied.toDouble(-1.0));
  }
  return true;
}

/** @brief 把 PNG 规范成点云图使用的 RGBA 点图（背景透明、保留点不透明）。 */
bool normalizePngAlphaImage(const QImage& source, PngPointCloudData* data,
                            QString* error)
{
  if (source.isNull() || source.width() <= 0 || source.height() <= 0)
  {
    if (error != nullptr) *error = QStringLiteral("点云图图片为空或尺寸无效");
    return false;
  }

  const bool sourceHasAlpha = source.hasAlphaChannel();
  QImage rgba = source.convertToFormat(QImage::Format_RGBA8888);
  if (rgba.isNull())
  {
    if (error != nullptr) *error = QStringLiteral("点云图图片无法转换为 RGBA 点图");
    return false;
  }

  // pcd2grid 默认黑=障碍、白=背景；JSON colors 给出相反约定时按 colors 处理。
  bool darkIsObstacle = true;
  if (data != nullptr && data->hasColorHint)
  {
    if (data->obstacleColor >= 128 && data->backgroundColor < 128)
    {
      darkIsObstacle = false;
    }
    else if (data->obstacleColor < 128)
    {
      darkIsObstacle = true;
    }
  }
  const bool useCanvasColors = data != nullptr && data->hasCanvasColors;
  const QColor canvasBackground =
      useCanvasColors && data->canvasBackground.isValid() ? data->canvasBackground
                                                          : QColor(Qt::white);
  const QColor canvasPoint =
      useCanvasColors && data->canvasPointColor.isValid()
          ? data->canvasPointColor
          : view::defaultPointCloudColor();
  const int pointAlpha = canvasPoint.alpha();
  const int styleRed = (canvasPoint.red() * pointAlpha +
                        canvasBackground.red() * (255 - pointAlpha) + 127) /
                       255;
  const int styleGreen = (canvasPoint.green() * pointAlpha +
                          canvasBackground.green() * (255 - pointAlpha) + 127) /
                         255;
  const int styleBlue = (canvasPoint.blue() * pointAlpha +
                         canvasBackground.blue() * (255 - pointAlpha) + 127) /
                        255;

  qint64 visible = 0;
  for (int y = 0; y < rgba.height(); ++y)
  {
    unsigned char* line = rgba.scanLine(y);
    for (int x = 0; x < rgba.width(); ++x)
    {
      unsigned char* pixel = line + x * 4;
      const int luma =
          (pixel[0] * 299 + pixel[1] * 587 + pixel[2] * 114) / 1000;
      int alpha = 0;
      if (useCanvasColors)
      {
        // pcd转png 输出是不透明的「画布底色 + 点云颜色」。按内嵌配色精确恢复
        // 原始点掩码，不能用明暗推断（浅色点画在浅底上会被误判为背景）。
        alpha = (pixel[0] == styleRed && pixel[1] == styleGreen &&
                 pixel[2] == styleBlue)
                    ? 255
                    : 0;
      }
      else if (sourceHasAlpha)
      {
        alpha = pixel[3];
      }
      else
      {
        alpha = darkIsObstacle ? 255 - luma : luma;
      }
      if (alpha < 0) alpha = 0;
      if (alpha > 255) alpha = 255;
      pixel[0] = 255;
      pixel[1] = 255;
      pixel[2] = 255;
      pixel[3] = static_cast<unsigned char>(alpha);
      if (alpha > 0)
      {
        ++visible;
      }
    }
  }
  if (visible <= 0)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("图片没有可见像素（全白或全透明），无法作为点云图");
    }
    return false;
  }

  if (data != nullptr)
  {
    data->image = rgba;
    data->visiblePixels = visible;
  }
  return true;
}

/** @brief 从 PNG 内嵌文本读取世界矩形（本程序保存编辑点云 PNG 时写入）。 */
bool parsePngEmbeddedWorldRect(const QString& text, const QSize& imageSize,
                               PngPointCloudData* data, QString* error)
{
  QRectF worldRect;
  double resolution = 0.0;
  if (!ant_ui::view::parsePointCloudPngWorldRect(text, imageSize, &worldRect,
                                                 &resolution, error))
  {
    return false;
  }
  if (data != nullptr)
  {
    data->worldRect = worldRect;
    data->resolution = resolution;
  }
  return true;
}

/**
 * @brief 读取 PNG+JSON，生成可直接写入画布的 RGBA 点图数据。
 *
 * jarBytes 为空时读取 PNG 内嵌元数据；JSON 中 `image` 字段存在时必须是同一 PNG。
 */
bool loadPngPointCloudData(const QString& pngPath, const QString& sourcePngName,
                           const QByteArray& jsonBytes, const QString& jsonSource,
                           PngPointCloudData* data, QString* error)
{
  if (data == nullptr || pngPath.trimmed().isEmpty())
  {
    if (error != nullptr) *error = QStringLiteral("点云图图片路径为空");
    return false;
  }
  const QString originalName =
      sourcePngName.trimmed().isEmpty() ? QFileInfo(pngPath).fileName()
                                        : QFileInfo(sourcePngName).fileName();

  if (pointCloudImageImportPngOnly())
  {
    const QString rejection = pointCloudPngOnlyRejection(pngPath, originalName);
    if (!rejection.isEmpty())
    {
      if (error != nullptr)
      {
        *error = rejection;
      }
      return false;
    }
  }

  QImageReader reader(pngPath);
  reader.setDecideFormatFromContent(true);
  if (!reader.canRead())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法读取点云图图片：%1（%2）")
                   .arg(pngPath, reader.errorString());
    }
    return false;
  }
  const QSize imageSize = reader.size();
  if (imageSize.width() <= 0 || imageSize.height() <= 0)
  {
    if (error != nullptr) *error = QStringLiteral("点云图图片尺寸无效：%1").arg(pngPath);
    return false;
  }
  // QImageReader 的 PNG 插件只在 read() 前填充 text()；解码后再取会得到空串。
  const QString embeddedWorldRect = reader.text(QStringLiteral("ant_ui.world_rect_m"));
  const QString embeddedColors =
      reader.text(QStringLiteral("ant_ui.point_cloud_colors"));
  const QImage source = reader.read();
  if (source.isNull())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("解码点云图图片失败：%1（%2）")
                   .arg(pngPath, reader.errorString());
    }
    return false;
  }

  QString imageName;
  if (!jsonBytes.trimmed().isEmpty())
  {
    if (!parsePngSidecarJson(jsonBytes, jsonSource, imageSize, data, &imageName, error))
    {
      return false;
    }
    data->metadataSource = jsonSource;
  }
  else
  {
    if (!parsePngEmbeddedWorldRect(embeddedWorldRect, imageSize, data, error))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("%1；请同时选择与图片同名的坐标 JSON，"
                                "或使用 pcd转png 生成的 PNG").arg(*error);
      }
      return false;
    }
    data->metadataSource = QStringLiteral("PNG 内嵌元数据");
  }

  if (!imageName.isEmpty())
  {
    const QString expected = QFileInfo(imageName).fileName();
    if (!expected.isEmpty() &&
        expected.compare(originalName, Qt::CaseInsensitive) != 0)
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("JSON 的 image 字段为 %1，与所选 PNG %2 不一致")
                     .arg(imageName, originalName);
      }
      return false;
    }
  }

  if (!embeddedColors.trimmed().isEmpty())
  {
    QColor embeddedBackground;
    QColor embeddedPoint;
    if (!ant_ui::view::parsePointCloudPngColors(embeddedColors, &embeddedBackground,
                                                &embeddedPoint, error))
    {
      return false;
    }
    data->hasCanvasColors = true;
    data->canvasBackground = embeddedBackground;
    data->canvasPointColor = embeddedPoint;
  }

  if (!normalizePngAlphaImage(source, data, error))
  {
    return false;
  }
  data->sourceLabel = originalName;
  return true;
}

/** @brief 同目录同名 JSON（PNG 坐标系）。 */
QString pngSidecarPath(const QString& pngPath)
{
  const QFileInfo info(pngPath);
  return info.dir().filePath(info.completeBaseName() + QStringLiteral(".json"));
}

/** @brief JSON 的 image 字段（只取文件名，限制在同目录）。 */
QString pngImageNameFromJson(const QByteArray& jsonBytes, const QString& source,
                             QString* error)
{
  QJsonParseError parseError;
  const QJsonDocument document = QJsonDocument::fromJson(jsonBytes, &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("解析点云图坐标 JSON 失败（%1）：%2")
                   .arg(source, parseError.errorString());
    }
    return {};
  }
  const QString image =
      document.object().value(QStringLiteral("image")).toString().trimmed();
  if (image.isEmpty())
  {
    return {};
  }
  const QString fileName = QFileInfo(image).fileName();
  if (fileName.isEmpty() || fileName == QStringLiteral(".") ||
      fileName == QStringLiteral(".."))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("JSON 的 image 字段无效：%1").arg(image);
    }
    return {};
  }
  return fileName;
}

/** @brief 保存地图压缩包的默认文件名：map + 本地时间（年月日+时分秒），如 map20261215_132102.zip。 */
QString defaultMapArchiveFileName()
{
  const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
  return QStringLiteral("map%1.zip").arg(stamp);
}

/** @brief 按给定颜色重绘单色 SVG 图标；完整图标由下方按钮级封装生成。 */
QIcon tintedThemeIcon(const QIcon& source, const QColor& foreground, const QColor& disabled,
                      const QSize& logicalSize)
{
  QIcon result;
  if (source.isNull())
  {
    return result;
  }
  const auto tint = [](const QPixmap& sourcePixmap, const QColor& color) {
    if (sourcePixmap.isNull())
    {
      return sourcePixmap;
    }
    QPixmap tinted(sourcePixmap.size());
    tinted.fill(Qt::transparent);
    QPainter painter(&tinted);
    painter.drawPixmap(0, 0, sourcePixmap);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(tinted.rect(), color);
    return tinted;
  };
  const QSize size = logicalSize.isValid() ? logicalSize : QSize(24, 24);
  const QPixmap normal = tint(source.pixmap(size, QIcon::Normal), foreground);
  const QPixmap off = tint(source.pixmap(size, QIcon::Disabled), disabled);
  if (!normal.isNull())
  {
    result.addPixmap(normal, QIcon::Normal, QIcon::Off);
    result.addPixmap(normal, QIcon::Normal, QIcon::On);
    result.addPixmap(normal, QIcon::Active, QIcon::Off);
    result.addPixmap(normal, QIcon::Active, QIcon::On);
  }
  if (!off.isNull())
  {
    result.addPixmap(off, QIcon::Disabled, QIcon::Off);
    result.addPixmap(off, QIcon::Disabled, QIcon::On);
  }
  return result;
}

/** @brief 按按钮所属区域取当前配色，重绘其着色图标。 */
void refreshThemedToolButtonIcon(QToolButton* button)
{
  if (button == nullptr)
  {
    return;
  }
  const QIcon source = button->property("themeSourceIcon").value<QIcon>();
  if (source.isNull())
  {
    return;
  }
  QColor foreground;
  QColor disabled;
  if (button->property("themeIconRegion").toString() == QStringLiteral("sidebar"))
  {
    const ui::RegionPalette palette = ui::toolSidebarPalette();
    foreground = palette.foreground;
    disabled = palette.disabled;
  }
  else
  {
    const ui::RegionPalette palette = ui::toolActionBarPalette();
    foreground = palette.foreground;
    disabled = palette.disabled;
  }
  const QIcon icon =
      tintedThemeIcon(source, foreground, disabled, button->iconSize());
  if (!icon.isNull())
  {
    button->setIcon(icon);
  }
}

/**
 * @brief 第一次为按钮保存原始白色图标，并挂钩动作状态变化；之后每次重绘都复用
 * 原始图标，避免换肤后把已着色图标再次当源图导致颜色越染越暗。
 */
void prepareThemedToolButton(QToolButton* button, const QString& region)
{
  if (button == nullptr)
  {
    return;
  }
  if (!button->property("themeSourceIcon").isValid())
  {
    const QIcon source = button->icon();
    if (source.isNull())
    {
      return;
    }
    button->setProperty("themeSourceIcon", QVariant::fromValue(source));
  }
  button->setProperty("themeIconRegion", region);
  refreshThemedToolButtonIcon(button);
  if (QAction* action = button->defaultAction())
  {
    if (!button->property("themeIconHook").toBool())
    {
      QObject::connect(action, &QAction::changed, button,
                       [button]() { refreshThemedToolButtonIcon(button); });
      button->setProperty("themeIconHook", true);
    }
  }
}

// ---------------------------------------------------------------------------
// 左侧动作栏按钮：文字按可用宽度换行，不做省略
// ---------------------------------------------------------------------------

/**
 * @brief 侧栏按钮内容区相对按钮矩形的内缩（px）。
 *
 * 必须与 buildSidebar() / applyChromeTheme() 里
 * `QToolButton[role="toolSidebarButton"]` 的 border:1px + padding:7px 4px 保持一致：
 * 自定义绘制按这个内缩计算图标与换行文字的可用宽度。
 */
constexpr int kSidebarButtonBorderPixels = 1;
constexpr int kSidebarButtonPaddingHPixels = 4;
constexpr int kSidebarButtonPaddingVPixels = 7;
/** @brief 图标顶部与原 ToolButtonTextUnderIcon 一致的 2px 居中留白。 */
constexpr int kSidebarIconTopInsetPixels = 2;
/** @brief 图标与文字之间的间距（原图标盒高 icon+4，再 -1）。 */
constexpr int kSidebarIconTextGapPixels = 3;
/** @brief 多行文字的行间距（单行不加）。 */
constexpr int kSidebarTextLineGapPixels = 2;

/** @brief 按按钮宽度得到样式内容区宽度（侧栏默认 80px 宽时内容区为 54px）。 */
int sidebarButtonContentWidth(int buttonWidth)
{
  return std::max(1, buttonWidth - 2 * (kSidebarButtonBorderPixels + kSidebarButtonPaddingHPixels));
}

QTextOption sidebarTextWrapOption()
{
  QTextOption option;
  option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
  return option;
}

/**
 * @brief 把按钮文字变成用于折行的显示文字。
 *
 * 「楼层：1楼」在 54px 的窄内容区里若交给 QTextLayout 贪心断行会变成
 * 「楼层：1 / 楼」，把数字和量词拆开。这里在整行放不下、且全角冒号前的部分
 * 自己放得下时，优先在冒号后换行，得到「楼层： / 1楼」；其余文案原样交给
 * QTextLayout 按宽度折行。没有标点的短文案若贪心折行后末行只剩一个字
 * （如「初始化位 / 置」），把首行最后一个字挪到下一行（「初始化 / 位置」）。
 * 只影响绘制，button->text()/QAction 文案保持不变。
 */
QString sidebarDisplayTextForWidth(const QString& text, const QFont& font, int maxWidth)
{
  const QFontMetrics metrics(font);
  if (metrics.horizontalAdvance(text) <= maxWidth)
  {
    return text;
  }

  const int colon = text.lastIndexOf(QChar(0xFF1A));
  if (colon >= 0 && colon + 1 < text.size())
  {
    const QString head = text.left(colon + 1);
    if (metrics.horizontalAdvance(head) <= maxWidth)
    {
      return head + QLatin1Char('\n') + text.mid(colon + 1);
    }
  }

  // 纯文字（无标点）且贪心折成 2 行时，若末行只剩 1 个字则重新均分为两行。
  static const QString kPunctuation = QStringLiteral("：:，,。.、；;！!？?（）()【】[]");
  bool hasPunctuation = false;
  for (const QChar ch : text)
  {
    if (kPunctuation.contains(ch))
    {
      hasPunctuation = true;
      break;
    }
  }
  if (!hasPunctuation && text.size() >= 4)
  {
    QTextLayout probe(text, font);
    probe.setTextOption(sidebarTextWrapOption());
    probe.beginLayout();
    int lineCount = 0;
    int firstLineLength = 0;
    int lastLineLength = 0;
    while (true)
    {
      QTextLine line = probe.createLine();
      if (!line.isValid())
      {
        break;
      }
      line.setLineWidth(maxWidth);
      if (lineCount == 0)
      {
        firstLineLength = line.textLength();
      }
      lastLineLength = line.textLength();
      ++lineCount;
    }
    probe.endLayout();
    if (lineCount == 2 && lastLineLength == 1 && firstLineLength >= 3)
    {
      // 只把首行最后一个字挪下去（例：「避障范围显 / 示」→「避障范围 / 显示」），
      // 比机械地对半分更保留原文语序（「初始化位 / 置」→「初始化 / 位置」）。
      const int split = firstLineLength - 1;
      const QString head = text.left(split);
      const QString tail = text.mid(split);
      if (metrics.horizontalAdvance(head) <= maxWidth &&
          metrics.horizontalAdvance(tail) <= maxWidth)
      {
        return head + QLatin1Char('\n') + tail;
      }
    }
  }

  return text;
}

/**
 * @brief 侧栏按钮文字的折行布局：按给定行宽折行，支持硬换行（'\n'）。
 *
 * QTextLayout 本身不把 '\n' 当强制换行（只按宽度贪心折行），所以这里按
 * '\n' 拆成多段各自布局后纵向拼接。heightForWidth() 与 paintEvent() 共用
 * 这一套参数，保证计算出的按钮高度与真正画出来的行数一致（不省略、不裁字）。
 */
class SidebarTextLayout
{
public:
  SidebarTextLayout(const QString& displayText, const QFont& font, int lineWidth)
  {
    const QStringList paragraphs = displayText.split(QLatin1Char('\n'));
    for (const QString& paragraph : paragraphs)
    {
      std::unique_ptr<QTextLayout> layout(new QTextLayout(paragraph, font));
      layout->setTextOption(sidebarTextWrapOption());
      layout->beginLayout();
      while (true)
      {
        QTextLine line = layout->createLine();
        if (!line.isValid())
        {
          break;
        }
        line.setLineWidth(lineWidth);
        if (lineCount_ > 0)
        {
          height_ += kSidebarTextLineGapPixels;
        }
        line.setPosition(QPointF(0.0, height_));
        height_ += line.height();
        ++lineCount_;
      }
      layout->endLayout();
      layouts_.push_back(std::move(layout));
    }
  }

  qreal height() const { return height_; }

  /** @brief 逐行水平居中绘制；top 为第一行的顶边（widget 坐标）。 */
  void draw(QPainter* painter, const QRect& content, qreal top) const
  {
    painter->save();
    for (const std::unique_ptr<QTextLayout>& layout : layouts_)
    {
      for (int i = 0; i < layout->lineCount(); ++i)
      {
        const QTextLine line = layout->lineAt(i);
        const qreal x =
            content.left() + (content.width() - line.naturalTextWidth()) / 2.0;
        line.draw(painter, QPointF(x, top));
      }
    }
    painter->restore();
  }

private:
  std::vector<std::unique_ptr<QTextLayout>> layouts_;
  qreal height_{0.0};
  int lineCount_{0};
};

/**
 * @brief 左侧动作栏按钮：图标在上、文字在下，文字按按钮宽度换行而不省略。
 *
 * QToolButton 的 ToolButtonTextUnderIcon 只会画单行并在放不下时用「…」省略
 * （窄侧栏下「楼层：x楼」「避障范围显示」「快速添加站点」都会被截断）。
 * 这里保留 QToolButton 的菜单/勾选/悬停/快捷键行为，只重写绘制与高度：
 *   - 仍先交给 QStyleSheetStyle 画底板、hover/checked/disabled 配色；
 *   - 图标按原位置与尺寸自绘；
 *   - 文字用 QTextLayout 按内容区宽度折行、逐行水平居中绘制，绝不省略；
 *   - heightForWidth() 返回折行后的高度，由外层 QVBoxLayout 把按钮撑高；
 *     侧栏变宽（display.sidebar_width）时自动回到单行，变窄时自动多行。
 *   - 菜单箭头（原 ::menu-indicator）改为自绘在图标右侧、与图标垂直居中，
 *     避免多行按钮的箭头落到文字行上。
 */
class SidebarToolButton : public QToolButton
{
public:
  explicit SidebarToolButton(QWidget* parent = nullptr) : QToolButton(parent)
  {
    setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    QSizePolicy policy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
  }

  bool hasHeightForWidth() const override { return true; }

  int heightForWidth(int width) const override
  {
    const int contentWidth = sidebarButtonContentWidth(width);
    const SidebarTextLayout layout(
        sidebarDisplayTextForWidth(text(), font(), contentWidth), font(), contentWidth);
    const qreal textHeight = layout.height();

    const int iconHeight = icon().isNull() ? 0 : iconSize().height();
    const int textHeightPixels = text().isEmpty() ? 0 : qCeil(textHeight);
    const int iconGap =
        (iconHeight > 0 && textHeightPixels > 0) ? kSidebarIconTextGapPixels : 0;
    const int contentHeight =
        (iconHeight > 0 ? kSidebarIconTopInsetPixels + iconHeight : 0) + iconGap +
        textHeightPixels;
    const int chrome =
        2 * (kSidebarButtonBorderPixels + kSidebarButtonPaddingVPixels);
    return chrome + contentHeight;
  }

  QSize sizeHint() const override
  {
    const int width = this->width() > 0 ? this->width() : 80;
    return QSize(0, heightForWidth(width));
  }

  QSize minimumSizeHint() const override { return QSize(0, 0); }

protected:
  void changeEvent(QEvent* event) override
  {
    QToolButton::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
    {
      updateGeometry();
    }
  }

  void paintEvent(QPaintEvent*) override
  {
    QPainter painter(this);
    QStyleOptionToolButton opt;
    initStyleOption(&opt);
    const QString label = opt.text;
    const bool hasMenu =
        (opt.features & QStyleOptionToolButton::HasMenu) != 0 ||
        (defaultAction() != nullptr && defaultAction()->menu() != nullptr);

    // 交给样式画按钮底板（hover/checked/disabled/border）；清空文字与图标后
    // 默认的 ToolButtonTextUnderIcon 绘制不会画内容，也就不会出现省略号。
    // 同时不把 HasMenu 交给样式：菜单箭头下面由本类自绘（与图标垂直居中）。
    opt.features &= ~QStyleOptionToolButton::HasMenu;
    opt.text.clear();
    opt.icon = QIcon();
    opt.toolButtonStyle = Qt::ToolButtonIconOnly;
    style()->drawComplexControl(QStyle::CC_ToolButton, &opt, &painter, this);

    const QRect content = rect().adjusted(
        kSidebarButtonBorderPixels + kSidebarButtonPaddingHPixels,
        kSidebarButtonBorderPixels + kSidebarButtonPaddingVPixels,
        -(kSidebarButtonBorderPixels + kSidebarButtonPaddingHPixels),
        -(kSidebarButtonBorderPixels + kSidebarButtonPaddingVPixels));
    if (content.width() <= 0 || content.height() <= 0)
    {
      return;
    }

    const QPalette::ColorGroup group =
        isEnabled() ? (isActiveWindow() ? QPalette::Active : QPalette::Inactive)
                    : QPalette::Disabled;
    const QColor foreground = palette().color(group, QPalette::ButtonText);
    painter.setPen(foreground);

    QRect iconRect;
    if (!icon().isNull())
    {
      const QSize ic = iconSize();
      iconRect = QRect(content.left() + (content.width() - ic.width()) / 2,
                       content.top() + kSidebarIconTopInsetPixels, ic.width(), ic.height());
      QIcon::Mode mode = QIcon::Normal;
      if (!isEnabled())
      {
        mode = QIcon::Disabled;
      }
      else if (underMouse())
      {
        mode = QIcon::Active;
      }
      const QIcon::State state = isChecked() ? QIcon::On : QIcon::Off;
      const QPixmap pm = icon().pixmap(ic, mode, state);
      if (!pm.isNull())
      {
        painter.drawPixmap(iconRect, pm);
      }

      if (hasMenu)
      {
        // 原 ::menu-indicator 的小三角：放在图标右侧、与图标垂直居中。
        const qreal arrowWidth = 8.0;
        const qreal arrowHeight = 5.0;
        qreal left = iconRect.right() + 1 + 2.0;
        const qreal maxLeft = width() - kSidebarButtonBorderPixels - arrowWidth - 1.0;
        if (left > maxLeft)
        {
          left = std::max(qreal(content.left()), maxLeft);
        }
        const qreal centerY = iconRect.top() + iconRect.height() / 2.0;
        QPolygonF triangle;
        triangle << QPointF(left, centerY - arrowHeight / 2.0)
                 << QPointF(left + arrowWidth, centerY - arrowHeight / 2.0)
                 << QPointF(left + arrowWidth / 2.0, centerY + arrowHeight / 2.0);
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(foreground);
        painter.drawPolygon(triangle);
        painter.restore();
      }
    }

    if (!label.isEmpty())
    {
      const QFont textFont = font();
      const QString displayText =
          sidebarDisplayTextForWidth(label, textFont, content.width());
      const SidebarTextLayout layout(displayText, textFont, content.width());

      const int iconHeight = icon().isNull() ? 0 : iconSize().height();
      qreal y = content.top();
      if (iconHeight > 0)
      {
        y += kSidebarIconTopInsetPixels + iconHeight + kSidebarIconTextGapPixels;
      }
      painter.setFont(textFont);
      painter.setPen(foreground);
      layout.draw(&painter, content, y);
    }
  }
};

}  // namespace

QString JsonEditorPage::pointCloudExportFileName(const QDateTime& localTime)
{
  if (!localTime.isValid())
  {
    return QString();
  }
  return QStringLiteral("png%1.png")
      .arg(localTime.toString(QStringLiteral("yyyyMMdd_HHmmss")));
}

QString JsonEditorPage::pointCloudExportDirectory()
{
  const QString saved = QSettings().value(kPointCloudExportDirectoryKey).toString();
  return (!saved.isEmpty() && QDir(saved).exists()) ? saved : applicationDialogDirectory();
}

JsonEditorPage::JsonEditorPage(QWidget* parent) : QWidget(parent)
{
  // 图标边长来自 display 段（改完重启生效），必须先读，供工具栏/侧栏按钮使用。
  loadIconSizes();
  // 顶栏「切换本机文件 / 切换车体文件」是否显示：deployment.show_file_scope_switch。
  // 默认 false（隐藏）：导入与保存已改为每次询问位置，不再需要手动切来源。
  showFileScopeSwitch_ =
      view::ConfigStore::boolValue(QStringLiteral("show_file_scope_switch"), false);
  // 「橡皮擦」「导出图片」按钮显隐：deployment.show_eraser / deployment.show_export_image。
  // 需求 4：导出图片默认显示（true），显式写 false 才隐藏；改完重启生效。
  showEraser_ = view::ConfigStore::boolValue(QStringLiteral("show_eraser"), false);
  showExportImage_ =
      view::ConfigStore::boolValue(QStringLiteral("show_export_image"), true);
  // 顶栏「保存」右侧的车体图标调整入口；默认隐藏，deployment.show_vehicle_icon_adjust=true
  // 才显示（改完重启生效）。
  showVehicleIconAdjust_ =
      view::ConfigStore::boolValue(QStringLiteral("show_vehicle_icon_adjust"), false);
  // 画布左上角连接角标字号（display.canvas_hint_font_size，10–40，默认 20）：
  // 需求 1 要求“放大”，字号可配但不再退回 12px 的普通控件字号。
  hintFontSize_ =
      view::ConfigStore::intValue(QStringLiteral("canvas_hint_font_size"), 20, 10, 40);
  // 声光状态心跳超时沿用车体工具键，默认 2000 ms；改配置文件后重启生效。
  vehicleActiveCodeTimeoutMs_ =
      view::ConfigStore::intValue(QStringLiteral("active_code_timeout_ms"), 2000, 1, 600000);

  // 工具只给面板/按钮上了样式，下拉框还是系统默认的浅色，与深色画布不搭。
  // 这里在页面级统一下拉框（含弹出列表），工具内部所有 QComboBox 一并生效。
  setStyleSheet(QStringLiteral(
      "QComboBox { color: #f0f0f0; background: #3a3a3a; border: 1px solid #666666;"
      "  border-radius: 3px; padding: 3px 8px; min-height: 24px; }"
      "QComboBox:hover { background: #454545; }"
      "QComboBox:disabled { color: #8a8a8a; background: #333333; }"
      "QComboBox::drop-down { border: 0px; width: 18px; }"
      "QComboBox::down-arrow { image: none; border-left: 4px solid transparent;"
      "  border-right: 4px solid transparent; border-top: 5px solid #d0d0d0;"
      "  width: 0px; height: 0px; margin-right: 6px; }"
      "QComboBox QAbstractItemView { color: #f0f0f0; background: #2f2f2f;"
      "  border: 1px solid #666666; outline: 0;"
      "  selection-background-color: #505050; selection-color: #ffffff; }"
      // 「调整模型位置」紧跟在下拉框后，默认白底会在这排深色控件里格外突兀。
      "QPushButton#modelAdjustBtn { color: #f0f0f0; background: #3a3a3a;"
      "  border: 1px solid #666666; border-radius: 3px; padding: 3px 8px; min-height: 24px; }"
      "QPushButton#modelAdjustBtn:hover { background: #454545; }"
      "QSplitter#jsonEditorBodySplitter::handle { background: #4b5054; }"
      "QSplitter#jsonEditorBodySplitter::handle:horizontal { width: 1px; }"
      // 左侧栏宽度固定；不绘制可拖动的 handle。
      "QSplitter#jsonEditorMapSide::handle { background: transparent; width: 0px; }"));

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  // 页面最顶部：工具菜单栏（四个分组入口 + 保存/切换文件来源）；
  // 其下才是左侧分组动作栏与画布。
  buildToolMenuBar();
  root->addWidget(toolMenuBar_);

  buildBody();
  root->addWidget(bodySplitter_, 1);

  // 右侧「控制」页提前建好但不加入页签：MainWindow 进入控制前就能读到默认速度，
  // 真正进入控制态时才由 showTeleopControlTab() 插到「属性 / 站点 / 路线」旁边。
  teleopPanel_ = new TeleopControlPanel(propertyTabs_);
  teleopPanel_->hide();
  connect(teleopPanel_, &TeleopControlPanel::linearSpeedChanged, this,
          &JsonEditorPage::teleopLinearSpeedChanged);
  connect(teleopPanel_, &TeleopControlPanel::liftSpeedPercentChanged, this,
          &JsonEditorPage::teleopLiftSpeedPercentChanged);
  connect(teleopPanel_, &TeleopControlPanel::tiltSpeedPercentChanged, this,
          &JsonEditorPage::teleopTiltSpeedPercentChanged);
  connect(teleopPanel_, &TeleopControlPanel::keyboardFocusRequested, this, [this]() {
    // 数值框按 Enter 后把键盘焦点交还画布；TeleopController 随即恢复 WASD 捕获。
    if (view::IMapView* view = mapView())
    {
      view->setFocus(Qt::OtherFocusReason);
    }
  });
  connect(teleopPanel_, &TeleopControlPanel::saveSettingsRequested, this,
          [this]() { emit teleopSettingsSaveRequested(); });
  connect(teleopPanel_, &TeleopControlPanel::settingsEditRequested, this,
          [this]() { emit teleopSettingsEditRequested(); });

  // 点云来源/避障/车体配置/初始化位置/快速添加站点的 action 必须先建好，
  // 侧栏才能统一填充；文件来源 action 在创建时挂到顶栏「保存」左侧，
  // 控制车辆 action 再插到「切换文件来源」与「保存」之间。
  buildFileScopeAction();
  buildVehicleControlAction();
  buildDisplayActions();
  buildVehicleConfigAction();
  buildInitVehiclePoseAction();
  buildQuickAddStationAction();
  buildFitViewAction();
  buildSearchAction();
  buildMeasureAction();
  buildZoneHighlightAction();
  buildExportAction();
  buildEraseAction();
  buildPointCloudAlignAction();
  buildVehicleInfoAction();
  // 操作日志必须最后插入顶栏：顶栏其它动作都在各自构建函数里插入「保存」左侧，
  // 只有在这里插才能保证它紧挨「保存」，而不是被后来的「定位车体/搜索」隔开。
  buildLogAction();
  // 可选的图标调整入口放在「保存」之后。
  buildVehicleIconAdjustAction();

  // Marker 路由必须在创建编辑器之前装好：编辑器构造时就会 advertise 并发布一次。
  installMarkerRouting();
  createEditor();
  wireCanvasChrome();
  // 画布左上角的连接状态角标：常驻显示（未连接红图标 + 文字 / 已连接绿色图标）。
  // 必须在 createEditor() 之后建：它挂在 editorHost_ 上，要盖在画布之上。
  buildCanvasConnectionBadge();
  updateSaveActionState();
  applyEditorShortcutOverrides();
  updateVehicleConnectionBadge();
  applyChromeTheme();
}

JsonEditorPage::~JsonEditorPage()
{
  if (pcdToPngLoader_ != nullptr)
  {
    pcdToPngLoader_->cancel();
    delete pcdToPngLoader_;
    pcdToPngLoader_ = nullptr;
  }
  if (pcdToPngGridWorker_ != nullptr)
  {
    pcdToPngGridWorker_->wait();
    delete pcdToPngGridWorker_;
    pcdToPngGridWorker_ = nullptr;
  }
  // 转换没有取消接口：析构时等它跑完再删，避免 QThread 在运行中被销毁。
  // 与 EditorPointCloudController 的线程收尾方式一致；极端大点云会延迟关窗。
  if (pointCloudImageWorker_ != nullptr)
  {
    pointCloudImageWorker_->wait();
    delete pointCloudImageWorker_;
    pointCloudImageWorker_ = nullptr;
  }
  delete rasterEraser_;
  rasterEraser_ = nullptr;
  view::MarkerSink::uninstall();
}

void JsonEditorPage::loadIconSizes()
{
  // 设置窗口和配置文件共用同一份默认值/范围；顶部与左侧图标各用各的键，
  // 不再因为“顶部必须比侧栏大”的旧约束互相覆盖。
  const auto metric = [](const QString& key, int fallback) {
    for (const ui::ToolbarMetricOption& option : ui::toolbarMetricOptions())
    {
      if (option.key == key)
      {
        return ui::toolbarMetricValue(option);
      }
    }
    return fallback;
  };
  toolbarHeight_ = metric(QStringLiteral("toolbar_height"), 0);
  toolbarIconSize_ = metric(QStringLiteral("toolbar_icon_size"), kDefaultToolbarIconSize);
  toolbarTextSize_ = metric(QStringLiteral("toolbar_text_size"), 12);
  tooltipFontSize_ = metric(QStringLiteral("tooltip_font_size"), 0);
  sidebarIconSize_ = metric(QStringLiteral("icon_size"), kDefaultSidebarIconSize);
  sidebarWidth_ = configuredSidebarWidth();
  sidebarTextSize_ = metric(QStringLiteral("sidebar_text_size"), 12);
  propertyTabHeight_ = metric(QStringLiteral("property_tab_height"), 0);
  propertyTabMinWidth_ = metric(QStringLiteral("property_tab_min_width"), 0);
  propertyTabTextSize_ = metric(QStringLiteral("property_tab_text_size"), 12);
  propertyPanelWidth_ =
      metric(QStringLiteral("station_route_panel_width"), kStationRoutePanelDefaultWidth);
}

void JsonEditorPage::applyChromeTheme()
{
  using namespace ant_ui::ui;
  // 设置保存后主题刷新需要同时重读尺寸，不能只重新应用颜色。
  loadIconSizes();
  const RegionPalette menu = toolMenuBarPalette();
  const RegionPalette action = toolActionBarPalette();
  const RegionPalette sidebar = toolSidebarPalette();
  const RegionPalette property = stationRoutePalette();

  if (toolMenuBar_ != nullptr)
  {
    // 紧贴左侧工具：默认高度取左侧单个工具按钮的最小高度 + 2px。
    const int automaticHeight =
        sidebarButtonMinimumHeight(sidebarIconSize_, sidebarTextSize_) + 2;
    const int contentHeight = toolbarIconSize_ + toolbarTextSize_ + 20;
    const int effectiveHeight =
        toolbarHeight_ > 0 ? std::max(toolbarHeight_, contentHeight) : automaticHeight;
    toolMenuBar_->setMinimumHeight(effectiveHeight);
    toolMenuBar_->setMaximumHeight(QWIDGETSIZE_MAX);
    if (groupToolBar_ != nullptr)
    {
      groupToolBar_->setIconSize(QSize(toolbarIconSize_, toolbarIconSize_));
    }
    QString style =
        QStringLiteral("#deployToolMenuBar { background:%1; border-bottom:1px solid %2; }")
            .arg(cssColor(menu.background), cssColor(menu.border));
    style +=
        QStringLiteral("QToolBar#deployToolActionBar { background:%1; border:none;"
                       " spacing:2px; }")
            .arg(cssColor(action.background));
    style +=
        QStringLiteral("QToolBar#deployToolActionBar QToolButton { color:%1;"
                       " background:transparent; border:0;"
                       " border-bottom:2px solid transparent; border-radius:2px;"
                       " padding:3px 16px; min-height:0px; font-size:%2px; }")
            .arg(cssColor(action.foreground))
            .arg(toolbarTextSize_);
    style +=
        QStringLiteral("QToolBar#deployToolActionBar QToolButton:hover {"
                       " background:%1; color:%2; }")
            .arg(cssColor(action.hover), cssColor(action.foreground));
    style +=
        QStringLiteral("QToolBar#deployToolActionBar QToolButton:pressed {"
                       " background:%1; }")
            .arg(cssColor(action.pressed));
    style +=
        QStringLiteral("QToolBar#deployToolActionBar QToolButton:checked {"
                       " color:%1; background:transparent;"
                       " border-bottom:2px solid %2; }")
            .arg(cssColor(action.foreground), cssColor(action.accent));
    style +=
        QStringLiteral("QToolBar#deployToolActionBar QToolButton:disabled {"
                       " color:%1; }")
            .arg(cssColor(action.disabled));
    style +=
        QStringLiteral("QToolBar#deployToolActionBar::separator { background:%1;"
                       " width:1px; margin:8px 6px; }")
            .arg(cssColor(action.border));
    toolMenuBar_->setStyleSheet(style);
  }

  if (sidebar_ != nullptr)
  {
    QString style =
        QStringLiteral("#deployToolSidebar { background:%1; }").arg(cssColor(sidebar.background));
    style +=
        QStringLiteral("QToolButton[role=\"toolSidebarButton\"] { color:%1;"
                       " background:transparent; border:1px solid transparent;"
                       " border-radius:3px; padding:7px 4px; font-size:%2px; }")
            .arg(cssColor(sidebar.foreground))
            .arg(sidebarTextSize_);
    style +=
        QStringLiteral("QToolButton[role=\"toolSidebarButton\"]:hover {"
                       " color:%1; background:%2; }")
            .arg(cssColor(sidebar.foreground), cssColor(sidebar.hover));
    style +=
        QStringLiteral("QToolButton[role=\"toolSidebarButton\"]:pressed {"
                       " background:%1; }")
            .arg(cssColor(sidebar.pressed));
    style +=
        QStringLiteral("QToolButton[role=\"toolSidebarButton\"]:checked {"
                       " color:%1; background:%2; border:1px solid %3; }")
            .arg(cssColor(sidebar.foreground), cssColor(sidebar.raised),
                 cssColor(sidebar.accent));
    style +=
        QStringLiteral("QToolButton[role=\"toolSidebarButton\"]:disabled { color:%1; }")
            .arg(cssColor(sidebar.disabled));
    style += QStringLiteral("QStackedWidget { background:transparent; }");
    sidebar_->setStyleSheet(style);
  }
  if (sidebar_ != nullptr)
  {
    // 配置文件改了 display.sidebar_width 后刷新主题即可跟随；页面内没有拖动条。
    const int targetWidth = std::max(1, sidebarWidth_);
    sidebar_->setFixedWidth(targetWidth);
    if (QSplitter* mapSplitter =
            findChild<QSplitter*>(QStringLiteral("jsonEditorMapSide")))
    {
      const QList<int> sizes = mapSplitter->sizes();
      if (mapSplitter->count() > 1 && sizes.size() > 1 && sizes.at(0) != targetWidth)
      {
        QList<int> updated = sizes;
        updated[0] = targetWidth;
        mapSplitter->setSizes(updated);
      }
    }
  }
  if (propertyTabs_ != nullptr)
  {
    if (QWidget* host = propertyTabs_->parentWidget())
    {
      host->setStyleSheet(
          QStringLiteral("#deployPropertyHost { background:%1; }")
              .arg(cssColor(property.background)));
    }
    QString style =
        QStringLiteral("QTabWidget { background:%1; }"
                       "QTabWidget::pane { border:0; border-left:1px solid %2;"
                       " background:%1; }"
                       "QTabBar { background:%1; }")
            .arg(cssColor(property.background), cssColor(property.border));
    style +=
        QStringLiteral("QTabBar::tab { background:%1; color:%2; padding:7px 14px;"
                       " border:1px solid %3; border-bottom:0; margin-right:1px;"
                       " font-size:%4px; %5 }")
            .arg(cssColor(property.surface), cssColor(property.muted),
                 cssColor(property.border))
            .arg(propertyTabTextSize_)
            .arg(propertyTabMinWidth_ > 0
                     ? QStringLiteral("min-width:%1px;").arg(propertyTabMinWidth_)
                     : QString());
    style +=
        QStringLiteral("QTabBar::tab:selected { background:%1; color:%2; }")
            .arg(cssColor(property.raised), cssColor(property.foreground));
    style +=
        QStringLiteral("QTabBar::tab:hover:!selected { background:%1; }")
            .arg(cssColor(property.hover));
    propertyTabs_->setStyleSheet(style);
    QTabBar* tabBar = propertyTabs_->tabBar();
    if (propertyTabHeight_ > 0)
    {
      // 页签高度是可调下限；文字变大时仍需给字高与内边距留出空间。
      tabBar->setFixedHeight(std::max(propertyTabHeight_, propertyTabTextSize_ + 18));
    }
    else
    {
      tabBar->setMinimumHeight(0);
      tabBar->setMaximumHeight(QWIDGETSIZE_MAX);
    }
    if (QWidget* host = propertyTabs_->parentWidget())
    {
      host->setMinimumWidth(kStationRoutePanelMinWidth);
      host->setMaximumWidth(kStationRoutePanelMaxWidth);
    }
    if (bodySplitter_ != nullptr && bodySplitter_->count() > 1)
    {
      const QList<int> sizes = bodySplitter_->sizes();
      if (sizes.size() > 1 && sizes.at(1) != propertyPanelWidth_)
      {
        QList<int> updated = sizes;
        updated[1] = propertyPanelWidth_;
        bodySplitter_->setSizes(updated);
      }
    }
  }

  // 白色 SVG 图标按对应区域的文字前景色生成按钮级着色副本，避免浅色皮肤下
  // 图标不可见；不改 QAction，避免影响菜单中的图标。原始图标保存在按钮属性里，
  // 设置保存后可以反复安全重着色。
  if (groupToolBar_ != nullptr)
  {
    for (QToolButton* button : groupToolBar_->findChildren<QToolButton*>())
    {
      prepareThemedToolButton(button, QStringLiteral("action"));
    }
  }
  if (sidebar_ != nullptr)
  {
    for (QToolButton* button : sidebar_->findChildren<QToolButton*>())
    {
      if (!button->property("role").toString().isEmpty() &&
          button->property("role").toString() != QStringLiteral("toolSidebarButton"))
      {
        continue;
      }
      prepareThemedToolButton(button, QStringLiteral("sidebar"));
      button->setIconSize(QSize(sidebarIconSize_, sidebarIconSize_));
      button->setMinimumHeight(sidebarButtonMinimumHeight(sidebarIconSize_, sidebarTextSize_));
      // 字号 / 图标尺寸变化后换行行数可能变化，让折行高度重新参与布局。
      button->updateGeometry();
    }
  }

  QFont tipFont = QApplication::font();
  if (tooltipFontSize_ > 0)
  {
    tipFont.setPixelSize(tooltipFontSize_);
  }
  QToolTip::setFont(tipFont);
}

void JsonEditorPage::refreshUiTheme()
{
  applyChromeTheme();
  if (stationPanel_ != nullptr)
  {
    stationPanel_->refreshTheme();
  }
  if (routePanel_ != nullptr)
  {
    routePanel_->refreshTheme();
  }
  if (teleopPanel_ != nullptr)
  {
    teleopPanel_->refreshTheme();
  }
}

void JsonEditorPage::buildFileScopeAction()
{
  // 默认来源是车体文件，所以初始文案是「切换本机文件」。
  switchFileScopeAction_ = new QAction(faIcon("rotate"), QStringLiteral("切换本机文件"), this);
  switchFileScopeAction_->setObjectName(QStringLiteral("switchFileScopeAction"));
  switchFileScopeAction_->setToolTip(
      QStringLiteral("当前：车体文件。点击切换为本机文件；未连接车体时也可切换来源。\n"
                     "兼容旧操作：导入与保存已改为每次询问「车体 / 本机」，"
                     "本按钮由 deployment.show_file_scope_switch 控制显隐（默认隐藏）"));
  connect(switchFileScopeAction_, &QAction::triggered, this,
          &JsonEditorPage::onSwitchFileScopeTriggered);

  // 显隐由 deployment.show_file_scope_switch 控制（默认 false = 不放进顶栏）。
  // action 本身保持 visible/enabled：隐藏的按钮不应把内部 action 一起禁用，
  // 否则测试/程序化切换来源会变成空操作；用户界面靠不加入工具栏实现“看不到”。
  if (showFileScopeSwitch_ && groupToolBar_ != nullptr && saveMapAction_ != nullptr)
  {
    groupToolBar_->insertAction(saveMapAction_, switchFileScopeAction_);
  }
}

void JsonEditorPage::buildCanvasConnectionBadge()
{
  if (editorHost_ == nullptr || canvasConnectionBadge_ != nullptr)
  {
    return;
  }
  // 绝对定位在 editorHost_（画布宿主）内：不走布局，画布铺满时它仍浮在左上角。
  auto* badge = new QWidget(editorHost_);
  badge->setObjectName(QStringLiteral("canvasConnectionBadge"));
  badge->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  badge->setFocusPolicy(Qt::NoFocus);
  // 字号不再写死在 QSS 里：由 display.canvas_hint_font_size 决定（默认 20、加粗），
  // 背景/边框保持深色半透明，保证白底/深底画布上都能看清。
  badge->setStyleSheet(QStringLiteral(
      "#canvasConnectionBadge { background: rgba(38, 42, 45, 210);"
      "  border: 1px solid #4b5054; border-radius: 5px; }"
      "QLabel { background: transparent; }"));

  auto* layout = new QHBoxLayout(badge);
  layout->setContentsMargins(9, 5, 11, 5);
  layout->setSpacing(7);

  canvasConnectionIcon_ = new QLabel(badge);
  canvasConnectionIcon_->setObjectName(QStringLiteral("canvasConnectionIcon"));
  canvasConnectionIcon_->setFixedSize(18, 18);
  canvasConnectionIcon_->setScaledContents(true);
  canvasConnectionIcon_->setFocusPolicy(Qt::NoFocus);
  layout->addWidget(canvasConnectionIcon_);

  canvasConnectionText_ = new QLabel(badge);
  canvasConnectionText_->setObjectName(QStringLiteral("canvasConnectionText"));
  canvasConnectionText_->setFocusPolicy(Qt::NoFocus);
  // 加粗 + 字号走配置：需求 1 的“放大”只改这一处，未连接/已连接共用同一字体。
  QFont hintFont = canvasConnectionText_->font();
  hintFont.setPixelSize(hintFontSize_);
  hintFont.setBold(true);
  canvasConnectionText_->setFont(hintFont);
  layout->addWidget(canvasConnectionText_);

  canvasConnectionBadge_ = badge;
  updateVehicleConnectionBadge();
  badge->move(10, 10);
  badge->raise();
}

QString JsonEditorPage::connectionBadgeText() const
{
  if (vehicleLinked_)
  {
    return vehicleEndpoint_.isEmpty()
               ? QStringLiteral("已连接车体")
               : QStringLiteral("已连接 %1").arg(vehicleEndpoint_);
  }
  // 未连接时只能读写本机文件：把“当前来源”直接写在提示里，避免用户以为还在读车体。
  return QStringLiteral("未连接车体 · 当前本机文件");
}

void JsonEditorPage::updateVehicleConnectionBadge()
{
  if (canvasConnectionBadge_ == nullptr)
  {
    return;
  }
  // 未连接：红色插头图标 + 告警文案；已连接：绿色图标 + 「已连接 host:port」。
  const bool linked = vehicleLinked_;
  // 动态属性便于测试/自动化验收读取连接态，不依赖 pixmap 是否加载成功。
  canvasConnectionBadge_->setProperty("vehicleLinked", linked);
  // 图标随字号一起放大，避免 20px 文字配 16px 图标看起来“头重脚轻”。
  const int iconSide = qMax(18, hintFontSize_);
  if (canvasConnectionIcon_ != nullptr)
  {
    const QIcon icon(linked ? QStringLiteral(":/icons/vehicle-link-on.svg")
                            : QStringLiteral(":/icons/vehicle-link-off.svg"));
    canvasConnectionIcon_->setFixedSize(iconSide, iconSide);
    canvasConnectionIcon_->setPixmap(icon.pixmap(QSize(iconSide, iconSide)));
    canvasConnectionIcon_->setToolTip(linked ? QStringLiteral("已连接车体")
                                             : QStringLiteral("未连接车体"));
  }
  if (canvasConnectionText_ != nullptr)
  {
    canvasConnectionText_->setText(connectionBadgeText());
    canvasConnectionText_->setStyleSheet(linked ? QStringLiteral("color: #b7f0c4;")
                                                : QStringLiteral("color: #ff8a80;"));
    canvasConnectionText_->setVisible(true);
  }
  // 角标始终显示文字（需求 1 要“放大提示”而不是只说图标）。
  canvasConnectionBadge_->setToolTip(
      linked ? (vehicleEndpoint_.isEmpty()
                    ? QStringLiteral("已连接车体")
                    : QStringLiteral("已连接车体：%1").arg(vehicleEndpoint_))
             : QStringLiteral("未连接车体：点击「导入地图 / 导入点云 / 保存」时选择车体"
                              "会提示连接"));
  canvasConnectionBadge_->adjustSize();
  canvasConnectionBadge_->move(10, 10);
  canvasConnectionBadge_->raise();
}

void JsonEditorPage::buildVehicleControlAction()
{
  vehicleControlAction_ =
      new QAction(faIcon("shield-halved"), QStringLiteral("控制车辆"), this);
  vehicleControlAction_->setObjectName(QStringLiteral("vehicleControlAction"));
  vehicleControlAction_->setCheckable(true);
  vehicleControlAction_->setChecked(false);
  connect(vehicleControlAction_, &QAction::triggered, this, [this](bool checked) {
    // 先按用户点击立即更新文案；MainWindow 校验失败会通过
    // setVehicleControlActive(false, reason) 回滚，并写回失败原因。
    updateVehicleControlAction();
    emit vehicleControlRequested(checked);
  });

  // 顺序：分组入口 | 切换文件来源 | 控制车辆 | 保存。
  // buildFileScopeAction() 已经把来源 action 插到保存左侧，这里再插到保存左侧，
  // 自然落在来源 action 右侧、保存 action 左侧。
  if (groupToolBar_ != nullptr && saveMapAction_ != nullptr)
  {
    groupToolBar_->insertAction(saveMapAction_, vehicleControlAction_);
  }
  updateVehicleControlAction();
}

void JsonEditorPage::updateVehicleControlAction()
{
  if (vehicleControlAction_ == nullptr)
  {
    return;
  }
  const bool active = vehicleControlAction_->isChecked();
  vehicleControlAction_->setText(active ? QStringLiteral("失去控制")
                                        : QStringLiteral("控制车辆"));
  // 按钮始终可点；未连接时 MainWindow 会拒绝并回滚，不缓存按键。
  vehicleControlAction_->setEnabled(true);

  QString tip;
  if (!vehicleLinked_)
  {
    tip = QStringLiteral("未连接车体：点击不会进入控制，也不会缓存按键；连接后再点击");
  }
  else if (active && teleopSettingsEditing_)
  {
    tip = QStringLiteral("控制中（设置编辑）：已暂停发送点动帧并补了一帧 mode=0 零速；"
                         "右侧「控制」页修改速度/泵速后点击「保存设置」保存并恢复控制；"
                         "按 Esc 紧急断开（退出控制并断开连接）；"
                         "点击本按钮仍可立即退出控制");
  }
  else if (active)
  {
    tip = QStringLiteral("控制中：W/S 前后、A/D 转向 ±90°、1/2 起升、3/4 倾斜、0/5 门架回零；"
                         "已自动打开快速添加站点（P）；按 Esc 紧急断开（退出控制并断开连接）；"
                         "右侧「控制」页点「编辑」暂停发送后可调速度/起升与倾斜泵速，"
                         "点「保存设置」恢复控制；点击「失去控制」立即停发并补一帧零速");
  }
  else
  {
    tip = QStringLiteral("点击进入键盘控制（W/S 前后、A/D 转向 ±90°、1/2 起升、"
                         "3/4 倾斜、0/5 门架回零）；进入后自动打开快速添加站点（P），"
                         "按 Esc 可紧急断开；右侧「控制」页点「编辑」"
                         "可设置速度/泵速；不点击不发送任何点动数据");
  }
  if (active && !vehicleControlReason_.isEmpty())
  {
    tip += QStringLiteral("\n最近一次原因：%1").arg(vehicleControlReason_);
  }
  vehicleControlAction_->setToolTip(tip);
}

void JsonEditorPage::setVehicleControlActive(bool active, const QString& reason)
{
  const bool wasActive = vehicleControlActive_;
  vehicleControlActive_ = active;
  // 控制态回写优先：「控制」页的编辑态不跨控制态变化保留。
  teleopSettingsEditing_ = false;
  vehicleControlReason_ = reason;
  if (vehicleControlAction_ != nullptr)
  {
    // 防止 setChecked() 再触发 triggered()，形成 MainWindow ↔ 页面的回环。
    const QSignalBlocker blocker(vehicleControlAction_);
    vehicleControlAction_->setChecked(active);
  }

  // 需求 6：进入控制车辆时默认打开快速添加站点；退出时恢复进入前状态。
  // 只抑制额外的普通状态消息，不禁用 toggled 信号，保证侧栏按钮勾选状态同步。
  if (quickAddStationAction_ != nullptr)
  {
    if (active && !wasActive)
    {
      quickAddBeforeControl_ = quickAddStationAction_->isChecked();
      if (!quickAddStationAction_->isChecked())
      {
        quickAddStatusSuppressed_ = true;
        quickAddStationAction_->setChecked(true);
        quickAddStatusSuppressed_ = false;
      }
    }
    else if (!active && wasActive)
    {
      if (quickAddStationAction_->isChecked() != quickAddBeforeControl_)
      {
        quickAddStatusSuppressed_ = true;
        quickAddStationAction_->setChecked(quickAddBeforeControl_);
        quickAddStatusSuppressed_ = false;
      }
    }
  }

  updateVehicleControlAction();
  applyEditorShortcutOverrides();

  if (active)
  {
    showTeleopControlTab();
  }
  else
  {
    hideTeleopControlTab();
  }
}

void JsonEditorPage::setTeleopSettingsEditing(bool editing)
{
  const bool next = editing && vehicleControlActive_;
  if (teleopSettingsEditing_ == next)
  {
    if (teleopPanel_ != nullptr)
    {
      teleopPanel_->setSettingsEditing(next);
    }
    return;
  }
  teleopSettingsEditing_ = next;
  if (teleopPanel_ != nullptr)
  {
    teleopPanel_->setSettingsEditing(next);
  }
  updateVehicleControlAction();
}

void JsonEditorPage::showTeleopControlTab()
{
  if (propertyTabs_ == nullptr || teleopPanel_ == nullptr)
  {
    return;
  }

  teleopPanel_->setControlActive(true);
  const int existing = propertyTabs_->indexOf(teleopPanel_);
  if (existing >= 0)
  {
    propertyTabs_->setCurrentIndex(existing);
    return;
  }

  if (teleopReturnTabIndex_ < 0)
  {
    teleopReturnTabIndex_ = std::max(0, propertyTabs_->currentIndex());
  }
  const int index = propertyTabs_->addTab(teleopPanel_, QStringLiteral("控制"));
  propertyTabs_->setTabToolTip(
      index, QStringLiteral("控制车辆中的状态、速度/泵速设置与运行数据；"
                            "默认锁定，点「编辑」暂停发送后可改，点「保存设置」保存并"
                            "恢复控制；切到其它页面/失去焦点不退出控制，只暂停键盘输入；"
                            "点击「失去控制」退出"));
  propertyTabs_->setCurrentIndex(index);
}

void JsonEditorPage::hideTeleopControlTab()
{
  teleopSettingsEditing_ = false;
  if (teleopPanel_ != nullptr)
  {
    teleopPanel_->setControlActive(false);
  }
  if (propertyTabs_ == nullptr || teleopPanel_ == nullptr)
  {
    teleopReturnTabIndex_ = -1;
    return;
  }

  const int index = propertyTabs_->indexOf(teleopPanel_);
  if (index < 0)
  {
    teleopReturnTabIndex_ = -1;
    return;
  }

  propertyTabs_->removeTab(index);
  const int count = propertyTabs_->count();
  if (count > 0)
  {
    propertyTabs_->setCurrentIndex(std::clamp(teleopReturnTabIndex_, 0, count - 1));
  }
  teleopReturnTabIndex_ = -1;
}

double JsonEditorPage::teleopLinearSpeedMps() const
{
  return teleopPanel_ != nullptr ? teleopPanel_->linearSpeedMps()
                                 : ant_ui::teleop::kDefaultMaxVx;
}

int JsonEditorPage::teleopLiftSpeedPercent() const
{
  return teleopPanel_ != nullptr ? teleopPanel_->liftSpeedPercent()
                                 : ant_ui::teleop::kDefaultLiftSpeedPercent;
}

int JsonEditorPage::teleopTiltSpeedPercent() const
{
  return teleopPanel_ != nullptr ? teleopPanel_->tiltSpeedPercent()
                                 : ant_ui::teleop::kDefaultTiltSpeedPercent;
}

double JsonEditorPage::teleopHardMaxLinearMps() const
{
  return teleopPanel_ != nullptr ? teleopPanel_->hardMaxLinearMps()
                                 : ant_ui::teleop::kHardMaxVx;
}

void JsonEditorPage::setTeleopTelemetry(double linearMps, double steeringAngleRad, int lift,
                                        int tilt)
{
  if (teleopPanel_ != nullptr)
  {
    teleopPanel_->setTelemetry(linearMps, steeringAngleRad, lift, tilt);
  }
}

void JsonEditorPage::showTeleopSaveResult(bool ok, const QString& message)
{
  if (teleopPanel_ != nullptr)
  {
    teleopPanel_->setSaveResult(ok, message);
  }
}

void JsonEditorPage::buildToolMenuBar()
{
  toolMenuBar_ = new QWidget(this);
  toolMenuBar_->setObjectName(QStringLiteral("deployToolMenuBar"));
  // QWidget 只有开启 StyledBackground 才会绘制自己的样式表背景；否则顶栏容器
  // 右侧会露出父级底色，与内部 action 栏背景不一致。
  toolMenuBar_->setAttribute(Qt::WA_StyledBackground, true);
  // 需求 17：实测顶栏分组按钮（44px 图标 + 图标下 4 字标签 + 16px 横向内边距）
  // 宽约 107px；按当前实际取 120px 最小高度，保证“顶栏高度 > 工具组按钮宽度”，
  // 且图标放大后最小高度仍随 toolbarIconSize_ 同步抬升。
  toolMenuBar_->setMinimumHeight(
      std::max(sidebarButtonMinimumHeight(sidebarIconSize_, sidebarTextSize_) + 2,
               toolbarIconSize_ + toolbarTextSize_ + 20));
  toolMenuBar_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  toolMenuBar_->setStyleSheet(QStringLiteral(
      "#deployToolMenuBar { background: #2e3235; border-bottom: 1px solid #4b5054; }"
      // 顶栏放四个分组入口 + 右侧「切换文件来源」「保存」：透明底，当前分组用蓝色下边线标出。
      "QToolBar#deployToolActionBar { background: transparent; border: none; spacing: 2px; }"
      "QToolBar#deployToolActionBar QToolButton { color: #cfd7df; background: transparent;"
      "  border: 0; border-bottom: 2px solid transparent; border-radius: 2px;"
      "  padding: 3px 16px; min-height: 0px; font-size: 12px; }"
      "QToolBar#deployToolActionBar QToolButton:hover { background: #353b3f; color: #ffffff; }"
      "QToolBar#deployToolActionBar QToolButton:pressed { background: #262a2d; }"
      "QToolBar#deployToolActionBar QToolButton:checked { color: #ffffff; background: #3a4045;"
      "  border-bottom: 2px solid #4a90d9; }"
      "QToolBar#deployToolActionBar::separator { background: #4b5054; width: 1px;"
      "  margin: 8px 6px; }"));

  auto* layout = new QHBoxLayout(toolMenuBar_);
  layout->setContentsMargins(10, 4, 10, 4);
  layout->setSpacing(8);

  groupToolBar_ = new QToolBar(toolMenuBar_);
  groupToolBar_->setObjectName(QStringLiteral("deployToolActionBar"));
  groupToolBar_->setMovable(false);
  groupToolBar_->setFloatable(false);
  groupToolBar_->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
  // 顶栏图标边长来自 display.toolbar_icon_size（缺省/0/非法 = 44）；
  // 与侧栏 display.icon_size 相互独立，可分别配置。
  groupToolBar_->setIconSize(QSize(toolbarIconSize_, toolbarIconSize_));

  const auto makeGroup = [this](const QString& text, const QString& objectName,
                                const char* iconName, const QString& toolTip, int index) {
    auto* action = new QAction(faIcon(iconName), text, this);
    action->setObjectName(objectName);
    action->setToolTip(toolTip);
    action->setCheckable(true);
    action->setData(index);
    return action;
  };

  toolGroupStationRouteAction_ =
      makeGroup(QStringLiteral("站点路线"), QStringLiteral("toolGroupStationRouteAction"),
                "map-location-dot", QStringLiteral("站点与路径编辑"), 0);
  toolGroupMapAction_ =
      makeGroup(QStringLiteral("地图"), QStringLiteral("toolGroupMapAction"), "map",
                QStringLiteral("地图导入 / 点云 / 导出"), 1);
  toolGroupViewAction_ =
      makeGroup(QStringLiteral("视图"), QStringLiteral("toolGroupViewAction"), "eye",
                QStringLiteral("楼层与显示开关"), 2);
  toolGroupConfigAction_ =
      makeGroup(QStringLiteral("配置"), QStringLiteral("toolGroupConfigAction"), "sliders",
                QStringLiteral("车体配置"), 3);

  auto* group = new QActionGroup(this);
  group->setExclusive(true);
  for (QAction* action :
       {toolGroupStationRouteAction_, toolGroupMapAction_, toolGroupViewAction_,
        toolGroupConfigAction_})
  {
    group->addAction(action);
  }

  // 保存按钮独立于工具分组。
  saveMapAction_ = new QAction(faIcon("floppy-disk"), QStringLiteral("保存"), this);
  saveMapAction_->setObjectName(QStringLiteral("saveMapAction"));
  saveMapAction_->setToolTip(QStringLiteral("保存当前 JSON v2 地图（快捷键 Ctrl+S）"));
  saveMapAction_->setEnabled(false);
  connect(saveMapAction_, &QAction::triggered, this, &JsonEditorPage::saveFromToolbar);

  groupToolBar_->addAction(toolGroupStationRouteAction_);
  groupToolBar_->addSeparator();
  groupToolBar_->addAction(toolGroupMapAction_);
  groupToolBar_->addSeparator();
  groupToolBar_->addAction(toolGroupViewAction_);
  groupToolBar_->addSeparator();
  groupToolBar_->addAction(toolGroupConfigAction_);
  groupToolBar_->addSeparator();
  groupToolBar_->addAction(saveMapAction_);

  connect(group, &QActionGroup::triggered, this, [this](QAction* action) {
    if (action != nullptr)
    {
      activateToolGroup(action->data().toInt());
    }
  });
  toolGroupStationRouteAction_->setChecked(true);

  layout->addWidget(groupToolBar_);
  layout->addStretch();
}

void JsonEditorPage::buildLogAction()
{
  logAction_ = new QAction(faIcon("file-lines"), QStringLiteral("操作日志"), this);
  logAction_->setObjectName(QStringLiteral("logAction"));
  logAction_->setToolTip(QStringLiteral("打开操作日志窗口（非模态，可反复开关）"));
  connect(logAction_, &QAction::triggered, this, &JsonEditorPage::showOperationLog);
  // 必须最后插到保存左侧（见构造函数）：其它顶栏 action 都在各自入口完成后再调用这里。
  if (groupToolBar_ != nullptr && saveMapAction_ != nullptr)
  {
    groupToolBar_->insertAction(saveMapAction_, logAction_);
  }
}

void JsonEditorPage::showOperationLog()
{
  if (logDialog_ == nullptr)
  {
    return;
  }
  logDialog_->show();
  logDialog_->raise();
  logDialog_->activateWindow();
}

void JsonEditorPage::buildVehicleIconAdjustAction()
{
  vehicleIconAdjustAction_ =
      new QAction(faIcon("arrows-up-down-left-right"), QStringLiteral("图标调整"), this);
  vehicleIconAdjustAction_->setObjectName(QStringLiteral("vehicleIconAdjustAction"));
  vehicleIconAdjustAction_->setToolTip(
      QStringLiteral("调整车体 PNG 图标的旋转和前后左右位置（仅显示，不影响 base_link）"));
  connect(vehicleIconAdjustAction_, &QAction::triggered, this,
          &JsonEditorPage::toggleVehicleIconAdjust);
  // 直接追加在「保存」之后；不能再 insertAction 到保存左侧。
  // 显隐由 deployment.show_vehicle_icon_adjust 控制，默认隐藏；隐藏时不加入工具栏，
  // 与「切换文件来源」一样保留 action 对象供程序内调用。
  if (showVehicleIconAdjust_ && groupToolBar_ != nullptr)
  {
    groupToolBar_->addAction(vehicleIconAdjustAction_);
  }
}

void JsonEditorPage::toggleVehicleIconAdjust()
{
  if (vehicleIconAdjustPopup_ == nullptr)
  {
    vehicleIconAdjustPopup_ = new ui::VehicleIconAdjustPopup(this);
    vehicleIconAdjustPopup_->setObjectName(QStringLiteral("vehicleIconAdjustPopup"));
    connect(vehicleIconAdjustPopup_, &ui::VehicleIconAdjustPopup::rotateRequested, this,
            &JsonEditorPage::rotateVehicleImage);
    connect(vehicleIconAdjustPopup_, &ui::VehicleIconAdjustPopup::moveRequested, this,
            &JsonEditorPage::moveVehicleImage);
    connect(vehicleIconAdjustPopup_, &ui::VehicleIconAdjustPopup::resetRequested, this,
            &JsonEditorPage::resetVehicleImageAdjust);
  }
  if (vehicleIconAdjustPopup_->isVisible())
  {
    vehicleIconAdjustPopup_->hide();
    return;
  }
  vehicleIconAdjustPopup_->setAdjust(vehicleImageAdjust_);
  QWidget* anchor = groupToolBar_ != nullptr && vehicleIconAdjustAction_ != nullptr
                        ? groupToolBar_->widgetForAction(vehicleIconAdjustAction_)
                        : nullptr;
  vehicleIconAdjustPopup_->showAnchoredTo(anchor);
}

void JsonEditorPage::rotateVehicleImage(double deltaDegrees)
{
  // 归一化到 [-180, 180)，面板读数不会出现 355° 这类不易比较的数值。
  double next = std::fmod(vehicleImageAdjust_.rotationDeg + deltaDegrees + 180.0, 360.0);
  if (next < 0.0)
  {
    next += 360.0;
  }
  vehicleImageAdjust_.rotationDeg = next - 180.0;
  applyVehicleImageAdjust();
}

void JsonEditorPage::moveVehicleImage(double forwardMeters, double leftMeters)
{
  vehicleImageAdjust_.offsetForwardMeters += forwardMeters;
  vehicleImageAdjust_.offsetLeftMeters += leftMeters;
  applyVehicleImageAdjust();
}

void JsonEditorPage::resetVehicleImageAdjust()
{
  vehicleImageAdjust_ = view::VehicleImageAdjust();
  applyVehicleImageAdjust();
}

void JsonEditorPage::applyVehicleImageAdjust()
{
  if (view::IMapView* target = mapView())
  {
    target->setVehicleImageAdjust(vehicleImageAdjust_);
  }
  if (vehicleIconAdjustPopup_ != nullptr)
  {
    vehicleIconAdjustPopup_->setAdjust(vehicleImageAdjust_);
  }
}

void JsonEditorPage::buildVehicleInfoAction()
{
  vehicleInfoAction_ = new QAction(faIcon("circle-info"), QStringLiteral("车体实时信息"), this);
  vehicleInfoAction_->setObjectName(QStringLiteral("vehicleInfoAction"));
  vehicleInfoAction_->setToolTip(QStringLiteral("查看声光控制实时状态（当前状态码与配置项）"));
  connect(vehicleInfoAction_, &QAction::triggered, this,
          &JsonEditorPage::openVehicleRealtimeInfo);
}

void JsonEditorPage::buildHeader()
{
  header_ = new QWidget(this);
  header_->setObjectName(QStringLiteral("jsonEditorHeader"));
  header_->setStyleSheet(QStringLiteral(
      "#jsonEditorHeader { background: #2e3235; border-bottom: 1px solid #4b5054; }"
      "QLabel { color: #dddddd; }"
      "#pointCloudSource { color: #f5f5f5; background: #353a3d; border: 1px solid #666666;"
      "  border-radius: 3px; padding: 4px 8px; min-height: 24px; min-width: 92px; }"
      "#avoidancePreviewCheck { color: #dddddd; spacing: 6px; }"));

  auto* layout = new QHBoxLayout(header_);
  layout->setContentsMargins(10, 5, 10, 5);
  layout->setSpacing(8);
  layout->addStretch();

  layout->addWidget(new QLabel(QStringLiteral("点云来源"), header_));
  pointCloudCombo_ = new QComboBox(header_);
  pointCloudCombo_->setObjectName(QStringLiteral("pointCloudSource"));
  // 与工具一致的五种来源；键值与 PointCloudDisplayMode 对应。
  pointCloudCombo_->addItem(QStringLiteral("自动"), QStringLiteral("auto"));
  pointCloudCombo_->addItem(QStringLiteral("外部"), QStringLiteral("external"));
  pointCloudCombo_->addItem(QStringLiteral("导入"), QStringLiteral("imported"));
  pointCloudCombo_->addItem(QStringLiteral("同时"), QStringLiteral("both"));
  pointCloudCombo_->addItem(QStringLiteral("隐藏"), QStringLiteral("hidden"));
  // 点云来源默认“自动”：后续菜单 action 的文字与勾选也从这里初始化。
  // 视图组按钮已隐藏（见 populateSidebar），但默认值仍必须是 auto。
  const int defaultPointCloudMode = pointCloudCombo_->findData(QStringLiteral("auto"));
  pointCloudCombo_->setCurrentIndex(defaultPointCloudMode >= 0 ? defaultPointCloudMode : 0);
  connect(pointCloudCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { applyPointCloudMode(); });
  layout->addWidget(pointCloudCombo_);
  layout->addSpacing(12);

  avoidanceCheck_ = new QCheckBox(QStringLiteral("避障范围显示"), header_);
  avoidanceCheck_->setObjectName(QStringLiteral("avoidancePreviewCheck"));
  connect(avoidanceCheck_, &QCheckBox::toggled, this, [this](bool on) {
    if (auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_))
    {
      editor->setAvoidancePreviewEnabled(on);
    }
  });
  layout->addWidget(avoidanceCheck_);

  // 点云来源/避障范围显示已改到左侧动作栏：原页头行隐藏，
  // 下拉框与复选框保留为状态载体（测试/协议仍可按 objectName 访问）。
  header_->hide();
}

void JsonEditorPage::buildDisplayActions()
{
  if (pointCloudCombo_ == nullptr)
  {
    return;
  }

  // ---- 点云来源：菜单按钮 action，菜单项与下拉框选项完全一致 ----
  // 侧栏按钮在 populateSidebar() 里隐藏，action/菜单保留为状态载体。
  pointCloudSourceAction_ = new QAction(faIcon("rotate"), QString(), this);
  pointCloudSourceAction_->setObjectName(QStringLiteral("pointCloudSourceAction"));
  pointCloudSourceAction_->setText(
      QStringLiteral("点云来源：%1").arg(pointCloudCombo_->currentText()));
  pointCloudSourceAction_->setToolTip(QStringLiteral("切换/刷新点云来源"));

  pointCloudMenu_ = new QMenu(this);
  pointCloudMenu_->setObjectName(QStringLiteral("pointCloudSourceMenu"));
  pointCloudMenu_->setStyleSheet(kDarkMenuStyle);

  auto* modeGroup = new QActionGroup(pointCloudMenu_);
  modeGroup->setExclusive(true);
  for (int index = 0; index < pointCloudCombo_->count(); ++index)
  {
    auto* modeAction = pointCloudMenu_->addAction(pointCloudCombo_->itemText(index));
    modeAction->setObjectName(QStringLiteral("pointCloudMode_%1")
                                .arg(pointCloudCombo_->itemData(index).toString()));
    modeAction->setCheckable(true);
    modeAction->setData(index);
    modeAction->setChecked(index == pointCloudCombo_->currentIndex());
    modeGroup->addAction(modeAction);
  }
  connect(modeGroup, &QActionGroup::triggered, this, [this](QAction* action) {
    if (action != nullptr && pointCloudCombo_ != nullptr)
    {
      pointCloudCombo_->setCurrentIndex(action->data().toInt());
    }
  });
  pointCloudSourceAction_->setMenu(pointCloudMenu_);

  // 下拉框被程序改动时（测试/协议），同步菜单按钮文字与菜单勾选。
  connect(pointCloudCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int index) {
            if (pointCloudSourceAction_ != nullptr)
            {
              pointCloudSourceAction_->setText(
                  QStringLiteral("点云来源：%1").arg(pointCloudCombo_->itemText(index)));
            }
            if (pointCloudMenu_ != nullptr)
            {
              for (QAction* action : pointCloudMenu_->actions())
              {
                if (action->data().toInt() == index)
                {
                  action->setChecked(true);
                }
              }
            }
          });

  // ---- 避障范围显示：checkable action，按下即显示 ----
  avoidanceAction_ = new QAction(faIcon("shield-halved"), QStringLiteral("避障范围显示"), this);
  avoidanceAction_->setObjectName(QStringLiteral("avoidancePreviewAction"));
  avoidanceAction_->setToolTip(QStringLiteral("显示选中路径的避障范围"));
  avoidanceAction_->setCheckable(true);
  if (avoidanceCheck_ != nullptr)
  {
    avoidanceAction_->setChecked(avoidanceCheck_->isChecked());
    connect(avoidanceAction_, &QAction::toggled, avoidanceCheck_, &QCheckBox::setChecked);
    connect(avoidanceCheck_, &QCheckBox::toggled, avoidanceAction_, &QAction::setChecked);
  }
}

void JsonEditorPage::buildVehicleConfigAction()
{
  // 原部署主界面的「车体配置」按钮重构为侧栏 action：入口变了，对话框不变。
  vehicleConfigAction_ = new QAction(faIcon("gear"), QStringLiteral("车体配置"), this);
  vehicleConfigAction_->setObjectName(QStringLiteral("vehicleConfigAction"));
  vehicleConfigAction_->setToolTip(QStringLiteral("配置车体声光输出与业务状态约束"));
  connect(vehicleConfigAction_, &QAction::triggered, this, &JsonEditorPage::openVehicleConfig);
}

void JsonEditorPage::buildInitVehiclePoseAction()
{
  initVehiclePoseAction_ =
      new QAction(faIcon("location-crosshairs"), QStringLiteral("初始化位置"), this);
  initVehiclePoseAction_->setObjectName(QStringLiteral("initVehiclePoseAction"));
  initVehiclePoseAction_->setToolTip(
      QStringLiteral("设置车辆初始位姿并写入车体 ndt_init_pose.yaml（位置 + 四元数）"));
  connect(initVehiclePoseAction_, &QAction::triggered, this,
          &JsonEditorPage::openInitVehiclePoseDialog);
}

void JsonEditorPage::openInitVehiclePoseDialog()
{
  if (initPoseDialogOpen_)
  {
    return;
  }

  const bool remote = vehicleLinked_ && vehicleFs_ != nullptr;
  // 路径与读写通道和启动时的位姿初始化共用，避免两个入口落到不同文件。
  const InitPoseIo io = makeInitPoseIo(vehicleFs_, vehicleLinked_, vehicleFsRoot_);

  NdtInitPose initial;
  if (vehiclePoseValid_)
  {
    initial.x = vehiclePoseX_;
    initial.y = vehiclePoseY_;
    initial.z = vehiclePoseZ_;
    initial.qx = vehiclePoseQx_;
    initial.qy = vehiclePoseQy_;
    initial.qz = vehiclePoseQz_;
    initial.qw = vehiclePoseQw_;
  }

  auto currentPose = [guard = QPointer<JsonEditorPage>(this)](NdtInitPose* pose) {
    if (!guard || pose == nullptr || !guard->vehiclePoseValid_)
    {
      return false;
    }
    pose->x = guard->vehiclePoseX_;
    pose->y = guard->vehiclePoseY_;
    pose->z = guard->vehiclePoseZ_;
    pose->qx = guard->vehiclePoseQx_;
    pose->qy = guard->vehiclePoseQy_;
    pose->qz = guard->vehiclePoseQz_;
    pose->qw = guard->vehiclePoseQw_;
    return true;
  };

  ui::InitVehiclePoseDialog dialog(io.displayPath, io.read, io.write, initial, currentPose, this);
  initPoseDialogOpen_ = true;
  const int result = forklift_nav::DialogPresenter::exec(&dialog, this);
  initPoseDialogOpen_ = false;
  if (result != QDialog::Accepted)
  {
    return;
  }

  const NdtInitPose pose = dialog.pose();
  setVehiclePoseFull(pose.x, pose.y, pose.z, pose.qx, pose.qy, pose.qz, pose.qw);
  status(remote ? QStringLiteral("初始化位置已写入车体：%1").arg(io.displayPath)
                : QStringLiteral("初始化位置已写入本机：%1").arg(io.displayPath));
}

bool JsonEditorPage::loadVehicleInitPose()
{
  // 冷启动专用：实时 /current_pose 或用户手工「初始化位置」优先，绝不用文件值覆盖。
  if (initPoseLoadInFlight_ || initPoseDialogOpen_ ||
      (vehiclePoseValid_ && !vehiclePoseFromInitPose_))
  {
    return false;
  }

  const bool remote = vehicleLinked_ && vehicleFs_ != nullptr;
  bool& attempted = remote ? initPoseVehicleAttempted_ : initPoseLocalAttempted_;
  if (attempted)
  {
    return false;
  }
  attempted = true;

  const InitPoseIo io = makeInitPoseIo(vehicleFs_, vehicleLinked_, vehicleFsRoot_);
  const QString details =
      QStringLiteral("%1：%2").arg(remote ? QStringLiteral("车体") : QStringLiteral("本机"),
                                   io.displayPath);
  const quint64 token = ++initPoseLoadToken_;
  initPoseLoadInFlight_ = true;

  QPointer<JsonEditorPage> guard(this);
  auto apply = [guard, token, details](bool ok, const QByteArray& data, const QString& error) {
    JsonEditorPage* page = guard.data();
    if (page == nullptr || page->initPoseLoadToken_ != token)
    {
      return;
    }
    page->initPoseLoadInFlight_ = false;

    if (!ok)
    {
      // 文件不存在是正常状态：离线编辑/车体还没配初始位置时等实时位姿即可。
      if (view::isNotFoundError(error))
      {
        qInfo().noquote() << QStringLiteral("未找到初始化位置文件（%1）").arg(details);
        return;
      }
      page->logVehicleAssetLoad(QStringLiteral("读取初始化位置文件失败"),
                                QStringLiteral("%1（%2）").arg(details, error), true);
      return;
    }
    if (data.trimmed().isEmpty())
    {
      // 空文件等同于“没有配置初始位置”：弹窗保存时才会写入规范结构。
      qInfo().noquote() << QStringLiteral("初始化位置文件为空（%1）").arg(details);
      return;
    }

    NdtInitPose pose;
    QString parseError;
    if (!parseNdtInitPoseYaml(data, &pose, &parseError))
    {
      page->logVehicleAssetLoad(QStringLiteral("初始化位置文件内容无法识别"),
                                QStringLiteral("%1（%2）").arg(details, parseError), true);
      return;
    }
    // 读文件期间实时 /current_pose 或手工初始化可能已到位：文件值作废。
    if (page->vehiclePoseValid_ && !page->vehiclePoseFromInitPose_)
    {
      return;
    }

    // 只摆放画布显示位姿，不写进程内 /current_pose：启动文件值不能冒充实时话题数据，
    // 否则调试台/独立工具位姿弹窗/在车辆位置添加站点都会读到偏差的坐标。
    page->applyVehicleDisplayPose(pose.x, pose.y, pose.z, pose.qx, pose.qy, pose.qz, pose.qw);
    page->vehiclePoseFromInitPose_ = true;
    page->logVehicleAssetLoad(QStringLiteral("按初始化位置文件摆放车体位姿（仅显示）"), details,
                              false);
    page->statusTransient(QStringLiteral("车体位置已按 ndt_init_pose.yaml 初始化：X=%1 m，Y=%2 m（仅显示）")
                     .arg(pose.x, 0, 'f', 2)
                     .arg(pose.y, 0, 'f', 2));
    // 打开地图/切楼层/首次显示的取景可能已经跑过（当时还没有位姿），补一次车体优先取景。
    QTimer::singleShot(0, page, [page]() { page->fitViewToTarget(false); });
  };

  io.read(apply);
  return true;
}

void JsonEditorPage::buildQuickAddStationAction()
{
  quickAddStationAction_ =
      new QAction(faIcon("circle-plus"), QStringLiteral("快速添加站点"), this);
  quickAddStationAction_->setObjectName(QStringLiteral("quickAddStationAction"));
  quickAddStationAction_->setToolTip(
      QStringLiteral("开启后按 P 在车体位置添加站点（A/D 始终为逆时针/顺时针旋转）"));
  quickAddStationAction_->setCheckable(true);
  connect(quickAddStationAction_, &QAction::toggled, this, [this](bool on) {
    applyEditorShortcutOverrides();
    if (quickAddStatusSuppressed_)
    {
      return;
    }
    status(on ? QStringLiteral("快速添加站点：开（画布上按 P 在车体位置添加站点）")
              : QStringLiteral("快速添加站点：关（P 不再添加站点；A 仍为逆时针旋转）"));
  });
}

void JsonEditorPage::buildFitViewAction()
{
  fitViewAction_ =
      new QAction(faIcon("location-crosshairs"), QStringLiteral("定位车体"), this);
  fitViewAction_->setObjectName(QStringLiteral("fitViewAction"));
  connect(fitViewAction_, &QAction::triggered, this, [this]() { fitViewToTarget(true); });
  updateFitViewActionHint();

  // 顶栏顺序：控制车辆 → 定位车体 → 保存。需求 3：不再放左侧「地图」分组。
  if (groupToolBar_ != nullptr && saveMapAction_ != nullptr)
  {
    groupToolBar_->insertAction(saveMapAction_, fitViewAction_);
  }
}

void JsonEditorPage::updateFitViewActionHint()
{
  if (fitViewAction_ == nullptr)
  {
    return;
  }
  // 未连接时按钮仍可点击：点击后由 fitViewToTarget(true) 弹出统一连接提示。
  fitViewAction_->setToolTip(
      vehicleLinked_
          ? QStringLiteral("以车体位置为中心定位视图；已连接但未收到车体位姿时以当前楼层"
                           "地图取景（点云不参与）")
          : QStringLiteral("未连接车体：点击将弹出连接提示；连接后可定位到车体位置"));
}

void JsonEditorPage::buildSearchAction()
{
  searchAction_ = new QAction(faIcon("magnifying-glass"), QStringLiteral("搜索"), this);
  searchAction_->setObjectName(QStringLiteral("searchAction"));
  searchAction_->setToolTip(
      QStringLiteral("搜索当前楼层的站点（ID / 名称 / 点类型），选中后画布定位并高亮"));
  connect(searchAction_, &QAction::triggered, this, [this]() {
    if (auto* editor = editorWidget())
    {
      editor->openSearchDialog();
      return;
    }
    status(QStringLiteral("尚未打开地图，无法搜索站点"));
  });
  // 顶栏顺序：控制车辆 → 定位车体 → 搜索 → 保存（搜索紧挨保存左侧）。
  if (groupToolBar_ != nullptr && saveMapAction_ != nullptr)
  {
    groupToolBar_->insertAction(saveMapAction_, searchAction_);
  }
}

void JsonEditorPage::buildMeasureAction()
{
  measureAction_ = new QAction(faIcon("ruler"), QStringLiteral("标尺测距"), this);
  measureAction_->setObjectName(QStringLiteral("measureAction"));
  measureAction_->setCheckable(true);
  measureAction_->setChecked(false);
  measureAction_->setToolTip(
      QStringLiteral("按下开始测距：第一次点击定起点，移动显示实时距离，再次点击固定（Ctrl+Q）"));
  connect(measureAction_, &QAction::toggled, this, [this](bool on) {
    auto* editor = editorWidget();
    if (editor == nullptr)
    {
      // 极端情况（构造未完成/测试桩）：按钮不能停在按下态。
      updateMeasureAction(false);
      return;
    }
    if (on)
    {
      editor->startMeasure();
    }
    else
    {
      editor->finishMeasure();
    }
    // 工具可能因“没有地图”拒绝进入测距：以工具状态回弹按钮，避免假按下。
    updateMeasureAction(editor->isMeasuring());
  });
}

void JsonEditorPage::updateMeasureAction(bool measuring)
{
  if (measureAction_ == nullptr || measureAction_->isChecked() == measuring)
  {
    return;
  }
  // 工具状态是唯一权威：回写勾选不能反过来再触发 toggled。
  const QSignalBlocker blocker(measureAction_);
  measureAction_->setChecked(measuring);
}

void JsonEditorPage::endMeasure()
{
  if (auto* editor = editorWidget())
  {
    if (editor->isMeasuring())
    {
      editor->finishMeasure();
    }
  }
  updateMeasureAction(false);
}

void JsonEditorPage::buildZoneHighlightAction()
{
  zoneHighlightAction_ = new QAction(faIcon("eye"), QStringLiteral("区域站点"), this);
  zoneHighlightAction_->setObjectName(QStringLiteral("zoneHighlightAction"));
  zoneHighlightAction_->setCheckable(false);
  zoneHighlightAction_->setToolTip(
      QStringLiteral("打开区域站点列表：按区域查看、搜索筛选，点击区域名称高亮对应站点"));
  // 需求 6：点击“区域站点”按钮直接打开窗口，不再显示快捷亮起菜单。
  connect(zoneHighlightAction_, &QAction::triggered, this,
          &JsonEditorPage::openZoneStationDialog);

  // 闪烁定时器：周期取 display.zone_flash_period_ms（200–5000ms，默认 800）。
  const int period =
      view::ConfigStore::intValue(QStringLiteral("zone_flash_period_ms"), 800, 200, 5000);
  zoneFlashTimer_ = new QTimer(this);
  zoneFlashTimer_->setObjectName(QStringLiteral("zoneFlashTimer"));
  zoneFlashTimer_->setInterval(period);
  connect(zoneFlashTimer_, &QTimer::timeout, this, [this]() {
    zoneFlashPhase_ = !zoneFlashPhase_;
    refreshZoneHighlight();
  });
}

QStringList JsonEditorPage::effectiveZoneHighlightNodeIds() const
{
  if (zoneStationDialog_ != nullptr && zoneStationDialog_->isVisible() &&
      zoneManagementHighlightEnabled_)
  {
    return zoneManagementNodeIds_;
  }
  return {};
}

void JsonEditorPage::openZoneStationDialog()
{
  if (zoneStationDialog_ == nullptr)
  {
    auto* dialog = new ui::ZoneStationDialog(this);
    // 非模态工具窗口：浮在宿主旁，不挡画布操作；关闭只隐藏，下次复用同一实例。
    dialog->setWindowFlags(dialog->windowFlags() | Qt::Tool);
    dialog->setModal(false);
    dialog->setAttribute(Qt::WA_DeleteOnClose, false);
    zoneStationDialog_ = dialog;
    connect(dialog, &ui::ZoneStationDialog::highlightChanged, this,
            &JsonEditorPage::applyZoneHighlightSelection);
  }

  // 每次点击「区域管理」都重新取当前楼层数据（地图可能刚切层/编辑过）。
  reloadZoneStationDialog();
  ui::ZoneStationDialog* dialog = zoneStationDialog_.data();
  const bool wasVisible = dialog->isVisible();
  if (!wasVisible)
  {
    dialog->show();
    // 默认居中会盖住大半个画布；靠宿主右侧摆放，左侧留出地图区域看闪烁效果。
    QWidget* owner = window();
    if (owner != nullptr && owner->isVisible())
    {
      const QRect frame = owner->frameGeometry();
      int left = frame.right() - dialog->width() - 24;
      int top = frame.top() + 80;
      // 宿主窗口可能靠屏幕边/本身比屏幕大：按对话框所在屏幕的可用区域夹取，
      // 保证右侧列、关闭按钮和右下角缩放握把不被裁出屏幕。
      QScreen* screen =
          QGuiApplication::screenAt(owner->mapToGlobal(owner->rect().center()));
      if (screen == nullptr)
      {
        screen = QGuiApplication::primaryScreen();
      }
      if (screen != nullptr)
      {
        const QRect available = screen->availableGeometry();
        const int minLeft = available.left() + 16;
        const int minTop = available.top() + 16;
        const int maxLeft = qMax(minLeft, available.right() - dialog->width() - 16);
        const int maxTop = qMax(minTop, available.bottom() - dialog->height() - 16);
        left = qBound(minLeft, left, maxLeft);
        top = qBound(minTop, top, maxTop);
      }
      dialog->move(left, top);
    }
  }
  dialog->raise();
  dialog->activateWindow();
}

void JsonEditorPage::reloadZoneStationDialog()
{
  if (zoneStationDialog_ == nullptr)
  {
    return;
  }
  QVector<ui::ZoneStationEntry> entries;
  auto* editor = editorWidget();
  if (editor != nullptr)
  {
    const auto rows = editor->zoneStationRows(currentFloor());
    entries.reserve(rows.size());
    for (const auto& row : rows)
    {
      ui::ZoneStationEntry entry;
      entry.zoneId = row.zoneId;
      entry.zoneName = row.zoneName;
      entry.zoneType = row.zoneType;
      entry.subTypes = row.subTypes;
      entry.nodeId = row.nodeId;
      entry.nodeName = row.nodeName;
      entry.floor = row.floor;
      entries.append(entry);
    }
  }
  zoneStationDialog_->setStations(entries, currentFloor());
}

void JsonEditorPage::applyZoneHighlightSelection(bool enabled, const QStringList& stationIds)
{
  const bool dialogVisible =
      zoneStationDialog_ != nullptr && zoneStationDialog_->isVisible();
  zoneManagementHighlightEnabled_ = enabled && dialogVisible;
  zoneManagementNodeIds_ =
      zoneManagementHighlightEnabled_ ? stationIds : QStringList();
  // 每次切片变化都从亮态开始，筛选结果不会停在暗态看不清。
  zoneFlashPhase_ = false;
  updateZoneFlashTimer();
  refreshZoneHighlight();
}

void JsonEditorPage::updateZoneFlashTimer()
{
  if (zoneFlashTimer_ == nullptr)
  {
    return;
  }
  const bool active = isVisible() && editorWidget() != nullptr &&
                      !effectiveZoneHighlightNodeIds().isEmpty();
  if (!active)
  {
    zoneFlashTimer_->stop();
    return;
  }
  if (!zoneFlashTimer_->isActive())
  {
    zoneFlashTimer_->start();
  }
}

void JsonEditorPage::refreshZoneHighlight()
{
  view::IMapView* target = mapView();
  if (target == nullptr)
  {
    return;
  }
  auto* editor = editorWidget();
  const QStringList highlightIds = effectiveZoneHighlightNodeIds();
  if (editor == nullptr || highlightIds.isEmpty())
  {
    target->clearMarkerLayer(view::MarkerLayer::Highlight);
    return;
  }
  QSet<QString> allowed;
  allowed.reserve(highlightIds.size());
  for (const QString& id : highlightIds)
  {
    allowed.insert(id);
  }
  QVector<forklift_nav::JsonEditorWidget::ZoneHighlightStation> stations;
  for (const auto& station : editor->zoneHighlightStations(currentFloor()))
  {
    if (allowed.contains(station.id))
    {
      stations.push_back(station);
    }
  }
  if (stations.isEmpty())
  {
    target->clearMarkerLayer(view::MarkerLayer::Highlight);
    return;
  }
  // 颜色/透明度/尺寸走 display 配置（需求 12 修订）：默认半透明黑色圆盘，
  // 直径 = zone_highlight_scale × station_size；圆盘以站点为圆心、平铺在地面上。
  QColor color(view::ConfigStore::value(QStringLiteral("zone_highlight_color"),
                                        kDefaultZoneHighlightColor)
                   .trimmed());
  if (!color.isValid())
  {
    color = QColor(kDefaultZoneHighlightColor);
  }
  bool sizeOk = false;
  const double stationSize =
      view::ConfigStore::value(QStringLiteral("station_size")).toDouble(&sizeOk);
  const double scale = displayNumber(QStringLiteral("zone_highlight_scale"),
                                     kDefaultZoneHighlightScale, 0.5, 20.0);
  const double diameter = (sizeOk && stationSize > 0.0 ? stationSize : 0.12) * scale;
  const double radius = diameter * 0.5;
  const double opacity =
      displayNumber(QStringLiteral("zone_highlight_alpha"), kDefaultZoneHighlightAlpha, 0.05, 1.0);
  float alpha = static_cast<float>(color.alphaF() * opacity);
  if (zoneFlashPhase_)
  {
    alpha *= kZoneFlashLowFactor;
  }
  view::Rgba rgba;
  rgba.r = float(color.redF());
  rgba.g = float(color.greenF());
  rgba.b = float(color.blueF());
  rgba.a = alpha;

  QVector<view::MapMarker> markers;
  markers.reserve(stations.size());
  int markerId = 0;
  constexpr double kPi = 3.14159265358979323846;
  const double step = 2.0 * kPi / kZoneCircleSegments;
  for (const auto& station : stations)
  {
    view::MapMarker marker;
    marker.ns = QStringLiteral("json_zone_highlight_disc");
    marker.id = markerId++;
    // 用三角扇画平铺圆盘，而不是球体：圆形区域半透明，站点球仍在其中心可见。
    marker.shape = view::MarkerShape::TriangleList;
    marker.color = rgba;
    marker.points.reserve(kZoneCircleSegments * 3);
    const QVector3D center(static_cast<float>(station.x), static_cast<float>(station.y),
                           static_cast<float>(station.z + kZoneCircleZLift));
    for (int segment = 0; segment < kZoneCircleSegments; ++segment)
    {
      const double a0 = step * segment;
      const double a1 = step * (segment + 1);
      marker.points.append(center);
      marker.points.append(QVector3D(
          static_cast<float>(station.x + radius * std::cos(a0)),
          static_cast<float>(station.y + radius * std::sin(a0)), center.z()));
      marker.points.append(QVector3D(
          static_cast<float>(station.x + radius * std::cos(a1)),
          static_cast<float>(station.y + radius * std::sin(a1)), center.z()));
    }
    markers.push_back(marker);
  }
  // setMarkers() 按 key 增量合并，不会移除本次集合之外的旧图元；切换快捷亮起/
  // 搜索筛选后站点集合会缩小，必须先清层再写，否则旧圆盘会残留在画布上。
  target->clearMarkerLayer(view::MarkerLayer::Highlight);
  target->setMarkers(view::MarkerLayer::Highlight, markers);
}

void JsonEditorPage::buildEraseAction()
{
  erasePointsAction_ = new QAction(faIcon("eraser"), QStringLiteral("橡皮擦"), this);
  erasePointsAction_->setObjectName(QStringLiteral("erasePointsAction"));
  erasePointsAction_->setCheckable(true);
  erasePointsAction_->setEnabled(false);
  // 默认隐藏：deployment.show_eraser=true 才在左侧「地图」分组显示。
  erasePointsAction_->setVisible(showEraser_);
  erasePointsAction_->setToolTip(
      QStringLiteral("当前楼层没有可擦除的点云图（先导入点云并等待出图）"));

  rasterEraser_ = new RasterEraser(eraserRadiusPx_);

  auto* menu = new QMenu(this);
  menu->setObjectName(QStringLiteral("eraserMenu"));
  auto* sizeGroup = new QActionGroup(menu);
  sizeGroup->setExclusive(true);
  const auto addSizeAction = [this, menu, sizeGroup](const QString& text, const QString& name,
                                                     int radiusPx) {
    auto* action = new QAction(text, menu);
    action->setObjectName(name);
    action->setCheckable(true);
    action->setData(radiusPx);
    action->setChecked(radiusPx == eraserRadiusPx_);
    sizeGroup->addAction(action);
    menu->addAction(action);
    connect(action, &QAction::triggered, this, [this, action]() {
      const int radius = action->data().toInt();
      if (radius <= 0)
      {
        return;
      }
      eraserRadiusPx_ = radius;
      if (rasterEraser_ != nullptr)
      {
        rasterEraser_->setRadiusPx(radius);
      }
      if (eraserActive_)
      {
        applyEraserCursor();
      }
      status(QStringLiteral("橡皮擦笔刷：%1（半径 %2 px）")
                 .arg(action->text(), QString::number(radius)));
    });
  };
  addSizeAction(QStringLiteral("小（6 px）"), QStringLiteral("eraserSizeSmallAction"), 6);
  addSizeAction(QStringLiteral("中（12 px）"), QStringLiteral("eraserSizeMediumAction"), 12);
  addSizeAction(QStringLiteral("大（24 px）"), QStringLiteral("eraserSizeLargeAction"), 24);

  menu->addSeparator();
  eraserUndoAction_ = menu->addAction(QStringLiteral("撤销上一笔擦除 (Ctrl+Z)"));
  eraserUndoAction_->setObjectName(QStringLiteral("eraserUndoAction"));
  eraserUndoAction_->setEnabled(false);
  connect(eraserUndoAction_, &QAction::triggered, this,
          &JsonEditorPage::undoEraserStroke);
  eraserExitAction_ = menu->addAction(QStringLiteral("退出橡皮擦 (Esc)"));
  eraserExitAction_->setObjectName(QStringLiteral("eraserExitAction"));
  eraserExitAction_->setEnabled(false);
  connect(eraserExitAction_, &QAction::triggered, this,
          [this]() { setEraserActive(false); });

  erasePointsAction_->setMenu(menu);
  connect(erasePointsAction_, &QAction::toggled, this,
          [this](bool checked) { setEraserActive(checked); });
}

bool JsonEditorPage::canErasePointImage() const
{
  auto* canvas = editor_ != nullptr
                     ? editor_->findChild<forklift_nav::RvizEmbedWidget*>()
                     : nullptr;
  if (canvas == nullptr)
  {
    return false;
  }
  const int floor = currentFloor();
  if (!canvas->hasImportedPointCloudImage(floor) ||
      !canvas->importedPointCloudDisplayEnabled())
  {
    return false;
  }
  const QVector<view::MapImageLayer> images = canvas->importedPointCloudImages(floor);
  for (const view::MapImageLayer& layer : images)
  {
    if (layer.isValid() && layer.image.hasAlphaChannel())
    {
      return true;
    }
  }
  return false;
}

void JsonEditorPage::updateEraserUndoState()
{
  auto* canvas = editor_ != nullptr
                     ? editor_->findChild<forklift_nav::RvizEmbedWidget*>()
                     : nullptr;
  const bool canUndo = eraserActive_ && rasterEraser_ != nullptr && canvas != nullptr &&
                       rasterEraser_->hasUndo(canvas, currentFloor());
  if (eraserUndoAction_ != nullptr)
  {
    eraserUndoAction_->setEnabled(canUndo);
  }
  if (eraserUndoShortcut_ != nullptr)
  {
    // Ctrl+Z 只在橡皮擦激活时抢占；即使当前没有记录也保持可触发，
    // 由 undoEraserStroke() 给出“没有可撤销”的提示。
    eraserUndoShortcut_->setEnabled(eraserActive_ && isVisible());
  }
  if (eraserExitAction_ != nullptr)
  {
    eraserExitAction_->setEnabled(eraserActive_);
  }
}

void JsonEditorPage::updateEraserActionState()
{
  const bool canErase = canErasePointImage();
  auto* canvas = editor_ != nullptr
                     ? editor_->findChild<forklift_nav::RvizEmbedWidget*>()
                     : nullptr;
  if (erasePointsAction_ != nullptr)
  {
    erasePointsAction_->setEnabled(canErase);
    if (canErase)
    {
      const QString size = eraserRadiusPx_ == 6    ? QStringLiteral("小")
                           : eraserRadiusPx_ == 12 ? QStringLiteral("中")
                           : eraserRadiusPx_ == 24 ? QStringLiteral("大")
                                                   : QString::number(eraserRadiusPx_);
      erasePointsAction_->setToolTip(
          QStringLiteral("橡皮擦（笔刷：%1 / %2 px）：按住左键拖动擦除点图；"
                         "箭头选择笔刷/撤销，Ctrl+Z 撤销上一笔，Esc 退出")
              .arg(size, QString::number(eraserRadiusPx_)));
    }
    else if (canvas != nullptr && canvas->hasImportedPointCloudImage(currentFloor()))
    {
      erasePointsAction_->setToolTip(
          QStringLiteral("点云来源为隐藏/外部，切回自动或导入后可擦除点图"));
    }
    else
    {
      erasePointsAction_->setToolTip(
          QStringLiteral("当前楼层没有可擦除的点云图（先导入点云并等待出图）"));
    }
  }

  if (rasterEraser_ != nullptr && canvas != nullptr)
  {
    rasterEraser_->pruneUndoHistory(canvas, currentFloor());
  }

  if (!canErase && eraserActive_ && !eraserEnding_)
  {
    setEraserActive(false);
  }
  updateEraserUndoState();
}

void JsonEditorPage::applyEraserCursor()
{
  if (canvasView_ == nullptr)
  {
    return;
  }
  const int radius = std::max(2, eraserRadiusPx_);
  const int diameter = radius * 2 + 3;
  QPixmap pixmap(diameter, diameter);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(QPen(QColor(0, 0, 0, 190), 2.0));
  painter.drawEllipse(QRectF(1.0, 1.0, diameter - 2.0, diameter - 2.0));
  painter.setPen(QPen(QColor(255, 255, 255, 230), 1.0));
  painter.drawEllipse(QRectF(2.0, 2.0, diameter - 4.0, diameter - 4.0));
  painter.end();
  canvasView_->setCursor(QCursor(pixmap, diameter / 2, diameter / 2));
}

void JsonEditorPage::restoreEraserCursor()
{
  if (canvasView_ != nullptr && canvasCursorSaved_)
  {
    canvasView_->setCursor(previousCanvasCursor_);
  }
  canvasCursorSaved_ = false;
}

void JsonEditorPage::setEraserActive(bool active)
{
  if (active)
  {
    if (eraserActive_)
    {
      updateEraserUndoState();
      return;
    }
    if (!canErasePointImage())
    {
      if (erasePointsAction_ != nullptr)
      {
        const QSignalBlocker blocker(erasePointsAction_);
        erasePointsAction_->setChecked(false);
      }
      status(QStringLiteral("橡皮擦：当前楼层没有可显示的点云图"));
      updateEraserActionState();
      return;
    }

    auto* canvas = editor_ != nullptr
                       ? editor_->findChild<forklift_nav::RvizEmbedWidget*>()
                       : nullptr;
    if (canvas != nullptr)
    {
      canvas->resetInteractionState();
    }
    eraserActive_ = true;
    if (canvasView_ != nullptr)
    {
      if (!canvasCursorSaved_)
      {
        previousCanvasCursor_ = canvasView_->cursor();
        canvasCursorSaved_ = true;
      }
      canvasView_->setFocus(Qt::MouseFocusReason);
      applyEraserCursor();
    }
    applyEditorShortcutOverrides();
    updateEraserUndoState();
    const QString size = eraserRadiusPx_ == 6    ? QStringLiteral("小")
                         : eraserRadiusPx_ == 12 ? QStringLiteral("中")
                         : eraserRadiusPx_ == 24 ? QStringLiteral("大")
                                                 : QString::number(eraserRadiusPx_);
    status(QStringLiteral("橡皮擦：按住左键拖动擦除点图（笔刷：%1 / %2 px）；"
                          "Ctrl+Z 撤销上一笔，Esc 或再次点击退出")
               .arg(size, QString::number(eraserRadiusPx_)));
    return;
  }

  if (!eraserActive_ || eraserEnding_)
  {
    return;
  }
  eraserEnding_ = true;
  finishEraserStroke();
  eraserActive_ = false;
  if (erasePointsAction_ != nullptr && erasePointsAction_->isChecked())
  {
    const QSignalBlocker blocker(erasePointsAction_);
    erasePointsAction_->setChecked(false);
  }
  restoreEraserCursor();
  applyEditorShortcutOverrides();
  updateEraserUndoState();
  eraserEnding_ = false;
  status(QStringLiteral("橡皮擦：已退出"));
}

bool JsonEditorPage::beginEraserStroke(const QPoint& screenPos)
{
  if (!eraserActive_ || rasterEraser_ == nullptr || canvasView_ == nullptr)
  {
    return false;
  }
  auto* canvas = editor_ != nullptr
                     ? editor_->findChild<forklift_nav::RvizEmbedWidget*>()
                     : nullptr;
  if (canvas == nullptr ||
      !rasterEraser_->begin(canvas, canvasView_, currentFloor(), screenPos))
  {
    status(QStringLiteral("橡皮擦：请点在点云图范围内"));
    updateEraserUndoState();
    return false;
  }
  updateEraserUndoState();
  return true;
}

void JsonEditorPage::finishEraserStroke()
{
  if (rasterEraser_ == nullptr || !rasterEraser_->stroking())
  {
    return;
  }
  const bool committed = rasterEraser_->finish();
  const std::uint64_t erased = rasterEraser_->lastStrokeErasedPixels();
  if (erased > 0)
  {
    if (committed)
    {
      status(QStringLiteral("已擦除 %1 个点像素（仅画布内存；PCD/原图未修改）")
                 .arg(static_cast<qulonglong>(erased)));
      logPointCloudFrame(
          QStringLiteral("擦除 %1 个点像素（未写 PCD/PNG）")
              .arg(static_cast<qulonglong>(erased)),
          QStringLiteral("点云图擦除"));
    }
    else
    {
      status(QStringLiteral("点云图已变化，本次擦除未提交"));
    }
  }
  updateEraserUndoState();
}

void JsonEditorPage::undoEraserStroke()
{
  if (!eraserActive_ || rasterEraser_ == nullptr)
  {
    return;
  }
  if (rasterEraser_->stroking())
  {
    status(QStringLiteral("橡皮擦：请先松开左键再撤销"));
    return;
  }
  auto* canvas = editor_ != nullptr
                     ? editor_->findChild<forklift_nav::RvizEmbedWidget*>()
                     : nullptr;
  if (canvas == nullptr)
  {
    return;
  }
  const RasterEraser::UndoResult result =
      rasterEraser_->undoLast(canvas, currentFloor());
  if (result == RasterEraser::UndoResult::Undone)
  {
    status(QStringLiteral("已撤销上一笔擦除"));
    logPointCloudFrame(QStringLiteral("撤销上一笔擦除"), QStringLiteral("点云图擦除"));
  }
  else if (result == RasterEraser::UndoResult::LayerMissing)
  {
    status(QStringLiteral("原图层已被重新生成，无法撤销这次擦除"));
  }
  else
  {
    status(QStringLiteral("橡皮擦：没有可撤销的擦除"));
  }
  updateEraserUndoState();
}

void JsonEditorPage::buildPointCloudAlignAction()
{
  // 点云偏移改由车体/本机的 map_transforms.yaml 在导入时自动应用；
  // 手动「点云对齐…」入口不再出现在侧栏（保留动作/对画框代码但隐藏）。
  alignPointCloudAction_ =
      new QAction(faIcon("location-crosshairs"), QStringLiteral("点云对齐…"), this);
  alignPointCloudAction_->setObjectName(QStringLiteral("alignPointCloudAction"));
  alignPointCloudAction_->setToolTip(
      QStringLiteral("平移/旋转导入点云的显示坐标；偏移由 map_transforms.yaml 配置"));
  alignPointCloudAction_->setEnabled(false);
  alignPointCloudAction_->setVisible(false);
  connect(alignPointCloudAction_, &QAction::triggered, this,
          &JsonEditorPage::openPointCloudAlignDialog);
}

void JsonEditorPage::openPointCloudAlignDialog()
{
  if (!pointCloudAlignDialog_.isNull())
  {
    pointCloudAlignDialog_->raise();
    pointCloudAlignDialog_->activateWindow();
    return;
  }

  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  if (canvas == nullptr)
  {
    status(QStringLiteral("画布尚未就绪，无法对齐点云"));
    return;
  }
  const int floor = currentFloor();
  if (!canvas->importedPointCloudAvailableForFloor(floor))
  {
    status(QStringLiteral("当前楼层没有导入点云，无法对齐"));
    return;
  }

  QMap<int, view::XyBounds> floors;
  if (workspace_ != nullptr && workspace_->hasDocument())
  {
    floors = floorNodeBounds(workspace_->document());
  }
  const auto floorIt = floors.constFind(floor);
  const bool hasStations = floorIt != floors.constEnd();

  const view::PointCloudDisplayTransform original = canvas->importedPointCloudTransform(floor);
  QPointF rawLow;
  QPointF rawHigh;
  const bool hasRaw = canvas->importedPointCloudRawBounds(floor, &rawLow, &rawHigh);
  const view::XyBounds rawBounds =
      hasRaw ? boundsFromCorners(rawLow, rawHigh) : view::XyBounds();

  auto* dialog = new QDialog(this);
  dialog->setObjectName(QStringLiteral("pointCloudAlignDialog"));
  dialog->setWindowTitle(QStringLiteral("点云对齐"));
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setMinimumWidth(430);
  dialog->setStyleSheet(QStringLiteral(
      "QDialog { background:#2b2f33; }"
      "QLabel { color:#e8edf2; font-size:12px; }"
      "QLabel[role=\"hint\"] { color:#8fa0ae; font-size:11px; }"
      "QDoubleSpinBox { color:#f0f0f0; background:#3a3a3a; border:1px solid #666666;"
      "  border-radius:3px; padding:3px 6px; min-height:24px; }"
      "QCheckBox { color:#e8edf2; font-size:12px; }"
      "QPushButton { color:#f0f0f0; background:#404040; border:1px solid #666666;"
      "  border-radius:3px; padding:4px 10px; min-height:24px; font-size:12px; }"
      "QPushButton:hover { background:#505050; }"
      "QPushButton:disabled { color:#888888; background:#333333; border-color:#4a4a4a; }"));

  auto* layout = new QVBoxLayout(dialog);
  layout->setContentsMargins(14, 12, 14, 12);
  layout->setSpacing(8);

  QString summaryText = QStringLiteral("当前楼层：F%1\n导入点云：%2 点\n原始范围：%3")
                            .arg(floor)
                            .arg(static_cast<qulonglong>(canvas->importedPointCloudDisplayCount()))
                            .arg(hasRaw ? formatXyRange(rawBounds) : QStringLiteral("—"));
  summaryText +=
      QStringLiteral("\n本层站点：%1")
          .arg(hasStations ? formatXyRange(floorIt.value())
                           : QStringLiteral("无站点（不能自动对齐）"));
  auto* summary = new QLabel(summaryText, dialog);
  summary->setObjectName(QStringLiteral("alignSummary"));
  summary->setWordWrap(true);
  summary->setTextInteractionFlags(Qt::NoTextInteraction);
  layout->addWidget(summary);

  const auto makeSpin = [dialog](const QString& name, const QString& suffix, double minimum,
                                 double maximum, double step, int decimals) {
    auto* spin = new QDoubleSpinBox(dialog);
    spin->setObjectName(name);
    spin->setRange(minimum, maximum);
    spin->setSingleStep(step);
    spin->setDecimals(decimals);
    spin->setSuffix(suffix);
    spin->setAccelerated(true);
    // 输入过程中不触发：避免每敲一个字符就重建整份显示点云。
    spin->setKeyboardTracking(false);
    return spin;
  };
  auto* dx = makeSpin(QStringLiteral("alignDx"), QStringLiteral(" m"), -100000.0, 100000.0, 0.1, 3);
  auto* dy = makeSpin(QStringLiteral("alignDy"), QStringLiteral(" m"), -100000.0, 100000.0, 0.1, 3);
  auto* yaw =
      makeSpin(QStringLiteral("alignYaw"), QStringLiteral(" °"), -180.0, 180.0, 0.5, 2);

  auto* grid = new QGridLayout();
  grid->setHorizontalSpacing(8);
  grid->setVerticalSpacing(6);
  grid->addWidget(new QLabel(QStringLiteral("平移 X"), dialog), 0, 0);
  grid->addWidget(dx, 0, 1);
  grid->addWidget(new QLabel(QStringLiteral("平移 Y"), dialog), 1, 0);
  grid->addWidget(dy, 1, 1);
  grid->addWidget(new QLabel(QStringLiteral("旋转（绕坐标原点）"), dialog), 2, 0);
  grid->addWidget(yaw, 2, 1);
  grid->setColumnStretch(1, 1);
  layout->addLayout(grid);

  auto* buttonRow = new QHBoxLayout();
  auto* autoButton = new QPushButton(QStringLiteral("按本层站点范围对齐"), dialog);
  autoButton->setObjectName(QStringLiteral("alignAutoButton"));
  autoButton->setEnabled(hasStations && hasRaw);
  autoButton->setToolTip(hasStations
                             ? QStringLiteral("把点云中心放到本层站点范围中心（保留当前旋转）")
                             : QStringLiteral("本层没有站点，无法自动对齐"));
  auto* resetButton = new QPushButton(QStringLiteral("恢复原始坐标"), dialog);
  resetButton->setObjectName(QStringLiteral("alignResetButton"));
  buttonRow->addWidget(autoButton);
  buttonRow->addWidget(resetButton);
  buttonRow->addStretch();
  layout->addLayout(buttonRow);

  auto* hint =
      new QLabel(QStringLiteral("仅调整显示坐标；不写入 PCD 文件，也不写入地图 JSON。"), dialog);
  hint->setWordWrap(true);
  hint->setProperty("role", QStringLiteral("hint"));
  layout->addWidget(hint);

  auto* buttonBox =
      new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
  if (QPushButton* ok = buttonBox->button(QDialogButtonBox::Ok))
  {
    ok->setObjectName(QStringLiteral("alignOkButton"));
  }
  if (QPushButton* cancel = buttonBox->button(QDialogButtonBox::Cancel))
  {
    cancel->setObjectName(QStringLiteral("alignCancelButton"));
  }
  layout->addWidget(buttonBox);

  // 初值放在连接之前，避免构造时触发预览。
  dx->setValue(original.dx);
  dy->setValue(original.dy);
  yaw->setValue(original.yawRad * kRadiansToDegrees);

  const auto currentTransform = [dx, dy, yaw]() {
    view::PointCloudDisplayTransform transform;
    transform.dx = dx->value();
    transform.dy = dy->value();
    transform.yawRad = yaw->value() / kRadiansToDegrees;
    transform.enabled = std::abs(transform.dx) >= 5e-3 || std::abs(transform.dy) >= 5e-3 ||
                        std::abs(transform.yawRad) >= 1e-6;
    return transform;
  };
  const auto applyPreview = [this, canvas, floor, currentTransform]() {
    canvas->setImportedPointCloudTransform(floor, currentTransform());
    refreshPointCloudFrameStatus(false);
  };
  connect(dx, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
          [applyPreview](double) { applyPreview(); });
  connect(dy, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
          [applyPreview](double) { applyPreview(); });
  connect(yaw, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
          [applyPreview](double) { applyPreview(); });

  connect(autoButton, &QPushButton::clicked, this,
          [dx, dy, yaw, rawBounds, floors, floor, hasStations, hasRaw]() {
            if (!hasStations || !hasRaw)
            {
              return;
            }
            const view::PointCloudDisplayTransform transform =
                view::alignPointCloudToBounds(rawBounds, floors.value(floor),
                                              yaw->value() / kRadiansToDegrees);
            if (!transform.enabled)
            {
              return;  // 已经中心重合：保持当前值（含旋转）
            }
            dx->setValue(transform.dx);
            dy->setValue(transform.dy);
          });
  connect(resetButton, &QPushButton::clicked, this, [dx, dy, yaw]() {
    dx->setValue(0.0);
    dy->setValue(0.0);
    yaw->setValue(0.0);
  });

  connect(buttonBox, &QDialogButtonBox::accepted, dialog,
          [this, canvas, floor, dialog, currentTransform, original]() {
            const view::PointCloudDisplayTransform transform = currentTransform();
            canvas->setImportedPointCloudTransform(floor, transform);
            refreshPointCloudFrameStatus(false);
            if (transform.enabled)
            {
              logPointCloudFrame(
                  QStringLiteral("点云对齐：显示平移 dx=%1 m, dy=%2 m，旋转 %3°"
                                 "（仅显示；PCD 文件与地图 JSON 均未修改）")
                      .arg(QString::number(transform.dx, 'f', 1),
                           QString::number(transform.dy, 'f', 1),
                           QString::number(transform.yawRad * kRadiansToDegrees, 'f', 1)),
                  QStringLiteral("点云对齐"));
              status(QStringLiteral("点云对齐：平移 (%1, %2) m，旋转 %3°（仅显示，PCD 未修改）")
                         .arg(QString::number(transform.dx, 'f', 1),
                              QString::number(transform.dy, 'f', 1),
                              QString::number(transform.yawRad * kRadiansToDegrees, 'f', 1)));
            }
            else if (original.enabled)
            {
              logPointCloudFrame(
                  QStringLiteral("点云对齐：已恢复原始坐标（PCD 文件与地图 JSON 未修改）"),
                  QStringLiteral("点云对齐"));
              status(QStringLiteral("点云已恢复原始坐标（PCD 未修改）"));
            }
            dialog->accept();
          });
  connect(buttonBox, &QDialogButtonBox::rejected, dialog,
          [this, canvas, floor, dialog, original]() {
            canvas->setImportedPointCloudTransform(floor, original);
            refreshPointCloudFrameStatus(false);
            status(QStringLiteral("已取消点云对齐"));
            dialog->reject();
          });
  connect(dialog, &QObject::destroyed, this,
          [this]() { pointCloudAlignDialog_.clear(); });

  pointCloudAlignDialog_ = dialog;
  forklift_nav::DialogPresenter::present(dialog, this);
}

int JsonEditorPage::currentFloor() const
{
  auto* layoutManager =
      editor_ != nullptr ? editor_->findChild<forklift_nav::EditorLayoutManager*>() : nullptr;
  if (layoutManager == nullptr || layoutManager->floorCombo() == nullptr)
  {
    return 0;
  }
  return layoutManager->floorCombo()->currentData().toInt();
}

bool JsonEditorPage::fitToVehiclePose()
{
  // 有 /current_pose（或手工初始化）时画布才渲染车体；坐标必须有限，
  // 否则会把相机中心写成 NaN，后续所有坐标换算都失效。
  if (!vehiclePoseValid_ || !std::isfinite(vehiclePoseX_) || !std::isfinite(vehiclePoseY_))
  {
    return false;
  }
  view::IMapView* target = mapView();
  if (target == nullptr)
  {
    return false;
  }
  target->focusOnRegion(vehiclePoseX_ - kVehicleFitHalfSpanMeters,
                        vehiclePoseY_ - kVehicleFitHalfSpanMeters,
                        vehiclePoseX_ + kVehicleFitHalfSpanMeters,
                        vehiclePoseY_ + kVehicleFitHalfSpanMeters);
  return true;
}

void JsonEditorPage::fitViewToTarget(bool announce)
{
  // 手动「定位车体」依赖已连接的车体链路。未连接时只发统一连接提示，不移动相机；
  // 打开地图/切楼层等自动取景（announce=false）仍按原逻辑执行，避免断线后无法看地图。
  if (announce && !vehicleLinked_)
  {
    reportVehicleRequired(QStringLiteral("定位车体"));
    return;
  }

  // 车体已渲染时优先显示车体位置：固定取景框放大到车体附近，
  // 避免整张地图适应后车体模型缩成一个小点或落在视野外。
  if (fitToVehiclePose())
  {
    if (announce)
    {
      status(QStringLiteral("定位车体：以车体位置为中心（X=%1 m，Y=%2 m）")
                 .arg(vehiclePoseX_, 0, 'f', 2)
                 .arg(vehiclePoseY_, 0, 'f', 2));
    }
    return;
  }

  if (currentDirectory().isEmpty())
  {
    if (announce)
    {
      status(QStringLiteral("尚未打开地图，无法定位车体"));
    }
    return;
  }

  // 无车体位姿时保持原语义：地图与点云同时存在时只认地图。
  // fitCanvasToCurrentFloor() 不读取点云，正好满足“以地图为中心”的语义。
  if (workspace_ != nullptr && workspace_->hasDocument())
  {
    const int floor = currentFloor();
    bool hasStation = false;
    for (const auto& node : workspace_->document().nodes)
    {
      if (node.floor == floor)
      {
        hasStation = true;
        break;
      }
    }
    if (!hasStation)
    {
      if (announce)
      {
        status(QStringLiteral("当前楼层没有站点，无法定位车体"));
      }
      return;
    }
  }

  fitToMap();
  if (announce)
  {
    status(QStringLiteral("定位车体：未收到车体位姿，以地图为中心"));
  }
}

void JsonEditorPage::setVehicleSignalConfig(const QString& outputs, const QString& constraints)
{
  const QString nextOutputs = outputs.trimmed();
  const QString nextConstraints = constraints.trimmed();
  const bool clears = nextOutputs.isEmpty() || nextConstraints.isEmpty();
  if (vehicleSignalOutputs_ == (clears ? QString() : nextOutputs) &&
      vehicleSignalConstraints_ == (clears ? QString() : nextConstraints))
  {
    return;
  }
  vehicleSignalOutputs_ = clears ? QString() : nextOutputs;
  vehicleSignalConstraints_ = clears ? QString() : nextConstraints;
  // 在途的实时信息配置读取针对旧路径，作废；下次打开弹窗按新路径重读。
  ++vehicleSignalConfigToken_;
  vehicleSignalConfigLoading_ = false;
  vehicleSignalCatalog_ = forklift_nav::VehicleErrorCatalog();
  vehicleSignalConfigDisplayPath_ =
      ant_ui::tool::planVehicleSignalConfig({vehicleSignalOutputs_, vehicleSignalConstraints_},
                                            vehicleLinked_, vehicleFs_ != nullptr)
          .outputs;
}

void JsonEditorPage::setVehicleActiveCode(const QString& code)
{
  // 心跳帧也要走这里：code 不变但接收时间必须刷新。
  vehicleActiveCode_ = code;
  vehicleActiveCodeReceivedAt_ = QDateTime::currentDateTime();
  vehicleActiveCodeAge_.restart();
  vehicleActiveCodeReceived_ = true;
}

bool JsonEditorPage::vehicleActiveCodeFresh() const
{
  return vehicleLinked_ && vehicleActiveCodeReceived_ && vehicleActiveCodeAge_.isValid() &&
         vehicleActiveCodeAge_.elapsed() <= vehicleActiveCodeTimeoutMs_;
}

forklift_nav::VehicleErrorState JsonEditorPage::vehicleRealtimeState(bool* loadingConfig) const
{
  const bool fresh = vehicleActiveCodeFresh();
  if (loadingConfig != nullptr)
  {
    *loadingConfig = fresh && vehicleSignalConfigLoading_;
  }
  forklift_nav::VehicleErrorState state = forklift_nav::resolveVehicleErrorState(
      fresh, vehicleActiveCode_, vehicleSignalCatalog_, vehicleActiveCodeTimeoutMs_);
  // 断线后共享解析会清空 code，但界面仍要显示最后一帧的接收时间。
  state.receivedAt = vehicleActiveCodeReceivedAt_;
  return state;
}

void JsonEditorPage::startVehicleSignalCatalogLoad()
{
  const ant_ui::tool::VehicleSignalConfigFiles reported{vehicleSignalOutputs_,
                                                        vehicleSignalConstraints_};
  const ant_ui::tool::VehicleSignalConfigPlan plan =
      ant_ui::tool::planVehicleSignalConfig(reported, vehicleLinked_, vehicleFs_ != nullptr);
  // 每次打开重读一次：车体上的声光配置可能已经在别处保存过。
  ++vehicleSignalConfigToken_;
  vehicleSignalConfigLoading_ = false;
  vehicleSignalCatalog_ = forklift_nav::VehicleErrorCatalog();
  vehicleSignalConfigDisplayPath_ = plan.outputs;

  if (!plan.remote || vehicleFs_ == nullptr)
  {
    vehicleSignalCatalog_.configError =
        vehicleLinked_ ? QStringLiteral("车体文件服务不可用，无法读取声光配置")
                       : QStringLiteral("未连接车体，无法读取声光配置");
    return;
  }

  const quint64 token = vehicleSignalConfigToken_;
  const QString displayPath = plan.outputs;
  vehicleSignalConfigLoading_ = true;
  QPointer<JsonEditorPage> guard(this);
  vehicleFs_->readAsync(plan.requestOutputs,
                        [guard, token, displayPath](bool ok, const QByteArray& data,
                                                   const QString& error) {
                          if (!guard || guard->vehicleSignalConfigToken_ != token)
                          {
                            return;
                          }
                          guard->vehicleSignalConfigLoading_ = false;
                          if (!ok)
                          {
                            forklift_nav::VehicleErrorCatalog failed;
                            failed.configError =
                                QStringLiteral("读取车体声光配置失败：%1（%2）")
                                    .arg(displayPath,
                                         error.isEmpty() ? QStringLiteral("未知错误") : error);
                            guard->vehicleSignalCatalog_ = failed;
                            return;
                          }
                          guard->vehicleSignalCatalog_ =
                              forklift_nav::makeVehicleErrorCatalog(data);
                        });
}

void JsonEditorPage::openVehicleRealtimeInfo()
{
  startVehicleSignalCatalogLoad();
  QPointer<JsonEditorPage> guard(this);
  ui::VehicleRealtimeInfoDialog dialog(
      [guard]() {
        ui::VehicleRealtimeInfoSnapshot snapshot;
        if (!guard)
        {
          return snapshot;
        }
        // 弹窗打开期间断线重连/文件服务后恢复：目录被清空且无读取在途时才补一次，
        // 不在读取失败后反复重试（失败原因由配置错误字段展示）。
        if (guard->vehicleLinked_ && guard->vehicleActiveCodeFresh() &&
            !guard->vehicleSignalConfigLoading_ &&
            guard->vehicleSignalCatalog_.configError.isEmpty() &&
            guard->vehicleSignalCatalog_.definitions.isEmpty())
        {
          guard->startVehicleSignalCatalogLoad();
        }
        snapshot.loadingConfig = false;
        snapshot.state = guard->vehicleRealtimeState(&snapshot.loadingConfig);
        snapshot.configPath = guard->vehicleSignalConfigDisplayPath_;
        return snapshot;
      },
      this);
  dialog.exec();
}

void JsonEditorPage::setVehicleFileSystem(ant_ui::view::RemoteVehicleFs* fs)
{
  vehicleFs_ = fs;
  // 保存链路的 fs 与「车体配置」共用同一个对象；切换车体文件时直接使用。
  remoteFs_ = fs;
  if (fs == nullptr)
  {
    // 实时信息正在读取的车体声光配置也作废，避免把旧链路结果留给弹窗。
    ++vehicleSignalConfigToken_;
    vehicleSignalConfigLoading_ = false;
    vehicleSignalCatalog_ = forklift_nav::VehicleErrorCatalog();
    // 车体文件服务不可用：作废在途的感知配置模板读取，工具回退本机路径。
    ++vehiclePerceptionProfileToken_;
    vehiclePerceptionProfileAttempted_ = false;
    vehiclePerceptionProfileLoaded_ = false;
    vehiclePerceptionProfileInFlight_ = false;
    vehiclePerceptionProfileRefreshPending_ = false;
    vehiclePerceptionProfileLastLog_.clear();
    if (auto* editor = editorWidget())
    {
      editor->clearPerceptionProfileSource();
    }
  }
  updateSaveActionState();
}

void JsonEditorPage::setVehicleDirectoryChooser(VehicleDirectoryChooser chooser)
{
  vehicleDirectoryChooser_ = std::move(chooser);
}

void JsonEditorPage::setLocalDirectoryChooser(FileChooser chooser)
{
  localDirectoryChooser_ = std::move(chooser);
}

void JsonEditorPage::setLocalFileChooser(MultiFileChooser chooser)
{
  localFileChooser_ = std::move(chooser);
}

void JsonEditorPage::setVehicleFileChooser(FileChooser chooser)
{
  vehicleFileChooser_ = std::move(chooser);
}

void JsonEditorPage::setEditedPointCloudImageChooser(FileChooser chooser)
{
  editedPointCloudImageChooser_ = std::move(chooser);
}

void JsonEditorPage::setPcdToPngFileChooser(FileChooser chooser)
{
  pcdToPngFileChooser_ = std::move(chooser);
}

void JsonEditorPage::setPcdToPngSaveFileChooser(FileChooser chooser)
{
  pcdToPngSaveFileChooser_ = std::move(chooser);
}

void JsonEditorPage::setPcdToPngOverwriteConfirmer(
    std::function<bool(const QString&)> confirmer)
{
  pcdToPngOverwriteConfirmer_ = std::move(confirmer);
}

void JsonEditorPage::setVehicleFsRoot(const QString& root)
{
  QString normalized = QDir::fromNativeSeparators(root.trimmed());
  while (normalized.endsWith(QLatin1Char('/')))
  {
    normalized.chop(1);
  }
  // 只接受绝对路径：相对路径/空值一律当作“未知”，读写走相对 fs_root 的形式。
  if (!QDir::isAbsolutePath(normalized))
  {
    normalized.clear();
  }
  vehicleFsRoot_ = normalized;
}

void JsonEditorPage::setVehicleLinkState(bool connected, const QString& endpoint)
{
  if (vehicleLinked_ != connected)
  {
    // 实时信息弹窗的声光配置来自车体：断线/重连后旧结果不再可信，作废在途读取。
    ++vehicleSignalConfigToken_;
    vehicleSignalConfigLoading_ = false;
    vehicleSignalCatalog_ = forklift_nav::VehicleErrorCatalog();
    // 断线/重连：让在途的自动加载回调失效；新链路允许重新尝试一次。
    ++autoLoadToken_;
    autoLoadAttempted_ = false;
    autoLoadInProgress_ = false;
    autoLoadHadFailure_ = false;
    autoLoadNotes_.clear();
    // 冷启动位姿初始化：在途读文件作废，新链路允许再从车体文件读一次
    //（本机来源仍只读一次，文件在磁盘上不会因为重连而变）。
    ++initPoseLoadToken_;
    initPoseLoadInFlight_ = false;
    initPoseVehicleAttempted_ = false;
    // 感知配置模板：在途读取作废；连接时先进入宿主覆盖态（default），读取成功后
    // 替换成车体列表；断开时回退本机文件（配置见 deployment.perception_profile_local_path）。
    ++vehiclePerceptionProfileToken_;
    vehiclePerceptionProfileAttempted_ = false;
    vehiclePerceptionProfileLoaded_ = false;
    vehiclePerceptionProfileInFlight_ = false;
    vehiclePerceptionProfileRefreshPending_ = false;
    vehiclePerceptionProfileLastLog_.clear();
    if (auto* editor = editorWidget())
    {
      if (connected)
      {
        // fail-closed：已连接车体时即使还没读到 runtime.yaml，也不回退笔记本本机文件。
        editor->setPerceptionProfileYaml(QByteArray());
      }
      else
      {
        editor->clearPerceptionProfileSource();
      }
    }
  }
  vehicleLinked_ = connected;
  // 端点只影响角标文案：未连接时清空，避免下次连接前显示上一次的地址。
  vehicleEndpoint_ = connected ? endpoint.trimmed() : QString();
  if (!connected)
  {
    vehiclePerceptionConfigPath_.clear();
  }
  // 画布左上角角标跟随连接态：未连接红图标 + 来源文案，已连接绿图标 + 端点。
  updateVehicleConnectionBadge();
  updateSaveActionState();
  updateVehicleControlAction();
  updateFitViewActionHint();
}

void JsonEditorPage::setVehiclePerceptionConfig(const QString& path)
{
  const QString next = QDir::fromNativeSeparators(path.trimmed());
  if (next == vehiclePerceptionConfigPath_)
  {
    return;
  }
  vehiclePerceptionConfigPath_ = next;
  // 新路径（或路径被清空）：本链路重新允许一次读取，并立即刷新。
  vehiclePerceptionProfileAttempted_ = false;
  vehiclePerceptionProfileLoaded_ = false;
  vehiclePerceptionProfileLastLog_.clear();
  if (vehicleLinked_)
  {
    if (auto* editor = editorWidget()) editor->setPerceptionProfileYaml(QByteArray());
  }
  refreshVehiclePerceptionProfiles(true);
}

void JsonEditorPage::setLocalPerceptionProfilePath(const QString& path)
{
  if (auto* editor = editorWidget()) editor->setPerceptionProfileLocalPath(path);
}

void JsonEditorPage::refreshVehiclePerceptionProfiles(bool force)
{
  if (!vehicleLinked_ || vehicleFs_ == nullptr || editor_ == nullptr)
  {
    return;
  }
  if (vehiclePerceptionProfileInFlight_)
  {
    vehiclePerceptionProfileRefreshPending_ |= force;
    return;
  }
  // pong 每秒都会来；非强制时每链路只尝试一次，避免重复请求。
  if (!force && (vehiclePerceptionProfileAttempted_ || vehiclePerceptionProfileLoaded_))
  {
    return;
  }
  auto* editor = editorWidget();
  if (editor == nullptr)
  {
    return;
  }

  const QString configuredPath =
      view::ConfigStore::value(QStringLiteral("perception_profile_vehicle_path"));
  const ant_ui::tool::VehiclePerceptionConfigPlan plan =
      ant_ui::tool::planVehiclePerceptionConfig(vehiclePerceptionConfigPath_, configuredPath,
                                                vehicleLinked_, vehicleFs_ != nullptr);
  if (!plan.remote)
  {
    return;
  }
  if (plan.invalidConfigured)
  {
    logPerceptionProfileResult(
        QStringLiteral("配置的 deployment.perception_profile_vehicle_path 无效，已回退默认：%1")
            .arg(plan.configuredError),
        true);
  }

  vehiclePerceptionProfileAttempted_ = true;
  vehiclePerceptionProfileInFlight_ = true;
  const quint64 token = ++vehiclePerceptionProfileToken_;
  const QString displayPath = plan.displayPath;
  QPointer<JsonEditorPage> guard(this);
  vehicleFs_->readAsync(
      plan.requestPath,
      [guard, token, displayPath](bool ok, const QByteArray& data, const QString& error) {
        if (!guard || token != guard->vehiclePerceptionProfileToken_)
        {
          return;
        }
        guard->vehiclePerceptionProfileInFlight_ = false;
        if (guard->vehiclePerceptionProfileRefreshPending_)
        {
          guard->vehiclePerceptionProfileRefreshPending_ = false;
          guard->refreshVehiclePerceptionProfiles(true);
          return;
        }
        auto* editor = guard->editorWidget();
        if (editor == nullptr)
        {
          return;
        }
        if (ok)
        {
          QString parseError;
          const bool parsed = editor->setPerceptionProfileYaml(
              data, &parseError, guard->vehiclePerceptionProfileLoaded_);
          if (parsed)
          {
            guard->vehiclePerceptionProfileLoaded_ = true;
            const QStringList ids = editor->perceptionProfileIds();
            guard->logPerceptionProfileResult(
                QStringLiteral("%1（%2 个：%3）")
                    .arg(displayPath)
                    .arg(ids.size())
                    .arg(ids.join(QStringLiteral("、"))),
                false);
          }
          else
          {
            guard->logPerceptionProfileResult(
                QStringLiteral("%1 解析失败：%2").arg(displayPath, parseError),
                true);
          }
          return;
        }

        QString details = QStringLiteral("%1 读取失败：%2").arg(displayPath, error);
        if (ant_ui::view::isNotFoundError(error))
        {
          details = QStringLiteral("车体上未找到 %1").arg(displayPath);
          if (!guard->vehicleFsRoot_.isEmpty())
          {
            details += QStringLiteral("（当前 fs_root=%1）").arg(guard->vehicleFsRoot_);
          }
          else
          {
            details += QStringLiteral("；可在车体 bus.yaml 配 perception_config，"
                                      "或把 fs_root 覆盖 ~/work");
          }
        }
        else if (ant_ui::view::isSandboxError(error) ||
                 guard->vehiclePerceptionConfigPath_.isEmpty())
        {
          details += QStringLiteral("；请确认车体 bus.yaml 的 fs_root 覆盖 ~/work，"
                                    "或配置 perception_config / "
                                    "deployment.perception_profile_vehicle_path");
          if (!guard->vehicleFsRoot_.isEmpty())
          {
            details += QStringLiteral("（当前 fs_root=%1）").arg(guard->vehicleFsRoot_);
          }
        }
        guard->logPerceptionProfileResult(details, true);
      });
}

void JsonEditorPage::openVehicleConfig()
{
  const ant_ui::tool::VehicleSignalConfigFiles reported{vehicleSignalOutputs_,
                                                        vehicleSignalConstraints_};
  const ant_ui::tool::VehicleSignalConfigPlan plan =
      ant_ui::tool::planVehicleSignalConfig(reported, vehicleLinked_, vehicleFs_ != nullptr);
  if (!plan.remote)
  {
    // 两份 YAML 在车体上：未连接时不再读写笔记本本机文件，只提示车体路径。
    status(QStringLiteral("未连接车体：车体配置位于 ~/work/workspace/config/sensor/"));
    QMessageBox::information(
        this, QStringLiteral("车体配置"),
        QStringLiteral("未连接车体，无法读取车体上的配置：\n%1\n%2\n\n"
                       "请先使用「车体文件 → 连接IP…」建立连接。")
            .arg(plan.outputs, plan.constraints));
    return;
  }
  if (vehicleConfigLoading_)
  {
    status(QStringLiteral("正在读取车体配置，请稍候…"));
    return;
  }

  const QString outputs = plan.outputs;
  const QString constraints = plan.constraints;
  // 网关没上报路径时界面显示 ~/work/...，文件服务按 fs_root 相对路径请求；
  // 上报时显示与请求是同一路径，映射为空。
  QHash<QString, QString> requestPaths;
  if (plan.requestOutputs != outputs)
  {
    requestPaths.insert(outputs, plan.requestOutputs);
  }
  if (plan.requestConstraints != constraints)
  {
    requestPaths.insert(constraints, plan.requestConstraints);
  }
  const bool gatewayReported = plan.gatewayReported;
  // 未上报时文件服务按 fs_root 相对路径落盘；有 fs_root 就把实际目标前缀显示出来，
  // 避免现场把“车体上的另一份布局”当成业务节点真正加载的配置。
  const QString remoteTargetPrefix =
      vehicleFsRoot_.isEmpty() ? QStringLiteral("车体 fs_root/")
                               : vehicleFsRoot_ + QLatin1Char('/');
  vehicleConfigLoading_ = true;
  if (vehicleConfigAction_ != nullptr)
  {
    vehicleConfigAction_->setEnabled(false);
  }
  status(gatewayReported
             ? QStringLiteral("正在读取车体配置…")
             : QStringLiteral("网关未上报车体配置路径，按车体统一布局读取：%1workspace/config/sensor/")
                   .arg(remoteTargetPrefix));

  // 两份 YAML 都很小：先异步读到内存，再一次性打开对话框（构造期不再发请求）。
  auto cache = std::make_shared<QHash<QString, QByteArray>>();
  QPointer<JsonEditorPage> guard(this);
  const auto finish = [guard, gatewayReported, remoteTargetPrefix](const QString& error) {
    if (!guard)
    {
      return;
    }
    guard->vehicleConfigLoading_ = false;
    if (guard->vehicleConfigAction_ != nullptr)
    {
      guard->vehicleConfigAction_->setEnabled(true);
    }
    QString message = error;
    if (!gatewayReported)
    {
      // 老网关/未配 signal_config 时最常见的原因：fs_root 没覆盖 ~/work。
      message += QStringLiteral("\n\n网关未上报 signal_config：请确认车体 bus.yaml 的 fs_root "
                                "覆盖 ~/work，或补充 signal_config 段后重启网关。\n"
                                "本次实际读取前缀：%1workspace/config/sensor/")
                     .arg(remoteTargetPrefix);
    }
    QMessageBox::warning(guard.data(), QStringLiteral("读取车体配置失败"), message);
    guard->status(QStringLiteral("读取车体配置失败：%1").arg(error));
  };
  const auto showDialog = [guard, outputs, constraints, cache, requestPaths, gatewayReported]() {
    if (!guard)
    {
      return;
    }
    const bool connected = guard->vehicleLinked_ && guard->vehicleFs_ != nullptr;
    // 网关上报过路径时，预载期间路径可能被新的 pong 改写；未上报时比较没有意义。
    const bool pathsChanged =
        gatewayReported && (guard->vehicleSignalOutputs_ != outputs ||
                            guard->vehicleSignalConstraints_ != constraints);
    if (!connected || pathsChanged)
    {
      guard->vehicleConfigLoading_ = false;
      if (guard->vehicleConfigAction_ != nullptr)
      {
        guard->vehicleConfigAction_->setEnabled(true);
      }
      guard->status(connected ? QStringLiteral("车体配置路径已变化，请重试")
                              : QStringLiteral("车体已断开，请重新连接后再打开车体配置"));
      return;
    }
    forklift_nav::SignalConfigFileAccess access =
        makeVehicleSignalConfigAccess(guard->vehicleFs_, cache, requestPaths);
    if (!access.valid())
    {
      // 工具对话框在 access 为空时按“本机模式”读写。车体配置入口必须 fail-closed：
      // 没有可用的车体文件访问就取消打开，绝不退回笔记本本机文件。
      guard->vehicleConfigLoading_ = false;
      if (guard->vehicleConfigAction_ != nullptr)
      {
        guard->vehicleConfigAction_->setEnabled(true);
      }
      guard->status(QStringLiteral("车体文件服务不可用，未打开车体配置（不会退回本机文件）"));
      QMessageBox::warning(
          guard.data(), QStringLiteral("车体配置"),
          QStringLiteral("车体文件服务不可用，无法读写车体上的两份配置。\n"
                         "请重新连接车体后再试；本次不会打开或修改本机文件。"));
      return;
    }
    forklift_nav::SignalConfigDialog dialog(outputs, constraints, guard.data(), access);
    // 初次加载已从预载缓存完成；之后的「重新读取」走真实车体。
    cache->clear();
    forklift_nav::DialogPresenter::execDetachedAt(
        &dialog, guard.data(),
        guard->mapToGlobal(guard->rect().center()) - QPoint(dialog.width() / 2, dialog.height() / 2));
    guard->vehicleConfigLoading_ = false;
    if (guard->vehicleConfigAction_ != nullptr)
    {
      guard->vehicleConfigAction_->setEnabled(true);
    }
    if (!dialog.signalPath().isEmpty() && !dialog.constraintsPath().isEmpty())
    {
      guard->status(QStringLiteral("车体配置（车体）：%1；%2")
                        .arg(dialog.signalPath(), dialog.constraintsPath()));
    }
  };

  vehicleFs_->readAsync(
      plan.requestOutputs,
      [guard, plan, cache, finish, showDialog](bool ok, const QByteArray& data,
                                               const QString& error) {
        if (!guard)
        {
          return;
        }
        if (!ok)
        {
          finish(error);
          return;
        }
        (*cache)[plan.outputs] = data;
        guard->vehicleFs_->readAsync(
            plan.requestConstraints,
            [guard, plan, cache, finish, showDialog](bool ok2, const QByteArray& data2,
                                                     const QString& error2) {
              if (!guard)
              {
                return;
              }
              if (!ok2)
              {
                finish(error2);
                return;
              }
              (*cache)[plan.constraints] = data2;
              showDialog();
            });
      });
}

void JsonEditorPage::buildBody()
{
  bodySplitter_ = new QSplitter(Qt::Horizontal, this);
  bodySplitter_->setObjectName(QStringLiteral("jsonEditorBodySplitter"));
  bodySplitter_->setChildrenCollapsible(false);
  bodySplitter_->setHandleWidth(1);
  bodySplitter_->setFocusPolicy(Qt::NoFocus);

  auto* mapSide = new QSplitter(Qt::Horizontal, bodySplitter_);
  mapSide->setObjectName(QStringLiteral("jsonEditorMapSide"));
  mapSide->setChildrenCollapsible(false);
  mapSide->setHandleWidth(0);
  mapSide->setFocusPolicy(Qt::NoFocus);

// 左侧分组动作栏宽度来自 display.sidebar_width（默认 80px），页面内不提供拖动调宽。
  buildSidebar();
  mapSide->addWidget(sidebar_);

  auto* canvasSide = new QWidget(mapSide);
  canvasSide->setObjectName(QStringLiteral("jsonEditorCanvasSide"));
  auto* canvasSideLayout = new QVBoxLayout(canvasSide);
  canvasSideLayout->setContentsMargins(0, 0, 0, 0);
  canvasSideLayout->setSpacing(0);

  buildHeader();
  canvasSideLayout->addWidget(header_);

  auto* canvasFrame = new QWidget(canvasSide);
  canvasFrame->setObjectName(QStringLiteral("jsonEditorCanvasFrame"));
  auto* canvasLayout = new QGridLayout(canvasFrame);
  canvasLayout->setContentsMargins(0, 0, 0, 0);
  canvasLayout->setSpacing(0);

  rulerCorner_ = new QLabel(QStringLiteral("m"), canvasFrame);
  rulerCorner_->setObjectName(QStringLiteral("rulerCorner"));
  rulerCorner_->setAlignment(Qt::AlignCenter);
  rulerCorner_->setFixedSize(32, 26);
  rulerCorner_->setFocusPolicy(Qt::NoFocus);
  rulerCorner_->setToolTip(tr("标尺单位：米"));
  rulerCorner_->setStyleSheet(QStringLiteral(
      "#rulerCorner { background:#262a2d; color:#9aa6b2; font-size:10px;"
      "  border-right:1px solid #4b5054; border-bottom:1px solid #4b5054; }"));

  topRuler_ = new MapRulerWidget(Qt::Horizontal, canvasFrame);
  leftRuler_ = new MapRulerWidget(Qt::Vertical, canvasFrame);

  editorHost_ = new QWidget(canvasFrame);
  auto* hostLayout = new QVBoxLayout(editorHost_);
  hostLayout->setContentsMargins(0, 0, 0, 0);
  hostLayout->setSpacing(0);

  canvasLayout->addWidget(rulerCorner_, 0, 0);
  canvasLayout->addWidget(topRuler_, 0, 1);
  canvasLayout->addWidget(leftRuler_, 1, 0);
  canvasLayout->addWidget(editorHost_, 1, 1);
  canvasLayout->setRowStretch(1, 1);
  canvasLayout->setColumnStretch(1, 1);
  canvasSideLayout->addWidget(canvasFrame, 1);
  mapSide->addWidget(canvasSide);
  mapSide->setStretchFactor(0, 0);
  mapSide->setStretchFactor(1, 1);
  // 左侧工具组宽度取 display.sidebar_width（默认 80px）。
  mapSide->setSizes(QList<int>{sidebarWidth_, 900});

  // QTabWidget 在 Windows 样式下不会绘制页签行右侧的空白区，露出的会是父窗口
  // 的浅色底；用一层深色容器兜底，保证整块右侧面板始终是深色。
  auto* propertyHost = new QWidget(bodySplitter_);
  propertyHost->setObjectName(QStringLiteral("deployPropertyHost"));
  propertyHost->setStyleSheet(
      QStringLiteral("#deployPropertyHost { background: #2b2f33; }"));
  // 宽度配置：缺省/非法/越界回退最小值 280；设置窗口保存后也会立即重设。
  const int stationRoutePanelWidth = view::ConfigStore::intValue(
      QStringLiteral("station_route_panel_width"), kStationRoutePanelDefaultWidth,
      kStationRoutePanelMinWidth, kStationRoutePanelMaxWidth);
  propertyHost->setMinimumWidth(kStationRoutePanelMinWidth);
  propertyHost->setMaximumWidth(kStationRoutePanelMaxWidth);
  propertyHost->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
  auto* propertyHostLayout = new QVBoxLayout(propertyHost);
  propertyHostLayout->setContentsMargins(0, 0, 0, 0);
  propertyHostLayout->setSpacing(0);

  propertyTabs_ = new QTabWidget(propertyHost);
  propertyTabs_->setObjectName(QStringLiteral("deployPropertyTabs"));
  propertyTabs_->setTabPosition(QTabWidget::North);
  propertyTabs_->setFocusPolicy(Qt::NoFocus);
  propertyTabs_->tabBar()->setFocusPolicy(Qt::NoFocus);
  propertyTabs_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
  // 直接在页签控件上落样式：页签栏空白区与内容区都保持深色，
  // 不依赖页面级后代选择器（Windows 样式下空白区会退回白底）。
  propertyTabs_->setStyleSheet(QStringLiteral(
      "QTabWidget { background: #2b2f33; }"
      "QTabWidget::pane { border: 0; border-left: 1px solid #4b5054;"
      "  background: #2b2f33; }"
      "QTabBar { background: #2b2f33; }"
      "QTabBar::tab { background: #262a2d; color: #c3ccd4; padding: 7px 14px;"
      "  border: 1px solid #4b5054; border-bottom: 0; margin-right: 1px; }"
      "QTabBar::tab:selected { background: #3a4045; color: #ffffff; }"
      "QTabBar::tab:hover:!selected { background: #30353a; }"));
  propertyHostLayout->addWidget(propertyTabs_, 1);

  // 需求 14：「属性」页签不再加入页签栏（Qt 5.12 无 setTabVisible）。面板对象与
  // 数据刷新链路仍保留，便于以后恢复；操作日志/车体实时信息已迁到顶栏与配置组。
  propertyPanel_ = new MapPropertyPanel(propertyTabs_);
  propertyPanel_->setTitleVisible(false);
  propertyPanel_->hide();

  bodySplitter_->addWidget(mapSide);
  bodySplitter_->addWidget(propertyHost);
  bodySplitter_->setStretchFactor(0, 1);
  bodySplitter_->setStretchFactor(1, 0);
  bodySplitter_->setSizes(QList<int>{1100, stationRoutePanelWidth});
}

void JsonEditorPage::buildSidebar()
{
  sidebar_ = new QWidget(this);
  sidebar_->setObjectName(QStringLiteral("deployToolSidebar"));
  // 左侧动作栏的字号由 display.sidebar_text_size 独立控制，不能被全局
  // font_size 的“剥离样式表字号”规则覆盖（字体族配置仍生效）。
  view::FontSettings::preserveAuthorFontSizes(sidebar_);
  sidebar_->setFixedWidth(sidebarWidth_);
  sidebar_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
  sidebar_->setStyleSheet(QStringLiteral(
      "#deployToolSidebar { background: #262a2d; }"
      // 侧栏动作项：图标在上、文字在下（图标边长来自 display.icon_size，缺省/0/非法 = 36），
      // 居中排列；hover/checked 轻微底色。
      "QToolButton[role=\"toolSidebarButton\"] { color: #d6dde4; background: transparent;"
      "  border: 1px solid transparent; border-radius: 3px; padding: 7px 4px;"
      "  font-size: 12px; }"
      "QToolButton[role=\"toolSidebarButton\"]:hover { color: #ffffff; background: #31383c; }"
      "QToolButton[role=\"toolSidebarButton\"]:pressed { background: #1f2326; }"
      "QToolButton[role=\"toolSidebarButton\"]:checked { color: #ffffff; background: #343b40;"
      "  border: 1px solid #5a646d; }"
      "QToolButton[role=\"toolSidebarButton\"]:disabled { color: #79828a; }"
      "QStackedWidget { background: transparent; }"));

  auto* layout = new QVBoxLayout(sidebar_);
  layout->setContentsMargins(8, 10, 8, 10);
  layout->setSpacing(0);

  sidebarStack_ = new QStackedWidget(sidebar_);
  sidebarStack_->setObjectName(QStringLiteral("deployToolSidebarStack"));
  sidebarStack_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

  const QStringList pageNames{QStringLiteral("toolGroupPageStationRoute"),
                              QStringLiteral("toolGroupPageMap"),
                              QStringLiteral("toolGroupPageView"),
                              QStringLiteral("toolGroupPageConfig")};
  for (const QString& pageName : pageNames)
  {
    auto* page = new QWidget(sidebarStack_);
    page->setObjectName(pageName);
    auto* pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    pageLayout->setSpacing(3);
    pageLayout->addStretch();
    sidebarStack_->addWidget(page);
  }

  layout->addWidget(sidebarStack_);
  layout->addStretch();
}

QToolButton* JsonEditorPage::makeSidebarButton(QAction* action, QWidget* page)
{
  if (action == nullptr || page == nullptr)
  {
    return nullptr;
  }

  // 侧栏按钮用 SidebarToolButton：文字按可用宽度折行、不省略，菜单箭头自绘。
  auto* button = new SidebarToolButton(page);
  button->setObjectName(QStringLiteral("toolSidebarButton_%1").arg(action->objectName()));
  button->setProperty("role", QStringLiteral("toolSidebarButton"));
  button->setFocusPolicy(Qt::NoFocus);
  // 侧栏图标边长来自 display.icon_size（缺省/0/非法 = 36）；按钮高度跟着图标走，文字不被挤掉。
  button->setIconSize(QSize(sidebarIconSize_, sidebarIconSize_));
  button->setMinimumHeight(sidebarButtonMinimumHeight(sidebarIconSize_, sidebarTextSize_));
  // 宽度完全交由外层侧栏/分隔条决定：文字放不下时不是截断，而是由
  // SidebarToolButton 按可用宽度折行并撑高按钮（见 heightForWidth）。
  button->setCursor(Qt::PointingHandCursor);
  // setDefaultAction 负责文字/图标/enabled/checkable/checked 的长期同步。
  button->setDefaultAction(action);
  if (action->menu() != nullptr)
  {
    // 菜单 action 由 defaultAction 自带 menu；不能再 setMenu(menu)：
    // QMenu 的 menuAction 已被 QAction::setMenu 覆写为该 action 本身，
    // 再 setMenu 会把 defaultAction 清空。InstantPopup 保证点击直接弹菜单。
    button->setPopupMode(QToolButton::InstantPopup);
  }

  auto* pageLayout = qobject_cast<QVBoxLayout*>(page->layout());
  if (pageLayout != nullptr)
  {
    // 页布局末尾是 stretch，动作项插在它前面，保持顶部对齐。
    pageLayout->insertWidget(pageLayout->count() - 1, button);
  }
  return button;
}

void JsonEditorPage::populateSidebar(forklift_nav::EditorLayoutManager* layoutManager)
{
  if (sidebarStack_ == nullptr || sidebarStack_->count() < 4)
  {
    return;
  }

  QAction* addStationAction = layoutManager != nullptr ? layoutManager->addStationAction() : nullptr;
  QAction* addRouteAction = layoutManager != nullptr ? layoutManager->addRouteAction() : nullptr;
  QAction* addCurvePathAction =
      layoutManager != nullptr ? layoutManager->addCurvePathAction() : nullptr;
  QAction* floorAction = layoutManager != nullptr ? layoutManager->floorAction() : nullptr;
  QAction* importMapAction = layoutManager != nullptr ? layoutManager->importMapAction() : nullptr;
  QAction* importPcdAction = layoutManager != nullptr ? layoutManager->importPcdAction() : nullptr;

  // 站点路线组顺序：添加站点 | 添加直线 | 添加曲线 | 对齐站点 | 标尺测距 | 区域站点。
  const QList<QAction*> stationActions{addStationAction, addRouteAction, addCurvePathAction,
                                       alignStationsAction_, measureAction_,
                                       zoneHighlightAction_};
  // 「定位车体」已移到顶栏（控制车辆与保存之间）；地图分组不再创建该按钮。
  // 「导出图片」只保留宿主页自建的画布导出（buildExportAction），旧的 pcd2grid
  // 点云栅格入口不再出现在侧栏或菜单里。
  // 导出地图紧跟在导入地图后面（需求：导出地图按钮放在导入地图按钮后面）。
  const QList<QAction*> mapActions{importMapAction, exportMapAction_, pcdToPngAction_,
                                   importPcdAction, erasePointsAction_, exportCanvasAction_};
  const QList<QAction*> viewActions{floorAction, pointCloudSourceAction_, avoidanceAction_,
                                    quickAddStationAction_};
  const QList<QAction*> configActions{vehicleConfigAction_, initVehiclePoseAction_,
                                      vehicleInfoAction_};

  // 地图组 6 个按钮文案统一走 deployment.button_*，在 setDefaultAction
  // 之前写入 action，按钮文字自动跟随；空串/缺键回退内置中文。
  if (importMapAction != nullptr)
  {
    importMapAction->setText(
        buttonLabel("button_import_map", QStringLiteral("导入地图")));
  }
  if (importPcdAction != nullptr)
  {
    importPcdAction->setText(buttonLabel("button_import_pcd", QStringLiteral("导入点云")));
  }
  if (erasePointsAction_ != nullptr)
  {
    erasePointsAction_->setText(buttonLabel("button_eraser", QStringLiteral("橡皮擦")));
  }
  if (exportCanvasAction_ != nullptr)
  {
    exportCanvasAction_->setText(
        buttonLabel("button_export_pointcloud", QStringLiteral("导出点云")));
  }
  if (exportMapAction_ != nullptr)
  {
    exportMapAction_->setText(buttonLabel("button_export_map", QStringLiteral("导出地图")));
  }
  if (pcdToPngAction_ != nullptr)
  {
    pcdToPngAction_->setText(
        buttonLabel("button_pcd_to_png", QStringLiteral("pcd转png")));
  }

  const QList<QList<QAction*>> groups{stationActions, mapActions, viewActions, configActions};
  QToolButton* pointCloudSourceButton = nullptr;
  QToolButton* eraserButton = nullptr;
  for (int groupIndex = 0; groupIndex < groups.size(); ++groupIndex)
  {
    QWidget* page = sidebarStack_->widget(groupIndex);
    for (QAction* action : groups.at(groupIndex))
    {
      QToolButton* button = makeSidebarButton(action, page);
      if (action == pointCloudSourceAction_)
      {
        pointCloudSourceButton = button;
      }
      else if (action == erasePointsAction_)
      {
        eraserButton = button;
        // 默认隐藏时显式收起按钮（隐藏不是删除，配置 true 时仍走正常显示）。
        button->setVisible(showEraser_);
      }
      else if (action == exportCanvasAction_)
      {
        // QToolButton 不跟随 action 的 visible 属性，需显式同步（show_export_image=false 时收起）。
        button->setVisible(showExportImage_);
      }
    }
  }

  // 橡皮擦既有主按钮（切换模式）又有笔刷菜单：不能用 InstantPopup，
  // 否则点击只弹菜单。MenuButtonPopup = 主区触发 action、箭头弹菜单。
  if (eraserButton != nullptr)
  {
    eraserButton->setPopupMode(QToolButton::MenuButtonPopup);
  }

  // 「点云来源」按钮隐藏：来源固定默认「自动」；按钮/菜单/原下拉框仍作状态载体，
  // 协议与测试仍可按 objectName 访问，恢复显示只需 setVisible(true)。
  if (pointCloudSourceButton != nullptr)
  {
    pointCloudSourceButton->hide();
  }

  // 「导出图片」只导出画布（站点/路线/标签/点云），显隐仍由 deployment.show_export_image
  // 控制（默认 true）；旧的 pcd2grid 点云栅格入口不再建按钮/菜单项。
  // 自动出图逻辑不受影响。

  // 「添加站点」菜单由工具自己建好并挂到 action 上：侧栏按钮自动 InstantPopup，
  // 菜单定位/关闭都交给 Qt，不再在按钮点击栈里 QMenu::exec()。
  activateToolGroup(0);
  // 区域站点高亮不再随页面常驻：点击「区域站点」按钮、窗口内打开「高亮显示」后才闪烁。
}

void JsonEditorPage::activateToolGroup(int index)
{
  if (sidebarStack_ == nullptr || index < 0 || index >= sidebarStack_->count())
  {
    return;
  }
  // 离开站点路线组就结束测距：测距吃画布左键，切到别的组后继续激活会误点。
  if (index != 0)
  {
    endMeasure();
  }
  sidebarStack_->setCurrentIndex(index);

  QAction* actions[] = {toolGroupStationRouteAction_, toolGroupMapAction_, toolGroupViewAction_,
                        toolGroupConfigAction_};
  if (index < static_cast<int>(sizeof(actions) / sizeof(actions[0])) && actions[index] != nullptr)
  {
    actions[index]->setChecked(true);
  }
}

void JsonEditorPage::createEditor()
{
  auto* editor = new forklift_nav::JsonEditorWidget(QString(), editorHost_);
  editor_ = editor;

  // 感知配置模板的本机路径来自 ant_ui.json 的 deployment 段；未连接车体时由工具读它。
  editor->setPerceptionProfileLocalPath(
      view::ConfigStore::value(QStringLiteral("perception_profile_local_path")));

  auto* hostLayout = qobject_cast<QVBoxLayout*>(editorHost_->layout());
  if (hostLayout != nullptr)
  {
    hostLayout->addWidget(editor);
  }

  connect(editor, &forklift_nav::JsonEditorWidget::exitEditRequested, this, [this]() {
    status(QStringLiteral("当前已是编辑态（ant_ui 无需退出编辑）"));
  });
  connect(editor, &forklift_nav::JsonEditorWidget::mapDirectoryChanged, this,
          [this](const QString& directory) {
            status(QStringLiteral("地图：%1").arg(directory));
            if (!opening_ && !writingLocalSession_)
            {
              // 工具在「保存」成功时也会发 mapDirectoryChanged（workspace::saved）。
              // 页面自己的保存用 writingLocalSession_ 包住，不能把保存目标清掉；
              // 只有真正的换图/换目录（含工具另存为）才先把旧目标补传再解除，
              // 并回到本机来源。
              leaveVehicleSaveTarget(true);
              applyFileScope(FileScope::Local);
            }
            updateSaveActionState();
            refreshProperties();
            // 工具自己的「导入地图」也发这个信号（保存/另存为同样会发）：
            // 有位姿时在事件收尾后补一次车体优先取景；保存期间用页面在途标记排除。
            if (vehiclePoseValid_ && !opening_ && !writingLocalSession_ && !saving_)
            {
              QTimer::singleShot(0, this, [this]() { fitViewToTarget(false); });
            }
          });
  connect(editor, &forklift_nav::JsonEditorWidget::switchProtocolRequested, this, [this]() {
    status(QStringLiteral("TXT 协议已废弃，仅支持 JSON v2"));
  });
  // 新建/打开/编辑/撤销都会发 documentChanged：只刷新保存按钮/来源按钮状态。
  connect(editor, &forklift_nav::JsonEditorWidget::documentChanged, this, [this]() {
    updateSaveActionState();
    // 换图/编辑后区域成员可能变化：窗口可见时同步列表内容，再重算高亮。
    if (zoneStationDialog_ != nullptr && zoneStationDialog_->isVisible())
    {
      reloadZoneStationDialog();
    }
    updateZoneFlashTimer();
    refreshZoneHighlight();
  });
  // 只有工具「新建」（Ctrl+N）真正换上空白文档时才发 documentReplaced：
  // 旧车体目标属于上一张图，先补传再解除，并回到本机来源（与旧行为一致）。
  // 不能再用“当前目录为空”判断换图：新建地图第一次保存前本来就没有目录，
  // 切到车体文件后新增站点/写回站点属性都会被误判成换图，把来源打回本机。
  connect(editor, &forklift_nav::JsonEditorWidget::documentReplaced, this, [this]() {
    if (syncingSource_)
    {
      return;
    }
    leaveVehicleSaveTarget(true);
    applyFileScope(FileScope::Local);
  });
  // 「添加站点」失败原因（例如未收到 /current_pose）交给页面状态栏显示，不弹模态框。
  connect(editor, &forklift_nav::JsonEditorWidget::statusMessage, this,
          [this](const QString& text) { status(text); });
  // 测距状态由工具回传：Ctrl+Q、Esc、工具内部取消都会走到这里，按钮只做回写。
  connect(editor, &forklift_nav::JsonEditorWidget::measurementStarted, this,
          [this]() { updateMeasureAction(true); });
  connect(editor, &forklift_nav::JsonEditorWidget::measurementFinished, this,
          [this]() { updateMeasureAction(false); });

  auto* layoutManager = editor->findChild<forklift_nav::EditorLayoutManager*>();
  if (layoutManager != nullptr)
  {
    // 页面按文件来源接管工具的导入入口：工具原槽只认本机目录/本机文件，
    // 车体模式下会把用户带错对话框。与工具 installAddNodeMenu() 的宿主接管同模式。
    QObject::disconnect(layoutManager, &forklift_nav::EditorLayoutManager::importMapClicked,
                        editor, nullptr);
    QObject::disconnect(layoutManager, &forklift_nav::EditorLayoutManager::importPcdClicked,
                        editor, nullptr);
    connect(layoutManager, &forklift_nav::EditorLayoutManager::importMapClicked, this,
            &JsonEditorPage::openMapByScope);
    connect(layoutManager, &forklift_nav::EditorLayoutManager::importPcdClicked, this,
            &JsonEditorPage::importPointCloudByScope);

    // 配置组「车体实时信息」由页面直接打开声光控制实时状态弹窗；
    // 不再转发到工具的 vehicleInfoClicked（那仍是独立工具的位姿弹窗）。

    // Ctrl+O 走 EditorActionSet 的 OpenDocument：工具绑定只开本机目录，
    // 页面按当前来源改绑同一条入口。
    if (auto* actionSet = editor->findChild<forklift_nav::EditorActionSet*>())
    {
      actionSet->bind(forklift_nav::EditorActionId::OpenDocument,
                      [this]() { openMapByScope(); });
    }

    // 工具在楼层切换信号里先按地图取景；这里再排一次后续取景，
    // 延后到工具处理完之后执行，避免被它覆盖：
    //   - 有车体位姿：「车体优先」；
    //   - 无车体位姿：地图 ∪ 当前楼层点云（工具只按地图算，点云会落在画面外）。
    if (layoutManager->floorCombo() != nullptr)
    {
      connect(layoutManager->floorCombo(),
              QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
                QTimer::singleShot(0, this, [this]() {
                  // 先刷新坐标系判定：切楼层等于换坐标帧，属性页/日志要立刻
                  // 反映“该层点云是否还在本层地图的坐标系内”。
                  refreshPointCloudFrameStatus(true);
                  updateEraserActionState();
                  // 需求 12：区域站点窗口按当前楼层取数；窗口可见时同步列表并重画高亮。
                  if (zoneStationDialog_ != nullptr && zoneStationDialog_->isVisible())
                  {
                    reloadZoneStationDialog();
                  }
                  updateZoneFlashTimer();
                  refreshZoneHighlight();
                  // 需求 16：切楼层时按需加载该层目录点云（惰性，不一次性读全目录）。
                  loadPointCloudDirectoryFloor(currentFloor());
                  if (vehiclePoseValid_)
                  {
                    fitViewToTarget(false);
                    return;
                  }
                  fitCurrentFloorWithPointCloud();
                });
              });
    }

    // 顶部分组栏/左侧动作栏接管工具入口：具体动作不再追加到顶栏，
    // 由 populateSidebar() 统一按分组创建按钮，避免同一功能出现两个入口。
    // 画布上的「添加站点 / 添加路径 / 添加曲线路径 / 楼层」也迁到左侧栏。
    QAction* addStationAction = layoutManager->addStationAction();
    QAction* addRouteAction = layoutManager->addRouteAction();
    QAction* addCurvePathAction = layoutManager->addCurvePathAction();
    QAction* floorAction = layoutManager->floorAction();

    if (addStationAction != nullptr)
    {
      addStationAction->setIcon(faIcon("location-dot"));
      addStationAction->setToolTip(QStringLiteral("选择车辆位姿 / 批量 / 手动点击添加站点"));
    }
    if (addRouteAction != nullptr)
    {
      // 需求 3：部署页把「添加路径 / 添加曲线路径」简化为「添加直线 / 添加曲线」；
      // 工具源码不改，独立运行时仍叫「添加路径」「添加曲线路径」。
      addRouteAction->setText(QStringLiteral("添加直线"));
      addRouteAction->setIcon(faIcon("arrows-left-right"));
      addRouteAction->setToolTip(QStringLiteral("在两个站点之间创建直线路径"));
    }
    if (addCurvePathAction != nullptr)
    {
      addCurvePathAction->setText(QStringLiteral("添加曲线"));
      addCurvePathAction->setIcon(faIcon("route"));
      addCurvePathAction->setToolTip(QStringLiteral("创建曲线路径并编辑控制点"));
    }
    // 对齐站点由工具 EditorLayoutManager（JSON 页）创建；嵌入页接管到左侧栏，
    // 独立 JSON 工具仍保留画布「对齐站点」按钮，TXT 页不创建。
    alignStationsAction_ = layoutManager->addAlignStationsAction();
    if (alignStationsAction_ != nullptr)
    {
      alignStationsAction_->setText(QStringLiteral("对齐站点"));
      alignStationsAction_->setIcon(faIcon("align-center"));
      alignStationsAction_->setToolTip(
          QStringLiteral("对选中的多个站点做位置对齐：基准站点可选/可输入，"
                         "支持方向、自定义角度、地图预览、统一间隔和模式2文本输入"));
    }
    if (floorAction != nullptr)
    {
      floorAction->setIcon(faIcon("building"));
      floorAction->setToolTip(QStringLiteral("切换编辑楼层"));
      if (QMenu* floorMenu = floorAction->menu())
      {
        floorMenu->setStyleSheet(kDarkMenuStyle);
      }
    }
    if (QAction* importMapAction = layoutManager->importMapAction())
    {
      importMapAction->setIcon(faIcon("file-import"));
      importMapAction->setToolTip(
          QStringLiteral("导入 JSON v2 地图（车体文件模式从车体选择，本机文件模式从本机选择）"));
    }
    if (QAction* importPcdAction = layoutManager->importPcdAction())
    {
      importPcdAction->setIcon(faIcon("cloud"));
      importPcdAction->setToolTip(
          QStringLiteral("导入 PCD/PLY 点云，或 PNG+同名 JSON 点云图"
                         "（车体文件模式从车体选择，本机文件模式从本机选择）"));
    }
    if (QAction* exportPcdImageAction = layoutManager->exportPcdImageAction())
    {
      exportPcdImageAction->setIcon(faIcon("file-image"));
      exportPcdImageAction->setToolTip(
          QStringLiteral("把当前楼层点云导出为俯视栅格 PNG（地面过滤 + XY 栅格；"
                         "黑=障碍，白=背景）"));
    }

    // 工具左上浮层面板在嵌入页里隐藏：action 已迁到左侧栏，原工具栏清空。
    if (QToolBar* source = layoutManager->topLeftToolBar())
    {
      const QList<QAction*> actions = source->actions();
      for (QAction* action : actions)
      {
        source->removeAction(action);
      }
    }
    layoutManager->setTopLeftPanelVisible(false);
    // 画布上的原按钮与右上楼层/模型/视角浮层全部隐藏：编辑/楼层入口保留在左侧栏，
    // 车体实时信息入口改到配置组「初始化位置」之后。
    layoutManager->setCanvasToolButtonsVisible(false);
    layoutManager->setFloorViewControlsVisible(false);
    layoutManager->setVehicleInfoButtonVisible(false);

    // 需求 13：操作日志改到顶栏「保存」左侧的独立非模态窗口（日志控件只创建一次）。
    embedOperationLog(layoutManager);
  }

  applyPointCloudMode();
  editor->setAvoidancePreviewEnabled(avoidanceCheck_->isChecked());

  // 地图统计直接取自工具的内存工作区；站点页通过工具新增的桥接接口读写，
  // 两者都跟随工作区刷新，不依赖磁盘文件。
  workspace_ = editor->findChild<forklift_nav::jsonv2::JsonMapWorkspace*>();
  if (workspace_ != nullptr)
  {
    connect(workspace_, &forklift_nav::jsonv2::JsonMapWorkspace::changed, this,
            &JsonEditorPage::refreshProperties);
  }

  // 站点属性页：显示/编辑走 JsonEditorWidget 的桥接接口（选区信号 + replaceRecord），
  // 初始化顺序必须在页签宿主创建之后。
  stationPanel_ = new StationPropertyPanel(editor, propertyTabs_);
  propertyTabs_->addTab(stationPanel_, QStringLiteral("站点"));
  // 站点页自己的 Ctrl+S（它在地图编辑器之外）：走页面同一条保存链路。
  connect(stationPanel_, &StationPropertyPanel::saveRequested, this,
          &JsonEditorPage::saveFromToolbar);
  connect(stationPanel_, &StationPropertyPanel::noticeRequested, this,
          [this](const QString& text) { emit statusBarNotice(text); });

  // 路线页：按当前站点选区展示关联路线；没有选区时展示全部路线。
  routePanel_ = new RoutePropertyPanel(editor, propertyTabs_);
  const int routeTabIndex = propertyTabs_->addTab(routePanel_, QStringLiteral("路线"));
  propertyTabs_->setTabToolTip(
      routeTabIndex,
      QStringLiteral("显示选中站点的关联路线；未选中站点时显示全部路线。"
                     "可按范围和关键字筛选，并修改/删除路线或编辑曲线"));
  connect(propertyTabs_, &QTabWidget::currentChanged, this, [this](int) {
    // 按控件身份判断，而不是写死 index：控制页只在控制态出现，页签下标会变化。
    if (propertyTabs_ == nullptr)
    {
      return;
    }
    QWidget* current = propertyTabs_->currentWidget();
    if (stationPanel_ != nullptr && current == stationPanel_)
    {
      stationPanel_->refresh();
    }
    else if (routePanel_ != nullptr && current == routePanel_)
    {
      routePanel_->refresh();
    }
  });
  // 选中单站点或多站点都保持在「站点」页，不再自动跳到「路线」页；
  // 清空不发信号（保持当前页）；控制态不抢页。路线页仍按自己的选区信号刷新。
  connect(editor, &forklift_nav::JsonEditorWidget::stationSelectionActivated, this,
          [this](const QStringList& selected) {
            if (selected.isEmpty() || propertyTabs_ == nullptr ||
                stationPanel_ == nullptr)
            {
              return;
            }
            if (vehicleControlActive_)
            {
              return;
            }
            propertyTabs_->setCurrentWidget(stationPanel_);
          });

  refreshProperties();
  // 必须先装菜单再填侧栏：makeSidebarButton 看到 action->menu() 才会切到 InstantPopup。
  editor->installAddNodeMenu();
  populateSidebar(layoutManager);

  // 接管工具自带的 Ctrl+S / Ctrl+Shift+S：工具只写本地，页面必须负责车体回写。
  // 站点页自己的 Ctrl+S 保留（父对象不同，不会与这里的快捷键歧义）。
  collectToolSaveShortcuts();
  pageSaveShortcut_ = new QShortcut(QKeySequence::Save, editor);
  pageSaveShortcut_->setObjectName(QStringLiteral("pageSaveShortcut"));
  pageSaveShortcut_->setContext(Qt::WidgetWithChildrenShortcut);
  connect(pageSaveShortcut_, &QShortcut::activated, this, &JsonEditorPage::saveFromToolbar);
  pageSaveAsShortcut_ = new QShortcut(QKeySequence::SaveAs, editor);
  pageSaveAsShortcut_->setObjectName(QStringLiteral("pageSaveAsShortcut"));
  pageSaveAsShortcut_->setContext(Qt::WidgetWithChildrenShortcut);
  connect(pageSaveAsShortcut_, &QShortcut::activated, this, &JsonEditorPage::saveAsFromToolbar);

  // 点云显示变换变化（隐藏的对齐预览/配置）→ 防抖后重新出图。
  // 有 userModified 图层时 schedulePointCloudImage() 会跳过，保留用户编辑。
  if (auto* canvas = editor_->findChild<forklift_nav::RvizEmbedWidget*>())
  {
    connect(canvas, &forklift_nav::RvizEmbedWidget::importedPointCloudTransformChanged, this,
            &JsonEditorPage::handlePointCloudTransformChanged);
    connect(canvas, &forklift_nav::RvizEmbedWidget::importedPointCloudImagesChanged, this,
            [this](int) { updateEraserActionState(); });
    updateEraserActionState();
  }
  pointCloudImageTransformTimer_ = new QTimer(this);
  pointCloudImageTransformTimer_->setObjectName(QStringLiteral("pointCloudImageTransformTimer"));
  pointCloudImageTransformTimer_->setSingleShot(true);
  pointCloudImageTransformTimer_->setInterval(250);
  connect(pointCloudImageTransformTimer_, &QTimer::timeout, this, [this]() {
    schedulePointCloudImage(pointCloudImageTransformFloor_, false, QString());
  });
}

void JsonEditorPage::embedOperationLog(forklift_nav::EditorLayoutManager* layoutManager)
{
  if (layoutManager == nullptr)
  {
    return;
  }
  if (logDialog_ != nullptr)
  {
    return;
  }

  auto* logWidget = layoutManager->detachLogWidget();
  if (logWidget == nullptr)
  {
    return;
  }

  logWidget->setObjectName(QStringLiteral("operationLogPanel"));
  logWidget->setFocusPolicy(Qt::NoFocus);
  logWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

  // 需求 13：属性页隐藏后日志不再承载于属性页，改为 AntDialog 风格的非模态
  // 独立窗口（浅色卡片、搜索/类型过滤、复制/清空/关闭）。日志控件只创建一次，
  // 窗口关闭时仅隐藏，绝不反复 new/delete（控件、历史缓冲都保留）。
  auto* operationLog = new ui::OperationLogDialog(logWidget, this);
  operationLog->setWindowFlags(operationLog->windowFlags() | Qt::Tool);
  operationLog->setModal(false);
  operationLog->setAttribute(Qt::WA_DeleteOnClose, false);
  logDialog_ = operationLog;
  logDialog_->hide();
}

void JsonEditorPage::logVehicleSave(const QString& description, const QString& details,
                                   bool failure)
{
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  auto* layoutManager =
      editor != nullptr ? editor->findChild<forklift_nav::EditorLayoutManager*>() : nullptr;
  auto* logWidget = layoutManager != nullptr ? layoutManager->logWidget() : nullptr;
  if (logWidget == nullptr)
  {
    return;
  }
  // 工具日志控件 detach 到属性页后仍通过 logWidget() 访问同一个控件。
  logWidget->log(failure ? forklift_nav::ELogOperation::OTHER
                         : forklift_nav::ELogOperation::MAP_SAVE,
                 description, details);
}

void JsonEditorPage::logVehicleAssetLoad(const QString& description, const QString& details,
                                         bool failure)
{
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  auto* layoutManager =
      editor != nullptr ? editor->findChild<forklift_nav::EditorLayoutManager*>() : nullptr;
  auto* logWidget = layoutManager != nullptr ? layoutManager->logWidget() : nullptr;
  if (logWidget == nullptr)
  {
    return;
  }
  // 自动加载是“读车体”而不是保存：成功归 MAP_LOAD，失败/缺失归 OTHER。
  logWidget->log(failure ? forklift_nav::ELogOperation::OTHER
                         : forklift_nav::ELogOperation::MAP_LOAD,
                 description, details);
}

void JsonEditorPage::logPerceptionProfileResult(const QString& details, bool failure)
{
  // 同一内容的成功/失败只写一次：pong 每秒都来、页面每次显示也会重读，
  // 不去重会把「属性」页操作日志刷满。
  const QString entry = (failure ? QStringLiteral("失败：") : QStringLiteral("成功：")) + details;
  if (entry == vehiclePerceptionProfileLastLog_)
  {
    return;
  }
  vehiclePerceptionProfileLastLog_ = entry;
  logVehicleAssetLoad(QStringLiteral("读取车体感知配置模板"), details, failure);
}

void JsonEditorPage::wireCanvasChrome()
{
  canvasView_ = mapView();
  if (canvasView_ == nullptr || topRuler_ == nullptr || leftRuler_ == nullptr)
  {
    return;
  }

  // 视图解析器：标尺首帧若还没拿到视图，绘制时会再问一次页面，避免永久空白。
  topRuler_->setViewResolver([this]() { return mapView(); });
  leftRuler_->setViewResolver([this]() { return mapView(); });
  topRuler_->setView(canvasView_);
  leftRuler_->setView(canvasView_);
  canvasView_->installEventFilter(this);

  // P 键快速添加站点：只在画布获得键盘焦点时生效，且只由视图侧栏开关控制。
  if (quickAddStationShortcut_ == nullptr)
  {
    quickAddStationShortcut_ = new QShortcut(QKeySequence(Qt::Key_P), canvasView_);
    quickAddStationShortcut_->setObjectName(QStringLiteral("quickAddStationShortcut"));
    quickAddStationShortcut_->setContext(Qt::WidgetShortcut);
    quickAddStationShortcut_->setAutoRepeat(false);
    quickAddStationShortcut_->setEnabled(false);
    connect(quickAddStationShortcut_, &QShortcut::activated, this, [this]() {
      QString error;
      if (!addStationAtVehiclePose(&error))
      {
        status(error.isEmpty() ? QStringLiteral("快速添加站点失败") : error);
        return;
      }
      status(QStringLiteral("已在车体位置添加站点"));
    });
  }

  // 橡皮擦激活时 Ctrl+Z / Esc 由页面接管；工具原有的 Undo/Cancel 快捷键
  // 在 applyEditorShortcutOverrides() 中暂时禁用，退出后恢复。
  if (eraserUndoShortcut_ == nullptr)
  {
    eraserUndoShortcut_ = new QShortcut(QKeySequence::Undo, canvasView_);
    eraserUndoShortcut_->setObjectName(QStringLiteral("eraserUndoShortcut"));
    eraserUndoShortcut_->setContext(Qt::WidgetWithChildrenShortcut);
    eraserUndoShortcut_->setEnabled(false);
    connect(eraserUndoShortcut_, &QShortcut::activated, this,
            &JsonEditorPage::undoEraserStroke);
  }
  if (eraserCancelShortcut_ == nullptr)
  {
    eraserCancelShortcut_ = new QShortcut(QKeySequence(Qt::Key_Escape), canvasView_);
    eraserCancelShortcut_->setObjectName(QStringLiteral("eraserCancelShortcut"));
    eraserCancelShortcut_->setContext(Qt::WidgetWithChildrenShortcut);
    eraserCancelShortcut_->setEnabled(false);
    connect(eraserCancelShortcut_, &QShortcut::activated, this,
            [this]() { setEraserActive(false); });
  }

  if (toolUndoShortcuts_.isEmpty() && toolCancelShortcuts_.isEmpty())
  {
    if (auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_))
    {
      for (auto* shortcut : editor->findChildren<QShortcut*>())
      {
        if (shortcut == nullptr || shortcut == eraserUndoShortcut_ ||
            shortcut == eraserCancelShortcut_)
        {
          continue;
        }
        if (shortcut->key() == QKeySequence::Undo)
        {
          toolUndoShortcuts_.append(shortcut);
        }
        else if (shortcut->key() == QKeySequence(Qt::Key_Escape))
        {
          toolCancelShortcuts_.append(shortcut);
        }
      }
    }
  }
  applyEditorShortcutOverrides();

  connect(canvasView_, &view::IMapView::cameraChanged, this,
          &JsonEditorPage::updateRulerCorner);

  connect(canvasView_, &view::IMapView::worldMouseMovedSignal, this,
          [this](const QPointF& world) {
            if (propertyPanel_ != nullptr)
            {
              propertyPanel_->setCursorPosition(world, true);
            }
            if (topRuler_ != nullptr)
            {
              topRuler_->setCursorPosition(world, true);
            }
            if (leftRuler_ != nullptr)
            {
              leftRuler_->setCursorPosition(world, true);
            }
          });

  updateRulerCorner();
}

void JsonEditorPage::updateRulerCorner()
{
  if (rulerCorner_ == nullptr)
  {
    return;
  }

  QString text = QStringLiteral("m");
  QString tooltip =
      tr("标尺单位：米。刻度随缩放自动调整；画布旋转/透视时按标尺所在画布边缘取值。");
  if (canvasView_ != nullptr)
  {
    const view::Camera& camera = canvasView_->camera();
    if (camera.mode() == view::ViewMode::Perspective)
    {
      text = QStringLiteral("m·3D");
      tooltip = tr("标尺单位：米。透视视图下刻度按标尺所在画布边缘取值。");
    }
    else
    {
      const double degrees = camera.planeRotationDegrees();
      if (degrees > 0.05 && degrees < 359.95 && (qRound(degrees) % 360) != 0)
      {
        text = QStringLiteral("m·%1°").arg(qRound(degrees) % 360);
        tooltip = tr("标尺单位：米；画布已旋转 %1°，刻度按标尺所在边缘取值。"
                     "双击标尺或右键可复位旋转。")
                      .arg(QString::number(degrees, 'f', 1));
      }
    }
  }
  rulerCorner_->setText(text);
  rulerCorner_->setToolTip(tooltip);
}

void JsonEditorPage::refreshProperties()
{
  // 属性页已隐藏：不再做全量统计/字符串拼接，避免隐藏面板白白刷新。
  if (propertyPanel_ == nullptr || propertyPanel_->isHidden())
  {
    return;
  }

  MapProperties properties;
  if (workspace_ != nullptr)
  {
    if (workspace_->hasDocument())
    {
      properties = mapPropertiesFrom(workspace_->document(), currentDirectory());
    }
  }
  else
  {
    // 极端兜底：工具以后若调整了工作区的持有方式，findChild 失败时仍能按磁盘文件
    // 显示一次统计，避免属性栏永远空着。
    const QString directory = currentDirectory();
    if (!directory.isEmpty())
    {
      forklift_nav::jsonv2::JsonMapWorkspace probe;
      QString error;
      if (probe.loadDirectory(directory, &error))
      {
        properties = mapPropertiesFrom(probe.document(), directory);
      }
    }
  }
  propertyPanel_->setProperties(properties);
  // 地图/文档变化后点云归属与楼层范围都可能变：静默重算「点云坐标系」。
  refreshPointCloudFrameStatus(false);
}

bool JsonEditorPage::eventFilter(QObject* watched, QEvent* event)
{
  if (event != nullptr && watched == canvasView_ && eraserActive_)
  {
    if (event->type() == QEvent::MouseButtonPress)
    {
      auto* mouse = static_cast<QMouseEvent*>(event);
      if (mouse->button() == Qt::LeftButton)
      {
        if (canvasView_ != nullptr)
        {
          canvasView_->setFocus(Qt::MouseFocusReason);
        }
        beginEraserStroke(mouse->pos());
        // 无论是否命中图都吞掉：橡皮擦模式下不能落到站点选择/框选。
        return true;
      }
    }
    else if (event->type() == QEvent::MouseMove)
    {
      auto* mouse = static_cast<QMouseEvent*>(event);
      if (rasterEraser_ != nullptr && rasterEraser_->stroking())
      {
        if ((mouse->buttons() & Qt::LeftButton) != 0)
        {
          rasterEraser_->eraseTo(mouse->pos());
        }
        else
        {
          // 极端情况下松开事件丢失：在移动时补一次结束，避免笔画卡住。
          finishEraserStroke();
        }
        return true;
      }
    }
    else if (event->type() == QEvent::MouseButtonRelease)
    {
      auto* mouse = static_cast<QMouseEvent*>(event);
      if (mouse->button() == Qt::LeftButton && rasterEraser_ != nullptr &&
          rasterEraser_->stroking())
      {
        finishEraserStroke();
        return true;
      }
    }
    else if (event->type() == QEvent::MouseButtonDblClick)
    {
      auto* mouse = static_cast<QMouseEvent*>(event);
      if (mouse->button() == Qt::LeftButton)
      {
        return true;
      }
    }
    else if (event->type() == QEvent::KeyPress)
    {
      auto* key = static_cast<QKeyEvent*>(event);
      if (key->key() == Qt::Key_Escape)
      {
        setEraserActive(false);
        return true;
      }
    }
    else if (event->type() == QEvent::Leave)
    {
      if (rasterEraser_ != nullptr && rasterEraser_->stroking())
      {
        finishEraserStroke();
      }
    }
  }

  if (event != nullptr && watched == canvasView_ && event->type() == QEvent::Leave)
  {
    if (propertyPanel_ != nullptr)
    {
      propertyPanel_->setCursorPosition(QPointF(), false);
    }
    if (topRuler_ != nullptr)
    {
      topRuler_->setCursorPosition(QPointF(), false);
    }
    if (leftRuler_ != nullptr)
    {
      leftRuler_->setCursorPosition(QPointF(), false);
    }
  }
  return QWidget::eventFilter(watched, event);
}

void JsonEditorPage::installMarkerRouting()
{
  view::MarkerSink::install([this](const QString& topic, const QVector<view::MapMarker>& markers) {
    if (markers.isEmpty())
    {
      return;
    }
    view::IMapView* target = mapView();
    if (target == nullptr)
    {
      return;
    }
    // 工具的三个发布会话各自以 DELETEALL 开头，必须分三层存，否则互相清空。
    view::MarkerLayer layer = view::MarkerLayer::Base;
    if (topic == kOverlayTopic)
    {
      layer = view::MarkerLayer::Overlay;
    }
    else if (topic == kCurveTopic)
    {
      layer = view::MarkerLayer::Preview;
    }
    else if (topic == kRulerTopic)
    {
      // 标尺测距之前被当成未知话题丢弃，测距线/距离文字因此不在画布显示。
      layer = view::MarkerLayer::Measure;
    }
    else if (topic != kMapTopic)
    {
      // 未知话题不猜层，避免把别人的叠加内容塞进底图。
      return;
    }
    target->setMarkers(layer, markers);
    lastMarkerCount_ = markers.size();
  });
}

view::IMapView* JsonEditorPage::mapView() const
{
  if (canvasView_ != nullptr)
  {
    return canvasView_;
  }
  auto* canvas = qobject_cast<forklift_nav::RvizEmbedWidget*>(
      editor_->findChild<forklift_nav::RvizEmbedWidget*>(QString(), Qt::FindDirectChildrenOnly));
  if (canvas == nullptr)
  {
    canvas = editor_->findChild<forklift_nav::RvizEmbedWidget*>();
  }
  return canvas != nullptr ? canvas->mapView() : nullptr;
}

forklift_nav::JsonEditorWidget* JsonEditorPage::editorWidget() const
{
  return qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
}

void JsonEditorPage::applyPointCloudMode()
{
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (editor == nullptr)
  {
    return;
  }
  const auto mode =
      forklift_nav::pointCloudDisplayModeFromKey(pointCloudCombo_->currentData().toString());
  // 必须传真实可用性：Auto 在“有导入点云或点云图”时选导入，否则会切到外部并把内容清空。
  bool importedAvailable = false;
  if (auto* canvas = editor_->findChild<forklift_nav::RvizEmbedWidget*>())
  {
    importedAvailable = canvas->importedVisualAvailableForFloor(currentFloor());
  }
  editor->setPointCloudDisplayMode(mode, importedAvailable);
  updateEraserActionState();
}

void JsonEditorPage::applyFileScope(FileScope scope)
{
  // 兼容旧操作（显式开启 show_file_scope_switch 时的来源切换）：把来源同步成
  // 下次导入/保存的默认位置，避免“按钮说车体、保存却问本机”的不一致。
  preferredFileScope_ = scope;
  if (fileScope_ == scope)
  {
    updateSaveActionState();
    return;
  }
  fileScope_ = scope;
  // 点云是独立显示层，不跟随保存目标：切换来源/打开地图都不清空。
  // 只有重新导入点云会替换它，「点云来源→隐藏」只关闭显示、不丢数据。
  updateSaveActionState();
}

bool JsonEditorPage::hasDocument() const
{
  const bool hasDirectory = !currentDirectory().isEmpty();
  const bool hasContent = workspace_ != nullptr && workspace_->hasDocument() &&
                          (!workspace_->document().nodes.isEmpty() ||
                           !workspace_->document().edges.isEmpty() ||
                           !workspace_->document().bindings.isEmpty() ||
                           !workspace_->document().zones.isEmpty() ||
                           !workspace_->document().landmarks.isEmpty());
  return hasDirectory || hasContent;
}

bool JsonEditorPage::loadDirectoryIntoEditor(const QString& directory, QString* error)
{
  if (directory.trimmed().isEmpty() || !QDir(directory).exists())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("目录不存在：%1").arg(directory);
    }
    return false;
  }
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (editor == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("编辑器不可用");
    }
    return false;
  }

  opening_ = true;
  QString message;
  const bool ok = editor->loadDirectory(directory, &message);
  opening_ = false;
  if (!ok)
  {
    if (error != nullptr)
    {
      *error = message;
    }
    return false;
  }
  // 工具加载时已按当前楼层取景；这里再排队一次（有位姿时优先车体），
  // 覆盖画布刚布局完的情况。
  QTimer::singleShot(0, this, [this]() { fitViewToTarget(false); });
  refreshProperties();
  return true;
}

bool JsonEditorPage::openDirectory(const QString& directory, QString* error)
{
  if (!loadDirectoryIntoEditor(directory, error))
  {
    return false;
  }
  // 工具加载时可能因“未保存修改→保存”把旧文档写进旧缓存：先把旧目标补传，
  // 再按本机来源重置，避免旧目标残留或旧缓存被误传到旧车体目录。
  leaveVehicleSaveTarget(true);
  remoteSource_ = false;
  applyFileScope(FileScope::Local);
  status(QStringLiteral("已打开 %1").arg(directory));
  return true;
}

bool JsonEditorPage::applyVehicleMapFiles(view::RemoteVehicleFs* fs,
                                          const QString& remoteDir,
                                          const QHash<QString, QByteArray>& files,
                                          QString* error)
{
  const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();

  const bool hasMeta = files.contains(QStringLiteral("meta.json"));
  const bool hasNodes = files.contains(QStringLiteral("nodes.json"));
  if (!hasMeta || !hasNodes)
  {
    QStringList missing;
    if (!hasMeta) missing.append(QStringLiteral("meta.json"));
    if (!hasNodes) missing.append(QStringLiteral("nodes.json"));
    if (error != nullptr)
    {
      *error = QStringLiteral("所选目录不是 JSON v2 地图（缺少 %1）")
                   .arg(missing.join(QStringLiteral("、")));
    }
    return false;
  }

  const QByteArray cacheKey =
      QCryptographicHash::hash(remoteDir.toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
  const QString cacheRoot =
      QDir(cacheRootPath())
          .filePath(QStringLiteral("vehicle-maps/%1").arg(QString::fromLatin1(cacheKey)));
  if (!QDir().mkpath(cacheRoot))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法创建本地地图缓存：%1").arg(cacheRoot);
    }
    return false;
  }

  for (const QString& name : mapFiles)
  {
    if (!files.contains(name))
    {
      QFile::remove(QDir(cacheRoot).filePath(name));
    }
  }

  for (auto it = files.constBegin(); it != files.constEnd(); ++it)
  {
    QSaveFile file(QDir(cacheRoot).filePath(it.key()));
    if (!file.open(QIODevice::WriteOnly))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("写入本地缓存失败：%1").arg(file.errorString());
      }
      return false;
    }
    if (file.write(it.value()) != it.value().size() || !file.commit())
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("写入本地缓存失败：%1").arg(file.errorString());
      }
      return false;
    }
  }

  if (!loadDirectoryIntoEditor(cacheRoot, error))
  {
    return false;
  }

  leaveVehicleSaveTarget(true);
  remoteFs_ = fs;
  remoteSource_ = true;
  remoteDirectory_ = remoteDir;
  cacheDirectory_ = cacheRoot;
  attachedLocalDirectory_ = cacheRoot;
  pendingQueueDirectory_ = cacheRoot;
  vehicleTargetSet_ = true;
  applyFileScope(FileScope::Vehicle);
  snapshotRemoteFiles();
  const QString shown = remoteDir.isEmpty() ? QStringLiteral("（根目录）") : remoteDir;
  status(QStringLiteral("已从车体导入地图 %1（%2 个文件）").arg(shown).arg(files.size()));
  return true;
}

bool JsonEditorPage::openFromVehicle(view::RemoteVehicleFs* fs, const QString& remoteDir,
                                     QString* error)
{
  if (fs == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("文件服务不可用");
    }
    return false;
  }

  const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();

  QList<view::FileEntry> entries;
  QString message;
  if (!fs->listEntries(remoteDir, &entries, &message))
  {
    if (error != nullptr)
    {
      *error = message;
    }
    return false;
  }

  // 只读取协议定义的六个 JSON 文件：目录里同时放了模型/点云等大文件时，
  // 不能因为“导入地图”而把它们全部拉下来。
  QHash<QString, QByteArray> files;
  for (const view::FileEntry& entry : entries)
  {
    if (entry.isDirectory)
    {
      continue;
    }
    const QString name = QFileInfo(entry.path).fileName();
    if (!mapFiles.contains(name))
    {
      continue;
    }
    QString readError;
    const QByteArray content = fs->read(entry.path, &readError);
    if (!readError.isEmpty())
    {
      if (error != nullptr)
      {
        *error = readError;
      }
      return false;
    }
    files.insert(name, content);
  }

  return applyVehicleMapFiles(fs, remoteDir, files, error);
}

void JsonEditorPage::openFromVehicleAsync(
    view::RemoteVehicleFs* fs, const QString& remoteDir,
    std::function<void(bool ok, const QString& error)> callback)
{
  if (fs == nullptr)
  {
    if (callback) callback(false, QStringLiteral("文件服务不可用"));
    return;
  }

  const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();
  auto files = std::make_shared<QHash<QString, QByteArray>>();
  auto pending = std::make_shared<QStringList>();

  auto finish = [this, fs, remoteDir, files, callback](bool ok, const QString& error) {
    if (!ok)
    {
      if (callback) callback(false, error);
      return;
    }
    QString applyError;
    const bool applied = applyVehicleMapFiles(fs, remoteDir, *files, &applyError);
    if (callback) callback(applied, applied ? QString() : applyError);
  };

  auto next = std::make_shared<std::function<void()>>();
  *next = [this, fs, remoteDir, files, pending, next, finish]() {
    if (pending->isEmpty())
    {
      finish(true, QString());
      return;
    }
    const QString name = pending->takeFirst();
    const QString remotePath =
        remoteDir.isEmpty() ? name : remoteDir + QLatin1Char('/') + name;
    QPointer<JsonEditorPage> guard(this);
    fs->readAsync(
        remotePath,
        [guard, name, files, next, finish](bool ok, const QByteArray& content,
                                           const QString& error) {
          if (!guard) return;
          if (!ok)
          {
            finish(false, error);
            return;
          }
          files->insert(name, content);
          (*next)();
        });
  };

  fs->listEntriesAsync(
      remoteDir,
      [guard = QPointer<JsonEditorPage>(this), mapFiles, pending, next, finish](
          bool ok, const QList<view::FileEntry>& entries, const QString& error) {
        if (!guard) return;
        if (!ok)
        {
          finish(false, error);
          return;
        }
        QSet<QString> present;
        for (const view::FileEntry& entry : entries)
        {
          if (!entry.isDirectory)
          {
            present.insert(QFileInfo(entry.path).fileName());
          }
        }
        // 只读取目录里实际存在的六个地图 JSON；缺失的 meta/nodes 由 apply 阶段报错。
        for (const QString& name : mapFiles)
        {
          if (present.contains(name))
          {
            pending->append(name);
          }
        }
        (*next)();
      });
}

bool JsonEditorPage::autoLoadVehicleFiles()
{
  if (vehicleFs_ == nullptr || !vehicleLinked_)
  {
    return false;
  }
  if (autoLoadAttempted_ || autoLoadInProgress_)
  {
    return false;
  }
  // 只填充空白页面：已有地图/已导入点云时绝不自动替换用户内容。
  // 用户显式切到「本机文件」后也不替他把来源切回车体。这两种情况直接记为
  // “本链路已尝试”，避免用户稍后关掉地图又被后续 pong 自动拉起车体文件。
  if (fileScope_ != FileScope::Vehicle || hasDocument())
  {
    autoLoadAttempted_ = true;
    return false;
  }
  if (opening_ || saving_ || uploadInFlight_ || attachingVehicleTarget_ || switchingFileScope_ ||
      vehicleConfigLoading_ || initPoseDialogOpen_)
  {
    return false;
  }
  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  if (canvas != nullptr && canvas->importedVisualAvailable())
  {
    autoLoadAttempted_ = true;
    return false;
  }

  autoLoadAttempted_ = true;
  autoLoadInProgress_ = true;
  autoLoadHadFailure_ = false;
  autoLoadNotes_.clear();
  const quint64 token = ++autoLoadToken_;
  auto* fs = vehicleFs_;

  statusTransient(QStringLiteral("正在自动读取车体地图（MAPS/load）与点云（pointcloud_map）…"));
  qInfo().noquote() << QStringLiteral("车体文件服务可用：自动读取默认地图与点云");

  QPointer<JsonEditorPage> guard(this);
  resolveVehicleDirectory(
      fs, kAutoLoadMapDirectories, 0,
      [](const QList<view::FileEntry>& entries, QString*) {
        return looksLikeJsonMapDirectory(entries);
      },
      [guard, token](bool ok, const QString& directory, const QString& error) {
        JsonEditorPage* page = guard.data();
        if (page == nullptr || page->autoLoadToken_ != token || !page->autoLoadInProgress_)
        {
          return;
        }
        if (!error.isEmpty())
        {
          page->autoLoadHadFailure_ = true;
          page->autoLoadNotes_.append(QStringLiteral("读取车体地图目录失败：%1").arg(error));
          page->finishAutoLoadVehicleFiles(token);
          return;
        }
        if (!ok)
        {
          // 不是致命错误：六文件目录找不到时再试目录里的 .zip（新的保存模型只写
          // 单个压缩包），两者都没有才继续点云阶段。
          page->autoLoadNotes_.append(
              QStringLiteral("未找到六文件地图目录（MAPS/load 或 load），改试地图压缩包"));
          page->autoLoadVehicleMapArchive(token);
          return;
        }

        const QString shown = displayRemoteDirectory(page->vehicleFsRoot_, directory);
        page->statusTransient(QStringLiteral("正在从车体加载地图 %1…").arg(shown));
        page->openFromVehicleAsync(
            page->vehicleFs_, directory,
            [guard, token, shown](bool opened, const QString& openError) {
              JsonEditorPage* opened_page = guard.data();
              if (opened_page == nullptr || opened_page->autoLoadToken_ != token ||
                  !opened_page->autoLoadInProgress_)
              {
                return;
              }
              if (opened)
              {
                opened_page->autoLoadNotes_.append(
                    QStringLiteral("地图 %1（%2 个站点）")
                        .arg(shown)
                        .arg(opened_page->nodeCount()));
                opened_page->logVehicleAssetLoad(QStringLiteral("自动加载车体地图"), shown, false);
              }
              else
              {
                opened_page->autoLoadHadFailure_ = true;
                opened_page->autoLoadNotes_.append(
                    QStringLiteral("地图加载失败：%1").arg(openError));
              }
              opened_page->autoLoadVehiclePointCloudPhase(token);
            });
      });
  return true;
}

void JsonEditorPage::autoLoadVehicleMapArchive(quint64 token)
{
  if (autoLoadToken_ != token || !autoLoadInProgress_)
  {
    return;
  }
  auto* fs = vehicleFs_;
  if (fs == nullptr)
  {
    autoLoadHadFailure_ = true;
    autoLoadNotes_.append(QStringLiteral("车体文件服务不可用，未读取地图压缩包"));
    autoLoadVehiclePointCloudPhase(token);
    return;
  }

  QPointer<JsonEditorPage> guard(this);
  // pick：候选目录里按名称排序取第一个 .zip（车体列表已按 QDir::Name 排序，
  // 这里再按文件名比较一次，避免不同网关对 "." 的处理差异）。
  resolveVehicleDirectory(
      fs, kAutoLoadMapDirectories, 0,
      [](const QList<view::FileEntry>& entries, QString* match) {
        QStringList archives;
        for (const view::FileEntry& entry : entries)
        {
          if (entry.isDirectory)
          {
            continue;
          }
          if (QFileInfo(entry.path).suffix().compare(QStringLiteral("zip"),
                                                     Qt::CaseInsensitive) == 0)
          {
            archives.append(entry.path);
          }
        }
        if (archives.isEmpty())
        {
          return false;
        }
        std::sort(archives.begin(), archives.end(), [](const QString& first, const QString& second) {
          return QFileInfo(first).fileName().localeAwareCompare(QFileInfo(second).fileName()) < 0;
        });
        if (match != nullptr)
        {
          *match = archives.first();
        }
        return true;
      },
      [guard, token](bool ok, const QString& archivePath, const QString& error) {
        JsonEditorPage* page = guard.data();
        if (page == nullptr || page->autoLoadToken_ != token || !page->autoLoadInProgress_)
        {
          return;
        }
        if (!error.isEmpty())
        {
          page->autoLoadHadFailure_ = true;
          page->autoLoadNotes_.append(
              QStringLiteral("读取车体地图目录失败：%1").arg(error));
          page->autoLoadVehiclePointCloudPhase(token);
          return;
        }
        if (!ok)
        {
          page->autoLoadHadFailure_ = true;
          page->autoLoadNotes_.append(
              QStringLiteral("未找到车体地图（六文件目录或 .zip）"));
          page->autoLoadVehiclePointCloudPhase(token);
          return;
        }

        const QString shown = displayRemoteDirectory(page->vehicleFsRoot_, archivePath);
        page->statusTransient(QStringLiteral("正在从车体加载地图压缩包 %1…").arg(shown));
        page->openZipFromVehicleAsync(
            page->vehicleFs_, archivePath,
            [guard, token, shown](bool opened, const QString& openError) {
              JsonEditorPage* openedPage = guard.data();
              if (openedPage == nullptr || openedPage->autoLoadToken_ != token ||
                  !openedPage->autoLoadInProgress_)
              {
                return;
              }
              if (opened)
              {
                openedPage->autoLoadNotes_.append(QStringLiteral("地图压缩包 %1（%2 个站点）")
                                                      .arg(shown)
                                                      .arg(openedPage->nodeCount()));
                openedPage->logVehicleAssetLoad(QStringLiteral("自动加载车体地图压缩包"),
                                                shown, false);
              }
              else
              {
                openedPage->autoLoadHadFailure_ = true;
                openedPage->autoLoadNotes_.append(
                    QStringLiteral("地图压缩包加载失败：%1").arg(openError));
              }
              openedPage->autoLoadVehiclePointCloudPhase(token);
            });
      });
}

void JsonEditorPage::autoLoadVehiclePointCloudPhase(quint64 token)
{
  if (autoLoadToken_ != token || !autoLoadInProgress_)
  {
    return;
  }

  auto* fs = vehicleFs_;
  if (fs == nullptr)
  {
    autoLoadHadFailure_ = true;
    autoLoadNotes_.append(QStringLiteral("车体文件服务不可用，未读取点云"));
    finishAutoLoadVehicleFiles(token);
    return;
  }

  QPointer<JsonEditorPage> guard(this);
  resolveVehicleDirectory(
      fs, kAutoLoadPointCloudDirectories, 0,
      [](const QList<view::FileEntry>& entries, QString* match) {
        const QString path = firstPointCloudPath(entries);
        if (path.isEmpty())
        {
          return false;
        }
        if (match != nullptr)
        {
          *match = path;
        }
        return true;
      },
      [guard, token](bool ok, const QString& remotePath, const QString& error) {
        JsonEditorPage* page = guard.data();
        if (page == nullptr || page->autoLoadToken_ != token || !page->autoLoadInProgress_)
        {
          return;
        }
        if (!error.isEmpty())
        {
          page->autoLoadHadFailure_ = true;
          page->autoLoadNotes_.append(QStringLiteral("读取车体点云目录失败：%1").arg(error));
          page->finishAutoLoadVehicleFiles(token);
          return;
        }
        if (!ok)
        {
          page->autoLoadHadFailure_ = true;
          page->autoLoadNotes_.append(
              QStringLiteral("未找到车体点云（pointcloud_map 或 MAPS/pointcloud_map）"));
          page->finishAutoLoadVehicleFiles(token);
          return;
        }

        const QString shown = displayRemoteDirectory(page->vehicleFsRoot_, remotePath);
        page->statusTransient(QStringLiteral("正在从车体加载点云 %1…").arg(shown));
        page->importVehiclePointCloud(
            remotePath, false,
            [guard, token, shown](bool imported, const QString& importError) {
              JsonEditorPage* imported_page = guard.data();
              if (imported_page == nullptr || imported_page->autoLoadToken_ != token ||
                  !imported_page->autoLoadInProgress_)
              {
                return;
              }
              if (!imported)
              {
                imported_page->autoLoadHadFailure_ = true;
                imported_page->autoLoadNotes_.append(
                    QStringLiteral("点云加载失败：%1").arg(importError));
                imported_page->finishAutoLoadVehicleFiles(token);
                return;
              }

              auto* canvas =
                  imported_page->editor_ != nullptr
                      ? imported_page->editor_->findChild<forklift_nav::RvizEmbedWidget*>()
                      : nullptr;
              const std::size_t points =
                  canvas != nullptr ? canvas->importedPointCloudDisplayCount() : 0;
              imported_page->autoLoadNotes_.append(
                  QStringLiteral("点云 %1（%2 点）")
                      .arg(shown)
                      .arg(static_cast<qulonglong>(points)));
              imported_page->logVehicleAssetLoad(QStringLiteral("自动加载车体点云"), shown, false);
              imported_page->finishAutoLoadVehicleFiles(token);
            });
      });
}

void JsonEditorPage::finishAutoLoadVehicleFiles(quint64 token)
{
  if (autoLoadToken_ != token)
  {
    return;
  }
  autoLoadInProgress_ = false;
  const QString summary = autoLoadNotes_.join(QStringLiteral("；"));
  if (summary.isEmpty())
  {
    return;
  }

  if (autoLoadHadFailure_)
  {
    QString details = summary;
    if (summary.contains(QStringLiteral("未找到")))
    {
      details += QStringLiteral(
          "（请确认车体 bus.yaml 的 fs_root 覆盖 ~/work，或目录中已有对应文件）");
    }
    logVehicleAssetLoad(QStringLiteral("自动加载车体文件未完成"), details, true);
    statusTransient(QStringLiteral("自动加载车体文件未完成：%1").arg(details));
    qWarning().noquote() << QStringLiteral("自动加载车体文件未完成：%1").arg(details);
  }
  else
  {
    statusTransient(QStringLiteral("已自动加载车体文件：%1").arg(summary));
    qInfo().noquote() << QStringLiteral("已自动加载车体文件：%1").arg(summary);
  }
}

bool JsonEditorPage::importPointCloudFile(const QString& localPath, QString* error)
{
  return importPointCloudFileInternal(localPath, error, true);
}

int JsonEditorPage::importPointCloudFilesByFloor(
    const QStringList& localPaths, QStringList* errors,
    const std::function<void(int, int, const QString&)>& progress,
    QStringList* importedPaths)
{
  if (pointCloudImageImportPngOnly())
  {
    if (errors != nullptr)
    {
      errors->append(QStringLiteral(
          "点云图导入格式=1，只能接收由 pcd转png 生成的 PNG 图片，不能导入 PCD/PLY"));
    }
    return 0;
  }

  auto appendError = [errors](const QString& text) {
    if (errors != nullptr)
    {
      errors->append(text);
    }
  };

  struct BatchSource
  {
    QString path;
    PointCloudTransformHint hint;
    int floor{0};
  };

  /** @brief 一条 yaml 记录 → 导入时的显示变换/楼层提示。 */
  const auto hintFromEntry = [](const PointCloudYamlEntry* entry, const QString& yamlPath,
                                bool hasYaml) {
    PointCloudTransformHint hint;
    if (!hasYaml)
    {
      return hint;
    }
    hint.source = yamlPath;
    if (entry != nullptr)
    {
      hint.matched = true;
      hint.hasTransform = entry->transform.enabled;
      hint.transform = entry->transform;
      hint.hasFloor = entry->hasFloor;
      hint.floor = entry->floor;
      hint.warning = entry->warnings.join(QStringLiteral("；"));
    }
    return hint;
  };

  QMap<QString, BatchSource> sources;
  QStringList directories;
  for (const QString& rawPath : localPaths)
  {
    const QFileInfo info(rawPath);
    if (rawPath.trimmed().isEmpty() || !info.isFile())
    {
      appendError(QStringLiteral("点云文件不存在：%1").arg(rawPath));
      continue;
    }
    const QString suffix = info.suffix().toLower();
    if (suffix != QStringLiteral("pcd") && suffix != QStringLiteral("ply"))
    {
      appendError(QStringLiteral("不是 PCD/PLY 点云文件：%1").arg(info.fileName()));
      continue;
    }
    BatchSource source;
    source.path = info.absoluteFilePath();
    sources.insert(QDir::cleanPath(source.path), source);
    const QString directory = info.absolutePath();
    bool knownDirectory = false;
    for (const QString& existing : directories)
    {
      if (existing.compare(directory, Qt::CaseInsensitive) == 0)
      {
        knownDirectory = true;
        break;
      }
    }
    if (!knownDirectory)
    {
      directories.append(directory);
    }
  }
  if (sources.isEmpty())
  {
    if (errors != nullptr && errors->isEmpty())
    {
      errors->append(QStringLiteral("没有可导入的 PCD/PLY 点云文件"));
    }
    return 0;
  }

  const int fallbackFloor = currentFloor();
  int failedFileCount = 0;
  int warningCount = 0;

  // 每个目录只读一次 yaml，且只把用户选中的文件按自己的 from 归层。
  // 不扫描同目录加入未选文件：导入范围必须与文件对话框的选择一致。
  for (const QString& directory : directories)
  {
    QDir dir(directory);
    const QString yamlPath = dir.filePath(QStringLiteral("map_transforms.yaml"));
    QByteArray yamlBytes;
    QFile yamlFile(yamlPath);
    if (yamlFile.open(QIODevice::ReadOnly))
    {
      yamlBytes = yamlFile.readAll();
    }
    const bool hasYaml = !yamlBytes.trimmed().isEmpty();
    QList<PointCloudYamlEntry> entries;
    if (hasYaml)
    {
      QString parseError;
      entries = parsePointCloudTransformYaml(yamlBytes, &parseError);
      if (!parseError.isEmpty())
      {
        qWarning().noquote()
            << QStringLiteral("map_transforms.yaml 解析失败（%1）：%2")
                   .arg(yamlPath, parseError);
        appendError(QStringLiteral("map_transforms.yaml 解析失败（%1）：%2")
                        .arg(yamlPath, parseError));
        ++warningCount;
      }
    }

    // 已选文件的 yaml 命中（含无 floor 的情况：仍导入当前楼层）。
    for (auto it = sources.begin(); it != sources.end(); ++it)
    {
      if (QFileInfo(it.value().path).absolutePath().compare(directory,
                                                           Qt::CaseInsensitive) != 0)
      {
        continue;
      }
      const PointCloudYamlEntry* entry =
          hasYaml ? findPointCloudTransformEntry(entries, QFileInfo(it.value().path).fileName())
                  : nullptr;
      it.value().hint = hintFromEntry(entry, yamlPath, hasYaml);
      it.value().floor = it.value().hint.hasFloor ? it.value().hint.floor : fallbackFloor;
      if (!it.value().hint.warning.isEmpty())
      {
        appendError(QStringLiteral("%1：%2")
                        .arg(QFileInfo(it.value().path).fileName(),
                             it.value().hint.warning));
        ++warningCount;
      }
    }
  }

  QMap<int, view::PointCloud> mergedClouds;
  QMap<int, QStringList> namesByFloor;
  QMap<int, QString> decimatedNotes;
  const int pointLimit = view::ConfigStore::intValue(
      QStringLiteral("pointcloud_batch_points_per_floor_limit"), 6000000, 100000, 100000000);
  int importedFiles = 0;
  int appliedTransformCount = 0;
  std::size_t totalPoints = 0;
  const int plannedFiles = sources.size();
  int processedFiles = 0;

  for (auto it = sources.cbegin(); it != sources.cend(); ++it)
  {
    const BatchSource& source = it.value();
    const QFileInfo info(source.path);
    if (progress)
    {
      progress(processedFiles, plannedFiles, info.fileName());
    }
    ++processedFiles;
    view::PointCloudLoadResult loaded = view::loadPointCloudFile(source.path);
    if (!loaded.ok || loaded.cloud.isEmpty())
    {
      const QString reason =
          loaded.ok ? QStringLiteral("点云文件没有有效点") : loaded.error;
      appendError(QStringLiteral("%1：%2").arg(info.fileName(), reason));
      ++failedFileCount;
      continue;
    }
    const std::size_t points = loaded.cloud.size();
    view::PointCloud cloud =
        source.hint.hasTransform
            ? view::applyPointCloudDisplayTransform(loaded.cloud, source.hint.transform)
            : std::move(loaded.cloud);
    view::PointCloud& merged = mergedClouds[source.floor];
    merged.points.insert(merged.points.end(), std::make_move_iterator(cloud.points.begin()),
                         std::make_move_iterator(cloud.points.end()));
    namesByFloor[source.floor].append(info.fileName());
    if (source.hint.hasTransform)
    {
      ++appliedTransformCount;
    }
    ++importedFiles;
    if (importedPaths != nullptr)
    {
      importedPaths->append(info.absoluteFilePath());
    }
    totalPoints += points;

    QString detail = QStringLiteral("%1 · %2 点 · %3 · F%4")
                         .arg(info.fileName())
                         .arg(static_cast<qulonglong>(points))
                         .arg(loaded.format.isEmpty() ? QStringLiteral("未知格式") : loaded.format)
                         .arg(source.floor);
    if (source.hint.hasTransform)
    {
      detail += QStringLiteral(" · 平移 (%1, %2, %3) m")
                    .arg(QString::number(source.hint.transform.dx, 'f', 1),
                         QString::number(source.hint.transform.dy, 'f', 1),
                         QString::number(source.hint.transform.dz, 'f', 1));
      if (std::abs(source.hint.transform.yawRad) > 1e-6)
      {
        detail += QStringLiteral("，旋转 %1°")
                      .arg(QString::number(source.hint.transform.yawRad * kRadiansToDegrees, 'f', 1));
      }
    }
    logPointCloudFrame(detail, QStringLiteral("导入点云"));
    if (source.hint.hasTransform)
    {
      const QString sourceLabel =
          source.hint.source.isEmpty() ? QStringLiteral("map_transforms.yaml")
                                       : source.hint.source;
      QString offsetText =
          QStringLiteral("点云偏移：按 %1 应用平移 (%2, %3, %4) m")
              .arg(sourceLabel)
              .arg(QString::number(source.hint.transform.dx, 'f', 1),
                   QString::number(source.hint.transform.dy, 'f', 1),
                   QString::number(source.hint.transform.dz, 'f', 1));
      if (std::abs(source.hint.transform.yawRad) > 1e-6)
      {
        offsetText += QStringLiteral("、旋转 %1°")
                          .arg(QString::number(source.hint.transform.yawRad *
                                                   kRadiansToDegrees,
                                               'f', 1));
      }
      offsetText += QStringLiteral("（仅显示；PCD 文件与地图 JSON 均未修改）");
      logPointCloudFrame(offsetText, QStringLiteral("点云偏移"));
    }
  }

  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  if (canvas == nullptr)
  {
    appendError(QStringLiteral("画布尚未就绪，点云没有显示出来"));
    return 0;
  }
  if (mergedClouds.isEmpty())
  {
    if (errors != nullptr && errors->isEmpty())
    {
      errors->append(QStringLiteral("点云文件没有有效点"));
    }
    return 0;
  }

  for (auto it = mergedClouds.begin(); it != mergedClouds.end(); ++it)
  {
    const std::size_t points = it.value().size();
    if (points > static_cast<std::size_t>(pointLimit))
    {
      const std::size_t limit = static_cast<std::size_t>(pointLimit);
      const std::size_t stride = (points + limit - 1) / limit;
      view::PointCloud decimated;
      decimated.points.reserve(points / stride + 1);
      for (std::size_t index = 0; index < points; index += stride)
      {
        decimated.points.push_back(it.value().points[index]);
      }
      it.value() = std::move(decimated);
      decimatedNotes.insert(it.key(), QStringLiteral(" · F%1 超出单层上限已抽稀").arg(it.key()));
      qWarning().noquote()
          << QStringLiteral("点云 F%1：%2 点超过单层上限 %3，按步长 %4 抽稀为 %5 点")
                 .arg(it.key())
                 .arg(static_cast<qulonglong>(points))
                 .arg(pointLimit)
                 .arg(static_cast<qulonglong>(stride))
                 .arg(static_cast<qulonglong>(it.value().size()));
    }
  }

  const QList<int> floors = mergedClouds.keys();
  for (int floor : floors)
  {
    // 明确的重新导入替换该层导入点云；同时清掉会遮住新点云的旧栅格层。
    // 点云数据/图层只在解析出至少一份成功后才会改动。
    canvas->clearImportedPointCloudImage(floor);
    canvas->setImportedPointCloud(std::move(mergedClouds[floor]), floor);
  }

  if (pointCloudCombo_ != nullptr)
  {
    const int importedIndex = pointCloudCombo_->findData(QStringLiteral("imported"));
    if (importedIndex >= 0)
    {
      pointCloudCombo_->setCurrentIndex(importedIndex);
    }
  }
  refreshPointCloudFrameStatus(false);
  updateEraserActionState();

  // 出图顺序：当前楼层优先，其余楼层排队；非当前层不刷状态消息。
  QList<int> imageOrder = floors;
  const int current = currentFloor();
  if (imageOrder.removeAll(current) > 0)
  {
    imageOrder.prepend(current);
  }
  int scheduledImages = 0;
  for (int floor : imageOrder)
  {
    const QStringList names = namesByFloor.value(floor);
    QString sourceLabel = names.value(0);
    if (names.size() > 1)
    {
      sourceLabel += QStringLiteral(" 等 %1 份").arg(names.size());
    }
    if (schedulePointCloudImage(floor, floor == current, sourceLabel))
    {
      ++scheduledImages;
    }
  }

  QString statusText = QStringLiteral("已导入点云：%1 个文件 → %2（共 %3 点）")
                           .arg(importedFiles)
                           .arg(floorListText(floors))
                           .arg(static_cast<qulonglong>(totalPoints));
  if (appliedTransformCount > 0)
  {
    statusText += QStringLiteral(" · 已按 map_transforms.yaml 应用偏移（%1 份；PCD 未修改）")
                      .arg(appliedTransformCount);
  }
  for (auto noteIt = decimatedNotes.cbegin(); noteIt != decimatedNotes.cend(); ++noteIt)
  {
    statusText += noteIt.value();
  }
  if (warningCount > 0)
  {
    statusText += QStringLiteral(" · %1 条配置/文件提示").arg(warningCount);
  }
  if (failedFileCount > 0)
  {
    statusText += QStringLiteral(" · %1 个文件失败").arg(failedFileCount);
  }
  if (scheduledImages > 0)
  {
    statusText += QStringLiteral(" · 正在生成点云图…");
  }
  status(statusText);
  if (progress)
  {
    progress(plannedFiles, plannedFiles, QString());
  }
  logPointCloudFrame(QStringLiteral("批量导入完成：%1 个文件 → %2（共 %3 点）")
                         .arg(importedFiles)
                         .arg(floorListText(floors))
                         .arg(static_cast<qulonglong>(totalPoints)),
                     QStringLiteral("导入点云"));
  return importedFiles;
}

void JsonEditorPage::buildExportAction()
{
  exportCanvasAction_ = new QAction(faIcon("file-image"), QStringLiteral("导出点云"), this);
  exportCanvasAction_->setObjectName(QStringLiteral("exportCanvasAction"));
  exportCanvasAction_->setToolTip(
      QStringLiteral("按当前画布范围导出点云 PNG（默认不绘制车体）：俯视以 1 m = 80 px "
                     "固定比例重绘并裁切，透视沿用当前投影"));
  // 点击即走当前视野导出：旧的 pcd2grid「导出点云栅格图」入口不再出现在界面上
  //（按现场要求只保留导出画布图片；工具侧的栅格转换代码保留，不作删除处理）。
  connect(exportCanvasAction_, &QAction::triggered, this, &JsonEditorPage::exportCanvasImage);
  // 显隐开关：deployment.show_export_image（默认 true）。
  exportCanvasAction_->setVisible(showExportImage_);

  // 需求 6：地图组新增「导出地图」，与顶栏「保存」使用同一条保存链路（含交互式
  // 选目标/车体回写与保存中禁用）。enable 状态由 updateSaveActionState 同步。
  exportMapAction_ = new QAction(faIcon("floppy-disk"), QStringLiteral("导出地图"), this);
  exportMapAction_->setObjectName(QStringLiteral("exportMapAction"));
  exportMapAction_->setToolTip(QStringLiteral("导出当前地图（与顶栏「保存」等同）"));
  exportMapAction_->setEnabled(false);
  connect(exportMapAction_, &QAction::triggered, this, &JsonEditorPage::saveFromToolbar);

  // 地图组「pcd转png」：与导出地图相邻的独立文件转换入口。不依赖地图或画布，
  // 始终显示；转换进行期间才禁用。
  // pcd转png 是格式转换入口，使用首尾相接的双箭头圆形循环图标，区别于图片导入/导出。
  pcdToPngAction_ = new QAction(faIcon("rotate"), QStringLiteral("pcd转png"), this);
  pcdToPngAction_->setObjectName(QStringLiteral("pcdToPngAction"));
  pcdToPngAction_->setToolTip(
      QStringLiteral("选择 PCD 和 PNG 保存位置/名称，按现有点云出图算法转换并保存"));
  connect(pcdToPngAction_, &QAction::triggered, this, &JsonEditorPage::convertPcdToPng);
}

void JsonEditorPage::resetPcdToPngJob()
{
  pcdToPngJobToken_ = 0;
  pcdToPngSourcePath_.clear();
  pcdToPngOutputPath_.clear();
  if (pcdToPngAction_ != nullptr)
  {
    pcdToPngAction_->setEnabled(true);
  }
}

void JsonEditorPage::convertPcdToPng()
{
  if (pcdToPngJobToken_ != 0)
  {
    return;
  }

  QString selected;
  if (pcdToPngFileChooser_)
  {
    if (!pcdToPngFileChooser_(applicationDialogDirectory(), &selected) ||
        selected.trimmed().isEmpty())
    {
      return;
    }
  }
  else
  {
    selected = QFileDialog::getOpenFileName(
        this, QStringLiteral("pcd转png — 选择 PCD 点云"), applicationDialogDirectory(),
        QStringLiteral("PCD 点云 (*.pcd)"));
    if (selected.trimmed().isEmpty())
    {
      return;
    }
  }

  const QFileInfo sourceInfo(QFileInfo(selected).absoluteFilePath());
  if (!sourceInfo.isFile() ||
      sourceInfo.suffix().compare(QStringLiteral("pcd"), Qt::CaseInsensitive) != 0)
  {
    status(QStringLiteral("pcd转png 失败：请选择一个存在的 .pcd 点云文件"));
    return;
  }

  const QString sourcePath = sourceInfo.absoluteFilePath();
  const QString defaultOutputPath =
      sourceInfo.dir().filePath(sourceInfo.completeBaseName() + QStringLiteral(".png"));
  QString chosenOutputPath;
  if (pcdToPngSaveFileChooser_)
  {
    if (!pcdToPngSaveFileChooser_(defaultOutputPath, &chosenOutputPath) ||
        chosenOutputPath.trimmed().isEmpty())
    {
      status(QStringLiteral("已取消 pcd转png"));
      return;
    }
  }
  else
  {
    // 默认仍建议 PCD 同目录同名，但用户可改到任意目录和文件名。关闭保存框自带的
    // 覆盖确认，统一由下面同一处确认逻辑处理，避免出现两次弹窗。
    QFileDialog saveDialog(this, QStringLiteral("pcd转png — 选择 PNG 保存位置和名称"),
                           sourceInfo.absolutePath(), QStringLiteral("PNG 图片 (*.png)"));
    saveDialog.setAcceptMode(QFileDialog::AcceptSave);
    saveDialog.setFileMode(QFileDialog::AnyFile);
    saveDialog.setDefaultSuffix(QStringLiteral("png"));
    saveDialog.setOption(QFileDialog::DontConfirmOverwrite, true);
    saveDialog.selectFile(sourceInfo.completeBaseName() + QStringLiteral(".png"));
    if (saveDialog.exec() != QDialog::Accepted || saveDialog.selectedFiles().isEmpty())
    {
      return;
    }
    chosenOutputPath = saveDialog.selectedFiles().first();
  }
  QString outputPath = QDir::cleanPath(QFileInfo(chosenOutputPath.trimmed()).absoluteFilePath());
  if (!outputPath.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive))
  {
    outputPath += QStringLiteral(".png");
  }
  if (QFileInfo::exists(outputPath))
  {
    bool overwrite = false;
    if (pcdToPngOverwriteConfirmer_)
    {
      overwrite = pcdToPngOverwriteConfirmer_(outputPath);
    }
    else
    {
      overwrite = QMessageBox::question(
                     this, QStringLiteral("pcd转png"),
                     QStringLiteral("目标 PNG 已存在，是否覆盖？\n%1")
                         .arg(QDir::toNativeSeparators(outputPath)),
                     QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
    }
    if (!overwrite)
    {
      status(QStringLiteral("已取消 pcd转png（保留已有 PNG）"));
      return;
    }
  }
  if (!QFileInfo(outputPath).absoluteDir().exists())
  {
    status(QStringLiteral("pcd转png 失败：输出目录不存在：%1")
               .arg(QDir::toNativeSeparators(QFileInfo(outputPath).absolutePath())));
    return;
  }

  // 与本地 PCD 导入使用同一份配置解析：仅把持久化的显示变换应用到转换副本，
  // 不改变源 PCD，也不依赖当前是否已打开地图/是否已经导入这份点云。
  QString yamlPath;
  const QByteArray yaml = readLocalPointCloudTransformYaml(sourcePath, &yamlPath);
  const std::optional<PointCloudTransformHint> resolvedHint =
      resolvePointCloudTransformHint(yaml, yamlPath, sourceInfo.fileName());
  const PointCloudTransformHint transformHint =
      resolvedHint.has_value() ? *resolvedHint : PointCloudTransformHint{};

  if (pcdToPngLoader_ == nullptr)
  {
    pcdToPngLoader_ = new ant_ui::view::PointCloudWorker(this);
  }
  // 保存的是点击转换时的实际画布配色（含设置页的本机主题覆盖），不是写死的
  // 白底/白点；后台转换期间切主题也不改变这次任务已经捕获的颜色。
  QColor backgroundColor(Qt::white);
  QColor pointColor = ant_ui::view::defaultPointCloudColor();
  if (auto* glView = dynamic_cast<ant_ui::view::GlMapView*>(mapView()))
  {
    if (glView->canvasBackground().isValid())
    {
      backgroundColor = glView->canvasBackground();
    }
    const ant_ui::view::PointCloudDisplayColors colors =
        glView->pointCloudDisplayColors();
    if (colors.image.isValid())
    {
      pointColor = colors.image;
    }
  }
  pcdToPngJobToken_ = ++pcdToPngTokenSeq_;
  pcdToPngSourcePath_ = sourcePath;
  pcdToPngOutputPath_ = outputPath;
  pcdToPngBackgroundColor_ = backgroundColor;
  pcdToPngPointColor_ = pointColor;
  if (pcdToPngAction_ != nullptr)
  {
    pcdToPngAction_->setEnabled(false);
  }
  status(QStringLiteral("正在把 %1 转换为 PNG…").arg(sourceInfo.fileName()));

  const quint64 token = pcdToPngJobToken_;
  QPointer<JsonEditorPage> guard(this);
  // maxPoints=0：转换使用完整 PCD，不按 20 万点上限做体素降采样。
  pcdToPngLoader_->loadFile(
      sourcePath, QStringLiteral("pcd"),
      [guard, token, transformHint, sourceName = sourceInfo.fileName()](
          bool ok, const ant_ui::view::PointCloudLoadResult& loaded) {
        JsonEditorPage* page = guard.data();
        if (page == nullptr || page->pcdToPngJobToken_ != token)
        {
          return;
        }
        if (!ok)
        {
          page->finishPcdToPngConversion(
              false, loaded.error.isEmpty() ? QStringLiteral("PCD 读取失败") : loaded.error);
          return;
        }

        ant_ui::view::PointCloud cloud = loaded.cloud;
        if (transformHint.hasTransform)
        {
          cloud = ant_ui::view::applyPointCloudDisplayTransform(cloud, transformHint.transform);
        }
        if (cloud.isEmpty())
        {
          page->finishPcdToPngConversion(false, QStringLiteral("PCD 没有有效点"));
          return;
        }

        ant_ui::view::PointCloudGridOptions options =
            ant_ui::view::pointCloudPngConversionGridOptions();
        auto* worker = new ant_ui::view::PointCloudGridExportWorker(
            std::move(cloud), options, sourceName, page);
        page->pcdToPngGridWorker_ = worker;
        QObject::connect(
            worker, &ant_ui::view::PointCloudGridExportWorker::exportFinished, page,
            [guard, worker, token](bool converted, const QString& error) {
              JsonEditorPage* current = guard.data();
              if (current == nullptr || current->pcdToPngGridWorker_ != worker ||
                  current->pcdToPngJobToken_ != token)
              {
                return;
              }
              current->finishPcdToPngConversion(converted, error);
            });
        worker->start();
      },
      0);
}

void JsonEditorPage::finishPcdToPngConversion(bool ok, const QString& error)
{
  ant_ui::view::PointCloudGridExportWorker* worker = pcdToPngGridWorker_;
  const QString outputPath = pcdToPngOutputPath_;
  const QString sourcePath = pcdToPngSourcePath_;
  QString failure = error;
  bool saved = false;
  ant_ui::view::PointCloudGridSummary summary;
  if (worker != nullptr)
  {
    worker->wait();
    const ant_ui::view::PointCloudGridResult result = worker->result();
    pcdToPngGridWorker_ = nullptr;
    worker->deleteLater();
    if (ok)
    {
      const QRectF worldRect = ant_ui::view::pointCloudGridWorldRect(result.summary);
      const QImage styled = ant_ui::view::stylePointCloudPointImage(
          result.image, pcdToPngBackgroundColor_, pcdToPngPointColor_);
      if (styled.isNull())
      {
        failure = QStringLiteral("内存不足：无法按当前画布颜色生成 PNG");
      }
      else
      {
        QString saveError;
        saved = ant_ui::view::savePointCloudPngWithWorldRect(
            styled, worldRect, pcdToPngBackgroundColor_, pcdToPngPointColor_, outputPath,
            &saveError);
        if (saved)
        {
          summary = result.summary;
        }
        else
        {
          failure = saveError;
        }
      }
    }
    else if (failure.isEmpty())
    {
      failure = QStringLiteral("点云栅格转换失败");
    }
  }
  if (!saved && failure.isEmpty())
  {
    failure = QStringLiteral("点云转换失败");
  }

  resetPcdToPngJob();
  const QString displayOutput = QDir::toNativeSeparators(outputPath);
  if (!saved)
  {
    status(QStringLiteral("pcd转png 失败：%1").arg(failure));
    logPointCloudFrame(QStringLiteral("pcd转png 失败：%1（源：%2）")
                           .arg(failure, QDir::toNativeSeparators(sourcePath)),
                       QStringLiteral("pcd转png"));
    return;
  }

  status(QStringLiteral("pcd转png 完成：%1 · %2 × %3 px · %4 m/px · 保留点 %5")
             .arg(displayOutput)
             .arg(summary.widthPx)
             .arg(summary.heightPx)
             .arg(QString::number(summary.resolution, 'g', 6))
             .arg(static_cast<qulonglong>(summary.projectedPoints)));
  logPointCloudFrame(QStringLiteral("pcd转png 完成：%1 ← %2（%3 × %4 px，%5 m/px）")
                         .arg(displayOutput, QDir::toNativeSeparators(sourcePath))
                         .arg(summary.widthPx)
                         .arg(summary.heightPx)
                         .arg(QString::number(summary.resolution, 'g', 6)),
                     QStringLiteral("pcd转png"));
}

void JsonEditorPage::exportCanvasImage()
{
  view::IMapView* target = mapView();
  if (target == nullptr)
  {
    status(QStringLiteral("画布尚未就绪，无法导出点云"));
    return;
  }
  if (viewportExportJob_ != nullptr)
  {
    status(QStringLiteral("正在导出点云，请等待完成或取消"));
    return;
  }

  // 点击时先冻结范围、相机和目标像素：文件对话框期间/之后改缩放、平移、
  // 旋转或窗口尺寸都不影响这次导出。俯视按 1 m = 80 px；透视保留当前投影。
  view::PointCloudExportSpec spec;
  QString captureError;
  if (!target->capturePointCloudExport(&spec, &captureError))
  {
    QMessageBox::warning(
        this, QStringLiteral("导出点云"),
        captureError.isEmpty() ? QStringLiteral("当前画布范围无效，无法导出点云")
                               : captureError);
    return;
  }

  const QSize outputSize = spec.outputSize;
  const QString defaultName =
      pointCloudExportFileName(QDateTime::currentDateTime());
  const QString initialPath =
      QDir(JsonEditorPage::pointCloudExportDirectory()).filePath(defaultName);
  QString path = QFileDialog::getSaveFileName(
      this, QStringLiteral("导出点云"), initialPath,
      QStringLiteral("PNG 图片 (*.png)"));
  if (path.isEmpty())
  {
    return;  // 用户取消
  }
  const QString selectedDirectory = QFileInfo(path).absolutePath();
  if (QDir(selectedDirectory).exists())
  {
    // 记住用户选择的目录；自定义文件名不沿用，下次仍生成新的时间默认名。
    QSettings().setValue(kPointCloudExportDirectoryKey, selectedDirectory);
  }
  if (!path.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive))
  {
    path += QStringLiteral(".png");
  }

  if (exportCanvasAction_ != nullptr)
  {
    exportCanvasAction_->setEnabled(false);
  }
  const QString scopeSummary =
      spec.standardMeters
          ? QStringLiteral("%1×%2 m → %3×%4 px")
                .arg(spec.rangeMeters.width(), 0, 'f', 2)
                .arg(spec.rangeMeters.height(), 0, 'f', 2)
                .arg(outputSize.width())
                .arg(outputSize.height())
          : QStringLiteral("%1×%2 px（透视投影）")
                .arg(outputSize.width())
                .arg(outputSize.height());
  status(QStringLiteral("正在导出点云：%1…").arg(scopeSummary));

  auto* progress = new ui::PointCloudTransferProgressDialog(QStringLiteral("导出点云"), this);
  progress->setStage(QStringLiteral("正在准备导出点云…"));
  progress->setDetail(QDir::toNativeSeparators(path));
  progress->setIndeterminate();
  progress->setCancelable(true);
  progress->show();

  auto* job =
      new view::ViewportImageExportJob(target, spec, path, this);
  viewportExportJob_ = job;

  connect(progress, &ui::PointCloudTransferProgressDialog::cancelRequested, job,
          &view::ViewportImageExportJob::cancel);
  connect(job, &view::ViewportImageExportJob::progressChanged, this,
          [this, job, progress, path](int completed, int total, const QString& stage) {
            if (viewportExportJob_ != job)
            {
              return;
            }
            progress->setStage(stage.isEmpty() ? QStringLiteral("正在导出点云…") : stage);
            progress->setProgress(completed, total);
            progress->setDetail(QDir::toNativeSeparators(path));
          });
  connect(job, &view::ViewportImageExportJob::writingStarted, this,
          [this, job, progress]() {
            if (viewportExportJob_ != job)
            {
              return;
            }
            // PNG 编码写入是原子提交，无法安全中断；写盘阶段不再提供取消。
            progress->setCancelable(false);
            progress->setStage(QStringLiteral("正在写入 PNG…"));
          });
  connect(job, &view::ViewportImageExportJob::finished, this,
          [this, job, progress, scopeSummary](
              bool ok, bool canceled, const QString& finishedPath,
              const QString& error) {
            if (viewportExportJob_ != job)
            {
              return;
            }
            viewportExportJob_ = nullptr;
            if (exportCanvasAction_ != nullptr)
            {
              exportCanvasAction_->setEnabled(true);
            }
            progress->hide();
            progress->deleteLater();
            job->deleteLater();

            if (canceled)
            {
              emit statusBarNotice(QStringLiteral("已取消导出点云"));
              return;
            }
            if (!ok)
            {
              const QString message =
                  error.isEmpty() ? QStringLiteral("导出点云失败") : error;
              QMessageBox::warning(this, QStringLiteral("导出失败"), message);
              status(QStringLiteral("导出点云失败：%1").arg(message));
              return;
            }

            const QString nativePath = QDir::toNativeSeparators(finishedPath);
            const QString message =
                QStringLiteral("已导出点云：%1 → %2").arg(scopeSummary, nativePath);
            status(message);
          });
  job->start();
}
int JsonEditorPage::registerPointCloudDirectorySources(const QString& directory,
                                                      QStringList* skippedFiles)
{
  QDir dir(directory);
  if (!dir.exists())
  {
    return -1;
  }
  if (pointCloudImageImportPngOnly())
  {
    return 0;  // 格式=1 不接受 PCD/PLY 目录点云
  }
  // 大小写不敏感 + 按文件名排序：同批文件在 Windows/Linux 上顺序一致。
  const QFileInfoList files = dir.entryInfoList(
      QStringList{QStringLiteral("*.pcd"), QStringLiteral("*.ply"), QStringLiteral("*.PCD"),
                  QStringLiteral("*.PLY")},
      QDir::Files, QDir::Name | QDir::IgnoreCase);
  // 一次读同目录的 map_transforms.yaml（不逐文件重复读盘）。
  const QString yamlPath = dir.filePath(QStringLiteral("map_transforms.yaml"));
  QByteArray yaml;
  QFile yamlFile(yamlPath);
  if (yamlFile.open(QIODevice::ReadOnly))
  {
    yaml = yamlFile.readAll();
  }

  pointCloudDirectoryPath_ = dir.absolutePath();
  pointCloudDirectorySources_.clear();
  int skipped = 0;
  for (const QFileInfo& info : files)
  {
    const std::optional<PointCloudTransformHint> hint =
        resolvePointCloudTransformHint(yaml, yamlPath, info.fileName());
    if (!hint.has_value() || !hint->hasFloor)
    {
      ++skipped;
      qInfo().noquote() << QStringLiteral("点云目录：跳过（无 map_transforms.yaml 条目）%1")
                               .arg(info.fileName());
      if (skippedFiles != nullptr)
      {
        skippedFiles->append(info.fileName());
      }
      continue;
    }
    if (pointCloudDirectorySources_.contains(hint->floor))
    {
      ++skipped;  // 同一楼层多个文件：保留排序后的第一个
      qInfo().noquote() << QStringLiteral("点云目录：跳过（F%1 已有文件）%2")
                               .arg(hint->floor)
                               .arg(info.fileName());
      if (skippedFiles != nullptr)
      {
        skippedFiles->append(info.fileName());
      }
      continue;
    }
    PointCloudDirectorySource source;
    source.path = info.absoluteFilePath();
    source.floor = hint->floor;
    source.transform = hint->transform;
    source.hasTransform = hint->hasTransform;
    source.transformSource = hint->source;
    pointCloudDirectorySources_.insert(source.floor, source);
  }
  if (skipped > 0)
  {
    qInfo().noquote() << QStringLiteral("点云目录 %1：登记 %2 层，跳过 %3 个文件")
                             .arg(pointCloudDirectoryPath_)
                             .arg(pointCloudDirectorySources_.size())
                             .arg(skipped);
  }
  return pointCloudDirectorySources_.size();
}

void JsonEditorPage::importPointCloudDirectoryFrom(const QString& directory)
{
  if (pointCloudImageImportPngOnly())
  {
    status(QStringLiteral(
        "点云图导入格式=1：只能导入 pcd转png 生成的 PNG 图片，已跳过目录点云导入"));
    return;
  }
  pointCloudDirectoryLoaded_.clear();
  pointCloudDirectoryLru_.clear();
  pointCloudDirectoryLoadFloor_ = -1;
  const int registered = registerPointCloudDirectorySources(directory, nullptr);
  if (registered < 0)
  {
    status(QStringLiteral("点云目录不存在：%1").arg(QDir::toNativeSeparators(directory)));
    return;
  }
  if (registered == 0)
  {
    status(QStringLiteral("目录内没有能按 map_transforms.yaml 归层的点云：%1")
               .arg(QDir::toNativeSeparators(directory)));
    return;
  }
  // 只加载当前楼层；其它楼层登记，切层时再读（需求 16 的核心）。
  const int floor = currentFloor();
  QString message = QStringLiteral("点云目录：登记 %1 个楼层").arg(registered);
  if (pointCloudDirectorySources_.contains(floor))
  {
    message += QStringLiteral("；正在加载 F%1").arg(floor);
    loadPointCloudDirectoryFloor(floor);
  }
  else
  {
    message += QStringLiteral("；当前楼层 F%1 没有对应文件，切到其它楼层时加载").arg(floor);
  }
  status(message);
}

void JsonEditorPage::registerPointCloudSiblings(const QString& importedPath)
{
  const QFileInfo info(importedPath);
  if (!info.exists())
  {
    return;
  }
  QStringList skippedFiles;
  const int registered =
      registerPointCloudDirectorySources(info.absolutePath(), &skippedFiles);
  if (registered <= 0)
  {
    // 同目录没有可归层的其它文件：保持单文件导入的原体验，不打扰用户。
    return;
  }
  // 刚导入的数据已经显示在当前楼层：标成已加载，避免切回本层时被同名文件覆盖。
  pointCloudDirectoryLoaded_.insert(currentFloor());
  touchPointCloudDirectoryFloor(currentFloor());
  QString message = QStringLiteral(" · 同目录另登记 %1 个楼层点云").arg(registered);
  if (!skippedFiles.isEmpty())
  {
    message += QStringLiteral("（跳过 %1 个无配置/重复文件）").arg(skippedFiles.size());
  }
  message += QStringLiteral("，切楼层时按需加载");
  status(message);
}
JsonEditorPage::PointCloudTransformHint JsonEditorPage::directoryHint(
    const PointCloudDirectorySource& source) const
{
  PointCloudTransformHint hint;
  hint.matched = true;
  hint.hasTransform = source.hasTransform;
  hint.transform = source.transform;
  hint.hasFloor = true;
  hint.floor = source.floor;
  hint.source = source.transformSource;
  return hint;
}

void JsonEditorPage::loadPointCloudDirectoryFloor(int floor)
{
  const auto it = pointCloudDirectorySources_.constFind(floor);
  if (it == pointCloudDirectorySources_.constEnd())
  {
    return;
  }
  if (pointCloudDirectoryLoaded_.contains(floor))
  {
    touchPointCloudDirectoryFloor(floor);
    return;
  }
  // 单 worker 串行：正在加载别的楼层时先返回，回调结束时会补加载当前楼层。
  if (pointCloudDirectoryLoadFloor_ >= 0)
  {
    return;
  }
  pointCloudDirectoryLoadFloor_ = floor;
  const PointCloudDirectorySource source = *it;
  const QString fileName = QFileInfo(source.path).fileName();
  QPointer<JsonEditorPage> guard(this);
  importPointCloudFileAsyncInternal(
      source.path,
      [guard, floor, fileName, source](bool ok, const QString& error) {
        JsonEditorPage* page = guard.data();
        if (page == nullptr)
        {
          return;
        }
        page->pointCloudDirectoryLoadFloor_ = -1;
        if (!ok)
        {
          page->status(QStringLiteral("点云目录：%1 加载失败：%2").arg(fileName, error));
          return;
        }
        page->pointCloudDirectoryLoaded_.insert(floor);
        page->touchPointCloudDirectoryFloor(floor);
        // 每层首次显示时生成栅格图（与手动导入一致）。
        page->schedulePointCloudImage(floor, false, fileName);
        page->enforcePointCloudDirectoryCache();
        // 上一次加载结束：补加载用户当前所在的楼层（可能已切走）。
        page->loadPointCloudDirectoryFloor(page->currentFloor());
      },
      true, std::optional<PointCloudTransformHint>(directoryHint(source)));
}

void JsonEditorPage::touchPointCloudDirectoryFloor(int floor)
{
  pointCloudDirectoryLru_.removeAll(floor);
  pointCloudDirectoryLru_.append(floor);
}

void JsonEditorPage::enforcePointCloudDirectoryCache()
{
  const int limit = view::ConfigStore::intValue(
      QStringLiteral("pointcloud_batch_cache_floors"), 2, 1, 8);
  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  // 超出常驻层数：淘汰最久未用、且不是当前正在看的楼层。
  while (pointCloudDirectoryLoaded_.size() > limit && !pointCloudDirectoryLru_.isEmpty())
  {
    const int victim = pointCloudDirectoryLru_.first();
    if (victim == currentFloor())
    {
      break;
    }
    pointCloudDirectoryLru_.removeFirst();
    pointCloudDirectoryLoaded_.remove(victim);
    if (canvas != nullptr)
    {
      // 点云、该层栅格图一起清，避免只清 Map 留下图片。
      canvas->clearImportedPointCloud(victim);
      canvas->clearImportedPointCloudImage(victim);
    }
    // 该层在途的出图结果作废（token 变了就丢弃）。
    pointCloudImageTokens_.insert(victim, ++pointCloudImageTokenSeq_);
    qInfo().noquote() << QStringLiteral("点云目录：淘汰最久未用楼层 F%1（常驻上限 %2）")
                             .arg(victim)
                             .arg(limit);
  }
}
bool JsonEditorPage::importPointCloudFileInternal(
    const QString& localPath, QString* error, bool selectImportedSource,
    const std::optional<PointCloudTransformHint>& hint)
{
  const QFileInfo info(localPath);
  if (localPath.trimmed().isEmpty() || !info.isFile())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("点云文件不存在：%1").arg(localPath);
    }
    return false;
  }

  // 点云图导入格式=1：只接受 pcd转png 生成的 PNG（内嵌坐标+配色），
  // 拒绝 PCD/PLY、坐标 JSON、其他图片格式和其余 PNG；并且忽略同名 JSON，
  // 只使用 PNG 自带的元数据定位。
  if (pointCloudImageImportPngOnly())
  {
    const QString rejection = pointCloudPngOnlyRejection(localPath, info.fileName());
    if (!rejection.isEmpty())
    {
      if (error != nullptr)
      {
        *error = rejection;
      }
      return false;
    }
    return importPngPointCloudFiles(localPath, QString(), selectImportedSource, error);
  }

  // 光栅图片 + 坐标 JSON：图片直接作为当前楼层的点云图（不再进 PCD/PLY 解析器）。
  const QString suffix = info.suffix().toLower();
  if (ant_ui::view::isPointCloudRasterImageSuffix(suffix) ||
      suffix == QStringLiteral("json"))
  {
    return importPngPointCloudFiles(
        ant_ui::view::isPointCloudRasterImageSuffix(suffix) ? localPath : QString(),
        suffix == QStringLiteral("json") ? localPath : QString(), selectImportedSource,
        error);
  }

  view::PointCloudLoadResult loaded = view::loadPointCloudFile(localPath);
  if (!loaded.ok)
  {
    if (error != nullptr)
    {
      *error = loaded.error;
    }
    return false;
  }
  if (loaded.cloud.isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("点云文件没有有效点：%1").arg(info.fileName());
    }
    return false;
  }

  // 本机导入：每次都在 PCD 同目录重新读 map_transforms.yaml；车体导入已在上层
  // 从车体读好（hint 有值），不能再落到本机缓存目录找配置。
  std::optional<PointCloudTransformHint> resolvedHint = hint;
  if (!resolvedHint.has_value())
  {
    QString yamlPath;
    const QByteArray yaml = readLocalPointCloudTransformYaml(localPath, &yamlPath);
    resolvedHint = resolvePointCloudTransformHint(yaml, yamlPath, info.fileName());
  }
  const PointCloudTransformHint effectiveHint =
      resolvedHint.has_value() ? *resolvedHint : PointCloudTransformHint{};
  return applyPointCloudLoad(loaded, info.fileName(), currentFloor(), error,
                             selectImportedSource, &effectiveHint);
}

namespace
{
struct BatchPngInput
{
  QString pngPath;
  QString jsonPath;
};

QString pngBatchPathKey(const QString& path)
{
  const QFileInfo info(path);
  const QString canonical = info.canonicalFilePath();
  return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical)
      .toCaseFolded();
}

/** @brief 只选 JSON 时，找它引用的同目录图片（`image` 字段优先，其次同名图片）。 */
bool resolvePngPathForSelectedJson(const QString& jsonPath, QString* pngPath, QString* error)
{
  QByteArray jsonBytes;
  if (!readFileBytes(jsonPath, &jsonBytes, error))
  {
    return false;
  }
  const QFileInfo jsonInfo(jsonPath);
  QString imageName = pngImageNameFromJson(jsonBytes, jsonPath, error);
  if (error != nullptr && !error->isEmpty())
  {
    return false;
  }
  if (imageName.isEmpty())
  {
    const QString stem = jsonInfo.completeBaseName();
    for (const QString& suffix : ant_ui::view::pointCloudRasterImageSuffixes())
    {
      const QString candidate = stem + QLatin1Char('.') + suffix;
      if (QFileInfo::exists(jsonInfo.dir().filePath(candidate)))
      {
        imageName = candidate;
        break;
      }
    }
    if (imageName.isEmpty())
    {
      imageName = stem + QStringLiteral(".png");
    }
  }
  const QString found = jsonInfo.dir().filePath(imageName);
  if (!QFileInfo(found).isFile())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("找不到 JSON 对应的图片：%1").arg(found);
    }
    return false;
  }
  if (pngPath != nullptr)
  {
    *pngPath = found;
  }
  return true;
}

/**
 * @brief 给批量中的一张图片确定坐标来源：显式 JSON > PNG 内嵌坐标 > 同名 JSON。
 *
 * 与单图入口的优先级一致。只返回待解析输入，不改画布；真正解码由调用方统一在
 * 所有文件校验完成前完成。
 */
bool resolvePngBatchInput(const BatchPngInput& input, QByteArray* jsonBytes,
                          QString* jsonSource, QString* error)
{
  jsonBytes->clear();
  jsonSource->clear();
  if (!input.jsonPath.isEmpty())
  {
    if (!readFileBytes(input.jsonPath, jsonBytes, error))
    {
      return false;
    }
    *jsonSource = input.jsonPath;
    return true;
  }

  QString embeddedText;
  QImageReader probe(input.pngPath);
  probe.setDecideFormatFromContent(true);
  if (probe.canRead())
  {
    embeddedText = probe.text(QStringLiteral("ant_ui.world_rect_m"));
  }
  const QString sidecar = pngSidecarPath(input.pngPath);
  if (embeddedText.trimmed().isEmpty() && QFileInfo::exists(sidecar))
  {
    if (!readFileBytes(sidecar, jsonBytes, error))
    {
      return false;
    }
    *jsonSource = sidecar;
  }
  return true;
}
}  // namespace

bool JsonEditorPage::importPngPointCloudSelectionBatch(
    const QStringList& imageOrJsonPaths, bool selectImportedSource, QStringList* errors)
{
  QHash<QString, BatchPngInput> inputsByKey;
  QStringList keyOrder;
  QSet<QString> ambiguousKeys;
  QStringList localErrors;
  const auto addError = [&localErrors](const QString& text) {
    if (!text.isEmpty() && !localErrors.contains(text))
    {
      localErrors.append(text);
    }
  };

  const bool pngOnly = pointCloudImageImportPngOnly();
  for (const QString& rawPath : imageOrJsonPaths)
  {
    const QString path = rawPath.trimmed();
    if (path.isEmpty())
    {
      continue;
    }
    const QFileInfo info(path);
    const QString suffix = info.suffix().toLower();
    if (pngOnly && info.isFile())
    {
      // 格式=1：只允许 pcd转png 生成的 PNG；JSON/JPEG/PCD 及其他 PNG 都整批拒绝。
      const QString rejection = pointCloudPngOnlyRejection(path);
      if (!rejection.isEmpty())
      {
        addError(rejection);
        continue;
      }
    }
    if (suffix == QStringLiteral("json"))
    {
      if (!info.isFile())
      {
        addError(QStringLiteral("点云图坐标 JSON 不存在：%1").arg(path));
        continue;
      }
      QString pngPath;
      QString error;
      if (!resolvePngPathForSelectedJson(info.absoluteFilePath(), &pngPath, &error))
      {
        addError(QStringLiteral("%1：%2").arg(info.fileName(), error));
        continue;
      }
      const QString key = pngBatchPathKey(pngPath);
      if (!inputsByKey.contains(key))
      {
        keyOrder.append(key);
        inputsByKey.insert(key, BatchPngInput{pngPath, info.absoluteFilePath()});
        continue;
      }
      BatchPngInput& input = inputsByKey[key];
      if (input.jsonPath.isEmpty())
      {
        input.jsonPath = info.absoluteFilePath();  // 图片先出现、JSON 后出现
      }
      else if (QFileInfo(input.jsonPath).canonicalFilePath().compare(
                   info.canonicalFilePath(), Qt::CaseInsensitive) != 0)
      {
        ambiguousKeys.insert(key);
        addError(QStringLiteral("图片 %1 同时匹配多个不同的坐标 JSON（%2 / %3），无法确定使用哪一个")
                     .arg(QFileInfo(pngPath).fileName(), QFileInfo(input.jsonPath).fileName(),
                          info.fileName()));
      }
      continue;
    }

    if (!ant_ui::view::isPointCloudRasterImageSuffix(suffix))
    {
      addError(QStringLiteral("批量图片导入不接受该文件类型：%1").arg(info.fileName()));
      continue;
    }
    if (!info.isFile())
    {
      addError(QStringLiteral("点云图图片不存在：%1").arg(path));
      continue;
    }
    const QString absolute = info.absoluteFilePath();
    const QString key = pngBatchPathKey(absolute);
    if (!inputsByKey.contains(key))
    {
      keyOrder.append(key);
      inputsByKey.insert(key, BatchPngInput{absolute, QString()});
    }
  }

  if (keyOrder.isEmpty() && localErrors.isEmpty())
  {
    localErrors.append(QStringLiteral("没有可导入的点云图图片或坐标 JSON"));
  }

  struct LoadedPng
  {
    PngPointCloudData data;
  };
  QVector<LoadedPng> loaded;
  loaded.reserve(keyOrder.size());
  if (localErrors.isEmpty())
  {
    for (const QString& key : keyOrder)
    {
      if (ambiguousKeys.contains(key))
      {
        continue;
      }
      const BatchPngInput& input = inputsByKey.value(key);
      QByteArray jsonBytes;
      QString jsonSource;
      QString error;
      if (!resolvePngBatchInput(input, &jsonBytes, &jsonSource, &error))
      {
        localErrors.append(QStringLiteral("%1：%2")
                               .arg(QFileInfo(input.pngPath).fileName(), error));
        continue;
      }
      LoadedPng item;
      if (!loadPngPointCloudData(input.pngPath, QFileInfo(input.pngPath).fileName(),
                                 jsonBytes, jsonSource, &item.data, &error))
      {
        localErrors.append(QStringLiteral("%1：%2")
                               .arg(QFileInfo(input.pngPath).fileName(), error));
        continue;
      }
      loaded.append(std::move(item));
    }
  }

  // 图片是一整批替换当前楼层导入内容：任一张失败都不先清掉旧图层。
  if (!localErrors.isEmpty() || static_cast<int>(loaded.size()) != keyOrder.size())
  {
    if (errors != nullptr)
    {
      errors->append(localErrors);
    }
    return false;
  }

  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  if (canvas == nullptr)
  {
    if (errors != nullptr)
    {
      errors->append(QStringLiteral("画布尚未就绪，点云图没有显示出来"));
    }
    return false;
  }

  const int floor = currentFloor();
  QVector<ant_ui::view::MapImageLayer> layers;
  layers.reserve(loaded.size());
  QRectF unionRect;
  QStringList sourceLabels;
  qint64 visiblePixels = 0;
  for (LoadedPng& item : loaded)
  {
    ant_ui::view::MapImageLayer layer;
    layer.id = ant_ui::view::nextMapImageLayerId();
    layer.revision = 0;
    layer.image = item.data.image;
    layer.worldRect = item.data.worldRect;
    layer.userModified = false;
    layer.sourceLabel = item.data.sourceLabel;
    layers.append(layer);
    unionRect = unionRect.isNull() ? item.data.worldRect
                                   : unionRect.united(item.data.worldRect);
    sourceLabels.append(item.data.sourceLabel);
    visiblePixels += item.data.visiblePixels;

    const QString metadata =
        item.data.metadataSource.isEmpty() ? QStringLiteral("坐标 JSON")
                                          : item.data.metadataSource;
    logPointCloudFrame(
        QStringLiteral("已导入点云图：%1 · %2 × %3 px · %4 m/px · %5 · "
                       "世界矩形 (%6, %7, %8, %9) · 来源 %10")
            .arg(item.data.sourceLabel)
            .arg(item.data.image.width())
            .arg(item.data.image.height())
            .arg(QString::number(item.data.resolution, 'g', 6))
            .arg(pointCloudFloorLabel(floor))
            .arg(QString::number(item.data.worldRect.x(), 'f', 3))
            .arg(QString::number(item.data.worldRect.y(), 'f', 3))
            .arg(QString::number(item.data.worldRect.width(), 'f', 3))
            .arg(QString::number(item.data.worldRect.height(), 'f', 3))
            .arg(metadata),
        QStringLiteral("导入点云图"));
  }

  // 显式导入是一批新内容：当前楼层的旧导入点云与旧导入图一起替换。
  canvas->clearImportedPointCloud(floor);
  canvas->setImportedPointCloudImages(floor, layers);

  if (selectImportedSource && pointCloudCombo_ != nullptr)
  {
    const int importedIndex = pointCloudCombo_->findData(QStringLiteral("imported"));
    if (importedIndex >= 0 && pointCloudCombo_->currentIndex() != importedIndex)
    {
      pointCloudCombo_->setCurrentIndex(importedIndex);
    }
    else
    {
      applyPointCloudMode();
    }
  }
  else
  {
    applyPointCloudMode();
  }

  refreshPointCloudFrameStatus(false);
  updateEraserActionState();
  if (mapView() != nullptr && unionRect.isValid())
  {
    mapView()->focusOnRegion(unionRect.left(), unionRect.top(), unionRect.right(),
                             unionRect.bottom());
  }

  QString statusText =
      QStringLiteral("已导入 %1 张点云图：%2 · %3 · 点 %4 像素")
          .arg(loaded.size())
          .arg(sourceLabels.join(QStringLiteral("、")))
          .arg(pointCloudFloorLabel(floor))
          .arg(static_cast<qlonglong>(visiblePixels));
  status(statusText);
  return true;
}

bool JsonEditorPage::importPngPointCloudFiles(const QString& pngPath,
                                              const QString& jsonPath,
                                              bool selectImportedSource,
                                              QString* error)
{
  QString png = pngPath.trimmed();
  QString json = jsonPath.trimmed();
  QByteArray jsonBytes;
  QString jsonSource;

  if (png.isEmpty() && json.isEmpty())
  {
    if (error != nullptr) *error = QStringLiteral("未选择点云图图片或 JSON 文件");
    return false;
  }

  if (png.isEmpty())
  {
    // 只选了 JSON：用 image 字段找同目录图片；缺字段时按同名文件匹配常见图片后缀。
    if (!readFileBytes(json, &jsonBytes, error))
    {
      return false;
    }
    QString imageName = pngImageNameFromJson(jsonBytes, json, error);
    if (error != nullptr && !error->isEmpty())
    {
      return false;
    }
    if (imageName.isEmpty())
    {
      const QFileInfo jsonInfo(json);
      const QString stem = jsonInfo.completeBaseName();
      for (const QString& suffix : ant_ui::view::pointCloudRasterImageSuffixes())
      {
        const QString candidate = stem + QLatin1Char('.') + suffix;
        if (QFileInfo::exists(jsonInfo.dir().filePath(candidate)))
        {
          imageName = candidate;
          break;
        }
      }
      if (imageName.isEmpty())
      {
        imageName = stem + QStringLiteral(".png");
      }
    }
    png = QFileInfo(json).dir().filePath(imageName);
    if (!QFileInfo::exists(png))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("找不到 JSON 对应的图片：%1").arg(png);
      }
      return false;
    }
    jsonSource = json;
  }
  else
  {
    if (!QFileInfo(png).isFile())
    {
      if (error != nullptr) *error = QStringLiteral("点云图图片不存在：%1").arg(png);
      return false;
    }
    if (!json.isEmpty())
    {
      if (QFileInfo(png).completeBaseName().compare(
              QFileInfo(json).completeBaseName(), Qt::CaseInsensitive) != 0)
      {
        if (error != nullptr)
        {
          *error = QStringLiteral("图片与 JSON 文件名不一致：%1 / %2")
                       .arg(QFileInfo(png).fileName(), QFileInfo(json).fileName());
        }
        return false;
      }
      if (!readFileBytes(json, &jsonBytes, error))
      {
        return false;
      }
      jsonSource = json;
    }
    else
    {
      // 只选图片：自包含图片（例如 pcd转png 的输出）自带的世界坐标优先于
      // 自动发现的同名 JSON，避免被附近旧坐标文件带偏。普通 PNG+JSON 没有
      // 内嵌坐标，仍自动读取同名 JSON，保持原有定位行为。
      QString embeddedText;
      QImageReader probe(png);
      probe.setDecideFormatFromContent(true);
      if (probe.canRead())
      {
        embeddedText = probe.text(QStringLiteral("ant_ui.world_rect_m"));
      }
      const QString sidecar = pngSidecarPath(png);
      if (embeddedText.trimmed().isEmpty() && QFileInfo::exists(sidecar))
      {
        if (!readFileBytes(sidecar, &jsonBytes, error))
        {
          return false;
        }
        jsonSource = sidecar;
      }
    }
  }

  return importPngPointCloudData(png, jsonBytes, jsonSource, selectImportedSource, error);
}

bool JsonEditorPage::importPngPointCloudData(const QString& localPngPath,
                                             const QByteArray& jsonBytes,
                                             const QString& jsonSource,
                                             bool selectImportedSource,
                                             QString* error,
                                             const QString& sourcePngName,
                                             int targetFloor)
{
  PngPointCloudData data;
  if (!loadPngPointCloudData(localPngPath, sourcePngName, jsonBytes, jsonSource, &data,
                             error))
  {
    return false;
  }

  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  if (canvas == nullptr)
  {
    if (error != nullptr) *error = QStringLiteral("画布尚未就绪，点云图没有显示出来");
    return false;
  }

  const int floor = targetFloor >= 0 ? targetFloor : currentFloor();
  // 解析成功后才替换目标楼层，失败时保留原来的点云/点图。
  canvas->clearImportedPointCloud(floor);
  ant_ui::view::MapImageLayer layer;
  layer.id = ant_ui::view::nextMapImageLayerId();
  layer.revision = 0;
  layer.image = data.image;
  layer.worldRect = data.worldRect;
  layer.userModified = false;
  layer.sourceLabel = data.sourceLabel;
  canvas->setImportedPointCloudImage(floor, layer);

  if (selectImportedSource && pointCloudCombo_ != nullptr)
  {
    const int importedIndex = pointCloudCombo_->findData(QStringLiteral("imported"));
    if (importedIndex >= 0 && pointCloudCombo_->currentIndex() != importedIndex)
    {
      pointCloudCombo_->setCurrentIndex(importedIndex);
    }
    else
    {
      applyPointCloudMode();
    }
  }
  else
  {
    applyPointCloudMode();
  }

  refreshPointCloudFrameStatus(false);
  updateEraserActionState();

  // 导入后直接把相机对准图片范围；fitCurrentFloorWithPointCloud() 会走地图∪图片，
  // 但多楼层地图下可能被地图站点拉远，这里按用户刚导入的图片单独取景。
  if (auto* view = mapView())
  {
    view->focusOnRegion(data.worldRect.left(), data.worldRect.y(),
                        data.worldRect.left() + data.worldRect.width(),
                        data.worldRect.y() + data.worldRect.height());
  }

  QString frameWarning;
  if (workspace_ != nullptr && workspace_->hasDocument())
  {
    const QMap<int, view::XyBounds> floors = floorNodeBounds(workspace_->document());
    const view::FloorFrameMatch match = view::matchPointCloudFloor(
        boundsFromCorners(QPointF(data.worldRect.left(), data.worldRect.y()),
                          QPointF(data.worldRect.left() + data.worldRect.width(),
                                  data.worldRect.y() + data.worldRect.height())),
        floors, floor, kPointCloudFrameToleranceMeters);
    if (!match.hasCurrentFloor)
    {
      frameWarning = QStringLiteral("本层无站点，无法判定 PNG 与地图坐标系");
    }
    else if (!match.sameAsCurrent)
    {
      frameWarning = QStringLiteral("图像范围距本层 F%1 地图约 %2")
                         .arg(floor)
                         .arg(formatFrameMeters(match.currentGapMeters));
      if (match.bestIsOther)
      {
        frameWarning += QStringLiteral("，更接近 F%1").arg(match.bestFloorNumber);
      }
    }
  }

  const QString metadata =
      data.metadataSource.isEmpty() ? QStringLiteral("坐标 JSON") : data.metadataSource;
  QString statusText =
      QStringLiteral("已导入点云图：%1 · %2 × %3 px · %4 m/px · %5 · 点 %6 像素")
          .arg(data.sourceLabel)
          .arg(data.image.width())
          .arg(data.image.height())
          .arg(QString::number(data.resolution, 'g', 6))
          .arg(pointCloudFloorLabel(floor))
          .arg(static_cast<qlonglong>(data.visiblePixels));
  statusText += QStringLiteral(" · %1").arg(metadata);
  if (data.expectedOccupiedPixels >= 0 &&
      data.expectedOccupiedPixels != data.visiblePixels)
  {
    statusText += QStringLiteral(" ⚠ JSON occupied_pixels=%1 与可见像素 %2 不一致")
                      .arg(data.expectedOccupiedPixels)
                      .arg(data.visiblePixels);
  }
  if (!frameWarning.isEmpty())
  {
    statusText += QStringLiteral(" ⚠ ") + frameWarning;
  }
  status(statusText);

  logPointCloudFrame(
      QStringLiteral("已导入点云图：%1 · %2 × %3 px · %4 m/px · %5 · "
                     "世界矩形 (%6, %7, %8, %9) · 来源 %10")
          .arg(data.sourceLabel)
          .arg(data.image.width())
          .arg(data.image.height())
          .arg(QString::number(data.resolution, 'g', 6))
          .arg(pointCloudFloorLabel(floor))
          .arg(QString::number(data.worldRect.x(), 'f', 3))
          .arg(QString::number(data.worldRect.y(), 'f', 3))
          .arg(QString::number(data.worldRect.width(), 'f', 3))
          .arg(QString::number(data.worldRect.height(), 'f', 3))
          .arg(metadata),
      QStringLiteral("导入点云图"));
  return true;
}

std::optional<JsonEditorPage::PointCloudTransformHint>
JsonEditorPage::resolvePointCloudTransformHint(const QByteArray& yamlBytes,
                                               const QString& yamlSource,
                                               const QString& fileName) const
{
  if (yamlBytes.trimmed().isEmpty())
  {
    return std::nullopt;
  }

  PointCloudTransformHint hint;
  hint.source = yamlSource;
  QString parseError;
  const QList<PointCloudYamlEntry> entries = parsePointCloudTransformYaml(yamlBytes, &parseError);
  if (!parseError.isEmpty())
  {
    qWarning().noquote()
        << QStringLiteral("map_transforms.yaml 解析失败（%1）：%2").arg(yamlSource, parseError);
    hint.warning = QStringLiteral("配置解析失败，按原始坐标和当前楼层导入：%1").arg(parseError);
    return hint;  // 配置存在但不可用：保留来源，导入按原始坐标显示
  }

  const PointCloudYamlEntry* entry = findPointCloudTransformEntry(entries, fileName);
  if (entry == nullptr)
  {
    return hint;  // matched=false：配置里没有这一份点云
  }

  hint.matched = true;
  hint.hasTransform = entry->transform.enabled;
  hint.transform = entry->transform;
  hint.hasFloor = entry->hasFloor;
  hint.floor = entry->floor;
  hint.warning = entry->warnings.join(QStringLiteral("；"));
  return hint;
}

bool JsonEditorPage::applyPointCloudLoad(const view::PointCloudLoadResult& loaded,
                                         const QString& displayName, int floor, QString* error,
                                         bool selectImportedSource,
                                         const PointCloudTransformHint* hint)
{
  const PointCloudTransformHint effectiveHint =
      hint != nullptr ? *hint : PointCloudTransformHint{};
  const PointCloudTransformHint& transformHint = effectiveHint;

  if (!loaded.ok)
  {
    if (error != nullptr)
    {
      *error = loaded.error;
    }
    return false;
  }
  if (loaded.cloud.isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("点云文件没有有效点：%1").arg(displayName);
    }
    return false;
  }

  auto* canvas = editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  if (canvas == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("画布尚未就绪，点云没有显示出来");
    }
    return false;
  }

  const std::size_t points = loaded.cloud.size();
  const QString format = loaded.format;
  // 配置里的楼层优先：map_transforms.yaml 的一条 transform 同时说明了这份点云
  // 属于哪一层，避免"在 F1 导入 floor10.pcd"时把偏移后的点云记到错误的楼层。
  const int targetFloor = transformHint.hasFloor ? transformHint.floor : floor;

  // 需求 16：单层点数上限——批量导入多层时避免一次把内存读满。
  // 超上限按整步长抽稀显示副本（PCD 文件与图层变换都不改），并写告警与状态说明。
  view::PointCloud decimatedCloud;
  const view::PointCloud* displayCloud = &loaded.cloud;
  QString decimatedNote;
  const int pointLimit = view::ConfigStore::intValue(
      QStringLiteral("pointcloud_batch_points_per_floor_limit"), 6000000, 100000, 100000000);
  if (points > static_cast<std::size_t>(pointLimit))
  {
    const std::size_t limit = static_cast<std::size_t>(pointLimit);
    const std::size_t stride = (points + limit - 1) / limit;
    decimatedCloud.points.reserve(points / stride + 1);
    for (std::size_t index = 0; index < points; index += stride)
    {
      decimatedCloud.points.push_back(loaded.cloud.points[index]);
    }
    displayCloud = &decimatedCloud;
    decimatedNote = QStringLiteral(" · 超出单层上限已抽稀");
    qWarning().noquote()
        << QStringLiteral("点云 %1：%2 点超过单层上限 %3，按步长 %4 抽稀为 %5 点")
               .arg(displayName)
               .arg(static_cast<qulonglong>(points))
               .arg(pointLimit)
               .arg(static_cast<qulonglong>(stride))
               .arg(static_cast<qulonglong>(decimatedCloud.size()));
  }

  // 按楼层归属：切到别的楼层时这份点云不显示，但数据保留，切回来立即恢复。
  // 平移/旋转来自 map_transforms.yaml，只作用于内存里的显示副本。
  canvas->setImportedPointCloud(*displayCloud, targetFloor, transformHint.transform);

  // 用户主动从车体导入时，确保画布真的切到“导入”来源；
  // 但保留外部点云数据，之后可手动切到“同时”。
  // 连接车体后的自动加载不改来源（默认“自动”）：Auto 会显示这份导入数据，
  // 用户手动选的“外部/隐藏”也不应被自动流程覆盖。
  if (selectImportedSource && pointCloudCombo_ != nullptr)
  {
    const int importedIndex = pointCloudCombo_->findData(QStringLiteral("imported"));
    if (importedIndex >= 0 && pointCloudCombo_->currentIndex() != importedIndex)
    {
      pointCloudCombo_->setCurrentIndex(importedIndex);
    }
    else
    {
      applyPointCloudMode();
    }
  }

  // 坐标系提示：“同一楼层”不等于“同一坐标帧”。配置已给出偏移时不再报差异；
  // 没有配置/没命中时保留原有判定，提示差值。
  const QString frameWarning =
      transformHint.hasTransform ? QString() : pointCloudImportFrameWarning(targetFloor);
  refreshPointCloudFrameStatus(!frameWarning.isEmpty());

  const QString sourceLabel =
      transformHint.source.isEmpty() ? QStringLiteral("map_transforms.yaml") : transformHint.source;
  if (transformHint.hasTransform)
  {
    QString details =
        QStringLiteral("点云偏移：按 %1 应用平移 (%2, %3, %4) m")
            .arg(sourceLabel)
            .arg(QString::number(transformHint.transform.dx, 'f', 1),
                 QString::number(transformHint.transform.dy, 'f', 1),
                 QString::number(transformHint.transform.dz, 'f', 1));
    if (std::abs(transformHint.transform.yawRad) > 1e-6)
    {
      details += QStringLiteral("、旋转 %1°")
                     .arg(QString::number(transformHint.transform.yawRad * kRadiansToDegrees, 'f', 1));
    }
    details += QStringLiteral("（仅显示；PCD 文件与地图 JSON 均未修改）");
    logPointCloudFrame(details, QStringLiteral("点云偏移"));
  }
  else if (!transformHint.warning.isEmpty())
  {
    logPointCloudFrame(QStringLiteral("点云偏移：%1（%2），按原始坐标显示")
                           .arg(sourceLabel, transformHint.warning),
                       QStringLiteral("点云偏移"));
  }
  else if (transformHint.matched)
  {
    logPointCloudFrame(QStringLiteral("点云偏移：%1 命中但平移/旋转为 0，按原始坐标显示")
                           .arg(sourceLabel),
                       QStringLiteral("点云偏移"));
  }
  else if (!transformHint.source.isEmpty())
  {
    logPointCloudFrame(QStringLiteral("点云偏移：%1 中没有与 %2 匹配的 from，按原始坐标显示")
                           .arg(sourceLabel, displayName),
                       QStringLiteral("点云偏移"));
  }

  QString statusText = QStringLiteral("已导入点云：%1 点（%2 · F%3 楼）")
                           .arg(static_cast<qulonglong>(points))
                           .arg(format.isEmpty() ? QStringLiteral("未知格式") : format)
                           .arg(targetFloor);
  if (transformHint.hasFloor && targetFloor != floor)
  {
    statusText += QStringLiteral(" · 按配置归到 F%1").arg(targetFloor);
  }
  statusText += decimatedNote;
  if (transformHint.hasTransform)
  {
    statusText += QStringLiteral(" · 已应用 map_transforms.yaml 偏移（PCD 未修改）");
  }
  if (!transformHint.warning.isEmpty())
  {
    statusText += QStringLiteral(" ⚠ ") + transformHint.warning;
  }
  else if (!frameWarning.isEmpty())
  {
    statusText += QStringLiteral(" ⚠ ") + frameWarning;
  }
  // 导入点云后内部出图：不写文件，后台生成后贴到画布替换点云显示。
  if (schedulePointCloudImage(targetFloor, selectImportedSource, displayName))
  {
    statusText += QStringLiteral(" · 正在生成点云图…");
  }
  status(statusText);
  return true;
}

bool JsonEditorPage::schedulePointCloudImage(int floor, bool announce,
                                             const QString& sourceLabel)
{
  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  if (canvas == nullptr || !canvas->importedPointCloudAvailableForFloor(floor))
  {
    return false;
  }

  // 被擦除/移动/复制过的图层不自动重生成，避免覆盖用户编辑。
  if (canvas->importedPointCloudImagesUserModified(floor))
  {
    logPointCloudFrame(
        QStringLiteral("%1 点云图层已被编辑，保留当前图像（不按点云重新生成）")
            .arg(pointCloudFloorLabel(floor)),
        QStringLiteral("点云图"));
    return false;
  }

  const quint64 token = ++pointCloudImageTokenSeq_;
  pointCloudImageTokens_.insert(floor, token);
  pointCloudImageAnnounceByFloor_.insert(floor, announce);
  pointCloudImageSourceByFloor_.insert(floor, sourceLabel);
  if (!pointCloudImageQueue_.contains(floor))
  {
    pointCloudImageQueue_.append(floor);
  }
  if (pointCloudImageWorker_ == nullptr)
  {
    queueNextPointCloudImage();
  }
  return true;
}

void JsonEditorPage::startPointCloudImageWorker(int floor)
{
  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  if (canvas == nullptr)
  {
    pointCloudImageQueue_.clear();
    return;
  }

  ant_ui::view::PointCloud cloud;
  QString exportSource;
  if (!canvas->pointCloudForExport(floor, &cloud, &exportSource) || cloud.isEmpty())
  {
    logPointCloudFrame(
        QStringLiteral("%1 没有可生成图像的点云，跳过点云图生成")
            .arg(pointCloudFloorLabel(floor)),
        QStringLiteral("点云图"));
    queueNextPointCloudImage();
    return;
  }

  // 画布显示点图：固定 Z=0 地面，只保留 0.10–0.40 m 高度带内的点（需求 2）。
  ant_ui::view::PointCloudGridOptions options =
      ant_ui::view::pointCloudDisplayGridOptions();
  const double defaultResolution = options.resolution;
  options = ant_ui::view::fitPointCloudGridOptionsToExtent(cloud, options, 8192);
  if (options.resolution > defaultResolution + 1e-9)
  {
    logPointCloudFrame(
        QStringLiteral("%1 点云图分辨率自动调整为 %2 m/px（默认 %3 m/px，"
                       "避免图像尺寸超过上限）")
            .arg(pointCloudFloorLabel(floor),
                 QString::number(options.resolution, 'g', 6),
                 QString::number(defaultResolution, 'g', 6)),
        QStringLiteral("点云图"));
  }

  const bool announce = pointCloudImageAnnounceByFloor_.value(floor, true);
  const QString sourceLabel =
      pointCloudImageSourceByFloor_.value(floor, exportSource);
  const quint64 token = pointCloudImageTokens_.value(floor);
  pointCloudImageAnnounceByFloor_.remove(floor);
  pointCloudImageSourceByFloor_.remove(floor);

  auto* worker = new ant_ui::view::PointCloudGridExportWorker(
      std::move(cloud), options, QString(), this);
  pointCloudImageWorker_ = worker;
  pointCloudImageWorkerFloor_ = floor;
  pointCloudImageWorkerAnnounce_ = announce;
  pointCloudImageWorkerSource_ = sourceLabel;
  pointCloudImageWorkerToken_ = token;

  connect(worker, &ant_ui::view::PointCloudGridExportWorker::exportFinished, this,
          [this, worker](bool ok, const QString& error) {
            if (pointCloudImageWorker_ != worker)
            {
              return;
            }
            finishPointCloudImageWorker(ok, error);
          });
  worker->start();
}

void JsonEditorPage::finishPointCloudImageWorker(bool ok, const QString& error)
{
  ant_ui::view::PointCloudGridExportWorker* worker = pointCloudImageWorker_;
  if (worker == nullptr)
  {
    queueNextPointCloudImage();
    return;
  }

  // 线程在 emit exportFinished 后很快结束；等它收尾再读 result/销毁对象。
  worker->wait();
  const int floor = pointCloudImageWorkerFloor_;
  const bool announce = pointCloudImageWorkerAnnounce_;
  const QString sourceLabel = pointCloudImageWorkerSource_;
  const quint64 token = pointCloudImageWorkerToken_;
  const ant_ui::view::PointCloudGridResult result = worker->result();

  pointCloudImageWorker_ = nullptr;
  pointCloudImageWorkerFloor_ = 0;
  pointCloudImageWorkerAnnounce_ = true;
  pointCloudImageWorkerSource_.clear();
  pointCloudImageWorkerToken_ = 0;
  worker->deleteLater();

  const bool current = pointCloudImageTokens_.value(floor) == token;
  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  const bool dataAvailable =
      canvas != nullptr && canvas->importedPointCloudAvailableForFloor(floor);
  const bool userEdited =
      canvas != nullptr && canvas->importedPointCloudImagesUserModified(floor);

  bool applied = false;
  QString failure = error;
  if (ok && current && dataAvailable && !userEdited)
  {
    const QRectF worldRect = ant_ui::view::pointCloudGridWorldRect(result.summary);
    if (result.image.isNull() || !worldRect.isValid())
    {
      failure = QStringLiteral("转换结果没有有效图片或世界坐标");
    }
    else
    {
      ant_ui::view::MapImageLayer layer;
      layer.id = ant_ui::view::nextMapImageLayerId();
      layer.revision = 0;
      layer.image = result.image;
      layer.worldRect = worldRect;
      layer.userModified = false;
      layer.sourceLabel = sourceLabel;
      canvas->setImportedPointCloudImage(floor, layer);
      applied = true;

      const ant_ui::view::PointCloudGridSummary& summary = result.summary;
      if (announce)
      {
        status(QStringLiteral("%1 点云图已显示：%2 × %3 px · %4 m/px · 点 %5 像素")
                   .arg(pointCloudFloorLabel(floor))
                   .arg(summary.widthPx)
                   .arg(summary.heightPx)
                   .arg(QString::number(summary.resolution, 'g', 6))
                   .arg(static_cast<qulonglong>(summary.occupiedPixels)));
      }
      logPointCloudFrame(
          QStringLiteral("%1 · %2 × %3 px · %4 m/px · 点 %5 像素 · 输入 %6 点")
              .arg(pointCloudFloorLabel(floor))
              .arg(summary.widthPx)
              .arg(summary.heightPx)
              .arg(QString::number(summary.resolution, 'g', 6))
              .arg(static_cast<qulonglong>(summary.occupiedPixels))
              .arg(static_cast<qulonglong>(summary.inputPoints)),
          QStringLiteral("点云图"));
    }
  }

  // token 已过期（重新导入/重新请求）或数据已失效/被用户编辑时静默丢弃，
  // 不覆盖新结果、不刷状态栏。
  if (!applied && current && dataAvailable && !userEdited)
  {
    if (failure.isEmpty())
    {
      failure = QStringLiteral("点云转换没有生成图片");
    }
    const QString reason = failure.section(QLatin1Char('\n'), 0, 0);
    if (announce)
    {
      status(QStringLiteral("%1 点云图生成失败：%2（仍显示点云）")
                 .arg(pointCloudFloorLabel(floor), reason));
    }
    logPointCloudFrame(
        QStringLiteral("%1 点云图生成失败：%2（未写任何文件）")
            .arg(pointCloudFloorLabel(floor), reason),
        QStringLiteral("点云图"));
  }

  queueNextPointCloudImage();
}

void JsonEditorPage::queueNextPointCloudImage()
{
  if (pointCloudImageWorker_ != nullptr)
  {
    return;
  }

  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  while (!pointCloudImageQueue_.isEmpty())
  {
    const int floor = pointCloudImageQueue_.takeFirst();
    if (canvas == nullptr || !canvas->importedPointCloudAvailableForFloor(floor))
    {
      pointCloudImageAnnounceByFloor_.remove(floor);
      pointCloudImageSourceByFloor_.remove(floor);
      continue;
    }
    if (canvas->importedPointCloudImagesUserModified(floor))
    {
      pointCloudImageAnnounceByFloor_.remove(floor);
      pointCloudImageSourceByFloor_.remove(floor);
      continue;
    }
    startPointCloudImageWorker(floor);
    return;
  }
}

void JsonEditorPage::handlePointCloudTransformChanged(int floor)
{
  pointCloudImageTransformFloor_ = floor;
  if (pointCloudImageTransformTimer_ != nullptr)
  {
    pointCloudImageTransformTimer_->start();
    return;
  }
  schedulePointCloudImage(floor, false, QString());
}

QString JsonEditorPage::pointCloudImportFrameWarning(int floor) const
{
  if (workspace_ == nullptr || !workspace_->hasDocument())
  {
    return QString();
  }
  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  if (canvas == nullptr)
  {
    return QString();
  }

  QPointF low;
  QPointF high;
  if (!canvas->importedPointCloudBounds(floor, &low, &high))
  {
    return QString();
  }

  const QMap<int, view::XyBounds> floors = floorNodeBounds(workspace_->document());
  const view::FloorFrameMatch match = view::matchPointCloudFloor(
      boundsFromCorners(low, high), floors, floor, kPointCloudFrameToleranceMeters);
  // 同帧 / 本层没有站点（无法判定）都不打扰：状态栏照旧只报正常导入结果。
  if (!match.hasCurrentFloor || match.sameAsCurrent)
  {
    return QString();
  }

  QString text = QStringLiteral("与本层 F%1 地图相距约 %2")
                     .arg(floor)
                     .arg(formatFrameMeters(match.currentGapMeters));
  if (match.bestIsOther)
  {
    text += QStringLiteral("，坐标更接近 %1（相距 %2）")
                .arg(floorListText(QList<int>{match.bestFloorNumber}),
                     formatFrameMeters(match.bestGapMeters));
    const QString also = floorListText(match.matchingFloors, floor);
    if (!also.isEmpty())
    {
      text += QStringLiteral("，也与 %1 的站点范围重叠").arg(also);
    }
  }
  else if (const QString also = floorListText(match.matchingFloors, floor); !also.isEmpty())
  {
    text += QStringLiteral("，但与 %1 的站点范围重叠（无法唯一判定）").arg(also);
  }
  else
  {
    text += QStringLiteral("，且不落在其他楼层站点范围内");
  }
  text += QStringLiteral("。点云原始坐标未改；偏移由 map_transforms.yaml 配置（仅显示）。");
  return text;
}

void JsonEditorPage::refreshPointCloudFrameStatus(bool writeLog)
{
  if (propertyPanel_ == nullptr)
  {
    return;
  }

  PointCloudFrameDisplay display;
  display.imported = QStringLiteral("无");
  display.external = QStringLiteral("无");
  display.floor = QStringLiteral("未打开地图");
  display.transform = QStringLiteral("—");
  display.verdict = QStringLiteral("未打开地图，无法判定");
  display.warning = false;

  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  if (workspace_ == nullptr || !workspace_->hasDocument() || canvas == nullptr)
  {
    if (alignPointCloudAction_ != nullptr)
    {
      alignPointCloudAction_->setEnabled(false);
    }
    propertyPanel_->setPointCloudFrame(display);
    lastLoggedPointCloudFrame_.clear();
    return;
  }

  const int floor = currentFloor();
  if (alignPointCloudAction_ != nullptr)
  {
    alignPointCloudAction_->setEnabled(canvas->importedPointCloudAvailableForFloor(floor));
  }
  const QMap<int, view::XyBounds> floors = floorNodeBounds(workspace_->document());
  const auto floorIt = floors.constFind(floor);
  const bool hasCurrentFloorBounds = floorIt != floors.constEnd();
  display.floor = hasCurrentFloorBounds
                      ? QStringLiteral("F%1\n%2").arg(floor).arg(formatXyRange(floorIt.value()))
                      : QStringLiteral("F%1 无站点").arg(floor);

  QStringList verdicts;
  QStringList logLines;
  bool warning = false;

  // ---- 导入点云 ----
  QPointF low;
  QPointF high;
  if (canvas->importedPointCloudBounds(floor, &low, &high))
  {
    const view::XyBounds cloudBounds = boundsFromCorners(low, high);
    const view::FloorFrameMatch match = view::matchPointCloudFloor(
        cloudBounds, floors, floor, kPointCloudFrameToleranceMeters);
    const std::size_t points = canvas->importedPointCloudDisplayCount();
    display.imported = QStringLiteral("F%1 · %2 点\n%3")
                           .arg(floor)
                           .arg(static_cast<qulonglong>(points))
                           .arg(formatXyRange(cloudBounds));
    display.transform = pointCloudTransformSummary(canvas->importedPointCloudTransform(floor));

    if (!match.hasCurrentFloor)
    {
      verdicts << QStringLiteral("导入点云：本层无站点，无法判定");
    }
    else if (match.sameAsCurrent)
    {
      verdicts << QStringLiteral("导入点云与本层坐标系一致");
    }
    else
    {
      warning = true;
      verdicts << QStringLiteral("导入点云距本层 %1%2")
                      .arg(formatFrameMeters(match.currentGapMeters),
                           match.bestIsOther
                               ? QStringLiteral("，更像 F%1").arg(match.bestFloorNumber)
                               : QString());
      QString detail = QStringLiteral("导入点云 F%1：%2 点，%3；本层 F%1 地图：%4；相距 %5")
                           .arg(floor)
                           .arg(static_cast<qulonglong>(points))
                           .arg(formatXyRange(cloudBounds))
                           .arg(hasCurrentFloorBounds ? formatXyRange(floorIt.value())
                                                      : QStringLiteral("无站点"))
                           .arg(formatFrameMeters(match.currentGapMeters));
      if (match.bestIsOther)
      {
        detail += QStringLiteral("；更像 %1（相距 %2）")
                      .arg(floorListText(QList<int>{match.bestFloorNumber}),
                           formatFrameMeters(match.bestGapMeters));
      }
      else if (const QString also = floorListText(match.matchingFloors, floor); !also.isEmpty())
      {
        detail += QStringLiteral("；与 %1 的站点范围也重叠").arg(also);
      }
      detail += QStringLiteral("。可在 map_transforms.yaml 配置偏移（仅显示，不修改 PCD）。");
      logLines << detail;
    }
  }
  else
  {
    // 图片点云图只有栅格、没有点云点数据：属性页也要显示“点云图”，
    // 否则会误报“无导入点云”。
    const QVector<view::MapImageLayer> images = canvas->importedPointCloudImages(floor);
    QRectF imageRect;
    int imageCount = 0;
    for (const view::MapImageLayer& layer : images)
    {
      if (!layer.isValid())
      {
        continue;
      }
      imageRect = imageCount == 0 ? layer.worldRect : imageRect.united(layer.worldRect);
      ++imageCount;
    }
    if (imageCount > 0 && imageRect.isValid())
    {
      const view::XyBounds imageBounds =
          boundsFromCorners(QPointF(imageRect.left(), imageRect.top()),
                            QPointF(imageRect.right(), imageRect.bottom()));
      const view::FloorFrameMatch match = view::matchPointCloudFloor(
          imageBounds, floors, floor, kPointCloudFrameToleranceMeters);
      display.imported = QStringLiteral("F%1 · 点云图 %2 张\n%3")
                             .arg(floor)
                             .arg(imageCount)
                             .arg(formatXyRange(imageBounds));
      display.transform = QStringLiteral("—（图片点云图，按坐标元数据放置）");
      if (!match.hasCurrentFloor)
      {
        verdicts << QStringLiteral("导入点云图：本层无站点，无法判定");
      }
      else if (match.sameAsCurrent)
      {
        verdicts << QStringLiteral("导入点云图与本层坐标系一致");
      }
      else
      {
        warning = true;
        verdicts << QStringLiteral("导入点云图距本层 %1%2")
                        .arg(formatFrameMeters(match.currentGapMeters),
                             match.bestIsOther
                                 ? QStringLiteral("，更像 F%1").arg(match.bestFloorNumber)
                                 : QString());
        QString detail = QStringLiteral("导入点云图 F%1：%2 张，%3；本层 F%1 地图：%4；相距 %5")
                             .arg(floor)
                             .arg(imageCount)
                             .arg(formatXyRange(imageBounds))
                             .arg(hasCurrentFloorBounds ? formatXyRange(floorIt.value())
                                                        : QStringLiteral("无站点"))
                             .arg(formatFrameMeters(match.currentGapMeters));
        if (match.bestIsOther)
        {
          detail += QStringLiteral("；更像 %1（相距 %2）")
                        .arg(floorListText(QList<int>{match.bestFloorNumber}),
                             formatFrameMeters(match.bestGapMeters));
        }
        detail += QStringLiteral("。图片/坐标元数据未修改。");
        logLines << detail;
      }
    }
    else
    {
      const QList<int> importedFloors = canvas->importedPointCloudFloors();
      display.imported =
          importedFloors.isEmpty()
              ? QStringLiteral("无")
              : QStringLiteral("本层无（已导入：%1）").arg(floorListText(importedFloors));
    }
  }

  // ---- 外部点云（不分楼层，任何楼层都显示）----
  if (canvas->externalPointCloudBounds(&low, &high))
  {
    const view::XyBounds cloudBounds = boundsFromCorners(low, high);
    const view::FloorFrameMatch match = view::matchPointCloudFloor(
        cloudBounds, floors, floor, kPointCloudFrameToleranceMeters);
    const std::size_t points = canvas->externalPointCloudPointCount();
    display.external = QStringLiteral("%1 点\n%2")
                           .arg(static_cast<qulonglong>(points))
                           .arg(formatXyRange(cloudBounds));

    if (!match.hasCurrentFloor)
    {
      verdicts << QStringLiteral("外部点云：本层无站点，无法判定");
    }
    else if (match.sameAsCurrent)
    {
      verdicts << QStringLiteral("外部点云与本层坐标系一致");
    }
    else
    {
      warning = true;
      verdicts << QStringLiteral("外部点云距本层 %1%2")
                      .arg(formatFrameMeters(match.currentGapMeters),
                           match.bestIsOther
                               ? QStringLiteral("，更像 F%1").arg(match.bestFloorNumber)
                               : QString());
      QString detail = QStringLiteral("外部点云：%1 点，%2；本层 F%3 地图：%4；相距 %5")
                           .arg(static_cast<qulonglong>(points))
                           .arg(formatXyRange(cloudBounds))
                           .arg(floor)
                           .arg(hasCurrentFloorBounds ? formatXyRange(floorIt.value())
                                                      : QStringLiteral("无站点"))
                           .arg(formatFrameMeters(match.currentGapMeters));
      if (match.bestIsOther)
      {
        detail += QStringLiteral("；更像 F%1（相距 %2）")
                      .arg(match.bestFloorNumber)
                      .arg(formatFrameMeters(match.bestGapMeters));
      }
      detail += QStringLiteral("。外部点云按原始坐标显示，不参与显示变换。");
      logLines << detail;
    }
  }

  display.verdict = verdicts.isEmpty() ? QStringLiteral("无点云")
                                       : verdicts.join(QStringLiteral("；"));
  display.warning = warning;
  propertyPanel_->setPointCloudFrame(display);

  const QString logText = logLines.join(QLatin1Char('\n'));
  if (writeLog && warning && !logText.isEmpty() && logText != lastLoggedPointCloudFrame_)
  {
    logPointCloudFrame(logText);
    lastLoggedPointCloudFrame_ = logText;
  }
  else if (!warning)
  {
    // 回到同帧后清空去重键：下一次再出现同类差异仍要记录。
    lastLoggedPointCloudFrame_.clear();
  }
}

bool JsonEditorPage::displayedPointCloudSameFrame() const
{
  if (workspace_ == nullptr || !workspace_->hasDocument())
  {
    return true;
  }
  auto* canvas =
      editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  if (canvas == nullptr)
  {
    return true;
  }
  QPointF low;
  QPointF high;
  if (!canvas->displayedLayerBounds(&low, &high))
  {
    return true;
  }

  const QMap<int, view::XyBounds> floors = floorNodeBounds(workspace_->document());
  const view::FloorFrameMatch match =
      view::matchPointCloudFloor(boundsFromCorners(low, high), floors, currentFloor(),
                                 kPointCloudFrameToleranceMeters);
  // 本层没有站点时无法判定 → 按“同帧”处理，自动取景保持旧行为。
  return !match.hasCurrentFloor || match.sameAsCurrent;
}

void JsonEditorPage::logPointCloudFrame(const QString& details, const QString& description)
{
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  auto* layoutManager =
      editor != nullptr ? editor->findChild<forklift_nav::EditorLayoutManager*>() : nullptr;
  auto* logWidget = layoutManager != nullptr ? layoutManager->logWidget() : nullptr;
  if (logWidget == nullptr)
  {
    return;
  }
  logWidget->log(forklift_nav::ELogOperation::OTHER, description, details);
}

void JsonEditorPage::setPointCloudWorker(ant_ui::view::PointCloudWorker* worker)
{
  pointCloudWorker_ = worker;
}

void JsonEditorPage::importPointCloudFileAsync(
    const QString& localPath, std::function<void(bool, const QString&)> callback)
{
  importPointCloudFileAsyncInternal(localPath, std::move(callback), true);
}

void JsonEditorPage::importPointCloudFileAsyncInternal(
    const QString& localPath, std::function<void(bool, const QString&)> callback,
    bool selectImportedSource, const std::optional<PointCloudTransformHint>& hint)
{
  const QFileInfo info(localPath);
  if (localPath.trimmed().isEmpty() || !info.isFile())
  {
    if (callback)
    {
      callback(false, QStringLiteral("点云文件不存在：%1").arg(localPath));
    }
    return;
  }

  if (pointCloudImageImportPngOnly())
  {
    const QString rejection = pointCloudPngOnlyRejection(localPath, info.fileName());
    if (!rejection.isEmpty())
    {
      if (callback)
      {
        callback(false, rejection);
      }
      return;
    }
  }

  // 图片/JSON 点云图是同步解码的图片，不走 PointCloudWorker。
  const QString suffix = info.suffix().toLower();
  if (ant_ui::view::isPointCloudRasterImageSuffix(suffix) ||
      suffix == QStringLiteral("json"))
  {
    QString error;
    const bool ok = importPointCloudFileInternal(localPath, &error, selectImportedSource);
    if (callback)
    {
      callback(ok, error);
    }
    return;
  }

  // 本机导入：每次都在 PCD 同目录重新读 map_transforms.yaml；车体导入已在上层
  // 从车体读好（hint 有值），不能再落到本机缓存目录找配置。
  std::optional<PointCloudTransformHint> resolvedHint = hint;
  if (!resolvedHint.has_value())
  {
    QString yamlPath;
    const QByteArray yaml = readLocalPointCloudTransformYaml(localPath, &yamlPath);
    resolvedHint = resolvePointCloudTransformHint(yaml, yamlPath, info.fileName());
  }
  const PointCloudTransformHint effectiveHint =
      resolvedHint.has_value() ? *resolvedHint : PointCloudTransformHint{};

  if (pointCloudWorker_ == nullptr)
  {
    QString error;
    const bool ok =
        importPointCloudFileInternal(localPath, &error, selectImportedSource, effectiveHint);
    if (callback)
    {
      callback(ok, error);
    }
    return;
  }

  QPointer<JsonEditorPage> guard(this);
  // 楼层在**发起时**取：异步加载期间用户可能已经切了楼层，
  // 点云必须记到"当时那一层"，而不是回调到达时的那一层。
  const int floor = currentFloor();
  pointCloudWorker_->loadFile(
      localPath, QString(),
      [guard, localPath, floor, selectImportedSource, effectiveHint,
       callback = std::move(callback)](bool ok, const view::PointCloudLoadResult& loaded) {
        JsonEditorPage* page = guard.data();
        if (page == nullptr)
        {
          return;
        }
        if (!ok)
        {
          if (callback)
          {
            callback(false, loaded.error);
          }
          return;
        }
        QString error;
        const bool applied = page->applyPointCloudLoad(
            loaded, QFileInfo(localPath).fileName(), floor, &error, selectImportedSource,
            &effectiveHint);
        if (callback)
        {
          callback(applied, error);
        }
      });
}

bool JsonEditorPage::importVehicleModelFile(const QString& localPath, QString* error,
                                            const QString& displayName)
{
  const QFileInfo info(localPath);
  if (localPath.trimmed().isEmpty() || !info.isFile())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("模型文件不存在：%1").arg(localPath);
    }
    return false;
  }

  const view::StlLoadResult loaded = view::loadStlFile(localPath);
  if (!loaded.ok)
  {
    if (error != nullptr)
    {
      *error = loaded.error;
    }
    return false;
  }

  auto* canvas = editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  if (canvas == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("画布尚未就绪，模型没有应用");
    }
    return false;
  }

  canvas->setVehicleModelFile(localPath);
  // 缓存文件名带内容哈希（vehicle-<sha24>.stl）：状态栏用车体上的原始文件名更好认。
  const QString shownName =
      displayName.trimmed().isEmpty() ? info.fileName() : displayName.trimmed();
  status(QStringLiteral("已导入车体模型：%1（%2 个三角面；车体位姿有效时显示）")
             .arg(shownName)
             .arg(loaded.mesh.triangleCount));
  return true;
}

void JsonEditorPage::snapshotRemoteFiles()
{
  remoteSnapshot_.clear();
  const QString directory =
      attachedLocalDirectory_.isEmpty() ? cacheDirectory_ : attachedLocalDirectory_;
  if (directory.isEmpty())
  {
    return;
  }
  for (const QString& name : forklift_nav::jsonv2::JsonMapWorkspace::fileNames())
  {
    remoteSnapshot_.insert(name, sha256OfFile(QDir(directory).filePath(name)));
  }
}

QString JsonEditorPage::uploadSourceDirectory() const
{
  return attachedLocalDirectory_.isEmpty() ? currentDirectory() : attachedLocalDirectory_;
}

QString JsonEditorPage::queueDirectoryForTarget(const QString& remoteDir) const
{
  // 本机挂接的待回传队列放在应用缓存：不往用户地图目录里写 pending-upload.json。
  const QByteArray key =
      QCryptographicHash::hash(remoteDir.toUtf8(), QCryptographicHash::Sha256)
          .toHex()
          .left(16);
  const QString root = cacheRootPath();
  return QDir(root).filePath(
      QStringLiteral("vehicle-save-targets/%1").arg(QString::fromLatin1(key)));
}

QString JsonEditorPage::displayVehicleTarget() const
{
  return QStringLiteral("vehicle:/%1").arg(remoteDirectory_);
}

void JsonEditorPage::fitToMap()
{
  // 取景逻辑只保留一份在工具里：按当前楼层站点包围盒居中并适应。
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (editor != nullptr)
  {
    editor->fitCanvasToCurrentFloor();
  }
}

void JsonEditorPage::fitCurrentFloorWithPointCloud()
{
  auto* view = mapView();
  if (view == nullptr)
  {
    return;
  }
  auto* canvas = editor_ != nullptr
                     ? editor_->findChild<forklift_nav::RvizEmbedWidget*>(
                           QString(), Qt::FindDirectChildrenOnly)
                     : nullptr;
  if (canvas == nullptr)
  {
    canvas = editor_ != nullptr ? editor_->findChild<forklift_nav::RvizEmbedWidget*>() : nullptr;
  }
  if (canvas == nullptr)
  {
    return;
  }

  QPointF cloudMin;
  QPointF cloudMax;
  if (!canvas->displayedLayerBounds(&cloudMin, &cloudMax))
  {
    // 该楼层没有可见点云：工具自己的地图取景就是最终结果。
    return;
  }

  // 跨坐标系的点云不参与并集取景：它与本层地图可能相距几百米，并起来会把
  // 地图缩成一个点（“同一层却不在同一点”现场就是这样看到的）。此时保留
  // 工具刚做完的按地图取景，属性页/日志会给出量化说明。
  if (!displayedPointCloudSameFrame())
  {
    return;
  }

  // 当前楼层站点包围盒（与工具 fitCanvasToCurrentFloor 同一口径）。
  bool hasStation = false;
  double minX = 0.0;
  double minY = 0.0;
  double maxX = 0.0;
  double maxY = 0.0;
  if (workspace_ != nullptr && workspace_->hasDocument())
  {
    const int floor = currentFloor();
    for (const auto& node : workspace_->document().nodes)
    {
      if (node.floor != floor)
      {
        continue;
      }
      if (!hasStation)
      {
        minX = maxX = node.position.x;
        minY = maxY = node.position.y;
        hasStation = true;
      }
      else
      {
        minX = std::min(minX, node.position.x);
        minY = std::min(minY, node.position.y);
        maxX = std::max(maxX, node.position.x);
        maxY = std::max(maxY, node.position.y);
      }
    }
  }

  if (!hasStation)
  {
    // 该层没有站点：工具此时不会动相机，这里只按点云取景。
    minX = cloudMin.x();
    minY = cloudMin.y();
    maxX = cloudMax.x();
    maxY = cloudMax.y();
  }
  else
  {
    // 点云已经完整落在当前视野内就不动相机，避免每次切楼层都轻微抖动。
    const QRectF visible = view->camera().visibleWorldRect();
    if (cloudMin.x() >= visible.left() && cloudMax.x() <= visible.right() &&
        cloudMin.y() >= visible.top() && cloudMax.y() <= visible.bottom())
    {
      return;
    }
    minX = std::min(minX, cloudMin.x());
    minY = std::min(minY, cloudMin.y());
    maxX = std::max(maxX, cloudMax.x());
    maxY = std::max(maxY, cloudMax.y());
  }

  // 单站点 / 单点云这类退化包围盒向中心各撑开 0.5 m：
  // 否则 focusOnRegion 会把比例推到极端（与工具 fitCanvasToCurrentFloor 一致）。
  constexpr double kMinFitExtent = 1.0;
  if (maxX - minX < kMinFitExtent)
  {
    const double center = (minX + maxX) * 0.5;
    minX = center - kMinFitExtent * 0.5;
    maxX = center + kMinFitExtent * 0.5;
  }
  if (maxY - minY < kMinFitExtent)
  {
    const double center = (minY + maxY) * 0.5;
    minY = center - kMinFitExtent * 0.5;
    maxY = center + kMinFitExtent * 0.5;
  }

  view->focusOnRegion(minX, minY, maxX, maxY);
}

JsonEditorPage::UploadResult JsonEditorPage::uploadChangedFilesTo(
    view::IRemoteFs* fs, const QString& remoteDirectory, const QString& sourceDirectory,
    QHash<QString, QByteArray>* snapshot)
{
  UploadResult result;
  // remoteDirectory 允许为空：bus.yaml 的 fs_root 本身就可能是一张地图的目录。
  if (fs == nullptr || snapshot == nullptr || sourceDirectory.isEmpty())
  {
    result.error = QStringLiteral("参数不完整");
    return result;
  }
  QStringList pendingFiles;

  for (const QString& name : forklift_nav::jsonv2::JsonMapWorkspace::fileNames())
  {
    const QString local = QDir(sourceDirectory).filePath(name);
    const QByteArray current = sha256OfFile(local);
    const QByteArray expected = snapshot->value(name);
    if (current.isEmpty() || expected == current)
    {
      continue;  // 本次没有变化（或本地文件不存在，如只读的 landmarks.json）
    }
    QFile file(local);
    if (!file.open(QIODevice::ReadOnly))
    {
      continue;
    }
    // expected 为空表示打开车体地图时该文件不存在，此时不做冲突检测。
    const QString remotePath =
        remoteDirectory.isEmpty() ? name : remoteDirectory + QLatin1Char('/') + name;
    QString writeError;
    if (!fs->writeAtomically(remotePath, file.readAll(), expected, &writeError))
    {
      result.pending = pendingFiles;
      result.pending.append(name);
      if (view::isConflictError(writeError))
      {
        // 车体侧已被别人改动：保留本地改动、不更新快照，避免覆盖别人的版本。
        result.conflictFile = name;
      }
      else
      {
        result.error = QStringLiteral("%1：%2").arg(name, writeError);
      }
      return result;
    }
    snapshot->insert(name, current);
    ++result.written;
    result.writtenFiles.append(name);
  }
  return result;
}

QString JsonEditorPage::pendingQueuePath(const QString& cacheDirectory)
{
  return QDir(cacheDirectory).filePath(QStringLiteral("pending-upload.json"));
}

bool JsonEditorPage::writePendingQueue(const QString& cacheDirectory, const QStringList& files,
                                       QString* error)
{
  if (cacheDirectory.isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("缓存目录为空");
    }
    return false;
  }
  const QString path = pendingQueuePath(cacheDirectory);
  if (files.isEmpty())
  {
    QFile::remove(path);
    return true;
  }

  QJsonObject root;
  root.insert(QStringLiteral("version"), 1);
  root.insert(QStringLiteral("savedAt"),
              QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
  root.insert(QStringLiteral("files"), QJsonArray::fromStringList(files));

  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly))
  {
    if (error != nullptr)
    {
      *error = file.errorString();
    }
    return false;
  }
  file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
  if (!file.commit())
  {
    if (error != nullptr)
    {
      *error = file.errorString();
    }
    return false;
  }
  return true;
}

QStringList JsonEditorPage::readPendingQueue(const QString& cacheDirectory)
{
  if (cacheDirectory.isEmpty())
  {
    return {};
  }
  QFile file(pendingQueuePath(cacheDirectory));
  if (!file.open(QIODevice::ReadOnly))
  {
    return {};
  }
  const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
  if (!document.isObject())
  {
    return {};
  }
  QStringList files;
  for (const QJsonValue& value : document.object().value(QStringLiteral("files")).toArray())
  {
    const QString name = value.toString().trimmed();
    // 只接受本目录下的纯文件名：队列文件是本地状态，不能被写进非法路径。
    if (!name.isEmpty() && QFileInfo(name).fileName() == name)
    {
      files.append(name);
    }
  }
  return files;
}

void JsonEditorPage::clearPendingQueue(const QString& cacheDirectory)
{
  if (!cacheDirectory.isEmpty())
  {
    QFile::remove(pendingQueuePath(cacheDirectory));
  }
}

bool JsonEditorPage::hasPendingUploads() const
{
  return !readPendingQueue(pendingQueueDirectory_).isEmpty();
}

void JsonEditorPage::retryPendingUploads()
{
  if (fileScope_ != FileScope::Vehicle || !vehicleTargetSet_ || remoteFs_ == nullptr)
  {
    return;
  }
  const QStringList pending = readPendingQueue(pendingQueueDirectory_);
  if (pending.isEmpty())
  {
    return;
  }
  status(QStringLiteral("重连成功，正在补传 %1 个暂存文件…").arg(pending.size()));
  uploadChangedFilesAsync();
}

void JsonEditorPage::refreshCanvasMarkerStyle()
{
  if (auto* editor = editorWidget())
  {
    editor->reloadCanvasMarkerStyle();
  }
}

bool JsonEditorPage::flushVehicleSaveTarget(QString* error)
{
  if (!vehicleTargetSet_ || remoteFs_ == nullptr)
  {
    return true;
  }
  const QString source = uploadSourceDirectory();
  if (source.isEmpty())
  {
    return true;
  }

  // 保存要求“返回即已落盘”：这里同步逐文件写回车体，等待网关响应后再返回。
  // 六份小 JSON 的 RTT 会短暂占用 GUI 线程；换来的是保存成功即车体文件已更新。
  const QString queueDir = pendingQueueDirectory_;
  const QStringList existingPending = readPendingQueue(queueDir);
  const UploadResult result =
      uploadChangedFilesTo(remoteFs_, remoteDirectory_, source, &remoteSnapshot_);

  QStringList pending = result.pending;
  for (const QString& name : existingPending)
  {
    if (pending.contains(name))
    {
      continue;
    }
    // 上次遗留的 pending 若本次已成功写入（快照/本地哈希一致），不再保留；
    // 本地文件缺失或仍与快照不一致的继续排队。
    const QByteArray current = sha256OfFile(QDir(source).filePath(name));
    if (!current.isEmpty() && remoteSnapshot_.value(name) == current)
    {
      continue;
    }
    pending.append(name);
  }
  if (!pending.isEmpty())
  {
    QString queueError;
    writePendingQueue(queueDir, pending, &queueError);
    if (!queueError.isEmpty())
    {
      status(QStringLiteral("写本地待回传队列失败：%1").arg(queueError));
    }
  }
  else
  {
    clearPendingQueue(queueDir);
  }

  const QString target = displayVehicleTarget();
  const QString writtenList = result.writtenFiles.join(QStringLiteral("、"));
  if (!result.conflictFile.isEmpty())
  {
    const QString text =
        QStringLiteral("车体文件 %1 已被改动，本次未写入；改动已暂存本地。"
                       "请重新打开车体地图后再保存，或另存到其他车体目录")
            .arg(result.conflictFile);
    status(text);
    QString details = QStringLiteral("目标: %1；").arg(target);
    if (!writtenList.isEmpty())
    {
      details += QStringLiteral("已写入: %1；").arg(writtenList);
    }
    details += QStringLiteral("冲突文件: %1（车体侧已被改动，本次未写入）")
                   .arg(result.conflictFile);
    logVehicleSave(QStringLiteral("保存车体文件失败"), details, true);
    if (error != nullptr)
    {
      *error = text;
    }
    return false;
  }
  if (!result.error.isEmpty())
  {
    const QString text =
        QStringLiteral("写回车体失败（%1）；改动已暂存本地，重连后自动补传").arg(result.error);
    status(text);
    QString details = QStringLiteral("目标: %1；").arg(target);
    if (!writtenList.isEmpty())
    {
      details += QStringLiteral("已写入: %1；").arg(writtenList);
    }
    details += QStringLiteral("错误: %1").arg(result.error);
    logVehicleSave(QStringLiteral("保存车体文件失败"), details, true);
    if (error != nullptr)
    {
      *error = text;
    }
    return false;
  }
  if (!pending.isEmpty())
  {
    const QString text = QStringLiteral("有 %1 个文件未写入车体；改动已暂存本地，重连后自动补传")
                             .arg(pending.size());
    status(text);
    QString details = QStringLiteral("目标: %1；").arg(target);
    if (!writtenList.isEmpty())
    {
      details += QStringLiteral("已写入: %1；").arg(writtenList);
    }
    details += QStringLiteral("未写入: %1（已暂存本地，重连后自动补传）")
                   .arg(pending.join(QStringLiteral("、")));
    logVehicleSave(QStringLiteral("保存车体文件未完成"), details, true);
    if (error != nullptr)
    {
      *error = text;
    }
    return false;
  }
  QString logDetails;
  if (!writtenList.isEmpty())
  {
    logDetails = QStringLiteral("目标: %1；已写入: %2（%3 个文件）")
                     .arg(target, writtenList)
                     .arg(result.written);
  }
  else
  {
    logDetails = QStringLiteral("目标: %1；无文件变化，未写入").arg(target);
  }
  logVehicleSave(QStringLiteral("保存车体文件"), logDetails);
  if (result.written > 0)
  {
    status(remoteSource_
               ? QStringLiteral("已写回车体 %1（%2 个文件）")
                     .arg(target)
                     .arg(result.written)
               : QStringLiteral("已保存到车体 %1（%2 个文件）")
                     .arg(target)
                     .arg(result.written));
  }
  return true;
}

void JsonEditorPage::leaveVehicleSaveTarget(bool flush)
{
  if (flush && vehicleTargetSet_ && fileScope_ == FileScope::Vehicle)
  {
    flushVehicleSaveTarget();
  }

  syncingSource_ = true;
  vehicleTargetSet_ = false;
  attachingVehicleTarget_ = false;
  remoteSource_ = false;
  remoteDirectory_.clear();
  attachedLocalDirectory_.clear();
  pendingQueueDirectory_.clear();
  remoteSnapshot_.clear();
  cacheDirectory_.clear();
  syncingSource_ = false;
  updateSaveActionState();
}

void JsonEditorPage::uploadChangedFilesAsync()
{
  if (fileScope_ != FileScope::Vehicle || !vehicleTargetSet_ || remoteFs_ == nullptr)
  {
    return;
  }
  if (uploadInFlight_)
  {
    status(QStringLiteral("正在回传车体，请稍候…"));
    return;
  }

  const QString source = uploadSourceDirectory();
  if (source.isEmpty())
  {
    return;
  }
  // 先把本次上传的目标/来源固定下来：异步回调期间不允许切换目标。
  const QString queueDir = pendingQueueDirectory_;
  const QString remoteDir = remoteDirectory_;
  const bool wasRemoteSource = remoteSource_;
  const QStringList existingPending = readPendingQueue(queueDir);

  auto files = std::make_shared<QStringList>();
  for (const QString& name : forklift_nav::jsonv2::JsonMapWorkspace::fileNames())
  {
    const QByteArray current = sha256OfFile(QDir(source).filePath(name));
    if (!current.isEmpty() && remoteSnapshot_.value(name) != current)
    {
      files->append(name);
    }
  }

  if (files->isEmpty() && existingPending.isEmpty())
  {
    updateSaveActionState();
    return;
  }

  uploadInFlight_ = true;
  updateSaveActionState();
  auto result = std::make_shared<UploadResult>();
  auto index = std::make_shared<int>(0);

  auto finish = [this, existingPending, queueDir, wasRemoteSource, remoteDir, result]() {
    uploadInFlight_ = false;
    QStringList merged = existingPending;
    for (const QString& name : result->pending)
    {
      if (!merged.contains(name)) merged.append(name);
    }
    if (!result->pending.isEmpty())
    {
      QString queueError;
      writePendingQueue(queueDir, merged, &queueError);
      if (!queueError.isEmpty())
      {
        status(QStringLiteral("写本地待回传队列失败：%1").arg(queueError));
      }
    }

    const QString logTarget = QStringLiteral("vehicle:/%1").arg(remoteDir);
    if (!result->conflictFile.isEmpty())
    {
      status(QStringLiteral("车体文件 %1 已被改动，本次未写入；改动已暂存本地。"
                            "请重新打开车体地图后再保存，或另存到其他车体目录")
                 .arg(result->conflictFile));
      QString details = QStringLiteral("目标: %1；").arg(logTarget);
      if (!result->writtenFiles.isEmpty())
      {
        details += QStringLiteral("已写入: %1；")
                       .arg(result->writtenFiles.join(QStringLiteral("、")));
      }
      details += QStringLiteral("冲突文件: %1（车体侧已被改动，本次未写入）")
                     .arg(result->conflictFile);
      logVehicleSave(QStringLiteral("保存车体文件失败"), details, true);
      updateSaveActionState();
      return;
    }
    if (!result->error.isEmpty())
    {
      status(QStringLiteral("写回车体失败（%1）；改动已暂存本地，重连后自动补传")
                 .arg(result->error));
      QString details = QStringLiteral("目标: %1；").arg(logTarget);
      if (!result->writtenFiles.isEmpty())
      {
        details += QStringLiteral("已写入: %1；")
                       .arg(result->writtenFiles.join(QStringLiteral("、")));
      }
      details += QStringLiteral("错误: %1").arg(result->error);
      logVehicleSave(QStringLiteral("保存车体文件失败"), details, true);
      updateSaveActionState();
      return;
    }

    clearPendingQueue(queueDir);
    const QString writtenList = result->writtenFiles.join(QStringLiteral("、"));
    if (!writtenList.isEmpty())
    {
      logVehicleSave(QStringLiteral("保存车体文件"),
                     QStringLiteral("目标: %1；已写入: %2（%3 个文件）")
                         .arg(logTarget, writtenList)
                         .arg(result->written));
    }
    else
    {
      logVehicleSave(QStringLiteral("保存车体文件"),
                     QStringLiteral("目标: %1；无文件变化，未写入").arg(logTarget));
    }
    if (result->written > 0)
    {
      const QString shown = remoteDir.isEmpty() ? QStringLiteral("（根目录）") : remoteDir;
      status(wasRemoteSource
                 ? QStringLiteral("已写回车体 %1（%2 个文件）").arg(shown).arg(result->written)
                 : QStringLiteral("已保存到车体 %1（%2 个文件）")
                       .arg(shown)
                       .arg(result->written));
    }
    updateSaveActionState();
  };

  auto next = std::make_shared<std::function<void()>>();
  *next = [this, files, index, result, next, finish, source, remoteDir]() {
    if (*index >= files->size())
    {
      finish();
      return;
    }
    const QString name = files->at((*index)++);
    const QString local = QDir(source).filePath(name);
    const QByteArray current = sha256OfFile(local);
    const QByteArray expected = remoteSnapshot_.value(name);
    QFile file(local);
    if (!file.open(QIODevice::ReadOnly))
    {
      (*next)();
      return;
    }
    const QByteArray content = file.readAll();
    file.close();

    const QString remotePath =
        remoteDir.isEmpty() ? name : remoteDir + QLatin1Char('/') + name;
    QPointer<JsonEditorPage> guard(this);
    remoteFs_->writeAtomicallyAsync(
        remotePath, content, expected,
        [guard, name, current, result, next, finish](bool ok, const QString& error) {
          if (!guard) return;
          if (!ok)
          {
            result->pending.append(name);
            if (view::isConflictError(error))
            {
              result->conflictFile = name;
            }
            else
            {
              result->error = QStringLiteral("%1：%2").arg(name, error);
            }
            finish();
            return;
          }
          guard->remoteSnapshot_.insert(name, current);
          ++result->written;
          result->writtenFiles.append(name);
          (*next)();
        });
  };
  (*next)();
}

bool JsonEditorPage::save(QString* error)
{
  // 连续点击保存按钮/宿主重复调用时只执行一次，避免叠加保存对话框与上传。
  if (saving_)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("正在保存，请稍候…");
    }
    return false;
  }
  if (attachingVehicleTarget_ || switchingFileScope_)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("正在切换/读取车体文件来源，请稍候…");
    }
    return false;
  }
  if (uploadInFlight_)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("正在回传车体，请稍候…");
    }
    return false;
  }
  saving_ = true;
  const bool ok = saveInternal(error);
  saving_ = false;
  updateSaveActionState();
  if (!ok)
  {
    return false;
  }
  // 先让状态栏显示“地图已保存/已写回车体”，再以模态方式询问点云图另存路径；
  // 这样弹窗不会挡在保存结果前面，取消 PNG 也不影响已经落盘的地图。
  finishSaveSuccessAndPromptImage(saveSuccessStatusText());
  return true;
}

bool JsonEditorPage::writeLocalSession(QString* error)
{
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (editor == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("编辑器不可用");
    }
    return false;
  }
  if (!editor->isDocumentWritable())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("尚未打开地图");
    }
    return false;
  }
  // 站点属性页可能还停在编辑态（数字框里的文字尚未提交给控件）：Ctrl+S 与顶部
  // 「保存」都先把草稿写回内存，否则输入框里的改动永远不会落盘。
  if (stationPanel_ != nullptr && !stationPanel_->commitPendingEdit())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("站点属性保存失败");
    }
    return false;
  }
  // 新建地图还没有目录时，saveSession() 内部会先弹一次「选择保存目录」对话框；
  // 该对话框由 JsonEditorWidget::saveDialogOpen_ 兜底，任何时候只存在一个。
  // workspace 保存成功会发 mapDirectoryChanged；用 writingLocalSession_ 标记
  // “这是页面自己的保存”，避免把保存目标误当成换图清掉。
  // 上面 commitPendingEdit() 会触发 documentChanged：新地图此时还没有目录，
  // 页面不能再据此清退车体目标/打回本机来源（换图由 documentReplaced 通知）。
  if (fileScope_ == FileScope::Vehicle && vehicleTargetSet_ && currentDirectory().isEmpty())
  {
    // 选本机目录是“工作副本”，不是把保存目标切回本机：提前说明，随后才写车体。
    status(QStringLiteral("新建地图首次保存：先选择本机工作目录，随后写入车体 %1")
               .arg(displayVehicleTarget()));
  }
  writingLocalSession_ = true;
  const bool saved = editor->saveSession();
  writingLocalSession_ = false;
  if (!saved)
  {
    if (error != nullptr)
    {
      *error = editor->currentDirectory().isEmpty()
                   ? QStringLiteral("已取消保存：未选择保存目录")
                   : QStringLiteral("保存失败（详见操作日志）");
    }
    return false;
  }
  // 新建地图第一次保存后才有本机目录：把它补成上传源，之后保存才能读字节。
  if (vehicleTargetSet_ && attachedLocalDirectory_.isEmpty())
  {
    attachedLocalDirectory_ = editor->currentDirectory();
  }
  return true;
}

bool JsonEditorPage::saveInternal(QString* error)
{
  if (fileScope_ == FileScope::Vehicle && !vehicleTargetSet_)
  {
    if (error != nullptr)
    {
      *error = vehicleLinked_ && vehicleFs_ != nullptr
                   ? QStringLiteral("车体保存目录未就绪：请先切回本机文件，再切回车体文件选择目录")
                   : QStringLiteral("未连接车体：请连接车体后重新选择车体文件，或切回本机文件保存");
    }
    return false;
  }
  if (!writeLocalSession(error))
  {
    return false;
  }
  if (fileScope_ == FileScope::Vehicle && vehicleTargetSet_)
  {
    // 显式保存必须同步写回车体并落盘；失败时 queue 已记录，返回失败让 UI 明确提示。
    if (!flushVehicleSaveTarget(error))
    {
      return false;
    }
  }
  return true;
}

bool JsonEditorPage::saveEditedPointCloudImage(QString* detail)
{
  if (detail != nullptr)
  {
    detail->clear();
  }
  auto* canvas = editor_ != nullptr
                     ? editor_->findChild<forklift_nav::RvizEmbedWidget*>()
                     : nullptr;
  if (canvas == nullptr)
  {
    return true;
  }

  const int floor = currentFloor();
  const QVector<view::MapImageLayer> images = canvas->importedPointCloudImages(floor);
  const view::MapImageLayer* target = nullptr;
  for (int i = images.size() - 1; i >= 0; --i)
  {
    const view::MapImageLayer& layer = images.at(i);
    if (layer.isValid() && layer.userModified && !layer.image.isNull())
    {
      target = &layer;
      break;
    }
  }
  if (target == nullptr)
  {
    // 没有当前楼层的编辑点图：不打扰用户，但把“编辑图在别的楼层”写进日志，
    // 便于解释保存后为什么没有弹另存对话框。
    logEditedPointCloudImageOnOtherFloors();
    return true;
  }

  QString base = lastArchiveBaseName_;
  if (base.isEmpty())
  {
    // 兼容旧路径（没有压缩包基名的会话）：回退当前地图目录名。
    base = currentDirectory().isEmpty()
               ? QStringLiteral("map")
               : QFileInfo(currentDirectory()).fileName();
  }
  if (base.isEmpty())
  {
    base = QStringLiteral("map");
  }
  for (const QChar invalid : QStringLiteral("\\/:*?\"<>|"))
  {
    base.replace(invalid, QLatin1Char('_'));
  }
  const QString defaultName =
      QStringLiteral("%1_%2_edited.png").arg(base, pointCloudFloorLabel(floor));
  const QString initial =
      QDir(applicationDialogDirectory()).filePath(defaultName);

  QString chosen;
  if (editedPointCloudImageChooser_)
  {
    if (!editedPointCloudImageChooser_(initial, &chosen))
    {
      if (detail != nullptr)
      {
        *detail = QStringLiteral("已跳过编辑点云图另存");
      }
      return true;
    }
  }
  else
  {
    chosen = QFileDialog::getSaveFileName(
        this, QStringLiteral("保存编辑的点云图"), initial,
        QStringLiteral("PNG 图片 (*.png)"));
    if (chosen.isEmpty())
    {
      if (detail != nullptr)
      {
        *detail = QStringLiteral("已跳过编辑点云图另存");
      }
      return true;
    }
  }

  if (chosen.isEmpty())
  {
    if (detail != nullptr)
    {
      *detail = QStringLiteral("已跳过编辑点云图另存");
    }
    return true;
  }
  if (!chosen.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive))
  {
    chosen += QStringLiteral(".png");
  }

  QSaveFile file(chosen);
  if (!file.open(QIODevice::WriteOnly))
  {
    if (detail != nullptr)
    {
      *detail = QStringLiteral("编辑点云图保存失败：%1").arg(file.errorString());
    }
    return false;
  }
  {
    QImageWriter writer(&file, "png");
    if (!writer.write(target->image))
    {
      file.cancelWriting();
      if (detail != nullptr)
      {
        *detail = QStringLiteral("编辑点云图保存失败：%1").arg(writer.errorString());
      }
      return false;
    }
  }
  if (!file.commit())
  {
    if (detail != nullptr)
    {
      *detail = QStringLiteral("编辑点云图保存失败：%1").arg(file.errorString());
    }
    return false;
  }

  // Qt 5.12 的 PNG 写入器不落 QImageWriter::setText，因此按 pcd2grid 同款
  // sidecar JSON 保存世界坐标；重新导入 PNG 时自动读取同名 JSON。
  const QImage image = target->image;
  const QRectF worldRect = target->worldRect;
  const QString imageName = QFileInfo(chosen).fileName();
  const QString jsonPath =
      QFileInfo(chosen).dir().filePath(QFileInfo(chosen).completeBaseName() +
                                       QStringLiteral(".json"));
  const double resolution =
      image.width() > 0 ? worldRect.width() / static_cast<double>(image.width()) : 0.0;
  qint64 occupied = 0;
  for (int y = 0; y < image.height(); ++y)
  {
    const unsigned char* line = image.constScanLine(y);
    for (int x = 0; x < image.width(); ++x)
    {
      if (line[x * 4 + 3] != 0) ++occupied;
    }
  }
  QJsonObject metadata;
  metadata.insert(QStringLiteral("projection"),
                  QStringLiteral("XY; +X right, +Y up; Z is height; "
                                 "input unit assumed meters"));
  metadata.insert(QStringLiteral("width_px"), image.width());
  metadata.insert(QStringLiteral("height_px"), image.height());
  metadata.insert(QStringLiteral("resolution_m_per_pixel"), resolution);
  metadata.insert(QStringLiteral("scale_pixels_per_meter"),
                  resolution > 0.0 ? 1.0 / resolution : 0.0);
  metadata.insert(QStringLiteral("size_m"),
                  QJsonArray{worldRect.width(), worldRect.height()});
  metadata.insert(QStringLiteral("origin_lower_left_xy_m"),
                  QJsonArray{worldRect.x(), worldRect.y()});
  metadata.insert(QStringLiteral("image"), imageName);
  metadata.insert(QStringLiteral("occupied_pixels"), occupied);
  metadata.insert(QStringLiteral("schema_version"), 1);
  metadata.insert(QStringLiteral("generator"),
                  QJsonObject{{QStringLiteral("name"), QStringLiteral("ant_ui")}});
  QSaveFile jsonFile(jsonPath);
  QString jsonError;
  if (!jsonFile.open(QIODevice::WriteOnly))
  {
    jsonError = jsonFile.errorString();
  }
  else
  {
    const QByteArray bytes =
        QJsonDocument(metadata).toJson(QJsonDocument::Indented) + '\n';
    if (jsonFile.write(bytes) != bytes.size())
    {
      jsonError = jsonFile.errorString();
      jsonFile.cancelWriting();
    }
    else if (!jsonFile.commit())
    {
      jsonError = jsonFile.errorString();
    }
  }

  const QString displayPath = QDir::toNativeSeparators(chosen);
  if (detail != nullptr)
  {
    *detail = QStringLiteral("已另存编辑点云图：%1").arg(displayPath);
    if (jsonError.isEmpty())
    {
      *detail += QStringLiteral("（同名 JSON 已写入）");
    }
    else
    {
      *detail += QStringLiteral("（坐标 JSON 写入失败：%1）").arg(jsonError);
    }
  }
  logPointCloudFrame(
      QStringLiteral("已另存编辑点云图：%1 · 坐标 JSON %2")
          .arg(displayPath,
               jsonError.isEmpty() ? jsonPath : QStringLiteral("写入失败：%1").arg(jsonError)),
      QStringLiteral("点云图另存"));
  return true;
}

void JsonEditorPage::logEditedPointCloudImageOnOtherFloors()
{
  auto* canvas = editor_ != nullptr
                     ? editor_->findChild<forklift_nav::RvizEmbedWidget*>()
                     : nullptr;
  auto* layoutManager =
      editor_ != nullptr
          ? editor_->findChild<forklift_nav::EditorLayoutManager*>()
          : nullptr;
  if (canvas == nullptr || layoutManager == nullptr ||
      layoutManager->floorCombo() == nullptr)
  {
    return;
  }

  const int current = currentFloor();
  QSet<int> floors;
  floors.insert(forklift_nav::PointCloudManager::kAllFloors);
  auto* combo = layoutManager->floorCombo();
  for (int i = 0; i < combo->count(); ++i)
  {
    floors.insert(combo->itemData(i).toInt());
  }

  QList<int> editedFloors;
  for (int floor : floors)
  {
    if (floor == current)
    {
      continue;
    }
    if (canvas->importedPointCloudImagesUserModified(floor))
    {
      editedFloors.append(floor);
    }
  }
  if (editedFloors.isEmpty())
  {
    return;
  }
  std::sort(editedFloors.begin(), editedFloors.end());
  QStringList labels;
  labels.reserve(editedFloors.size());
  for (int floor : editedFloors)
  {
    labels.append(pointCloudFloorLabel(floor));
  }
  logPointCloudFrame(
      QStringLiteral("当前楼层没有已编辑的点云图，未提示另存；%1 有编辑图层，"
                     "切回该楼层再保存可另存 PNG")
          .arg(labels.join(QStringLiteral("、"))),
      QStringLiteral("点云图"));
}

void JsonEditorPage::finishSaveSuccessAndPromptImage(const QString& baseStatus)
{
  // 先发布保存结果：状态信号是同步的，PNG 对话框要等这条消息发出后才打开。
  status(baseStatus);

  QString imageDetail;
  saveEditedPointCloudImage(&imageDetail);
  if (!imageDetail.isEmpty())
  {
    status(baseStatus + QStringLiteral("；") + imageDetail);
  }
}

QString JsonEditorPage::saveSuccessStatusText() const
{
  if (fileScope_ == FileScope::Vehicle && vehicleTargetSet_)
  {
    return QStringLiteral("已保存到车体 %1").arg(displayVehicleTarget());
  }
  return QStringLiteral("已保存：%1").arg(currentDirectory());
}

void JsonEditorPage::onSwitchFileScopeTriggered()
{
  if (switchFileScopeAction_ == nullptr)
  {
    return;
  }
  if (fileScope_ == FileScope::Local)
  {
    switchToVehicleFile();
  }
  else
  {
    switchToLocalFile();
  }
}

void JsonEditorPage::switchToVehicleFile()
{
  if (fileScope_ == FileScope::Vehicle && vehicleTargetSet_)
  {
    return;
  }
  if (saving_ || uploadInFlight_ || attachingVehicleTarget_ || switchingFileScope_)
  {
    status(QStringLiteral("正在保存/回传车体，请稍候再切换文件来源"));
    return;
  }

  // 来源切换本身不要求连接车体：未连接时只切换模式、不选择目录。
  // 这样用户可以随时车体/本机来回切，真正写车体时再要求连接与目标。
  if (vehicleFs_ == nullptr || !vehicleLinked_)
  {
    switchingFileScope_ = true;
    updateSaveActionState();
    leaveVehicleSaveTarget(false);
    applyFileScope(FileScope::Vehicle);
    switchingFileScope_ = false;
    updateSaveActionState();
    status(QStringLiteral("已切换为车体文件（未连接车体：连接后可打开车体地图，"
                          "或切回本机再切回车体以选择目录）"));
    return;
  }

  switchingFileScope_ = true;
  updateSaveActionState();

  QString directory;
  if (!chooseVehicleDirectory(&directory, false))
  {
    switchingFileScope_ = false;
    updateSaveActionState();
    status(QStringLiteral("已取消切换文件来源"));
    return;
  }

  // 先把当前地图落到本机（新建无目录时由工具弹一次本机目录），
  // 保证随后上传的字节与界面内容一致。
  if (hasDocument())
  {
    QString stageError;
    if (!writeLocalSession(&stageError))
    {
      switchingFileScope_ = false;
      updateSaveActionState();
      status(stageError.isEmpty() ? QStringLiteral("保存当前地图失败") : stageError);
      return;
    }
  }

  attachingVehicleTarget_ = true;
  updateSaveActionState();
  status(QStringLiteral("正在读取车体目录…"));
  QPointer<JsonEditorPage> guard(this);
  readRemoteMapSnapshot(
      directory,
      [guard, directory](bool ok, const QHash<QString, QByteArray>& hashes,
                         const QString& error) {
        JsonEditorPage* page = guard.data();
        if (page == nullptr)
        {
          return;
        }
        page->attachingVehicleTarget_ = false;
        if (!ok)
        {
          page->switchingFileScope_ = false;
          page->updateSaveActionState();
          page->status(QStringLiteral("读取车体目录失败：%1").arg(error));
          return;
        }
        if (page->hasDocument() && !page->confirmVehicleTargetOverwrite(directory, hashes))
        {
          page->switchingFileScope_ = false;
          page->updateSaveActionState();
          page->status(QStringLiteral("已取消：文件来源未改变"));
          return;
        }
        if (page->hasDocument())
        {
          page->attachedLocalDirectory_ = page->currentDirectory();
        }
        page->commitVehicleTarget(directory, hashes);
        bool written = true;
        QString writeError;
        if (page->hasDocument())
        {
          // 切换车体也要求直接落盘：同步写完再报告切换完成。
          written = page->flushVehicleSaveTarget(&writeError);
        }
        page->switchingFileScope_ = false;
        page->updateSaveActionState();
        if (!page->hasDocument())
        {
          page->status(QStringLiteral("已切换为车体文件（未打开地图）"));
        }
        else if (written)
        {
          // 切换车体文件也属于一次保存：先报“已切换/已写入”，再提示另存点云图。
          page->finishSaveSuccessAndPromptImage(
              QStringLiteral("已切换为车体文件：%1（当前地图已写入车体）")
                  .arg(page->displayVehicleTarget()));
        }
        else
        {
          page->status(writeError.isEmpty()
                           ? QStringLiteral("已切换为车体文件，但当前地图写入未完成")
                           : writeError);
        }
      });
}

void JsonEditorPage::switchToLocalFile()
{
  if (fileScope_ == FileScope::Local)
  {
    return;
  }
  if (saving_ || uploadInFlight_ || attachingVehicleTarget_ || switchingFileScope_)
  {
    status(QStringLiteral("正在保存/回传车体，请稍候再切换文件来源"));
    return;
  }

  // 离线切到车体后没有目标，当前内容本来就是本机：直接切回来，不重复另存。
  if (!vehicleTargetSet_ && !remoteSource_)
  {
    applyFileScope(FileScope::Local);
    status(QStringLiteral("已切换为本机文件"));
    return;
  }

  if (vehicleTargetSet_ && hasPendingUploads())
  {
    const auto answer = QMessageBox::question(
        this, QStringLiteral("切换本机文件"),
        QStringLiteral("仍有未回传车体的改动。切换为本机文件后不会再自动补传，"
                       "改动只保留在本地缓存；重新打开同一车体地图仍可补传。\n\n"
                       "是否继续切换？"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
    {
      status(QStringLiteral("已取消切换文件来源"));
      return;
    }
  }

  switchingFileScope_ = true;
  updateSaveActionState();

  const bool hadDocument = hasDocument();
  QString localDirectory;
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (hadDocument)
  {
    if (editor == nullptr)
    {
      switchingFileScope_ = false;
      updateSaveActionState();
      status(QStringLiteral("编辑器不可用"));
      return;
    }
    if (!chooseLocalDirectory(&localDirectory))
    {
      switchingFileScope_ = false;
      updateSaveActionState();
      status(QStringLiteral("已取消切换文件来源"));
      return;
    }
    // 先确保当前缓存/本机目录里的字节是最新的，再另存本机副本；
    // 任一步失败都保持车体模式，旧目标和快照不动。
    QString saveError;
    if (!writeLocalSession(&saveError))
    {
      switchingFileScope_ = false;
      updateSaveActionState();
      status(saveError.isEmpty() ? QStringLiteral("保存当前地图失败") : saveError);
      return;
    }
    writingLocalSession_ = true;
    const bool copied = editor->saveSessionToDirectory(localDirectory, &saveError);
    writingLocalSession_ = false;
    if (!copied)
    {
      switchingFileScope_ = false;
      updateSaveActionState();
      status(saveError.isEmpty() ? QStringLiteral("另存本机副本失败") : saveError);
      return;
    }
  }

  bool flushOk = true;
  QString flushError;
  if (vehicleTargetSet_)
  {
    // 切走前同步把旧目标写完；失败仍允许切本机（本机副本已落盘），但明确提示。
    flushOk = flushVehicleSaveTarget(&flushError);
  }
  // 无论是否有目标都清一次车体字段，确保 remoteSource_/旧目标不会残留。
  leaveVehicleSaveTarget(false);

  applyFileScope(FileScope::Local);
  switchingFileScope_ = false;
  updateSaveActionState();
  if (!flushOk)
  {
    // 旧车体目标未写完不算一次成功保存，不弹点云图另存；本机副本已落盘。
    status(flushError.isEmpty()
               ? QStringLiteral("已切换为本机文件，但旧车体改动未全部写回（已暂存本地）")
               : QStringLiteral("已切换为本机文件，但旧车体改动未全部写回：%1").arg(flushError));
    return;
  }
  if (!hadDocument)
  {
    status(QStringLiteral("已切换为本机文件（未打开地图）"));
    return;
  }
  // 切本机时当前地图已另存为本机副本：先报保存结果，再提示另存编辑点云图。
  finishSaveSuccessAndPromptImage(
      QStringLiteral("已切换为本机文件：%1（保存只写本机）").arg(currentDirectory()));
}

bool JsonEditorPage::chooseVehicleDirectory(QString* directory, bool forMapImport)
{
  QString initial = remoteDirectory_;
  if (initial.isEmpty())
  {
    initial = QSettings().value(QStringLiteral("link/vehicleFileDir")).toString();
  }

  QString chosen;
  if (vehicleDirectoryChooser_)
  {
    if (!vehicleDirectoryChooser_(initial, &chosen))
    {
      return false;
    }
  }
  else
  {
    if (vehicleFs_ == nullptr)
    {
      status(QStringLiteral("车体文件服务不可用（未连接车体）"));
      return false;
    }
    const auto purpose = forMapImport
                             ? ui::VehicleFileBrowserDialog::Purpose::ImportMap
                             : ui::VehicleFileBrowserDialog::Purpose::SelectDirectory;
    ui::VehicleFileBrowserDialog dialog(vehicleFs_, purpose, initial, this);
    if (dialog.exec() != QDialog::Accepted)
    {
      return false;
    }
    chosen = dialog.importPath();
    QSettings().setValue(QStringLiteral("link/vehicleFileDir"), dialog.currentDirectory());
  }
  if (directory != nullptr)
  {
    *directory = chosen;
  }
  return true;
}

bool JsonEditorPage::chooseLocalDirectory(QString* directory)
{
  QSettings settings;
  // 每次打开地图/另存为都从 exe 目录开始，不再沿用上次目录；
  // 选择结果仍记录，供其他导入/导出入口作为参考。
  const QString initial = applicationDialogDirectory();

  QString chosen;
  if (localDirectoryChooser_)
  {
    if (!localDirectoryChooser_(initial, &chosen))
    {
      return false;
    }
  }
  else
  {
    chosen = QFileDialog::getExistingDirectory(
        this, QStringLiteral("选择本机 JSON v2 地图目录"), initial);
    if (chosen.isEmpty())
    {
      return false;
    }
    settings.setValue(QStringLiteral("deployTool/lastDirectory"), chosen);
  }
  if (directory != nullptr)
  {
    *directory = chosen;
  }
  return true;
}

bool JsonEditorPage::chooseLocalFile(QString* path)
{
  QSettings settings;
  const QString initial = applicationDialogDirectory();

  QString chosen;
  if (localFileChooser_)
  {
    QStringList paths;
    if (!localFileChooser_(initial, &paths) || paths.isEmpty())
    {
      return false;
    }
    chosen = paths.first();
  }
  else
  {
    if (pointCloudImageImportPngOnly())
    {
      chosen = QFileDialog::getOpenFileName(
          this, QStringLiteral("选择 pcd转png 生成的 PNG 点云图"), initial,
          QStringLiteral("pcd转png 点云图 (*.png);;所有文件 (*)"));
    }
    else
    {
      const QString imagePatterns =
          ant_ui::view::pointCloudRasterImagePatterns().join(QLatin1Char(' '));
      chosen = QFileDialog::getOpenFileName(
          this, QStringLiteral("选择本机点云/点云图文件"), initial,
          QStringLiteral("点云/点云图 (*.pcd *.ply %1 *.json);;所有文件 (*)")
              .arg(imagePatterns));
    }
    if (chosen.isEmpty())
    {
      return false;
    }
    settings.setValue(QStringLiteral("deployTool/lastPointCloudDirectory"),
                      QFileInfo(chosen).absolutePath());
  }
  if (path != nullptr)
  {
    *path = chosen;
  }
  return true;
}

bool JsonEditorPage::chooseVehicleFile(QString* path)
{
  if (vehicleFs_ == nullptr)
  {
    status(QStringLiteral("车体文件服务不可用（未连接车体）"));
    return false;
  }
  QString initial = remoteDirectory_;
  if (initial.isEmpty())
  {
    initial = QSettings().value(QStringLiteral("link/vehicleFileDir")).toString();
  }

  QString chosen;
  if (vehicleFileChooser_)
  {
    if (!vehicleFileChooser_(initial, &chosen))
    {
      return false;
    }
  }
  else
  {
    ui::VehicleFileBrowserDialog dialog(
        vehicleFs_, ui::VehicleFileBrowserDialog::Purpose::ImportPointCloud, initial, this);
    if (dialog.exec() != QDialog::Accepted)
    {
      return false;
    }
    chosen = dialog.importPath();
    QSettings().setValue(QStringLiteral("link/vehicleFileDir"), dialog.currentDirectory());
  }
  if (chosen.isEmpty())
  {
    status(QStringLiteral("未选择车体点云/点云图文件"));
    return false;
  }
  if (path != nullptr)
  {
    *path = chosen;
  }
  return true;
}

void JsonEditorPage::setFileLocationChooser(FileLocationChooser chooser)
{
  fileLocationChooser_ = std::move(chooser);
}

void JsonEditorPage::setMapImportChooser(MapImportChooser chooser)
{
  mapImportChooser_ = std::move(chooser);
}

void JsonEditorPage::setMapArchiveSaveChooser(MapArchiveSaveChooser chooser)
{
  mapArchiveSaveChooser_ = std::move(chooser);
}

QString JsonEditorPage::archiveBaseName(const QString& nameOrPath)
{
  QString base = QFileInfo(QDir::fromNativeSeparators(nameOrPath)).completeBaseName();
  if (base.isEmpty())
  {
    base = QFileInfo(QDir::fromNativeSeparators(nameOrPath)).fileName();
  }
  if (base.isEmpty())
  {
    base = QStringLiteral("map");
  }
  for (const QChar invalid : QStringLiteral("\\/:*?\"<>|"))
  {
    base.replace(invalid, QLatin1Char('_'));
  }
  return base;
}

QString JsonEditorPage::withZipSuffix(const QString& name)
{
  const QString trimmed = name.trimmed();
  if (trimmed.isEmpty())
  {
    return {};
  }
  if (trimmed.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive))
  {
    return trimmed;
  }
  return trimmed + QStringLiteral(".zip");
}

QString JsonEditorPage::mapImportDirectoryFor(const QByteArray& zipBytes)
{
  const QByteArray key =
      QCryptographicHash::hash(zipBytes, QCryptographicHash::Sha256).toHex().left(16);
  return QDir(cacheRootPath()).filePath(
      QStringLiteral("map-imports/%1").arg(QString::fromLatin1(key)));
}

void JsonEditorPage::reportVehicleRequired(const QString& action)
{
  // 统一走提示窗（MainWindow 的控制器负责弹「未连接车体」），同时给状态栏一行说明；
  // 不发起任何文件服务请求，也不改变当前地图/保存状态。
  emit vehicleConnectionPromptRequested();
  status(QStringLiteral("未连接车体：%1需要连接车体后进行（已弹出连接提示）").arg(action));
}

bool JsonEditorPage::vehicleFileServiceReady(const QString& action)
{
  if (vehicleFs_ != nullptr && vehicleLinked_)
  {
    return true;
  }
  reportVehicleRequired(action);
  return false;
}

bool JsonEditorPage::chooseFileLocation(FileScope defaultScope, FileScope* chosen,
                                       const QString& title)
{
  if (fileLocationChooser_)
  {
    FileScope picked = defaultScope;
    if (!fileLocationChooser_(defaultScope, &picked))
    {
      return false;
    }
    if (chosen != nullptr)
    {
      *chosen = picked;
    }
    return true;
  }

  // 默认交互：三态按钮框（车体文件 / 本机文件 / 取消），默认选中上次的位置。
  QMessageBox box(this);
  box.setIcon(QMessageBox::Question);
  box.setWindowTitle(title);
  box.setText(QStringLiteral("请选择文件位置："));
  box.setInformativeText(QStringLiteral(
      "车体文件 = 读写车体上的文件（需要已连接车体）；\n"
      "本机文件 = 读写本机磁盘。"));
  auto* vehicleButton = box.addButton(QStringLiteral("车体文件"), QMessageBox::AcceptRole);
  auto* localButton = box.addButton(QStringLiteral("本机文件"), QMessageBox::AcceptRole);
  box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
  QPushButton* defaultButton =
      defaultScope == FileScope::Vehicle ? qobject_cast<QPushButton*>(vehicleButton)
                                         : qobject_cast<QPushButton*>(localButton);
  box.setDefaultButton(defaultButton);
  box.exec();
  if (box.clickedButton() == vehicleButton)
  {
    if (chosen != nullptr)
    {
      *chosen = FileScope::Vehicle;
    }
    return true;
  }
  if (box.clickedButton() == localButton)
  {
    if (chosen != nullptr)
    {
      *chosen = FileScope::Local;
    }
    return true;
  }
  return false;
}

bool JsonEditorPage::chooseLocalMapFormat(bool* archive)
{
  QMessageBox box(this);
  box.setIcon(QMessageBox::Question);
  box.setWindowTitle(QStringLiteral("导入地图"));
  box.setText(QStringLiteral("本机地图的来源形式："));
  box.setInformativeText(
      QStringLiteral("压缩包 = 选择单个 .zip（推荐，内部是平铺的六个 JSON）；\n"
                     "目录 = 选择含六个 JSON 的旧目录。"));
  auto* archiveButton = box.addButton(QStringLiteral("压缩包"), QMessageBox::AcceptRole);
  auto* directoryButton = box.addButton(QStringLiteral("目录"), QMessageBox::AcceptRole);
  box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
  const bool preferArchive = archive != nullptr && *archive;
  box.setDefaultButton(preferArchive ? qobject_cast<QPushButton*>(archiveButton)
                                     : qobject_cast<QPushButton*>(directoryButton));
  box.exec();
  if (box.clickedButton() == archiveButton)
  {
    if (archive != nullptr)
    {
      *archive = true;
    }
    return true;
  }
  if (box.clickedButton() == directoryButton)
  {
    if (archive != nullptr)
    {
      *archive = false;
    }
    return true;
  }
  return false;
}

JsonEditorPage::MapImportRequest JsonEditorPage::defaultMapImportRequest() const
{
  MapImportRequest request;
  request.location = preferredFileScope_;
  request.archive = preferredMapArchive_;
  // 上次的位置沿用 QSettings 里的记录，让文件对话框回到上次的目录；
  // 没有记录时从 exe 目录开始（与旧的本机导入行为一致）。
  request.localPath =
      QSettings().value(QStringLiteral("deployTool/lastArchiveDirectory")).toString();
  if (request.localPath.isEmpty() || !QDir(request.localPath).exists())
  {
    request.localPath = applicationDialogDirectory();
  }
  request.remotePath =
      QSettings().value(QStringLiteral("link/lastVehicleMapPath")).toString();
  return request;
}

JsonEditorPage::MapArchiveSaveRequest JsonEditorPage::defaultSaveRequest() const
{
  MapArchiveSaveRequest request;
  request.location = preferredFileScope_;

  // 保存地图的文件名固定为 map + 本地年月日时分秒，例如 map20261215_132102.zip；
  // 不再沿用上次压缩包名或当前地图目录名。
  request.archiveName = defaultMapArchiveFileName();

  // 本机默认路径：上次保存目录 > exe 目录，文件名 map<时间>.zip。
  QString lastDirectory =
      QSettings().value(QStringLiteral("deployTool/lastArchiveDirectory")).toString();
  if (lastDirectory.isEmpty() || !QDir(lastDirectory).exists())
  {
    lastDirectory = applicationDialogDirectory();
  }
  request.localPath = QDir(lastDirectory).filePath(request.archiveName);

  // 车体默认目录：当前目标 > 上次浏览的目录 > MAPS/load（车体统一地图目录）。
  QString vehicleDirectory = remoteDirectory_;
  if (vehicleDirectory.isEmpty())
  {
    vehicleDirectory = QSettings().value(QStringLiteral("link/vehicleFileDir")).toString();
  }
  if (vehicleDirectory.isEmpty())
  {
    vehicleDirectory = QStringLiteral("MAPS/load");
  }
  request.remoteDirectory = vehicleDirectory;
  return request;
}

bool JsonEditorPage::chooseSaveTarget(MapArchiveSaveRequest* request, bool* cancelled)
{
  if (cancelled != nullptr)
  {
    *cancelled = true;
  }
  if (request == nullptr)
  {
    return false;
  }
  if (mapArchiveSaveChooser_)
  {
    MapArchiveSaveRequest picked = *request;
    if (!mapArchiveSaveChooser_(*request, &picked))
    {
      return false;
    }
    *request = picked;
    return true;
  }

  // 需求 1：生产默认路径每次保存都先问「车体 / 本机」，默认选中上次位置。
  // 宿主/测试注入 MapArchiveSaveChooser 时由注入方自行决定位置，不再多弹一层。
  FileScope location = request->location;
  if (!chooseFileLocation(request->location, &location,
                          QStringLiteral("保存地图压缩包")))
  {
    return false;
  }
  request->location = location;

  if (request->location == FileScope::Local)
  {
    const QString fallbackName = request->archiveName.isEmpty()
                                     ? defaultMapArchiveFileName()
                                     : withZipSuffix(request->archiveName);
    const QString initial = request->localPath.isEmpty()
                                ? QDir(applicationDialogDirectory()).filePath(fallbackName)
                                : request->localPath;
    const QString chosen = QFileDialog::getSaveFileName(
        this, QStringLiteral("保存地图压缩包"), initial,
        QStringLiteral("地图压缩包 (*.zip)"));
    if (chosen.isEmpty())
    {
      return false;
    }
    // 覆盖由系统对话框自己确认；这里只保证后缀是 .zip。
    request->localPath = withZipSuffix(chosen);
    return true;
  }

  // 车体：先选目录（只选目录），再输入文件名。
  if (!vehicleFileServiceReady(QStringLiteral("保存到车体")))
  {
    // 不是用户取消：未连接车体的提示已经发出，别再用「已取消保存」盖掉。
    if (cancelled != nullptr)
    {
      *cancelled = false;
    }
    return false;
  }
  if (vehicleFs_ == nullptr)
  {
    if (cancelled != nullptr)
    {
      *cancelled = false;
    }
    return false;
  }
  QString directory = request->remoteDirectory;
  {
    ui::VehicleFileBrowserDialog dialog(
        vehicleFs_, ui::VehicleFileBrowserDialog::Purpose::SaveMapArchive, directory, this);
    if (dialog.exec() != QDialog::Accepted)
    {
      return false;
    }
    directory = dialog.importPath();
    QSettings().setValue(QStringLiteral("link/vehicleFileDir"), dialog.currentDirectory());
  }
  const QString shownDirectory =
      directory.isEmpty() ? QStringLiteral("车体 fs_root 根目录") : directory;
  bool ok = false;
  const QString typed = QInputDialog::getText(
      this, QStringLiteral("保存地图压缩包"),
      QStringLiteral("文件名（保存到车体 %1）：").arg(shownDirectory), QLineEdit::Normal,
      withZipSuffix(archiveBaseName(request->archiveName)), &ok);
  if (!ok || typed.trimmed().isEmpty())
  {
    return false;
  }
  // 车体只写一个文件：文件名不能带路径分隔符。
  QString safe = withZipSuffix(typed.trimmed());
  safe.replace(QLatin1Char('/'), QLatin1Char('_'));
  safe.replace(QLatin1Char('\\'), QLatin1Char('_'));
  request->remoteDirectory = directory;
  request->archiveName = safe;
  return true;
}

bool JsonEditorPage::chooseMapImportTarget(MapImportRequest* request)
{
  if (request == nullptr)
  {
    return false;
  }
  if (mapImportChooser_)
  {
    MapImportRequest picked = *request;
    if (!mapImportChooser_(*request, &picked))
    {
      return false;
    }
    *request = picked;
    return true;
  }

  // 1) 先选位置：车体 / 本机 / 取消（默认上次）。
  FileScope location = request->location;
  if (!chooseFileLocation(request->location, &location, QStringLiteral("导入地图")))
  {
    return false;
  }
  request->location = location;

  // 2) 车体：文件浏览器现在同时支持目录与 .zip。
  if (location == FileScope::Vehicle)
  {
    if (!vehicleFileServiceReady(QStringLiteral("从车体导入地图")))
    {
      return false;
    }
    QString initial = remoteDirectory_;
    if (initial.isEmpty())
    {
      initial = QSettings().value(QStringLiteral("link/vehicleFileDir")).toString();
    }
    QString chosen;
    if (vehicleDirectoryChooser_)
    {
      if (!vehicleDirectoryChooser_(initial, &chosen))
      {
        return false;
      }
    }
    else
    {
      ui::VehicleFileBrowserDialog dialog(
          vehicleFs_, ui::VehicleFileBrowserDialog::Purpose::ImportMap, initial, this);
      if (dialog.exec() != QDialog::Accepted)
      {
        return false;
      }
      chosen = dialog.importPath();
      QSettings().setValue(QStringLiteral("link/vehicleFileDir"), dialog.currentDirectory());
    }
    // 车体文件浏览器允许选根目录（空字符串）——那是“目录形式”的合法目标。
    request->remotePath = chosen;
    request->archive = chosen.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive);
    return true;
  }

  // 3) 本机：先问「压缩包 / 目录」。
  bool archive = request->archive;
  if (!chooseLocalMapFormat(&archive))
  {
    return false;
  }
  request->archive = archive;
  if (archive)
  {
    // 起始目录：本机默认路径是文件时取其所在目录，是目录时直接用它。
    QString startDirectory;
    if (!request->localPath.isEmpty())
    {
      const QFileInfo info(request->localPath);
      startDirectory = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
    }
    if (startDirectory.isEmpty() || !QDir(startDirectory).exists())
    {
      startDirectory = applicationDialogDirectory();
    }
    const QString chosen = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择地图压缩包"), startDirectory,
        QStringLiteral("地图压缩包 (*.zip)"));
    if (chosen.isEmpty())
    {
      return false;
    }
    request->localPath = chosen;
    QSettings().setValue(QStringLiteral("deployTool/lastArchiveDirectory"),
                         QFileInfo(chosen).absolutePath());
    return true;
  }
  QString directory;
  if (!chooseLocalDirectory(&directory))
  {
    return false;
  }
  request->localPath = directory;
  return true;
}

bool JsonEditorPage::loadMapFromArchiveBytes(const QByteArray& bytes, bool remote,
                                             const QString& displayPath, QString* error)
{
  const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();
  if (mapFiles.size() < 2)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("内部错误：地图文件清单不完整");
    }
    return false;
  }
  const QStringList required = {mapFiles.at(0), mapFiles.at(1)};
  QStringList optional;
  for (int i = 2; i < mapFiles.size(); ++i)
  {
    optional.append(mapFiles.at(i));
  }

  // 解压目录按 zip 内容哈希命名：同一份 zip 反复导入复用同一个目录；
  // 只写白名单文件名，zip 内的目录层级全部丢弃（防 zip-slip）。
  //
  // 固定目录里可能还留着上一次导入的文件。若其中某个文件正被别的进程打开
  // （资源管理器预览、杀毒扫描、另一个 ANT 实例…），QFile::remove 会失败，
  // 不能因此让「重新导入同一张图」永远失败：先完整解到同级的独占目录，再把
  // 固定目录改名挪开并把自己换上去；挪不开就保留旧目录，本次直接用独占目录。
  const QString canonicalDirectory = mapImportDirectoryFor(bytes);
  const QFileInfo canonicalInfo(canonicalDirectory);
  const QString importRoot = canonicalInfo.absolutePath();
  const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
  const QString stagingDirectory =
      QDir(importRoot).filePath(QStringLiteral("%1-%2").arg(canonicalInfo.fileName(), token));
  QString directory = stagingDirectory;
  QString extractError;
  if (!storage::extractZipArchiveEntries(bytes, required, optional, stagingDirectory, &extractError))
  {
    QDir(stagingDirectory).removeRecursively();
    if (error != nullptr)
    {
      *error = extractError;
    }
    return false;
  }

  bool installedAtCanonical = false;
  if (!QFileInfo::exists(canonicalDirectory))
  {
    installedAtCanonical = QDir().rename(stagingDirectory, canonicalDirectory);
  }
  else
  {
    // 目录本身被占用时连改名也会失败（Windows 上目录内有打开的句柄就改不了名）。
    // 改名成功说明旧目录已无人占用，可以安全清掉它、把解压好的目录换到固定位置。
    const QString previousDirectory =
        QDir(importRoot).filePath(QStringLiteral(".%1-old-%2").arg(canonicalInfo.fileName(), token));
    if (QDir().rename(canonicalDirectory, previousDirectory))
    {
      if (QDir().rename(stagingDirectory, canonicalDirectory))
      {
        installedAtCanonical = true;
        QDir(previousDirectory).removeRecursively();
      }
      else
      {
        QDir().rename(previousDirectory, canonicalDirectory);
      }
    }
  }
  if (installedAtCanonical)
  {
    directory = canonicalDirectory;
  }

  // 失败时保留当前地图不变：loadDirectoryIntoEditor 只在解析成功后才替换文档。
  if (!loadDirectoryIntoEditor(directory, error))
  {
    QDir(directory).removeRecursively();
    return false;
  }

  // 成功：不再保留旧的车体六文件目录目标（新的落盘模型只写单个 zip）。
  leaveVehicleSaveTarget(false);
  remoteSource_ = remote;
  if (remote)
  {
    remoteFs_ = vehicleFs_;
  }
  cacheDirectory_ = directory;
  attachedLocalDirectory_ = directory;
  pendingQueueDirectory_ = directory;
  vehicleTargetSet_ = false;
  fileScope_ = remote ? FileScope::Vehicle : FileScope::Local;
  preferredFileScope_ = fileScope_;
  preferredMapArchive_ = true;
  lastArchiveBaseName_ = archiveBaseName(displayPath);

  int fileCount = 0;
  for (const QString& name : mapFiles)
  {
    if (QFileInfo::exists(QDir(directory).filePath(name)))
    {
      ++fileCount;
    }
  }
  const QString shown = displayPath.isEmpty() ? archiveBaseName(displayPath) : displayPath;
  if (remote)
  {
    status(QStringLiteral("已从车体导入地图压缩包 %1（%2 个文件）").arg(shown).arg(fileCount));
    logVehicleAssetLoad(QStringLiteral("导入车体地图压缩包"), shown, false);
  }
  else
  {
    status(QStringLiteral("已导入地图压缩包 %1（%2 个文件）").arg(shown).arg(fileCount));
  }
  return true;
}

bool JsonEditorPage::openMapArchiveFromLocal(const QString& zipPath, QString* error)
{
  const QString path = QDir::fromNativeSeparators(zipPath);
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法读取地图压缩包：%1（%2）").arg(path, file.errorString());
    }
    return false;
  }
  if (file.size() > storage::kZipMaxArchiveBytes)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("地图压缩包过大：%1（上限 %2 MiB）")
                   .arg(QFileInfo(path).fileName())
                   .arg(storage::kZipMaxArchiveBytes / (1024 * 1024));
    }
    return false;
  }
  const QByteArray bytes = file.readAll();
  file.close();
  if (bytes.isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("地图压缩包为空：%1").arg(path);
    }
    return false;
  }
  return loadMapFromArchiveBytes(bytes, false, QFileInfo(path).fileName(), error);
}

void JsonEditorPage::openZipFromVehicleAsync(
    ant_ui::view::RemoteVehicleFs* fs, const QString& remoteZipPath,
    std::function<void(bool ok, const QString& error)> callback)
{
  if (fs == nullptr)
  {
    const QString message = QStringLiteral("车体文件服务不可用");
    if (callback)
    {
      callback(false, message);
    }
    return;
  }
  QPointer<JsonEditorPage> guard(this);
  fs->readAsync(remoteZipPath, [guard, remoteZipPath, callback](bool ok, const QByteArray& data,
                                                               const QString& readError) {
    JsonEditorPage* page = guard.data();
    if (page == nullptr)
    {
      return;
    }
    if (!ok)
    {
      const QString message = QStringLiteral("读取车体地图压缩包失败：%1").arg(readError);
      page->status(message);
      if (callback)
      {
        callback(false, message);
      }
      return;
    }
    if (data.isEmpty())
    {
      const QString message = QStringLiteral("车体地图压缩包为空：%1").arg(remoteZipPath);
      page->status(message);
      if (callback)
      {
        callback(false, message);
      }
      return;
    }
    QString loadError;
    const bool loaded =
        page->loadMapFromArchiveBytes(data, true, remoteZipPath, &loadError);
    if (callback)
    {
      callback(loaded, loadError);
    }
  });
}

QString JsonEditorPage::stashPendingZip(const QString& name, const QByteArray& bytes,
                                         QString* error) const
{
  const QString directory =
      QDir(cacheRootPath()).filePath(QStringLiteral("pending-zips"));
  if (!QDir().mkpath(directory))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法创建待回传目录：%1").arg(directory);
    }
    return {};
  }
  QString fileName = withZipSuffix(archiveBaseName(name));
  for (const QChar invalid : QStringLiteral("\\/:*?\"<>|"))
  {
    fileName.replace(invalid, QLatin1Char('_'));
  }
  const QString path = QDir(directory).filePath(fileName);
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("暂存地图压缩包失败：%1（%2）").arg(path, file.errorString());
    }
    return {};
  }
  return path;
}

bool JsonEditorPage::saveInteractive(QString* error)
{
  // 重入保护：按钮/快捷键/站点页保存可能连着触发。
  if (saving_ || zipSaveInFlight_)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("正在保存，请稍候…");
    }
    return false;
  }
  if (attachingVehicleTarget_ || switchingFileScope_)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("正在切换/读取车体文件来源，请稍候…");
    }
    return false;
  }
  if (uploadInFlight_)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("正在回传车体，请稍候…");
    }
    return false;
  }

  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (editor == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("编辑器不可用");
    }
    return false;
  }
  if (!editor->isDocumentWritable())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("尚未打开地图");
    }
    return false;
  }
  // 站点属性页可能还停在编辑态：先把草稿写回内存，再选择目标。
  if (stationPanel_ != nullptr && !stationPanel_->commitPendingEdit())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("站点属性保存失败");
    }
    return false;
  }

  // 选择目标期间按住 saving_：文件对话框/车体浏览器是嵌套事件循环，
  // 期间再按 Ctrl+S 必须被上面的重入检查挡住，不能叠加第二个窗口。
  saving_ = true;
  MapArchiveSaveRequest request = defaultSaveRequest();
  bool cancelled = true;
  const bool chosen = chooseSaveTarget(&request, &cancelled);
  saving_ = false;
  if (!chosen)
  {
    // 用户主动取消：不写盘、不改地图状态（保持 dirty）；
    // 未连接车体等具体原因已经由 chooseSaveTarget 发布，不再覆盖。
    if (cancelled)
    {
      status(QStringLiteral("已取消保存"));
    }
    updateSaveActionState();
    return false;
  }
  return saveMapArchive(request, error);
}

bool JsonEditorPage::saveMapArchive(const MapArchiveSaveRequest& request, QString* error)
{
  // 宿主直接调用本方法时的重入保护（saveInteractive 已经检查过一次）。
  if (saving_ || zipSaveInFlight_)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("正在保存，请稍候…");
    }
    return false;
  }
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (editor == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("编辑器不可用");
    }
    return false;
  }
  if (!editor->isDocumentWritable())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("尚未打开地图");
    }
    return false;
  }

  // 目标校验：本机要有文件名，车体要有连接 + 文件名；未连接直接走提示窗。
  const QString archiveName = withZipSuffix(
      request.archiveName.isEmpty() ? defaultMapArchiveFileName() : request.archiveName);
  bool remote = request.location == FileScope::Vehicle;
  if (remote)
  {
    if (!vehicleFileServiceReady(QStringLiteral("保存到车体")))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("未连接车体：请连接车体后保存，或改为保存到本机");
      }
      return false;
    }
    if (vehicleFs_ == nullptr)
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("车体文件服务不可用");
      }
      return false;
    }
  }
  else if (request.localPath.trimmed().isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("未选择保存路径");
    }
    return false;
  }

  // 1) 暂存：把当前内存地图完整写成六个 JSON（工作区标记 clean）。
  //    用 writingLocalSession_ 包住，避免 mapDirectoryChanged 误清来源/目标。
  const QString baseName = archiveBaseName(archiveName);
  const QString cacheRoot = cacheRootPath();
  const QString stagingDirectory =
      QDir(cacheRoot)
          .filePath(QStringLiteral("map-saves/%1-%2")
                        .arg(baseName,
                             QUuid::createUuid().toString(QUuid::WithoutBraces).left(8)));
  if (!QDir().mkpath(stagingDirectory))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法创建保存暂存目录：%1").arg(stagingDirectory);
    }
    return false;
  }
  QString saveError;
  writingLocalSession_ = true;
  // logOperation=false：最终的“保存地图压缩包”由页面写一条，避免六文件日志噪声。
  const bool staged = editor->saveSessionToDirectory(stagingDirectory, &saveError, false);
  writingLocalSession_ = false;
  if (!staged)
  {
    QDir(stagingDirectory).removeRecursively();
    if (error != nullptr)
    {
      *error = saveError.isEmpty() ? QStringLiteral("保存失败（详见操作日志）") : saveError;
    }
    return false;
  }

  // 2) 打包：六个 JSON 平铺进一个 zip。
  const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();
  QByteArray archive;
  QString zipError;
  if (!storage::zipFilesFromDirectory(stagingDirectory, mapFiles, &archive, &zipError))
  {
    QDir(stagingDirectory).removeRecursively();
    if (error != nullptr)
    {
      *error = zipError;
    }
    return false;
  }

  lastArchiveBaseName_ = baseName;
  preferredFileScope_ = request.location;

  // 3) 本机：QSaveFile 原子写用户路径（覆盖由系统对话框确认）。
  if (!remote)
  {
    const QString path = withZipSuffix(request.localPath.trimmed());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(archive) != archive.size() ||
        !file.commit())
    {
      const QString message =
          QStringLiteral("写入地图压缩包失败：%1（%2）").arg(path, file.errorString());
      status(message);
      if (error != nullptr)
      {
        *error = message;
      }
      return false;
    }
    QSettings().setValue(QStringLiteral("deployTool/lastArchiveDirectory"),
                         QFileInfo(path).absolutePath());
    QSettings().setValue(QStringLiteral("deployTool/lastMapArchivePath"), path);
    // 显式保存到本机后不再保留旧车体六文件目标，也不再是“车体来源”。
    leaveVehicleSaveTarget(false);
    remoteSource_ = false;
    fileScope_ = FileScope::Local;
    cacheDirectory_ = stagingDirectory;
    attachedLocalDirectory_ = stagingDirectory;
    pendingQueueDirectory_ = stagingDirectory;
    logVehicleSave(QStringLiteral("保存地图压缩包"),
                   QStringLiteral("位置: 本机；文件: %1；大小: %2 字节")
                       .arg(path)
                       .arg(archive.size()),
                   false);
    finishSaveSuccessAndPromptImage(
        QStringLiteral("已保存地图压缩包：%1").arg(path));
    return true;
  }

  // 4) 车体：单个文件的异步写（先 stat 判存在，再由用户确认覆盖）。
  const QString remoteDirectory = request.remoteDirectory;
  const QString remotePath = remoteDirectory.isEmpty() ? archiveName
                                                       : remoteDirectory + QLatin1Char('/') + archiveName;
  auto* fs = vehicleFs_;
  zipSaveInFlight_ = true;
  updateSaveActionState();
  status(QStringLiteral("正在保存地图压缩包到车体 %1…").arg(remotePath));

  QPointer<JsonEditorPage> guard(this);
  const auto finishFailure = [guard, remotePath, archiveName, archive](const QString& message) {
    JsonEditorPage* page = guard.data();
    if (page == nullptr)
    {
      return;
    }
    // 车体写失败/断线：把 zip 暂存到本地 pending-zips，供用户重连后手工回传。
    QString stashError;
    const QString stashed = page->stashPendingZip(archiveName, archive, &stashError);
    page->zipSaveInFlight_ = false;
    page->updateSaveActionState();
    QString full = message;
    if (!stashed.isEmpty())
    {
      full += QStringLiteral("；压缩包已暂存：%1").arg(stashed);
    }
    else if (!stashError.isEmpty())
    {
      full += QStringLiteral("；%1").arg(stashError);
    }
    page->status(full);
    page->logVehicleSave(QStringLiteral("保存地图压缩包到车体失败"),
                         QStringLiteral("目标: %1；%2").arg(remotePath, full), true);
  };

  fs->statAsync(remotePath, [guard, fs, remotePath, archive, finishFailure](
                                bool ok, const view::FileEntry& entry,
                                const QString& statError) {
    JsonEditorPage* page = guard.data();
    if (page == nullptr)
    {
      return;
    }
    QByteArray expectedHash;
    if (ok)
    {
      // 目标已存在：先确认覆盖，并带当前哈希做并发冲突检测。
      const auto answer = QMessageBox::question(
          page, QStringLiteral("确认覆盖"),
          QStringLiteral("车体上已存在 %1（%2 字节），是否覆盖？")
              .arg(remotePath)
              .arg(entry.size),
          QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
      if (answer != QMessageBox::Yes)
      {
        page->zipSaveInFlight_ = false;
        page->updateSaveActionState();
        page->status(QStringLiteral("已取消保存：车体文件未覆盖"));
        return;
      }
      expectedHash = entry.sha256;
    }
    else if (!view::isNotFoundError(statError))
    {
      finishFailure(QStringLiteral("读取车体目标失败：%1").arg(statError));
      return;
    }

    page->status(QStringLiteral("正在写入车体地图压缩包 %1…").arg(remotePath));
    fs->writeAtomicallyAsync(
        remotePath, archive, expectedHash,
        [guard, remotePath, archive, finishFailure](bool writeOk, const QString& writeError) {
          JsonEditorPage* donePage = guard.data();
          if (donePage == nullptr)
          {
            return;
          }
          donePage->zipSaveInFlight_ = false;
          if (!writeOk)
          {
            finishFailure(writeError.isEmpty()
                              ? QStringLiteral("写入车体失败")
                              : QStringLiteral("写入车体失败：%1").arg(writeError));
            return;
          }
          // 成功后不再保留旧六文件目标；来源/默认值记为车体。
          donePage->leaveVehicleSaveTarget(false);
          donePage->remoteSource_ = true;
          donePage->fileScope_ = FileScope::Vehicle;
          donePage->cacheDirectory_ = donePage->currentDirectory();
          donePage->attachedLocalDirectory_ = donePage->cacheDirectory_;
          donePage->pendingQueueDirectory_ = donePage->cacheDirectory_;
          donePage->updateSaveActionState();
          donePage->logVehicleSave(
              QStringLiteral("保存地图压缩包"),
              QStringLiteral("位置: 车体；文件: %1；大小: %2 字节")
                  .arg(remotePath)
                  .arg(archive.size()),
              false);
          donePage->finishSaveSuccessAndPromptImage(
              QStringLiteral("已保存地图压缩包到车体：%1").arg(remotePath));
        });
  });
  return true;
}

QString JsonEditorPage::cacheVehicleFileContent(const QString& remotePath,
                                                const QByteArray& content, QString* error)
{
  QString suffix = QFileInfo(remotePath).suffix().toLower();
  if (suffix.isEmpty())
  {
    suffix = QStringLiteral("bin");
  }
  const QString hash = QString::fromLatin1(
      QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex().left(24));
  const QString cacheRoot = QDir(cacheRootPath()).filePath(QStringLiteral("vehicle-files"));
  if (!QDir().mkpath(cacheRoot))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法创建本地缓存目录：%1").arg(cacheRoot);
    }
    return {};
  }

  // 内容不同 → 本地路径不同，画布对同一路径只解析一次。
  const QString localPath =
      QDir(cacheRoot).filePath(QStringLiteral("vehicle-%1.%2").arg(hash, suffix));
  QSaveFile file(localPath);
  if (!file.open(QIODevice::WriteOnly))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("写入本地缓存失败：%1").arg(file.errorString());
    }
    return {};
  }
  if (file.write(content) != content.size() || !file.commit())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("写入本地缓存失败：%1").arg(file.errorString());
    }
    return {};
  }
  return localPath;
}

void JsonEditorPage::openMapByScope()
{
  if (switchingFileScope_ || attachingVehicleTarget_ || uploadInFlight_)
  {
    status(QStringLiteral("正在切换/回传车体，请稍候再打开地图"));
    return;
  }

  // 每次导入地图都先问「车体 / 本机」（本机还会再问「压缩包 / 目录」）。
  MapImportRequest request = defaultMapImportRequest();
  if (!chooseMapImportTarget(&request))
  {
    status(QStringLiteral("已取消打开地图"));
    return;
  }
  preferredFileScope_ = request.location;
  preferredMapArchive_ = request.archive;

  if (request.location == FileScope::Vehicle)
  {
    if (request.archive)
    {
      QPointer<JsonEditorPage> guard(this);
      openZipFromVehicleAsync(vehicleFs_, request.remotePath,
                              [guard](bool ok, const QString& error) {
                                if (!guard || ok)
                                {
                                  return;
                                }
                                QMessageBox::warning(guard,
                                                     QStringLiteral("打开地图失败"), error);
                              });
      return;
    }
    QPointer<JsonEditorPage> guard(this);
    const QString directory = request.remotePath;
    openFromVehicleAsync(vehicleFs_, directory,
                         [guard, directory](bool ok, const QString& error) {
                           if (!guard)
                           {
                             return;
                           }
                           if (!ok)
                           {
                             QMessageBox::warning(guard, QStringLiteral("打开地图失败"), error);
                             return;
                           }
                           const QString shown =
                               directory.isEmpty() ? QStringLiteral("（根目录）") : directory;
                           guard->status(
                               QStringLiteral("已从车体打开地图 %1").arg(shown));
                         });
    return;
  }

  if (request.archive)
  {
    QString error;
    if (!openMapArchiveFromLocal(request.localPath, &error))
    {
      QMessageBox::warning(this, QStringLiteral("打开地图失败"), error);
    }
    return;
  }
  QString error;
  if (!openDirectory(request.localPath, &error))
  {
    QMessageBox::warning(this, QStringLiteral("打开地图失败"), error);
  }
}

void JsonEditorPage::importPointCloudByScope()
{
  if (switchingFileScope_ || attachingVehicleTarget_ || uploadInFlight_)
  {
    status(QStringLiteral("正在切换/回传车体，请稍候再导入点云"));
    return;
  }

  // 需求 4：导入点云也先让用户选择车体 / 本机（默认上次选择，首次车体）。
  FileScope location = preferredFileScope_;
  if (!chooseFileLocation(preferredFileScope_, &location, QStringLiteral("导入点云")))
  {
    return;
  }
  preferredFileScope_ = location;

  if (location == FileScope::Vehicle)
  {
    if (!vehicleFileServiceReady(QStringLiteral("从车体导入点云")))
    {
      return;
    }
    QString remotePath;
    if (!chooseVehicleFile(&remotePath))
    {
      return;
    }
    auto* progress = new ui::PointCloudTransferProgressDialog(
        QStringLiteral("导入车体点云"), this);
    progress->setStage(QStringLiteral("正在读取车体点云…"));
    progress->setDetail(QStringLiteral("车体：%1").arg(QDir::toNativeSeparators(remotePath)));
    progress->setIndeterminate();
    progress->show();
    QPointer<JsonEditorPage> pageGuard(this);
    QPointer<ui::PointCloudTransferProgressDialog> progressGuard(progress);
    importVehiclePointCloud(
        remotePath, true,
        [pageGuard, progressGuard, remotePath](bool ok, const QString& error) {
          JsonEditorPage* page = pageGuard.data();
          if (page == nullptr)
          {
            return;
          }
          if (progressGuard != nullptr)
          {
            progressGuard->hide();
            progressGuard->deleteLater();
          }
          if (ok)
          {
            page->status(pointCloudLoadedFilesMessage(
                QStringList{QStringLiteral("车体：%1").arg(QDir::toNativeSeparators(remotePath))}));
          }
          else if (!error.isEmpty())
          {
            page->status(QStringLiteral("导入车体点云失败：%1").arg(error));
          }
        },
        true);
    return;
  }

  // 本机模式：PCD/PLY 与图片都支持多选；两类分别成批导入，不混在同一批。
  QStringList files;
  if (localFileChooser_)
  {
    if (!localFileChooser_(applicationDialogDirectory(), &files))
    {
      return;
    }
    files.removeAll(QString());
    if (files.isEmpty())
    {
      return;
    }
  }
  else
  {
    // 每次打开都从 exe 目录开始，不沿用上次点云目录。
    const QString startDir = applicationDialogDirectory();
    if (pointCloudImageImportPngOnly())
    {
      files = QFileDialog::getOpenFileNames(
          this, QStringLiteral("选择 pcd转png 生成的 PNG 点云图（可多选）"), startDir,
          QStringLiteral("pcd转png 点云图 (*.png);;所有文件 (*)"));
    }
    else
    {
      const QString imagePatterns =
          ant_ui::view::pointCloudRasterImagePatterns().join(QLatin1Char(' '));
      files = QFileDialog::getOpenFileNames(
          this, QStringLiteral("选择点云或点云图（可多选；两类不能混选）"), startDir,
          QStringLiteral("点云/点云图 (*.pcd *.ply %1 *.json);;"
                         "点云 (*.pcd *.ply);;点云图图片/坐标 (%2 *.json);;所有文件 (*)")
              .arg(imagePatterns, imagePatterns));
    }
    if (files.isEmpty())
    {
      return;
    }
  }
  if (pointCloudImageImportPngOnly())
  {
    // 格式=1：只接受 pcd转png 生成的 PNG；非 PNG、普通 PNG+JSON 等整批拒绝。
    QStringList formatErrors;
    for (const QString& path : files)
    {
      const QString rejection = pointCloudPngOnlyRejection(path);
      if (!rejection.isEmpty() && !formatErrors.contains(rejection))
      {
        formatErrors.append(rejection);
      }
    }
    if (!formatErrors.isEmpty())
    {
      QMessageBox::warning(this, QStringLiteral("导入点云图"),
                           formatErrors.join(QLatin1Char('\n')));
      return;
    }
  }
  // 记录选择位置供其他入口（如导出）参考；下次打开仍固定从 exe 目录开始。
  QSettings().setValue(QStringLiteral("deployTool/lastPointCloudDirectory"),
                       QFileInfo(files.first()).absolutePath());

  QStringList imageFiles;
  QStringList jsonFiles;
  QStringList cloudFiles;
  for (const QString& path : files)
  {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (ant_ui::view::isPointCloudRasterImageSuffix(suffix))
    {
      imageFiles.append(path);
    }
    else if (suffix == QStringLiteral("json"))
    {
      jsonFiles.append(path);
    }
    else
    {
      cloudFiles.append(path);
    }
  }

  if (!imageFiles.isEmpty() || !jsonFiles.isEmpty())
  {
    if (!cloudFiles.isEmpty())
    {
      QMessageBox::warning(
          this, QStringLiteral("导入点云图"),
          QStringLiteral("PCD/PLY 与图片点云图不能在同一批混合选择。"
                         "请分两次导入；图片可以一次选择一张或多张。"));
      return;
    }
    QStringList imageSelection = imageFiles + jsonFiles;
    auto* progress = new ui::PointCloudTransferProgressDialog(QStringLiteral("导入点云图"), this);
    progress->setStage(QStringLiteral("正在读取点云图…"));
    progress->setDetail(imageSelection.join(QStringLiteral("\n")));
    progress->setIndeterminate();
    progress->show();
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    QStringList errors;
    const bool importedPng =
        importPngPointCloudSelectionBatch(imageSelection, true, &errors);
    progress->hide();
    progress->deleteLater();
    if (!importedPng)
    {
      QMessageBox::warning(this, QStringLiteral("导入点云图失败"),
                           errors.isEmpty() ? QStringLiteral("点云图导入失败")
                                            : errors.join(QLatin1Char('\n')));
    }
    else
    {
      QStringList loaded;
      for (const QString& selected : imageSelection)
      {
        loaded.append(QDir::toNativeSeparators(selected));
      }
      status(pointCloudLoadedFilesMessage(loaded));
    }
    return;
  }

  // 多选/单选 PCD/PLY：只导入选中的文件，楼层来自各文件所在目录的
  // map_transforms.yaml 的 from→floor；PNG+JSON 点云图不在此列。
  auto* progress = new ui::PointCloudTransferProgressDialog(QStringLiteral("导入点云"), this);
  progress->setStage(QStringLiteral("正在读取点云…"));
  progress->setDetail(cloudFiles.join(QStringLiteral("、")));
  progress->setIndeterminate();
  progress->show();
  QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
  QPointer<ui::PointCloudTransferProgressDialog> progressGuard(progress);
  QStringList errors;
  QStringList importedPaths;
  const int imported = importPointCloudFilesByFloor(
      cloudFiles, &errors,
      [progressGuard](int completed, int total, const QString& fileName) {
        if (progressGuard != nullptr)
        {
          progressGuard->setStage(QStringLiteral("正在读取点云…"));
          progressGuard->setDetail(fileName);
          progressGuard->setProgress(completed, total);
        }
        // 当前批量读取在界面线程执行；排除用户输入后只处理绘制/计时器，
        // 让进度条在文件切换时真正刷新，同时保持窗口模态避免重入。
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
      },
      &importedPaths);
  if (progressGuard != nullptr)
  {
    progressGuard->hide();
    progressGuard->deleteLater();
  }
  if (!errors.isEmpty())
  {
    QMessageBox::warning(this, QStringLiteral("导入点云"), errors.join(QLatin1Char('\n')));
  }
  if (imported <= 0)
  {
    return;
  }
  QStringList displayPaths;
  for (const QString& loadedPath : importedPaths)
  {
    displayPaths.append(QDir::toNativeSeparators(loadedPath));
  }
  status(pointCloudLoadedFilesMessage(displayPaths));
}

void JsonEditorPage::importVehiclePointCloud(
    const QString& remotePath, bool selectImportedSource,
    std::function<void(bool ok, const QString& error)> callback, bool includeSiblings)
{
  if (vehicleFs_ == nullptr || remotePath.trimmed().isEmpty())
  {
    if (callback)
    {
      callback(false, QStringLiteral("车体文件服务不可用，无法读取点云/点云图"));
    }
    return;
  }
  const QString suffix = QFileInfo(remotePath).suffix().toLower();
  if (pointCloudImageImportPngOnly() && suffix != QStringLiteral("png"))
  {
    // 格式=1：车体入口也只接收 pcd转png 的 PNG；PNG 内容在下载后由
    // loadPngPointCloudData() 的内嵌元数据校验继续把关。
    const QString message = pointCloudPngOnlyRejection(remotePath);
    status(message);
    if (callback)
    {
      callback(false, message);
    }
    return;
  }
  if (ant_ui::view::isPointCloudRasterImageSuffix(suffix) ||
      suffix == QStringLiteral("json"))
  {
    importVehiclePngPointCloud(remotePath, selectImportedSource, std::move(callback));
    return;
  }
  status(QStringLiteral("正在读取车体点云…"));

  QPointer<JsonEditorPage> guard(this);
  // 每次导入都先读一次车体的 map_transforms.yaml（点云偏移配置），再读 PCD。
  readVehiclePointCloudTransformYaml(
      remotePath,
      [guard, remotePath, selectImportedSource, callback = std::move(callback),
       includeSiblings](const QByteArray& yaml, const QString& yamlSource) {
        JsonEditorPage* page = guard.data();
        if (page == nullptr)
        {
          return;
        }
        std::optional<PointCloudTransformHint> hintOpt =
            page->resolvePointCloudTransformHint(yaml, yamlSource,
                                                 QFileInfo(remotePath).fileName());
        // 车体侧没有配置文件也要把"已尝试"记下来，避免又落到本机缓存目录找配置。
        if (!hintOpt.has_value())
        {
          hintOpt = PointCloudTransformHint{};
        }
        const PointCloudTransformHint hint = *hintOpt;

        // 读取一个车体文件、写本地缓存并交给 worker 解析；手动导入与自动加载共用。
        const auto importOne =
            [guard, selectImportedSource](
                const QString& remoteFile, const PointCloudTransformHint& fileHint,
                std::function<void(bool, const QString&)> done) {
              JsonEditorPage* importPage = guard.data();
              if (importPage == nullptr)
              {
                return;
              }
              QPointer<JsonEditorPage> readGuard(importPage);
              importPage->vehicleFs_->readAsync(
                  remoteFile,
                  [readGuard, remoteFile, selectImportedSource, fileHint, done](
                      bool ok, const QByteArray& content, const QString& error) {
                    JsonEditorPage* page = readGuard.data();
                    if (page == nullptr)
                    {
                      return;
                    }
                    if (!ok)
                    {
                      page->status(QStringLiteral("读取车体点云失败：%1").arg(error));
                      if (done)
                      {
                        done(false, error);
                      }
                      return;
                    }
                    if (content.isEmpty())
                    {
                      const QString message =
                          QStringLiteral("车体点云文件为空：%1").arg(remoteFile);
                      page->status(message);
                      if (done)
                      {
                        done(false, message);
                      }
                      return;
                    }
                    QString cacheError;
                    const QString localPath =
                        page->cacheVehicleFileContent(remoteFile, content, &cacheError);
                    if (localPath.isEmpty())
                    {
                      const QString message =
                          cacheError.isEmpty() ? QStringLiteral("写入点云缓存失败")
                                               : cacheError;
                      page->status(message);
                      if (done)
                      {
                        done(false, message);
                      }
                      return;
                    }
                    QPointer<JsonEditorPage> importGuard(page);
                    page->importPointCloudFileAsyncInternal(
                        localPath,
                        [importGuard, remoteFile, done](bool imported,
                                                        const QString& importError) {
                          JsonEditorPage* page2 = importGuard.data();
                          if (page2 == nullptr)
                          {
                            return;
                          }
                          if (!imported)
                          {
                            const QString message =
                                QStringLiteral("导入车体点云失败：%1").arg(importError);
                            page2->status(message);
                            if (done)
                            {
                              done(false, message);
                            }
                            return;
                          }
                          page2->status(
                              QStringLiteral("已从车体导入点云：%1").arg(remoteFile));
                          if (done)
                          {
                            done(true, QString());
                          }
                        },
                        selectImportedSource, fileHint);
                  });
            };

        if (!includeSiblings || !selectImportedSource)
        {
          importOne(remotePath, hint, callback);
          return;
        }

        // 车体手动导入（单文件浏览器）仍兼容带入同目录其它已配置点云；本机多选入口不走这里。
        const QString remoteDir = QFileInfo(remotePath).path();
        const QString listDir =
            remoteDir == QStringLiteral(".") ? QString() : remoteDir;
        page->vehicleFs_->listEntriesAsync(
            listDir,
            [guard, remotePath, yaml, yamlSource, hint, importOne, callback](
                bool ok, const QList<view::FileEntry>& entries, const QString&) {
              JsonEditorPage* listPage = guard.data();
              if (listPage == nullptr)
              {
                return;
              }
              QList<QPair<QString, PointCloudTransformHint>> files;
              files.append(qMakePair(remotePath, hint));
              if (ok)
              {
                for (const view::FileEntry& entry : entries)
                {
                  if (entry.isDirectory)
                  {
                    continue;
                  }
                  const QString entrySuffix = QFileInfo(entry.path).suffix().toLower();
                  if (entrySuffix != QStringLiteral("pcd") &&
                      entrySuffix != QStringLiteral("ply"))
                  {
                    continue;
                  }
                  if (QDir::cleanPath(entry.path)
                          .compare(QDir::cleanPath(remotePath), Qt::CaseInsensitive) == 0)
                  {
                    continue;
                  }
                  const std::optional<PointCloudTransformHint> siblingHint =
                      listPage->resolvePointCloudTransformHint(yaml, yamlSource,
                                                               QFileInfo(entry.path).fileName());
                  if (!siblingHint.has_value() || !siblingHint->hasFloor)
                  {
                    continue;
                  }
                  files.append(qMakePair(entry.path, *siblingHint));
                }
              }
              if (files.size() <= 1)
              {
                importOne(remotePath, hint, callback);
                return;
              }

              // 多文件：先把内容取到按原文件名命名的临时目录，再走本机批量入口
              // 统一按 yaml 归层/合并（同一楼层的多份文件不会互相覆盖）。
              const QString tempDir = QDir(cacheRootPath()).filePath(
                  QStringLiteral("vehicle-pointcloud-imports/%1")
                      .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
              if (!QDir().mkpath(tempDir))
              {
                if (callback)
                {
                  callback(false, QStringLiteral("无法创建车体点云导入缓存目录"));
                }
                return;
              }
              if (!yaml.trimmed().isEmpty())
              {
                QSaveFile yamlFile(QDir(tempDir).filePath(QStringLiteral("map_transforms.yaml")));
                if (!yamlFile.open(QIODevice::WriteOnly) ||
                    yamlFile.write(yaml) != yaml.size() || !yamlFile.commit())
                {
                  QDir(tempDir).removeRecursively();
                  if (callback)
                  {
                    callback(false, QStringLiteral("写入车体点云偏移配置缓存失败"));
                  }
                  return;
                }
              }

              struct BatchState
              {
                QList<QPair<QString, PointCloudTransformHint>> files;
                int index{0};
                QStringList errors;
                QString tempDir;
                QString selectedRemote;
                QStringList localFiles;
                bool selectedFailed{false};
              };
              auto state = std::make_shared<BatchState>();
              state->files = files;
              state->tempDir = tempDir;
              state->selectedRemote = remotePath;
              auto next = std::make_shared<std::function<void()>>();
              QPointer<JsonEditorPage> batchGuard(listPage);
              *next = [batchGuard, state, next, callback]() {
                JsonEditorPage* batchPage = batchGuard.data();
                if (batchPage == nullptr)
                {
                  return;
                }
                if (state->index >= state->files.size())
                {
                  QStringList errors = state->errors;
                  const int importedFiles = batchPage->importPointCloudFilesByFloor(
                      state->localFiles, &errors);
                  QDir(state->tempDir).removeRecursively();
                  if (importedFiles <= 0 || state->selectedFailed)
                  {
                    if (callback)
                    {
                      const QString message = errors.join(QStringLiteral("；"));
                      callback(false, message.isEmpty()
                                          ? QStringLiteral("导入车体点云失败")
                                          : message);
                    }
                    return;
                  }
                  if (callback)
                  {
                    callback(true, QString());
                  }
                  return;
                }
                const QString remoteFile = state->files.at(state->index).first;
                const QString localPath = QDir(state->tempDir)
                                              .filePath(QFileInfo(remoteFile).fileName());
                batchPage->vehicleFs_->readAsync(
                    remoteFile,
                    [batchGuard, state, next, remoteFile, localPath](
                        bool ok, const QByteArray& content, const QString& error) {
                      JsonEditorPage* page = batchGuard.data();
                      if (page == nullptr)
                      {
                        return;
                      }
                      if (!ok || content.isEmpty())
                      {
                        if (remoteFile == state->selectedRemote)
                        {
                          state->selectedFailed = true;
                        }
                        state->errors << QStringLiteral("%1：%2")
                                             .arg(QFileInfo(remoteFile).fileName(),
                                                  ok ? QStringLiteral("文件为空") : error);
                      }
                      else
                      {
                        QSaveFile out(localPath);
                        if (!out.open(QIODevice::WriteOnly) ||
                            out.write(content) != content.size() || !out.commit())
                        {
                          if (remoteFile == state->selectedRemote)
                          {
                            state->selectedFailed = true;
                          }
                          state->errors << QStringLiteral("%1：写入本地缓存失败")
                                               .arg(QFileInfo(remoteFile).fileName());
                        }
                        else
                        {
                          // 这个兼容入口前一步已明确列出要一并导入的同目录文件；
                          // 批量入口本身只接收传入列表，不再扫描目录。
                          state->localFiles.append(localPath);
                        }
                      }
                      ++state->index;
                      (*next)();
                    });
              };
              (*next)();
            });
      });
}

void JsonEditorPage::importVehiclePngPointCloud(
    const QString& remotePath, bool selectImportedSource,
    std::function<void(bool ok, const QString& error)> callback)
{
  if (vehicleFs_ == nullptr)
  {
    if (callback) callback(false, QStringLiteral("车体文件服务不可用，无法读取点云图"));
    return;
  }
  status(QStringLiteral("正在读取车体点云图…"));
  QPointer<JsonEditorPage> guard(this);
  // 楼层在发起时锁定：异步读 PNG/JSON 期间用户可能切楼层。
  const int targetFloor = currentFloor();
  // 早退分支（JSON 解析失败等）也要通知宿主，否则主窗口的导入忙碌状态不会复位。
  const auto notify = callback;
  const auto remoteDirPath = [](const QString& path, const QString& name) {
    const QString directory = QFileInfo(path).path();
    return directory.isEmpty() || directory == QStringLiteral(".")
               ? name
               : directory + QLatin1Char('/') + name;
  };

  auto applyPng =
      [guard, selectImportedSource, targetFloor,
       callback = std::move(callback)](const QString& remotePng,
                                       const QByteArray& jsonBytes,
                                       const QString& jsonSource,
                                       bool automaticJson) mutable {
        JsonEditorPage* page = guard.data();
        if (page == nullptr)
        {
          return;
        }
        if (page->vehicleFs_ == nullptr)
        {
          if (callback) callback(false, QStringLiteral("车体文件服务不可用，无法读取点云图"));
          return;
        }
        QPointer<JsonEditorPage> readGuard(page);
        page->vehicleFs_->readAsync(
            remotePng,
            [readGuard, remotePng, jsonBytes, jsonSource, automaticJson,
             selectImportedSource, targetFloor, callback](
                bool ok, const QByteArray& content, const QString& error) mutable {
              JsonEditorPage* importPage = readGuard.data();
              if (importPage == nullptr)
              {
                return;
              }
              if (!ok || content.isEmpty())
              {
                const QString message =
                    QStringLiteral("读取车体点云图失败：%1")
                        .arg(error.isEmpty() ? QStringLiteral("文件为空") : error);
                importPage->status(message);
                if (callback) callback(false, message);
                return;
              }
              QString cacheError;
              const QString localPng =
                  importPage->cacheVehicleFileContent(remotePng, content, &cacheError);
              if (localPng.isEmpty())
              {
                const QString message =
                    cacheError.isEmpty() ? QStringLiteral("写入点云图缓存失败") : cacheError;
                importPage->status(message);
                if (callback) callback(false, message);
                return;
              }
              // 与本地导入一致：只选图片时优先使用图片自带的世界坐标，
              // 自动发现的同名 JSON 只在图片没有内嵌坐标时兜底。
              QByteArray effectiveJsonBytes = jsonBytes;
              QString effectiveJsonSource = jsonSource;
              if (automaticJson && !jsonBytes.trimmed().isEmpty())
              {
                QImageReader probe(localPng);
                probe.setDecideFormatFromContent(true);
                if (probe.canRead() &&
                    !probe.text(QStringLiteral("ant_ui.world_rect_m")).trimmed().isEmpty())
                {
                  effectiveJsonBytes.clear();
                  effectiveJsonSource.clear();
                }
              }
              QString importError;
              const bool imported = importPage->importPngPointCloudData(
                  localPng, effectiveJsonBytes, effectiveJsonSource, selectImportedSource,
                  &importError,
                  QFileInfo(remotePng).fileName(), targetFloor);
              if (!imported)
              {
                const QString message =
                    QStringLiteral("导入车体点云图失败：%1")
                        .arg(importError.isEmpty() ? QStringLiteral("图片/JSON 解析失败")
                                                   : importError);
                importPage->status(message);
                if (callback) callback(false, message);
                return;
              }
              if (callback) callback(true, QString());
            });
      };

  const QString suffix = QFileInfo(remotePath).suffix().toLower();
  if (suffix == QStringLiteral("json"))
  {
    // 选 JSON：先读 JSON 找 image 字段，再读对应图片。
    vehicleFs_->readAsync(
        remotePath,
        [guard, remotePath, remoteDirPath, applyPng, notify](bool ok, const QByteArray& content,
                                                             const QString& error) mutable {
          JsonEditorPage* page = guard.data();
          if (page == nullptr)
          {
            return;
          }
          if (!ok || content.isEmpty())
          {
            const QString message =
                QStringLiteral("读取车体点云图 JSON 失败：%1")
                    .arg(error.isEmpty() ? QStringLiteral("文件为空") : error);
            page->status(message);
            if (notify) notify(false, message);
            return;
          }
          QString imageError;
          QString imageName = pngImageNameFromJson(content, remotePath, &imageError);
          if (!imageError.isEmpty())
          {
            page->status(imageError);
            if (notify) notify(false, imageError);
            return;
          }
          if (imageName.isEmpty())
          {
            // 与本地 JSON-only 一致：没有 image 字段时，按常见图片后缀依次
            // 尝试同目录同名文件，不能把 JPEG/BMP 等硬编码成 PNG。
            auto index = std::make_shared<int>(0);
            auto suffixes = std::make_shared<QStringList>(
                ant_ui::view::pointCloudRasterImageSuffixes());
            auto next = std::make_shared<std::function<void()>>();
            const QString stem = QFileInfo(remotePath).completeBaseName();
            *next = [guard, remotePath, remoteDirPath, content, stem, index, suffixes, next,
                     applyPng, notify]() mutable {
              JsonEditorPage* lookupPage = guard.data();
              if (lookupPage == nullptr || lookupPage->vehicleFs_ == nullptr)
              {
                return;
              }
              if (*index >= suffixes->size())
              {
                const QString message =
                    QStringLiteral("找不到 JSON 对应的图片：%1.%2")
                        .arg(stem, ant_ui::view::pointCloudRasterImageSuffixes().join(
                                       QLatin1Char('/')));
                lookupPage->status(message);
                if (notify) notify(false, message);
                return;
              }
              const QString candidate =
                  remoteDirPath(remotePath, stem + QLatin1Char('.') + suffixes->at(*index));
              lookupPage->vehicleFs_->readAsync(
                  candidate,
                  [guard, remotePath, content, candidate, index, next, applyPng, notify](
                      bool readOk, const QByteArray& imageBytes, const QString&) mutable {
                    JsonEditorPage* readPage = guard.data();
                    if (readPage == nullptr)
                    {
                      return;
                    }
                    if (readOk && !imageBytes.isEmpty())
                    {
                      applyPng(candidate, content, remotePath, false);
                      return;
                    }
                    ++(*index);
                    (*next)();
                  });
            };
            (*next)();
            return;
          }
          applyPng(remoteDirPath(remotePath, imageName), content, remotePath, false);
        });
    return;
  }

  // 选 PNG：同目录同名 JSON 能读到就用于精确坐标，读不到则由 PNG 内嵌元数据兜底。
  const QString jsonPath =
      remoteDirPath(remotePath, QFileInfo(remotePath).completeBaseName() + QStringLiteral(".json"));
  vehicleFs_->readAsync(
      jsonPath,
      [guard, remotePath, jsonPath, applyPng](bool ok, const QByteArray& content,
                                              const QString& /*error*/) mutable {
        JsonEditorPage* page = guard.data();
        if (page == nullptr)
        {
          return;
        }
        const bool hasJson = ok && !content.trimmed().isEmpty();
        applyPng(remotePath, hasJson ? content : QByteArray(),
                 hasJson ? jsonPath : QString(), true);
      });
}

void JsonEditorPage::readVehiclePointCloudTransformYaml(
    const QString& remotePcdPath,
    std::function<void(const QByteArray& yaml, const QString& source)> callback)
{
  if (vehicleFs_ == nullptr)
  {
    if (callback)
    {
      callback(QByteArray(), QString());
    }
    return;
  }

  // 候选顺序：PCD 同目录 → 车体固定目录（fs_root 可能是 ~/work 或 ~/work/MAPS）。
  QStringList candidates;
  const QString remoteDir = QFileInfo(remotePcdPath).path();
  if (!remoteDir.isEmpty() && remoteDir != QStringLiteral("."))
  {
    candidates << remoteDir + QStringLiteral("/map_transforms.yaml");
  }
  candidates << QStringLiteral("MAPS/pointcloud_map/map_transforms.yaml");
  candidates << QStringLiteral("pointcloud_map/map_transforms.yaml");
  candidates.removeDuplicates();

  auto pending = std::make_shared<QStringList>(candidates);
  auto next = std::make_shared<std::function<void()>>();
  QPointer<JsonEditorPage> guard(this);
  *next = [guard, pending, next, callback]() {
    JsonEditorPage* page = guard.data();
    if (page == nullptr)
    {
      return;
    }
    if (pending->isEmpty())
    {
      if (callback)
      {
        callback(QByteArray(), QString());
      }
      return;
    }
    const QString path = pending->takeFirst();
    page->vehicleFs_->readAsync(
        path,
        [guard, path, next, callback](bool ok, const QByteArray& content,
                                      const QString& /*error*/) {
          if (!guard)
          {
            return;
          }
          if (ok && !content.trimmed().isEmpty())
          {
            if (callback)
            {
              callback(content, path);
            }
            return;
          }
          (*next)();
        });
  };
  (*next)();
}

void JsonEditorPage::importVehiclePointCloudAsync(
    const QString& remotePath,
    std::function<void(bool ok, const QString& error)> callback)
{
  importVehiclePointCloud(remotePath, true, std::move(callback), true);
}

void JsonEditorPage::readRemoteMapSnapshot(
    const QString& remoteDir,
    std::function<void(bool ok, const QHash<QString, QByteArray>& hashes,
                       const QString& error)> callback)
{
  if (remoteFs_ == nullptr)
  {
    if (callback)
    {
      callback(false, {}, QStringLiteral("车体文件服务不可用"));
    }
    return;
  }

  const QStringList mapFiles = forklift_nav::jsonv2::JsonMapWorkspace::fileNames();
  auto hashes = std::make_shared<QHash<QString, QByteArray>>();
  auto pending = std::make_shared<QStringList>(mapFiles);

  auto next = std::make_shared<std::function<void()>>();
  *next = [this, remoteDir, hashes, pending, next, callback]() {
    if (pending->isEmpty())
    {
      if (callback)
      {
        callback(true, *hashes, QString());
      }
      return;
    }
    const QString name = pending->takeFirst();
    const QString remotePath =
        remoteDir.isEmpty() ? name : remoteDir + QLatin1Char('/') + name;
    QPointer<JsonEditorPage> guard(this);
    remoteFs_->statAsync(
        remotePath,
        [guard, name, hashes, next, callback](bool ok, const view::FileEntry& entry,
                                              const QString& error) {
          if (!guard)
          {
            return;
          }
          if (!ok)
          {
            // 目标目录里没有该文件是正常状态（新建/空目录）：按空哈希继续。
            if (error.contains(QStringLiteral("not-found")))
            {
              (*next)();
              return;
            }
            if (callback)
            {
              callback(false, {}, error);
            }
            return;
          }
          if (entry.isDirectory)
          {
            (*next)();
            return;
          }
          // stat 响应里的 sha256 是十六进制文本，remoteSnapshot_ 统一存原始 32 字节，
          // 这样 writeAtomicallyAsync 内部再 toHex() 才不会双重编码。
          const QByteArray hex = entry.sha256.trimmed();
          hashes->insert(name, hex.isEmpty() ? QByteArray() : QByteArray::fromHex(hex));
          (*next)();
        });
  };
  (*next)();
}

bool JsonEditorPage::confirmVehicleTargetOverwrite(
    const QString& remoteDir, const QHash<QString, QByteArray>& hashes)
{
  const QString localDir = currentDirectory();
  bool differs = false;
  for (const QString& name :
       {QStringLiteral("meta.json"), QStringLiteral("nodes.json")})
  {
    const QByteArray remote = hashes.value(name);
    if (remote.isEmpty())
    {
      continue;
    }
    const QByteArray local =
        localDir.isEmpty() ? QByteArray()
                           : sha256OfFile(QDir(localDir).filePath(name));
    if (local != remote)
    {
      differs = true;
      break;
    }
  }
  if (!differs)
  {
    return true;
  }
  const QString shown =
      remoteDir.isEmpty() ? QStringLiteral("（根目录）") : remoteDir;
  const auto answer = QMessageBox::question(
      this, QStringLiteral("覆盖车体地图"),
      QStringLiteral("目标车体目录 %1 已有一张地图，且与当前内容不同。\n"
                     "继续保存会覆盖它（车体侧覆盖前自动备份到 backups/）。\n\n是否继续？")
          .arg(shown),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
  return answer == QMessageBox::Yes;
}

void JsonEditorPage::commitVehicleTarget(const QString& remoteDir,
                                         const QHash<QString, QByteArray>& hashes)
{
  remoteFs_ = vehicleFs_ != nullptr ? vehicleFs_ : remoteFs_;
  remoteDirectory_ = remoteDir;
  remoteSnapshot_ = hashes;
  vehicleTargetSet_ = true;
  if (attachedLocalDirectory_.isEmpty())
  {
    attachedLocalDirectory_ = currentDirectory();
  }
  // 车体导入的地图用每图缓存做队列；本机地图切车体时放在应用缓存，
  // 避免污染用户地图目录。
  pendingQueueDirectory_ = (remoteSource_ && !cacheDirectory_.isEmpty())
                               ? cacheDirectory_
                               : queueDirectoryForTarget(remoteDir);
  if (!pendingQueueDirectory_.isEmpty())
  {
    QDir().mkpath(pendingQueueDirectory_);
  }
  attachingVehicleTarget_ = false;
  applyFileScope(FileScope::Vehicle);
}

void JsonEditorPage::collectToolSaveShortcuts()
{
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (editor == nullptr)
  {
    return;
  }
  toolSaveShortcuts_.clear();
  toolSaveAsShortcuts_.clear();
  const QKeySequence saveKey(QKeySequence::Save);
  const QKeySequence saveAsKey(QKeySequence::SaveAs);
  for (QShortcut* shortcut : editor->findChildren<QShortcut*>())
  {
    if (shortcut == nullptr || shortcut == pageSaveShortcut_ ||
        shortcut == pageSaveAsShortcut_)
    {
      continue;
    }
    if (shortcut->key() == saveKey)
    {
      shortcut->setEnabled(false);
      toolSaveShortcuts_.append(shortcut);
    }
    else if (shortcut->key() == saveAsKey)
    {
      shortcut->setEnabled(false);
      toolSaveAsShortcuts_.append(shortcut);
    }
  }
}

void JsonEditorPage::applySaveShortcutOverrides()
{
  // activateSession() 会把工具快捷键重新 enable，这里每次显示后重新压掉，
  // 与快速添加/点动快捷键覆盖（applyEditorShortcutOverrides）同一模式。
  for (QShortcut* shortcut : toolSaveShortcuts_)
  {
    if (shortcut != nullptr)
    {
      shortcut->setEnabled(false);
    }
  }
  for (QShortcut* shortcut : toolSaveAsShortcuts_)
  {
    if (shortcut != nullptr)
    {
      shortcut->setEnabled(false);
    }
  }
  if (pageSaveShortcut_ != nullptr)
  {
    pageSaveShortcut_->setEnabled(true);
  }
  if (pageSaveAsShortcut_ != nullptr)
  {
    pageSaveAsShortcut_->setEnabled(true);
  }
}

bool JsonEditorPage::saveAsInternal(QString* error)
{
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (editor == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("编辑器不可用");
    }
    return false;
  }
  if (!editor->isDocumentWritable())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("尚未打开地图");
    }
    return false;
  }

  if (fileScope_ == FileScope::Local)
  {
    // 本机另存为：保留工具原有行为（选择本机目录 + 六文件写出）。
    if (stationPanel_ != nullptr && !stationPanel_->commitPendingEdit())
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("站点属性保存失败");
      }
      return false;
    }
    if (!editor->saveSessionAs())
    {
      if (error != nullptr)
      {
        *error = editor->currentDirectory().isEmpty()
                     ? QStringLiteral("已取消另存为：未选择保存目录")
                     : QStringLiteral("另存为失败（详见操作日志）");
      }
      return false;
    }
    // 显式另存到本机后，不再保留旧车体目标（否则后续保存会继续回写旧车体目录）。
    leaveVehicleSaveTarget(false);
    applyFileScope(FileScope::Local);
    updateSaveActionState();
    finishSaveSuccessAndPromptImage(
        QStringLiteral("已另存为：%1").arg(currentDirectory()));
    return true;
  }

  if (attachingVehicleTarget_ || uploadInFlight_ || switchingFileScope_)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("正在读取/回传车体，请稍候…");
    }
    return false;
  }

  QString directory;
  if (!chooseVehicleDirectory(&directory))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("已取消另存为：未选择车体目录");
    }
    return false;
  }

  // 目标就是当前车体目录：按普通保存处理，且不刷新快照（保住冲突检测）。
  if (vehicleTargetSet_ && directory == remoteDirectory_)
  {
    if (!writeLocalSession(error))
    {
      return false;
    }
    if (!flushVehicleSaveTarget(error))
    {
      return false;
    }
    updateSaveActionState();
    finishSaveSuccessAndPromptImage(
        QStringLiteral("已另存到车体：%1（已写入）").arg(displayVehicleTarget()));
    return true;
  }

  // 新车体目标：先落本机（新建地图会先选一次本机目录），再读目标快照，
  // 确认覆盖后切换目标并上传。
  if (!writeLocalSession(error))
  {
    return false;
  }
  attachingVehicleTarget_ = true;
  updateSaveActionState();
  status(QStringLiteral("正在读取车体保存目录…"));
  QPointer<JsonEditorPage> guard(this);
  readRemoteMapSnapshot(
      directory,
      [guard, directory](bool ok, const QHash<QString, QByteArray>& hashes,
                         const QString& error) {
        if (!guard)
        {
          return;
        }
        guard->attachingVehicleTarget_ = false;
        if (!ok)
        {
          guard->updateSaveActionState();
          guard->status(QStringLiteral("读取车体保存目录失败：%1").arg(error));
          return;
        }
        if (!guard->confirmVehicleTargetOverwrite(directory, hashes))
        {
          guard->updateSaveActionState();
          guard->status(QStringLiteral("已取消另存为：保存目标未改变"));
          return;
        }
        guard->attachedLocalDirectory_ = guard->currentDirectory();
        guard->commitVehicleTarget(directory, hashes);
        QString writeError;
        if (guard->flushVehicleSaveTarget(&writeError))
        {
          // 车体写完后先发布状态，再提示另存当前楼层的编辑点云图。
          guard->updateSaveActionState();
          guard->finishSaveSuccessAndPromptImage(
              QStringLiteral("已另存到车体：%1（已写入）")
                  .arg(guard->displayVehicleTarget()));
        }
        else
        {
          guard->status(writeError.isEmpty()
                            ? QStringLiteral("已另存到车体，但写入未完成")
                            : writeError);
        }
      });
  return true;
}

void JsonEditorPage::saveAsFromToolbar()
{
  // 「另存为」（Ctrl+Shift+S）与「保存」现在是同一条链路：每次都问
  // 「车体 / 本机」和文件名，不自动覆盖，地图只落盘一个 zip。
  if (saving_ || zipSaveInFlight_)
  {
    status(QStringLiteral("正在保存，请稍候…"));
    return;
  }
  QString error;
  if (!saveInteractive(&error) && !error.isEmpty())
  {
    status(error);
  }
  updateSaveActionState();
}

bool JsonEditorPage::isDirty() const
{
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  return editor != nullptr && editor->isDirty();
}

QString JsonEditorPage::currentDirectory() const
{
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  return editor != nullptr ? editor->currentDirectory() : QString();
}

int JsonEditorPage::nodeCount() const
{
  const QString path = QDir(currentDirectory()).filePath(QStringLiteral("nodes.json"));
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    return 0;
  }
  QJsonParseError parseError;
  const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    return 0;
  }
  return document.object().value(QStringLiteral("nodes")).toArray().size();
}

void JsonEditorPage::setVehiclePose(double x, double y, double yawRadians)
{
  setVehiclePoseFull(x, y, 0.0, 0.0, 0.0, std::sin(yawRadians * 0.5),
                     std::cos(yawRadians * 0.5));
}

void JsonEditorPage::applyVehicleDisplayPose(double x, double y, double z, double qx, double qy,
                                             double qz, double qw)
{
  vehiclePoseX_ = x;
  vehiclePoseY_ = y;
  vehiclePoseZ_ = z;
  vehiclePoseQx_ = qx;
  vehiclePoseQy_ = qy;
  vehiclePoseQz_ = qz;
  vehiclePoseQw_ = qw;
  // 画布是二维编辑视图，只取平面 yaw；完整四元数只用于对话框预填与 /current_pose。
  vehiclePoseYaw_ = std::atan2(2.0 * (qw * qz + qx * qy),
                               1.0 - 2.0 * (qy * qy + qz * qz));
  vehiclePoseValid_ = true;

  if (view::IMapView* target = mapView())
  {
    target->setVehiclePose(x, y, vehiclePoseYaw_, true);
  }
}

void JsonEditorPage::setVehiclePoseFull(double x, double y, double z, double qx, double qy,
                                        double qz, double qw)
{
  applyVehicleDisplayPose(x, y, z, qx, qy, qz, qw);
  // 实时/手工位姿：不再是“文件值”，冷启动初始化不得再覆盖它。
  vehiclePoseFromInitPose_ = false;

  // 只有真实协议帧（以及手工「初始化位置」保存）才推进进程内 /current_pose：
  // 工具的“基于车辆位姿添加站点”、独立工具位姿弹窗、调试台读取的话题数据都以此为准，
  // 启动时按 ndt_init_pose.yaml 摆放的显示位姿绝不能写进来（见 applyVehicleDisplayPose）。
  geometry_msgs::PoseStamped pose;
  pose.pose.position.x = x;
  pose.pose.position.y = y;
  pose.pose.position.z = z;
  pose.pose.orientation.x = qx;
  pose.pose.orientation.y = qy;
  pose.pose.orientation.z = qz;
  pose.pose.orientation.w = qw;
  ::ant_ui::compat::publishPose("/current_pose", pose);
}

void JsonEditorPage::initializeVehiclePose(double x, double y, double yawRadians)
{
  setVehiclePose(x, y, yawRadians);
  status(QStringLiteral("车辆位置已初始化：X=%1 m，Y=%2 m，航向=%3°")
             .arg(x, 0, 'f', 3)
             .arg(y, 0, 'f', 3)
             .arg(qRadiansToDegrees(yawRadians), 0, 'f', 1));
}

bool JsonEditorPage::addStationAtVehiclePose(QString* error)
{
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (editor == nullptr)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("编辑器不可用");
    }
    return false;
  }
  return editor->addStationAtVehiclePose(error);
}

void JsonEditorPage::applyEditorShortcutOverrides()
{
  const bool quickAddOn =
      quickAddStationAction_ != nullptr && quickAddStationAction_->isChecked();
  if (quickAddStationShortcut_ != nullptr)
  {
    // 页面隐藏时 P 也停用：避免 deactivateSession() 后仍从后台触发；
    // 橡皮擦激活时让位给鼠标擦除，避免误加站点。
    quickAddStationShortcut_->setEnabled(isVisible() && quickAddOn && !eraserActive_);
  }

  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (editor == nullptr)
  {
    return;
  }
  if (toolMotionShortcuts_.isEmpty())
  {
    // 工具把 W/A/S/D 绑定为站点操作（抬升/下降/逆时针/顺时针），
    // 1/2/3/4 作为点动的升降/倾斜键也要让位；退出后恢复。
    // A 不再因快速添加让位（已改 P）。
    const QKeySequence keys[] = {
        QKeySequence(Qt::Key_W), QKeySequence(Qt::Key_A),
        QKeySequence(Qt::Key_S), QKeySequence(Qt::Key_D),
        QKeySequence(Qt::Key_1), QKeySequence(Qt::Key_2),
        QKeySequence(Qt::Key_3), QKeySequence(Qt::Key_4)};
    for (auto* shortcut : editor->findChildren<QShortcut*>())
    {
      if (shortcut == nullptr)
      {
        continue;
      }
      const QKeySequence key = shortcut->key();
      for (const QKeySequence& candidate : keys)
      {
        if (key == candidate)
        {
          toolMotionShortcuts_.append(shortcut);
          break;
        }
      }
    }
  }
  for (QShortcut* shortcut : toolMotionShortcuts_)
  {
    if (shortcut != nullptr)
    {
      // 页面隐藏时保持禁用：deactivateSession() 已停用工具动作，不能被这里重新启用。
      shortcut->setEnabled(isVisible() && !vehicleControlActive_ && !eraserActive_);
    }
  }
  for (QShortcut* shortcut : toolUndoShortcuts_)
  {
    if (shortcut != nullptr)
    {
      // 橡皮擦激活时 Ctrl+Z 属于擦除撤销，工具地图撤销暂时让位。
      shortcut->setEnabled(isVisible() && !eraserActive_);
    }
  }
  for (QShortcut* shortcut : toolCancelShortcuts_)
  {
    if (shortcut != nullptr)
    {
      // 橡皮擦激活时 Esc 先退出橡皮擦，不能同时触发工具取消选择。
      shortcut->setEnabled(isVisible() && !eraserActive_);
    }
  }
  if (eraserUndoShortcut_ != nullptr)
  {
    eraserUndoShortcut_->setEnabled(eraserActive_ && isVisible());
  }
  if (eraserCancelShortcut_ != nullptr)
  {
    eraserCancelShortcut_->setEnabled(eraserActive_ && isVisible());
  }
}

void JsonEditorPage::updateSaveActionState()
{
  if (saveMapAction_ == nullptr)
  {
    return;
  }
  // 新建地图还没有保存目录：只要有内容也要让「保存」可用，点击后与 Ctrl+S 一样
  // 先选一次保存目录（同一个窗口，不会叠加对话框）。
  // 不能用 isDirty() 判断：QUndoStack 在 push 过程中就发出 changed，此时 index 还没
  // 递增，isDirty() 仍是 false，会漏掉「新建地图的第一次改动」。
  const bool hasDirectory = !currentDirectory().isEmpty();
  const bool hasDoc = hasDocument();
  const bool vehicle = fileScope_ == FileScope::Vehicle;
  // 站点对齐只操作已打开地图的节点；没有文档时禁用，避免误以为可以输入。
  if (alignStationsAction_ != nullptr)
  {
    alignStationsAction_->setEnabled(hasDoc);
  }
  const bool saveEnabled = hasDoc && !switchingFileScope_ && !attachingVehicleTarget_ &&
                           !saving_ && !zipSaveInFlight_;
  saveMapAction_->setEnabled(saveEnabled);
  if (exportMapAction_ != nullptr)
  {
    exportMapAction_->setEnabled(saveEnabled);
  }
  // 保存已改为「每次询问车体/本机 + 文件名，只落盘一个 zip 压缩包」：
  // tooltip 不再区分车体目标/本机目录，只说明正在保存时不可用。
  QString saveTip;
  if (saving_ || zipSaveInFlight_)
  {
    saveTip = QStringLiteral("正在保存地图压缩包…（完成后可再次保存）");
  }
  else if (vehicle && !vehicleLinked_)
  {
    saveTip = QStringLiteral("保存地图压缩包（每次选择车体/本机与文件名）；"
                             "当前未连接车体，选车体会提示连接。快捷键 Ctrl+S");
  }
  else
  {
    saveTip = QStringLiteral("保存地图压缩包（每次选择车体/本机与文件名，快捷键 Ctrl+S）");
  }
  saveMapAction_->setToolTip(saveTip);

  if (switchFileScopeAction_ == nullptr)
  {
    return;
  }
  const bool busy = saving_ || uploadInFlight_ || attachingVehicleTarget_ || switchingFileScope_ ||
                    zipSaveInFlight_;
  const bool connected = vehicleLinked_ && vehicleFs_ != nullptr;
  switchFileScopeAction_->setText(vehicle ? QStringLiteral("切换本机文件")
                                          : QStringLiteral("切换车体文件"));
  // 来源切换本身不需要连接车体；未连接时只切模式，真正写车体时再要求目标/连接。
  switchFileScopeAction_->setEnabled(!busy);
  QString tip;
  if (busy)
  {
    tip = QStringLiteral("正在保存/回传车体，请稍候再切换文件来源");
  }
  else if (vehicle)
  {
    tip = vehicleTargetSet_
              ? QStringLiteral("当前：车体文件（%1）。点击选择本机目录并保存当前地图，之后保存只写本机")
                    .arg(displayVehicleTarget())
              : QStringLiteral("当前：车体文件（未选择车体目录）。点击切换为本机文件；"
                               "连接车体后可打开车体地图或重新切换以选择目录");
  }
  else if (connected)
  {
    const QString localShown =
        hasDirectory ? currentDirectory() : QStringLiteral("未打开地图");
    tip = QStringLiteral("当前：本机文件（%1）。点击选择车体目录并写入当前地图，之后保存写回车体")
              .arg(localShown);
  }
  else
  {
    tip = QStringLiteral("当前：本机文件（未连接车体）。点击切换为车体文件；"
                         "连接后才能选择目录并写回车体");
  }
  switchFileScopeAction_->setToolTip(tip);
}

void JsonEditorPage::reportSaveFailure(const QString& error)
{
  if (error.isEmpty())
  {
    return;
  }
  // 重入/忙碌提示不是失败：只写状态栏，避免点两下保存就弹窗。
  if (error.contains(QStringLiteral("请稍候")))
  {
    status(error);
    return;
  }
  status(error);
  // 需求 14：真实失败（写盘失败、车体回传失败、目录不可写）必须弹窗说明原因。
  // 同一次保存只会从 UI 入口走到这里一次，不会连续弹两个窗。
  QMessageBox::warning(this, QStringLiteral("保存失败"), error);
}

void JsonEditorPage::saveFromToolbar()
{
  // 每次保存都先问「车体 / 本机」和文件名，最终只落盘一个 zip；
  // 成功状态与保存后的点云图另存提示都在 saveMapArchive 里按“先状态、后弹窗”完成。
  QString error;
  if (!saveInteractive(&error))
  {
    reportSaveFailure(error);
  }
  updateSaveActionState();
}

void JsonEditorPage::setExternalPointCloud(const ant_ui::view::PointCloud& cloud)
{
  auto* canvas = editor_ != nullptr
                     ? editor_->findChild<forklift_nav::RvizEmbedWidget*>()
                     : nullptr;
  if (canvas == nullptr)
  {
    return;
  }
  canvas->setExternalPointCloud(cloud);
  // 外部点云逐帧到达：属性页实时更新，日志只在结论变化时写（刷新函数内部去重）。
  refreshPointCloudFrameStatus(true);
  if (cloud.isEmpty())
  {
    status(QStringLiteral("车体外部点云已清空"));
  }
  else
  {
    status(QStringLiteral("车体外部点云：%1 点").arg(cloud.size()));
  }
}

void JsonEditorPage::showEvent(QShowEvent* event)
{
  QWidget::showEvent(event);
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (editor != nullptr)
  {
    editor->activateSession();
    // activateSession 会把工具全部快捷键重新 enable；快速添加（P）/点动（WASD）
    // 的覆盖、保存快捷键接管都是页面层覆盖，必须在这里重新压一次。
    applyEditorShortcutOverrides();
    applySaveShortcutOverrides();
  }
  updateSaveActionState();
  updateEraserActionState();
  // 角标是画布宿主的非布局子控件：页面重新显示时按当前连接态刷新并重新置顶，
  // 避免被后来创建/前置的画布子控件盖住。
  updateVehicleConnectionBadge();
  if (canvasConnectionBadge_ != nullptr)
  {
    canvasConnectionBadge_->raise();
  }
  // 页面重新显示：区域站点高亮恢复（隐藏时停表并清过层）。
  updateZoneFlashTimer();
  refreshZoneHighlight();
  // 首次显示时视图才可能就绪：补一次绑定，并让标尺/角标按当前相机重画。
  if (canvasView_ == nullptr)
  {
    wireCanvasChrome();
  }
  updateRulerCorner();
  if (topRuler_ != nullptr)
  {
    topRuler_->update();
  }
  if (leftRuler_ != nullptr)
  {
    leftRuler_->update();
  }
  refreshProperties();
  // 每次回到部署工具页重读车体感知配置模板：车体上 runtime.yaml 更新后
  // 不需要断开重连；未连接/文件服务不可用时是空操作。
  refreshVehiclePerceptionProfiles(true);
  // 首次显示时画布才有最终尺寸：此时补一次取景，否则相机停在上次/默认状态。
  // 只有位姿、没有地图时也取景到车体，保证 /current_pose 一到就能看到车。
  if (!fittedOnShow_ && (!currentDirectory().isEmpty() || vehiclePoseValid_))
  {
    fittedOnShow_ = true;
    QTimer::singleShot(0, this, [this]() { fitViewToTarget(false); });
  }
  // 控制态跨页面保持：页面显示只恢复键盘输入，不改变控制状态。
  emit teleopPageVisibilityChanged(true);
}

void JsonEditorPage::hideEvent(QHideEvent* event)
{
  QWidget::hideEvent(event);
  // 切走部署工具页不再退出控制：只暂停键盘点动，控制态与「控制」页签保留。
  // MainWindow 收到 false 后禁用驾驶键并补零，页面回来时会重新启用。
  emit teleopPageVisibilityChanged(false);
  // 页面隐藏前提交/结束当前擦除笔画，避免 GFX 补丁留在半截状态。
  setEraserActive(false);
  // 测距同样只在前台有效：页面隐藏后测距线留在画布上会误导，也白占一个左键状态。
  endMeasure();
  // 区域闪烁只在前台跑：隐藏时停表并清掉 Highlight 层，避免后台空转/残留图元。
  if (zoneFlashTimer_ != nullptr)
  {
    zoneFlashTimer_->stop();
  }
  if (view::IMapView* target = mapView())
  {
    target->clearMarkerLayer(view::MarkerLayer::Highlight);
  }
  auto* editor = qobject_cast<forklift_nav::JsonEditorWidget*>(editor_);
  if (editor != nullptr)
  {
    editor->deactivateSession();
  }
  // 页面隐藏后不允许 Ctrl+S/Ctrl+Shift+S 再从后台触发保存。
  if (pageSaveShortcut_ != nullptr)
  {
    pageSaveShortcut_->setEnabled(false);
  }
  if (pageSaveAsShortcut_ != nullptr)
  {
    pageSaveAsShortcut_->setEnabled(false);
  }
}

void JsonEditorPage::status(const QString& text)
{
  emit statusMessage(text);
}

void JsonEditorPage::statusTransient(const QString& text)
{
  emit statusBarMessage(text);
}

}  // namespace tool
}  // namespace ant_ui
