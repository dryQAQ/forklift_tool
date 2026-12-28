/**
 * @file json_editor_page.h
 * @brief 部署工具页：直接承载工具的 JSON v2 编辑器（1:1 复刻画布）
 *
 * 与旧实现（手写画布 + 手写右键菜单）不同，本页**不再重写任何编辑逻辑**：
 *   - 编辑器 = 工具的 `JsonEditorWidget`（原码），
 *     站点/路径/曲线/区域/属性/绑定/撤销/框选/右键菜单/快捷键全部是工具实现；
 *   - 画布   = `tool_shim` 的 `RvizEmbedWidget`，内部托管 ant_ui 的 `GlMapView`。
 *
 * 本页只做七件事：顶部工具菜单栏（站点路线 / 地图 / 视图 / 配置四个分组入口）、
 * 左侧分组动作栏（当前分组内的动作，图标 + 中文标签）、
 * 右侧「站点 / 路线」标签页（控制态临时增加「控制」速度页；操作日志改为顶栏非模态
 * 窗口，车体实时信息移到配置组）、Marker 路由、车体地图回写与车体位姿/状态转发。
 * 站点/路线页的选区/文档刷新与写入通过 JsonEditorWidget 新增的桥接接口完成，
 * 不复制编辑逻辑；只要出现非空站点选区，右侧页签自动回到「站点」页。
 * 原点云来源/避障页头行已隐藏；视图组「点云来源」按钮也已隐藏，控件保留为状态载体。
 */
#ifndef ANT_UI_TOOL_JSON_EDITOR_PAGE_H
#define ANT_UI_TOOL_JSON_EDITOR_PAGE_H

#include <QByteArray>
#include <QCursor>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QPointer>
#include <QPoint>
#include <QString>
#include <QWidget>

#include <functional>
#include <optional>

#include "ant_ui/view/point_cloud.h"
#include "ant_ui/view/vehicle_image.h"
#include "forklift_nav_deploy/ui/vehicle_error_state.h"

class QAction;
class QCheckBox;
class QComboBox;
class QDialog;
class QEvent;
class QLabel;
class QMenu;
class QPushButton;
class QShortcut;
class QSplitter;
class QStackedWidget;
class QTabWidget;
class QTimer;
class QToolBar;
class QToolButton;

namespace forklift_nav
{
class EditorLayoutManager;
class JsonEditorWidget;
namespace jsonv2
{
class JsonMapWorkspace;
}
}  // namespace forklift_nav

namespace ant_ui
{
namespace view
{
class IMapView;
class IRemoteFs;
class PointCloud;
class PointCloudGridExportWorker;
class PointCloudWorker;
struct PointCloudLoadResult;
class RemoteVehicleFs;
class ViewportImageExportJob;
}  // namespace view

namespace ui
{
class VehicleIconAdjustPopup;
class ZoneStationDialog;
}

namespace tool
{

class MapPropertyPanel;
class MapRulerWidget;
class RasterEraser;
class RoutePropertyPanel;
class StationPropertyPanel;
class TeleopControlPanel;

class JsonEditorPage : public QWidget
{
  Q_OBJECT

public:
  explicit JsonEditorPage(QWidget* parent = nullptr);
  ~JsonEditorPage() override;

  /** @brief 打开本地 JSON v2 地图目录。 */
  bool openDirectory(const QString& directory, QString* error = nullptr);

  /** @brief 从车体（协议 v1.2 文件服务）读取地图到本地缓存后打开。 */
  bool openFromVehicle(ant_ui::view::RemoteVehicleFs* fs, const QString& remoteDir,
                       QString* error = nullptr);

  /** @brief 异步版本：生产 UI 使用，回调保证在对象线程触发一次。 */
  void openFromVehicleAsync(ant_ui::view::RemoteVehicleFs* fs, const QString& remoteDir,
                            std::function<void(bool ok, const QString& error)> callback);
  /** @brief 当前内容是否来自车体（保存会写回车体；根目录导入也为 true）。 */
  bool isRemoteSource() const { return remoteSource_; }

  /**
   * @brief 「导出点云」的默认文件名：png + 本地时间（精确到秒）+ .png。
   *
   * 例：2026-12-17 09:12:08 → `png20261217_091208.png`。参数用于固定测试时钟；
   * 无效时间返回空字符串。
   */
  static QString pointCloudExportFileName(const QDateTime& localTime);
  /**
   * @brief 「导出点云」保存对话框起始目录：上次确认的导出目录 > 应用默认目录。
   *
   * 记录键为 `deployTool/lastPointCloudExportDirectory`；保存目录不存在时回退，
   * 不复用点云导入目录或地图压缩包目录。
   */
  static QString pointCloudExportDirectory();

  /**
   * @brief 当前文件的读写目标：本机目录还是车体目录。
   *
   * 切换来源只改读写目标，不改变当前地图内容，也不清空已导入点云；
   * 保存/另存为、地图打开、点云导入都以它为准。默认车体文件
   * （无文档/未连接时允许处于该状态）。
   */
  enum class FileScope
  {
    Local,
    Vehicle,
  };
  FileScope fileScope() const { return fileScope_; }

  /**
   * @brief 覆盖「切换车体文件」的目标目录选择器（宿主/测试注入）。
   *
   * 为空时打开 `VehicleFileBrowserDialog` 的 SelectDirectory / ImportMap 用途；
   * 返回 false 表示用户取消。目录为空字符串是合法的（fs_root 根目录）。
   */
  using VehicleDirectoryChooser =
      std::function<bool(const QString& initialPath, QString* directory)>;
  void setVehicleDirectoryChooser(VehicleDirectoryChooser chooser);

  /** @brief 本机路径选择器（目录/文件）；为空时使用 QFileDialog。 */
  using FileChooser = std::function<bool(const QString& initialPath, QString* path)>;
  /** @brief 本机点云/图片多选回调；为空时使用 QFileDialog::getOpenFileNames。 */
  using MultiFileChooser =
      std::function<bool(const QString& initialPath, QStringList* paths)>;
  void setLocalDirectoryChooser(FileChooser chooser);
  void setLocalFileChooser(MultiFileChooser chooser);
  void setVehicleFileChooser(FileChooser chooser);
  /** @brief 保存编辑点云图的 PNG 路径选择器（宿主/测试注入）；为空时用 QFileDialog。 */
  void setEditedPointCloudImageChooser(FileChooser chooser);
  /** @brief 地图组「pcd转png」的 PCD 选择器；为空时用本机 QFileDialog。 */
  void setPcdToPngFileChooser(FileChooser chooser);
  /** @brief 选完 PCD 后选择 PNG 保存路径（含文件名）；为空时用本机保存对话框。 */
  void setPcdToPngSaveFileChooser(FileChooser chooser);
  /** @brief 目标 PNG 已存在时是否覆盖；为空时询问用户。参数为完整输出路径。 */
  void setPcdToPngOverwriteConfirmer(std::function<bool(const QString&)> confirmer);

  // ==================== 导入 / 保存位置（每次询问：车体 / 本机） ====================
  /**
   * @brief 「导入地图 / 导入点云」前先选位置：车体 / 本机 / 取消。
   *
   * 默认实现弹一个只有三态的按钮框（车体文件 / 本机文件 / 取消），默认选中
   * defaultScope（首次车体，之后沿用上次选择）。测试可完全绕过对话框。
   */
  using FileLocationChooser = std::function<bool(FileScope defaultScope, FileScope* chosen)>;
  void setFileLocationChooser(FileLocationChooser chooser);

  /** @brief 一次「导入地图」的目标描述（位置 + 目录/压缩包 + 路径）。 */
  struct MapImportRequest
  {
    /** 车体还是本机。 */
    FileScope location{FileScope::Vehicle};
    /** true = 压缩包（.zip），false = 六文件目录。 */
    bool archive{false};
    /** 本机位置：本机目录或本机 .zip 路径（location==Local 时有效）。 */
    QString localPath;
    /** 车体位置：车体目录或车体 .zip 相对路径（location==Vehicle 时有效）。 */
    QString remotePath;
  };
  /**
   * @brief 「导入地图」的完整选择器：位置 + 目录/压缩包 + 路径。
   *
   * 为空时按默认交互：先问位置（本机还会再问「压缩包 / 目录」），再弹对应的
   * 本机文件对话框或车体文件浏览器。测试注入后完全不弹窗口。
   */
  using MapImportChooser =
      std::function<bool(const MapImportRequest& initial, MapImportRequest* out)>;
  void setMapImportChooser(MapImportChooser chooser);

  /** @brief 一次「保存地图压缩包」的目标（位置 + 文件名 / 目录）。 */
  struct MapArchiveSaveRequest
  {
    /** 车体还是本机。 */
    FileScope location{FileScope::Vehicle};
    /** 本机完整文件路径（含 .zip；location==Local 时有效）。 */
    QString localPath;
    /** 车体目标目录（相对 fs_root；location==Vehicle 时有效，空 = 根目录）。 */
    QString remoteDirectory;
    /** 压缩包文件名（不含路径；默认 `map<yyyyMMdd_HHmmss>.zip`，也可自定义）。 */
    QString archiveName;
  };
  /**
   * @brief 「保存」的完整选择器：位置 + 文件名（本机）或目录 + 文件名（车体）。
   *
   * 为空时按默认交互：本机用 QFileDialog::getSaveFileName（默认
   * `<上次目录>/map<yyyyMMdd_HHmmss>.zip`）；车体用 VehicleFileBrowserDialog 选目录，
   * 再用 QInputDialog 输入文件名。测试注入后完全不弹窗口。
   */
  using MapArchiveSaveChooser =
      std::function<bool(const MapArchiveSaveRequest& initial, MapArchiveSaveRequest* out)>;
  void setMapArchiveSaveChooser(MapArchiveSaveChooser chooser);

  /**
   * @brief 用户可见的保存入口：**每次都先问**「车体 / 本机」和文件名，再落盘一个 zip。
   *
   * 顶栏「保存」、Ctrl+S、Ctrl+Shift+S、站点页保存快捷键全部走这里；
   * 成功后地图只是缓存里的工作副本，磁盘上只有用户选的那一个压缩包。
   * 取消/失败不改变当前地图，也不清 dirty。
   */
  bool saveInteractive(QString* error = nullptr);

  /**
   * @brief 按已选好的目标把当前地图写成**一个 zip 压缩包**。
   *
   * 流程：提交站点属性草稿 → 校验可写 → 暂存到
   * `<cache>/map-saves/<地图名>-<uuid>`（六个 JSON）→ 打包 → 本机 QSaveFile 原子写
   * / 车体 stat 后 writeAtomicallyAsync（带哈希做冲突检测）。
   * 车体分支是异步的：函数返回 true 表示已受理，最终结果通过 finishing 状态栏与
   * 操作日志给出（`zipSaveInFlight_` 在此期间为 true）。
   */
  bool saveMapArchive(const MapArchiveSaveRequest& request, QString* error = nullptr);

  /**
   * @brief 导入本机 .zip 地图压缩包（自动解压六个 JSON 再加载）。
   *
   * 解压到 `<cache>/map-imports/<sha256(zip).left(16)>`，只写
   * JsonMapWorkspace::fileNames() 白名单；失败时保留当前地图不变。
   */
  bool openMapArchiveFromLocal(const QString& zipPath, QString* error = nullptr);

  /**
   * @brief 从车体异步读取并导入一个 .zip 地图压缩包。
   *
   * 回调在对象线程触发一次；失败时保留当前地图不变（解压目录尽力清理）。
   */
  void openZipFromVehicleAsync(ant_ui::view::RemoteVehicleFs* fs, const QString& remoteZipPath,
                               std::function<void(bool ok, const QString& error)> callback);

  /**
   * @brief 解析本地缓存的 PCD/PLY，或导入 PNG+JSON 点云图并立即显示。
   *
   * PNG/JSON 支持只给其一（自动配同名文件）；PNG 纯图片会作为当前楼层的
   * “导入”来源显示，没有点云点数据。
   * @param localPath 车体文件浏览器下载到本地的缓存路径，或本机 PCD/PLY/PNG/JSON。
   */
  bool importPointCloudFile(const QString& localPath, QString* error = nullptr);

  /**
   * @brief 批量导入本机点云，按同目录 `map_transforms.yaml` 的 `from`→`floor` 归层。
   *
   * 只导入传入的 PCD/PLY，不再自动带入未选中的同目录文件。每个文件按自身
   * 同目录的 yaml 归层和定位；没有 yaml 归属的已选文件仍导入当前楼层。
   * 同楼层多份文件先分别应用显示变换，再按文件名顺序合并。
   *
   * @param errors 可选：逐条追加失败原因（不存在 / 解析失败 / 无有效点等）。
   * @return 成功解析并写入画布的文件数；0 = 没有成功导入任何文件。
   */
  int importPointCloudFilesByFloor(
      const QStringList& localPaths, QStringList* errors = nullptr,
      const std::function<void(int completed, int total, const QString& fileName)>& progress = {},
      QStringList* importedPaths = nullptr);
  /**
   * @brief 批量导入图片点图，整批校验成功后才替换当前楼层的导入内容。
   *
   * 每张图片独立按内嵌坐标 / 同名 JSON 定位；所有图片归属当前楼层，不读取
   * map_transforms.yaml。任一文件失败时不改动画布。errors 按文件追加原因。
   */
  bool importPngPointCloudSelectionBatch(const QStringList& imageOrJsonPaths,
                                         bool selectImportedSource = true,
                                         QStringList* errors = nullptr);

  /**
   * @brief 目录批量点云导入（程序化/测试入口；需求 16）。
   *
   * 扫描目录内 PCD/PLY，按同目录 `map_transforms.yaml` 的 `from`→`floor` 归层：
   * 当前楼层立即异步加载，其它楼层登记后在切楼层时惰性加载（LRU 常驻
   * `display.pointcloud_batch_cache_floors` 层）。无 yaml 条目/同层重复文件跳过并写日志。
   * 目录不存在或没有可归层文件时只发状态提示，不改动已有点云。
   */
  void importPointCloudDirectoryFrom(const QString& directory);

  /**
   * @brief 旧版「登记同目录其它楼层点云」入口（保留兼容）。
   *
   * 当前「导入点云」已改为只导入用户明确选择的文件
   * （见 importPointCloudFilesByFloor），不再调用本入口；它仍保留给旧的
   * 程序化/测试调用，行为仍是登记其它楼层并在切楼层时惰性加载。
   */
  void registerPointCloudSiblings(const QString& importedPath);

  /**
   * @brief 异步导入点云：读盘/解析在 PointCloudWorker，GUI 只应用结果。
   *
   * 车体文件下载回调里使用本方法；回调在 GUI 线程触发一次。
   */
  void importPointCloudFileAsync(
      const QString& localPath,
      std::function<void(bool ok, const QString& error)> callback);

  /**
   * @brief 从车体路径导入点云或 PNG+JSON 点云图。
   *
   * PCD/PLY 会先按车体路径找 `map_transforms.yaml`（PCD 同目录 /
   * `MAPS/pointcloud_map/` / `pointcloud_map/`），把命中的平移+旋转作为仅显示变换；
   * PNG 则按同名 JSON/image 字段配对。主窗口「车体文件 → 导入 → 点云图…」走这里。
   * 成功后把点云来源切到「导入」。
   */
  void importVehiclePointCloudAsync(
      const QString& remotePath,
      std::function<void(bool ok, const QString& error)> callback);

  /** @brief 注入主窗口的点云 worker（不接管所有权）；为空时异步导入回退同步。 */
  void setPointCloudWorker(ant_ui::view::PointCloudWorker* worker);

  /**
   * @brief 校验并设置本地缓存的 STL 为车体显示模型。
   *
   * @param localPath   本地缓存路径（内容寻址，文件名可能带内容哈希）。
   * @param error       失败原因（可为空）。
   * @param displayName 状态栏显示的名字（如车体上的 `叉车01.STL`）；空 = 用缓存文件名。
   *
   * 车体模型只在 `/current_pose` 有效时显示；导入本身只改显示状态，不写盘。
   */
  bool importVehicleModelFile(const QString& localPath, QString* error = nullptr,
                              const QString& displayName = QString());

  /**
   * @brief 网关 pong 上报的车体配置路径（声光输出/业务约束）。
   *
   * 两者都非空时，「车体配置」用上报路径并走文件服务读写；为空（旧网关/车体
   * bus.yaml 未配 signal_config）时按车体统一布局
   * `~/work/workspace/config/sensor/...` 经文件服务读取，界面不再退回本机路径。
   * 未连接车体时只提示车体路径，不读写本机文件。
   */
  void setVehicleSignalConfig(const QString& outputs, const QString& constraints);

  /** @brief 车体文件系统（主窗口持有，不接管所有权）；空 = 未接入。 */
  void setVehicleFileSystem(ant_ui::view::RemoteVehicleFs* fs);

  /**
   * @brief 车体链路状态（决定「车体配置」「初始化位置」走车体还是提示/本机）。
   *
   * @param connected 是否已连接车体。
   * @param endpoint  连接端点 `host:port`，只用于画布左上角角标文案；
   *                  空表示未知（旧调用/测试），角标回退为「已连接车体」。
   */
  void setVehicleLinkState(bool connected, const QString& endpoint = QString());

  /**
   * @brief 车体活动状态码（`/signal_controller/active_code` 的一帧）。
   *
   * 每帧都调用（code 未变化的心跳也要更新接收时间）。部署页用它判断声光状态
   * 是否仍在刷新；code 为空表示当前无激活状态，不等同于未连接。
   */
  void setVehicleActiveCode(const QString& code);

  /**
   * @brief 车体 PNG 图标当前的显示微调（顶栏「图标调整」面板修改的值）。
   *
   * 调整只在当前会话内保留、不落盘；默认值全 0。可据此在测试中检查面板步进。
   */
  const ant_ui::view::VehicleImageAdjust& vehicleImageAdjust() const
  {
    return vehicleImageAdjust_;
  }

  /**
   * @brief 网关 pong 上报的车体感知配置模板路径（`perception_config.path`）。
   *
   * 非空且已连接时，部署工具页的「感知配置」下拉改为读取该车体文件；空 = 旧网关
   * 未上报，按 `ant_ui.json` 的 `deployment.perception_profile_vehicle_path` 或内置
   * `fs_root` 相对路径读取。未连接车体时使用本机路径（见工具
   * `setPerceptionProfileLocalPath()`）。
   */
  void setVehiclePerceptionConfig(const QString& path);
  void setLocalPerceptionProfilePath(const QString& path);

  /**
   * @brief 异步刷新车体上的感知配置模板（runtime.yaml）并推给工具。
   *
   * 只在已连接且文件服务可用时发请求；同一时刻只允许一个请求，断线/重连用 token
   * 作废在途回调。读取/解析失败只记录操作日志，保留同一来源最近成功的选项。
   * 页面每次显示会重读一次，
   * 便于取到车体上更新后的 runtime.yaml。
   *
   * @param force false = 每链路只尝试一次（pong 触发）；true = 页面显示/路径变化时重读。
   */
  void refreshVehiclePerceptionProfiles(bool force = false);

  /**
   * @brief 同步「控制车辆 / 失去控制」按钮状态。
   *
   * 由 MainWindow 在真正进入/退出 WASD 点动时调用；用 QSignalBlocker 更新勾选与
   * 文案，不会反过来触发 vehicleControlRequested。reason 非空时写进 tooltip，
   * 便于操作员看到为什么被自动退出控制。
   *
   * 只有手动点击按钮或链路/发送不可用才会调用本方法退出；页面失焦/切页不会
   * 改变控制态。
   */
  void setVehicleControlActive(bool active, const QString& reason = {});
  bool vehicleControlActive() const { return vehicleControlActive_; }

  /**
   * @brief 进入/退出「控制」页设置编辑态。
   *
   * 只切页内状态：编辑态下输入框解锁、状态行标记「编辑中（已暂停发送）」，
   * 控制态、顶栏按钮与控制页签都不变。进入编辑前由 MainWindow 调用
   * TeleopController::suspendForSettingsEdit() 暂停发送；本方法只做界面回写。
   * 未在控制中时忽略进入请求。
   */
  void setTeleopSettingsEditing(bool editing);
  /** @brief 「控制」页当前是否处于设置编辑态。 */
  bool teleopSettingsEditing() const { return teleopSettingsEditing_; }

  /**
   * @brief 右侧「控制」页当前选择的移动速度（m/s）。
   *
   * 页面构造时就创建面板（不加入页签），因此 MainWindow 可以在进入控制前
   * 把这里的值同步给 TeleopController。
   */
  double teleopLinearSpeedMps() const;
  /** @brief 右侧「控制」页当前起升泵速百分比（0–100）。 */
  int teleopLiftSpeedPercent() const;
  /** @brief 右侧「控制」页当前倾斜泵速百分比（0–100）。 */
  int teleopTiltSpeedPercent() const;
  /**
   * @brief 右侧「控制」页的内部硬上限（m/s），来自 teleop.hard_max_linear_speed_kmh。
   *
   * 默认 6.5 km/h（≈1.806 m/s），配置只能调低；MainWindow 用它设置控制器硬上限。
   */
  double teleopHardMaxLinearMps() const;

  /**
   * @brief 把控制器当前发送命令显示到「控制」页。
   *
   * `linearMps` 是内部 m/s（发送时会换 km/h），`steeringAngleRad` 是 A/D 的
   * 转向角，`lift/tilt` 是 KeyboardControl 枚举值。没创建面板/页面已销毁时安全忽略。
   */
  void setTeleopTelemetry(double linearMps, double steeringAngleRad, int lift, int tilt);

  /** @brief 把「保存设置」结果写回右侧「控制」页状态行；面板不存在时安全忽略。 */
  void showTeleopSaveResult(bool ok, const QString& message = QString());

  /** @brief 车体位姿（画布上的车体图标 + 工具“基于车辆位姿添加站点”）。 */
  void setVehiclePose(double x, double y, double yawRadians);

  /**
   * @brief 完整车体位姿：画布显示 + 写入进程内 `/current_pose`（z/四元数原样）。
   *
   * 只有真实协议帧与手工「初始化位置」保存应调用它；启动时按
   * `ndt_init_pose.yaml` 摆放的显示位姿走私有 `applyVehicleDisplayPose()`，
   * 不能污染 `/current_pose` 话题数据。`/current_pose` 里有 roll/pitch 时，
   * 「初始化位置」的“使用当前车辆位姿填入”必须拿到完整四元数，不能只保留 yaw。
   */
  void setVehiclePoseFull(double x, double y, double z, double qx, double qy, double qz,
                          double qw);

  /**
   * @brief 网关 pong 上报的车体文件服务沙箱根（`fs_root`）。
   *
   * 只用于把 `workspace/param/ndt_init_pose.yaml` 显示成绝对路径；空 = 旧网关
   * 未上报，仍按相对路径读写、界面显示 `~/work/...`。
   */
  void setVehicleFsRoot(const QString& root);

  /**
   * @brief 车体文件服务刚可用时自动读取车体默认地图与点云。
   *
   * 由 MainWindow 在 pong 报出 `file-service` 能力后调用；同一链路只尝试一次。
   * 仅当来源仍是「车体文件」且页面为空白（没有打开地图、没有导入点云）时执行，
   * 不覆盖已有内容；地图优先读 `MAPS/load`（兼容 `load`），点云优先读
   * `pointcloud_map`（兼容 `MAPS/pointcloud_map`）下按车体目录顺序的第一个 `.pcd`。
   * 全程不弹模态框，结果写状态栏与「属性」页操作日志。
   *
   * @return true 表示本次启动了自动加载（异步完成）。
   */
  bool autoLoadVehicleFiles();

  /**
   * @brief 冷启动时按 `ndt_init_pose.yaml` 初始化画布车体位姿。
   *
   * 触发时机：进程启动（恢复车体模型之后）一次；本次启动内首次连上车体文件
   * 服务时对车体文件再试一次（笔记本上文件在车体，启动时只能先读本机 HOME）。
   * 只有「还没有任何车体位姿」时才生效：已有 `/current_pose` 或用户手工
   * 「初始化位置」时直接返回 false，绝不用文件值覆盖实时位姿。
   *
   * 未连接车体读 `<HOME>/work/workspace/param/ndt_init_pose.yaml`；连接后读车体
   * `fs_root` 下的同一相对路径（与「初始化位置」弹窗同一套规则）。文件不存在/
   * 为空时静默；结构错误/读取失败只写「属性」页操作日志，不弹模态框。
   * 成功后车体模型（没有模型时为回退图标）显示在该位姿，并按车体取景。
   *
   * **只影响画布显示**：文件位姿不会写入进程内 `/current_pose`，也不改变工具/
   * 调试台读取的实时话题数据；「在车辆当前位置添加站点」（以及独立运行工具的
   * 位姿弹窗）仍然只在真实 `/current_pose` 到达后可用，真实位姿到达时直接覆盖显示值。
   *
   * @return true 表示本次真正发起了读取（车体来源为异步完成）；false 表示跳过
   *         （已有位姿、该来源本链路已尝试过、读取在途或「初始化位置」弹窗打开）。
   */
  bool loadVehicleInitPose();

  /**
   * @brief 三自由度手工初始化（X / Y / 航向）的程序入口。
   *
   * 界面上的「初始化位置」走 `openInitVehiclePoseDialog()`：读写车体
   * `ndt_init_pose.yaml` 后根据文件位姿调用 `setVehiclePoseFull`。本方法保留给
   * 程序化调用/旧接口：与 `setVehiclePose` 同链路，画布图标 + 进程内
   * `/current_pose` 立即更新，真实 `/current_pose` 到达后会覆盖手工值。
   */
  void initializeVehiclePose(double x, double y, double yawRadians);

  /**
   * @brief 在车体当前位姿处添加一个站点（P 键快速添加 / 测试入口）。
   *
   * 未打开地图或没有有效车体位姿时返回 false 并写 error，不弹模态框。
   */
  bool addStationAtVehiclePose(QString* error = nullptr);

  /**
   * @brief 协议下发的车体外部点云（`op:"pointcloud"`）。
   *
   * 空点云表示把外部来源清掉（例如车体切换楼层）。数据只在画布侧缓存，
   * 不写盘：点云是实时观测，不是地图资产。
   */
  void setExternalPointCloud(const ant_ui::view::PointCloud& cloud);

  /**
   * @brief 保存当前地图（本机 JSON，车体模式下同步回写）。
   *
   * 保存成功后先发布“已保存/已保存到车体”状态，再提示另存当前楼层编辑过的
   * 点云图；PNG 取消/失败不回滚地图。saveFromToolbar()/Ctrl+S 都走这里。
   */
  bool save(QString* error = nullptr);
  bool isDirty() const;
  QString currentDirectory() const;

  /** @brief 当前地图的站点数（直接从 nodes.json 读取，供测试与状态显示）。 */
  int nodeCount() const;
  /** @brief 最近一次从工具收到的图元数量（验证渲染链路已通）。 */
  int markerCount() const { return lastMarkerCount_; }

  /**
   * @brief 地图画布宿主控件（编辑器视图区域，不含标尺与左右侧栏）。
   *
   * 主窗口用它把状态消息弹窗居中放在画布上；页面尚未构建时返回 nullptr。
   */
  QWidget* canvasAnchorWidget() const { return editorHost_; }

  /** @brief 一次双向同步的结果（供测试与状态显示）。 */
  struct UploadResult
  {
    int written{0};
    /** 非空表示该文件在车体侧已被改动，本次未写入。 */
    QString conflictFile;
    /** 非空表示普通失败（网络、权限等）。 */
    QString error;
    /** 因失败/冲突而未回传的文件（写进待回传队列）。 */
    QStringList pending;
    /** 本次成功写入车体的文件名（按写入顺序），供操作日志显示。 */
    QStringList writtenFiles;
  };

  /**
   * @brief 把缓存目录里改动过的地图文件写回车体（只写变化的文件）。
   *
   * 抽成静态函数便于用 `LocalFs` 单测冲突检测：生产路径传 `RemoteVehicleFs`。
   * 每个文件都以 `snapshot` 里记录的哈希作为 `expect_sha256`，
   * 车体侧内容变了就拒绝写入并回 `conflictFile`。
   *
   * @param sourceDirectory 本机字节来源目录（车体导入=缓存；本机挂接=本机地图目录）。
   */
  static UploadResult uploadChangedFilesTo(ant_ui::view::IRemoteFs* fs,
                                           const QString& remoteDirectory,
                                           const QString& sourceDirectory,
                                           QHash<QString, QByteArray>* snapshot);

  // ---- 断网补存（W6 / N4b）----
  /** @brief 待回传队列的文件路径（在本地缓存目录下）。 */
  static QString pendingQueuePath(const QString& cacheDirectory);
  /** @brief 记录哪些文件"已暂存本地、待回传"（写盘，重连后仍有效）。 */
  static bool writePendingQueue(const QString& cacheDirectory, const QStringList& files,
                                QString* error = nullptr);
  /** @brief 读取待回传列表（文件不存在视为空）。 */
  static QStringList readPendingQueue(const QString& cacheDirectory);
  /** @brief 清空待回传标记（全部成功回传后调用）。 */
  static void clearPendingQueue(const QString& cacheDirectory);

  /** @brief 是否存在待回传的改动（状态栏与测试用）。 */
  bool hasPendingUploads() const;
  /** @brief 连接恢复后重试待回传队列。 */
  void retryPendingUploads();

  /**
   * @brief 重新读取画布图元样式（站点名颜色）并重发底图 Marker。
   *
   * 设置窗口保存主题色后由 MainWindow 调用：无需重启即可让当前部署页的站点名
   * 标签换色。页面/编辑器未创建或没有地图时安全返回。
   */
  void refreshCanvasMarkerStyle();
  /**
   * @brief 重新应用 display.theme_* 界面配色（无需重启）。
   *
   * 刷新顶部工具菜单/action 栏、左侧工具组子栏目、右侧属性页签以及站点/路线
   * 属性面板的样式。由设置窗口保存后调用。
   */
  void refreshUiTheme();

signals:
  void statusMessage(const QString& text);
  /**
   * @brief 连接阶段的页面瞬态状态信号（位置初始化、自动加载进度/结果等）。
   *
   * 连接车体期间这类状态只写操作日志，不再显示底部 AntMessage 消息条；
   * 信号保留给页面内部监听与测试，MainWindow 不再连接到消息条展示。
   */
  void statusBarMessage(const QString& text);
  /** @brief 当前操作需要提示用户注意的页面通知（如未选站点、取消导出），仍走底部消息条。 */
  void statusBarNotice(const QString& text);

  /**
   * @brief 当前操作需要车体但未连接：请宿主立即弹未连接提示窗。
   *
   * 页面只发意图（定位车体但未连接、导入/保存选车体但未连接、点云导入选车体但未连接），
   * 弹窗、IP/端口与连接动作都在 MainWindow 的提示控制器里。
   */
  void vehicleConnectionPromptRequested();

  /**
   * @brief 用户点击顶栏「控制车辆 / 失去控制」。
   *
   * 页面只负责发出意图，不直接访问协议；MainWindow 校验链路/车体状态后决定
   * 是否真正启停，并通过 setVehicleControlActive() 回写按钮状态。
   */
  void vehicleControlRequested(bool active);
  /**
   * @brief 部署工具页显示/隐藏（showEvent/hideEvent）。
   *
   * MainWindow 用它暂停/恢复键盘点动输入：页面隐藏时不响应 W/A/S/D/0-5，
   * 但控制态本身保持不变；只有手动点击「失去控制」或链路故障才退出。
   */
  void teleopPageVisibilityChanged(bool visible);
  /**
   * @brief 右侧「控制」页改了移动速度（m/s）。
   *
   * 页面只把用户设置转给 MainWindow，由 MainWindow 写入 TeleopController；
   * 设置值在进入控制前就已经生效，控制中修改则在下一 tick 生效。
   */
  void teleopLinearSpeedChanged(double linearMps);
  /** @brief 右侧「控制」页改了起升泵速百分比。 */
  void teleopLiftSpeedPercentChanged(int percent);
  /** @brief 右侧「控制」页改了倾斜泵速百分比。 */
  void teleopTiltSpeedPercentChanged(int percent);
  /**
   * @brief 用户点击右侧「控制」页「编辑」。
   *
   * 页面只转发意图；MainWindow 暂停点动发送（补一帧 mode=0）后调用
   * setTeleopSettingsEditing(true) 解锁输入。控制态本身不变。
   */
  void teleopSettingsEditRequested();
  /**
   * @brief 用户点击右侧「控制」页「保存设置」。
   *
   * 页面只转发意图；MainWindow 把当前值写入 TeleopController 并内部重启一次控制，
   * 成功后通过 showTeleopSaveResult() 回写状态。界面控制态不因此变化。
   */
  void teleopSettingsSaveRequested();

protected:
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  /** @brief 创建页面最顶部的工具菜单栏：四个分组入口 + 切换文件/控制/定位/搜索/操作日志/保存。 */
  void buildToolMenuBar();
  /** @brief 从 display 段读取图标边长：toolbar_icon_size / icon_size（缺省/0/非法 = 44/36）。 */
  void loadIconSizes();
  /** @brief 应用 display.theme_* 的工具栏/左侧子栏目/站点路线页配色。 */
  void applyChromeTheme();
  /** @brief 创建顶栏「切换车体文件 / 切换本机文件」action（紧挨「保存」左侧）。 */
  void buildFileScopeAction();
  /** @brief 顶栏「控制车辆 / 失去控制」action（切换文件来源与保存之间）。 */
  void buildVehicleControlAction();
  /** @brief 按链路与控制态刷新「控制车辆」action 的文案/可用性/tooltip。 */
  void updateVehicleControlAction();
  /** @brief 控制态开始时把「控制」页签插到属性/站点/路线旁边并自动选中。 */
  void showTeleopControlTab();
  /** @brief 退出控制时移除「控制」页签并恢复到进入前的页签。 */
  void hideTeleopControlTab();
  /** @brief 创建点云来源菜单 action 与避障范围显示侧栏 action（点云来源按钮在 populateSidebar 中隐藏）。 */
  void buildDisplayActions();
  /** @brief 把原部署主界面的「车体配置」按钮重构为侧栏 action。 */
  void buildVehicleConfigAction();
  /** @brief 配置侧栏「初始化位置」action。 */
  void buildInitVehiclePoseAction();
  /** @brief 打开「初始化位置」：读写 ndt_init_pose.yaml（位置 + 四元数）。 */
  void openInitVehiclePoseDialog();
  /** @brief 视图侧栏「快速添加站点」开关（P 键）。 */
  void buildQuickAddStationAction();
  /**
   * @brief 按快速添加开关与点动控制态覆盖工具快捷键。
   *
   * - P：本页「快速添加站点」，随开关启用/禁用；
   * - W/A/S/D：工具原有的站点操作，控制态下全部禁用，退出控制后恢复；
   * - A 不再因快速添加让位（快速添加已改为 P）。
   */
  void applyEditorShortcutOverrides();
  /** @brief 点击顶栏「保存」：保存与保存后的点云图提示都由 save() 完成。 */
  void saveFromToolbar();
  /**
   * @brief 点击 Ctrl+Shift+S / 另存为：车体模式选新车体目录，本机模式选本机目录。
   *
   * 保存成功后同样先发布状态再提示另存编辑点云图（含异步写回车体的分支）。
   */
  void saveAsFromToolbar();
  /** @brief 地图打开/关闭后同步保存按钮与「切换车体/本机文件」action 的状态。 */
  void updateSaveActionState();
  /** @brief 在画布宿主里建左上角连接状态角标（绝对定位、鼠标穿透、置顶）。 */
  void buildCanvasConnectionBadge();
  /**
   * @brief 按 vehicleLinked_ 刷新角标：未连接红色图标 + 「未连接车体 · 当前本机文件」；
   *        已连接绿色图标 + 「已连接 host:port」（端点未知时只写「已连接车体」）。
   */
  void updateVehicleConnectionBadge();
  /** @brief 角标文案（未连接补当前来源，已连接补端点）；字号由 display.canvas_hint_font_size 定。 */
  QString connectionBadgeText() const;
  /** @brief 顶栏「搜索」：调用工具 openSearchDialog()（只列当前楼层站点）。 */
  void buildSearchAction();
  /** @brief 站点路线组「标尺测距」：按下进测距态、抬起结束（状态由工具回传）。 */
  void buildMeasureAction();
  /** @brief 按工具状态同步「标尺测距」勾选；blocked=true 时不触发 toggled 回调。 */
  void updateMeasureAction(bool measuring);
  /** @brief 地图组「导出点云」「导出地图」「pcd转png」三个独立入口。 */
  void buildExportAction();
  /**
   * @brief 选本机 PCD 和 PNG 保存位置/名称，在后台按现有出图算法转换并写盘。
   *
   * 转换只读源文件并写目标 PNG，不改当前画布/地图/相机。世界坐标写进 PNG，
   * 供「导入点云」重新定位；不生成同名 JSON。
   */
  void convertPcdToPng();
  /** @brief pcd转png 在后台读取/写盘结束后的成功或失败收尾。 */
  void finishPcdToPngConversion(bool ok, const QString& error);
  /** @brief 结束 pcd转png 任务并恢复按钮。 */
  void resetPcdToPngJob();
  /**
   * @brief 按点击时锁定的画布范围导出点云 PNG（站点/路线/标签/点云）。
   *
   * 俯视正交（含平面旋转）以 1 m = 80 输出像素重绘并裁到记录范围，输出尺寸
   * 不随屏幕缩放/DPI 变；透视无统一米制比例，沿用当前投影和旧清晰度规则。
   * 范围在文件对话框前捕获，渲染由 ViewportImageExportJob 分片完成，PNG 在
   * 后台线程原子写盘。用户取消保存不算失败。
   */
  void exportCanvasImage();
  /** @brief 结束测距并复位按钮（切组/页面隐藏时调用，避免后台继续吃鼠标）。 */
  void endMeasure();
  /** @brief 站点路线组「区域站点」：点击直接打开区域站点窗口。 */
  void buildZoneHighlightAction();
  /**
   * @brief 当前实际应闪烁的站点 ID。
   *
   * 区域站点窗口可见且选中了区域时为该区域全部站点（按节点去重）；窗口隐藏
   * 或未选择区域时为空。
   */
  QStringList effectiveZoneHighlightNodeIds() const;
  /** @brief 打开/前置区域站点窗口，并载入当前楼层的全部区域站点。 */
  void openZoneStationDialog();
  /** @brief 把编辑器里当前楼层的区域站点同步到列表窗口（窗口可见时刷新高亮）。 */
  void reloadZoneStationDialog();
  /** @brief 接收列表窗口的点击选中切片：启停定时器并刷新 Highlight 层。 */
  void applyZoneHighlightSelection(bool enabled, const QStringList& stationIds);
  /** @brief 按当前楼层和有效站点集合重画 Highlight 层（空集合时清层）。 */
  void refreshZoneHighlight();
  /** @brief 按“存在有效站点 ∧ 页面可见”启停闪烁定时器。 */
  void updateZoneFlashTimer();
  /** @brief `save()` 的实际实现（只保存地图；外层负责重入保护与点云图提示）。 */
  bool saveInternal(QString* error);
  /**
   * @brief 保存失败时弹一次「保存失败」消息窗（需求 14）。
   *
   * 只在 UI 入口（顶栏保存/另存为）调用：进行中提示（“正在…请稍候”）、
   * 用户取消、未连接车体的既有提示都不算失败，不弹窗。
   */
  void reportSaveFailure(const QString& error);
  /** @brief 保存成功后的状态文本（车体目标 / 本机目录）。 */
  QString saveSuccessStatusText() const;
  /**
   * @brief 保存成功后先发布状态，再提示另存当前楼层编辑过的点云图。
   *
   * 所有保存入口（保存、另存为、切换车体/本机文件）在确认地图已落盘/已写回
   * 车体后调用；有 PNG 结果时把“已另存/已跳过/失败”拼到 baseStatus 后面。
   * 弹窗前 baseStatus 已通过 statusMessage 发出，用户先看到地图保存结果。
   */
  void finishSaveSuccessAndPromptImage(const QString& baseStatus);
  /**
   * @brief 保存成功后，把当前楼层已编辑的点云 PNG 另存到用户选择路径。
   *
   * 同时写同名 pcd2grid metadata JSON（世界矩形/分辨率），便于再次按 PNG+JSON 导入。
   * 没有当前楼层编辑图层时不弹窗、detail 为空，并写一条其他楼层编辑图层的
   * 诊断日志；用户取消或写盘失败只写 detail，不影响已经完成的地图保存。
   */
  bool saveEditedPointCloudImage(QString* detail);
  /**
   * @brief 当前楼层没有可提示图层时，检查其他楼层是否有 userModified 点图。
   *
   * 只写操作日志（不弹窗、不改状态），用于解释“保存后为什么没提示另存”。
   */
  void logEditedPointCloudImageOnOtherFloors();
  /** @brief 只写本机（不触发车体回传），供保存/另存为共用。 */
  bool writeLocalSession(QString* error);
  /** @brief 另存为的实际实现（外层负责 saving_ 重入保护）。 */
  bool saveAsInternal(QString* error);
  /** @brief 默认「保存地图压缩包」目标：上次目录 + `map<yyyyMMdd_HHmmss>.zip`。 */
  MapArchiveSaveRequest defaultSaveRequest() const;
  /** @brief 默认「导入地图」目标：上次位置 + 上次的压缩包偏好。 */
  MapImportRequest defaultMapImportRequest() const;
  /**
   * @brief 选择保存目标（本机路径或车体目录+文件名）；返回 false = 未选好。
   *
   * @param cancelled 非空时回填“是否为用户主动取消”：true = 用户点了取消（页面
   *        只提示「已取消保存」）；false = 已给出具体原因（未连接车体等），
   *        调用方不要再用笼统的取消文案覆盖它。
   */
  bool chooseSaveTarget(MapArchiveSaveRequest* request, bool* cancelled = nullptr);
  /** @brief 选择导入地图目标（位置 + 目录/压缩包 + 路径）；返回 false = 取消。 */
  bool chooseMapImportTarget(MapImportRequest* request);
  /** @brief 问「车体文件 / 本机文件 / 取消」；返回 false = 取消。 */
  bool chooseFileLocation(FileScope defaultScope, FileScope* chosen, const QString& title);
  /** @brief 本机地图导入形式「压缩包 / 目录 / 取消」；返回 false = 取消。 */
  bool chooseLocalMapFormat(bool* archive);
  /** @brief 未连接车体时的统一处理：发提示信号 + 状态栏提示。 */
  void reportVehicleRequired(const QString& action);
  /** @brief 车体文件服务是否可用；不可用时按未连接处理并返回 false。 */
  bool vehicleFileServiceReady(const QString& action);
  /**
   * @brief zip 的固定解压目录：`<cache>/map-imports/<sha256(zip) 前 16 位>`。
   *
   * 旧目录被占用无法清理时，本次导入会改用同级的 `<hash>-<uuid>` 独占目录
   * （见 loadMapFromArchiveBytes），不动仍被其他进程打开的旧文件。
   */
  static QString mapImportDirectoryFor(const QByteArray& zipBytes);
  /** @brief 把 zip 字节解压并载入编辑器（本机/车体共用）。 */
  bool loadMapFromArchiveBytes(const QByteArray& bytes, bool remote, const QString& displayPath,
                               QString* error);
  /** @brief 车体写失败的兜底：把 zip 暂存到 `<cache>/pending-zips/`，返回文件路径。 */
  QString stashPendingZip(const QString& name, const QByteArray& bytes,
                          QString* error = nullptr) const;
  /** @brief 压缩包基名（去掉路径与 .zip 后缀）；空时回退 map。 */
  static QString archiveBaseName(const QString& nameOrPath);
  /** @brief 确保文件名带 .zip 后缀。 */
  static QString withZipSuffix(const QString& name);
  /** @brief 点击「切换车体文件 / 切换本机文件」。 */
  void onSwitchFileScopeTriggered();
  /** @brief 选择车体目录并把当前地图写过去（保留内容，之后保存写车体）。 */
  void switchToVehicleFile();
  /** @brief 选择本机目录并另存当前地图（保留内容，之后保存写本机）。 */
  void switchToLocalFile();
  /**
   * @brief 只改来源状态与保存目标，不动已导入点云。
   *
   * 点云是独立显示层：切换车体/本机文件、导入/打开地图都不清空它；
   * 只有重新导入点云会替换，「点云来源→隐藏」只关闭显示。
   */
  void applyFileScope(FileScope scope);
  /** @brief 是否存在可保存的文档（有目录或有图元）。 */
  bool hasDocument() const;
  /** @brief 选择车体目标目录；forMapImport=true 时用 ImportMap 用途。 */
  bool chooseVehicleDirectory(QString* directory, bool forMapImport = false);
  /** @brief 选择本机目录；返回 false 表示取消。 */
  bool chooseLocalDirectory(QString* directory);
  /** @brief 选择本机文件（点云）；返回 false 表示取消。 */
  bool chooseLocalFile(QString* path);
  /** @brief 选择车体点云文件；返回 false 表示取消。 */
  bool chooseVehicleFile(QString* path);
  /** @brief 只加载目录到编辑器，不改文件来源/保存目标。 */
  bool loadDirectoryIntoEditor(const QString& directory, QString* error);
  /** @brief 把车体文件读到应用缓存（内容哈希命名）；返回本地路径。 */
  QString cacheVehicleFileContent(const QString& remotePath, const QByteArray& content,
                                  QString* error);
  /** @brief 按当前来源打开地图（侧栏「导入地图」/Ctrl+O）。 */
  void openMapByScope();
  /** @brief 按当前来源导入点云（侧栏「导入点云」）。 */
  void importPointCloudByScope();
  /**
   * @brief 一次导入对应的 `map_transforms.yaml` 命中结果。
   *
   * `transform` 只作用于画布显示的副本（绕原点旋转 + 平移），原始 PCD 不改；
   * 配置里的 `floor` 优先于导入时的当前楼层。
   */
  struct PointCloudTransformHint
  {
    bool matched{false};  ///< 配置里找到了同名 `from`（即使偏移为 0）
    bool hasTransform{false};
    ant_ui::view::PointCloudDisplayTransform transform;
    bool hasFloor{false};
    int floor{0};
    QString source;  ///< 配置来源（本机路径 / 车体路径），用于状态栏与操作日志
    /** 配置存在但该条目不可用时的原因（文件级提示，不阻止按原始坐标导入）。 */
    QString warning;
  };
  /** @brief 扫描目录、读一次 yaml、按 floor 登记来源；返回登记层数（-1=目录不存在）。 */
  int registerPointCloudDirectorySources(const QString& directory, QStringList* skippedFiles);

  /** @brief 加载/切到某楼层的目录点云（已加载则只更新 LRU）。 */
  void loadPointCloudDirectoryFloor(int floor);
  /** @brief 超出 pointcloud_batch_cache_floors 时淘汰最久未用楼层（点云+栅格图+token）。 */
  void enforcePointCloudDirectoryCache();
  /** @brief 记录楼层使用顺序（末尾 = 最近使用）。 */
  void touchPointCloudDirectoryFloor(int floor);
  /**
   * @brief 目录点云的单层来源（path + 楼层 + 显示变换）。
   *
   * 只存变换字段（而不是整个 PointCloudTransformHint），加载时再组装成 hint：
   * 批量导入时 yaml 已经解析过，没必要每个楼层再读一次盘。
   */
  struct PointCloudDirectorySource
  {
    QString path;
    int floor{0};
    ant_ui::view::PointCloudDisplayTransform transform;
    bool hasTransform{false};
    QString transformSource;
  };
  /** @brief 由目录来源组装 PointCloudTransformHint（声明必须在结构体之后：按值返回）。 */
  PointCloudTransformHint directoryHint(const PointCloudDirectorySource& source) const;
  QHash<int, PointCloudDirectorySource> pointCloudDirectorySources_;
  QSet<int> pointCloudDirectoryLoaded_;
  QList<int> pointCloudDirectoryLru_;
  /** 正在异步加载的楼层；-1 = 空闲（单 worker 串行）。 */
  int pointCloudDirectoryLoadFloor_{-1};
  QString pointCloudDirectoryPath_;
  /**
   * @brief 读取/解析 `map_transforms.yaml` 并取出与文件名匹配的一条。
   *
   * @param yamlBytes 配置内容；空 = 没有配置文件，返回 nullopt。
   * @param fileName  点云文件名（PCD/PLY），按不含扩展名的名字匹配 `from`。
   */
  std::optional<PointCloudTransformHint> resolvePointCloudTransformHint(
      const QByteArray& yamlBytes, const QString& yamlSource, const QString& fileName) const;

  /**
   * @brief 从车体路径异步读取点云、写缓存并导入。
   *
   * @param selectImportedSource true = 用户手动导入，成功后把点云来源切到「导入」；
   *        false = 连接车体后的自动加载，保持来源「自动」（Auto 会显示导入数据）。
   * @param callback 在 GUI 线程触发一次；为空表示不需要完成通知。
   * @param includeSiblings true = 车体手动导入时同时读取同目录其它 PCD/PLY 中 yaml 带
   *        `floor` 的条目；车体浏览器仍为单文件选择，自动加载保持 false。本机多选
   *        入口不扫描同目录，只导入用户选中的文件。
   */
  void importVehiclePointCloud(const QString& remotePath, bool selectImportedSource = true,
                               std::function<void(bool ok, const QString& error)> callback = {},
                               bool includeSiblings = false);
  /**
   * @brief 从车体导入 PNG+JSON 点云图。
   *
   * remotePath 可以是 PNG（自动找同目录同名 JSON）或 JSON（按 image 字段找 PNG）。
   * 读 PNG/JSON 都是异步的，成功后写应用缓存并调用 importPngPointCloudData()。
   */
  void importVehiclePngPointCloud(
      const QString& remotePath, bool selectImportedSource,
      std::function<void(bool ok, const QString& error)> callback);
  /** @brief 从车体读取点云偏移配置（每次导入都读；找不到时回调空内容）。 */
  void readVehiclePointCloudTransformYaml(
      const QString& remotePcdPath,
      std::function<void(const QByteArray& yaml, const QString& source)> callback);
  /** @brief 自动加载点云阶段（解析目录、取第一个 PCD 并导入）。 */
  void autoLoadVehiclePointCloudPhase(quint64 token);
  /**
   * @brief 自动加载地图的第二阶段：候选目录里只有 .zip 时取按名称排序的第一个。
   *
   * 车体统一布局下 `MAPS/load` 可能只放了一个地图压缩包（新的保存模型只写
   * 单个 zip）；六文件目录找不到时用这里兜底，成功/失败都继续点云阶段。
   */
  void autoLoadVehicleMapArchive(quint64 token);
  /** @brief 收尾自动加载：复位状态并汇总状态栏/操作日志。 */
  void finishAutoLoadVehicleFiles(quint64 token);
  /** @brief 自动加载结果写入工具操作日志：成功按 MAP_LOAD，失败按 OTHER。 */
  void logVehicleAssetLoad(const QString& description, const QString& details, bool failure);
  /** @brief 写一条感知配置模板读取结果日志（内容不变时去重）。 */
  void logPerceptionProfileResult(const QString& details, bool failure);
  /** @brief 点云导入内部实现：手动导入/自动加载共用，selectImportedSource 区分来源处理。 */
  bool importPointCloudFileInternal(
      const QString& localPath, QString* error, bool selectImportedSource,
      const std::optional<PointCloudTransformHint>& hint = std::nullopt);
  /**
   * @brief 导入 PNG+JSON 点云图（本机）。
   *
   * pngPath/jsonPath 可只给一个：只给 PNG 时自动读同目录同名 JSON，只给 JSON 时
   * 按 `image` 字段找 PNG；两者都给时必须是同名配对。PNG 无同名 JSON 时允许
   * 使用 PNG 内嵌的 `ant_ui.world_rect_m` 元数据。
   */
  bool importPngPointCloudFiles(const QString& pngPath, const QString& jsonPath,
                                bool selectImportedSource, QString* error = nullptr);
  /** @brief 把已解析的 PNG 点图应用到当前楼层（解析失败不清理旧内容）。 */
  bool importPngPointCloudData(const QString& localPngPath, const QByteArray& jsonBytes,
                               const QString& jsonSource, bool selectImportedSource,
                               QString* error = nullptr,
                               const QString& sourcePngName = QString(),
                               int targetFloor = -1);
  void importPointCloudFileAsyncInternal(
      const QString& localPath,
      std::function<void(bool ok, const QString& error)> callback, bool selectImportedSource,
      const std::optional<PointCloudTransformHint>& hint = std::nullopt);
  /** @brief 异步读取目标车体目录六个地图文件的 SHA-256（不存在记空）。 */
  void readRemoteMapSnapshot(
      const QString& remoteDir,
      std::function<void(bool ok, const QHash<QString, QByteArray>& hashes,
                         const QString& error)> callback);
  /** @brief 目标目录已有不同地图时确认是否覆盖。 */
  bool confirmVehicleTargetOverwrite(const QString& remoteDir,
                                     const QHash<QString, QByteArray>& hashes);
  /** @brief 提交一个新的车体保存目标（目标 + 快照 + 上传源/队列目录）。 */
  void commitVehicleTarget(const QString& remoteDir,
                           const QHash<QString, QByteArray>& hashes);
  /** @brief 解除当前车体保存目标；flush=true 时同步补传旧目标。不改变 FileScope。 */
  void leaveVehicleSaveTarget(bool flush);
  /** @brief 同步把有变化的文件写回当前车体目标并落盘；失败写待回传队列。 */
  bool flushVehicleSaveTarget(QString* error = nullptr);
  /** @brief 用页面快捷键接管工具的 Ctrl+S / Ctrl+Shift+S（每次 activateSession 后重压）。 */
  void applySaveShortcutOverrides();
  /** @brief 收集工具自带的 Save/SaveAs 快捷键并禁用。 */
  void collectToolSaveShortcuts();
  /** @brief 当前上传字节来源目录。 */
  QString uploadSourceDirectory() const;
  /** @brief 本机挂接目标的待回传队列目录（放在应用缓存，不污染地图目录）。 */
  QString queueDirectoryForTarget(const QString& remoteDir) const;
  /** @brief 状态栏/提示用的车体目标显示文本。 */
  QString displayVehicleTarget() const;
  /** @brief 打开工具原生的「声光配置」对话框（模态，贴页面中央）。 */
  void openVehicleConfig();
  void buildHeader();
  void buildBody();
  /** @brief 左侧分组栏的壳（固定宽度 + 四个空页），动作在 createEditor 后填入。 */
  void buildSidebar();
  /** @brief 用已接管的 action 填充四个分组页，隐藏「点云来源」按钮并激活默认分组。 */
  void populateSidebar(forklift_nav::EditorLayoutManager* layoutManager);
  /** @brief 切换左侧栏当前分组页。 */
  void activateToolGroup(int index);
  /** @brief 生成一个图标在上、文字在下的侧栏动作按钮（sidebar 宽度可变）。 */
  QToolButton* makeSidebarButton(QAction* action, QWidget* page);
  /** @brief 顶栏「定位车体」：已连接时有车体位姿优先车体，否则按当前楼层地图取景。 */
  void buildFitViewAction();
  /** @brief 按车体链路刷新「定位车体」tooltip（未连接时说明点击只弹连接提示）。 */
  void updateFitViewActionHint();
  /** @brief 地图组「橡皮擦」：可勾选 action + 小/中/大笔刷菜单 + 撤销/退出。 */
  void buildEraseAction();
  /** @brief 当前楼层是否有一张可见、可擦的透明点图。 */
  bool canErasePointImage() const;
  /** @brief 根据当前楼层图/来源模式刷新橡皮擦 action、撤销菜单和快捷键。 */
  void updateEraserActionState();
  /** @brief 刷新「撤销上一笔」菜单/快捷键的可用性。 */
  void updateEraserUndoState();
  /** @brief 进入/退出橡皮擦模式；退出前提交当前笔画。 */
  void setEraserActive(bool active);
  /** @brief 鼠标按下：开始一笔；返回是否命中图。 */
  bool beginEraserStroke(const QPoint& screenPos);
  /** @brief 鼠标松开/切页：提交当前笔画并写状态。 */
  void finishEraserStroke();
  /** @brief Ctrl+Z：撤销当前楼层最近一笔橡皮擦。 */
  void undoEraserStroke();
  /** @brief 按当前笔刷半径生成圆环光标并设置到画布。 */
  void applyEraserCursor();
  /** @brief 恢复进入橡皮擦前保存的画布光标。 */
  void restoreEraserCursor();
  /**
   * @brief 地图组「点云对齐…」：把导入点云的显示坐标平移到本层站点区域，
   *        并可手动平移/旋转微调；只改内存显示，不写 PCD/地图 JSON。
   */
  void buildPointCloudAlignAction();
  /** @brief 打开「点云对齐」对画框（实时预览；取消恢复打开时的变换）。 */
  void openPointCloudAlignDialog();
  /**
   * @brief 统一取景入口：已连接且有有效车体位姿时以车体位置为中心，否则按当前楼层站点包围盒。
   *        手动触发（announce=true）但未连接车体时不改相机，只发连接提示；自动取景不受影响。
   *
   * @param announce true = 手动「适应视图」，结果写状态栏；
   *        false = 打开地图/切楼层/首次显示后的自动取景，静默执行。
   */
  void fitViewToTarget(bool announce);
  /** @brief 以车体位置为中心取景（约 16 m 取景框）；无位姿/画布不可用时返回 false。 */
  bool fitToVehiclePose();
  /**
   * @brief 只更新页面/画布上的**显示位姿**，不写进程内 `/current_pose`。
   *
   * 启动时按 `ndt_init_pose.yaml` 摆放车体走这里。`/current_pose` 只能由真实
   * 协议帧（或手工「初始化位置」保存）写入，否则调试台、独立工具的位姿弹窗、
   * “在车辆当前位置添加站点”都会读到偏差的坐标。`setVehiclePoseFull()` =
   * 本方法 + 发布 `/current_pose`。
   */
  void applyVehicleDisplayPose(double x, double y, double z, double qx, double qy, double qz,
                               double qw);
  /** @brief 当前编辑楼层（无楼层控件时 0）。 */
  int currentFloor() const;
  void createEditor();
  /** @brief 顶栏「操作日志」：位于「保存」左侧，打开非模态日志窗口。 */
  void buildLogAction();
  /** @brief 显示/抬起已创建的日志窗口（日志控件只创建一次）。 */
  void showOperationLog();
  /** @brief 把工具的日志控件从画布浮层取出，放进单例非模态日志窗口。 */
  void embedOperationLog(forklift_nav::EditorLayoutManager* layoutManager);
  /** @brief 从顶栏「保存」右侧打开车体 PNG 图标调整面板。 */
  void buildVehicleIconAdjustAction();
  /** @brief 显示/隐藏图标调整面板；面板内按钮通过信号回调到页面。 */
  void toggleVehicleIconAdjust();
  void rotateVehicleImage(double deltaDegrees);
  void moveVehicleImage(double forwardMeters, double leftMeters);
  void resetVehicleImageAdjust();
  void applyVehicleImageAdjust();
  /** @brief 配置组「车体实时信息」action（位于「初始化位置」之后）。 */
  void buildVehicleInfoAction();
  /** @brief 打开声光控制实时状态弹窗；每次打开都异步重读车体配置。 */
  void openVehicleRealtimeInfo();
  /** @brief 开始/重试读取车体声光输出 YAML（不阻塞界面，失败不回退本机）。 */
  void startVehicleSignalCatalogLoad();
  /** @brief 当前声光状态快照（含连接新鲜度与配置装载中标记）。 */
  forklift_nav::VehicleErrorState vehicleRealtimeState(bool* loadingConfig = nullptr) const;
  bool vehicleActiveCodeFresh() const;
  void wireCanvasChrome();
  /** @brief 角标显示当前画布状态：m / m·角度 / m·3D，并同步提示文字。 */
  void updateRulerCorner();
  void refreshProperties();
  /**
   * @brief 导入某层点云后与本层地图坐标系的一致性提示。
   *
   * 空字符串 = 同帧、未打开地图或本层没有站点（无法判定，不打扰）。
   * 非空 = 需要提示的完整一句话（含相距米数与更像哪一层）。
   */
  QString pointCloudImportFrameWarning(int floor) const;
  /**
   * @brief 重新计算并刷新属性页「点云坐标系」分区。
   *
   * @param writeLog true = 判定变化/首次出现警告时写一条工具操作日志；
   *        false = 只刷新面板（加载地图、文档变化等静默路径）。
   */
  void refreshPointCloudFrameStatus(bool writeLog);
  /**
   * @brief 当前显示的点云是否与本层地图同帧。
   *
   * 无地图 / 本层没有站点 / 没有点云时返回 true：自动取景保持旧行为，
   * 只有"明确测出跨坐标系"时才不让远处的点云参与并集取景。
   */
  bool displayedPointCloudSameFrame() const;
  /** @brief 把一条坐标系/对齐判定写进工具操作日志（描述默认「点云坐标系」）。 */
  void logPointCloudFrame(const QString& details,
                          const QString& description = QStringLiteral("点云坐标系"));
  void installMarkerRouting();
  void applyPointCloudMode();
  void uploadChangedFilesAsync();
  bool applyVehicleMapFiles(view::RemoteVehicleFs* fs, const QString& remoteDir,
                            const QHash<QString, QByteArray>& files, QString* error);
  /** @brief 委托工具按当前楼层站点包围盒取景（无车体位姿时的回退路径）。 */
  void fitToMap();
  /**
   * @brief 切楼层后的自动取景：地图 ∪ 当前楼层点云。
   *
   * 工具的 `fitCanvasToCurrentFloor()` 只读地图站点，点云容易被框到画面外，
   * 看起来就像"切楼层后只剩一个图层"。这里在工具取景之后追加一次：
   *   - 该楼层没有可见点云 → 不动相机（工具的取景就是结果）；
   *   - 点云已在可视区内 → 不动相机（避免每次切楼层都轻微抖动）；
   *   - 否则把两者包围盒并起来重新取景；该层没有站点时只按点云取景。
   * 只影响**自动**取景；「适应视图」动作仍以地图为准。
   */
  void fitCurrentFloorWithPointCloud();
  /**
   * @brief 把已解析点云应用到画布并刷新来源/状态。
   *
   * @param floor 归属楼层。异步导入要在**发起时**取当前楼层再传进来，
   *              否则加载期间切了楼层会把点云记到错误的楼层。
   * @param selectImportedSource true = 手动导入，把来源切到「导入」；
   *        false = 自动加载，保持用户当前的来源选择（默认「自动」）。
   * @param hint `map_transforms.yaml` 命中的显示偏移与归属楼层；无命中时原样显示。
   */
  bool applyPointCloudLoad(const ant_ui::view::PointCloudLoadResult& loaded,
                           const QString& displayName, int floor, QString* error,
                           bool selectImportedSource = true,
                           const PointCloudTransformHint* hint = nullptr);
  /**
   * @brief 为指定楼层排队生成画布栅格图（点云 → 俯视障碍图）。
   *
   * 不写任何文件；同一时间只跑一个后台 worker，按楼层去重、按 token 丢弃过期结果。
   * @param floor        点云所属楼层（kAllFloors 表示全部楼层）。
   * @param announce     true = 手动导入，状态栏提示生成中/成功/失败；
   *                     false = 自动加载/显示变换重建，只写操作日志。
   * @param sourceLabel  图层来源说明（文件名/“导入点云”），写入图层供后续另存使用。
   * @return 是否已开始或入队（调用方据此在导入状态后追加“正在生成点云图”）。
   */
  bool schedulePointCloudImage(int floor, bool announce, const QString& sourceLabel);
  /** @brief 取点云快照并启动一个后台转换 worker（调用方保证当前没有 worker）。 */
  void startPointCloudImageWorker(int floor);
  /** @brief worker 完成：token 有效则把图片装进画布，并继续队列。 */
  void finishPointCloudImageWorker(bool ok, const QString& error);
  /** @brief 队列里取下一个楼层继续生成（跳过已失效的 token）。 */
  void queueNextPointCloudImage();
  /** @brief 点云显示变换变化：防抖后重生成（有用户编辑图层时跳过）。 */
  void handlePointCloudTransformChanged(int floor);
  /** @brief 把车体侧文件写入结果追加到「属性」页底部的工具操作日志。 */
  void logVehicleSave(const QString& description, const QString& details, bool failure = false);
  void snapshotRemoteFiles();
  ant_ui::view::IMapView* mapView() const;
  /** @brief 当前工具编辑器（页面构造后非空；用于推送感知配置模板等宿主状态）。 */
  forklift_nav::JsonEditorWidget* editorWidget() const;
  void status(const QString& text);
  /** @brief 连接阶段的瞬态状态：只发 statusBarMessage 供日志与测试，不创建弹窗/消息条。 */
  void statusTransient(const QString& text);

  QWidget* header_{nullptr};
  /** 页面最顶部的工具菜单栏：横贯整页，位于画布与左侧动作栏之上。 */
  QWidget* toolMenuBar_{nullptr};
  /** 菜单栏内的分组工具栏：只承载四个分组入口，组内动作在左侧栏。 */
  QToolBar* groupToolBar_{nullptr};
  /** 顶部分组入口（互斥勾选，默认站点路线）。 */
  QAction* toolGroupStationRouteAction_{nullptr};
  QAction* toolGroupMapAction_{nullptr};
  QAction* toolGroupViewAction_{nullptr};
  QAction* toolGroupConfigAction_{nullptr};
  /** 左侧分组动作栏：默认固定宽度 80px，可由 display.sidebar_width 在配置文件中调整；不提供拖动调宽。 */
  QWidget* sidebar_{nullptr};
  QStackedWidget* sidebarStack_{nullptr};
  /** 顶栏分组入口 / 侧栏动作按钮的图标边长（px）：display.toolbar_icon_size / icon_size。 */
  int toolbarIconSize_{44};
  int sidebarIconSize_{36};
  /** 部署工具栏尺寸：0 表示按内容自动。 */
  int toolbarHeight_{0};
  int toolbarTextSize_{12};
  int tooltipFontSize_{0};
  int sidebarWidth_{80};
  int sidebarTextSize_{12};
  int propertyTabHeight_{0};
  int propertyTabMinWidth_{0};
  int propertyTabTextSize_{12};
  int propertyPanelWidth_{420};
  /** 顶栏「定位车体」（原「适应视图」）：未连接只提示连接；已连接时优先车体，忽略点云。 */
  QAction* fitViewAction_{nullptr};
  /** 顶栏「搜索」：位于「定位车体」与「保存」之间，只搜当前楼层站点。 */
  QAction* searchAction_{nullptr};
  /** 站点路线组「标尺测距」：checkable，默认未选中；真正状态由工具 isMeasuring() 决定。 */
  QAction* measureAction_{nullptr};
  /** 站点路线组「区域站点」：点击直接打开区域站点窗口。 */
  QAction* zoneHighlightAction_{nullptr};
  /** 区域站点列表窗口（页面自建、单实例、非模态；关闭只隐藏）。 */
  QPointer<ui::ZoneStationDialog> zoneStationDialog_;
  /** 区域站点窗口点击选中的区域站点集合。 */
  bool zoneManagementHighlightEnabled_{false};
  QStringList zoneManagementNodeIds_;
  /** 区域站点闪烁定时器（父对象 = 页面；周期 display.zone_flash_period_ms）。 */
  QTimer* zoneFlashTimer_{nullptr};
  /** 闪烁相位：false = 亮态（zone_highlight_alpha），true = 暗态（亮态的 1/4）。 */
  bool zoneFlashPhase_{false};
  /** 地图组「导出点云」：按锁定的画布范围导出 1 m 标准比例图片；旧栅格入口不再暴露。 */
  QAction* exportCanvasAction_{nullptr};
  /** 正在运行的视野导出任务；仅用于重入保护，任务父对象为本页。 */
  view::ViewportImageExportJob* viewportExportJob_{nullptr};
  /** 地图组「导出地图」：与顶栏「保存」同一槽，仅用于新增入口。 */
  QAction* exportMapAction_{nullptr};
  /** 地图组「pcd转png」：始终可见的纯文件转换入口。 */
  QAction* pcdToPngAction_{nullptr};
  /** pcd转png 自有读取 worker，避免占用业务点云导入的 latest-only worker。 */
  ant_ui::view::PointCloudWorker* pcdToPngLoader_{nullptr};
  /** pcd转png 当前栅格 worker；页面析构时等待收尾。 */
  ant_ui::view::PointCloudGridExportWorker* pcdToPngGridWorker_{nullptr};
  /** 每次转换递增；回调 token 不一致说明任务已结束/被替换。 */
  quint64 pcdToPngJobToken_{0};
  quint64 pcdToPngTokenSeq_{0};
  QString pcdToPngSourcePath_;
  QString pcdToPngOutputPath_;
  QColor pcdToPngBackgroundColor_;
  QColor pcdToPngPointColor_;
  /** 顶栏「操作日志」：紧挨「保存」左侧。 */
  QAction* logAction_{nullptr};
  /** 非模态操作日志窗口；日志控件只创建一次，关闭仅隐藏。 */
  QDialog* logDialog_{nullptr};
  /** 配置组「车体实时信息」：位于「初始化位置」之后。 */
  QAction* vehicleInfoAction_{nullptr};
  /** 顶栏「保存」右侧的车体 PNG 图标调整入口。 */
  QAction* vehicleIconAdjustAction_{nullptr};
  /** 图标调整面板与当前会话内的显示微调值（不写地图/配置）。 */
  ui::VehicleIconAdjustPopup* vehicleIconAdjustPopup_{nullptr};
  view::VehicleImageAdjust vehicleImageAdjust_;
  /** 地图组「点云对齐…」：显示层平移/旋转，不写 PCD。 */
  QAction* alignPointCloudAction_{nullptr};
  /** 站点路线组「对齐站点」：多站点位置对齐（入口在添加曲线路径下方）。 */
  QAction* alignStationsAction_{nullptr};
  /** 点云来源：菜单按钮 action（侧栏按钮已隐藏；菜单项与下拉框选项一致，默认“自动”）。 */
  QAction* pointCloudSourceAction_{nullptr};
  QMenu* pointCloudMenu_{nullptr};
  /** 避障范围显示：checkable action（按下即显示）。 */
  QAction* avoidanceAction_{nullptr};
  /** 车体配置：侧栏 action（原部署主界面按钮的替代入口）。 */
  QAction* vehicleConfigAction_{nullptr};
  /** 初始化位置：配置侧栏 action，位于「车体配置」下方。 */
  QAction* initVehiclePoseAction_{nullptr};
  /** 顶栏保存按钮位于「操作日志」右侧。 */
  QAction* saveMapAction_{nullptr};
  /** 顶栏「保存」左侧：「切换车体文件 / 切换本机文件」action（原配置组侧栏第一项）。 */
  QAction* switchFileScopeAction_{nullptr};
  /** 顶栏「切换文件来源」与「保存」之间：控制车辆 / 失去控制。 */
  QAction* vehicleControlAction_{nullptr};
  /** 当前是否处于点动控制态（由 MainWindow 通过 setVehicleControlActive 回写）。 */
  bool vehicleControlActive_{false};
  /** 「控制」页设置编辑态：控制器已暂停发送，页内输入框解锁；控制态保持。 */
  bool teleopSettingsEditing_{false};
  /** 最近一次控制态变化的原因（tooltip 用）。 */
  QString vehicleControlReason_;
  /** 视图侧栏「快速添加站点」开关：勾选后 P 在车体位置添加站点。 */
  QAction* quickAddStationAction_{nullptr};
  /** 进入控制车辆前的快速添加站点状态；退出控制时恢复。 */
  bool quickAddBeforeControl_{false};
  /** 自动切换快速添加站点时抑制普通状态消息，避免进控制/退出时多弹一条。 */
  bool quickAddStatusSuppressed_{false};
  /** 开关控制的 P 快捷键；parent 是画布，关闭时禁用。 */
  QShortcut* quickAddStationShortcut_{nullptr};
  /** 地图组「橡皮擦」主 action（checkable；菜单按钮主区切换、箭头选笔刷）。 */
  QAction* erasePointsAction_{nullptr};
  /** 橡皮擦菜单中的撤销/退出项；笔刷三档由 QActionGroup 管理。 */
  QAction* eraserUndoAction_{nullptr};
  QAction* eraserExitAction_{nullptr};
  QShortcut* eraserUndoShortcut_{nullptr};
  QShortcut* eraserCancelShortcut_{nullptr};
  /** 橡皮擦激活时暂时让位的工具 Undo / Escape 快捷键。 */
  QList<QShortcut*> toolUndoShortcuts_;
  QList<QShortcut*> toolCancelShortcuts_;
  RasterEraser* rasterEraser_{nullptr};
  bool eraserActive_{false};
  bool eraserEnding_{false};
  int eraserRadiusPx_{12};
  QCursor previousCanvasCursor_;
  bool canvasCursorSaved_{false};
  /**
   * 工具原本绑定 W/A/S/D 的站点快捷键（抬升/下降/逆时针/顺时针）。
   * 点动控制态下统一禁用，避免与 WASD 驾驶冲突。
   */
  QList<QShortcut*> toolMotionShortcuts_;
  /** 保存重入保护（顶栏按钮 / 宿主直接调用）。 */
  bool saving_{false};
  /** 主窗口注入的点云解析 worker；不接管所有权。 */
  ant_ui::view::PointCloudWorker* pointCloudWorker_{nullptr};
  /** 正在运行的栅格图生成 worker；页面析构时 wait + delete。 */
  ant_ui::view::PointCloudGridExportWorker* pointCloudImageWorker_{nullptr};
  int pointCloudImageWorkerFloor_{0};
  bool pointCloudImageWorkerAnnounce_{true};
  QString pointCloudImageWorkerSource_;
  quint64 pointCloudImageWorkerToken_{0};
  /** 每楼层最后一次请求 token：结果回来时 token 变了就丢弃。 */
  QHash<int, quint64> pointCloudImageTokens_;
  quint64 pointCloudImageTokenSeq_{0};
  /** 等待生成的楼层队列（去重、串行）与其提示/来源参数。 */
  QList<int> pointCloudImageQueue_;
  QHash<int, bool> pointCloudImageAnnounceByFloor_;
  QHash<int, QString> pointCloudImageSourceByFloor_;
  /** 点云显示变换变化后的防抖定时器（隐藏的对齐预览可能高频触发）。 */
  QTimer* pointCloudImageTransformTimer_{nullptr};
  int pointCloudImageTransformFloor_{0};
  /** 「点云对齐」对画框（非模态，WA_DeleteOnClose；关闭后自动置空）。 */
  QPointer<QWidget> pointCloudAlignDialog_;
  /** 「初始化位置」对话框重入保护（模态期间不重复打开）。 */
  bool initPoseDialogOpen_{false};
  /** 最近一次车辆位姿，供「初始化位置」对话框预填。 */
  double vehiclePoseX_{0.0};
  double vehiclePoseY_{0.0};
  double vehiclePoseZ_{0.0};
  double vehiclePoseYaw_{0.0};
  double vehiclePoseQx_{0.0};
  double vehiclePoseQy_{0.0};
  double vehiclePoseQz_{0.0};
  double vehiclePoseQw_{1.0};
  /** 是否收到过有效车体位姿（含手工初始化）。 */
  bool vehiclePoseValid_{false};
  /** 当前位姿是否来自 ndt_init_pose.yaml（实时/手工位姿到达后清掉）。 */
  bool vehiclePoseFromInitPose_{false};
  /** 冷启动位姿初始化：本机/车体来源各只尝试一次（车体在重连后可重试）。 */
  bool initPoseLocalAttempted_{false};
  bool initPoseVehicleAttempted_{false};
  /** 正在异步读取 ndt_init_pose.yaml；断线/重连时用 token 作废在途回调。 */
  bool initPoseLoadInFlight_{false};
  quint64 initPoseLoadToken_{0};
  /** 网关 pong 上报的 fs_root；空 = 旧网关未上报。 */
  QString vehicleFsRoot_;
  /** 网关上报的车体配置路径；空 = 未上报，按车体统一布局 `~/work/...` 读取。 */
  QString vehicleSignalOutputs_;
  QString vehicleSignalConstraints_;
  /** 最近一帧 /signal_controller/active_code 与接收时刻（每帧心跳都刷新）。 */
  QString vehicleActiveCode_;
  QDateTime vehicleActiveCodeReceivedAt_;
  QElapsedTimer vehicleActiveCodeAge_;
  bool vehicleActiveCodeReceived_{false};
  /** active_code_timeout_ms（毫秒，默认 2000）；只在构造时从统一配置读取。 */
  qint64 vehicleActiveCodeTimeoutMs_{2000};
  /** 实时信息弹窗异步读取的声光输出定义；失败保留 configError。 */
  forklift_nav::VehicleErrorCatalog vehicleSignalCatalog_;
  bool vehicleSignalConfigLoading_{false};
  QString vehicleSignalConfigDisplayPath_;
  /** 断线/重连或配置路径变化时递增，作废在途读取。 */
  quint64 vehicleSignalConfigToken_{0};
  /** 网关 pong 上报的感知配置模板路径（perception_config.path）；空 = 未上报。 */
  QString vehiclePerceptionConfigPath_;
  /** 本链路是否已尝试读取车体感知配置模板（挡 pong 重复触发）。 */
  bool vehiclePerceptionProfileAttempted_{false};
  /** 是否已成功读到车体模板并推给工具；页面显示时据此重读。 */
  bool vehiclePerceptionProfileLoaded_{false};
  /** 正在读取车体感知配置模板。 */
  bool vehiclePerceptionProfileInFlight_{false};
  bool vehiclePerceptionProfileRefreshPending_{false};
  /** 断线/重连时递增，作废在途读取回调。 */
  quint64 vehiclePerceptionProfileToken_{0};
  /** 操作日志去重：成功/失败内容不变时不重复写。 */
  QString vehiclePerceptionProfileLastLog_;
  /** 车体文件系统（不接管所有权）；空 = 未接入，车体模式不可用。 */
  ant_ui::view::RemoteVehicleFs* vehicleFs_{nullptr};
  /** 车体链路是否已连接（仅用于提示：已连接但网关未上报路径）。 */
  bool vehicleLinked_{false};
  /** 正在异步预载车体配置，避免重复点「车体配置」。 */
  bool vehicleConfigLoading_{false};
  /** 连接车体后自动读取默认地图/点云的尝试状态（同一链路只尝试一次）。 */
  bool autoLoadAttempted_{false};
  bool autoLoadInProgress_{false};
  /** 断线/重连时递增，使在途的自动加载回调失效。 */
  quint64 autoLoadToken_{0};
  /** 自动加载各阶段结果，收尾时拼成一条状态栏消息。 */
  QStringList autoLoadNotes_;
  /** 任一资源未找到/加载失败：收尾按“未完成”提示并写 WARN 日志。 */
  bool autoLoadHadFailure_{false};
  QComboBox* pointCloudCombo_{nullptr};
  QCheckBox* avoidanceCheck_{nullptr};
  QWidget* editorHost_{nullptr};
  QWidget* editor_{nullptr};  // forklift_nav::JsonEditorWidget

  QSplitter* bodySplitter_{nullptr};
  /** 右侧标签页宿主：属性（地图统计）/ 站点（选中站点）/ 路线（关联路线）。 */
  QTabWidget* propertyTabs_{nullptr};
  MapPropertyPanel* propertyPanel_{nullptr};
  StationPropertyPanel* stationPanel_{nullptr};
  RoutePropertyPanel* routePanel_{nullptr};
  /** 右侧「控制」页（速度设置/运行数据）；只在控制态加入页签。 */
  TeleopControlPanel* teleopPanel_{nullptr};
  /** 进入控制前的页签下标，退出时恢复；-1 = 当前没有控制页。 */
  int teleopReturnTabIndex_{-1};
  MapRulerWidget* topRuler_{nullptr};
  MapRulerWidget* leftRuler_{nullptr};
  QLabel* rulerCorner_{nullptr};
  /** 缓存画布视图，避免每次光标移动都做 findChild。 */
  ant_ui::view::IMapView* canvasView_{nullptr};
  /** 工具的 JSON v2 工作区：用于实时统计属性栏。不接管所有权。 */
  forklift_nav::jsonv2::JsonMapWorkspace* workspace_{nullptr};

  ant_ui::view::RemoteVehicleFs* remoteFs_{nullptr};  // 不接管所有权
  bool uploadInFlight_{false};
  /** 车体根目录（fs_root 本身）作为地图时 remoteDirectory_ 为空，不能用它判来源。 */
  bool remoteSource_{false};
  /** 当前文件读写目标；保存/上传/打开/点云导入都以它为准。默认车体文件。 */
  FileScope fileScope_{FileScope::Vehicle};
  /** 正在切换文件来源（选目录/写本机副本/读快照）：期间禁止保存与再次切换。 */
  bool switchingFileScope_{false};
  /** 已选车体目标且 remoteSnapshot_ 有效；目标可以是根目录（remoteDirectory_ 为空）。 */
  bool vehicleTargetSet_{false};
  /** 正在异步读取目标目录哈希：期间禁止保存/切换，避免状态竞争。 */
  bool attachingVehicleTarget_{false};
  QString remoteDirectory_;
  QString cacheDirectory_;
  /** 上传字节来源：车体导入=每图缓存；本机挂接=本机地图目录。 */
  QString attachedLocalDirectory_;
  /** pending-upload.json 所在目录；本机挂接放在应用缓存，避免污染地图目录。 */
  QString pendingQueueDirectory_;
  /** 打开车体地图时六个文件的哈希，用于“只回写变化的文件”。 */
  QHash<QString, QByteArray> remoteSnapshot_;
  bool opening_{false};
  /** 页面自己正在 editor->saveSession()：期间的 mapDirectoryChanged 不是换图。 */
  bool writingLocalSession_{false};
  /** 源切换清退旧目标时的防递归标记。 */
  bool syncingSource_{false};
  /** 替换工具 Ctrl+S / Ctrl+Shift+S 的页面快捷键（挂在 editor 上）。 */
  QShortcut* pageSaveShortcut_{nullptr};
  QShortcut* pageSaveAsShortcut_{nullptr};
  /** 被接管的工具快捷键：activateSession 会重新 enable，需再次压掉。 */
  QList<QShortcut*> toolSaveShortcuts_;
  QList<QShortcut*> toolSaveAsShortcuts_;
  /** 目录/文件选择器（宿主/测试可注入）；空 = 打开对应对话框。 */
  VehicleDirectoryChooser vehicleDirectoryChooser_;
  FileChooser localDirectoryChooser_;
  MultiFileChooser localFileChooser_;
  FileChooser vehicleFileChooser_;
  FileChooser editedPointCloudImageChooser_;
  FileChooser pcdToPngFileChooser_;
  FileChooser pcdToPngSaveFileChooser_;
  std::function<bool(const QString&)> pcdToPngOverwriteConfirmer_;
  /** 最近一次写入日志的坐标系判定：相同文案不重复记录（外部点云逐帧到达）。 */
  QString lastLoggedPointCloudFrame_;
  /** 首次显示时是否已按地图包围盒取景（那时画布才有真实尺寸）。 */
  bool fittedOnShow_{false};
  int lastMarkerCount_{0};
  // ---- 画布连接角标 / 导入保存位置（需求 1–6）----
  /** 画布左上角连接状态角标（图标 + 文字；未连接显示红色提示文案）。 */
  QWidget* canvasConnectionBadge_{nullptr};
  QLabel* canvasConnectionIcon_{nullptr};
  QLabel* canvasConnectionText_{nullptr};
  /** 角标文字字号（px）：display.canvas_hint_font_size，默认 20；同时加粗。 */
  int hintFontSize_{20};
  /** 已连接时的端点文案 `host:port`（setVehicleLinkState 传入，可为空）。 */
  QString vehicleEndpoint_;
  /** deployment.show_file_scope_switch：false（默认）隐藏顶栏来源切换按钮。 */
  bool showFileScopeSwitch_{false};
  /** deployment.show_eraser：false（默认）隐藏橡皮擦入口，功能代码保留。 */
  bool showEraser_{false};
  /** deployment.show_export_image：true（默认）显示导出图片入口，false 隐藏。 */
  bool showExportImage_{true};
  /** deployment.show_vehicle_icon_adjust：false（默认）隐藏顶栏「图标调整」，true 显示。 */
  bool showVehicleIconAdjust_{false};
  /** 上次导入/保存选的位置，作为下次选择的默认（首次车体）。 */
  FileScope preferredFileScope_{FileScope::Vehicle};
  /** 上次导入地图是否用的压缩包，作为下次「压缩包 / 目录」的默认。 */
  bool preferredMapArchive_{false};
  /** 上次保存/导入的压缩包基名（编辑点云图默认文件名用它，避免缓存 uuid）。 */
  QString lastArchiveBaseName_;
  /** 车体 zip 异步保存在途：期间禁用再次保存并给状态提示。 */
  bool zipSaveInFlight_{false};
  /** 导入/保存位置选择器（宿主/测试注入）；空 = 使用默认对话框。 */
  FileLocationChooser fileLocationChooser_;
  MapImportChooser mapImportChooser_;
  MapArchiveSaveChooser mapArchiveSaveChooser_;
};

}  // namespace tool
}  // namespace ant_ui

#endif  // ANT_UI_TOOL_JSON_EDITOR_PAGE_H
