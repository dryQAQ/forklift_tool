#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMainWindow>
#include <QPair>
#include <QPointer>
#include <QQueue>
#include <QThreadPool>
#include <QVector>

#include <functional>
#include <memory>
#include <QStringList>

#include <map>

#include "ant_ui/protocol/frame_types.h"
#include "ant_ui/protocol/link_health.h"
#include "ant_ui/protocol/remote_file_fetcher.h"
#include "ant_ui/protocol/topic_filter.h"
#include "ant_ui/storage/log_export.h"
#include "ant_ui/ui/page_settings.h"

class QAction;
class QCloseEvent;
class QDockWidget;
class QJsonArray;
class QJsonObject;
class QLabel;
class QMenu;
class QMenuBar;
class QMouseEvent;
class QTabWidget;
class QThread;
class QTimer;

namespace ant_ui
{

namespace tool
{
class JsonEditorPage;
}  // namespace tool

namespace launcher
{
class ProcessLauncher;
}
namespace protocol
{
class VehicleServer;
class VehicleClient;
class VehicleLogReceiver;
class TopicRouter;
class FrameQueue;
class FrameDispatcher;
}  // namespace protocol
namespace teleop
{
class TeleopController;
}  // namespace teleop
namespace ui
{
class UiMailbox;
class DebugMailbox;
class UiRouter;
class UiLagMonitor;
class AntMessageManager;
class ShortcutOverviewDialog;
class StatusMessagePopup;
class WindowTitleBar;
class VehicleLogProgressDialog;
/** @brief 设置窗口的编辑结果与链路快照（定义见 ui/settings_dialog.h）。 */
struct SettingsValues;
struct SettingsLinkSnapshot;
}  // namespace ui
namespace view
{
class RemoteVehicleFs;
class PointCloudWorker;
}
namespace ui
{
class DeploymentPage;
class Tool1DebugPage;
class LogServerDialog;
/** @brief 未连接车体提示控制器（弹窗 + 间隔重复）。 */
class VehicleConnectionPrompt;
}
namespace perception
{
class PerceptionPage;
}

class MainWindow final : public QMainWindow
{
  Q_OBJECT

public:
  explicit MainWindow(quint16 autoListenPort = 0, QWidget* parent = nullptr);
  ~MainWindow() override;

  /** @brief 以指定目录打开地图视图（供 --open-map 启动参数使用）。 */
  void openMapViewAt(const QString& directory);

  /** @brief 按 "host:port" 直接连接车体网关（供 --connect 启动参数使用）。 */
  bool connectToEndpoint(const QString& endpoint);

private:
  void closeEvent(QCloseEvent* event) override;
  /**
   * @brief Windows 无边框窗口的边缘命中测试：把窗口外圈 6px 还原成可缩放区域。
   *
   * 非 Windows 或最大化/全屏时直接交给基类；标题栏拖动、双击、窗口按钮仍由
   * WindowTitleBar 通过 Qt 事件处理。
   */
  bool nativeEvent(const QByteArray& eventType, void* message, long* result) override;

  /** @brief 点击任意窗口即把它升到最顶层；拦截模块 Dock 的关闭改为拖回。 */
  bool eventFilter(QObject* watched, QEvent* event) override;

  /** @brief 把浮出/关闭的模块 Dock 还原为主窗口内的页签并前置主窗口。 */
  void restoreDock(QDockWidget* dock);
  /** @brief 兜底：所有模块页都不可见时显示第一页，避免主窗口塌缩。 */
  void ensureVisiblePage();

  /** @brief 创建自绘标题栏 + 菜单栏的顶部复合控件（系统原生标题栏已关闭）。 */
  void createTopChrome();
  void createMenus();
  /** @brief 全局菜单「日志 → 导出日志」：将后台输出和操作日志保存到本机或车体。 */
  void exportLogs();
  void receiveVehicleLogs();
  void exportLogsToVehicle(const QString& suggestedName, const QString& toolPage);
  QString logToolPageTitle(int pageIndex) const;
  void recordMouseClick(QWidget* widget, const QMouseEvent& event);
  /** @brief 全局菜单栏「版本帮助」：打开版本信息窗口（栈对象模态显示，退出即析构）。 */
  void openVersionHelp();
  /** @brief 菜单「日志 → 日志服务器」：打开连接窗口（下载 / 留存配置两个页签）。 */
  void openLogServerDialog();
  /** @brief 当前操作日志控件的纯文本快照；未创建工具页/日志控件时为空。 */
  QString currentOperationLogText() const;
  /** @brief 打开（或前置）只读的「快捷键一览」窗口；单实例、非模态。 */
  void openShortcutOverview();
  void createBlankModuleDocks(QMainWindow* module, const QString& moduleName);
  void updateWindowMenu(int index);
  void createStatusBar();
  /**
   * @brief 状态消息入口：仅显示「保存成功且带保存位置」的弹窗，其余消息隐藏。
   *
   * 通过 ui::isSaveLocationStatusPopupText 筛选：导入、导出、连接、进度、失败、
   * 取消、设置已保存（无位置）等只保留原有日志/状态栏与业务行为，不弹窗、不入队。
   * 保存成功弹窗锚定部署工具页画布，其他页面回退为主窗口中心；非模态、不抢焦点，
   * 连续消息 FIFO 排队，关闭当前后显示下一条。durationMs 仅为兼容旧调用保留。
   */
  void showStatusMessage(const QString& text, int durationMs = 0);
  /**
   * @brief 保存成功弹窗的锚定画布。
   *
   * 部署工具页可见且未浮出时返回其地图画布（editorHost_）；否则返回 nullptr，
   * 弹窗回退为居中在主窗口上。
   */
  QWidget* statusMessageCanvas() const;
  /**
   * @brief 原旧式底部自动消失消息条（AntMessage）入口，现已统一隐藏。
   *
   * 包括连接/自动加载状态、点动与控制反馈、设置编辑/保存结果、车体活动错误码、
   * 页面操作提示在内的所有瞬态状态消息都不再显示，也不写入底部状态栏；
   * 保留函数以兼容各调用点，页面状态、操作日志、常驻链路状态与告警框不受影响。
   */
  void showTransientStatusMessage(const QString& text, int durationMs = 4000);
  /** @brief 清空保存成功状态弹窗/排队消息、隐藏的消息条与状态栏临时消息。 */
  void clearStatusMessage();
  void appendCommLogSafe(const QString& level, const QString& text);
  QWidget* createDeploymentToolPage();
  QWidget* createDeploymentPage();

  /**
   * @brief 创建 WASD 点动控制器并接通部署工具页「控制车辆 / 失去控制」。
   *
   * 页面只发意图；启停、链路/状态联锁和发送都在 MainWindow + TeleopController。
   */
  void setupTeleop();

  /**
   * @brief 创建「未连接车体」提示控制器并接线（单实例，仅部署工具页存在时）。
   *
   * 提示间隔读 ant_ui.json 的 deployment.connection_prompt_interval_minutes
   * （整数 1–1440，默认 2 分钟）；端点每次弹窗前从 QSettings 的
   * link/vehicleHost、link/vehiclePort 读取（默认 192.168.1.100:9100）。
   */
  void setupVehicleConnectionPrompt();
  /** @brief 提示窗点「连接车体」：走统一连接链路并显示“正在连接车体…”。 */
  void connectFromConnectionPrompt(const QString& host, int port);
  /** @brief 把右侧「控制」页当前速度/起升/倾斜泵速写入 TeleopController（进入控制前也调用）。 */
  void applyTeleopSettings();
  /**
   * @brief 「控制」页点击「编辑」：暂停点动发送（补一帧 mode=0），解锁速度/泵速设置。
   *
   * 控制会话、顶栏「失去控制」与控制页签都不变；保存时由 saveTeleopSettings()
   * 调用 restart() 恢复发送。
   */
  void beginTeleopSettingsEdit();
  /**
   * @brief 「保存设置」：应用当前设置并在控制中内部重启一次点动会话。
   *
   * 成功时界面仍保持「控制中」（不调用 updateVehicleControlState），只回写保存状态；
   * 失败则按正常停止路径退出控制，并在状态栏给出具体原因。编辑态保存成功/失败后
   * 都先重新锁定「控制」页输入。
   */
  void saveTeleopSettings();
  /** @brief 进入控制车辆；未连接/窗口不在前台/车体状态不安全时写 error。 */
  bool startVehicleControl(QString* error);
  /** @brief 退出控制车辆：补一帧零速后停发，并把按钮回滚为「控制车辆」。 */
  void stopVehicleControl(const QString& reason);
  /**
   * @brief Esc 紧急断开：退出控制、补 mode=0 零帧、断开 TCP，并抑制自动未连接提示。
   *
   * 顺序固定：先在仍连着链路时停点动（发安全零帧），再断开网络，保证车体收到
   * 最后一次安全指令；断开后不自动重连，由用户重新连接。
   */
  void emergencyStopAndDisconnect();
  /**
   * @brief 断开连接并做统一清理。
   * @param statusText 非空时发布该状态；空串表示调用方自己负责发布状态。
   */
  void disconnectFromVehicleInternal(const QString& statusText);
  /** @brief 关闭当前状态弹窗后显示队列中的下一条。 */
  void showNextStatusMessage();
  /** @brief 直接排入状态消息弹窗队列（不经文案白名单，用于明确要求弹窗的交互失败）。 */
  void showStatusPopup(const QString& text);
  /** @brief 把控制态同步到部署工具页按钮（不触发二次请求）。 */
  void updateVehicleControlState(bool active, const QString& reason);

  // ---- 模块页签（QDockWidget） ----
  void setupModuleDocks();
  /** @brief 创建 IO 线程、FrameQueue、FrameDispatcher、UiMailbox 与 UI tick。 */
  void setupProtocolPipeline();
  void shutdownProtocolPipeline();
  QDockWidget* addModuleDock(int index, const QString& title, QWidget* page);
  void installCollapsedTitleBar(QDockWidget* dock);
  /** @brief display.pages 解析出的页签名称；未解析到时回退内置默认。 */
  QString modulePageTitle(ui::ModulePage page) const;
  /**
   * @brief 该下标的模块页是否启用（display.pages.visible）。
   *
   * false 表示页面不会创建、moduleDocks_ 对应槽位为 nullptr，且该页的
   * 收帧/定时器/worker/订阅都不启动；不是“已创建但隐藏”。
   */
  bool isModulePageEnabled(int index) const;
  bool isModulePageEnabled(ui::ModulePage page) const;
  /** @brief 第一个启用页的下标；一个都没有时回退 0（resolver 保证至少一页）。 */
  int firstVisiblePageIndex() const;
  void showPage(int index);
  int currentPageIndex() const;
  void refreshWindowMenu();
  /** @brief 状态栏左侧版本号跟随当前模块页刷新。 */
  void updateVersionLabel(QDockWidget* pageDock);
  void addDemoAction(QMenu* menu, const QString& text);

  QWidget* createBlankModulePage(const QString& moduleName);

  void loadSettings();
  void saveSettings();

  /**
   * @brief 打开全局「设置」窗口。
   *
   * @param pageKey     定位页：basic / network / theme / about；空 = 基础设置。
   * @param networkEntry 网络页定位：gateway / listen；空 = 车体网关。
   */
  void openSettingsDialog(const QString& pageKey = QString(),
                          const QString& networkEntry = QString());
  /**
   * @brief 把设置窗口的编辑结果落盘并应用。
   *
   * 监听立即重启；主题（界面配色 / 画布配色 / 点云颜色 / 界面字体）保存后立即应用；
   * 启动页下次启动生效；字体只在变化时写回 ant_ui.json 的 display 段
   * （保留注释），运行期再经 FontSettings::reload() 落到当前控件。
   */
  void applySettingsValues(const ui::SettingsValues& values, bool themeColorsEdited);
  /** @brief 按当前 ConfigStore 刷新主窗口和部署工具页的区域配色。 */
  void applyUiTheme();
  /** @brief 启动页：ui/start_page；禁用/缺省时回退第一个启用页。 */
  int initialPageIndex() const;
  /** @brief 启动后按 ui/auto_connect 自动连接上次记录的车体网关。 */
  void autoConnectVehicleIfRequested();
  /** @brief 设置窗口网络页用的链路快照（只读）。 */
  ui::SettingsLinkSnapshot settingsLinkSnapshot() const;
  /** @brief 网络页「连接」：切到新端点并持久化车体网关地址。 */
  void connectFromSettingsDialog(const QString& host, int port);
  /** @brief 建立车体连接；rememberEndpoint=true 时记住该地址（连接IP/设置窗口共用）。 */
  void beginVehicleConnection(const QString& host, quint16 port, bool rememberEndpoint);
  /** @brief 设置窗口/状态栏共用的链路状态文案。 */
  QString linkStateText() const;
  /** @brief ant_ui.json 的 display.canvas_background（不含 QSettings 覆盖）。 */
  QString configuredCanvasBackground() const;

  bool startListening();
  void openListenSettings();

  // ---- 客户端模式（连车体网关）----
  /** @brief 车体文件菜单里的三种导入目的。 */
  enum class VehicleImportKind
  {
    Map,
    Model,
    PointCloud,
  };

  /** @brief 打开「连接IP…」对话框并建立连接。 */
  void connectToVehicle();
  /** @brief 退出连接：停止自动重连并清空链路状态。 */
  void disconnectFromVehicle();

  /** @brief 打开只读车体文件浏览器（查看文件…）。 */
  void viewVehicleFiles();
  /** @brief 打开车体文件浏览器并导入地图/模型/点云（导入子菜单）。 */
  void importFromVehicle(VehicleImportKind kind);
  /** @brief 感知配置包的车体路径选择：导入选 .zip 或文件夹；导出选目录后询问文件名。 */
  QString choosePerceptionBundleVehiclePath(bool save, const QString& suggested);
  QString promptVehicleZipPath(const QString& directory, const QString& title,
                               const QString& suggestedName);
  /**
   * @brief 记住上次成功导入的车体模型（车体相对路径 + 本地缓存）。
   *
   * 仅供车体导入成功回调调用；同时把模型目录记到 `link/vehicleModelDir`，
   * 下次「导入 → 模型…」直接落在同一个车体目录。
   */
  void rememberVehicleModel(const QString& remotePath, const QString& localPath);
  /**
   * @brief 启动时按上次记录从本地缓存恢复车体模型。
   *
   * 缓存被清理/损坏时只写操作日志并保留车体路径，不弹模态框、不自动重下。
   * `display.vehicle_display_mode` 为 png（默认）时直接跳过：图片模式不用 STL，
   * QSettings 记录保留，改回 stl 重启后仍能恢复。
   */
  void restoreVehicleModel();

  /** @brief 未连接时给出统一提示；已连接返回 true。 */
  bool ensureVehicleConnected();
  /** @brief 复用同一个 RemoteVehicleFs（页面保存/补传也依赖它）。 */
  view::RemoteVehicleFs* vehicleFileSystem();
  /**
   * @brief 把车体文件分块读到本地缓存，返回本地路径；失败返回空。
   *
   * 文件名带内容哈希：导入同一路径的新内容时不会命中旧模型缓存。
   */
  QString downloadVehicleFileToCache(const QString& remotePath, QString* error);
  /** @brief 异步下载到本地缓存；回调 (localPath, error)。 */
  void downloadVehicleFileToCacheAsync(
      const QString& remotePath,
      std::function<void(const QString& localPath, const QString& error)> callback);
  /** @brief 把已读到的内容写入带哈希的本地缓存（同步；测试/遗留用）。 */
  QString cacheVehicleFileContent(const QString& remotePath, const QByteArray& content,
                                  QString* error);
  /**
   * @brief 异步写入车体文件缓存：SHA-256 与本地落盘在 worker 线程完成。
   *
   * 同一内容重复导入时直接复用已存在的缓存文件；GUI 只接收 queued 回调，
   * 不参与整文件哈希/写盘。
   */
  void cacheVehicleFileContentAsync(
      const QString& remotePath, QByteArray content,
      std::function<void(const QString& localPath, const QString& error)> callback);
  /** @brief 心跳：发 ping，并按 pong 超时判定断链。 */
  void sendHeartbeat();
  /**
   * @brief 感知控制走 v2 通道 2：按通道 1/2 的在线状态刷新感知页的网关连接态。
   *
   * 通道 2 会独立断开/重连（且 connId 会变）；仅通道 1 在线时不能当作
   * 感知控制连接可用，通道 2 断开时也要让控制器清掉旧会话。
   */
  void refreshPerceptionControlConnected();
  /**
   * @brief 按 display.pages 的启用状态过滤订阅规则。
   *
   * tool1/标定/工具2 禁用时去掉对应前缀的规则；deployment 禁用时去掉
   * /chassis/、/nav/、/map/、/current_pose、/ant_ui/pointcloud。
   * /signal_controller/ 与未知话题保留。mode=all 原样返回。
   */
  protocol::TopicFilter effectiveTopicFilter() const;
  /** @brief 网关支持动态订阅时下发一次有效订阅（两处 pong 路径共用）。 */
  void sendPendingTopicSubscription();
  void updateCloudTopicSubscriptions(const QJsonObject& pong);
  void sendCloudTopicSubscription();
  /** @brief 低频控制帧（pong/status/subscribe）；在 GUI 线程执行。 */
  void onControlFrame(const QJsonObject& envelope);
  /** @brief IO 线程已解码的 fs 响应：转交文件服务，不再解析 base64。 */
  void onDecodedFsResponse(const QJsonObject& content, const QByteArray& binary);
  /** @brief 路径帧：请求异步读取车体文件。 */
  void onRemoteFileRequest(const QString& topic, const QString& msgType, const QString& path);
  /** @brief 内联点云（base64 已解码）。 */
  void onInlineCloudBytes(const QByteArray& raw, const QString& formatHint);
  /** @brief 内联点云（points 数组）。 */
  void onInlineCloudPoints(const QJsonArray& points);
  /** @brief GUI 16 ms tick：批量应用 UiMailbox / DebugMailbox。 */
  void onUiTick();
  /** @brief 5 s pipeline 诊断；只在 trace/丢弃增长/UiTick 超预算时输出。 */
  void logPipelineDiagnostics();
  /** @brief 250 ms 日志 flush。 */
  void flushCommLogs();
  /** @brief 按模块 Sink 应用已解析业务帧。 */
  void applyUiFrames(const QVector<protocol::UiFrame>& frames);
  /** @brief 在 fallback 协议调试页显示最新一帧（限频）。 */
  void showUiFramePanel(const protocol::UiFrame& frame);
  /** @brief 车体外部点云（协议 v1.3 `topic:"/ant_ui/pointcloud"`）。 */
  void handleExternalPointCloud(const QJsonObject& content);
  /**
   * @brief `content.mode:"file"` + `content.filepath`：经文件服务异步读取后再分派。
   *
   * 路径是车体上的路径，不读本机同名文件；失败只记日志，不影响连接。
   */
  void handleRemoteFilePayload(const QString& topic, const QString& msgType, const QString& path);
  /** @brief 用原始字节解析外部点云（内联/远程两条路径共用）。 */
  void applyExternalPointCloudBytes(const QByteArray& raw, const QString& formatHint);
  /** @brief 非点云文件：把大小/文本预览/十六进制摘要显示到消息面板。 */
  void showFilePreview(const QString& topic, const QString& msgType, const QString& path,
                       const QByteArray& data);
  /** @brief 该话题/类型/扩展名是否按点云处理。 */
  static bool isPointCloudPayload(const QString& topic, const QString& msgType,
                                  const QString& path);
  /** @brief 按链路状态刷新状态栏。 */
  void refreshLinkStatus();
  /**
   * @brief 记录网关 pong 上报的车体配置路径，并下发给部署工具页。
   *
   * 空表示旧网关/未上报，页面按车体统一布局 ~/work/workspace/config/sensor/ 继续。
   */
  void applyVehicleSignalConfig(const QString& outputs, const QString& constraints);
  /**
   * @brief 记录网关 pong 上报的感知配置模板路径，并下发给部署工具页。
   *
   * 空表示旧网关/未上报，页面按 `ant_ui.json` 的
   * deployment.perception_profile_vehicle_path 或内置相对路径继续。
   */
  void applyVehiclePerceptionConfig(const QString& path);

  void openMapView();
  void startEditor();
  void autoStartEditor();
  void launchEditor(bool interactive);
  void stopEditor();
  void applyEmbed(bool embed);
  void adoptEmbeddedWindow();
  void releaseEmbeddedWindow();
  void pollForEditorWindow();

  // 旧收帧路径（仅测试/兼容保留；生产连接已改走 FrameDispatcher）。
  void handleClientFrame(const QByteArray& body, quint16 reserved, int frameBytes);
  void handleFrame(int connectionId, const QByteArray& raw, const QByteArray& body,
                   quint16 reserved, int frameBytes);

  void updateListenStatus();
  /** @brief 监听地址的可读描述（含实际局域网 IP）。 */
  QString describeEndpoint() const;

  /**
   * @brief 模块页 Dock，固定 5 项（ModulePage::Count），下标与 modulePageSettings_ 一致。
   *
   * display.pages 里 visible=false 的页面不会创建，对应槽位为 nullptr；
   * 遍历时必须跳过空槽，不能假设 moduleDocks_.at(i) 一定存在。
   */
  QList<QDockWidget*> moduleDocks_;
  int activeModulePageIndex_{-1};
  /**
   * @brief display.pages 解析结果（5 项，下标与 ModulePage / moduleDocks_ 一致）。
   *
   * visible=false 表示禁用页面：不创建页面对象、不接该页协议帧、不启动页内
   * 定时器/worker/点云/文件读取；只有 title 和至少一页可见的兜底规则不变。
   */
  QVector<ui::ModulePageSetting> modulePageSettings_;
  /** 部署工具页（JSON v2，仅在编入工具源码时非空）。 */
  tool::JsonEditorPage* jsonDeployPage_{nullptr};
  /** WASD 点动控制器；仅部署工具页存在时创建。 */
  std::unique_ptr<teleop::TeleopController> teleopController_;
  /**
   * @brief 「未连接车体」提示控制器（单实例，只在部署工具页存在时创建）。
   *
   * 启动/断开后立即提示，之后按配置间隔重复；弹窗是 ApplicationModal（show()，
   * 不用 exec()），点「我已知晓，开启离线连接」后本次运行不再自动提示。
   */
  std::unique_ptr<ui::VehicleConnectionPrompt> connectionPrompt_;
  /**
   * @brief 车体文件服务（跨机器浏览/读取/写回）。
   *
   * 必须与页面同寿命：页面保存后会回写车体，断线重连还要用它补传，
   * 因此不能像早期实现那样用栈对象取地址。
   */
  std::unique_ptr<ant_ui::view::RemoteVehicleFs> vehicleFs_;
  /** @brief 网关 pong 上报的车体配置（声光输出/业务约束）路径；空 = 未上报。 */
  QString vehicleSignalOutputs_;
  QString vehicleSignalConstraints_;
  /** @brief 网关 pong 上报的感知配置模板路径；空 = 未上报。 */
  QString vehiclePerceptionConfigPath_;
  /** @brief 正在做车体文件同步读取：阻止菜单重复进入嵌套请求。 */
  bool vehicleFileBusy_{false};
  bool vehicleLogExportInProgress_{false};
  QString vehicleLogState_;
  std::unique_ptr<protocol::VehicleLogReceiver> vehicleLogReceiver_;
  QPointer<ui::VehicleLogProgressDialog> vehicleLogProgress_;
  QMenuBar* menuBar_{nullptr};
  ui::WindowTitleBar* titleBar_{nullptr};
  QMenu* windowMenu_;
  /** @brief 只读「快捷键一览」窗口（非模态，主窗口持有单实例）。 */
  ui::ShortcutOverviewDialog* shortcutOverview_{nullptr};
  /**
   * @brief 「日志 → 日志服务器」窗口（非模态；WA_DeleteOnClose，关闭即释放）。
   * QPointer 在关闭删除后自动变空，下次菜单点击重新创建；主窗口关闭时也会先关它。
   */
  QPointer<ui::LogServerDialog> logServerDialog_;
  ui::DeploymentPage* deploymentPage_;
  /** @brief 工具1 协议调试台（服务器/客户端收帧的旁路显示）。 */
  ui::Tool1DebugPage* tool1Page_{nullptr};
  /** @brief 感知控制台模块；协议独立握手，未声明能力时显示不可用。 */
  perception::PerceptionPage* perceptionPage_{nullptr};
  protocol::VehicleServer* server_;
  protocol::TopicRouter* router_;
  launcher::ProcessLauncher* launcher_;
  QTimer* embedTimer_;
  /** @brief 状态栏左侧的软件版本号（随当前模块页切换）。 */
  QLabel* versionLabel_{nullptr};
  /** @brief 状态栏唯一的链路指示（客户端模式）。 */
  QLabel* linkStatusLabel_{nullptr};
  /** @brief 主窗口底部旧式自动消失消息条：活动错误码等外部瞬态消息使用。 */
  ui::AntMessageManager* messageManager_{nullptr};
  /** @brief 非模态状态消息弹窗：仅显示保存成功且带保存位置的通知。 */
  ui::StatusMessagePopup* statusMessagePopup_{nullptr};
  /** @brief 弹窗显示期间到达的保存成功位置消息（FIFO）。 */
  QQueue<QString> pendingStatusMessages_;

  // 客户端模式状态
  protocol::VehicleClient* client_{nullptr};
  /** @brief 协议解析/文件解码线程与队列（GUI 从不直接解析入站帧）。 */
  QThread* ioThread_{nullptr};
  std::shared_ptr<ant_ui::protocol::FrameQueue> frameQueue_;
  ant_ui::protocol::FrameDispatcher* frameDispatcher_{nullptr};
  std::shared_ptr<ant_ui::ui::UiMailbox> uiMailbox_;
  std::shared_ptr<ant_ui::ui::DebugMailbox> debugMailbox_;
  std::unique_ptr<ant_ui::ui::UiRouter> uiRouter_;
  QTimer* uiTick_{nullptr};
  QTimer* logFlushTimer_{nullptr};
  ant_ui::ui::UiLagMonitor* lagMonitor_{nullptr};
  /** @brief 5 s 诊断定时器：读计数器，不做文件 IO；默认随主窗口析构。 */
  QTimer* diagnosticsTimer_{nullptr};
  qint64 uiTickMaxMs_{0};
  quint64 uiTickOverBudget_{0};
  qint64 lastUiTickWarnMs_{0};
  quint64 lastFrameQueueDropped_{0};
  quint64 lastUiMailboxDropped_{0};
  quint64 lastDebugMailboxDropped_{0};
  quint64 lastUiTickOverBudget_{0};
  /** @brief 待 flush 的通信日志（level,text）与因上限丢弃的条数。 */
  QQueue<QPair<QString, QString>> pendingCommLogs_;
  int pendingCommLogDropped_{0};
  /** @brief 最近一次活动错误码：只有变化才刷新状态栏。 */
  QString lastActiveCode_;
  quint64 rxFramesSinceLog_{0};
  qint64 lastRxLogMs_{0};
  /** @brief 位姿应用限频：画布/工具最多 ~30 Hz，避免每个 16 ms tick 都重算。 */
  qint64 lastPoseApplyMs_{0};
  /** @brief fallback 协议面板限频：字段/JSON 美化最多 4 Hz。 */
  qint64 lastPanelUpdateMs_{0};
  QTimer* heartbeatTimer_{nullptr};
  protocol::LinkHealth linkHealth_;
  /** @brief 已发出但未应答的 ping：seq → 发送时刻（毫秒）。 */
  std::map<quint32, qint64> pendingPings_;
  quint32 nextPingSeq_{1};
  QString vehicleHost_;
  quint16 vehiclePort_{9100};
  /** @brief 服务端连接 → 对端地址（调试台"来源"列用）。 */
  QHash<int, QString> serverPeers_;

  /**
   * @brief 话题订阅配置（topics.json，方案 3 的软件侧入口）。
   *
   * 有配置文件且 mode=list 时，连上网关后下发 subscribe；没有配置文件
   * 或 mode=all 时保持"全收"。
   */
  protocol::TopicFilter topicFilter_;
  bool topicFilterActive_{false};
  /** @brief 网关 pong 是否声明了 dynamic-topics 能力（旧网关没有）。 */
  bool gatewaySupportsDynamicTopics_{false};
  bool protocolAutoProbe_{false};
  /** @brief 正在自动升级 v2：升级会主动重建链路，断开日志要写清楚原因。 */
  bool protocolUpgradeInFlight_{false};
  bool subscribeSent_{false};
  bool cloudWindowSupported_{false};
  QStringList cloudTopics_;
  QStringList subscribedCloudTopics_;
  /** @brief 网关是否启用文件服务（bus.yaml 的 fs_root 有效）。 */
  bool gatewaySupportsFileService_{false};
  /** @brief 已提示过“未设置车体模型”：只在首条 pong 后说一次，避免每 2 s 刷日志。 */
  bool vehicleModelHintShown_{false};
  /** @brief 车体路径帧的异步读取器（回调在主线程）。 */
  std::unique_ptr<protocol::RemoteFileFetcher> remoteFileFetcher_;
  /** @brief 点云解析工作线程；大 PCD 不阻塞 GUI。 */
  view::PointCloudWorker* pointCloudWorker_{nullptr};
  /** @brief 车体文件缓存 worker（单线程）；析构时 waitForDone 兜底。 */
  QThreadPool fileCachePool_;

  QString bindAddress_;
  quint16 port_;
  /** @brief 界面/日志里对外显示的 IP（protocol.json 的 server.advertise_ip）；空 = 自动探测。 */
  QString serverAdvertiseIp_;
  QString launchProgram_;
  QStringList launchArguments_;
  /** @brief ant_ui.json 的 logging 段（默认开启、默认命名 log%Y%m%d-%H%M%S）。 */
  storage::LogExportSettings logSettings_;
  /** @brief 交互启动已提交、尚未收到 started/errorOccurred；用于一次性失败提示。 */
  bool pendingInteractiveLaunch_{false};
  quint64 embeddedWindowId_;
  bool embedRequested_;
  int pendingEmbedPolls_;
  /** @brief 主窗口正在关闭：此时不再拦截/还原 Dock，避免操作销毁中的窗口。 */
  bool shuttingDown_{false};
};

}  // namespace ant_ui
