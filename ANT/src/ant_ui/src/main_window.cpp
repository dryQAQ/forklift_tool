#include "ant_ui/main_window.h"

#include "ant_ui/view/map_view_window.h"

#include "ant_ui/ui/menu_settings.h"
#include "ant_ui/ui/log_server_settings.h"

#if defined(ANT_UI_HAVE_TOOL)
#if defined(ANT_UI_DEPLOY_PAGE)
#include "forklift_nav_deploy/ui/editor_log_widget.h"
#include "ant_ui/ui/operation_log_dialog.h"
#include "ant_ui/tool/json_editor_page.h"
#include "ant_ui/tool/vehicle_perception_config_io.h"
#include "ant_ui/tool/vehicle_signal_config_io.h"
#endif
#endif

#include "ant_ui/platform/process_launcher.h"
#include "ant_ui/platform/window_embedder.h"
#include "ant_ui/platform/x11_window_finder.h"
#include "ant_ui/debug/debug_frame_store.h"
#include "ant_ui/protocol/config_edit.h"
#include "ant_ui/protocol/config_file.h"
#include "ant_ui/protocol/frame_codec.h"
#include "ant_ui/protocol/frame_dispatcher.h"
#include "ant_ui/protocol/frame_queue.h"
#include "ant_ui/protocol/protocol_config.h"
#include "ant_ui/protocol/topic_router.h"
#include "ant_ui/protocol/vehicle_client.h"
#include "ant_ui/protocol/vehicle_log_receiver.h"
#include "ant_ui/teleop/teleop_controller.h"
#include "ant_ui/ui/debug_mailbox.h"
#include "ant_ui/ui/ui_lag_monitor.h"
#include "ant_ui/ui/ui_mailbox.h"
#include "ant_ui/ui/ui_router.h"
#include "ant_ui/storage/remote_vehicle_fs.h"
#include "ant_ui/view/point_cloud.h"
#include "ant_ui/view/vehicle_image.h"
#include "ant_ui/view/vehicle_model_state.h"
#if defined(ANT_UI_DEPLOY_PAGE)
#include "ant_ui/view/point_cloud_worker.h"
#include "ant_ui/protocol/error_code.h"
#endif
#include "ant_ui/protocol/vehicle_server.h"
#include "ant_ui/ui/app_icon.h"
#include "ant_ui/ui/app_title.h"
#include "ant_ui/ui/app_version.h"
#include "ant_ui/ui/about_dialog.h"
#include "ant_ui/ui/ant_message_manager.h"
#include "ant_ui/ui/deployment_page.h"
#include "ant_ui/ui/module_window.h"
#include "ant_ui/ui/settings_dialog.h"
#include "ant_ui/ui/shortcut_overview_dialog.h"
#include "ant_ui/ui/status_message_popup.h"
#include "ant_ui/ui/app_theme.h"
#include "ant_ui/ui/window_title_bar.h"
#include "ant_ui/ui/tool1_debug_page.h"
#include "ant_ui/ui/vehicle_file_browser_dialog.h"
#include "ant_ui/ui/vehicle_connection_prompt.h"
#include "ant_ui/ui/log_server_dialog.h"
#include "ant_ui/ui/vehicle_log_progress_dialog.h"
#include "ant_ui/perception/perception_page.h"
// 站点名标签颜色的默认值在 config_store.h 里是 header-only 函数；纯壳构建也用它，
// 因此不放在 ANT_UI_HAVE_TOOL 分支里（不引用 ConfigStore 的链接符号）。
#include "ant_ui/storage/config_store.h"
#if defined(ANT_UI_HAVE_TOOL)
#include "ant_ui/view/font_settings.h"
#include "ant_ui/view/gl_map_view.h"
#endif

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QColor>
#include <QEvent>
#include <QCloseEvent>
#include <QCryptographicHash>
#include <QDir>
#include <QGuiApplication>
#include <QDockWidget>
#include <QDateTime>
#include <QDebug>
#include <QDialog>
#include <QElapsedTimer>
#include <QFileDialog>

#include <cmath>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QPointer>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QMouseEvent>
#include <QRunnable>
#include <QGuiApplication>
#include <QScreen>
#include <QWindow>
#include <QSize>
#include <QNetworkInterface>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QSysInfo>
#include <QTabWidget>
#include <QTabBar>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QTreeWidget>
#include <QUuid>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#endif

#include <cstdio>
#include <string>

#include <algorithm>

namespace ant_ui
{
namespace
{

/** @brief 诊断开关：ANT_UI_TRACE=1 时把收帧结果打印到 stderr，便于无界面验证。 */
/**
 * @brief 取一个本机可用、车体侧真能连上的 IPv4 地址，用于提示"把哪个 IP 告诉对端"。
 *
 * 这里最容易出错的是虚拟网卡：装了 WSL 的机器上 vEthernet (WSL) 往往排在
 * 无线网卡前面，返回 172.x 这类只有本机能访问的地址；蓝牙/未连上的适配器
 * 则会返回 169.254.x.x 链路本地地址。两种都会让现场"照着界面上的 IP 连不上"，
 * 所以虚拟网卡名与链路本地地址都要跳过。
 */
QString firstLocalIPv4()
{
  // 小写前缀匹配：Hyper-V/WSL、VMware、VirtualBox、容器网桥、各种 VPN 虚拟网卡。
  static const QStringList kVirtualAdapterPrefixes{
      QStringLiteral("vethernet"), QStringLiteral("wsl"),   QStringLiteral("hyper-v"),
      QStringLiteral("docker"),    QStringLiteral("vmnet"), QStringLiteral("vbox"),
      QStringLiteral("virtualbox"), QStringLiteral("virbr"), QStringLiteral("br-"),
      QStringLiteral("vmware"),    QStringLiteral("tap"),   QStringLiteral("tun"),
      QStringLiteral("tailscale"), QStringLiteral("zerotier"), QStringLiteral("npcap"),
      QStringLiteral("本地连接"),  QStringLiteral("local area connection"),
  };

  const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
  for (const QNetworkInterface& iface : interfaces)
  {
    const auto flags = iface.flags();
    if (!flags.testFlag(QNetworkInterface::IsUp) ||
        !flags.testFlag(QNetworkInterface::IsRunning) ||
        flags.testFlag(QNetworkInterface::IsLoopBack))
    {
      continue;
    }

    // Qt 在 Windows 上 name() 是 ethernet_32775 这类内部名，界面上看到的
    // "vEthernet (WSL …)" 在 humanReadableName()，所以两处都要比对。
    // 光按 name() 匹配会漏掉 WSL，screenshot 里那个 172.19.64.1 就是漏的结果。
    const QString name = iface.name().toLower();
    const QString human = iface.humanReadableName().toLower();
    bool virtualAdapter = iface.type() == QNetworkInterface::Virtual;
    for (const QString& prefix : kVirtualAdapterPrefixes)
    {
      if (name.startsWith(prefix) || human.startsWith(prefix))
      {
        virtualAdapter = true;
        break;
      }
    }
    if (virtualAdapter)
    {
      continue;
    }

    for (const QNetworkAddressEntry& entry : iface.addressEntries())
    {
      const QHostAddress address = entry.ip();
      if (address.protocol() != QAbstractSocket::IPv4Protocol || address.isLoopback())
      {
        continue;
      }
      // 169.254.x.x 是没拿到 DHCP 时自动分配的链路本地地址，跨机器连不上。
      const QString text = address.toString();
      if (text.startsWith(QStringLiteral("169.254.")))
      {
        continue;
      }
      return text;
    }
  }
  return QString();
}

/**
 * @brief 把 HP-Socket 透传的 Windows 套接字错误码翻译成现场看得懂的说明。
 *
 * 日志里只有 "错误码 10060" 时，现场分不清是"车体没开机"还是"网关没起来"：
 * 10060 是超时（包被丢/端口无响应），10061 才是端口没程序监听。
 * 保留数字方便查文档，前面补一句人话用于直接排错。
 */
QString describeSocketError(int code)
{
  switch (code)
  {
    case 0: return QStringLiteral("正常关闭");
    case 10013: return QStringLiteral("端口无权限：检查是否被安全软件拦截");
    case 10048: return QStringLiteral("地址已被占用：该端口已被别的程序监听");
    case 10049: return QStringLiteral("地址不可用：监听地址不属于本机");
    case 10051: return QStringLiteral("网络不可达：本机没连上目标网段");
    case 10053: return QStringLiteral("连接被本机中止");
    case 10054: return QStringLiteral("连接被对端重置：网关进程退出或主动断开");
    case 10060:
      return QStringLiteral("连接超时：IP 能 ping 通但端口无响应——"
                            "车体网关多半没启动，或被防火墙丢包");
    case 10061:
      return QStringLiteral("连接被拒绝：车体该端口没有程序监听（网关未启动或端口写错）");
    case 10065: return QStringLiteral("主机不可达：检查网线/Wi-Fi 与 IP 是否在同一网段");
    default: break;
  }
  return QStringLiteral("系统错误码 %1").arg(code);
}

bool traceEnabled()
{
  static const bool enabled = qgetenv("ANT_UI_TRACE") == QByteArrayLiteral("1");
  return enabled;
}

constexpr int kMaxEmbedPolls = 40;      // 40 × 500 ms = 20 s
constexpr int kEmbedPollIntervalMs = 500;

QString summariseValue(const QJsonValue& value)
{
  if (value.isObject())
  {
    return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
  }
  if (value.isArray())
  {
    return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
  }
  if (value.isBool())
  {
    return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
  }
  if (value.isDouble())
  {
    return QString::number(value.toDouble(), 'g', 10);
  }
  if (value.isString())
  {
    return value.toString();
  }
  return QStringLiteral("null");
}

/** @brief 缓存根：可用 ANT_UI_CACHE_ROOT 覆盖，便于受限环境/便携运行。 */
QString cacheRootPath()
{
  const QString override = qEnvironmentVariable("ANT_UI_CACHE_ROOT");
  return override.isEmpty()
             ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
             : override;
}

/**
 * @brief 内容寻址缓存写入：单遍写临时文件 + SHA-256，最后 rename。
 *
 * 必须在 worker 线程调用；GUI 线程只在测试/遗留路径调用同步版本。
 * - 不先对整个 QByteArray 做一次哈希再写一遍，写盘与哈希同遍完成；
 * - 失败路径删除临时文件，不留下半截缓存；
 * - 目标已存在且大小一致时直接复用，避免重复写盘。
 */
QString writeCachedContent(const QString& cacheRoot, const QString& suffix,
                           const QByteArray& content, QString* error)
{
  if (cacheRoot.isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("缓存目录为空");
    }
    return {};
  }
  if (!QDir().mkpath(cacheRoot))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法创建本地缓存目录：%1").arg(cacheRoot);
    }
    return {};
  }

  const QString tempPath = QDir(cacheRoot).filePath(
      QStringLiteral(".vehicle-%1.tmp")
          .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
  QFile temp(tempPath);
  if (!temp.open(QIODevice::WriteOnly | QIODevice::Truncate))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("写入本地缓存失败：%1").arg(temp.errorString());
    }
    return {};
  }

  QCryptographicHash hash(QCryptographicHash::Sha256);
  const char* data = content.constData();
  const qint64 total = content.size();
  qint64 offset = 0;
  while (offset < total)
  {
    const int chunk = static_cast<int>(qMin<qint64>(total - offset, 256 * 1024));
    if (temp.write(data + offset, chunk) != chunk)
    {
      const QString message = QStringLiteral("写入本地缓存失败：%1").arg(temp.errorString());
      temp.close();
      QFile::remove(tempPath);
      if (error != nullptr)
      {
        *error = message;
      }
      return {};
    }
    hash.addData(data + offset, chunk);
    offset += chunk;
  }
  if (!temp.flush())
  {
    const QString message = QStringLiteral("写入本地缓存失败：%1").arg(temp.errorString());
    temp.close();
    QFile::remove(tempPath);
    if (error != nullptr)
    {
      *error = message;
    }
    return {};
  }
  temp.close();

  const QString localPath =
      QDir(cacheRoot).filePath(QStringLiteral("vehicle-%1.%2")
                                   .arg(QString::fromLatin1(hash.result().toHex().left(24)),
                                        suffix));
  const QFileInfo existing(localPath);
  if (existing.exists() && existing.size() == content.size())
  {
    QFile::remove(tempPath);
    return localPath;
  }
  if (existing.exists())
  {
    QFile::remove(localPath);
  }
  if (!QFile::rename(tempPath, localPath))
  {
    const QFileInfo raced(localPath);
    if (raced.exists() && raced.size() == content.size())
    {
      QFile::remove(tempPath);
      return localPath;
    }
    const QString message = QStringLiteral("写入本地缓存失败：无法重命名 %1").arg(tempPath);
    QFile::remove(tempPath);
    if (error != nullptr)
    {
      *error = message;
    }
    return {};
  }
  return localPath;
}

/** @brief worker：单遍哈希 + 落盘；完成后 queued 回 GUI 回调。 */
class VehicleFileCacheTask final : public QRunnable
{
public:
  VehicleFileCacheTask(MainWindow* window, QString cacheRoot, QString suffix, QByteArray content,
                       std::function<void(const QString&, const QString&)> callback)
    : window_(window)
    , cacheRoot_(std::move(cacheRoot))
    , suffix_(std::move(suffix))
    , content_(std::move(content))
    , callback_(std::move(callback))
  {
    setAutoDelete(true);
  }

  void run() override
  {
    QString error;
    const QString localPath = writeCachedContent(cacheRoot_, suffix_, content_, &error);
    content_.clear();  // 先释放大块内容，再投递回调

    // ~MainWindow 会 fileCachePool_.waitForDone() 后再销毁；窗口已销毁时
    // Qt 会丢弃这条 queued 调用，不会访问悬空对象。
    if (window_ == nullptr)
    {
      return;
    }
    QMetaObject::invokeMethod(
        window_,
        [callback = std::move(callback_), localPath, error]() {
          if (callback)
          {
            callback(localPath, localPath.isEmpty() ? error : QString());
          }
        },
        Qt::QueuedConnection);
  }

private:
  MainWindow* window_;
  QString cacheRoot_;
  QString suffix_;
  QByteArray content_;
  std::function<void(const QString&, const QString&)> callback_;
};

/**
 * @brief 诊断类通信日志：只写日志/stderr，不在状态栏左下角弹一下。
 *
 * 主线程卡顿（[ui]）、5 s 管道诊断（[pipeline]）与 UiTick 超预算告警都是
 * 排查信息，现场不需要在状态栏/「状态消息」弹窗看到；状态栏只保留面向用户的
 * 通知（连接、导入、保存等），否则这些告警会把左下角的版本号顶掉，看起来像故障。
 * UiTick 告警虽然不带 [ui]/[pipeline] 前缀，同样只进通信日志与 stderr，不能在
 * flushCommLogs 里被当成面向用户的状态消息送进 showStatusMessage。
 *
 * 服务端启动/停止时的「监听已启动 0.0.0.0:xxxx」「监听已停止」以及修改监听
 * 设置后的回执也只属于本机调试信息：启动时弹一张「状态消息」卡片打断操作，
 * 现场并不需要。监听端点仍可在「工具1」页/设置窗口查看，通信日志与 stderr
 * 也照常保留，这里只是不再让它们触发状态消息弹窗。
 */
bool isDiagnosticCommLog(const QString& text)
{
  // 中文必须用 QStringLiteral（UTF-8 源文件）；QLatin1String 会把每个 UTF-8
  // 字节当 Latin-1 解释，永远匹配不上「监听已启动」这类中文日志。
  return text.startsWith(QLatin1String("[ui] ")) ||
         text.startsWith(QLatin1String("[pipeline] ")) ||
         text.startsWith(QStringLiteral("UiTick 超过 ")) ||
         text.startsWith(QStringLiteral("监听已启动")) ||
         text.startsWith(QStringLiteral("监听已停止")) ||
         text.startsWith(QStringLiteral("监听设置已更新："));
}

#if defined(ANT_UI_HAVE_TOOL)
/**
 * @brief 归一化画布底色，口径与 GlMapView::loadCanvasPalette() 保持一致。
 *
 * 空值、非法写法都按内置默认白色处理。设置保存后的“画布是否变化”按最终
 * 颜色比较，而不是按配置文本比较：`#ffffff` / `#FFFFFF` / 颜色名不会互相误判。
 */
QColor normalizedCanvasBackground(const QString& text)
{
  const QColor color(text.trimmed());
  return color.isValid() ? color : QColor(view::defaultCanvasBackground());
}
#endif

/**
 * @brief 归一化站点名标签颜色；空值/非法写法回退内置默认。
 *
 * 设置保存后的“颜色是否变化”按最终颜色比较：`#396059` / `#396059` / 颜色名
 * 不会互相误判。比较时只用 RGB，忽略 alpha（配置文件允许 #AARRGGBB，而设置
 * 窗口按不透明 #rrggbb 保存；用户没改颜色时不应产生覆盖值）。
 */
QColor normalizedStationLabelColor(const QString& text)
{
  const QColor color(text.trimmed());
  return color.isValid() ? color : QColor(view::defaultStationLabelColor());
}

/** @brief 两份点云颜色覆盖值的语义是否相同（模式 + 该模式实际用到的颜色）。 */
bool pointCloudColorOverridesEqual(const view::PointCloudColorOverrides& lhs,
                                   const view::PointCloudColorOverrides& rhs)
{
  return lhs.mode == rhs.mode && lhs.single == rhs.single && lhs.low == rhs.low &&
         lhs.high == rhs.high;
}

}  // namespace

MainWindow::MainWindow(quint16 autoListenPort, QWidget* parent)
  : QMainWindow(parent)
  , windowMenu_(nullptr)
  , deploymentPage_(nullptr)
  , tool1Page_(nullptr)
  , server_(new protocol::VehicleServer(this))
  , router_(new protocol::TopicRouter())
  , launcher_(new launcher::ProcessLauncher(this))
  , embedTimer_(new QTimer(this))
  , client_(new protocol::VehicleClient(this))
  , heartbeatTimer_(new QTimer(this))
  , port_(9201)
  , embeddedWindowId_(0)
  , embedRequested_(true)
  , pendingEmbedPolls_(0)
{
  // 日志功能默认开启：先应用 logging 段并挂上 Qt 消息处理器，后续启动日志
  // 才能进入「导出日志」的后台输出缓冲。main() 也会提前安装一次（幂等）。
  logSettings_ = storage::resolveLogExportSettings();
  storage::RuntimeLog::instance().installQtMessageHandler();
  storage::RuntimeLog::instance().setEnabled(logSettings_.enabled);

  // 标题文字：自绘标题栏显示该文字，同时作为系统任务栏标题。默认
  // 「部署工具」与当前版本号，可用 ant_ui.json 的 display.window_title 覆盖
  // （空值回退默认），见 ui/app_title.h。
  setWindowTitle(ui::resolveWindowTitle());
  // qrc 品牌图用于自绘标题栏与系统任务栏图标，不在软件内部额外显示 logo；
  // 图标来源见 ui/app_icon.h（与 exe 文件图标同一份 resources/logo.ico）。
  setWindowIcon(ant_ui::ui::windowIcon());
  // 需求：使用自绘标题栏，关闭系统原生标题栏与边框；缩放由 nativeEvent 的
  // 边缘命中测试兜底，最小化/最大化/还原/关闭由 WindowTitleBar 实现。
  setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
  resize(1480, 920);
  setMinimumSize(1080, 700);

  // 可现场修改的协议配置：ant_ui.json 的 protocol 段。
  // CLI --protocol-config > --config > 程序目录 > 当前目录 > 用户配置目录。
  QString protocolConfigError;
  const bool protocolConfigOk =
      protocol::ProtocolConfig::load(QCoreApplication::arguments(), &protocolConfigError);
  if (!protocolConfigOk)
  {
    qWarning().noquote() << QStringLiteral("协议配置加载失败，使用内置默认值：%1")
                                .arg(protocolConfigError);
  }
  const auto& protocolConfig = protocol::ProtocolConfig::instance();
  if (protocolConfig.loadedFromFile())
  {
    qInfo().noquote() << QStringLiteral("协议配置：%1").arg(protocolConfig.sourcePath());
  }

  // 旧配置文件（protocol.json/display.json/topics.json）已不再读取：只提示一次，
  // 避免现场误以为改这些文件仍然有效。
  {
    QStringList stale;
    const QStringList legacyNames{QStringLiteral("protocol.json"), QStringLiteral("display.json"),
                                  QStringLiteral("topics.json")};
    for (const QString& name : legacyNames)
    {
      if (protocol::legacyConfigFilePresent(name))
      {
        stale.append(name);
      }
    }
    if (!stale.isEmpty())
    {
      qWarning().noquote() << QStringLiteral("检测到旧配置文件（已不再读取）：%1；请改用 ant_ui.json")
                                  .arg(stale.join(QStringLiteral("、")));
    }
  }

  // 监听端点来自 ant_ui.json 的 protocol.server 段，所以必须等协议配置加载完再读设置。
  loadSettings();

  // 心跳周期/判失联窗口来自 ant_ui.json 的 protocol.heartbeat 段；
  // 默认仍是 2 s / 6 s / 3 s，高延迟现场按文件里的参考值放宽窗口。
  linkHealth_.configure(protocolConfig.heartbeatPeriodMs(),
                        protocolConfig.heartbeatLostAfterMs(),
                        protocolConfig.heartbeatDegradedAfterMs());

  // 协议模式默认 v2（16 字节头/三连接）：v2 是默认标准。
  // 旧 v1 网关不会发 v2 帧，VehicleClient 会立即回退 v1（见同端口三连接方案的
  // “连上就断”修复）；现场也可用 protocol.mode=auto/v1 强制旧行为。
  {
    QSettings settings;
    const QString legacyMode =
        settings.value(QStringLiteral("protocol/mode")).toString().trimmed();
    const bool cliV2 = QCoreApplication::arguments().contains(QStringLiteral("--protocol-v2"));
    QString mode = protocolConfig.loadedFromFile() ? protocolConfig.mode() : legacyMode;
    if (mode.isEmpty() && !protocolConfig.loadedFromFile() &&
        settings.contains(QStringLiteral("protocol/v2")))
    {
      // 旧开关兼容：显式 true/false 时不再探测。
      mode = settings.value(QStringLiteral("protocol/v2")).toBool() ? QStringLiteral("v2")
                                                                   : QStringLiteral("v1");
    }
    if (mode.isEmpty())
    {
      mode = QStringLiteral("v2");  // 默认标准；旧网关自动回退 v1
    }
    if (cliV2)
    {
      mode = QStringLiteral("v2");
    }

    const bool autoProbe = mode.compare(QStringLiteral("auto"), Qt::CaseInsensitive) == 0;
    const bool protocolV2 = mode.compare(QStringLiteral("v1"), Qt::CaseInsensitive) != 0 &&
                            !autoProbe;
    protocolAutoProbe_ = autoProbe;
    client_->setProtocolV2(protocolV2);
    client_->setV2FallbackPolicy(protocolConfig.fallbackToV1(),
                                 protocolConfig.fallbackFailures());
    qInfo().noquote() << QStringLiteral("客户端协议模式：%1")
                             .arg(protocolV2 ? QStringLiteral("v2 三连接")
                                             : (autoProbe ? QStringLiteral("auto（先 v1 探测）")
                                                          : QStringLiteral("v1 单连接")));
  }

  // 话题订阅配置（方案 3 的软件侧入口）：
  //   --topics-config > --config > 程序目录/当前目录/用户目录的 ant_ui.json（topics 段）；
  //   没有配置 = 全收，mode=list 时才在连上网关后下发订阅规则；旧 topics.json 不再读取。
  {
    const QString topicsConfig =
        protocol::TopicFilter::resolvePath(QCoreApplication::arguments());
    if (!topicsConfig.isEmpty())
    {
      QString filterError;
      if (protocol::TopicFilter::loadFile(topicsConfig, &topicFilter_, &filterError))
      {
        topicFilterActive_ = topicFilter_.isList();
        qInfo().noquote() << QStringLiteral("话题订阅配置：%1（mode=%2，%3 条规则）")
                                 .arg(topicsConfig,
                                      topicFilter_.isList() ? QStringLiteral("list")
                                                            : QStringLiteral("all"))
                                 .arg(topicFilter_.rules().size());
      }
      else
      {
        topicFilter_ = protocol::TopicFilter();
        topicFilterActive_ = false;
        qWarning().noquote() << QStringLiteral("话题订阅配置无效，按全收处理：%1")
                                    .arg(filterError);
      }
    }
  }
  // 命令行 --listen 只覆盖端口；监听地址仍取配置（ant_ui.json 的 protocol.server.bind），
  // 免得为了换个测试端口，把只监听指定网卡的配置改成全网卡。
  if (autoListenPort != 0)
  {
    port_ = autoListenPort;
  }

  setupModuleDocks();
  setupProtocolPipeline();

  createTopChrome();
  createMenus();
  updateWindowMenu(currentPageIndex());
  createStatusBar();

  // 主窗口底部状态消息条：锚定整个窗口，抬到底部状态栏上方；
  // 所有模块页共用，不再绑定部署工具页画布。
  messageManager_ = new ui::AntMessageManager(this, this, this);
  messageManager_->setBottomMarginProvider([this]() {
    return (statusBar() != nullptr ? statusBar()->height() : 0) + 12;
  });

  // 上次从车体导入的模型：等第一轮事件循环再恢复，别让 5 MB STL 解析拖慢首帧。
  // 部署页禁用时没有画布可挂模型，连恢复任务都不排。
  if (jsonDeployPage_ != nullptr)
  {
    QTimer::singleShot(0, this, [this]() {
      // 先恢复模型（同步解析 STL），再按车体 ndt_init_pose.yaml 的车体位姿摆车：
      // 还没有 /current_pose 时，启动后也能看到车体模型停在 NDT 初始位置。
      restoreVehicleModel();
#if defined(ANT_UI_DEPLOY_PAGE)
      if (jsonDeployPage_ != nullptr)
      {
        jsonDeployPage_->loadVehicleInitPose();
      }
#endif
    });
  }

  // 启动自动连接：等事件循环起来再连；--connect 已发起连接时这里会自动跳过。
  QTimer::singleShot(0, this, &MainWindow::autoConnectVehicleIfRequested);

  // ---- 客户端模式：笔记本主动连车体网关 ----
  // 收帧信号不再直接进 GUI：VehicleClient 只把 InboundFrame 推进 FrameQueue，
  // 由 IO 线程的 FrameDispatcher 解析后批量投递。
  connect(client_, &protocol::VehicleClient::connectedToPeer, this,
          [this](const QString& host, quint16 port) {
            linkHealth_.reset();
            pendingPings_.clear();
            subscribeSent_ = false;
            cloudTopics_.clear();
            cloudWindowSupported_ = false;
            subscribedCloudTopics_.clear();
            gatewaySupportsDynamicTopics_ = false;
            gatewaySupportsFileService_ = false;
            vehicleLogState_.clear();
            if (perceptionPage_ != nullptr)
            {
              // 感知控制走通道 2，不能只凭通道 1 已连接就认为控制链路就绪。
              refreshPerceptionControlConnected();
              perceptionPage_->setVehicleLinkState(true);
            }
            if (teleopController_ != nullptr)
            {
              teleopController_->setLinkConnected(true);
            }
            // 新链路在收到 pong 之前没有车体配置路径：先回到本机行为。
            applyVehicleSignalConfig(QString(), QString());
            applyVehiclePerceptionConfig(QString());
#if defined(ANT_UI_DEPLOY_PAGE)
            if (jsonDeployPage_ != nullptr)
            {
              jsonDeployPage_->setVehicleLinkState(
                  true, QStringLiteral("%1:%2").arg(vehicleHost_).arg(int(vehiclePort_)));
              jsonDeployPage_->setVehicleFsRoot(QString());
            }
#endif
            if (tool1Page_ != nullptr)
            {
              tool1Page_->resetGateway();
              const protocol::TopicFilter activeFilter = effectiveTopicFilter();
              tool1Page_->setSubscriptionInfo(activeFilter.sourcePath(), activeFilter.isList(),
                                              activeFilter.rules().size(), false);
            }
            if (deploymentPage_ != nullptr) {
              appendCommLogSafe(
                  QStringLiteral("INFO"),
                  QStringLiteral("已连接车体 %1:%2（客户端模式）").arg(host).arg(port));
            }
            qInfo().noquote() << QStringLiteral("已连接车体 %1:%2（客户端模式%3）")
                                     .arg(host)
                                     .arg(port)
                                     .arg(client_->protocolV2() ? QStringLiteral("，v2 三连接")
                                                                : QString());
            // 「日志 → 日志服务器」窗口若已打开/已创建，自动填入已连接的车体 IP。
            if (logServerDialog_ != nullptr)
            {
              logServerDialog_->setConnectedVehicleHost(host);
            }
            protocolUpgradeInFlight_ = false;
            // 连上后立刻 ping 一次，状态栏能马上给出 RTT。
            sendHeartbeat();
            refreshLinkStatus();
            // 未连接提示：连上就关窗、停表并清掉离线标记（下次断开重新提示）。
            if (connectionPrompt_ != nullptr)
            {
              connectionPrompt_->setConnected(true);
            }
#if defined(ANT_UI_DEPLOY_PAGE)
            // 断网期间暂存的改动在这里补传（N4b）。
            if (jsonDeployPage_ != nullptr)
            {
              jsonDeployPage_->retryPendingUploads();
            }
#endif
          });
  connect(client_, &protocol::VehicleClient::disconnectedFromPeer, this, [this]() {
    // 主动“断开并重连新地址”时，旧连接的关闭回调可能晚于新连接建立；
    // 此时客户端已经连上新网关，不能再用旧回调把新链路状态清掉。
    if (client_ != nullptr && client_->connected())
    {
      return;
    }
    // 自动升级 v2 会主动断掉 v1 连接再重建：这不是故障，日志里要说清楚。
    const bool upgrading = protocolUpgradeInFlight_;
    // 错误码要翻译成人话：现场最常问的就是"10060 到底是什么意思"。
    const int socketError = client_ != nullptr ? client_->lastCloseError() : 0;
    const QString reason = describeSocketError(socketError);
    if (upgrading)
    {
      qInfo().noquote() << QStringLiteral("正在升级 v2 三连接，重建链路 %1:%2")
                               .arg(vehicleHost_)
                               .arg(int(vehiclePort_));
    }
    else
    {
      qInfo().noquote() << QStringLiteral("与车体的连接已断开 %1:%2（%3，HP-Socket 错误码 %4）")
                               .arg(vehicleHost_)
                               .arg(int(vehiclePort_))
                               .arg(reason)
                               .arg(socketError);
    }
    linkHealth_.reset();
    gatewaySupportsDynamicTopics_ = false;
    gatewaySupportsFileService_ = false;
    vehicleLogState_.clear();
    subscribeSent_ = false;
    if (perceptionPage_ != nullptr)
    {
      refreshPerceptionControlConnected();
      perceptionPage_->setVehicleLinkState(false);
    }
    if (teleopController_ != nullptr)
    {
      teleopController_->setLinkConnected(false);
    }
    stopVehicleControl(QStringLiteral("link-lost"));
    applyVehicleSignalConfig(QString(), QString());
    if (connectionPrompt_ != nullptr)
    {
      // 断开后立即提示，之后按间隔重复；但自动升级 v2 会主动断链再重建，
      // 这一瞬间的“未连接”不该弹窗（setConnected(true) 只清状态、不弹）。
      connectionPrompt_->setConnected(upgrading);
    }
#if defined(ANT_UI_DEPLOY_PAGE)
    if (jsonDeployPage_ != nullptr)
    {
      jsonDeployPage_->setVehicleLinkState(false);
      jsonDeployPage_->setVehicleFsRoot(QString());
    }
#endif
    // 页面先进入未连接态，再清上报路径：避免断开瞬间还按旧路径发一次感知模板读请求。
    applyVehiclePerceptionConfig(QString());
    if (tool1Page_ != nullptr)
    {
      tool1Page_->resetGateway();
      const protocol::TopicFilter activeFilter = effectiveTopicFilter();
      tool1Page_->setSubscriptionInfo(activeFilter.sourcePath(), activeFilter.isList(),
                                      activeFilter.rules().size(), false);
    }
    if (deploymentPage_ != nullptr) {
      appendCommLogSafe(upgrading ? QStringLiteral("INFO") : QStringLiteral("WARN"),
                        upgrading ? QStringLiteral("升级 v2：正在重建链路")
                                  : QStringLiteral("与车体的连接已断开 %1:%2（%3）")
                                        .arg(vehicleHost_)
                                        .arg(int(vehiclePort_))
                                        .arg(reason));
    }
    refreshLinkStatus();
  });
  connect(client_, &protocol::VehicleClient::protocolError, this, [this](const QString& error) {
    // 控制台也打一份：现场只贴控制台日志时，协议错误是最关键的线索。
    qWarning().noquote() << QStringLiteral("车体链路协议错误：%1").arg(error);
    if (deploymentPage_ != nullptr) {
      appendCommLogSafe(QStringLiteral("ERR"),
                                     QStringLiteral("车体链路协议错误：%1").arg(error));
    }
  });
  connect(client_, &protocol::VehicleClient::protocolDowngraded, this,
          [this](const QString& reason) {
            protocolUpgradeInFlight_ = false;
            qWarning().noquote() << QStringLiteral("车体链路回退：%1").arg(reason);
            appendCommLogSafe(QStringLiteral("WARN"), reason);
            showStatusMessage(reason, 8000);
            refreshLinkStatus();
          });
  // 感知控制 JSON 走通道 2。通道 2 会独立断开/重连（connId 随之改变），
  // 必须让感知控制器同步清理旧会话并重新 hello；只看通道 1 的连接状态不够。
  connect(client_, &protocol::VehicleClient::channelConnectedChanged, this,
          [this](int channel, bool connected) {
            if (channel == static_cast<int>(protocol::Channel::File))
            {
              refreshPerceptionControlConnected();
            }
            else if (channel == static_cast<int>(protocol::Channel::Cloud))
            {
              subscribedCloudTopics_.clear();
              if (!connected && perceptionPage_) perceptionPage_->clearTopicClouds();
              if (connected) sendCloudTopicSubscription();
            }
          });

  // 车体路径帧（content.mode=file）的异步读取器：页面禁用时没有消费者，连对象都不建。
  if (isModulePageEnabled(ui::ModulePage::Deployment))
  {
    remoteFileFetcher_ = std::make_unique<protocol::RemoteFileFetcher>(client_);
  }

  // 点云解析离开 GUI 线程：PCD/PLY 字节在 worker 解析，latest-only 丢旧帧。
  // 只有部署工具页（JSON 编辑器）存在时才创建；禁用页不占线程/内存。
  if (jsonDeployPage_ != nullptr)
  {
    pointCloudWorker_ = new view::PointCloudWorker(this);
    jsonDeployPage_->setPointCloudWorker(pointCloudWorker_);
    connect(pointCloudWorker_, &view::PointCloudWorker::loaded, this,
            [this](quint64, view::PointCloudLoadResult result) {
              if (!result.ok)
              {
                appendCommLogSafe(
                    QStringLiteral("WARN"),
                    QStringLiteral("[%1] 外部点云解析失败：%2")
                        .arg(protocol::errorCodeText(protocol::ErrorCode::CloudParse),
                             result.error));
                return;
              }
              if (jsonDeployPage_ == nullptr)
              {
                return;
              }
              jsonDeployPage_->setExternalPointCloud(result.cloud);
              if (!result.cloud.isEmpty())
              {
                appendCommLogSafe(
                    QStringLiteral("INFO"),
                    QStringLiteral("收到车体外部点云 %1 点（%2%3）")
                        .arg(result.cloud.size())
                        .arg(result.format.isEmpty() ? QStringLiteral("auto") : result.format)
                        .arg(result.skippedPoints > 0
                                 ? QStringLiteral("，忽略 %1 个坏点").arg(result.skippedPoints)
                                 : QString()));
              }
            });
  }

  heartbeatTimer_->setInterval(linkHealth_.pingPeriodMs());
  connect(heartbeatTimer_, &QTimer::timeout, this, &MainWindow::sendHeartbeat);
  if (protocolConfig.heartbeatEnabled())
  {
    heartbeatTimer_->start();
  }
  else
  {
    // 关闭心跳：不发 ping，也不做 pong 超时判定/自动重连。
    // 旧车体不回 pong 时，开着心跳只会每 6 s 被误判断链。
    appendCommLogSafe(
        QStringLiteral("INFO"),
        QStringLiteral("心跳已关闭（ant_ui.json 的 protocol.heartbeat_enabled=false），"
                       "不发 ping、不按心跳判定断链；"
                       "v2 自动升级/订阅/车体文件服务等依赖 pong 的能力位也不可用"));
  }
  connect(server_, &protocol::VehicleServer::clientConnected, this, [this](int id, const QString& peer) {
    serverPeers_.insert(id, peer);
    appendCommLogSafe(QStringLiteral("INFO"),
                                   QStringLiteral("%1 已连接").arg(peer));
    appendCommLogSafe(QStringLiteral("INFO"),
                                   QStringLiteral("连接 ID %1").arg(id));
    updateListenStatus();
  });
  connect(server_, &protocol::VehicleServer::clientDisconnected, this, [this](int id) {
    serverPeers_.remove(id);
    appendCommLogSafe(QStringLiteral("INFO"),
                                   QStringLiteral("连接 ID %1 已断开").arg(id));
    updateListenStatus();
  });
  connect(server_, &protocol::VehicleServer::protocolError, this, [this](int id, const QString& error) {
    appendCommLogSafe(QStringLiteral("ERR"),
                      QStringLiteral("连接 %1 协议错误：%2").arg(id).arg(error));
  });
  connect(server_, &protocol::VehicleServer::statusChanged, this, [this](const QString& text) {
    appendCommLogSafe(QStringLiteral("INFO"), text);
    updateListenStatus();
  });

  connect(launcher_, &launcher::ProcessLauncher::started, this, [this](qint64 pid) {
    pendingInteractiveLaunch_ = false;
    if (deploymentPage_ != nullptr)
    {
      deploymentPage_->setProcessState(QStringLiteral("运行中"), true, pid);
    }
    appendCommLogSafe(QStringLiteral("INFO"),
                      QStringLiteral("已启动：%1 %2（pid %3）")
                          .arg(launchProgram_, launchArguments_.join(QLatin1Char(' ')))
                          .arg(pid));
    embedRequested_ = true;
    pendingEmbedPolls_ = kMaxEmbedPolls;
    embedTimer_->start(kEmbedPollIntervalMs);
  });
  connect(launcher_, &launcher::ProcessLauncher::finished, this, [this](int exitCode, QProcess::ExitStatus) {
    pendingInteractiveLaunch_ = false;
    if (deploymentPage_ != nullptr)
    {
      deploymentPage_->setProcessState(QStringLiteral("已退出(%1)").arg(exitCode), false, 0);
      appendCommLogSafe(QStringLiteral("INFO"),
                                     QStringLiteral("编辑器进程已退出，退出码 %1").arg(exitCode));
    }
    embedTimer_->stop();
    releaseEmbeddedWindow();
    embeddedWindowId_ = 0;
  });
  connect(launcher_, &launcher::ProcessLauncher::outputReceived, this, [this](const QString& text) {
    // 后台输出不依赖部署页是否存在：即使当前构建是工具内嵌版，也先入导出缓冲。
    storage::RuntimeLog::instance().appendRawOutput(text);
    if (deploymentPage_ != nullptr)
    {
      deploymentPage_->appendProcessOutput(text);
    }
  });
  connect(launcher_, &launcher::ProcessLauncher::errorOccurred, this, [this](const QString& text) {
    appendCommLogSafe(QStringLiteral("ERR"), text);
    if (pendingInteractiveLaunch_)
    {
      // 交互启动的异步失败仍给一次明确提示；非交互启动只写日志/状态栏。
      pendingInteractiveLaunch_ = false;
      QMessageBox::warning(this, QStringLiteral("启动编辑器"),
                           QStringLiteral("无法启动 %1：\n%2\n\n请确认已 source ROS 环境。")
                               .arg(launchProgram_, text));
    }
  });

  embedTimer_->setSingleShot(false);
  connect(embedTimer_, &QTimer::timeout, this, &MainWindow::pollForEditorWindow);

  // 启动后立即监听，系统侧可直接下发数据。
  startListening();

  // 启动后显示配置的启动页（ui/start_page，缺省是第一个启用页）。
  showPage(initialPageIndex());

  // 工具已被吸收进本进程（jsonDeployPage_ 非空）：不再自动拉起外部编辑器。
  // 只有在未编入工具源码（退回协议调试页）时才按原逻辑尝试本地启动；
  // 部署页被 display.pages 禁用时 deploymentPage_ 为空，绝不能启动/嵌入编辑器。
  const bool absorbed = jsonDeployPage_ != nullptr;
  const bool hasLocalEditor =
      deploymentPage_ != nullptr && !absorbed &&
      !QStandardPaths::findExecutable(launchProgram_).isEmpty() && !launchArguments_.isEmpty();
  if (hasLocalEditor)
  {
    autoStartEditor();
  }
  else if (deploymentPage_ != nullptr)
  {
    appendCommLogSafe(
        QStringLiteral("INFO"),
        QStringLiteral("未在本机找到 %1，跳过自动启动（工具由远端车体提供）")
            .arg(launchProgram_));
  }

  applyUiTheme();

  // 点击任意窗口（含浮出的模块 Dock）即把它升到最顶层。
  qApp->installEventFilter(this);
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
  if (event == nullptr)
  {
    return QMainWindow::eventFilter(watched, event);
  }

  if (event->type() == QEvent::MouseButtonRelease && logSettings_.enabled)
  {
    recordMouseClick(qobject_cast<QWidget*>(watched), *static_cast<QMouseEvent*>(event));
  }

  // 状态弹窗是主窗口的浮动子控件：页面/Dock 布局变化后重新抬到最上层，
  // 避免关闭按钮被新页面盖住。
  if (statusMessagePopup_ != nullptr && statusMessagePopup_->isVisible() &&
      (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest ||
       event->type() == QEvent::Show))
  {
    statusMessagePopup_->raise();
  }

  // 启动早期的保存成功消息可能在主窗口 show 之前就排队；窗口真正显示后补一次画布锚定，
  // 否则弹窗会停在上一次的“无画布”回退位置（主窗口中心）。
  if (watched == this && event->type() == QEvent::Show && statusMessagePopup_ != nullptr)
  {
    statusMessagePopup_->setAnchorWidget(statusMessageCanvas());
  }

  // 关闭浮出的模块 Dock 时不要隐藏它，而是自动拖回主窗口。
  // 否则该页会消失，若恰好是最后一个可见页，主窗口将没有任何可见内容。
  if (event->type() == QEvent::Close && !shuttingDown_)
  {
    auto* dock = qobject_cast<QDockWidget*>(watched);
    if (dock != nullptr && moduleDocks_.contains(dock))
    {
      event->ignore();
      restoreDock(dock);
      return true;  // 吃掉关闭事件，避免窗口被隐藏
    }
  }

  if (event->type() == QEvent::MouseButtonPress)
  {
    // 有弹出菜单/下拉框展开时不要动窗口层级：对 popup 调 activateWindow
    // 会让它失活，可能导致菜单在鼠标释放前就关掉。
    if (QApplication::activePopupWidget() == nullptr)
    {
      QWidget* widget = qobject_cast<QWidget*>(watched);
      QWidget* top = widget != nullptr ? widget->topLevelWidget() : nullptr;
      const bool popup = top != nullptr &&
                         (top->windowType() == Qt::Popup ||
                          top->windowType() == Qt::ToolTip);
      // 这里**不能**用 isActiveWindow() 做前置判断：窗口可能仍是活动窗口，
      // 只是被其它程序的窗口遮挡，此时点击必须把它抬到最上层。
      // 对已经是顶层的窗口重复 raise 是廉价且无副作用的。
      if (top != nullptr && !popup && top->isWindow() && top->isVisible())
      {
        top->raise();
        top->activateWindow();
      }
    }
  }
  return QMainWindow::eventFilter(watched, event);
}

void MainWindow::restoreDock(QDockWidget* dock)
{
  if (dock == nullptr)
  {
    return;
  }
  if (dock->isFloating())
  {
    dock->setFloating(false);
  }
  dock->show();
  dock->raise();
  ensureVisiblePage();

  // 关闭的是浮出窗口时，用户正在看的是它，要保证主窗口回到前台。
  raise();
  activateWindow();
  refreshWindowMenu();
}

void MainWindow::ensureVisiblePage()
{
  // 中央控件是隐藏的，若所有模块 Dock 都不可见，主窗口会塌缩成
  // 几乎没有内容的小窗，看起来就像"窗口不见了"。此处兜底显示第一个
  // 按配置启用的页；display.pages 保证至少有一页启用。
  for (QDockWidget* dock : moduleDocks_)
  {
    if (dock != nullptr && dock->isVisible())
    {
      return;
    }
  }
  const int firstVisible = firstVisiblePageIndex();
  if (firstVisible >= 0 && firstVisible < moduleDocks_.size() &&
      moduleDocks_.at(firstVisible) != nullptr)
  {
    moduleDocks_.at(firstVisible)->show();
    moduleDocks_.at(firstVisible)->raise();
  }
}

void MainWindow::closeEvent(QCloseEvent* event)
{
  // 置位后在 eventFilter 中不再拦截 Dock 的 Close，避免退出过程中
  // 对正在销毁的窗口调用 raise/activateWindow。
  shuttingDown_ = true;
  if (vehicleLogProgress_)
  {
    if (vehicleLogProgress_->isActive())
    {
      vehicleLogReceiver_->cancel();
    }
    vehicleLogProgress_->hide();
  }

  // 日志服务器窗口是独立顶层窗口且 WA_DeleteOnClose：不显式关它，主窗口关闭后
  // 它仍是最后一个可见窗口，QApplication 不会退出（用户感知为“关闭程序卡住”），
  // 在途 QNetworkReply/定时器也会继续占用资源。这里先关它，析构里 abort 全部 reply。
  if (logServerDialog_ != nullptr)
  {
    logServerDialog_->close();
  }

  // 关窗后不再按间隔弹「未连接车体」提示（停表 + 关窗）。
  if (connectionPrompt_ != nullptr)
  {
    connectionPrompt_->stop();
  }

  // 异步停止编辑器：ProcessLauncher 只发 terminate + 3 s kill 定时器，不在 GUI 等待；
  // 若关闭时仍未退出，析构阶段 ProcessLauncher 再兜底等待。
  stopEditor();
  // 关窗前先退出点动并补一帧零，避免最后一个 20 Hz 帧之后车体继续滑行。
  stopVehicleControl(QStringLiteral("shutdown"));
  shutdownProtocolPipeline();
  if (server_ != nullptr)
  {
    server_->stop();
  }
  QMainWindow::closeEvent(event);
}

MainWindow::~MainWindow()
{
  vehicleLogReceiver_.reset();
  // 先等缓存 worker 结束：worker 完成时会 queued 回窗口。此时事件循环已不再处理，
  // waitForDone 返回后由 Qt 在对象销毁时清理这些事件，避免 post 到半析构对象。
  fileCachePool_.waitForDone();

  // 子对象析构顺序不可控（Dock 内的页面先于 launcher_/server_ 销毁），
  // 必须先断开所有回调，否则子对象析构中重发的信号会访问已销毁的 deploymentPage_。
  // qApp 的生命周期长于本窗口，必须先摘掉应用级事件过滤器，
  // 否则退出时 qApp 会向已销毁的 this 派发事件。
  if (qApp != nullptr)
  {
    qApp->removeEventFilter(this);
  }

  // 先停点动：控制器析构时也会补零，但这里先把页面/状态栏同步掉。
  if (teleopController_ != nullptr)
  {
    teleopController_->stop(QStringLiteral("shutdown"));
    teleopController_.reset();
  }

  disconnect(launcher_, nullptr, this, nullptr);
  disconnect(server_, nullptr, this, nullptr);
  disconnect(embedTimer_, nullptr, this, nullptr);

  stopEditor();
  shutdownProtocolPipeline();
  if (server_ != nullptr)
  {
    server_->stop();
  }
  deploymentPage_ = nullptr;

  delete router_;
  router_ = nullptr;
}

void MainWindow::loadSettings()
{
  QSettings settings;
  // 监听端点优先级：ant_ui.json 的 protocol.server 段 > QSettings（「监听设置」里上次改的值）
  // > 内置默认 0.0.0.0:9201。
  // 配置文件优先：换机器/换网段只改 ant_ui.json，不会被上一台机器留在 QSettings
  // 里的地址带偏；没有配置文件或文件里没写 server 段时仍按 QSettings 走，
  // 旧安装的行为不变。
  bindAddress_ =
      settings.value(QStringLiteral("network/bind"), QStringLiteral("0.0.0.0")).toString();
  port_ = static_cast<quint16>(settings.value(QStringLiteral("network/port"), 9201).toUInt());

  const auto& protocolConfig = protocol::ProtocolConfig::instance();
  if (protocolConfig.hasServerSection())
  {
    // 生产用途是「笔记本连车体」：默认监听全部网卡，否则远端桥接进程
    // 连不进来（127.0.0.1 只接受本机连接）。
    bindAddress_ = protocolConfig.serverBind();
    port_ = protocolConfig.serverPort();
    serverAdvertiseIp_ = protocolConfig.serverAdvertiseIp();
    qInfo().noquote() << QStringLiteral("监听端点取自 %1：%2:%3%4")
                             .arg(protocolConfig.sourcePath().isEmpty()
                                      ? QStringLiteral("配置")
                                      : protocolConfig.sourcePath())
                             .arg(bindAddress_)
                             .arg(port_)
                             .arg(serverAdvertiseIp_.isEmpty()
                                      ? QString()
                                      : QStringLiteral("（对外显示 %1）").arg(serverAdvertiseIp_));
  }

  const QList<launcher::LaunchPreset> presets = launcher::defaultPresets();
  launchProgram_ = settings.value(QStringLiteral("launcher/program"), presets.first().program).toString();
  launchArguments_ = settings.value(QStringLiteral("launcher/arguments"), presets.first().arguments)
                         .toStringList();
}

void MainWindow::saveSettings()
{
  QSettings settings;
  settings.setValue(QStringLiteral("network/bind"), bindAddress_);
  settings.setValue(QStringLiteral("network/port"), port_);
  settings.setValue(QStringLiteral("launcher/program"), launchProgram_);
  settings.setValue(QStringLiteral("launcher/arguments"), launchArguments_);
}

bool MainWindow::startListening()
{
  QString error;
  if (!server_->start(bindAddress_, port_, &error))
  {
    if (deploymentPage_ != nullptr)
    {
      appendCommLogSafe(QStringLiteral("ERR"), error);
      deploymentPage_->setListenState(QStringLiteral("监听失败"), false, 0);
    }
    updateListenStatus();
    return false;
  }
  updateListenStatus();
  return true;
}

QString MainWindow::describeEndpoint() const
{
  if (server_ == nullptr || !server_->listening())
  {
    return QStringLiteral("未监听");
  }
  const QString bind = server_->bindAddress();
  const quint16 port = server_->port();

  // 监听 0.0.0.0 时显示配置里写明的对外 IP；没写才探测本机网卡，
  // 便于把 IP:端口 直接告诉车体侧的工具开发方。
  if (bind == QStringLiteral("0.0.0.0") || bind.isEmpty())
  {
    const QString lanIp = serverAdvertiseIp_.isEmpty() ? firstLocalIPv4() : serverAdvertiseIp_;
    if (!lanIp.isEmpty())
    {
      return QStringLiteral("监听 %1:%2（全部网卡）").arg(lanIp).arg(port);
    }
    return QStringLiteral("监听 0.0.0.0:%1（未找到可用网卡）").arg(port);
  }
  return QStringLiteral("监听 %1:%2").arg(bind).arg(port);
}

void MainWindow::updateListenStatus()
{
  // 服务端监听信息不再占用状态栏（默认用法是客户端连车体）：
  // 这里只把状态同步给部署页，完整信息在「工具1」页的监听设置里按需查询。
  const QString text = describeEndpoint();

  // 控制台也留一条：现场只贴日志时，"到底监听在哪个 IP"是最关键的信息，
  // 尤其是自动探测网卡选错（WSL/虚拟网卡）的时候。
  qInfo().noquote() << QStringLiteral("服务端：%1（配置绑定 %2:%3，客户端 %4 个）")
                           .arg(text)
                           .arg(bindAddress_)
                           .arg(int(port_))
                           .arg(server_->clientCount());

  if (deploymentPage_ != nullptr)
  {
    deploymentPage_->setListenState(text, server_->listening(), server_->clientCount());
  }
  if (tool1Page_ != nullptr)
  {
    tool1Page_->setServerState(text, server_->listening(), server_->clientCount());
  }
}

void MainWindow::connectToVehicle()
{
  QSettings settings;
  const QString lastHost =
      settings.value(QStringLiteral("link/vehicleHost"), QStringLiteral("192.168.1.100")).toString();
  const int lastPort = settings.value(QStringLiteral("link/vehiclePort"), 9100).toInt();

  bool ok = false;
  const QString host = QInputDialog::getText(
      this, QStringLiteral("连接IP"),
      QStringLiteral("车体 IP 地址（或主机名）\n默认端口 9100"),
      QLineEdit::Normal, lastHost, &ok);
  if (!ok || host.trimmed().isEmpty())
  {
    return;
  }
  const int port = QInputDialog::getInt(this, QStringLiteral("连接IP"),
                                        QStringLiteral("端口"), lastPort, 1024, 65535, 1, &ok);
  if (!ok)
  {
    return;
  }

  // 已连接时换地址：VehicleClient::startAutoReconnect 在连接中会直接返回，
  // 必须先显式退出旧连接，否则界面地址变了、实际仍连在旧网关上。
  if (client_ != nullptr && client_->connected())
  {
    const auto answer = QMessageBox::question(
        this, QStringLiteral("连接IP"),
        QStringLiteral("当前已连接 %1:%2。\n是否断开当前连接并连接新地址？")
            .arg(vehicleHost_)
            .arg(int(vehiclePort_)),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
    {
      return;
    }
    disconnectFromVehicle();
  }

  beginVehicleConnection(host.trimmed(), static_cast<quint16>(port), true);
}

bool MainWindow::connectToEndpoint(const QString& endpoint)
{
  const QStringList parts = endpoint.trimmed().split(QLatin1Char(':'));
  if (parts.size() != 2 || parts.at(0).isEmpty())
  {
    qWarning().noquote() << QStringLiteral("--connect 需要 host:port 形式，收到：%1")
                                .arg(endpoint);
    return false;
  }
  bool ok = false;
  const int port = parts.at(1).toInt(&ok);
  if (!ok || port <= 0 || port > 65535)
  {
    qWarning().noquote() << QStringLiteral("--connect 端口非法：%1").arg(parts.at(1));
    return false;
  }

  vehicleHost_ = parts.at(0);
  vehiclePort_ = static_cast<quint16>(port);
  linkHealth_.reset();
  pendingPings_.clear();
  client_->startAutoReconnect(vehicleHost_, vehiclePort_);
  refreshLinkStatus();
  qInfo().noquote() << QStringLiteral("正在连接车体 %1:%2")
                           .arg(vehicleHost_).arg(int(vehiclePort_));
  return true;
}

bool MainWindow::ensureVehicleConnected()
{
  if (client_ != nullptr && client_->connected())
  {
    return true;
  }
  QMessageBox::information(
      this, QStringLiteral("车体文件"),
      QStringLiteral("尚未连接车体。\n请先使用「车体文件 → 连接IP…」建立连接。"));
  return false;
}

view::RemoteVehicleFs* MainWindow::vehicleFileSystem()
{
  if (!vehicleFs_)
  {
    vehicleFs_.reset(new ant_ui::view::RemoteVehicleFs(client_));
  }
  return vehicleFs_.get();
}

void MainWindow::applyVehicleSignalConfig(const QString& outputs, const QString& constraints)
{
  const QString nextOutputs = outputs.trimmed();
  const QString nextConstraints = constraints.trimmed();
  const bool complete = !nextOutputs.isEmpty() && !nextConstraints.isEmpty();
  const QString resolvedOutputs = complete ? nextOutputs : QString();
  const QString resolvedConstraints = complete ? nextConstraints : QString();
  const bool changed = resolvedOutputs != vehicleSignalOutputs_ ||
                       resolvedConstraints != vehicleSignalConstraints_;
  vehicleSignalOutputs_ = resolvedOutputs;
  vehicleSignalConstraints_ = resolvedConstraints;
  if (changed && complete)
  {
    appendCommLogSafe(QStringLiteral("INFO"),
                      QStringLiteral("车体配置路径：%1；%2")
                          .arg(vehicleSignalOutputs_, vehicleSignalConstraints_));
  }
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ != nullptr)
  {
    jsonDeployPage_->setVehicleSignalConfig(vehicleSignalOutputs_, vehicleSignalConstraints_);
  }
#endif
}

void MainWindow::applyVehiclePerceptionConfig(const QString& path)
{
  const QString next = path.trimmed();
  const bool changed = next != vehiclePerceptionConfigPath_;
  vehiclePerceptionConfigPath_ = next;
  if (changed && !next.isEmpty())
  {
    appendCommLogSafe(QStringLiteral("INFO"),
                      QStringLiteral("车体感知配置模板：%1").arg(next));
  }
  if (perceptionPage_ != nullptr)
  {
    // pong 上报的是 runtime.yaml 的绝对路径；感知配置包按它的父目录管理整个
    // perception 目录（未上报时页面退回 ~/work/workspace/config/perception）。
    perceptionPage_->setVehiclePerceptionConfigPath(
        vehiclePerceptionConfigPath_.isEmpty()
            ? view::ConfigStore::value(QStringLiteral("perception_profile_vehicle_path"))
            : vehiclePerceptionConfigPath_);
  }
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ != nullptr)
  {
    jsonDeployPage_->setVehiclePerceptionConfig(vehiclePerceptionConfigPath_);
  }
#endif
}

QString MainWindow::downloadVehicleFileToCache(const QString& remotePath, QString* error)
{
  if (error != nullptr)
  {
    error->clear();
  }
  if (remotePath.trimmed().isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("未选择车体文件");
    }
    return {};
  }

  QApplication::setOverrideCursor(Qt::WaitCursor);
  QString readError;
  const QByteArray content = vehicleFileSystem()->read(remotePath, &readError);
  QApplication::restoreOverrideCursor();

  if (!readError.isEmpty())
  {
    if (error != nullptr)
    {
      *error = readError;
    }
    return {};
  }
  if (content.isEmpty())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("车体文件为空：%1").arg(remotePath);
    }
    return {};
  }
  return cacheVehicleFileContent(remotePath, content, error);
}

QString MainWindow::cacheVehicleFileContent(const QString& remotePath,
                                            const QByteArray& content, QString* error)
{
  // 同步版本只给测试/遗留调用；生产导入走 cacheVehicleFileContentAsync。
  QString suffix = QFileInfo(remotePath).suffix().toLower();
  if (suffix.isEmpty())
  {
    suffix = QStringLiteral("bin");
  }
  const QString cacheRoot =
      QDir(cacheRootPath()).filePath(QStringLiteral("vehicle-files"));
  return writeCachedContent(cacheRoot, suffix, content, error);
}

void MainWindow::cacheVehicleFileContentAsync(
    const QString& remotePath, QByteArray content,
    std::function<void(const QString& localPath, const QString& error)> callback)
{
  if (!callback) return;
  if (content.isEmpty())
  {
    callback({}, QStringLiteral("车体文件为空：%1").arg(remotePath));
    return;
  }

  QString suffix = QFileInfo(remotePath).suffix().toLower();
  if (suffix.isEmpty())
  {
    suffix = QStringLiteral("bin");
  }
  const QString cacheRoot =
      QDir(cacheRootPath()).filePath(QStringLiteral("vehicle-files"));

  // 单线程即可：哈希/写盘是 IO+CPU 串行任务，避免多个大文件同时占内存/带宽。
  fileCachePool_.setMaxThreadCount(1);
  fileCachePool_.start(new VehicleFileCacheTask(this, cacheRoot, suffix, std::move(content),
                                                std::move(callback)));
}

void MainWindow::downloadVehicleFileToCacheAsync(
    const QString& remotePath,
    std::function<void(const QString& localPath, const QString& error)> callback)
{
  if (!callback) return;
  if (remotePath.trimmed().isEmpty())
  {
    callback({}, QStringLiteral("未选择车体文件"));
    return;
  }

  QPointer<MainWindow> guard(this);
  vehicleFileSystem()->readAsync(
      remotePath,
      [guard, remotePath, callback = std::move(callback)](bool ok, const QByteArray& content,
                                                          const QString& error) mutable {
        if (!guard || guard->shuttingDown_) return;
        if (!ok)
        {
          callback({}, error);
          return;
        }
        if (content.isEmpty())
        {
          callback({}, QStringLiteral("车体文件为空：%1").arg(remotePath));
          return;
        }
        // 哈希/落盘移出 GUI：worker 完成后 queued 回调到主线程。
        guard->cacheVehicleFileContentAsync(
            remotePath, content,
            [guard, callback = std::move(callback)](const QString& localPath,
                                                    const QString& cacheError) {
              if (!guard || guard->shuttingDown_) return;
              callback(localPath, localPath.isEmpty() ? cacheError : QString());
            });
      });
}

void MainWindow::viewVehicleFiles()
{
  if (!ensureVehicleConnected())
  {
    return;
  }
  if (vehicleFileBusy_)
  {
    showStatusMessage(QStringLiteral("正在读取车体文件，请稍候…"), 3000);
    return;
  }

  QSettings settings;
  ui::VehicleFileBrowserDialog dialog(
      vehicleFileSystem(), ui::VehicleFileBrowserDialog::Purpose::Browse,
      settings.value(QStringLiteral("link/vehicleFileDir")).toString(), this);
  dialog.exec();
  settings.setValue(QStringLiteral("link/vehicleFileDir"), dialog.currentDirectory());
}

void MainWindow::importFromVehicle(VehicleImportKind kind)
{
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ == nullptr)
  {
    const QString reason =
        isModulePageEnabled(ui::ModulePage::Deployment)
            ? QStringLiteral("当前构建未包含部署工具页，无法导入。")
            : QStringLiteral("部署工具页已按 display.pages 禁用，无法导入。");
    QMessageBox::information(this, QStringLiteral("导入"), reason);
    return;
  }
#else
  Q_UNUSED(kind);
  QMessageBox::information(this, QStringLiteral("导入"),
                           QStringLiteral("当前构建未包含部署工具页，无法导入。"));
  return;
#endif

  if (!ensureVehicleConnected())
  {
    return;
  }
  if (vehicleFileBusy_)
  {
    showStatusMessage(QStringLiteral("正在读取车体文件，请稍候…"), 3000);
    return;
  }

  const auto purpose =
      kind == VehicleImportKind::Map
          ? ui::VehicleFileBrowserDialog::Purpose::ImportMap
          : (kind == VehicleImportKind::Model
                 ? ui::VehicleFileBrowserDialog::Purpose::ImportModel
                 : ui::VehicleFileBrowserDialog::Purpose::ImportPointCloud);

  QSettings settings;
  // 模型单独记目录：点云/地图常停在 MAPS 下，共用上次目录会让“第一次导入模型”
  // 打开一个没有 .stl 的目录，看起来像找不到文件。模型未记过目录时默认进 PARAM
  // （车体统一布局 ~/work/PARAM，fs_root 覆盖 ~/work 时相对路径即 PARAM）。
  const bool forModel = kind == VehicleImportKind::Model;
  const QString initialDirectory =
      forModel ? view::vehicleModelInitialDirectory(
                     settings.value(QStringLiteral("link/vehicleModelDir")).toString())
               : settings.value(QStringLiteral("link/vehicleFileDir")).toString();
  ui::VehicleFileBrowserDialog dialog(vehicleFileSystem(), purpose, initialDirectory, this);
  const int result = dialog.exec();
  if (forModel)
  {
    // 取消也要记住：下次从同一个车体目录继续找模型。
    settings.setValue(QStringLiteral("link/vehicleModelDir"), dialog.currentDirectory());
  }
  else
  {
    settings.setValue(QStringLiteral("link/vehicleFileDir"), dialog.currentDirectory());
  }
  if (result != QDialog::Accepted)
  {
    return;
  }

  const QString remotePath = dialog.importPath();
  if (kind != VehicleImportKind::Map && remotePath.isEmpty())
  {
    QMessageBox::warning(this, QStringLiteral("导入失败"), QStringLiteral("未选择车体文件。"));
    return;
  }

#if defined(ANT_UI_DEPLOY_PAGE)
  switch (kind)
  {
    case VehicleImportKind::Map:
    {
      if (jsonDeployPage_->isDirty() || jsonDeployPage_->hasPendingUploads())
      {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("导入地图"),
            QStringLiteral("当前地图有未保存或未回传的改动，导入会替换当前编辑内容。\n"
                           "是否继续？"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes)
        {
          return;
        }
      }

      // 导入大图可能超过 4s：给进度提示更长的显示时间，完成后的结果消息会随后出现。
      // 车体文件浏览器现在也允许选 .zip：按后缀分派「地图压缩包」与「六文件目录」。
      const bool archive =
          remotePath.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive);
      const QString shownPath = remotePath.isEmpty() ? QStringLiteral("（根目录）") : remotePath;
      showStatusMessage(archive ? QStringLiteral("正在从车体导入地图压缩包…")
                                : QStringLiteral("正在从车体导入地图…"),
                        8000);
      vehicleFileBusy_ = true;
      QPointer<MainWindow> guard(this);
      const auto finish = [guard, shownPath, archive](bool ok, const QString& error) {
        if (!guard) return;
        guard->vehicleFileBusy_ = false;
        if (!ok)
        {
          guard->clearStatusMessage();
          QMessageBox::warning(guard,
                               archive ? QStringLiteral("导入地图压缩包失败")
                                       : QStringLiteral("导入地图失败"),
                               error);
          return;
        }
        const int deploymentIndex = ui::modulePageIndex(ui::ModulePage::Deployment);
        const bool deploymentVisible = guard->isModulePageEnabled(deploymentIndex);
        if (deploymentVisible)
        {
          guard->showPage(deploymentIndex);
        }
        const QString hiddenNote =
            deploymentVisible ? QString()
                              : QStringLiteral("（部署工具页已按 display.pages 禁用）");
        const QString text =
            archive
                ? QStringLiteral("已从车体导入地图压缩包：%1%2").arg(shownPath, hiddenNote)
                : QStringLiteral("已从车体导入地图：%1%2").arg(shownPath, hiddenNote);
        guard->appendCommLogSafe(QStringLiteral("INFO"), text);
        guard->showStatusMessage(text, 5000);
      };
      if (archive)
      {
        jsonDeployPage_->openZipFromVehicleAsync(vehicleFileSystem(), remotePath, finish);
      }
      else
      {
        jsonDeployPage_->openFromVehicleAsync(vehicleFileSystem(), remotePath, finish);
      }
      break;
    }
    case VehicleImportKind::Model:
    {
      QPointer<MainWindow> guard(this);
      vehicleFileBusy_ = true;
      downloadVehicleFileToCacheAsync(
          remotePath,
          [guard, remotePath](const QString& localPath, const QString& error) {
            if (!guard) return;
            if (localPath.isEmpty())
            {
              guard->vehicleFileBusy_ = false;
              QMessageBox::warning(guard, QStringLiteral("导入模型失败"), error);
              return;
            }
            QString importError;
            const bool imported = guard->jsonDeployPage_->importVehicleModelFile(
                localPath, &importError, QFileInfo(remotePath).fileName());
            // STL 解析是同步的：等它结束再放行下一次导入。
            guard->vehicleFileBusy_ = false;
            if (!imported)
            {
              QMessageBox::warning(guard, QStringLiteral("导入模型失败"), importError);
              return;
            }
            guard->appendCommLogSafe(
                QStringLiteral("INFO"),
                QStringLiteral("已从车体导入模型：%1").arg(remotePath));
            guard->showStatusMessage(
                QStringLiteral("已从车体导入模型：%1").arg(remotePath), 5000);
            // 记住这次车体模型：重启后直接从本地缓存恢复，不用再手动找一次。
            guard->rememberVehicleModel(remotePath, localPath);
            if (guard->perceptionPage_ != nullptr)
            {
              guard->perceptionPage_->reloadVehicleModelFromSettings();
            }
          });
      break;
    }
    case VehicleImportKind::PointCloud:
    {
      QPointer<MainWindow> guard(this);
      vehicleFileBusy_ = true;
      // 页面负责从车体读取点云 + 同目录/固定目录的 map_transforms.yaml 偏移配置；
      // 主窗口只保留忙碌状态与日志/状态栏提示。
      jsonDeployPage_->importVehiclePointCloudAsync(
          remotePath,
          [guard, remotePath](bool ok, const QString& importError) {
            if (!guard) return;
            // 点云解析 worker 完成后才放行下一次导入。
            guard->vehicleFileBusy_ = false;
            if (!ok)
            {
              QMessageBox::warning(guard, QStringLiteral("导入点云失败"), importError);
              return;
            }
            guard->appendCommLogSafe(
                QStringLiteral("INFO"),
                QStringLiteral("已从车体导入点云/点云图：%1").arg(remotePath));
            guard->showStatusMessage(
                QStringLiteral("已从车体导入点云/点云图：%1").arg(remotePath), 5000);
          });
      break;
    }
  }
#else
  Q_UNUSED(remotePath);
#endif
}

QString MainWindow::choosePerceptionBundleVehiclePath(bool save, const QString& suggested)
{
  view::RemoteVehicleFs* fs = vehicleFileSystem();
  if (fs == nullptr)
  {
    return {};
  }
  QSettings settings;
  const QString directoryKey = QStringLiteral("perception/lastBundleVehicleDirectory");
  QString initial = settings.value(directoryKey).toString();
  if (initial.isEmpty())
  {
    initial = settings.value(QStringLiteral("link/vehicleFileDir")).toString();
  }

  const ui::VehicleFileBrowserDialog::Purpose purpose =
      save ? ui::VehicleFileBrowserDialog::Purpose::SavePerceptionBundle
           : ui::VehicleFileBrowserDialog::Purpose::ImportPerceptionBundle;
  ui::VehicleFileBrowserDialog dialog(fs, purpose, initial, this);
  if (dialog.exec() != QDialog::Accepted)
  {
    return {};
  }
  const QString chosen = dialog.importPath();
  settings.setValue(directoryKey, save ? chosen : dialog.currentDirectory());
  if (!save)
  {
    return chosen;
  }

  QString defaultName = QFileInfo(suggested).fileName();
  if (defaultName.isEmpty() || defaultName == QStringLiteral(".") ||
      defaultName == QStringLiteral(".."))
  {
    defaultName = QStringLiteral("perception.zip");
  }
  return promptVehicleZipPath(chosen, QStringLiteral("导出感知配置包到车体"), defaultName);
}

QString MainWindow::promptVehicleZipPath(const QString& directory, const QString& title,
                                        const QString& suggestedName)
{
  const QString shownDirectory = directory.isEmpty()
                                     ? QStringLiteral("车体 fs_root 根目录")
                                     : QStringLiteral("vehicle:/%1").arg(directory);
  bool ok = false;
  const QString typed = QInputDialog::getText(
      this, title, QStringLiteral("文件名（保存到 %1）：").arg(shownDirectory), QLineEdit::Normal,
      storage::ensureLogArchiveSuffix(suggestedName), &ok);
  if (!ok)
  {
    return {};
  }
  QString name = typed.trimmed();
  name.replace(QLatin1Char('/'), QLatin1Char('_'));
  name.replace(QLatin1Char('\\'), QLatin1Char('_'));
  if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral(".."))
  {
    return {};
  }
  name = storage::ensureLogArchiveSuffix(name);
  return directory.isEmpty() ? name : directory + QLatin1Char('/') + name;
}

void MainWindow::rememberVehicleModel(const QString& remotePath, const QString& localPath)
{
  const QString remote = remotePath.trimmed();
  const QString local = localPath.trimmed();
  if (remote.isEmpty() || local.isEmpty())
  {
    return;
  }

  view::VehicleModelRecord record;
  record.remotePath = remote;
  record.localPath = local;
  record.displayName = QFileInfo(remote).fileName();

  QSettings settings;
  view::saveVehicleModelRecord(settings, record);
  // 模型所在车体目录也记下来：下次“导入 → 模型…”直接落在 PARAM（或模型所在子目录）。
  settings.setValue(QStringLiteral("link/vehicleModelDir"),
                    view::vehicleModelDirectoryOf(remote));

  appendCommLogSafe(
      QStringLiteral("INFO"),
      QStringLiteral("已记住车体模型：%1（下次启动自动恢复）").arg(record.displayName));
}

void MainWindow::restoreVehicleModel()
{
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ == nullptr)
  {
    return;
  }

  // 默认 png 模式不使用 STL：既不解析缓存，也不产生“缓存缺失/恢复失败”告警。
  // QSettings 记录保留，之后把 vehicle_display_mode 改回 stl 重启仍能恢复。
  const view::VehicleDisplayMode displayMode = view::parseVehicleDisplayMode(
      view::ConfigStore::value(view::vehicleDisplayModeConfigKey(), QStringLiteral("png")));
  if (displayMode == view::VehicleDisplayMode::Png)
  {
    return;
  }

  QSettings settings;
  view::VehicleModelRecord record = view::loadVehicleModelRecord(settings);
  if (record.remotePath.isEmpty() && record.localPath.isEmpty())
  {
    return;
  }
  const QString name =
      record.displayName.isEmpty() ? record.remotePath : record.displayName;

  if (!view::isUsableVehicleModelCache(record.localPath))
  {
    // 缓存被清理/换机：不弹模态框，也不自动重下；保留车体路径供浏览器定位。
    record.localPath.clear();
    view::saveVehicleModelRecord(settings, record);
    appendCommLogSafe(
        QStringLiteral("WARN"),
        QStringLiteral("上次的车体模型本地缓存已不存在：%1；"
                       "请用「车体文件 → 导入 → 模型…」重新导入（默认目录 PARAM）")
            .arg(name));
    vehicleModelHintShown_ = true;
    return;
  }

  QString importError;
  if (!jsonDeployPage_->importVehicleModelFile(record.localPath, &importError,
                                               record.displayName))
  {
    record.localPath.clear();
    view::saveVehicleModelRecord(settings, record);
    appendCommLogSafe(QStringLiteral("WARN"),
                      QStringLiteral("恢复上次车体模型失败：%1（%2）；请重新导入")
                          .arg(name, importError));
    vehicleModelHintShown_ = true;
    return;
  }

  appendCommLogSafe(QStringLiteral("INFO"),
                    QStringLiteral("已恢复上次车体模型：%1（车体：%2）")
                        .arg(name, record.remotePath));
  if (perceptionPage_ != nullptr)
  {
    perceptionPage_->reloadVehicleModelFromSettings();
  }
#else
  // 未编入部署工具页时没有画布可设模型，保持空操作（菜单导入同样会提示不可用）。
#endif
}

void MainWindow::disconnectFromVehicle()
{
  disconnectFromVehicleInternal(QStringLiteral("已退出车体连接"));
}

void MainWindow::disconnectFromVehicleInternal(const QString& statusText)
{
  if (client_ != nullptr)
  {
    client_->disconnectFromPeer();
  }
  linkHealth_.reset();
  pendingPings_.clear();
  gatewaySupportsDynamicTopics_ = false;
  gatewaySupportsFileService_ = false;
  vehicleLogState_.clear();
  subscribeSent_ = false;
  vehicleHost_.clear();
  vehiclePort_ = 0;
  refreshLinkStatus();
  appendCommLogSafe(QStringLiteral("INFO"),
                    QStringLiteral("[ui] 已退出车体连接"));
  if (!statusText.isEmpty())
  {
    showStatusMessage(statusText, 4000);
  }
}

void MainWindow::sendHeartbeat()
{
  // 总开关关闭：定时器本就没启动，这里兜住任何直接调用（如调试/后续菜单开关）。
  if (!protocol::ProtocolConfig::instance().heartbeatEnabled())
  {
    return;
  }

  // 未连接时不发心跳：断线重连由 VehicleClient 自己的退避定时器负责，
  // 这里再发只会每 2 s 刷一条 "heartbeat send failed: 尚未连接远端"，
  // 既没用又掩盖真正的错误。
  if (!client_->connected())
  {
    return;
  }

  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  const quint32 seq = nextPingSeq_++;

  QJsonObject content;
  content.insert(QStringLiteral("seq"), static_cast<double>(seq));
  content.insert(QStringLiteral("ts_ms"), static_cast<double>(now));

  QJsonObject envelope;
  envelope.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/link"));
  envelope.insert(QStringLiteral("op"), QStringLiteral("ping"));
  envelope.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/Ping"));
  envelope.insert(QStringLiteral("content"), content);

  const QByteArray body = QJsonDocument(envelope).toJson(QJsonDocument::Compact);
  QString error;
  if (!client_->sendFrame(body, 0, &error))
  {
    // 发送失败通常意味着连接已断：交给 LinkHealth 的窗口判定与自动重连处理，
    // 这里只记一次调试日志，避免每 2 s 刷一条错误。
    qDebug().noquote() << QStringLiteral("heartbeat send failed: %1").arg(error);
    refreshLinkStatus();
    return;
  }

  pendingPings_[seq] = now;
  linkHealth_.onPingSent(now);

  // 只保留“判定窗口内”的未应答 ping，防止断链期间无限增长。
  // 窗口越长（高延迟配置）需要的在途记录越多；至少留 8 个。
  const int pingPeriod = linkHealth_.pingPeriodMs() > 0 ? linkHealth_.pingPeriodMs() : 1;
  const int windowPings = linkHealth_.timeoutMs() / pingPeriod + 2;
  const int maxPending = windowPings > 8 ? windowPings : 8;
  while (!pendingPings_.empty() &&
         static_cast<int>(pendingPings_.size()) > maxPending)
  {
    pendingPings_.erase(pendingPings_.begin());
  }

  const protocol::LinkState state = linkHealth_.stateAt(now);
  if (state == protocol::LinkState::Lost)
  {
    // 半开连接：HP-Socket 不会报错，只能靠心跳发现。主动断开触发自动重连。
    // 从未收到 pong 时不要打印 -1/-1，直接说明“无应答”。
    QString linkStats;
    if (linkHealth_.hasPong())
    {
      linkStats = QStringLiteral("（RTT %1/%2 ms，抖动 %3 ms）")
                      .arg(static_cast<qlonglong>(linkHealth_.smoothedRttMs()))
                      .arg(static_cast<qlonglong>(linkHealth_.maxRttMs()))
                      .arg(static_cast<qlonglong>(linkHealth_.jitterMs()));
    }
    qWarning().noquote()
        << QStringLiteral("心跳超时（%1 ms 无应答），正在重连 %2:%3%4")
               .arg(linkHealth_.timeoutMs())
               .arg(vehicleHost_)
               .arg(int(vehiclePort_))
               .arg(linkStats);
    if (deploymentPage_ != nullptr)
    {
      appendCommLogSafe(
          QStringLiteral("WARN"),
          QStringLiteral("心跳超时（%1 ms 无应答），正在重连…%2")
              .arg(linkHealth_.timeoutMs())
              .arg(linkStats));
    }
    linkHealth_.reset();
    pendingPings_.clear();
    client_->disconnectFromPeer();
    client_->startAutoReconnect(vehicleHost_, vehiclePort_);
  }

  refreshLinkStatus();
}

void MainWindow::refreshPerceptionControlConnected()
{
  if (perceptionPage_ == nullptr)
  {
    return;
  }
  // 感知控制已固定走 v2 通道 2：通道 1 在线但通道 2 未连上时同样不能发
  // hello；通道 2 断开/重连（connId 改变）时控制器要清会话并重新握手。
  const bool controlConnected =
      client_ != nullptr && client_->connected() &&
      client_->channelConnected(protocol::Channel::File);
  perceptionPage_->setGatewayConnected(controlConnected);
  perceptionPage_->setVehicleFileServiceReady(
      gatewaySupportsFileService_ && client_ && client_->connected() &&
      (!client_->protocolV2() || controlConnected));
}

void MainWindow::handleClientFrame(const QByteArray& body, quint16 reserved, int frameBytes)
{
  QJsonParseError parseError{};
  const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);

  // 调试台旁路：客户端模式也要能看到原始帧。
  // VehicleClient 只回传 body，这里按协议头重建整帧；解码后的帧字节必然一致。
  debug::IncomingFrame debugFrame;
  debugFrame.raw = QByteArray::fromStdString(protocol::encodeFrame(
      std::string(body.constData(), static_cast<std::size_t>(body.size())), reserved));
  debugFrame.body = body;
  debugFrame.reserved = reserved;
  debugFrame.frameBytes = frameBytes;
  debugFrame.fromClient = true;
  debugFrame.connectionId = -1;
  debugFrame.peer = QStringLiteral("%1:%2").arg(vehicleHost_).arg(int(vehiclePort_));

  if (parseError.error != QJsonParseError::NoError || !document.isObject())
  {
    if (tool1Page_ != nullptr)
    {
      tool1Page_->recordIncomingFrame(debugFrame);
    }
    return;  // 协议层已记错误，这里不重复刷屏
  }

  const QJsonObject envelope = document.object();
  const QString op = envelope.value(QStringLiteral("op")).toString();
  const QJsonObject content = envelope.value(QStringLiteral("content")).toObject();
  const QString topic = envelope.value(QStringLiteral("topic")).toString();

  // 控制帧（ping/pong/status/subscribe/fs）本来就不参与模块路由；
  // 只对业务帧补路由信息，避免大 fs 响应被 JSON 解析两次。
  if (!debug::DebugFrameStore::isControlOperation(op) && !op.isEmpty())
  {
    const protocol::RouteResult route = router_->route(body);
    debugFrame.routeValid = route.valid;
    debugFrame.routed = route.routed;
    debugFrame.routeModule = protocol::TopicRouter::moduleName(route.module);
    debugFrame.routeNote = route.note;
    debugFrame.routeError = route.error;
  }
  if (tool1Page_ != nullptr)
  {
    tool1Page_->recordIncomingFrame(debugFrame);
  }

  // 文件服务响应由 RemoteVehicleFs / RemoteFileFetcher 按 request_id 自行消费；
  // 不能进消息面板（data 可能是几百 KiB 的 base64）。
  if (op == QStringLiteral("fs"))
  {
    return;
  }

  // v2 cloud：filepath 可选；有路径走文件服务，无路径走内联 data/points。
  // channel 3 的 PCD 路径帧仍由 RemoteFileFetcher 读取（.pcd/.ply → Cloud）。
  if (op == QStringLiteral("publish"))
  {
    const QString contentMode = content.value(QStringLiteral("mode")).toString().trimmed();
    if (contentMode.compare(QStringLiteral("cloud"), Qt::CaseInsensitive) == 0)
    {
      const QString filepath = content.value(QStringLiteral("filepath")).toString().trimmed();
      if (!filepath.isEmpty())
      {
        handleRemoteFilePayload(topic, envelope.value(QStringLiteral("msg_type")).toString(),
                                filepath);
        return;
      }
      handleExternalPointCloud(content);
      return;
    }
    if (contentMode.compare(QStringLiteral("file"), Qt::CaseInsensitive) == 0)
    {
      const QString filepath = content.value(QStringLiteral("filepath")).toString().trimmed();
      if (filepath.isEmpty())
      {
        appendCommLogSafe(QStringLiteral("WARN"),
                          QStringLiteral("文件帧缺少 content.filepath，已忽略"));
        return;
      }
      handleRemoteFilePayload(topic, envelope.value(QStringLiteral("msg_type")).toString(),
                              filepath);
      return;
    }
  }

  if (op == QStringLiteral("pong"))
  {
    const quint32 seq = static_cast<quint32>(content.value(QStringLiteral("seq")).toInt());
    const qint64 sentAt = pendingPings_.count(seq) != 0 ? pendingPings_[seq] : -1;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 rtt = sentAt > 0 ? (now - sentAt) : -1;
    pendingPings_.erase(seq);

    linkHealth_.onPong(now, rtt, static_cast<std::uint64_t>(content.value(QStringLiteral("dropped")).toDouble()));

    // 每分钟（默认 2 s × 30）打一条统计：现场只贴控制台日志也能判断链路质量。
    if (linkHealth_.pongs() % 30 == 0)
    {
      const quint64 pending = static_cast<quint64>(pendingPings_.size());
      const quint64 lost =
          linkHealth_.pingsSent() > linkHealth_.pongs() + pending
              ? linkHealth_.pingsSent() - linkHealth_.pongs() - pending
              : 0;
      qInfo().noquote()
          << QStringLiteral("链路统计 %1:%2 · RTT %3/%4 ms · 抖动 %5 ms · 丢 %6/%7 · 网关丢 %8")
                 .arg(vehicleHost_)
                 .arg(int(vehiclePort_))
                 .arg(static_cast<qlonglong>(linkHealth_.smoothedRttMs()))
                 .arg(static_cast<qlonglong>(linkHealth_.maxRttMs()))
                 .arg(static_cast<qlonglong>(linkHealth_.jitterMs()))
                 .arg(lost)
                 .arg(linkHealth_.pingsSent())
                 .arg(linkHealth_.dropped());
    }

    // 网关能力位：旧网关没有这一项，此时绝不下发 subscribe
    //（旧网关会把"未配置的话题名"当成 unknown-topic 并把订阅集合清空）。
    gatewaySupportsDynamicTopics_ = false;
    gatewaySupportsFileService_ = false;
    bool supportsV2 = false;
    const QJsonArray capabilities = content.value(QStringLiteral("capabilities")).toArray();
    vehicleLogState_ = content.value(QStringLiteral("vehicle_log_state")).toString();
    for (const QJsonValue& capability : capabilities)
    {
      if (capability.toString() == QStringLiteral("dynamic-topics"))
      {
        gatewaySupportsDynamicTopics_ = true;
      }
      else if (capability.toString() == QStringLiteral("file-service"))
      {
        gatewaySupportsFileService_ = true;
      }
      else if (capability.toString() == QStringLiteral("v2-multichannel"))
      {
        supportsV2 = true;
      }
    }
#if defined(ANT_UI_DEPLOY_PAGE)
    if (jsonDeployPage_ != nullptr)
    {
      // 车体配置路径：旧网关没有该字段 → 空，页面按车体统一布局继续。
      const ant_ui::tool::VehicleSignalConfigFiles signalFiles =
          ant_ui::tool::parseVehicleSignalConfig(content);
      applyVehicleSignalConfig(signalFiles.outputs, signalFiles.constraints);
      // 文件服务沙箱根：只用于「初始化位置」显示绝对路径；旧网关没有该字段。
      jsonDeployPage_->setVehicleFsRoot(content.value(QStringLiteral("fs_root")).toString());
    }
#endif
    if (protocolAutoProbe_ && supportsV2 && client_ != nullptr && !client_->protocolV2())
    {
      // 只探测一次；升级期间的 disconnected/connected 会重新走正常链路。
      protocolAutoProbe_ = false;
      protocolUpgradeInFlight_ = true;
      appendCommLogSafe(QStringLiteral("INFO"),
                        QStringLiteral("网关支持 v2，自动升级为三连接"));
      client_->enableV2FromProbe();
      return;
    }
    // 感知页可单独启用，车体路径和文件能力不依赖部署页。
    applyVehiclePerceptionConfig(ant_ui::tool::parseVehiclePerceptionConfig(content));
    refreshPerceptionControlConnected();
    sendPendingTopicSubscription();
    updateCloudTopicSubscriptions(content);
#if defined(ANT_UI_DEPLOY_PAGE)
    // 文件服务能力可用且部署页仍空白时，自动读取车体默认地图/点云。
    // 同一链路只会真正启动一次；重复 pong 不再写通信日志。
    if (gatewaySupportsFileService_ && jsonDeployPage_ != nullptr)
    {
      // 冷启动还没有 /current_pose 时先读车体 ndt_init_pose.yaml 摆车体位姿：
      // 地图自动加载/取景随后就能直接按车体位置来（页面内已有位姿时会跳过）。
      jsonDeployPage_->loadVehicleInitPose();
      // 车体感知配置模板：每链路首次 pong 读一次（页面显示时还会按需重读）。
      jsonDeployPage_->refreshVehiclePerceptionProfiles();
      if (jsonDeployPage_->autoLoadVehicleFiles())
      {
        appendCommLogSafe(
            QStringLiteral("INFO"),
            QStringLiteral(
                "车体文件服务可用：自动读取车体地图（MAPS/load）与点云（pointcloud_map）"));
      }
    }
#endif
    if (tool1Page_ != nullptr)
    {
      tool1Page_->setGatewayPong(content);
    }
    if (perceptionPage_ != nullptr)
    {
      perceptionPage_->setGatewayPong(content);
    }
    // 前三次打印：既便于无界面冒烟（grep 输出），也不会长期刷屏。
    if (linkHealth_.pongs() <= 3)
    {
      qInfo().noquote() << QStringLiteral("链路正常 %1:%2 RTT %3 ms")
                               .arg(vehicleHost_)
                               .arg(int(vehiclePort_))
                               .arg(static_cast<qlonglong>(linkHealth_.lastRttMs()));
    }
    refreshLinkStatus();
    return;
  }

  if (op == QStringLiteral("status"))
  {
    const QString state = content.value(QStringLiteral("state")).toString();
    if (deploymentPage_ != nullptr)
    {
      appendCommLogSafe(
          content.value(QStringLiteral("ok")).toBool() ? QStringLiteral("INFO")
                                                       : QStringLiteral("WARN"),
          QStringLiteral("车体回应 %1%2")
              .arg(state, content.value(QStringLiteral("error")).toString().isEmpty()
                              ? QString()
                              : QStringLiteral("：") + content.value(QStringLiteral("error")).toString()));
    }
    return;
  }

#if defined(ANT_UI_DEPLOY_PAGE)
  // 车体位姿 / 状态联动（仅当部署工具页已创建时）
  if (topic == QStringLiteral("/current_pose") && jsonDeployPage_ != nullptr)
  {
    const QJsonObject pose = content.value(QStringLiteral("pose")).toObject();
    const QJsonObject position = pose.value(QStringLiteral("position")).toObject();
    const QJsonObject orientation = pose.value(QStringLiteral("orientation")).toObject();
    const double x = position.value(QStringLiteral("x")).toDouble();
    const double y = position.value(QStringLiteral("y")).toDouble();
    const double z = position.value(QStringLiteral("z")).toDouble();
    const double qx = orientation.value(QStringLiteral("x")).toDouble();
    const double qy = orientation.value(QStringLiteral("y")).toDouble();
    const double qz = orientation.value(QStringLiteral("z")).toDouble();
    const double qw = orientation.value(QStringLiteral("w")).toDouble(1.0);
    // 完整四元数交给页面：平面 yaw 由页面算，初始化位置对话框要原样填入。
    jsonDeployPage_->setVehiclePoseFull(x, y, z, qx, qy, qz, qw);
    return;
  }
  if (topic == QStringLiteral("/ant_ui/pointcloud") && jsonDeployPage_ != nullptr)
  {
    handleExternalPointCloud(content);
    return;
  }
  if (topic == QStringLiteral("/signal_controller/active_code"))
  {
    // 网关把 std_msgs/String 编码为 {"data":"..."}；这里兼容纯字符串形态。
    const QJsonValue contentValue = envelope.value(QStringLiteral("content"));
    const QString code = contentValue.isObject()
                             ? contentValue.toObject().value(QStringLiteral("data")).toString()
                             : contentValue.toVariant().toString();
    if (code.isEmpty())
    {
      showTransientStatusMessage(QStringLiteral("车体状态：无活动错误"), 3000);
    }
    else
    {
      showTransientStatusMessage(QStringLiteral("车体活动错误码：%1").arg(code), 8000);
    }
    return;
  }
#endif

  // 其它帧按普通数据帧处理（与从服务端收到的处理一致）。
  handleFrame(-1, body, body, reserved, frameBytes);
}

void MainWindow::onControlFrame(const QJsonObject& envelope)
{
  const ui::ScopedUiOperation operation("controlFrame");
  const QString op = envelope.value(QStringLiteral("op")).toString();
  const QJsonObject content = envelope.value(QStringLiteral("content")).toObject();

  if (op == QStringLiteral("pong"))
  {
    const quint32 seq = static_cast<quint32>(content.value(QStringLiteral("seq")).toInt());
    const qint64 sentAt = pendingPings_.count(seq) != 0 ? pendingPings_[seq] : -1;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 rtt = sentAt > 0 ? (now - sentAt) : -1;
    pendingPings_.erase(seq);

    linkHealth_.onPong(
        now, rtt,
        static_cast<std::uint64_t>(content.value(QStringLiteral("dropped")).toDouble()));

    if (linkHealth_.pongs() % 30 == 0)
    {
      const quint64 pending = static_cast<quint64>(pendingPings_.size());
      const quint64 lost =
          linkHealth_.pingsSent() > linkHealth_.pongs() + pending
              ? linkHealth_.pingsSent() - linkHealth_.pongs() - pending
              : 0;
      qInfo().noquote()
          << QStringLiteral("链路统计 %1:%2 · RTT %3/%4 ms · 抖动 %5 ms · 丢 %6/%7 · 网关丢 %8")
                 .arg(vehicleHost_)
                 .arg(int(vehiclePort_))
                 .arg(static_cast<qlonglong>(linkHealth_.smoothedRttMs()))
                 .arg(static_cast<qlonglong>(linkHealth_.maxRttMs()))
                 .arg(static_cast<qlonglong>(linkHealth_.jitterMs()))
                 .arg(lost)
                 .arg(linkHealth_.pingsSent())
                 .arg(linkHealth_.dropped());
    }

    gatewaySupportsDynamicTopics_ = false;
    gatewaySupportsFileService_ = false;
    bool supportsV2 = false;
    const QJsonArray capabilities = content.value(QStringLiteral("capabilities")).toArray();
    vehicleLogState_ = content.value(QStringLiteral("vehicle_log_state")).toString();
    for (const QJsonValue& capability : capabilities)
    {
      if (capability.toString() == QStringLiteral("dynamic-topics"))
      {
        gatewaySupportsDynamicTopics_ = true;
      }
      else if (capability.toString() == QStringLiteral("file-service"))
      {
        gatewaySupportsFileService_ = true;
      }
      else if (capability.toString() == QStringLiteral("v2-multichannel"))
      {
        supportsV2 = true;
      }
    }
#if defined(ANT_UI_DEPLOY_PAGE)
    if (jsonDeployPage_ != nullptr)
    {
      const ant_ui::tool::VehicleSignalConfigFiles signalFiles =
          ant_ui::tool::parseVehicleSignalConfig(content);
      applyVehicleSignalConfig(signalFiles.outputs, signalFiles.constraints);
      jsonDeployPage_->setVehicleFsRoot(content.value(QStringLiteral("fs_root")).toString());

      // 首次连上车体且文件服务可用：还没有车体模型时提示一次入口（默认目录 PARAM）。
      // png 模式（默认）显示的是图片，不需要 STL，因此不提示。
      if (gatewaySupportsFileService_ && !vehicleModelHintShown_)
      {
        vehicleModelHintShown_ = true;
        const view::VehicleDisplayMode displayMode = view::parseVehicleDisplayMode(
            view::ConfigStore::value(view::vehicleDisplayModeConfigKey(),
                                     QStringLiteral("png")));
        QSettings settings;
        const view::VehicleModelRecord record = view::loadVehicleModelRecord(settings);
        if (displayMode == view::VehicleDisplayMode::Stl && record.localPath.isEmpty() &&
            record.remotePath.isEmpty())
        {
          const QString hint =
              QStringLiteral("未设置车体模型：可用「车体文件 → 导入 → 模型…」"
                             "从车体 PARAM 目录选择 .stl（导入后下次启动会自动恢复）");
          appendCommLogSafe(QStringLiteral("INFO"), hint);
          showStatusMessage(hint, 8000);
        }
      }
    }
#endif
    if (protocolAutoProbe_ && supportsV2 && client_ != nullptr && !client_->protocolV2())
    {
      protocolAutoProbe_ = false;
      protocolUpgradeInFlight_ = true;
      appendCommLogSafe(QStringLiteral("INFO"),
                        QStringLiteral("网关支持 v2，自动升级为三连接"));
      client_->enableV2FromProbe();
      return;
    }
    // 感知页可单独启用，车体路径和文件能力不依赖部署页。
    applyVehiclePerceptionConfig(ant_ui::tool::parseVehiclePerceptionConfig(content));
    refreshPerceptionControlConnected();
    sendPendingTopicSubscription();
    updateCloudTopicSubscriptions(content);
#if defined(ANT_UI_DEPLOY_PAGE)
    // 文件服务能力可用且部署页仍空白时，自动读取车体默认地图/点云。
    if (gatewaySupportsFileService_ && jsonDeployPage_ != nullptr)
    {
      // 冷启动还没有 /current_pose 时先读车体 ndt_init_pose.yaml 摆车体位姿：
      // 地图自动加载/取景随后就能直接按车体位置来（页面内已有位姿时会跳过）。
      jsonDeployPage_->loadVehicleInitPose();
      // 车体感知配置模板：每链路首次 pong 读一次（页面显示时还会按需重读）。
      jsonDeployPage_->refreshVehiclePerceptionProfiles();
      if (jsonDeployPage_->autoLoadVehicleFiles())
      {
        appendCommLogSafe(
            QStringLiteral("INFO"),
            QStringLiteral(
                "车体文件服务可用：自动读取车体地图（MAPS/load）与点云（pointcloud_map）"));
      }
    }
#endif
    if (tool1Page_ != nullptr)
    {
      tool1Page_->setGatewayPong(content);
    }
    if (perceptionPage_ != nullptr)
    {
      perceptionPage_->setGatewayPong(content);
    }
    if (linkHealth_.pongs() <= 3)
    {
      qInfo().noquote() << QStringLiteral("链路正常 %1:%2 RTT %3 ms")
                               .arg(vehicleHost_)
                               .arg(int(vehiclePort_))
                               .arg(static_cast<qlonglong>(linkHealth_.lastRttMs()));
    }
    refreshLinkStatus();
    return;
  }

  if (op == QStringLiteral("status"))
  {
    const QString state = content.value(QStringLiteral("state")).toString();
    const QString error = content.value(QStringLiteral("error")).toString();
    if (teleopController_ != nullptr && teleopController_->active() &&
        state == QStringLiteral("publish-rejected") &&
        error.contains(QStringLiteral("/twist_deploy")))
    {
      // 网关未声明/不支持该话题时，继续发帧只会刷屏；立即退出并提示。
      stopVehicleControl(QStringLiteral("publish-rejected"));
    }
    if (deploymentPage_ != nullptr)
    {
      appendCommLogSafe(
          content.value(QStringLiteral("ok")).toBool() ? QStringLiteral("INFO")
                                                       : QStringLiteral("WARN"),
          QStringLiteral("车体回应 %1%2")
              .arg(state, error.isEmpty() ? QString()
                                          : QStringLiteral("：") + error));
    }
  }
}

void MainWindow::onDecodedFsResponse(const QJsonObject& content, const QByteArray& binary)
{
  // 生产收帧管线设置后 VehicleClient::frameReceived 不再发射；所有 fs 响应
  // （异步 read/list 与同步 write/stat）都只能经这里投递给 RemoteVehicleFs。
  // 不要改成只喂某一个调用方，否则同步保存会再次变成 [1005] 超时。
  if (vehicleFs_)
  {
    vehicleFs_->deliverDecodedResponse(content, binary);
  }
  if (remoteFileFetcher_)
  {
    remoteFileFetcher_->deliverDecodedResponse(content, binary);
  }
}

void MainWindow::onRemoteFileRequest(const QString& topic, const QString& msgType,
                                     const QString& path)
{
  // 部署页禁用时这些文件帧没有消费者；dispatcher 已按模块丢弃，这里再兜底。
  if (jsonDeployPage_ == nullptr && deploymentPage_ == nullptr)
  {
    return;
  }
  handleRemoteFilePayload(topic, msgType, path);
}

void MainWindow::onInlineCloudBytes(const QByteArray& raw, const QString& formatHint)
{
  if (jsonDeployPage_ == nullptr)
  {
    return;
  }
  applyExternalPointCloudBytes(raw, formatHint);
}

void MainWindow::onInlineCloudPoints(const QJsonArray& points)
{
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ == nullptr)
  {
    return;
  }
  if (pointCloudWorker_ != nullptr)
  {
    pointCloudWorker_->loadPoints(points);
    return;
  }
  int skipped = 0;
  const view::PointCloud cloud = view::loadPointCloudFromXyzArray(points, &skipped);
  jsonDeployPage_->setExternalPointCloud(cloud);
  if (skipped > 0)
  {
    appendCommLogSafe(QStringLiteral("WARN"),
                      QStringLiteral("外部点云：忽略 %1 个格式错误的点").arg(skipped));
  }
#else
  Q_UNUSED(points);
#endif
}

void MainWindow::onUiTick()
{
  const ui::ScopedUiOperation operation("uiTick");
  if (!uiMailbox_ || !uiRouter_)
  {
    return;
  }

  QElapsedTimer tickTimer;
  tickTimer.start();

  QVector<protocol::UiFrame> frames;
  uiMailbox_->drain(&frames, 128, 8);
  if (!frames.isEmpty())
  {
    uiRouter_->dispatch(frames);
  }

  // 工具1 被禁用时页面不存在，dispatcher 也不再产生调试帧：连 drain 都省掉。
  if (tool1Page_ != nullptr && debugMailbox_)
  {
    QVector<debug::DebugFrame> debugFrames;
    debugMailbox_->drain(&debugFrames, 200);
    if (!debugFrames.isEmpty())
    {
      tool1Page_->recordDecodedFrames(debugFrames);
    }
  }

  // 只做本地计时，不参与业务；超过 8 ms 预算时节流告警。
  const qint64 elapsed = tickTimer.elapsed();
  if (elapsed > uiTickMaxMs_)
  {
    uiTickMaxMs_ = elapsed;
  }
  if (elapsed > 8)
  {
    ++uiTickOverBudget_;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (lastUiTickWarnMs_ == 0 || now - lastUiTickWarnMs_ >= 5000)
    {
      lastUiTickWarnMs_ = now;
      const QString text = QStringLiteral("UiTick 超过 8 ms 预算：本次 %1 ms，累计 %2 次")
                               .arg(elapsed)
                               .arg(uiTickOverBudget_);
      appendCommLogSafe(QStringLiteral("WARN"), text);
      qWarning().noquote() << text;
    }
  }
}

void MainWindow::logPipelineDiagnostics()
{
  if (frameDispatcher_ == nullptr || !frameQueue_ || !uiMailbox_)
  {
    return;
  }

  const quint64 frameQueueDropped = frameQueue_->droppedFrames();
  const quint64 uiDropped = uiMailbox_->droppedFrames();
  const quint64 debugDropped = debugMailbox_ ? debugMailbox_->droppedFrames() : 0;
  const bool dropsChanged = frameQueueDropped != lastFrameQueueDropped_ ||
                            uiDropped != lastUiMailboxDropped_ ||
                            debugDropped != lastDebugMailboxDropped_;
  const bool uiTickChanged = uiTickOverBudget_ != lastUiTickOverBudget_;
  const bool trace = !qEnvironmentVariableIsEmpty("ANT_UI_TRACE_UI");
  if (!trace && !dropsChanged && !uiTickChanged)
  {
    return;  // 无异常且未开 trace：不产生日志/字符串，避免诊断本身变成负担
  }

  const protocol::FrameDispatcher::Stats stats = frameDispatcher_->stats();
  const QString text =
      QStringLiteral("[pipeline] parsed=%1 parseErr=%2 fsDecoded=%3 queueDrop=%4 maxParse=%5ms | "
                     "fqDrop=%6 fqBytes=%7B | uiDrop=%8 uiPending=%9 | "
                     "dbgDrop=%10 dbgPending=%11 | lagMax=%12 lagP99=%13 stalls=%14 | "
                     "uiTickMax=%15 over8=%16 gated=%17")
          .arg(stats.framesParsed)
          .arg(stats.parseErrors)
          .arg(stats.fsDecoded)
          .arg(stats.queueDropped)
          .arg(stats.maxParseMs)
          .arg(frameQueueDropped)
          .arg(frameQueue_->bytes())
          .arg(uiDropped)
          .arg(uiMailbox_->pendingFrames())
          .arg(debugDropped)
          .arg(debugMailbox_ ? debugMailbox_->pendingFrames() : 0)
          .arg(lagMonitor_ != nullptr ? lagMonitor_->maxLagMs() : 0)
          .arg(lagMonitor_ != nullptr ? lagMonitor_->p99LagMs() : 0)
          .arg(lagMonitor_ != nullptr ? lagMonitor_->stallCount() : 0)
          .arg(uiTickMaxMs_)
          .arg(uiTickOverBudget_)
          .arg(stats.framesGated);

  const QString level = (dropsChanged || uiTickChanged) ? QStringLiteral("WARN")
                                                         : QStringLiteral("INFO");
  appendCommLogSafe(level, text);
  qInfo().noquote() << text;

  lastFrameQueueDropped_ = frameQueueDropped;
  lastUiMailboxDropped_ = uiDropped;
  lastDebugMailboxDropped_ = debugDropped;
  lastUiTickOverBudget_ = uiTickOverBudget_;
}

void MainWindow::applyUiFrames(const QVector<protocol::UiFrame>& frames)
{
  if (frames.isEmpty())
  {
    return;
  }

  protocol::UiFrame lastPanelFrame;
  bool hasPanelFrame = false;

  for (const protocol::UiFrame& frame : frames)
  {
    if (frame.topic == QStringLiteral("/current_pose"))
    {
      // 部署页禁用/未编入时没有位姿消费者，直接跳过，不解析 content。
      if (jsonDeployPage_ == nullptr)
      {
        continue;
      }
#if defined(ANT_UI_DEPLOY_PAGE)
      const qint64 now = QDateTime::currentMSecsSinceEpoch();
      if (lastPoseApplyMs_ != 0 && now - lastPoseApplyMs_ < 32)
      {
        continue;
      }
      lastPoseApplyMs_ = now;
      const QJsonObject content = frame.content.toObject();
      const QJsonObject pose = content.value(QStringLiteral("pose")).toObject();
      const QJsonObject position = pose.value(QStringLiteral("position")).toObject();
      const QJsonObject orientation = pose.value(QStringLiteral("orientation")).toObject();
      jsonDeployPage_->setVehiclePoseFull(
          position.value(QStringLiteral("x")).toDouble(),
          position.value(QStringLiteral("y")).toDouble(),
          position.value(QStringLiteral("z")).toDouble(),
          orientation.value(QStringLiteral("x")).toDouble(),
          orientation.value(QStringLiteral("y")).toDouble(),
          orientation.value(QStringLiteral("z")).toDouble(),
          orientation.value(QStringLiteral("w")).toDouble(1.0));
#endif
      continue;
    }

    if (frame.topic == QStringLiteral("/signal_controller/active_code"))
    {
      const QString code =
          frame.content.isObject()
              ? frame.content.toObject().value(QStringLiteral("data")).toString()
              : frame.content.toVariant().toString();
      // 实时信息弹窗按心跳判断状态流是否在线：code 不变也要刷新接收时间。
#if defined(ANT_UI_DEPLOY_PAGE)
      if (jsonDeployPage_ != nullptr)
      {
        jsonDeployPage_->setVehicleActiveCode(code);
      }
#endif
      if (code != lastActiveCode_)
      {
        lastActiveCode_ = code;
        // 车体活动错误码不是本项目新增的状态类型：保持原底部自动消失消息条，
        // 不套用可关闭的状态弹窗（需求 10）。
        showTransientStatusMessage(code.isEmpty()
                                       ? QStringLiteral("车体状态：无活动错误")
                                       : QStringLiteral("车体活动错误码：%1").arg(code),
                                   code.isEmpty() ? 3000 : 8000);
      }
      continue;
    }

    // fallback 协议页才需要字段/JSON 详情；页面禁用时不保存最后一帧。
    if (deploymentPage_ != nullptr)
    {
      lastPanelFrame = frame;
      hasPanelFrame = true;
    }
  }

  // fallback 协议页才需要字段/JSON 详情；最多 4 Hz，避免每帧美化 JSON。
  if (hasPanelFrame && deploymentPage_ != nullptr)
  {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (lastPanelUpdateMs_ == 0 || now - lastPanelUpdateMs_ >= 250)
    {
      lastPanelUpdateMs_ = now;
      showUiFramePanel(lastPanelFrame);
    }
  }
}

void MainWindow::showUiFramePanel(const protocol::UiFrame& frame)
{
  if (deploymentPage_ == nullptr)
  {
    return;
  }

  QString mode = QStringLiteral("data");
  if (frame.content.isObject())
  {
    const QJsonObject object = frame.content.toObject();
    const QString declared = object.value(QStringLiteral("mode")).toString().trimmed();
    if (!declared.isEmpty())
    {
      mode = declared;
    }
    else if (frame.op == QStringLiteral("publish") || frame.op == QStringLiteral("add"))
    {
      mode = QStringLiteral("data");
    }
  }

  QList<QPair<QString, QString>> fields;
  fields.append({QStringLiteral("op"), frame.op});
  fields.append({QStringLiteral("mode"), mode});
  fields.append({QStringLiteral("msg_type"),
                 frame.msgType.isEmpty() ? QStringLiteral("-") : frame.msgType});

  QString detail;
  if (frame.content.isObject())
  {
    const QJsonObject object = frame.content.toObject();
    for (auto it = object.begin(); it != object.end(); ++it)
    {
      fields.append({it.key(), summariseValue(it.value())});
    }
    detail = QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Indented));
  }
  else
  {
    detail = summariseValue(frame.content);
    fields.append({QStringLiteral("content"), detail.simplified()});
  }

  QString routeText = protocol::TopicRouter::moduleName(frame.module);
  if (!frame.routeNote.isEmpty())
  {
    routeText += QStringLiteral("（%1）").arg(frame.routeNote);
  }
  deploymentPage_->showMessagePanel(frame.topic, frame.msgType, routeText, fields, detail);
}

void MainWindow::flushCommLogs()
{
  if (pendingCommLogs_.isEmpty())
  {
    return;
  }

  const int maxEntries = deploymentPage_ != nullptr ? 200 : 50;
  const int count = qMin(maxEntries, static_cast<int>(pendingCommLogs_.size()));
  // 状态栏只回显面向用户的通知；[ui]/[pipeline] 诊断日志只进日志/stderr。
  QString statusText;
  for (int i = 0; i < count; ++i)
  {
    const QPair<QString, QString>& entry = pendingCommLogs_.at(i);
    if (!isDiagnosticCommLog(entry.second))
    {
      statusText = entry.second;
    }
    if (deploymentPage_ != nullptr)
    {
      deploymentPage_->appendCommLog(entry.first, entry.second);
    }
    else
    {
      std::fprintf(stderr, "[%s] %s\n", entry.first.toLocal8Bit().constData(),
                   entry.second.toLocal8Bit().constData());
    }
  }
  if (deploymentPage_ == nullptr)
  {
    std::fflush(stderr);
  }

  const int suppressed = pendingCommLogDropped_ +
                         static_cast<int>(pendingCommLogs_.size()) - count;
  if (suppressed > 0)
  {
    const QString text = QStringLiteral("……省略 %1 条通信日志").arg(suppressed);
    if (deploymentPage_ != nullptr)
    {
      deploymentPage_->appendCommLog(QStringLiteral("INFO"), text);
    }
    else
    {
      std::fprintf(stderr, "[INFO] %s\n", text.toLocal8Bit().constData());
    }
  }

  pendingCommLogs_.clear();
  pendingCommLogDropped_ = 0;
  if (!statusText.isEmpty())
  {
    showStatusMessage(statusText, 4000);
  }
}

void MainWindow::handleExternalPointCloud(const QJsonObject& content)
{
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ == nullptr)
  {
    return;
  }
  // 协议 v1.3 / v2：车体主动推一帧点云（不是地图资产，只在内存里显示）。
  //   mode: "data"  → points: [[x,y,z],...]
  //   mode: "file"  → {data: base64, format: ...}（内联）
  //   mode: "cloud" → filepath 已在调用方走文件服务；这里处理无路径的内联
  //                   {data: base64} 或 {points: [...]}
  const QString mode = content.value(QStringLiteral("mode")).toString(QStringLiteral("data"));
  const QString data = content.value(QStringLiteral("data")).toString();
  const bool inlineBase64 =
      mode.compare(QStringLiteral("file"), Qt::CaseInsensitive) == 0 ||
      (mode.compare(QStringLiteral("cloud"), Qt::CaseInsensitive) == 0 && !data.isEmpty());

  if (inlineBase64)
  {
    const QByteArray raw = QByteArray::fromBase64(data.toLatin1());
    if (raw.isEmpty())
    {
      appendCommLogSafe(QStringLiteral("WARN"),
                        QStringLiteral("外部点云：base64 解码为空，已忽略"));
      return;
    }
    const std::size_t inlineLimit = protocol::ProtocolConfig::instance().cloudInlineBytes();
    if (static_cast<std::size_t>(raw.size()) > inlineLimit)
    {
      appendCommLogSafe(
          QStringLiteral("WARN"),
          QStringLiteral("[%1] 外部点云内联超过 %2 字节，请改用 filepath")
              .arg(protocol::errorCodeText(protocol::ErrorCode::CloudStream))
              .arg(inlineLimit));
      return;
    }
    applyExternalPointCloudBytes(raw, content.value(QStringLiteral("format")).toString());
    return;
  }

  const QJsonArray points = content.value(QStringLiteral("points")).toArray();
  if (points.isEmpty())
  {
    appendCommLogSafe(
        QStringLiteral("WARN"),
        QStringLiteral("[%1] 外部点云：cloud 既无 filepath 也无 data/points，已忽略")
            .arg(protocol::errorCodeText(protocol::ErrorCode::CloudStream)));
    return;
  }

  if (pointCloudWorker_ != nullptr)
  {
    pointCloudWorker_->loadPoints(points);
    return;
  }

  int skipped = 0;
  const view::PointCloud cloud = view::loadPointCloudFromXyzArray(points, &skipped);
  if (skipped > 0)
  {
    appendCommLogSafe(QStringLiteral("WARN"),
                      QStringLiteral("外部点云：忽略 %1 个格式错误的点").arg(skipped));
  }

  if (jsonDeployPage_ == nullptr)
  {
    return;
  }
  jsonDeployPage_->setExternalPointCloud(cloud);
  if (!cloud.isEmpty())
  {
    appendCommLogSafe(QStringLiteral("INFO"),
                      QStringLiteral("收到车体外部点云 %1 点（data）").arg(cloud.size()));
  }
#else
  Q_UNUSED(content);
#endif
}

void MainWindow::applyExternalPointCloudBytes(const QByteArray& raw, const QString& formatHint)
{
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ == nullptr)
  {
    return;
  }
  if (raw.isEmpty())
  {
    appendCommLogSafe(
        QStringLiteral("WARN"),
        QStringLiteral("[%1] 外部点云：文件内容为空，已忽略")
            .arg(protocol::errorCodeText(protocol::ErrorCode::CloudStream)));
    return;
  }
  if (pointCloudWorker_ != nullptr)
  {
    pointCloudWorker_->loadBytes(raw, formatHint);
    return;
  }

  if (jsonDeployPage_ == nullptr)
  {
    return;
  }

  QString format = formatHint.trimmed().toLower();
  if (format.startsWith(QLatin1Char('.')))
  {
    format.remove(0, 1);
  }

  view::PointCloudLoadResult loaded;
  if (!format.isEmpty())
  {
    loaded = view::loadPointCloudData(raw, format);
  }
  else
  {
    // 没有扩展名/format 时按 PCD→PLY 依次尝试（两者魔数不同，不会误判）。
    loaded = view::loadPointCloudData(raw, QStringLiteral("pcd"));
    if (!loaded.ok)
    {
      loaded = view::loadPointCloudData(raw, QStringLiteral("ply"));
    }
  }

  if (!loaded.ok)
  {
    appendCommLogSafe(QStringLiteral("WARN"),
                      QStringLiteral("外部点云解析失败：%1").arg(loaded.error));
    return;
  }

  jsonDeployPage_->setExternalPointCloud(loaded.cloud);
  if (!loaded.cloud.isEmpty())
  {
    appendCommLogSafe(QStringLiteral("INFO"),
                      QStringLiteral("收到车体外部点云 %1 点（%2）")
                          .arg(loaded.cloud.size())
                          .arg(loaded.format));
  }
#else
  Q_UNUSED(raw);
  Q_UNUSED(formatHint);
#endif
}

bool MainWindow::isPointCloudPayload(const QString& topic, const QString& msgType,
                                     const QString& path)
{
  if (topic == QStringLiteral("/ant_ui/pointcloud"))
  {
    return true;
  }
  if (msgType.contains(QStringLiteral("PointCloud"), Qt::CaseInsensitive))
  {
    return true;
  }
  const QString suffix = QFileInfo(path).suffix().toLower();
  return suffix == QStringLiteral("pcd") || suffix == QStringLiteral("ply");
}

void MainWindow::handleRemoteFilePayload(const QString& topic, const QString& msgType,
                                         const QString& path)
{
  if (jsonDeployPage_ == nullptr && deploymentPage_ == nullptr)
  {
    return;
  }
  const QString filePath = path.trimmed();
  if (filePath.isEmpty())
  {
    return;
  }
  if (client_ == nullptr || !client_->connected())
  {
    appendCommLogSafe(
        QStringLiteral("WARN"),
        QStringLiteral("[%1] 车体未连接，无法读取文件：%2")
            .arg(protocol::errorCodeText(protocol::ErrorCode::Connection), filePath));
    return;
  }
  if (!gatewaySupportsFileService_)
  {
    appendCommLogSafe(
        QStringLiteral("WARN"),
        QStringLiteral("车体未启用文件服务（bus.yaml 的 fs_root 为空），无法读取：%1")
            .arg(filePath));
    return;
  }
  if (remoteFileFetcher_ == nullptr)
  {
    return;
  }

  appendCommLogSafe(QStringLiteral("INFO"),
                    QStringLiteral("读取车体文件：%1").arg(filePath));

  // 窗口可能在读取完成前被销毁：用 QPointer 保护回调。
  QPointer<MainWindow> guard(this);
  remoteFileFetcher_->fetch(
      filePath, 0,
      [guard, topic, msgType, filePath](bool ok, const QByteArray& data, const QString& error) {
        if (guard.isNull())
        {
          return;
        }
        MainWindow* self = guard.data();
        if (!ok)
        {
          self->appendCommLogSafe(
              QStringLiteral("WARN"),
              QStringLiteral("读取车体文件失败：%1（%2）").arg(filePath, error));
          return;
        }
        if (MainWindow::isPointCloudPayload(topic, msgType, filePath))
        {
          self->applyExternalPointCloudBytes(data, QFileInfo(filePath).suffix());
        }
        else
        {
          self->showFilePreview(topic, msgType, filePath, data);
        }
      });
}

void MainWindow::showFilePreview(const QString& topic, const QString& msgType,
                                 const QString& path, const QByteArray& data)
{
  const QString suffix = QFileInfo(path).suffix().toLower();
  const bool text = QStringList{QStringLiteral("json"), QStringLiteral("yaml"),
                                QStringLiteral("yml"), QStringLiteral("txt"),
                                QStringLiteral("map"), QStringLiteral("xml"),
                                QStringLiteral("csv")}
                        .contains(suffix);

  QString detail;
  if (text)
  {
    detail = QString::fromUtf8(data.left(256 * 1024));
  }
  else
  {
    detail = QStringLiteral("二进制文件，共 %1 字节；前 4 KiB：\n%2")
                 .arg(data.size())
                 .arg(QString::fromLatin1(data.left(4096).toHex(' ')));
  }

  QList<QPair<QString, QString>> fields;
  fields.append({QStringLiteral("file"), path});
  fields.append({QStringLiteral("mode"), QStringLiteral("vehicle(path)")});
  fields.append({QStringLiteral("size"), QStringLiteral("%1 字节").arg(data.size())});

  if (deploymentPage_ != nullptr)
  {
    deploymentPage_->showMessagePanel(topic, msgType, QStringLiteral("车体 → 本机"), fields,
                                      detail);
  }
  appendCommLogSafe(QStringLiteral("INFO"),
                    QStringLiteral("已读取车体文件 %1（%2 字节）").arg(path).arg(data.size()));
}

void MainWindow::refreshLinkStatus()
{
  if (linkStatusLabel_ == nullptr)
  {
    return;
  }

  if (vehicleHost_.isEmpty())
  {
    linkStatusLabel_->setText(QStringLiteral("未连接车体"));
    // 未连接必须一眼可见：红色加粗（需求 7）。
    linkStatusLabel_->setStyleSheet(QStringLiteral("color:#c62828; font-weight:600;"));
    if (tool1Page_ != nullptr)
    {
      tool1Page_->setClientState(QString(), false, false, QStringLiteral("未连接"), -1, 0);
    }
    return;
  }

  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  const protocol::LinkState state = linkHealth_.stateAt(now);
  const bool heartbeatEnabled = protocol::ProtocolConfig::instance().heartbeatEnabled();
  // 心跳是链路健康的唯一输入：关闭后没有 RTT/pong，只能报"链路没断"，
  // 不能再显示"等待心跳"（会让人以为心跳卡住了）。
  const QString stateText =
      heartbeatEnabled
          ? QString::fromUtf8(protocol::LinkHealth::describe(state))
          : (client_->connected() ? QStringLiteral("已连接（心跳关闭）")
                                  : QStringLiteral("心跳关闭"));

  QString text = QStringLiteral("%1:%2 · %3")
                     .arg(vehicleHost_)
                     .arg(vehiclePort_)
                     .arg(stateText);
  if (linkHealth_.hasPong())
  {
    // 状态栏只保留延迟指标；丢包/网关丢仍写入控制台「链路统计」，不占状态栏。
    text += QStringLiteral(" · RTT %1/%2 ms · 抖动 %3 ms")
                .arg(static_cast<qlonglong>(linkHealth_.smoothedRttMs()))
                .arg(static_cast<qlonglong>(linkHealth_.maxRttMs()))
                .arg(static_cast<qlonglong>(linkHealth_.jitterMs()));
  }

  linkStatusLabel_->setText(text);
  if (tool1Page_ != nullptr)
  {
    tool1Page_->setClientState(QStringLiteral("%1:%2").arg(vehicleHost_).arg(int(vehiclePort_)),
                               true, client_->connected(), stateText,
                               linkHealth_.smoothedRttMs(), linkHealth_.dropped());
  }
  switch (state)
  {
    case protocol::LinkState::Healthy:
      linkStatusLabel_->setStyleSheet(QStringLiteral("color:#2e7d32;"));
      break;
    case protocol::LinkState::Degraded:
      linkStatusLabel_->setStyleSheet(QStringLiteral("color:#b26a00;"));
      break;
    case protocol::LinkState::Lost:
      linkStatusLabel_->setStyleSheet(QStringLiteral("color:#c62828; font-weight:600;"));
      break;
    case protocol::LinkState::Unknown:
      // 已填地址但还没收到 pong：仍未连上，按红色未连接处理。
      linkStatusLabel_->setStyleSheet(QStringLiteral("color:#c62828; font-weight:600;"));
      break;
  }
}

void MainWindow::openListenSettings()
{
  // 旧的“监听设置”两步输入框已并入全局设置窗口；这里直接定位到「网络 → 本机监听」。
  openSettingsDialog(QStringLiteral("network"), QStringLiteral("listen"));
}

bool MainWindow::nativeEvent(const QByteArray& eventType, void* message, long* result)
{
#if defined(Q_OS_WIN)
  // Qt 的 FramelessWindowHint 在 Windows 上使用 WS_POPUP，原生边框和缩放区会一起消失。
  // 只把窗口最外圈 6px 交还给系统做 WM_NCHITTEST 缩放（最大化/全屏时不参与），
  // 标题栏拖动、双击、按钮点击仍按客户区事件交给 WindowTitleBar 自绘实现。
  if (message != nullptr && result != nullptr &&
      (eventType == QByteArrayLiteral("windows_generic_MSG") ||
       eventType == QByteArrayLiteral("windows_dispatcher_MSG")))
  {
    MSG* msg = static_cast<MSG*>(message);
    if (msg->message == WM_NCHITTEST && !isMaximized() && !isFullScreen())
    {
      const HWND hwnd = reinterpret_cast<HWND>(winId());
      RECT windowRect;
      if (hwnd != nullptr && GetWindowRect(hwnd, &windowRect))
      {
        const int x = GET_X_LPARAM(msg->lParam) - windowRect.left;
        const int y = GET_Y_LPARAM(msg->lParam) - windowRect.top;
        const int frameWidth = windowRect.right - windowRect.left;
        const int frameHeight = windowRect.bottom - windowRect.top;
        const int border = qMax(1, qRound(6 * devicePixelRatioF()));
        if (frameWidth > 0 && frameHeight > 0 && x >= 0 && y >= 0 &&
            x < frameWidth && y < frameHeight)
        {
          const bool left = x < border;
          const bool right = x >= frameWidth - border;
          const bool top = y < border;
          const bool bottom = y >= frameHeight - border;
          if (top && left)
          {
            *result = HTTOPLEFT;
            return true;
          }
          if (top && right)
          {
            *result = HTTOPRIGHT;
            return true;
          }
          if (bottom && left)
          {
            *result = HTBOTTOMLEFT;
            return true;
          }
          if (bottom && right)
          {
            *result = HTBOTTOMRIGHT;
            return true;
          }
          if (left)
          {
            *result = HTLEFT;
            return true;
          }
          if (right)
          {
            *result = HTRIGHT;
            return true;
          }
          if (top)
          {
            *result = HTTOP;
            return true;
          }
          if (bottom)
          {
            *result = HTBOTTOM;
            return true;
          }
        }
      }
    }
  }
#endif
  return QMainWindow::nativeEvent(eventType, message, result);
}

void MainWindow::applyUiTheme()
{
  const ui::RegionPalette topBar = ui::topBarPalette();
  const ui::RegionPalette statusBar = ui::statusBarPalette();
  QString chromeStyle =
      QStringLiteral("QMenuBar { background:%1; color:%2; border-bottom:1px solid %3; }"
                     "QMenuBar::item { padding:6px 12px; background:transparent; }"
                     "QMenuBar::item:selected { background:%4; }")
          .arg(ui::cssColor(topBar.background), ui::cssColor(topBar.foreground),
               ui::cssColor(topBar.border), ui::cssColor(topBar.hover));
  chromeStyle +=
      QStringLiteral("QTabBar::tab { background:%1; color:%2; padding:9px 18px;"
                     " border:1px solid %3; }"
                     "QTabBar::tab:selected { background:%4; color:%5;"
                     " border-bottom-color:%4; }"
                     "QTabBar::tab:hover:!selected { background:%6; }")
          .arg(ui::cssColor(topBar.surface), ui::cssColor(topBar.muted),
               ui::cssColor(topBar.border), ui::cssColor(topBar.background),
               ui::cssColor(topBar.accent), ui::cssColor(topBar.hover));
  chromeStyle += QStringLiteral(
      "QMainWindow { background:#f3f6f9; }"
      "QTabWidget::pane { border:1px solid #dfe5ec; background:#ffffff; }"
      "QDockWidget { color:#27384a; font-weight:600; }"
      "QDockWidget::title { background:#f6f8fa; border:1px solid #e0e6ed; padding:6px; }"
      "QTreeWidget, QTableWidget { background:#ffffff; border:0; color:#35475a; }"
      "QHeaderView::section { background:#f5f7f9; color:#657487; border:0; padding:7px; }");
  chromeStyle +=
      QStringLiteral("QStatusBar { background:%1; border-top:1px solid %2; color:%3; }"
                     "QStatusBar::item { border:0; }")
          .arg(ui::cssColor(statusBar.background), ui::cssColor(statusBar.border),
               ui::cssColor(statusBar.foreground));
  setStyleSheet(chromeStyle);
  if (titleBar_ != nullptr)
  {
    titleBar_->applyTheme(topBar);
  }
  // 「部署工具 / 调试台」所在的模块页签栏是 QMainWindow 直接持有的 QTabBar。
  // 全局 QTabBar::tab 规则只画了页签，页签右侧空白仍是平台默认浅色；这里单独
  // 给模块页签栏落样式，让工具栏底色和其中的页签统一使用顶部系统栏背景色。
  const QString moduleTabStyle =
      QStringLiteral("QTabBar { background:%1; }"
                     "QTabBar::tab { background:%1; color:%2; padding:9px 18px;"
                     " border:1px solid %3; }"
                     "QTabBar::tab:selected { background:%1; color:%4;"
                     " border-bottom:2px solid %4; }"
                     "QTabBar::tab:hover:!selected { background:%5; }")
          .arg(ui::cssColor(topBar.background), ui::cssColor(topBar.muted),
               ui::cssColor(topBar.border), ui::cssColor(topBar.accent),
               ui::cssColor(topBar.hover));
  for (QTabBar* tabBar : findChildren<QTabBar*>(QString(), Qt::FindDirectChildrenOnly))
  {
    tabBar->setStyleSheet(moduleTabStyle);
  }
  if (versionLabel_ != nullptr)
  {
    versionLabel_->setStyleSheet(
        QStringLiteral("color:%1;").arg(ui::cssColor(statusBar.foreground)));
  }
#if defined(ANT_UI_HAVE_TOOL) && defined(ANT_UI_DEPLOY_PAGE)
  if (perceptionPage_ != nullptr)
  {
    perceptionPage_->applyUiTheme(ui::stationRoutePalette(), ui::toolSidebarPalette(),
                                  ui::toolActionBarPalette());
  }
  if (jsonDeployPage_ != nullptr)
  {
    jsonDeployPage_->refreshUiTheme();
  }
#endif
}

void MainWindow::openSettingsDialog(const QString& pageKey, const QString& networkEntry)
{
  QSettings settings;
  ui::SettingsInitial initial;
  initial.startPageKey = settings.value(QStringLiteral("ui/start_page")).toString();
  initial.autoConnect = settings.value(QStringLiteral("ui/auto_connect"), false).toBool();
  initial.listenAddress = bindAddress_;
  initial.listenPort = int(port_);
  // 已连接（尤其 --connect 启动、尚未写 link/*）时，表单直接用当前链路目标，
  // 避免“表格显示已连接、右侧 IP 却是空的”。
  initial.vehicleHost = !vehicleHost_.isEmpty()
                            ? vehicleHost_
                            : settings.value(QStringLiteral("link/vehicleHost")).toString();
  initial.vehiclePort = !vehicleHost_.isEmpty()
                            ? int(vehiclePort_)
                            : settings.value(QStringLiteral("link/vehiclePort"), 9100).toInt();

  initial.canvasBackgroundConfig = configuredCanvasBackground();
  const QString canvasOverride =
      settings.value(QStringLiteral("param/canvas_background")).toString().trimmed();
  initial.canvasOverridden = !canvasOverride.isEmpty();
  initial.canvasBackground =
      initial.canvasOverridden ? canvasOverride : initial.canvasBackgroundConfig;

  // 点云颜色：对话框显示“当前生效值”——优先本机 QSettings 覆盖键，否则用
  // ant_ui.json 的 display.pointcloud_color*。与画布实际读到的 ConfigStore 同源，
  // 避免配置文件设了颜色、设置窗口却显示默认蓝，保存时又把配置色静默压掉。
  const view::PointCloudColorOverrides effectivePointColors =
      view::makePointCloudColorOverrides(
          view::ConfigStore::value(QStringLiteral("pointcloud_color_mode")),
          QColor(view::ConfigStore::value(QStringLiteral("pointcloud_color"))),
          QColor(view::ConfigStore::value(QStringLiteral("pointcloud_color_low"))),
          QColor(view::ConfigStore::value(QStringLiteral("pointcloud_color_high"))));
  initial.pointColorMode = effectivePointColors.mode;
  initial.pointColor = effectivePointColors.single;
  initial.pointColorLow = effectivePointColors.low;
  initial.pointColorHigh = effectivePointColors.high;

  // 站点名标签颜色：显示当前生效值（ConfigStore 已叠加配置文件 + 本机覆盖值）。
#if defined(ANT_UI_HAVE_TOOL)
  initial.labelColor =
      normalizedStationLabelColor(view::ConfigStore::value(
                                      QStringLiteral("label_color"),
                                      view::defaultStationLabelColor()))
          .name();
#else
  initial.labelColor = normalizedStationLabelColor(QString()).name();
#endif

  // 需求 7/8：站点颜色、路线颜色、路线线宽、站点名称加粗——显示当前生效值。
#if defined(ANT_UI_HAVE_TOOL)
  const auto effectiveColor = [](const QString& text, const QString& fallback) {
    const QColor value(text.trimmed());
    return (value.isValid() ? value : QColor(fallback)).name();
  };
  initial.stationColor = effectiveColor(
      view::ConfigStore::value(QStringLiteral("station_color")), view::defaultStationColor());
  initial.routeColor = effectiveColor(
      view::ConfigStore::value(QStringLiteral("route_color")), view::defaultRouteColor());
  bool lineWidthOk = false;
  const double configuredLineWidth =
      view::ConfigStore::value(QStringLiteral("line_width")).toDouble(&lineWidthOk);
  initial.lineWidth = (lineWidthOk && configuredLineWidth > 0.0) ? configuredLineWidth : 0.024;
  initial.stationLabelBold =
      view::ConfigStore::boolValue(QStringLiteral("station_label_bold"), true);
#else
  initial.stationColor = view::defaultStationColor();
  initial.routeColor = view::defaultRouteColor();
  const double configuredLineWidth =
      settings.value(QStringLiteral("param/line_width")).toDouble();
  initial.lineWidth = configuredLineWidth > 0.0 ? configuredLineWidth : 0.024;
  initial.stationLabelBold =
      settings.value(QStringLiteral("param/station_label_bold")).toString() != QStringLiteral("false");
#endif

  // 字体设置直接读写统一配置的 display 段；保存目标按相同的查找优先级解析，
  // 没有现成配置文件时给程序目录（不可写则用户配置目录）留一个新建位置。
  initial.fontConfigPath =
      protocol::unifiedConfigWritePath(QCoreApplication::arguments());
  protocol::DisplayFontSetting fontSetting;
  QString fontReadError;
  if (!protocol::readDisplayFontSetting(initial.fontConfigPath, &fontSetting, &fontReadError))
  {
    qWarning().noquote()
        << QStringLiteral("读取字体配置失败，设置窗口按默认值显示：%1").arg(fontReadError);
  }
  initial.fontFamily = fontSetting.family;
  initial.fontSize = fontSetting.size;
  QMap<QString, QString> originalThemeColors;
  for (const ui::ThemeColorOption& option : ui::themeColorOptions())
  {
    originalThemeColors.insert(option.key, view::ConfigStore::value(option.key, option.defaultColor));
    initial.themeColors.insert(
        option.key, ui::themeColorText(ui::themeColor(option.key, option.defaultColor)));
  }
  const QString originalStyle = view::ConfigStore::value(QStringLiteral("style"), QStringLiteral("0"));

  initial.configPath = ui::modulePageSettingsConfigPath(QCoreApplication::arguments());
  initial.dataRoot =
#if defined(ANT_UI_HAVE_TOOL)
      view::ConfigStore::dataRoot();
#else
      QCoreApplication::applicationDirPath();
#endif
  initial.applicationName = QCoreApplication::applicationName().isEmpty()
                                ? QStringLiteral("ANT UI")
                                : QCoreApplication::applicationName();
  initial.qtVersion = QString::fromLatin1(qVersion());
  initial.platformName = QSysInfo::prettyProductName();
  initial.recommendedLocalIp =
      serverAdvertiseIp_.isEmpty() ? firstLocalIPv4() : serverAdvertiseIp_;

  for (int i = 0; i < moduleDocks_.size(); ++i)
  {
    if (!isModulePageEnabled(i))
    {
      continue;
    }
    const ui::ModulePage page = static_cast<ui::ModulePage>(i);
    initial.startPages.append(
        ui::SettingsPageEntry{ui::modulePageKey(page), modulePageTitle(page)});
  }
  initial.link = settingsLinkSnapshot();
  initial.linkProvider = [this]() { return settingsLinkSnapshot(); };

  bool themePreviewed = false;
  ui::SettingsDialog dialog(initial, this);
  if (!pageKey.isEmpty())
  {
    dialog.selectPage(pageKey);
  }
  if (!networkEntry.isEmpty())
  {
    dialog.selectNetworkEntry(networkEntry);
  }
  connect(&dialog, &ui::SettingsDialog::connectRequested, this,
          [this](const QString& host, int port) { connectFromSettingsDialog(host, port); });
  connect(&dialog, &ui::SettingsDialog::disconnectRequested, this,
          &MainWindow::disconnectFromVehicle);
  connect(&dialog, &ui::SettingsDialog::themeColorsEdited, this,
          [this, &themePreviewed](const QMap<QString, QColor>& colors) {
            themePreviewed = true;
            for (auto it = colors.cbegin(); it != colors.cend(); ++it)
            {
              view::ConfigStore::setValue(it.key(), ui::themeColorText(it.value()));
            }
            view::ConfigStore::setValue(QStringLiteral("style"), QStringLiteral("0"));
            applyUiTheme();
          });
  const int result = dialog.exec();
  if (themePreviewed)
  {
    // 取消时恢复界面，保存时从预览前的配置判断变化。写入失败也保留原来的界面。
    for (auto it = originalThemeColors.cbegin(); it != originalThemeColors.cend(); ++it)
    {
      view::ConfigStore::setValue(it.key(), it.value());
    }
    view::ConfigStore::setValue(QStringLiteral("style"), originalStyle);
    applyUiTheme();
  }
  if (result == QDialog::Accepted)
  {
    applySettingsValues(dialog.values(), themePreviewed);
  }
}

void MainWindow::applySettingsValues(const ui::SettingsValues& values, bool themeColorsEdited)
{
  QSettings settings;
  const QString listenAddress = values.listenAddress.trimmed().isEmpty()
                                    ? QStringLiteral("127.0.0.1")
                                    : values.listenAddress.trimmed();
  const int listenPort = qBound(1024, values.listenPort, 65535);
  const bool listenChanged = listenAddress != bindAddress_ || listenPort != int(port_);

  const QString oldStartPage = settings.value(QStringLiteral("ui/start_page")).toString();
  const bool startPageChanged = oldStartPage != values.startPageKey;

  // 需求 7/8：样式颜色的归一化（配置文件/本机覆盖值非法时回退内置默认）。
  const auto normalizeStyleColor = [](const QString& text, const QString& fallback) {
    const QColor value(text.trimmed());
    return value.isValid() ? value : QColor(fallback);
  };

#if defined(ANT_UI_HAVE_TOOL)
  // 画布运行期实际读的是 ConfigStore（启动时由 ant_ui.json + QSettings 叠加而来），
  // 不是 QSettings 本身。保存前先抓运行期旧值：既用于提示文案，也用于判断点云颜色
  // 是否真的改了（没改就不写本机覆盖键，继续跟随配置文件）。
  const QColor oldRuntimeCanvas = normalizedCanvasBackground(
      view::ConfigStore::value(QStringLiteral("canvas_background")));
  const QColor oldRuntimeLabelColor = normalizedStationLabelColor(
      view::ConfigStore::value(QStringLiteral("label_color"),
                               view::defaultStationLabelColor()));
  // 需求 7/8：站点/路线颜色、线宽、加粗的运行期旧值（仅用于“是否真的改了”判断）。
  const QColor oldRuntimeStationColor =
      normalizeStyleColor(view::ConfigStore::value(QStringLiteral("station_color")),
                          view::defaultStationColor());
  const QColor oldRuntimeRouteColor =
      normalizeStyleColor(view::ConfigStore::value(QStringLiteral("route_color")),
                          view::defaultRouteColor());
  bool oldLineWidthOk = false;
  const double oldRuntimeLineWidth =
      view::ConfigStore::value(QStringLiteral("line_width")).toDouble(&oldLineWidthOk);
  const double oldEffectiveLineWidth =
      (oldLineWidthOk && oldRuntimeLineWidth > 0.0) ? oldRuntimeLineWidth : 0.024;
  const bool oldRuntimeLabelBold =
      view::ConfigStore::boolValue(QStringLiteral("station_label_bold"), true);
  const view::PointCloudColorOverrides oldRuntimePointOverrides =
      view::makePointCloudColorOverrides(
          view::ConfigStore::value(QStringLiteral("pointcloud_color_mode")),
          QColor(view::ConfigStore::value(QStringLiteral("pointcloud_color"))),
          QColor(view::ConfigStore::value(QStringLiteral("pointcloud_color_low"))),
          QColor(view::ConfigStore::value(QStringLiteral("pointcloud_color_high"))));
#else
  const QString oldCanvas = settings.value(QStringLiteral("param/canvas_background")).toString();
  const QColor oldRuntimeLabelColor = normalizedStationLabelColor(
      settings.value(QStringLiteral("param/label_color")).toString());
  // 纯壳构建没有 ConfigStore：样式旧值只能按 QSettings 覆盖键比较。
  const QColor oldRuntimeStationColor = normalizeStyleColor(
      settings.value(QStringLiteral("param/station_color")).toString(),
      view::defaultStationColor());
  const QColor oldRuntimeRouteColor = normalizeStyleColor(
      settings.value(QStringLiteral("param/route_color")).toString(),
      view::defaultRouteColor());
  const double oldEffectiveLineWidth =
      settings.value(QStringLiteral("param/line_width")).toDouble() > 0.0
          ? settings.value(QStringLiteral("param/line_width")).toDouble()
          : 0.024;
  const bool oldRuntimeLabelBold =
      settings.value(QStringLiteral("param/station_label_bold")).toString() !=
      QStringLiteral("false");
#endif

  if (values.startPageKey.isEmpty())
  {
    settings.remove(QStringLiteral("ui/start_page"));
  }
  else
  {
    settings.setValue(QStringLiteral("ui/start_page"), values.startPageKey);
  }
  settings.setValue(QStringLiteral("ui/auto_connect"), values.autoConnect);

  // 车体网关默认地址：空 = 清掉记忆值，「连接IP」仍回退内置默认 192.168.1.100。
  const QString vehicleHost = values.vehicleHost.trimmed();
  if (vehicleHost.isEmpty())
  {
    settings.remove(QStringLiteral("link/vehicleHost"));
    settings.remove(QStringLiteral("link/vehiclePort"));
  }
  else
  {
    settings.setValue(QStringLiteral("link/vehicleHost"), vehicleHost);
    settings.setValue(QStringLiteral("link/vehiclePort"), values.vehiclePort);
  }

  QColor canvas(values.canvasBackground);
  if (!canvas.isValid())
  {
    canvas = QColor(view::defaultCanvasBackground());
  }
  // 运行期生效值：「跟随 ant_ui.json」取配置文件里的 display.canvas_background
  // （与启动时查找顺序一致），否则用本次保存的自定义色。
  const QString effectiveCanvas = values.canvasFollowConfig
                                      ? configuredCanvasBackground()
                                      : canvas.name();
#if defined(ANT_UI_HAVE_TOOL)
  // 只用于提示文案：画布刷新本身无条件执行（见函数末尾）。按归一化后的运行期
  // 颜色比较，避免 `#ffffff` / `#FFFFFF` / 颜色名这类等价写法被误判成变化。
  const bool canvasChanged = normalizedCanvasBackground(effectiveCanvas) != oldRuntimeCanvas;
#else
  // 纯壳构建没有运行期 ConfigStore：保持原来的 QSettings 比较口径。
  const bool canvasChanged =
      values.canvasFollowConfig
          ? !oldCanvas.isEmpty()
          : oldCanvas.compare(canvas.name(), Qt::CaseInsensitive) != 0;
#endif
  if (values.canvasFollowConfig)
  {
    settings.remove(QStringLiteral("param/canvas_background"));
  }
  else
  {
    settings.setValue(QStringLiteral("param/canvas_background"), canvas.name());
  }
#if defined(ANT_UI_HAVE_TOOL)
  // 同步运行期配置：GlMapView 重新载入调色板、之后新建的地图视图都读
  // ConfigStore，而不是重新读 QSettings。
  view::ConfigStore::setValue(QStringLiteral("canvas_background"), effectiveCanvas);
#endif

  // 点云颜色：单色/高度渐变/跟随画布分别落到 param/pointcloud_color*；只有与
  // 当前生效值不同（pointColorsChanged）时才写，同一份值也同步进 ConfigStore，
  // 供运行期重载调色板与之后新建的地图视图使用。
  const view::PointCloudColorOverrides newPointOverrides = view::makePointCloudColorOverrides(
      values.pointColorMode, QColor(values.pointColor), QColor(values.pointColorLow),
      QColor(values.pointColorHigh));
#if defined(ANT_UI_HAVE_TOOL)
  // 只用于提示文案：与运行期 ConfigStore 的实际值比较，QSettings 旧值不代表
  // 画布当前正在用的点云颜色。
  const bool pointColorsChanged =
      !pointCloudColorOverridesEqual(oldRuntimePointOverrides, newPointOverrides);
#else
  const view::PointCloudColorOverrides oldPointOverrides = view::makePointCloudColorOverrides(
      settings.value(QStringLiteral("param/pointcloud_color_mode")).toString(),
      QColor(settings.value(QStringLiteral("param/pointcloud_color")).toString()),
      QColor(settings.value(QStringLiteral("param/pointcloud_color_low")).toString()),
      QColor(settings.value(QStringLiteral("param/pointcloud_color_high")).toString()));
  const bool pointColorsChanged =
      !pointCloudColorOverridesEqual(oldPointOverrides, newPointOverrides);
#endif
  if (pointColorsChanged)
  {
    // 只有真的改了颜色才写本机覆盖键：没改时保持现状，让 ant_ui.json 的
    // display.pointcloud_color* 继续生效（否则只改网络/字体也会把配置颜色固化成
    // 本机覆盖值）。显式改回默认 #55aaff 也要写覆盖值：配置文件可能已是别的颜色，
    // 只删除覆盖键会让“选默认”仍显示配置色，与界面选择不一致。
    //
    // QSettings 的键是 param/pointcloud_color*，运行期 GlMapView 读的是去掉 param/
    // 前缀的 ConfigStore 同名键。两处必须一起更新；只写 QSettings 会出现“保存后当前
    // 画布不变、重启后才按新颜色显示”。空值 = 无覆盖：GlMapView 把空模式/无效颜色
    // 按默认单色 #55aaff 处理。
#if defined(ANT_UI_HAVE_TOOL)
    view::ConfigStore::writeParamOverride(
        settings, QStringLiteral("pointcloud_color_mode"), newPointOverrides.mode);
    view::ConfigStore::writeParamOverride(
        settings, QStringLiteral("pointcloud_color"), newPointOverrides.single);
    view::ConfigStore::writeParamOverride(
        settings, QStringLiteral("pointcloud_color_low"), newPointOverrides.low);
    view::ConfigStore::writeParamOverride(
        settings, QStringLiteral("pointcloud_color_high"), newPointOverrides.high);
#else
    // 纯壳构建没有运行期 ConfigStore：与其它主题设置一样只写 QSettings。
    const auto writePointSetting = [&settings](const QString& key, const QString& value) {
      if (value.isEmpty())
      {
        settings.remove(key);
      }
      else
      {
        settings.setValue(key, value);
      }
    };
    writePointSetting(QStringLiteral("param/pointcloud_color_mode"), newPointOverrides.mode);
    writePointSetting(QStringLiteral("param/pointcloud_color"), newPointOverrides.single);
    writePointSetting(QStringLiteral("param/pointcloud_color_low"), newPointOverrides.low);
    writePointSetting(QStringLiteral("param/pointcloud_color_high"), newPointOverrides.high);
#endif
  }

  // 站点名标签颜色：与点云颜色同一套口径——只有真的改了才写本机覆盖键，
  // 没改时继续让 ant_ui.json 的 display.label_color 生效。显式改回默认颜色
  // 也写覆盖值，避免“配置文件是别的颜色、界面选默认却仍显示配置色”。
  const QColor newLabelColor = normalizedStationLabelColor(values.labelColor);
  const bool labelColorChanged = newLabelColor.rgb() != oldRuntimeLabelColor.rgb();
  if (labelColorChanged)
  {
    settings.setValue(QStringLiteral("param/label_color"), newLabelColor.name());
#if defined(ANT_UI_HAVE_TOOL)
    view::ConfigStore::setValue(QStringLiteral("label_color"), newLabelColor.name());
#endif
  }

  // 需求 7/8：站点颜色、路线颜色、路线线宽、站点名称加粗。口径与上面一致——
  // 只有真的改了才写本机覆盖键；没改时继续让 ant_ui.json 的 display.* 生效。
  const QColor newStationColor =
      normalizeStyleColor(values.stationColor, view::defaultStationColor());
  const QColor newRouteColor =
      normalizeStyleColor(values.routeColor, view::defaultRouteColor());
  const double newLineWidth = qBound(0.005, values.lineWidth, 0.5);
  const bool styleChanged =
      newStationColor.rgb() != oldRuntimeStationColor.rgb() ||
      newRouteColor.rgb() != oldRuntimeRouteColor.rgb() ||
      qAbs(newLineWidth - oldEffectiveLineWidth) > 1e-9 ||
      values.stationLabelBold != oldRuntimeLabelBold;
  if (styleChanged)
  {
    const QString boldText = values.stationLabelBold ? QStringLiteral("true")
                                                     : QStringLiteral("false");
    const QString lineWidthText = QString::number(newLineWidth, 'f', 3);
    settings.setValue(QStringLiteral("param/station_color"), newStationColor.name());
    settings.setValue(QStringLiteral("param/route_color"), newRouteColor.name());
    settings.setValue(QStringLiteral("param/line_width"), lineWidthText);
    settings.setValue(QStringLiteral("param/station_label_bold"), boldText);
#if defined(ANT_UI_HAVE_TOOL)
    view::ConfigStore::setValue(QStringLiteral("station_color"), newStationColor.name());
    view::ConfigStore::setValue(QStringLiteral("route_color"), newRouteColor.name());
    view::ConfigStore::setValue(QStringLiteral("line_width"), lineWidthText);
    view::ConfigStore::setValue(QStringLiteral("station_label_bold"), boldText);
#endif
  }

  // 字体设置：只有真的改了才写文件，避免只改网络设置时顺手新建/改写 ant_ui.json。
  const QString fontConfigPath =
      protocol::unifiedConfigWritePath(QCoreApplication::arguments());
  protocol::DisplayFontSetting currentFont;
  QString fontReadError;
  const bool fontConfigReadable =
      protocol::readDisplayFontSetting(fontConfigPath, &currentFont, &fontReadError);
  if (!fontConfigReadable)
  {
    qWarning().noquote()
        << QStringLiteral("读取字体配置失败，保存时按新值重写：%1").arg(fontReadError);
  }
  const QString requestedFamily = values.fontFamily.trimmed();
  const int requestedSize = qMax(0, values.fontSize);
  const bool fontChanged = !fontConfigReadable ||
                           requestedFamily != currentFont.family ||
                           requestedSize != currentFont.size;
  bool fontWriteOk = true;
  if (fontChanged)
  {
    protocol::DisplayFontSetting requestedFont;
    requestedFont.family = requestedFamily;
    requestedFont.size = requestedSize;
    QString fontWriteError;
    if (protocol::writeDisplayFontSetting(fontConfigPath, requestedFont, &fontWriteError))
    {
      // 配置文件是字体的持久化来源：清掉现场可能残留的 QSettings 覆盖值，
      // 避免下次启动仍被旧字体压住（字体键本身不在设置窗口里写 QSettings）。
      settings.remove(QStringLiteral("param/font_family"));
      settings.remove(QStringLiteral("param/font_size"));
#if defined(ANT_UI_HAVE_TOOL)
      // 运行期重载从 ConfigStore 读字体：先把新值放进去，再 FontSettings::reload()。
      view::ConfigStore::setValue(QStringLiteral("font_family"), requestedFamily);
      view::ConfigStore::setValue(QStringLiteral("font_size"),
                                  QString::number(requestedSize));
#endif
    }
    else
    {
      fontWriteOk = false;
      QMessageBox::warning(
          this, QStringLiteral("字体设置"),
          QStringLiteral("字体设置未能写入配置文件：\n%1\n\n%2")
              .arg(QDir::toNativeSeparators(fontConfigPath), fontWriteError));
    }
  }

  // 需求 13/设置窗口：界面配色写入 ant_ui.json 的 display.theme_*。只有颜色
  // 真的变化时才写文件，避免只改网络/字体时顺手改写配色；写入成功后再同步
  // ConfigStore 并立即重算主窗口外壳、部署工具页和站点/路线面板的样式。
  QMap<QString, QString> themeColorsToWrite;
  bool themeColorsChanged = themeColorsEdited && ui::uiStyleIsOne();
  for (const ui::ThemeColorOption& option : ui::themeColorOptions())
  {
    if (!values.themeColors.contains(option.key))
    {
      continue;
    }
    const QColor requested(values.themeColors.value(option.key).trimmed());
    const QColor normalized = requested.isValid() ? requested : QColor(option.defaultColor);
    themeColorsToWrite.insert(option.key, ui::themeColorText(normalized));
    if (normalized.rgba() != ui::themeColor(option.key, option.defaultColor).rgba())
    {
      themeColorsChanged = true;
    }
  }
  bool themeColorsWriteOk = true;
  if (themeColorsChanged)
  {
    QString themeWriteError;
    if (protocol::writeDisplayThemeColors(fontConfigPath, themeColorsToWrite,
                                          &themeWriteError))
    {
      for (auto it = themeColorsToWrite.constBegin();
           it != themeColorsToWrite.constEnd(); ++it)
      {
        view::ConfigStore::setValue(it.key(), it.value());
      }
      view::ConfigStore::setValue(QStringLiteral("style"), QStringLiteral("0"));
    }
    else
    {
      themeColorsWriteOk = false;
      QMessageBox::warning(
          this, QStringLiteral("界面配色"),
          QStringLiteral("界面配色未能写入配置文件：\n%1\n\n%2")
              .arg(QDir::toNativeSeparators(fontConfigPath), themeWriteError));
    }
  }

  if (themeColorsChanged && themeColorsWriteOk)
  {
    applyUiTheme();
  }

  if (listenChanged)
  {
    bindAddress_ = listenAddress;
    port_ = static_cast<quint16>(listenPort);
    saveSettings();
    serverPeers_.clear();
    server_->stop();
    startListening();
    appendCommLogSafe(QStringLiteral("INFO"),
                      QStringLiteral("监听设置已更新：%1").arg(describeEndpoint()));
  }

  // 主题立即生效：字体/画布/点云不走「下次启动」，保存后直接落到当前界面。
  //
  // 画布刷新必须无条件执行：只要保存成功就对所有存活画布重载一次调色板，不依赖
  // canvasChanged / pointColorsChanged。颜色差异标志只用于提示文案，否则会出现
  // “提示已生效、实际没刷新”，或者“只改启动页/网络时画布收不到任何刷新请求”。
  // 画布/点云颜色在写入前已同步进 ConfigStore；字体由 FontSettings::reload()
  // 重新应用到全部已创建控件，两者互不依赖。
#if defined(ANT_UI_HAVE_TOOL)
  const int refreshedCanvases = view::refreshAllCanvasPalettes();
  if (fontChanged && fontWriteOk)
  {
    view::FontSettings::reload();
#if defined(ANT_UI_DEPLOY_PAGE)
    // 提示字号为「跟随全局」时，QToolTip 的字体也要在全局字体重载后重新取基础字体。
    if (jsonDeployPage_ != nullptr)
    {
      jsonDeployPage_->refreshUiTheme();
    }
#endif
  }
#if defined(ANT_UI_DEPLOY_PAGE)
  // 站点名颜色与站点/路线/线宽/加粗都写在 Marker/画布文字里，调色板刷新不会改已生成的
  // 图元；必须让部署页重新读样式并重发底图 Marker。没有部署页/没有地图时安全返回。
  if ((labelColorChanged || styleChanged) && jsonDeployPage_ != nullptr)
  {
    jsonDeployPage_->refreshCanvasMarkerStyle();
  }
#endif
  qInfo().noquote()
      << QStringLiteral("设置保存后刷新画布：%1 个视图（画布变化=%2，点云变化=%3，"
                        "站点名颜色变化=%4，图元样式变化=%5）")
             .arg(refreshedCanvases)
             .arg(canvasChanged ? QStringLiteral("是") : QStringLiteral("否"),
                  pointColorsChanged ? QStringLiteral("是") : QStringLiteral("否"),
                  labelColorChanged ? QStringLiteral("是") : QStringLiteral("否"),
                  styleChanged ? QStringLiteral("是") : QStringLiteral("否"));
#endif

  QString message = QStringLiteral("设置已保存");
  // appliedItems：已经真实作用到当前界面的项。
  // deferredCanvasItems：配色确实变了、但当前没有画布，打开画布后才生效的项。
  QStringList appliedItems;
  QStringList deferredCanvasItems;
  QStringList restartItems;
#if defined(ANT_UI_HAVE_TOOL)
  if (canvasChanged)
  {
    if (refreshedCanvases > 0)
    {
      appliedItems.append(QStringLiteral("画布配色"));
    }
    else
    {
      deferredCanvasItems.append(QStringLiteral("画布配色"));
    }
  }
  if (pointColorsChanged)
  {
    if (refreshedCanvases > 0)
    {
      appliedItems.append(QStringLiteral("点云颜色"));
    }
    else
    {
      deferredCanvasItems.append(QStringLiteral("点云颜色"));
    }
  }
#if defined(ANT_UI_DEPLOY_PAGE)
  if (labelColorChanged)
  {
    if (jsonDeployPage_ != nullptr)
    {
      appliedItems.append(QStringLiteral("站点名颜色"));
    }
    else
    {
      deferredCanvasItems.append(QStringLiteral("站点名颜色"));
    }
  }
  // 需求 7/8：站点/路线颜色、线宽、加粗同样是 Marker 侧样式，依赖部署页重发。
  if (styleChanged)
  {
    if (jsonDeployPage_ != nullptr)
    {
      appliedItems.append(QStringLiteral("站点/路线样式"));
    }
    else
    {
      deferredCanvasItems.append(QStringLiteral("站点/路线样式"));
    }
  }
#else
  if (labelColorChanged)
  {
    deferredCanvasItems.append(QStringLiteral("站点名颜色"));
  }
  if (styleChanged)
  {
    deferredCanvasItems.append(QStringLiteral("站点/路线样式"));
  }
#endif
  if (fontChanged && fontWriteOk)
  {
    appliedItems.append(QStringLiteral("界面字体"));
  }
#else
  // 纯壳构建不编译视图/字体运行期模块：保持原来的下次启动措辞。
  if (canvasChanged)
  {
    restartItems.append(QStringLiteral("画布配色"));
  }
  if (pointColorsChanged)
  {
    restartItems.append(QStringLiteral("点云颜色"));
  }
  if (labelColorChanged)
  {
    restartItems.append(QStringLiteral("站点名颜色"));
  }
  if (styleChanged)
  {
    restartItems.append(QStringLiteral("站点/路线样式"));
  }
  if (fontChanged && fontWriteOk)
  {
    restartItems.append(QStringLiteral("字体设置"));
  }
#endif
  if (themeColorsChanged && themeColorsWriteOk)
  {
    appliedItems.append(QStringLiteral("界面配色"));
  }
  if (startPageChanged)
  {
    restartItems.append(QStringLiteral("启动页"));
  }
  if (!appliedItems.isEmpty())
  {
    message += QStringLiteral("，%1已生效").arg(appliedItems.join(QStringLiteral("、")));
  }
  if (listenChanged)
  {
    message += QStringLiteral("，监听设置已更新");
  }
  if (!deferredCanvasItems.isEmpty())
  {
    // 没有画布可刷新时不能写“已生效”：打开画布后新建的视图会读 ConfigStore，
    // 那时才真正应用。
    message += QStringLiteral("；当前无画布，%1将在打开画布后生效")
                   .arg(deferredCanvasItems.join(QStringLiteral("、")));
  }
  if (!restartItems.isEmpty())
  {
    message += QStringLiteral("（%1将在重启后生效）")
                   .arg(restartItems.join(QStringLiteral("、")));
  }
  if (fontChanged && !fontWriteOk)
  {
    message += QStringLiteral("（字体设置写入失败）");
  }
  showStatusMessage(message, 4000);
}

int MainWindow::initialPageIndex() const
{
  const QString key =
      QSettings().value(QStringLiteral("ui/start_page")).toString().trimmed();
  if (!key.isEmpty())
  {
    for (int i = 0; i < ui::modulePageIndex(ui::ModulePage::Count); ++i)
    {
      if (isModulePageEnabled(i) &&
          ui::modulePageKey(static_cast<ui::ModulePage>(i)) == key)
      {
        return i;
      }
    }
    qWarning().noquote()
        << QStringLiteral("启动页 %1 不可用（未启用或不存在），回退第一个启用页").arg(key);
  }
  return firstVisiblePageIndex();
}

void MainWindow::autoConnectVehicleIfRequested()
{
  QSettings settings;
  if (!settings.value(QStringLiteral("ui/auto_connect"), false).toBool())
  {
    return;
  }
  // --connect 会在 show() 后同步调用 connectToEndpoint，vehicleHost_ 已非空时不再重复发起。
  if (client_ == nullptr || client_->connected() || !vehicleHost_.isEmpty())
  {
    return;
  }
  const QString host =
      settings.value(QStringLiteral("link/vehicleHost")).toString().trimmed();
  const int port = settings.value(QStringLiteral("link/vehiclePort"), 9100).toInt();
  if (host.isEmpty())
  {
    qWarning().noquote() << QStringLiteral("启动自动连接已开启，但未记录车体网关地址");
    return;
  }
  if (port < 1024 || port > 65535)
  {
    qWarning().noquote() << QStringLiteral("启动自动连接的端口非法：%1").arg(port);
    return;
  }
  appendCommLogSafe(QStringLiteral("INFO"),
                    QStringLiteral("启动自动连接车体 %1:%2…").arg(host).arg(port));
  connectToEndpoint(QStringLiteral("%1:%2").arg(host).arg(port));
}

ui::SettingsLinkSnapshot MainWindow::settingsLinkSnapshot() const
{
  ui::SettingsLinkSnapshot snapshot;
  if (client_ == nullptr || server_ == nullptr)
  {
    return snapshot;
  }
  snapshot.connected = client_->connected();
  snapshot.autoReconnect = client_->autoReconnectEnabled();
  if (!vehicleHost_.isEmpty())
  {
    snapshot.endpoint = QStringLiteral("%1:%2").arg(vehicleHost_).arg(int(vehiclePort_));
  }
  snapshot.linkState = linkStateText();
  snapshot.protocol = client_->protocolV2() ? QStringLiteral("v2 三连接")
                                            : QStringLiteral("v1 单连接");
  QStringList capabilities;
  if (gatewaySupportsFileService_)
  {
    capabilities.append(QStringLiteral("文件服务"));
  }
  if (gatewaySupportsDynamicTopics_)
  {
    capabilities.append(QStringLiteral("动态订阅"));
  }
  snapshot.capabilities = capabilities.isEmpty()
                              ? QStringLiteral("—")
                              : capabilities.join(QStringLiteral(" · "));
  snapshot.rttMs = linkHealth_.smoothedRttMs();
  snapshot.maxRttMs = linkHealth_.maxRttMs();
  snapshot.jitterMs = linkHealth_.jitterMs();
  snapshot.listening = server_->listening();
  snapshot.listenState = describeEndpoint();
  snapshot.listenEndpoint = QStringLiteral("%1:%2").arg(bindAddress_).arg(int(port_));
  snapshot.serverPeers = serverPeers_.values();
  std::sort(snapshot.serverPeers.begin(), snapshot.serverPeers.end());
  return snapshot;
}

void MainWindow::connectFromSettingsDialog(const QString& host, int port)
{
  const QString trimmed = host.trimmed();
  if (client_ == nullptr || trimmed.isEmpty() || port < 1024 || port > 65535)
  {
    return;
  }
  if (client_->connected() && vehicleHost_ == trimmed && int(vehiclePort_) == port)
  {
    showStatusMessage(QStringLiteral("已连接 %1:%2").arg(trimmed).arg(port), 3000);
    return;
  }
  // 设置窗口的「连接」已在对话框里确认过切换；这里只负责断开旧连接再建新连接。
  if (client_->connected())
  {
    disconnectFromVehicle();
  }
  beginVehicleConnection(trimmed, static_cast<quint16>(port), true);
  showStatusMessage(QStringLiteral("正在连接车体 %1:%2…").arg(trimmed).arg(port), 3000);
}

void MainWindow::beginVehicleConnection(const QString& host, quint16 port,
                                        bool rememberEndpoint)
{
  if (client_ == nullptr || host.trimmed().isEmpty() || port == 0)
  {
    return;
  }
  vehicleHost_ = host.trimmed();
  vehiclePort_ = port;
  if (rememberEndpoint)
  {
    QSettings settings;
    settings.setValue(QStringLiteral("link/vehicleHost"), vehicleHost_);
    settings.setValue(QStringLiteral("link/vehiclePort"), vehiclePort_);
  }
  qInfo().noquote() << QStringLiteral("正在连接车体 %1:%2")
                           .arg(vehicleHost_).arg(int(vehiclePort_));

  linkHealth_.reset();
  pendingPings_.clear();
  client_->startAutoReconnect(vehicleHost_, vehiclePort_);
  refreshLinkStatus();
  appendCommLogSafe(QStringLiteral("INFO"),
                    QStringLiteral("正在连接车体 %1:%2…").arg(vehicleHost_).arg(int(vehiclePort_)));
}

QString MainWindow::linkStateText() const
{
  if (client_ == nullptr)
  {
    return QStringLiteral("未连接");
  }
  if (!client_->connected())
  {
    return client_->autoReconnectEnabled() && !vehicleHost_.isEmpty()
               ? QStringLiteral("未连接（自动重连中）")
               : QStringLiteral("未连接");
  }
  if (!protocol::ProtocolConfig::instance().heartbeatEnabled())
  {
    return QStringLiteral("已连接（心跳关闭）");
  }
  const protocol::LinkState state =
      linkHealth_.stateAt(QDateTime::currentMSecsSinceEpoch());
  return QString::fromUtf8(protocol::LinkHealth::describe(state));
}

QString MainWindow::configuredCanvasBackground() const
{
  const QString path =
      ui::modulePageSettingsConfigPath(QCoreApplication::arguments());
  if (!path.isEmpty())
  {
    QJsonObject display;
    if (protocol::readConfigSection(path, protocol::configSectionDisplay(), &display, nullptr) ==
        protocol::ConfigSectionResult::Loaded)
    {
      const QJsonValue value = display.value(QStringLiteral("canvas_background"));
      if (value.isString())
      {
        const QString text = value.toString().trimmed();
        if (!text.isEmpty())
        {
          return text;
        }
      }
    }
  }
  return view::defaultCanvasBackground();
}

void MainWindow::createTopChrome()
{
  auto* chrome = new QWidget(this);
  chrome->setObjectName(QStringLiteral("mainWindowTopChrome"));
  auto* layout = new QVBoxLayout(chrome);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  titleBar_ = new ui::WindowTitleBar(chrome);
  menuBar_ = new QMenuBar(chrome);
  menuBar_->setObjectName(QStringLiteral("mainMenuBar"));
  menuBar_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  layout->addWidget(titleBar_);
  layout->addWidget(menuBar_);
  setMenuWidget(chrome);

  connect(titleBar_, &ui::WindowTitleBar::minimizeRequested, this,
          [this]() { showMinimized(); });
  connect(titleBar_, &ui::WindowTitleBar::maximizeRequested, this,
          [this]() { showMaximized(); });
  connect(titleBar_, &ui::WindowTitleBar::restoreRequested, this,
          [this]() { showNormal(); });
  connect(titleBar_, &ui::WindowTitleBar::closeRequested, this,
          [this]() { close(); });
}

void MainWindow::createMenus()
{
  const bool deploymentEnabled = isModulePageEnabled(ui::ModulePage::Deployment);
  // 全局菜单栏各项的显示/隐藏来自 ant_ui.json 的 display.menus（缺省与旧行为一致）。
  const QVector<ui::MenuBarItemSetting> menuSettings = ui::resolveMenuBarSettings();
  const auto menuItemVisible = [&menuSettings](ui::MenuBarItem item) {
    for (const ui::MenuBarItemSetting& setting : menuSettings)
    {
      if (setting.item == item)
      {
        return setting.visible;
      }
    }
    return ui::defaultMenuBarItemVisible(item);
  };

  QMenu* fileMenu = menuBar_->addMenu(QStringLiteral("文件"));
  fileMenu->setObjectName(QStringLiteral("fileMenu"));
  addDemoAction(fileMenu, QStringLiteral("打开地图"));
  addDemoAction(fileMenu, QStringLiteral("保存地图"));
  fileMenu->addSeparator();
  QAction* exitAction = fileMenu->addAction(QStringLiteral("退出"));
  connect(exitAction, &QAction::triggered, this, &QWidget::close);

  // 导出入口默认只保留代码/action，不在全局菜单栏显示；可用 display.menus.export
  // 打开（见 ant_ui.json）。
  QMenu* exportMenu = menuBar_->addMenu(QStringLiteral("导出"));
  exportMenu->setObjectName(QStringLiteral("exportMenu"));
  addDemoAction(exportMenu, QStringLiteral("导出设置"));
  addDemoAction(exportMenu, QStringLiteral("导出记录"));

  // 运行入口同理：默认隐藏，display.menus.run 可打开。
  QMenu* runMenu = menuBar_->addMenu(QStringLiteral("运行"));
  runMenu->setObjectName(QStringLiteral("runMenu"));
  QAction* startEditorAction = runMenu->addAction(QStringLiteral("启动编辑器"));
  connect(startEditorAction, &QAction::triggered, this, &MainWindow::startEditor);
  startEditorAction->setEnabled(deploymentEnabled);
  QAction* stopEditorAction = runMenu->addAction(QStringLiteral("停止编辑器"));
  connect(stopEditorAction, &QAction::triggered, this, &MainWindow::stopEditor);
  stopEditorAction->setEnabled(deploymentEnabled);
  runMenu->addSeparator();
  QAction* listenAction = runMenu->addAction(QStringLiteral("监听设置…"));
  connect(listenAction, &QAction::triggered, this, &MainWindow::openListenSettings);

  QMenu* vehicleFileMenu = menuBar_->addMenu(QStringLiteral("车体文件"));
  vehicleFileMenu->setObjectName(QStringLiteral("vehicleFileMenu"));

  QAction* connectIpAction = vehicleFileMenu->addAction(QStringLiteral("连接IP…"));
  connectIpAction->setObjectName(QStringLiteral("connectIpAction"));
  connect(connectIpAction, &QAction::triggered, this, &MainWindow::connectToVehicle);

  QAction* viewVehicleFilesAction = vehicleFileMenu->addAction(QStringLiteral("查看文件…"));
  viewVehicleFilesAction->setObjectName(QStringLiteral("viewVehicleFilesAction"));
  connect(viewVehicleFilesAction, &QAction::triggered, this, &MainWindow::viewVehicleFiles);

  QMenu* importVehicleMenu = vehicleFileMenu->addMenu(QStringLiteral("导入"));
  importVehicleMenu->setObjectName(QStringLiteral("importVehicleMenu"));
  QAction* importMapAction = importVehicleMenu->addAction(QStringLiteral("地图…"));
  importMapAction->setObjectName(QStringLiteral("importVehicleMapAction"));
  connect(importMapAction, &QAction::triggered, this,
          [this]() { importFromVehicle(VehicleImportKind::Map); });
  QAction* importModelAction = importVehicleMenu->addAction(QStringLiteral("模型…"));
  importModelAction->setObjectName(QStringLiteral("importVehicleModelAction"));
  connect(importModelAction, &QAction::triggered, this,
          [this]() { importFromVehicle(VehicleImportKind::Model); });
  QAction* importPointCloudAction = importVehicleMenu->addAction(QStringLiteral("点云图…"));
  importPointCloudAction->setObjectName(QStringLiteral("importVehiclePointCloudAction"));
  connect(importPointCloudAction, &QAction::triggered, this,
          [this]() { importFromVehicle(VehicleImportKind::PointCloud); });

  // 导入地图/模型/点云最终都写进部署工具页；页面禁用时不再提供入口。
  importVehicleMenu->menuAction()->setEnabled(deploymentEnabled);
  if (!deploymentEnabled)
  {
    importVehicleMenu->menuAction()->setToolTip(
        QStringLiteral("部署工具页已按 display.pages 禁用"));
  }

  vehicleFileMenu->addSeparator();
  QAction* disconnectAction = vehicleFileMenu->addAction(QStringLiteral("退出连接"));
  disconnectAction->setObjectName(QStringLiteral("disconnectVehicleAction"));
  connect(disconnectAction, &QAction::triggered, this, &MainWindow::disconnectFromVehicle);

  // 地图编辑统一在「部署工具」页内完成：全局菜单不再提供「视图 → 地图视图…」入口。
  // openMapView()/openMapViewAt() 仍保留给未编入工具源码时的回退页和 --open-map。

  windowMenu_ = menuBar_->addMenu(QStringLiteral("窗口"));
  windowMenu_->setObjectName(QStringLiteral("windowMenu"));

  // 「日志 / 快捷键 / 版本帮助」接在「窗口」之后，全部左置、从左到右顺序排列。
  QMenu* logMenu = menuBar_->addMenu(QStringLiteral("日志"));
  logMenu->setObjectName(QStringLiteral("logMenu"));
  // 用户要求的入口：菜单栏「日志 → 日志服务器」。选择后在弹出的窗口里填写
  // 服务器/车辆 IP（完整 Base URL）、选择入口并用账号密码登录；窗口内含
  // 「日志下载」与「留存配置」两个页签。主动调用 HTTP 接口，不经过 HP-Socket
  // 网关，不需要 API Key、签名或回调地址。
  QAction* logServerAction = logMenu->addAction(QStringLiteral("日志服务器"));
  logServerAction->setObjectName(QStringLiteral("logServerAction"));
  logServerAction->setToolTip(
      QStringLiteral("连接日志服务器 IP：填写中央服务器或车端局域网入口，登录后下载行车日志或配置留存"));
  connect(logServerAction, &QAction::triggered, this, &MainWindow::openLogServerDialog);
  QAction* receiveLogAction = logMenu->addAction(QStringLiteral("接收车体日志"));
  receiveLogAction->setObjectName(QStringLiteral("receiveVehicleLogAction"));
  connect(receiveLogAction, &QAction::triggered, this, &MainWindow::receiveVehicleLogs);
  QAction* logSeparator = logMenu->addSeparator();
  QAction* exportLogAction = logMenu->addAction(QStringLiteral("导出日志"));
  exportLogAction->setObjectName(QStringLiteral("exportLogAction"));
  exportLogAction->setToolTip(
      QStringLiteral("将后台输出与操作日志打包为 ZIP，保存到本机或车体"));
  connect(exportLogAction, &QAction::triggered, this, &MainWindow::exportLogs);

  // 「设置」直接挂在菜单栏上：点击即打开分页设置窗口，不是下拉菜单。
  QAction* settingsAction = new QAction(QStringLiteral("设置"), this);
  settingsAction->setObjectName(QStringLiteral("settingsAction"));
  menuBar_->addAction(settingsAction);
  connect(settingsAction, &QAction::triggered, this, [this]() { openSettingsDialog(); });

  // 「快捷键」和「设置」一样直接挂在菜单栏上：点击即打开只读的一览窗口，不是下拉菜单。
  QAction* shortcutAction = new QAction(QStringLiteral("快捷键"), this);
  shortcutAction->setObjectName(QStringLiteral("shortcutOverviewAction"));
  shortcutAction->setToolTip(
      QStringLiteral("打开快捷键一览（只读；窗口自身不注册任何快捷键）"));
  menuBar_->addAction(shortcutAction);
  connect(shortcutAction, &QAction::triggered, this, &MainWindow::openShortcutOverview);

  QAction* versionHelp = menuBar_->addAction(QStringLiteral("版本帮助"));
  versionHelp->setObjectName(QStringLiteral("versionHelpAction"));
  versionHelp->setToolTip(QStringLiteral("查看当前版本与更新记录"));
  connect(versionHelp, &QAction::triggered, this, &MainWindow::openVersionHelp);

  // display.menus：只隐藏入口，不销毁菜单/action（程序内触发与快捷键不受影响）。
  fileMenu->menuAction()->setVisible(menuItemVisible(ui::MenuBarItem::File));
  exportMenu->menuAction()->setVisible(menuItemVisible(ui::MenuBarItem::Export));
  runMenu->menuAction()->setVisible(menuItemVisible(ui::MenuBarItem::Run));
  vehicleFileMenu->menuAction()->setVisible(menuItemVisible(ui::MenuBarItem::VehicleFile));
  windowMenu_->menuAction()->setVisible(menuItemVisible(ui::MenuBarItem::Window));
  // display.log_menu 只控制菜单入口。隐藏导出入口时保留本机日志采集。
  const auto logItems = ui::resolveLogMenuSettings();
  const bool showExport = logItems.exportLog && logSettings_.enabled;
  const bool showBeforeSeparator = logItems.logServer || logItems.receiveVehicleLog;
  logServerAction->setVisible(logItems.logServer);
  receiveLogAction->setVisible(logItems.receiveVehicleLog);
  exportLogAction->setVisible(showExport);
  logSeparator->setVisible(showBeforeSeparator && showExport);
  logMenu->menuAction()->setVisible(menuItemVisible(ui::MenuBarItem::Log) &&
                                    (showBeforeSeparator || showExport));
  settingsAction->setVisible(menuItemVisible(ui::MenuBarItem::Settings));
  shortcutAction->setVisible(menuItemVisible(ui::MenuBarItem::Shortcuts));
  versionHelp->setVisible(menuItemVisible(ui::MenuBarItem::Help));

  bool anyVisibleMenu = false;
  for (QAction* action : menuBar_->actions())
  {
    if (action->isVisible())
    {
      anyVisibleMenu = true;
      break;
    }
  }
  if (!anyVisibleMenu)
  {
    // 允许展示机/定制界面把整个菜单栏藏掉；全隐藏时不留下一条空菜单栏。
    menuBar_->setVisible(false);
    qWarning().noquote()
        << QStringLiteral("显示配置：display.menus 隐藏了全部菜单，"
                          "菜单栏整体隐藏");
  }
}


void MainWindow::openShortcutOverview()
{
  if (shortcutOverview_ == nullptr)
  {
    shortcutOverview_ = new ui::ShortcutOverviewDialog(this);
  }
  shortcutOverview_->show();
  shortcutOverview_->raise();
  shortcutOverview_->activateWindow();
}

void MainWindow::openVersionHelp()
{
  // 版本信息窗口是模态的短生命周期对象：在栈上创建、exec() 返回即析构，
  // 所有子控件（含 QTextBrowser 文档与 AntButton 动画）随之释放。
  // 不保存裸指针，也不使用 WA_DeleteOnClose + show()，因此不会残留窗口或泄漏。
  ui::AboutDialog dialog(this);
  dialog.exec();
}

void MainWindow::openLogServerDialog()
{
  if (logServerDialog_ == nullptr)
  {
    const QString connectedVehicleHost =
        (client_ != nullptr && client_->connected()) ? vehicleHost_ : QString();
    logServerDialog_ = new ui::LogServerDialog(
        this, ui::resolveLogServerShowRetention(), connectedVehicleHost);
    // 关闭窗口即删除：释放两个页签、所有定时器、在途请求和内存 Cookie；
    // 避免关闭后后台轮询/时钟继续运行或隐藏窗口长期占用资源。
    logServerDialog_->setAttribute(Qt::WA_DeleteOnClose, true);
  }
  if (logServerDialog_ != nullptr)
  {
    logServerDialog_->show();
    logServerDialog_->raise();
    logServerDialog_->activateWindow();
  }
}

void MainWindow::addDemoAction(QMenu* menu, const QString& text)
{
  QAction* action = menu->addAction(text);
  connect(action, &QAction::triggered, this, [this, text]() {
    showStatusMessage(QStringLiteral("静态界面示例：%1 暂未接入").arg(text), 2500);
  });
}

QString MainWindow::currentOperationLogText() const
{
  QString text;
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ != nullptr)
  {
    // 操作日志控件由部署工具页创建并归 OperationLogDialog 托管；导出时取当前
    // 保留的全部条目（包括被搜索/类型筛选暂时隐藏的条目），不改变界面过滤状态。
    forklift_nav::EditorLogWidget* logWidget =
        jsonDeployPage_->findChild<forklift_nav::EditorLogWidget*>();
    if (logWidget != nullptr)
    {
      text = logWidget->exportText();
    }
  }
#endif
  const QString runtimeOperations = storage::RuntimeLog::instance().operationText();
  if (!text.isEmpty() && !runtimeOperations.isEmpty() && !text.endsWith(QLatin1Char('\n')))
  {
    text += QLatin1Char('\n');
  }
  text += runtimeOperations;
  return text;
}

QString MainWindow::logToolPageTitle(int pageIndex) const
{
  if (pageIndex < 0 || pageIndex >= modulePageSettings_.size())
  {
    return QStringLiteral("未知");
  }
  return ui::defaultModulePageTitle(modulePageSettings_.at(pageIndex).page);
}

void MainWindow::recordMouseClick(QWidget* widget, const QMouseEvent& event)
{
  if (widget == nullptr || !widget->isEnabled() || event.button() != Qt::LeftButton)
  {
    return;
  }

  QString name;
  if (auto* button = qobject_cast<QAbstractButton*>(widget))
  {
    if (!button->isDown() || !button->rect().contains(event.pos()))
    {
      return;
    }
    name = button->text();
    if (name.trimmed().isEmpty())
    {
      name = button->accessibleName();
    }
    if (name.trimmed().isEmpty())
    {
      name = button->toolTip();
    }
  }
  else
  {
    QAction* action = nullptr;
    if (auto* menu = qobject_cast<QMenu*>(widget))
    {
      action = menu->actionAt(event.pos());
    }
    else if (auto* menuBar = qobject_cast<QMenuBar*>(widget))
    {
      action = menuBar->actionAt(event.pos());
    }
    if (action == nullptr || !action->isEnabled() || action->isSeparator() ||
        action->menu() != nullptr)
    {
      return;
    }
    name = action->text().section(QLatin1Char('\t'), 0, 0);
  }

  if (name.trimmed().isEmpty())
  {
    name = widget->objectName();
  }
  int pageIndex = activeModulePageIndex_;
  QWidget* owner = widget;
  for (; owner != nullptr && owner != this; owner = owner->parentWidget())
  {
    if (auto* dock = qobject_cast<QDockWidget*>(owner))
    {
      const int index = moduleDocks_.indexOf(dock);
      if (index >= 0)
      {
        pageIndex = index;
      }
    }
  }
  if (owner != this)
  {
    return;
  }

  name = name.simplified().left(160);
  storage::RuntimeLog::instance().appendOperationLogLine(
      QStringLiteral("鼠标点击"),
      QStringLiteral("[%1] %2").arg(
          logToolPageTitle(pageIndex), name.isEmpty() ? QStringLiteral("未命名按钮") : name));
}

void MainWindow::receiveVehicleLogs()
{
  if (vehicleLogProgress_ && vehicleLogProgress_->isActive())
  {
    vehicleLogProgress_->showDetails();
    return;
  }
  if (!ensureVehicleConnected())
  {
    return;
  }
  const QString title = QStringLiteral("接收车体日志");
  if (!client_->protocolV2())
  {
    QMessageBox::information(this, title, QStringLiteral("接收车体日志需要 v2 文件通道，请检查车体网关版本和协议配置。"));
    return;
  }
  const quint64 connection = client_->vehicleLogConnection();
  if (connection == 0)
  {
    QMessageBox::information(this, title, QStringLiteral("车体文件通道尚未连接，请稍后重试。"));
    return;
  }
  if (vehicleLogState_ != QLatin1String("ready"))
  {
    QString text;
    if (vehicleLogState_ == QLatin1String("unconfigured"))
    {
      text = QStringLiteral("车体日志目录不可用，请检查车体网关 bus.yaml 的 bus.log_root。");
    }
    else if (!protocol::ProtocolConfig::instance().heartbeatEnabled())
    {
      text = QStringLiteral("请开启协议心跳，以获取车体日志接收能力。");
    }
    else if (linkHealth_.pongs() == 0)
    {
      text = QStringLiteral("正在等待车体网关报告日志接收能力，请稍后重试。");
    }
    else
    {
      text = QStringLiteral("当前车体网关不支持接收车体日志，请升级网关。");
    }
    QMessageBox::information(this, title, text);
    return;
  }
  if (!vehicleLogReceiver_)
  {
    vehicleLogReceiver_ = std::make_unique<protocol::VehicleLogReceiver>(client_);
    connect(vehicleLogReceiver_.get(), &protocol::VehicleLogReceiver::progress, this,
            [this](qint64 completed, qint64 total, double bytesPerSecond) {
      if (vehicleLogProgress_ && !shuttingDown_)
      {
        vehicleLogProgress_->setProgress(completed, total, bytesPerSecond);
      }
    });
    connect(vehicleLogReceiver_.get(), &protocol::VehicleLogReceiver::finished, this,
            [this](const QString& path, const QString& error) {
      if (vehicleLogProgress_ && !shuttingDown_)
      {
        vehicleLogProgress_->setFinished(path, error);
      }
    });
  }

  ui::VehicleFileBrowserDialog browser(ui::VehicleFileBrowserDialog::Purpose::ReceiveVehicleLogs,
      [this, connection](const QString& path, view::IRemoteFs::ListCallback callback) {
        vehicleLogReceiver_->list(connection, path, std::move(callback));
      }, this);
  const bool selected = browser.exec() == QDialog::Accepted;
  vehicleLogReceiver_->abandonList();
  if (!selected || shuttingDown_) return;

  QSettings settings;
  const QString directoryKey = QStringLiteral("vehicleLogReceive/localDirectory");
  const QString destination = QFileDialog::getExistingDirectory(
      this, QStringLiteral("选择车体日志的本机保存位置"),
      settings.value(directoryKey, QDir::homePath()).toString());
  if (destination.isEmpty() || shuttingDown_) return;
  if (client_->vehicleLogConnection() != connection)
  {
    QMessageBox::warning(this, title, QStringLiteral("车体文件连接已断开或切换，请重新选择车体日志。"));
    return;
  }
  settings.setValue(directoryKey, destination);
  if (vehicleLogProgress_)
  {
    vehicleLogProgress_->hide();
    vehicleLogProgress_->deleteLater();
  }
  vehicleLogProgress_ = new ui::VehicleLogProgressDialog(this);
  connect(vehicleLogProgress_.data(), &ui::VehicleLogProgressDialog::cancelRequested,
          vehicleLogReceiver_.get(), &protocol::VehicleLogReceiver::cancel);
  const QString source = browser.importPath();
#if defined(ANT_UI_DEPLOY_PAGE)
  auto* operationLog = jsonDeployPage_ ? jsonDeployPage_->findChild<ui::OperationLogDialog*>() : nullptr;
  if (operationLog)
  {
    const QString displaySource = source.isEmpty() ? QStringLiteral("车体日志根目录") : source;
    auto* summary = vehicleLogProgress_->createSummary(operationLog->bodyWidget(), displaySource);
    operationLog->contentLayout()->insertWidget(0, summary);
    if (auto* log = operationLog->logWidget())
    {
      log->log(forklift_nav::ELogOperation::OTHER, QStringLiteral("开始接收车体日志"), displaySource);
      connect(vehicleLogReceiver_.get(), &protocol::VehicleLogReceiver::finished, summary,
              [log, displaySource](const QString& path, const QString& error) {
        const QString result = !path.isEmpty() ? QStringLiteral("车体日志接收完成")
                             : error.isEmpty() ? QStringLiteral("车体日志接收已取消")
                                               : QStringLiteral("车体日志接收失败");
        const QString detail = path.isEmpty() ? error : QDir::toNativeSeparators(path);
        log->log(forklift_nav::ELogOperation::OTHER, result,
                 detail.isEmpty() ? displaySource : displaySource + QLatin1Char('\n') + detail);
      });
    }
  }
#endif
  vehicleLogProgress_->show();
  vehicleLogReceiver_->start(connection, source, destination);
}

void MainWindow::exportLogs()
{
  if (!logSettings_.enabled)
  {
    QMessageBox::information(
        this, QStringLiteral("导出日志"),
        QStringLiteral("日志功能已关闭。\n请在 ant_ui.json 的 logging 段设置 \"enabled\": true。"));
    return;
  }

  const QString toolPage = logToolPageTitle(activeModulePageIndex_);
  QMessageBox destination(this);
  destination.setIcon(QMessageBox::Question);
  destination.setWindowTitle(QStringLiteral("导出日志"));
  destination.setText(QStringLiteral("请选择日志压缩包的保存位置。"));
  QPushButton* local = destination.addButton(QStringLiteral("导出到本机"), QMessageBox::AcceptRole);
  QPushButton* vehicle =
      destination.addButton(QStringLiteral("导出到车体"), QMessageBox::AcceptRole);
  destination.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
  destination.setDefaultButton(local);
  destination.exec();

  const QString suggestedName =
      storage::defaultLogExportFileName(QDateTime::currentDateTime(), logSettings_);
  if (destination.clickedButton() == vehicle)
  {
    exportLogsToVehicle(suggestedName, toolPage);
    return;
  }
  if (destination.clickedButton() != local)
  {
    return;
  }

  QSettings settings;
  QString directory = settings.value(QStringLiteral("logExport/lastDirectory")).toString();
  if (directory.isEmpty() || !QFileInfo(directory).isDir())
  {
    directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
  }
  if (directory.isEmpty())
  {
    directory = QDir::homePath();
  }

  const QString suggested = QDir(directory).filePath(suggestedName);
  const QString selected = QFileDialog::getSaveFileName(
      this, QStringLiteral("导出日志"), suggested, QStringLiteral("ZIP 压缩包 (*.zip)"));
  if (selected.trimmed().isEmpty())
  {
    return;
  }
  const QString target = storage::ensureLogArchiveSuffix(selected);
  const QString operationText = currentOperationLogText();
  const QDateTime exportedAt = QDateTime::currentDateTime();

  QString error;
  if (!storage::writeLogExportArchive(target, storage::RuntimeLog::instance().backendText(),
                                      operationText, exportedAt, toolPage, &error))
  {
    QMessageBox::warning(this, QStringLiteral("导出日志"),
                         QStringLiteral("导出日志失败：\n%1").arg(error));
    return;
  }
  settings.setValue(QStringLiteral("logExport/lastDirectory"), QFileInfo(target).absolutePath());
  showTransientStatusMessage(
      QStringLiteral("日志已导出：%1").arg(QDir::toNativeSeparators(target)), 5000);
  qInfo().noquote() << QStringLiteral("日志已导出：%1").arg(QDir::toNativeSeparators(target));
}

void MainWindow::exportLogsToVehicle(const QString& suggestedName, const QString& toolPage)
{
  const QString title = QStringLiteral("导出日志到车体");
  if (vehicleLogExportInProgress_)
  {
    showTransientStatusMessage(QStringLiteral("正在导出日志到车体，请稍候。"), 3000);
    return;
  }
  if (!ensureVehicleConnected())
  {
    return;
  }
  if (client_->protocolV2() && !client_->channelConnected(protocol::Channel::File))
  {
    QMessageBox::warning(this, title, QStringLiteral("车体文件通道尚未连接，请稍后重试。"));
    return;
  }

  QScopedValueRollback<bool> exporting(vehicleLogExportInProgress_, true);
  const QString host = vehicleHost_;
  const quint16 port = vehiclePort_;
  const auto stillConnected = [this, host, port]() {
    return client_->connected() && vehicleHost_ == host && vehiclePort_ == port &&
           (!client_->protocolV2() || client_->channelConnected(protocol::Channel::File));
  };
  const QString connectionChanged = QStringLiteral("车体文件连接已断开或切换，请重新选择保存位置。");
  view::RemoteVehicleFs* fs = vehicleFileSystem();
  QSettings settings;
  const QString directoryKey = QStringLiteral("logExport/lastVehicleDirectory");
  ui::VehicleFileBrowserDialog browser(
      fs, ui::VehicleFileBrowserDialog::Purpose::SaveLogArchive,
      settings.value(directoryKey, settings.value(QStringLiteral("link/vehicleFileDir"))).toString(),
      this);
  if (browser.exec() != QDialog::Accepted)
  {
    return;
  }
  const QString directory = browser.importPath();
  const QString target = promptVehicleZipPath(directory, title, suggestedName);
  if (target.isEmpty())
  {
    return;
  }
  if (!stillConnected())
  {
    QMessageBox::warning(this, title, connectionChanged);
    return;
  }

  const QString displayPath = QStringLiteral("vehicle:/%1").arg(target);
  view::FileEntry existing;
  if (fs->stat(target, &existing))
  {
    if (existing.isDirectory)
    {
      QMessageBox::warning(this, title, QStringLiteral("保存位置是目录：%1").arg(displayPath));
      return;
    }
    if (QMessageBox::question(
            this, QStringLiteral("确认覆盖"),
            QStringLiteral("车体上已存在文件 %1。是否覆盖？").arg(displayPath),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
    {
      return;
    }
  }
  else
  {
    const QString error = fs->lastError();
    const QString missingFileCode =
        QStringLiteral("[%1] ").arg(protocol::errorCodeText(protocol::ErrorCode::FileNotFound));
    if (!error.startsWith(missingFileCode) && error != QStringLiteral("not-found") &&
        !error.startsWith(QStringLiteral("not-found：")))
    {
      QMessageBox::warning(this, title,
                           QStringLiteral("无法检查车体保存位置 %1。\n%2").arg(displayPath, error));
      return;
    }
  }

  if (!stillConnected())
  {
    QMessageBox::warning(this, title, connectionChanged);
    return;
  }
  QByteArray archive;
  QString error;
  if (!storage::buildLogExportArchive(target, storage::RuntimeLog::instance().backendText(),
                                      currentOperationLogText(), QDateTime::currentDateTime(),
                                      toolPage, &archive, &error))
  {
    QMessageBox::warning(this, title, error);
    return;
  }
  showTransientStatusMessage(QStringLiteral("正在导出日志到 %1…").arg(displayPath), 5000);
  if (!fs->writeAtomically(target, archive, QByteArray::fromHex(existing.sha256), &error))
  {
    QMessageBox::warning(
        this, title,
        QStringLiteral("无法写入 %1。\n%2\n请确认车体网关运行账户有权写入所选目录。")
            .arg(displayPath, error));
    return;
  }
  settings.setValue(directoryKey, directory);
  showTransientStatusMessage(QStringLiteral("日志已导出：%1").arg(displayPath), 5000);
  qInfo().noquote() << QStringLiteral("日志已导出：%1").arg(displayPath);
}

void MainWindow::updateWindowMenu(int index)
{
  if (windowMenu_ == nullptr)
  {
    return;
  }
  windowMenu_->clear();

  // 当前页若被 display.pages 禁用（或下标越界），退到第一个启用页。
  if (!isModulePageEnabled(index))
  {
    index = firstVisiblePageIndex();
  }
  QDockWidget* current = (index >= 0 && index < moduleDocks_.size()) ? moduleDocks_.at(index)
                                                                    : nullptr;
  if (current == nullptr)
  {
    return;
  }

  // 模块页签：可在此快速跳转（拖动标签即可换位/浮出）。
  // 禁用的页不会创建，也不出现在菜单里。
  for (int i = 0; i < moduleDocks_.size(); ++i)
  {
    if (!isModulePageEnabled(i))
    {
      continue;
    }
    QDockWidget* dock = moduleDocks_.at(i);
    if (dock == nullptr)
    {
      continue;
    }
    QAction* action = windowMenu_->addAction(dock->windowTitle(), this, [this, i]() {
      showPage(i);
    });
    action->setCheckable(true);
    action->setChecked(dock == current);
  }
  windowMenu_->addSeparator();

  ui::ModuleWindow* module = dynamic_cast<ui::ModuleWindow*>(current->widget());
  if (module != nullptr)
  {
    const QString title = current->windowTitle();
    windowMenu_->addAction(QStringLiteral("恢复当前页布局"), this, [this, module, title]() {
      module->restoreDefaultLayout();
      showStatusMessage(QStringLiteral("已恢复 %1 的默认布局").arg(title), 2500);
    });
    windowMenu_->addSeparator();
    const QList<QDockWidget*> docks = module->moduleDocks();
    for (QDockWidget* dock : docks)
    {
      windowMenu_->addAction(dock->toggleViewAction());
    }
  }
}

/** @brief 通信日志先入队，由 250 ms 的 flushCommLogs() 批量写控件/stderr。 */
void MainWindow::appendCommLogSafe(const QString& level, const QString& text)
{
  // 导出缓冲比界面队列保留得更完整：入队前先记入后台输出（线程安全，关闭时 no-op）。
  storage::RuntimeLog::instance().appendLogLine(level, text);
  // 上限保护：极端突发时宁可丢最旧日志，也不能让 GUI 内存/时间无限增长。
  constexpr int kMaxPendingLogs = 2000;
  if (pendingCommLogs_.size() >= kMaxPendingLogs)
  {
    pendingCommLogs_.dequeue();
    ++pendingCommLogDropped_;
  }
  pendingCommLogs_.enqueue(qMakePair(level, text));
}

void MainWindow::setupProtocolPipeline()
{
  frameQueue_ = std::make_shared<protocol::FrameQueue>();
  uiMailbox_ = std::make_shared<ui::UiMailbox>();
  debugMailbox_ = std::make_shared<ui::DebugMailbox>();

  uiRouter_ = std::make_unique<ui::UiRouter>();
  const auto sink = [this](const QVector<protocol::UiFrame>& frames) { applyUiFrames(frames); };
  uiRouter_->registerSink(protocol::Module::Debug, sink);
  uiRouter_->registerSink(protocol::Module::Calibration, sink);
  uiRouter_->registerSink(protocol::Module::Tool1, sink);
  uiRouter_->registerSink(protocol::Module::Tool2, sink);
  uiRouter_->setFallback(sink);

  ioThread_ = new QThread(this);
  ioThread_->setObjectName(QStringLiteral("ant_ui_protocol_io"));
  frameDispatcher_ = new protocol::FrameDispatcher();
  frameDispatcher_->setQueue(frameQueue_);
  frameDispatcher_->setMailboxes(uiMailbox_, debugMailbox_);
  frameDispatcher_->setRouter(router_);

  // display.pages 禁用页时，在 IO 线程启动前关闭对应数据通路：
  // 页面没创建，就不该再为它解析调试帧、解码点云或投递 UI 帧。
  const bool deploymentEnabled = isModulePageEnabled(ui::ModulePage::Deployment);
  const bool calibrationEnabled = isModulePageEnabled(ui::ModulePage::Calibration);
  const bool tool1Enabled = isModulePageEnabled(ui::ModulePage::Tool1);
  const bool tool2Enabled = isModulePageEnabled(ui::ModulePage::Tool2);
  const bool perceptionEnabled = isModulePageEnabled(ui::ModulePage::Perception);
  frameDispatcher_->setModuleEnabled(protocol::Module::Debug, deploymentEnabled);
  frameDispatcher_->setModuleEnabled(protocol::Module::Calibration, calibrationEnabled);
  frameDispatcher_->setModuleEnabled(protocol::Module::Tool1, tool1Enabled);
  frameDispatcher_->setModuleEnabled(protocol::Module::Tool2, tool2Enabled);
  frameDispatcher_->setDebugCaptureEnabled(tool1Enabled);
  frameDispatcher_->setCloudIngestEnabled(deploymentEnabled);
  frameDispatcher_->setPerceptionEnabled(perceptionEnabled);
  frameDispatcher_->moveToThread(ioThread_);

  connect(ioThread_, &QThread::started, frameDispatcher_, &protocol::FrameDispatcher::start);
  connect(frameDispatcher_, &protocol::FrameDispatcher::controlFrame, this,
          [this](const QJsonObject& envelope, qint64) { onControlFrame(envelope); });
  connect(frameDispatcher_, &protocol::FrameDispatcher::perceptionFrame, this,
          [this](const QJsonObject& envelope, qint64) {
            if (perceptionPage_ != nullptr)
            {
              perceptionPage_->handleGatewayFrame(envelope);
            }
          });
  if (perceptionPage_ != nullptr)
  {
    // 在 IO 线程更新每一路的最新帧，避免将多兆字节的历史消息排进 GUI 事件队列。
    connect(frameDispatcher_, &protocol::FrameDispatcher::pointCloudTopicFrame,
            frameDispatcher_, [stream = perceptionPage_->cloudStream()](
                const QString& topic, const QByteArray& message, qint64) {
              stream->receive(topic, message);
            }, Qt::DirectConnection);
  }
  connect(frameDispatcher_, &protocol::FrameDispatcher::perceptionCloudFrame, this,
          [this](const QByteArray& body, int channel, qint64) {
            if (perceptionPage_ != nullptr)
            {
              perceptionPage_->handleCloudFrame(body, channel);
            }
          });
  connect(frameDispatcher_, &protocol::FrameDispatcher::fsResponseDecoded, this,
          &MainWindow::onDecodedFsResponse);
  connect(frameDispatcher_, &protocol::FrameDispatcher::remoteFileRequest, this,
          &MainWindow::onRemoteFileRequest);
  connect(frameDispatcher_, &protocol::FrameDispatcher::inlineCloudBytes, this,
          &MainWindow::onInlineCloudBytes);
  connect(frameDispatcher_, &protocol::FrameDispatcher::inlineCloudPoints, this,
          &MainWindow::onInlineCloudPoints);
  connect(frameDispatcher_, &protocol::FrameDispatcher::protocolIssue, this,
          [this](const QString& text) {
            appendCommLogSafe(QStringLiteral("WARN"), text);
          });

  client_->setInboundQueue(frameQueue_);
  server_->setInboundQueue(frameQueue_);
  ioThread_->start();

  uiTick_ = new QTimer(this);
  uiTick_->setInterval(16);
  connect(uiTick_, &QTimer::timeout, this, &MainWindow::onUiTick);
  uiTick_->start();

  logFlushTimer_ = new QTimer(this);
  logFlushTimer_->setInterval(250);
  connect(logFlushTimer_, &QTimer::timeout, this, &MainWindow::flushCommLogs);
  logFlushTimer_->start();

  lagMonitor_ = new ui::UiLagMonitor(this);
  connect(lagMonitor_, &ui::UiLagMonitor::stallDetected, this,
          [this](qint64 lagMs, const QString& operation) {
            // 默认不打印：主线程卡顿是排查信息，现场通信日志/控制台只保留面向用户的
            // 通知（状态栏同样不显示）。需要排查时设 ANT_UI_TRACE_UI=1 重新开启，
            // 与 [pipeline] 5 s 诊断使用同一个开关；采样与 stallCount 不受影响。
            if (qEnvironmentVariableIsEmpty("ANT_UI_TRACE_UI"))
            {
              return;
            }
            const QString text = QStringLiteral("[ui] 主线程卡顿 %1 ms（%2）")
                                     .arg(lagMs)
                                     .arg(operation);
            // 开启 trace 时同时写通信日志与 stderr：现场不开控制台也能在部署页看到告警。
            appendCommLogSafe(QStringLiteral("WARN"), text);
            qWarning().noquote() << text;
          });
  lagMonitor_->start(20);

  // 5 s 诊断：只在 trace、丢弃增长或 UiTick 超预算时输出，避免日志风暴。
  diagnosticsTimer_ = new QTimer(this);
  diagnosticsTimer_->setInterval(5000);
  connect(diagnosticsTimer_, &QTimer::timeout, this, &MainWindow::logPipelineDiagnostics);
  diagnosticsTimer_->start();
}

void MainWindow::shutdownProtocolPipeline()
{
  heartbeatTimer_->stop();
  if (client_ != nullptr)
  {
    // HP-Socket 在停止 Windows 客户端时可以处理已排队的通道关闭通知。
    // 先断开主窗口订阅，再在 Qt 销毁页面和套接字之前主动停掉连接。
    disconnect(client_, nullptr, this, nullptr);
    client_->disconnectFromPeer();
    client_->setInboundQueue(nullptr);
  }
  if (server_ != nullptr)
  {
    server_->setInboundQueue(nullptr);
  }
  if (frameQueue_)
  {
    frameQueue_->clearWakeCallback();
    frameQueue_->clear();
  }

  if (uiTick_ != nullptr)
  {
    uiTick_->stop();
  }
  if (logFlushTimer_ != nullptr)
  {
    logFlushTimer_->stop();
  }
  if (diagnosticsTimer_ != nullptr)
  {
    diagnosticsTimer_->stop();
  }
  if (lagMonitor_ != nullptr)
  {
    lagMonitor_->stop();
  }

  protocol::FrameDispatcher* dispatcher = frameDispatcher_;
  frameDispatcher_ = nullptr;
  if (ioThread_ != nullptr && ioThread_->isRunning())
  {
    ioThread_->quit();
    if (ioThread_->wait(5000))
    {
      delete dispatcher;
    }
    else
    {
      qWarning().noquote() << QStringLiteral("协议 IO 线程未在 5 s 内退出，跳过析构以避免悬空回调");
    }
  }
  else
  {
    delete dispatcher;
  }
  ioThread_ = nullptr;

  if (uiMailbox_)
  {
    uiMailbox_->clear();
  }
  if (debugMailbox_)
  {
    debugMailbox_->clear();
  }
  frameQueue_.reset();
  uiMailbox_.reset();
  debugMailbox_.reset();
  uiRouter_.reset();
}

void MainWindow::setupModuleDocks()
{
  // 外层用 QDockWidget 承载模块：标签可拖动、可浮出、可拖回合并（Qt 原生）。
  setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowNestedDocks |
                 QMainWindow::AllowTabbedDocks | QMainWindow::GroupedDragging);
  setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);

  // 隐藏的中央控件：让各模块 Dock 占满整个窗口区域。
  auto* central = new QWidget(this);
  central->setMinimumSize(0, 0);
  setCentralWidget(central);
  central->hide();

  // display.pages：页面启用与命名。visible=false 是“禁用”，不是仅隐藏：
  // 页面对象、收帧通路、定时器与 worker 都不创建。解析失败时内部回退默认。
  modulePageSettings_ = ui::resolveModulePageSettings();
  {
    QStringList summary;
    QStringList disabled;
    summary.reserve(modulePageSettings_.size());
    for (int i = 0; i < modulePageSettings_.size(); ++i)
    {
      const ui::ModulePageSetting& setting = modulePageSettings_.at(i);
      summary.append(QStringLiteral("%1=%2").arg(
          setting.title, setting.visible ? QStringLiteral("启用") : QStringLiteral("禁用")));
      if (!setting.visible)
      {
        disabled.append(setting.title);
      }
    }
    qInfo().noquote() << QStringLiteral("模块页：%1").arg(summary.join(QStringLiteral("，")));
    if (!disabled.isEmpty())
    {
      qInfo().noquote()
          << QStringLiteral("模块页禁用：%1（不创建页面、不接该页协议数据、不运行页内功能）")
                 .arg(disabled.join(QStringLiteral("、")));
    }
  }

  const QString deploymentTitle = modulePageTitle(ui::ModulePage::Deployment);
  const QString calibrationTitle = modulePageTitle(ui::ModulePage::Calibration);
  const QString tool1Title = modulePageTitle(ui::ModulePage::Tool1);
  const QString tool2Title = modulePageTitle(ui::ModulePage::Tool2);
  const QString perceptionTitle = modulePageTitle(ui::ModulePage::Perception);

  // 固定槽位：禁用页保留 nullptr，模块页身份/版本号/菜单下标都不会错位。
  moduleDocks_.clear();
  for (int i = 0; i < ui::modulePageIndex(ui::ModulePage::Count); ++i)
  {
    moduleDocks_.append(nullptr);
  }

  const int deploymentIndex = ui::modulePageIndex(ui::ModulePage::Deployment);
  if (isModulePageEnabled(ui::ModulePage::Deployment))
  {
    moduleDocks_[deploymentIndex] =
        addModuleDock(deploymentIndex, deploymentTitle, createDeploymentToolPage());
  }

  const int calibrationIndex = ui::modulePageIndex(ui::ModulePage::Calibration);
  if (isModulePageEnabled(ui::ModulePage::Calibration))
  {
    moduleDocks_[calibrationIndex] =
        addModuleDock(calibrationIndex, calibrationTitle,
                      createBlankModulePage(calibrationTitle));
  }

  // 工具1：协议调试台。禁用时不创建页面，FrameDispatcher 也关闭调试帧解析。
  const int tool1Index = ui::modulePageIndex(ui::ModulePage::Tool1);
  if (isModulePageEnabled(ui::ModulePage::Tool1))
  {
    tool1Page_ = new ui::Tool1DebugPage(this);
    connect(tool1Page_, &ui::Tool1DebugPage::listenSettingsRequested, this,
            &MainWindow::openListenSettings);
    connect(tool1Page_, &ui::Tool1DebugPage::connectVehicleRequested, this,
            &MainWindow::connectToVehicle);
    const protocol::TopicFilter activeFilter = effectiveTopicFilter();
    tool1Page_->setSubscriptionInfo(activeFilter.sourcePath(), activeFilter.isList(),
                                    activeFilter.rules().size(), false);
    moduleDocks_[tool1Index] = addModuleDock(tool1Index, tool1Title, tool1Page_);
  }

  const int tool2Index = ui::modulePageIndex(ui::ModulePage::Tool2);
  if (isModulePageEnabled(ui::ModulePage::Tool2))
  {
    moduleDocks_[tool2Index] =
        addModuleDock(tool2Index, tool2Title, createBlankModulePage(tool2Title));
  }

  // 感知控制走独立握手，通道 3 的七路实时点云可独立显示。
  // 页面禁用时不创建控制器、场景、定时器或点云解码任务。
  const int perceptionIndex = ui::modulePageIndex(ui::ModulePage::Perception);
  if (isModulePageEnabled(ui::ModulePage::Perception))
  {
    perceptionPage_ = new perception::PerceptionPage(this);
    // 开关只控制接收侧，切换显示时保持通道 3 的订阅和流量确认。
    connect(perceptionPage_->controller(), &perception::PerceptionController::stateChanged,
            this, [this]() {
              const auto* controller = perceptionPage_->controller();
              client_->setPerceptionCloudDisplay(controller->topicCloudsAvailable() &&
                  (controller->intrusionDisplayEnabled() || controller->calibrationDisplayEnabled()));
            });
    perceptionPage_->applyUiTheme(ui::stationRoutePalette(), ui::toolSidebarPalette(),
                                  ui::toolActionBarPalette());
    // 「解锁编辑」的管理员密码只读本项目 ant_ui.json 的 deployment 段
    // （ConfigStore 安装 deployment 时展平为裸键）；缺省/空串由 setAdminPassword
    // 回退默认 "1"。车端不再处理 perception_admin_password ROS 参数。
    perceptionPage_->controller()->setAdminPassword(
        view::ConfigStore::value(QStringLiteral("perception_admin_password")));
    // 与部署工具共用宿主车体文件系统：训练套件的打开/编辑/保存也由用户选择
    // 车体文件还是本机文件；运行配置仍只走 controller 的感知专用 RPC。
    perceptionPage_->setVehicleFileSystem(vehicleFileSystem());
    perceptionPage_->setBundleVehiclePathChooser(
        [this](const QString&, bool save, const QString& suggested) {
          return choosePerceptionBundleVehiclePath(save, suggested);
        });
    perceptionPage_->setVehiclePerceptionConfigPath(
        view::ConfigStore::value(QStringLiteral("perception_profile_vehicle_path")));
    perceptionPage_->setLocalPerceptionConfigPath(
        view::ConfigStore::value(QStringLiteral("perception_profile_local_path")));
#if defined(ANT_UI_DEPLOY_PAGE)
    if (jsonDeployPage_ != nullptr)
    {
      jsonDeployPage_->setLocalPerceptionProfilePath(perceptionPage_->localRuntimeConfigPath());
      connect(perceptionPage_, &perception::PerceptionPage::runtimeConfigChanged, this,
              [this](perception::PerceptionPage::FileScope scope) {
                if (scope == perception::PerceptionPage::FileScope::Vehicle)
                {
                  if (jsonDeployPage_->isVisible()) jsonDeployPage_->refreshVehiclePerceptionProfiles(true);
                }
                else
                {
                  jsonDeployPage_->setLocalPerceptionProfilePath(perceptionPage_->localRuntimeConfigPath());
                }
              });
    }
#endif
    perceptionPage_->setVehicleLinkState(client_ != nullptr && client_->connected());
    connect(perceptionPage_->controller(),
            &perception::PerceptionController::sendFramesRequested, this,
            [this](const QVector<QByteArray>& frames, int channel) {
              if (client_ == nullptr || !client_->connected())
              {
                return;
              }
              for (const QByteArray& frame : frames)
              {
                QString error;
                if (!client_->sendFrameOnChannel(
                        frame, static_cast<protocol::Channel>(channel), &error))
                {
                  qWarning().noquote()
                      << QStringLiteral("发送感知控制帧失败：%1").arg(error);
                  break;
                }
              }
            });
    moduleDocks_[perceptionIndex] =
        addModuleDock(perceptionIndex, perceptionTitle, perceptionPage_);
  }

  // 只把实际创建的页叠成页签；禁用页没有 QDockWidget，不参与 tabify。
  QDockWidget* anchor = nullptr;
  for (QDockWidget* dock : moduleDocks_)
  {
    if (dock == nullptr)
    {
      continue;
    }
    if (anchor == nullptr)
    {
      anchor = dock;
      continue;
    }
    tabifyDockWidget(anchor, dock);
  }
  const int firstVisible = firstVisiblePageIndex();
  if (firstVisible >= 0 && firstVisible < moduleDocks_.size() &&
      moduleDocks_.at(firstVisible) != nullptr)
  {
    moduleDocks_.at(firstVisible)->raise();
  }

  // 页签切到哪个模块，状态栏左侧就显示该页的软件版本号。
  // 用 QMainWindow 的 tabifiedDockWidgetActivated：tabify 的非当前页只是被移到
  // 负坐标、isVisible() 仍为 true，currentPageIndex() 判断不了当前页签。
  connect(this, &QMainWindow::tabifiedDockWidgetActivated, this,
          [this](QDockWidget* dock) {
            const int index = dock != nullptr ? moduleDocks_.indexOf(dock) : -1;
            if (index >= 0)
            {
              activeModulePageIndex_ = index;
              updateVersionLabel(dock);
            }
          });

  const protocol::TopicFilter activeFilter = effectiveTopicFilter();
  if (topicFilter_.entries() != activeFilter.entries())
  {
    qInfo().noquote()
        << QStringLiteral("模块页禁用：话题订阅由 %1 条过滤为 %2 条（禁用页专属规则不再下发）")
               .arg(topicFilter_.entries().size())
               .arg(activeFilter.entries().size());
  }
}

QString MainWindow::modulePageTitle(ui::ModulePage page) const
{
  const int index = ui::modulePageIndex(page);
  if (index >= 0 && index < modulePageSettings_.size())
  {
    return modulePageSettings_.at(index).title;
  }
  return ui::defaultModulePageTitle(page);
}

bool MainWindow::isModulePageEnabled(int index) const
{
  // 防御：设置未解析时按启用处理，保持旧行为（至少不阻断启动）。
  if (index < 0 || index >= modulePageSettings_.size())
  {
    return true;
  }
  return modulePageSettings_.at(index).visible;
}

bool MainWindow::isModulePageEnabled(ui::ModulePage page) const
{
  return isModulePageEnabled(ui::modulePageIndex(page));
}

int MainWindow::firstVisiblePageIndex() const
{
  for (int i = 0; i < moduleDocks_.size(); ++i)
  {
    if (isModulePageEnabled(i) && moduleDocks_.at(i) != nullptr)
    {
      return i;
    }
  }
  // display.pages 的解析已保证至少一页启用；这里只做兜底。
  return moduleDocks_.isEmpty() ? -1 : 0;
}

protocol::TopicFilter MainWindow::effectiveTopicFilter() const
{
  if (!topicFilter_.isList())
  {
    return topicFilter_;
  }

  const bool deployment = isModulePageEnabled(ui::ModulePage::Deployment);
  const bool calibration = isModulePageEnabled(ui::ModulePage::Calibration);
  const bool tool1 = isModulePageEnabled(ui::ModulePage::Tool1);
  const bool tool2 = isModulePageEnabled(ui::ModulePage::Tool2);
  return topicFilter_.filtered(
      [deployment, calibration, tool1, tool2](const protocol::TopicRule& rule) {
        const QString& name = rule.name;
        if (name.startsWith(QStringLiteral("/calib/")))
        {
          return calibration;
        }
        if (name.startsWith(QStringLiteral("/tool1/")))
        {
          return tool1;
        }
        if (name.startsWith(QStringLiteral("/tool2/")))
        {
          return tool2;
        }
        if (name == QStringLiteral("/current_pose") ||
            name == QStringLiteral("/ant_ui/pointcloud"))
        {
          return deployment;
        }
        if (name.startsWith(QStringLiteral("/chassis/")) ||
            name.startsWith(QStringLiteral("/nav/")) ||
            name.startsWith(QStringLiteral("/map/")))
        {
          return deployment;
        }
        // /signal_controller/ 等主窗口/全局话题，以及未知规则：保守保留。
        return true;
      });
}

void MainWindow::updateCloudTopicSubscriptions(const QJsonObject& pong)
{
  if (client_ == nullptr || !client_->protocolV2() ||
      !pong.value(QStringLiteral("capabilities")).toArray().contains(QStringLiteral("cloud-topics")))
  {
    return;
  }

  const auto filter = effectiveTopicFilter();
  QStringList topics;
  for (const QJsonValue& value : pong.value(QStringLiteral("topics")).toArray())
  {
    const QJsonObject item = value.toObject();
    if (item.value(QStringLiteral("channel")).toInt() != static_cast<int>(protocol::Channel::Cloud))
    {
      continue;
    }
    const QString topic = item.value(QStringLiteral("topic")).toString();
    if (topic.isEmpty()) continue;
    const auto& rules = filter.rules();
    const bool wanted = !filter.isList() ||
        std::any_of(rules.cbegin(), rules.cend(), [&topic](const protocol::TopicRule& rule) {
          return rule.name.endsWith(QLatin1Char('*'))
                     ? topic.startsWith(rule.name.left(rule.name.size() - 1))
                     : topic == rule.name;
        });
    if (wanted) topics.append(topic);
  }
  topics.removeDuplicates();
  topics.sort();
  cloudWindowSupported_ = pong.value(QStringLiteral("capabilities")).toArray()
                              .contains(QStringLiteral("cloud-window"));
  cloudTopics_ = topics;
  sendCloudTopicSubscription();
}

void MainWindow::sendCloudTopicSubscription()
{
  if (!client_ || !client_->connected() || !client_->protocolV2() ||
      !client_->channelConnected(protocol::Channel::Cloud)) return;

  if (cloudTopics_ == subscribedCloudTopics_) return;
  QString error;
  if (client_->subscribeCloudTopics(cloudTopics_, &error, cloudWindowSupported_))
  {
    subscribedCloudTopics_ = cloudTopics_;
  }
  else
  {
    qWarning().noquote() << QStringLiteral("下发实时点云订阅失败：%1").arg(error);
  }
}

void MainWindow::sendPendingTopicSubscription()
{
  if (subscribeSent_ || client_ == nullptr || !gatewaySupportsDynamicTopics_ ||
      !topicFilterActive_)
  {
    return;
  }

  // 七路实时点云始终经通道 3 请求，不能再经普通通道重复订阅。
  const protocol::TopicFilter activeFilter = effectiveTopicFilter().filtered(
      [](const protocol::TopicRule& rule) {
        return !perception::PerceptionCloudStream::accepts(rule.name);
      });
  QString subscribeError;
  if (client_->subscribeTopics(activeFilter.entries(), activeFilter.rates(), &subscribeError))
  {
    subscribeSent_ = true;
    if (deploymentPage_ != nullptr)
    {
      appendCommLogSafe(QStringLiteral("INFO"),
                        QStringLiteral("已下发话题订阅：%1 条规则")
                            .arg(activeFilter.rules().size()));
    }
  }
  else
  {
    qWarning().noquote() << QStringLiteral("下发话题订阅失败：%1").arg(subscribeError);
  }

  if (tool1Page_ != nullptr)
  {
    tool1Page_->setSubscriptionInfo(activeFilter.sourcePath(), activeFilter.isList(),
                                    activeFilter.rules().size(), subscribeSent_);
  }
}

QDockWidget* MainWindow::addModuleDock(int index, const QString& title, QWidget* page)
{
  auto* dock = new QDockWidget(title, this);
  dock->setObjectName(QStringLiteral("moduleDock%1").arg(index));
  dock->setAllowedAreas(Qt::AllDockWidgetAreas);
  dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable |
                    QDockWidget::DockWidgetClosable);
  dock->setWidget(page);
  addDockWidget(Qt::TopDockWidgetArea, dock);

  // 内嵌（停靠）状态下去掉 Dock 自己的标题栏：页签栏已经提供了标题与切换入口，
  // 再画一条「标定工具 + 浮动/关闭按钮」既重复又占高度。
  // 空标题栏 widget 高度为 0，拖动页签仍由 QTabBar 负责。
  installCollapsedTitleBar(dock);

  // 浮出成独立窗口时恢复系统标题栏，否则没有标题栏可拖动、也关不掉。
  connect(dock, &QDockWidget::topLevelChanged, this, [this, dock](bool floating) {
    if (floating)
    {
      // 传 nullptr 由 Qt 恢复默认标题栏，旧的空标题栏会被 Qt 自行销毁。
      dock->setTitleBarWidget(nullptr);
    }
    else
    {
      installCollapsedTitleBar(dock);
    }
    refreshWindowMenu();
  });

  connect(dock, &QDockWidget::dockLocationChanged, this, [this](Qt::DockWidgetArea) {
    refreshWindowMenu();
  });
  return dock;
}

void MainWindow::installCollapsedTitleBar(QDockWidget* dock)
{
  if (dock == nullptr)
  {
    return;
  }
  auto* bar = new QWidget(dock);
  bar->setObjectName(QStringLiteral("collapsedTitleBar"));
  bar->setFixedHeight(0);
  bar->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  dock->setTitleBarWidget(bar);
}

void MainWindow::showPage(int index)
{
  // 禁用的页没有 Dock，也不接受任何跳转（「窗口」菜单里也不会列出）。
  if (index < 0 || index >= moduleDocks_.size() || !isModulePageEnabled(index))
  {
    return;
  }
  QDockWidget* dock = moduleDocks_.at(index);
  if (dock == nullptr)
  {
    return;
  }
  dock->show();
  dock->raise();
  activeModulePageIndex_ = index;
  updateVersionLabel(dock);
  updateWindowMenu(index);
  // 可见页变了：保存成功弹窗跟着新页的画布走（无画布时回退主窗口中心）。
  if (statusMessagePopup_ != nullptr)
  {
    statusMessagePopup_->setAnchorWidget(statusMessageCanvas());
  }
}

int MainWindow::currentPageIndex() const
{
  for (int i = 0; i < moduleDocks_.size(); ++i)
  {
    if (!isModulePageEnabled(i))
    {
      continue;
    }
    QDockWidget* dock = moduleDocks_.at(i);
    if (dock != nullptr && dock->isVisible() && !dock->isFloating())
    {
      return i;
    }
  }
  const int firstVisible = firstVisiblePageIndex();
  return firstVisible >= 0 ? firstVisible : 0;
}

void MainWindow::refreshWindowMenu()
{
  updateWindowMenu(currentPageIndex());
}

void MainWindow::createBlankModuleDocks(QMainWindow* module, const QString& moduleName)
{
  ui::ModuleWindow* moduleWindow = static_cast<ui::ModuleWindow*>(module);

  QTreeWidget* resources = new QTreeWidget(module);
  resources->setHeaderHidden(true);
  moduleWindow->addModuleDock(QStringLiteral("资源 / 项目"),
                              moduleName + QStringLiteral("ResourcesDock"), resources,
                              Qt::LeftDockWidgetArea);

  QWidget* properties = new QWidget(module);
  moduleWindow->addModuleDock(QStringLiteral("属性面板"),
                              moduleName + QStringLiteral("PropertiesDock"), properties,
                              Qt::RightDockWidgetArea);

  QWidget* logs = new QWidget(module);
  QDockWidget* logDock = moduleWindow->addModuleDock(QStringLiteral("日志面板"),
                                                     moduleName + QStringLiteral("LogDock"),
                                                     logs, Qt::BottomDockWidgetArea);
  logDock->hide();
  moduleWindow->saveDefaultLayout();
}

QWidget* MainWindow::createDeploymentToolPage()
{
#if defined(ANT_UI_DEPLOY_PAGE)
  // 部署工具（JSON v2）：画布 + 站点/路径/区域 + 撤销 + 保存 + 快捷键。
  // TXT 编辑链路已废弃，不再提供。
  jsonDeployPage_ = new tool::JsonEditorPage(this);
  // 车体文件系统与主窗口同寿命：即使还没打开车体地图，「车体配置」也要用它读写车体文件。
  jsonDeployPage_->setVehicleFileSystem(vehicleFileSystem());
  jsonDeployPage_->setVehicleSignalConfig(vehicleSignalOutputs_, vehicleSignalConstraints_);
  jsonDeployPage_->setVehiclePerceptionConfig(vehiclePerceptionConfigPath_);
  jsonDeployPage_->setVehicleLinkState(
      client_ != nullptr && client_->connected(),
      QStringLiteral("%1:%2").arg(vehicleHost_).arg(int(vehiclePort_)));
  connect(jsonDeployPage_, &tool::JsonEditorPage::statusMessage, this,
          [this](const QString& text) { showStatusMessage(text, 4000); });
  // 连接车体后的位置初始化、自动加载地图/点云等瞬态状态全部隐藏，仅写操作日志；
  // 页面保留 statusBarMessage 信号供日志与测试监听，这里不再接到底部消息条。
  // 交互操作通知（如未选站点、取消导出）继续显示底部消息条。
  connect(jsonDeployPage_, &tool::JsonEditorPage::statusBarNotice, this,
          [this](const QString& text) { showTransientStatusMessage(text, 4000); });

  // WASD 点动：页面只发「控制车辆/失去控制」意图，启停与发送都在 MainWindow。
  setupTeleop();
  // 右侧「控制」页速度设置与运行数据：页面只做界面，控制器由主窗口统一持有。
  connect(jsonDeployPage_, &tool::JsonEditorPage::teleopLinearSpeedChanged, this,
          [this](double linearMps) {
            if (teleopController_ != nullptr)
            {
              teleopController_->setMaxLinearSpeed(linearMps);
            }
          });
  connect(jsonDeployPage_, &tool::JsonEditorPage::teleopLiftSpeedPercentChanged, this,
          [this](int percent) {
            if (teleopController_ != nullptr)
            {
              teleopController_->setLiftSpeedPercent(percent);
            }
          });
  connect(jsonDeployPage_, &tool::JsonEditorPage::teleopTiltSpeedPercentChanged, this,
          [this](int percent) {
            if (teleopController_ != nullptr)
            {
              teleopController_->setTiltSpeedPercent(percent);
            }
          });
  connect(teleopController_.get(), &teleop::TeleopController::commandUpdated, this,
          [this](double linearMps, double steeringAngleRad, std::uint8_t lift,
                 std::uint8_t tilt) {
            if (jsonDeployPage_ != nullptr)
            {
              jsonDeployPage_->setTeleopTelemetry(linearMps, steeringAngleRad,
                                                  static_cast<int>(lift),
                                                  static_cast<int>(tilt));
            }
          });
  applyTeleopSettings();
  connect(jsonDeployPage_, &tool::JsonEditorPage::vehicleControlRequested, this,
          [this](bool active) {
            if (!active)
            {
              stopVehicleControl(QStringLiteral("operator"));
              return;
            }
            QString error;
            if (!startVehicleControl(&error))
            {
              updateVehicleControlState(false, error);
              const QString message =
                  error == QStringLiteral("未连接车体")
                      ? QStringLiteral("未连接车体，无法控制车辆。请先连接车体后再点击「控制车辆」。")
                      : error;
              showStatusPopup(message);
            }
          });
  connect(jsonDeployPage_, &tool::JsonEditorPage::teleopPageVisibilityChanged, this,
          [this](bool visible) {
            if (teleopController_ == nullptr)
            {
              return;
            }
            // 控制态跨页面保持：页面隐藏只暂停驾驶键并补零，不退出控制。
            teleopController_->setDriveKeysEnabled(visible);
            if (!visible && teleopController_->active())
            {
              showTransientStatusMessage(
                  QStringLiteral("控制车辆中：部署工具页已隐藏，键盘点动暂停；"
                                 "返回本页可继续控制，点击「失去控制」退出"),
                  6000);
            }
          });
  connect(jsonDeployPage_, &tool::JsonEditorPage::teleopSettingsSaveRequested, this,
          &MainWindow::saveTeleopSettings);
  connect(jsonDeployPage_, &tool::JsonEditorPage::teleopSettingsEditRequested, this,
          &MainWindow::beginTeleopSettingsEdit);

  // 需求 3：页面在「导入/保存选了车体但未连接」时只发意图，弹窗由主窗口的提示控制器做。
  connect(jsonDeployPage_, &tool::JsonEditorPage::vehicleConnectionPromptRequested, this,
          [this]() {
            if (connectionPrompt_ != nullptr)
            {
              // 用户主动触发的提示：即使已开启离线连接也要显示一次。
              connectionPrompt_->showNow();
            }
          });
  setupVehicleConnectionPrompt();

  // 启动默认是「车体文件」来源：不再自动打开上次本机目录，否则会把来源拉回本机。
  // 本机地图由用户点「切换本机文件」/「导入地图」时显式打开。
  return jsonDeployPage_;
#else
  // 未编入工具源码时退回原来的协议调试页，功能仍在但不含地图编辑。
  return createDeploymentPage();
#endif
}

void MainWindow::setupVehicleConnectionPrompt()
{
  if (jsonDeployPage_ == nullptr || connectionPrompt_ != nullptr)
  {
    return;
  }
  connectionPrompt_ = std::make_unique<ui::VehicleConnectionPrompt>(this, this);
  // 重复间隔：deployment.connection_prompt_interval_minutes（1–1440，默认 2 分钟）。
  const int minutes = view::ConfigStore::intValue(
      QStringLiteral("connection_prompt_interval_minutes"), 2, 1, 1440);
  connectionPrompt_->setIntervalMs(minutes * 60 * 1000);
  // 端点每次弹窗前读 QSettings：设置窗口/「连接IP…」改过之后不用重建控制器。
  connectionPrompt_->setEndpointProvider([]() {
    QSettings settings;
    QString host = settings.value(QStringLiteral("link/vehicleHost")).toString().trimmed();
    if (host.isEmpty())
    {
      host = QStringLiteral("192.168.1.100");
    }
    int port = settings.value(QStringLiteral("link/vehiclePort"), 9100).toInt();
    if (port < 1024 || port > 65535)
    {
      port = 9100;
    }
    return qMakePair(host, port);
  });
  connect(connectionPrompt_.get(), &ui::VehicleConnectionPrompt::connectRequested, this,
          &MainWindow::connectFromConnectionPrompt);

  if (client_ != nullptr && client_->connected())
  {
    // 已经连着：不排首次提示，只把状态同步给控制器。
    connectionPrompt_->setConnected(true);
  }
  else
  {
    // 启动时未连接：start() 会延迟约 0.8 s 再弹，给自动连接留时间。
    connectionPrompt_->start();
  }
}

void MainWindow::connectFromConnectionPrompt(const QString& host, int port)
{
  const QString trimmed = host.trimmed();
  if (trimmed.isEmpty() || port < 1024 || port > 65535)
  {
    showTransientStatusMessage(QStringLiteral("连接车体：地址或端口无效（端口 1024–65535）"), 5000);
    return;
  }
  // 连接进度只保留操作日志和提示窗自身的忙碌状态，不再弹底部状态消息条。
  beginVehicleConnection(trimmed, static_cast<quint16>(port), true);
}

void MainWindow::setupTeleop()
{
  if (teleopController_ != nullptr)
  {
    return;
  }
  teleopController_ = std::make_unique<teleop::TeleopController>(this);
  teleopController_->setOwnerWindow(this);
  teleopController_->setFrameSink([this](const QByteArray& body, QString* error) {
    if (client_ == nullptr || !client_->connected())
    {
      if (error != nullptr) *error = QStringLiteral("未连接车体");
      return false;
    }
    return client_->sendFrameOnChannel(body, protocol::Channel::Realtime, error);
  });
  teleopController_->setLinkConnected(client_ != nullptr && client_->connected());
  connect(teleopController_.get(), &teleop::TeleopController::stopRequested, this,
          [this](const QString& reason) {
            // Esc 紧急断开：先停点动（补零速帧）再断开连接并抑制未连接提示。
            if (reason == QStringLiteral("emergency"))
            {
              emergencyStopAndDisconnect();
              return;
            }
            stopVehicleControl(reason);
          });
  connect(teleopController_.get(), &teleop::TeleopController::statusMessage, this,
          [this](const QString& text) { showTransientStatusMessage(text, 4000); });
}

void MainWindow::applyTeleopSettings()
{
  if (teleopController_ == nullptr)
  {
    return;
  }
  double linearMps = teleop::kDefaultMaxVx;
  double hardMaxMps = teleop::kHardMaxVx;
  int liftPercent = teleop::kDefaultLiftSpeedPercent;
  int tiltPercent = teleop::kDefaultTiltSpeedPercent;
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ != nullptr)
  {
    linearMps = jsonDeployPage_->teleopLinearSpeedMps();
    hardMaxMps = jsonDeployPage_->teleopHardMaxLinearMps();
    liftPercent = jsonDeployPage_->teleopLiftSpeedPercent();
    tiltPercent = jsonDeployPage_->teleopTiltSpeedPercent();
  }
#endif
  // 先设内部硬上限再设运行速度：确保超限配置被夹到 hard_max_linear_speed_kmh 内。
  teleopController_->setHardMaxLinearSpeed(hardMaxMps);
  teleopController_->setMaxLinearSpeed(linearMps);
  teleopController_->setLiftSpeedPercent(liftPercent);
  teleopController_->setTiltSpeedPercent(tiltPercent);
}

void MainWindow::beginTeleopSettingsEdit()
{
#if defined(ANT_UI_DEPLOY_PAGE)
  if (teleopController_ == nullptr || jsonDeployPage_ == nullptr)
  {
    return;
  }
  if (!teleopController_->active() || !jsonDeployPage_->vehicleControlActive())
  {
    // 「编辑」按钮只在控制态可用；程序化调用/状态不同步时保持锁定。
    jsonDeployPage_->setTeleopSettingsEditing(false);
    showTransientStatusMessage(QStringLiteral("未在控制中，不能编辑控制设置"), 4000);
    return;
  }
  // 编辑期间暂停发送：补一帧 mode=0（等同失去控制），控制态与页签保持。
  teleopController_->suspendForSettingsEdit();
  jsonDeployPage_->setTeleopSettingsEditing(true);
  showTransientStatusMessage(
      QStringLiteral("已暂停发送（失去控制）：正在编辑控制设置，点击「保存设置」恢复控制车辆"),
      6000);
#endif
}

void MainWindow::saveTeleopSettings()
{
  if (teleopController_ == nullptr)
  {
    return;
  }
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ == nullptr)
  {
    return;
  }
  const bool wasEditing = jsonDeployPage_->teleopSettingsEditing();
#endif
  applyTeleopSettings();
  if (!teleopController_->active())
  {
    // 「控制」页只在控制态可见；这里兼容程序化调用/测试：只保存当前值，不重启。
#if defined(ANT_UI_DEPLOY_PAGE)
    if (wasEditing)
    {
      jsonDeployPage_->setTeleopSettingsEditing(false);
    }
    jsonDeployPage_->showTeleopSaveResult(true, QStringLiteral("设置已保存"));
#endif
    showTransientStatusMessage(QStringLiteral("车体控制设置已保存"), 3000);
    return;
  }

  QString error;
  if (!teleopController_->restart(&error))
  {
    const QString text = error.isEmpty() ? QStringLiteral("重新进入控制失败") : error;
#if defined(ANT_UI_DEPLOY_PAGE)
    if (wasEditing)
    {
      jsonDeployPage_->setTeleopSettingsEditing(false);
    }
#endif
    // 先按正常路径退出控制（隐藏页签/回滚按钮），最后再显示具体错误，避免被
    // stopVehicleControl 的「失去控制」提示覆盖。
    stopVehicleControl(QStringLiteral("save-reapply-failed"));
    showTransientStatusMessage(QStringLiteral("设置保存失败：%1").arg(text), 5000);
    return;
  }
#if defined(ANT_UI_DEPLOY_PAGE)
  if (wasEditing)
  {
    jsonDeployPage_->setTeleopSettingsEditing(false);
  }
  jsonDeployPage_->showTeleopSaveResult(true, QStringLiteral("设置已保存并生效"));
#endif
  showTransientStatusMessage(QStringLiteral("车体控制设置已保存并生效"), 3000);
}

bool MainWindow::startVehicleControl(QString* error)
{
  const auto fail = [error](const QString& text) {
    if (error != nullptr) *error = text;
    return false;
  };
  if (teleopController_ == nullptr)
  {
    return fail(QStringLiteral("点动控制器未初始化"));
  }
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ == nullptr)
  {
    return fail(QStringLiteral("部署工具页未创建"));
  }
#endif
  // 连接与点动隔离：未连接时直接拒绝，不进入控制态、不缓存按键、
  // 不在连接恢复后自动补发。连接管理仍只由 VehicleClient 负责。
  if (client_ == nullptr || !client_->connected())
  {
    return fail(QStringLiteral("未连接车体"));
  }
  // 进入控制前让控制器使用「控制」页当前选择的速度；页面在控制态之外也能保持
  // 上次设置，因此不能只依赖 teleopLinearSpeedChanged 的边沿。
  applyTeleopSettings();
  QString startError;
  if (!teleopController_->start(&startError))
  {
    return fail(startError.isEmpty() ? QStringLiteral("无法进入控制车辆") : startError);
  }
  // 页面隐藏时（程序化调用）不抢驾驶键；正常点击按钮时页面可见，保持键盘控制。
#if defined(ANT_UI_DEPLOY_PAGE)
  teleopController_->setDriveKeysEnabled(jsonDeployPage_ != nullptr &&
                                         jsonDeployPage_->isVisible());
#endif
  updateVehicleControlState(true, QString());
  showTransientStatusMessage(
      QStringLiteral("控制车辆：W/S 前后，A/D 转向 ±90°；1/2 起升，3/4 倾斜，"
                     "0/5 门架回零；已自动打开快速添加站点（P）；"
                     "Esc 紧急断开（退出控制并断开连接）；"
                     "右侧「控制」页点「编辑」暂停发送后可调速度/泵速，"
                     "保存后恢复控制；点击「失去控制」停止"),
      5000);
  return true;
}

void MainWindow::stopVehicleControl(const QString& reason)
{
  const bool wasActive = teleopController_ != nullptr && teleopController_->active();
  if (teleopController_ != nullptr)
  {
    teleopController_->stop(reason);
  }
  updateVehicleControlState(false, reason);
  if (!wasActive)
  {
    return;
  }
  QString human = reason;
  if (reason == QStringLiteral("operator")) human = QStringLiteral("已手动退出");
  else if (reason == QStringLiteral("link-lost")) human = QStringLiteral("链路断开");
  else if (reason == QStringLiteral("send-failed")) human = QStringLiteral("发送失败");
  else if (reason == QStringLiteral("save-reapply-failed"))
    human = QStringLiteral("保存设置后重新进入控制失败");
  else if (reason == QStringLiteral("publish-rejected")) human = QStringLiteral("网关未接受点动话题");
  else if (reason == QStringLiteral("shutdown")) human = QStringLiteral("软件退出");
  else if (reason == QStringLiteral("emergency")) human = QStringLiteral("紧急停止（Esc）");
  showTransientStatusMessage(QStringLiteral("失去控制：%1").arg(human), 4000);
}

void MainWindow::emergencyStopAndDisconnect()
{
  const bool wasActive = teleopController_ != nullptr && teleopController_->active();

  // 1) 先在链路仍连着时退出点动：stop() 会清空按键、停 20 Hz 定时器，
  //    并立即补一帧 mode=0 安全零帧；其后才断网。
  if (teleopController_ != nullptr)
  {
    teleopController_->stop(QStringLiteral("emergency"));
    teleopController_->setLinkConnected(false);
  }

  // 2) 界面立即回滚控制态；快速添加站点由页面恢复进入控制前的状态。
  updateVehicleControlState(false, QStringLiteral("emergency"));

  // 3) 这是用户主动的紧急断开：本次断开不再自动弹「未连接车体」提示，
  //    直到重新连接成功后再断开才恢复提示循环。
  if (connectionPrompt_ != nullptr)
  {
    connectionPrompt_->suppressUntilReconnect();
  }

  // 4) 断开 TCP（清自动重连、端点、链路健康）；普通「已退出」状态不发布，
  //    下面只发一条紧急断开状态。
  disconnectFromVehicleInternal(QString());
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ != nullptr)
  {
    jsonDeployPage_->setVehicleLinkState(false);
    jsonDeployPage_->setVehicleFsRoot(QString());
  }
#endif
  appendCommLogSafe(QStringLiteral("WARN"),
                    QStringLiteral("[ui] Esc 紧急断开：已退出键盘控制并断开与车体的连接"));

  // 5) 紧急消息优先显示：清掉排队中的普通状态，避免用户先关一堆旧消息。
  clearStatusMessage();
  if (wasActive)
  {
    showTransientStatusMessage(
        QStringLiteral("紧急断开：已退出键盘控制并断开与车体的连接（Esc）"));
  }
  else
  {
    showTransientStatusMessage(QStringLiteral("紧急断开：已断开与车体的连接（Esc）"));
  }
}

void MainWindow::updateVehicleControlState(bool active, const QString& reason)
{
#if defined(ANT_UI_DEPLOY_PAGE)
  if (jsonDeployPage_ != nullptr)
  {
    jsonDeployPage_->setVehicleControlActive(active, reason);
  }
#else
  Q_UNUSED(active);
  Q_UNUSED(reason);
#endif
}

QWidget* MainWindow::createDeploymentPage()
{
  const QString listenText = QStringLiteral("监听 %1:%2").arg(bindAddress_).arg(port_);
  deploymentPage_ = new ui::DeploymentPage(listenText, this);

  connect(deploymentPage_, &ui::DeploymentPage::startRequested, this, &MainWindow::startEditor);
  connect(deploymentPage_, &ui::DeploymentPage::stopRequested, this, &MainWindow::stopEditor);
  connect(deploymentPage_, &ui::DeploymentPage::embedToggleRequested, this, &MainWindow::applyEmbed);
  connect(deploymentPage_, &ui::DeploymentPage::listenSettingsRequested, this,
          &MainWindow::openListenSettings);
  connect(deploymentPage_, &ui::DeploymentPage::openMapViewRequested, this,
          &MainWindow::openMapView);

  // 外部编辑器进程退出/窗口被关闭时，Qt 侧不再持有该窗口：
  // embedder 探测到窗口消失后回报，这里把界面切回占位态。
  if (deploymentPage_->embedder() != nullptr)
  {
    connect(deploymentPage_->embedder(), &launcher::WindowEmbedder::foreignWindowClosed, this,
            [this]() {
              embeddedWindowId_ = 0;
              embedRequested_ = false;
              embedTimer_->stop();
              if (deploymentPage_ == nullptr)
              {
                return;
              }
              deploymentPage_->setEmbeddedMode(false);
              deploymentPage_->setEmbedState(QStringLiteral("编辑器已关闭"));
              appendCommLogSafe(QStringLiteral("INFO"),
                                             QStringLiteral("编辑器窗口已消失，已切回占位页"));
            });
  }

  return deploymentPage_;
}

QWidget* MainWindow::createBlankModulePage(const QString& moduleName)
{
  ui::ModuleWindow* page = new ui::ModuleWindow(this);
  QWidget* center = new QWidget(page);
  center->setStyleSheet(QStringLiteral("background:#ffffff;"));

  page->setCentralWidget(center);
  createBlankModuleDocks(page, moduleName);
  return page;
}

void MainWindow::openMapView()
{
  // 单进程形态下的"编辑入口"：不再启动外部进程，直接开地图视图。
  ant_ui::view::MapViewWindow window(this);
  window.exec();
}

void MainWindow::openMapViewAt(const QString& directory)
{
#if defined(ANT_UI_DEPLOY_PAGE)
  // 编入了部署工具页且页面启用：直接用可编辑页面打开，并切过去。
  // 页面被 display.pages 禁用时退回只读地图窗口，不强制创建被禁用的页面。
  const int deploymentIndex = ui::modulePageIndex(ui::ModulePage::Deployment);
  if (jsonDeployPage_ != nullptr && isModulePageEnabled(deploymentIndex))
  {
    QString error;
    if (!jsonDeployPage_->openDirectory(directory, &error))
    {
      QMessageBox::warning(this, QStringLiteral("打开地图失败"), error);
      return;
    }
    showPage(deploymentIndex);
    return;
  }
  if (!isModulePageEnabled(deploymentIndex))
  {
    qInfo().noquote()
        << QStringLiteral("部署工具页已按 display.pages 禁用，改用只读地图窗口打开：%1")
               .arg(directory);
  }
#endif
  ant_ui::view::MapViewWindow window(this);
  QString error;
  if (!window.openDirectory(directory, &error))
  {
    QMessageBox::warning(this, QStringLiteral("打开地图失败"), error);
    return;
  }
  window.exec();
}

void MainWindow::startEditor()
{
  launchEditor(true);
}

void MainWindow::autoStartEditor()
{
  // 启动即嵌入：不弹模态框，失败只在状态栏提示。
  launchEditor(false);
}

void MainWindow::launchEditor(bool interactive)
{
  // 部署页禁用时没有可承载编辑器状态/嵌入区域的页面，任何路径都不启动外部进程。
  if (deploymentPage_ == nullptr)
  {
    return;
  }
  if (launcher_->running())
  {
    if (interactive)
    {
      showStatusMessage(QStringLiteral("编辑器已在运行"), 2500);
    }
    return;
  }

  pendingInteractiveLaunch_ = interactive;
  QString error;
  if (!launcher_->start(launchProgram_, launchArguments_, &error))
  {
    pendingInteractiveLaunch_ = false;
    const QString text = QStringLiteral("启动失败：%1").arg(error);
    appendCommLogSafe(QStringLiteral("ERR"), text);
    if (interactive)
    {
      QMessageBox::warning(this, QStringLiteral("启动编辑器"),
                           QStringLiteral("无法启动 %1：\n%2\n\n请确认已 source ROS 环境。")
                               .arg(launchProgram_, error));
    }
    else
    {
      showStatusMessage(
          QStringLiteral("编辑器启动失败（%1），请确认 ROS 环境后重试").arg(error), 10000);
    }
    return;
  }
  if (!launcher_->running())
  {
    // start() 内已同步失败并触发 errorOccurred；一次性提示由该处理器完成。
    return;
  }

  appendCommLogSafe(
      QStringLiteral("INFO"),
      QStringLiteral("正在启动：%1 %2").arg(launchProgram_, launchArguments_.join(QLatin1Char(' '))));
  if (deploymentPage_ != nullptr)
  {
    deploymentPage_->setProcessState(QStringLiteral("启动中"), true, launcher_->pid());
  }
}

void MainWindow::stopEditor()
{
  if (launcher_ != nullptr && !launcher_->running())
  {
    showStatusMessage(QStringLiteral("编辑器未运行"), 2500);
    return;
  }
  embedTimer_->stop();

  // 关键顺序：先脱离嵌入，再把进程杀死。
  // 反过来做会让 detach 面对一个已被销毁的 X 窗口，产生大量 BadWindow。
  releaseEmbeddedWindow();
  embeddedWindowId_ = 0;

  if (launcher_ != nullptr)
  {
    // 只提交停止请求：terminate + 3 s kill 定时器，不在 GUI 等待。
    launcher_->stop();
  }
  if (deploymentPage_ != nullptr)
  {
    const bool stillRunning = launcher_ != nullptr && launcher_->running();
    deploymentPage_->setProcessState(
        stillRunning ? QStringLiteral("停止中") : QStringLiteral("已停止"), stillRunning,
        stillRunning && launcher_ != nullptr ? launcher_->pid() : 0);
    appendCommLogSafe(QStringLiteral("INFO"),
                      stillRunning ? QStringLiteral("正在停止编辑器进程…")
                                   : QStringLiteral("已停止编辑器进程"));
  }
}

void MainWindow::adoptEmbeddedWindow()
{
  if (deploymentPage_ == nullptr)
  {
    return;
  }
  deploymentPage_->setEmbeddedMode(true);
  deploymentPage_->setEmbedState(QStringLiteral("已嵌入"));

  launcher::WindowEmbedder* embedder = deploymentPage_->embedder();
  if (embedder == nullptr)
  {
    return;
  }

  // 让主窗口适配被嵌入工具的尺寸：不够大就放大，够大则保持。
  const QSize tool = embedder->foreignOriginalSize();
  const QSize view = embedder->size();
  if (tool.isValid() && view.isValid())
  {
    const QSize deficit(qMax(0, tool.width() - view.width()),
                        qMax(0, tool.height() - view.height()));
    if (!deficit.isNull())
    {
      QSize target = size() + deficit;
      QScreen* target_screen = windowHandle() != nullptr ? windowHandle()->screen()
                                                         : QGuiApplication::primaryScreen();
      if (target_screen != nullptr)
      {
        target = target.boundedTo(target_screen->availableGeometry().size());
      }
      resize(target);
      QTimer::singleShot(0, this, [this]() {
        if (deploymentPage_ != nullptr && deploymentPage_->embedder() != nullptr)
        {
          deploymentPage_->embedder()->refreshForeignGeometry();
        }
      });
    }
  }
}

void MainWindow::releaseEmbeddedWindow()
{
  if (deploymentPage_ == nullptr || deploymentPage_->embedder() == nullptr)
  {
    return;
  }
  deploymentPage_->embedder()->detach();
  deploymentPage_->setEmbeddedMode(false);
  deploymentPage_->setEmbedState(QStringLiteral("独立窗口"));
}

void MainWindow::applyEmbed(bool embed)
{
  if (deploymentPage_ == nullptr || deploymentPage_->embedder() == nullptr)
  {
    return;
  }

  embedRequested_ = embed;

  if (!embed)
  {
    releaseEmbeddedWindow();
    return;
  }

  if (embeddedWindowId_ == 0)
  {
    appendCommLogSafe(QStringLiteral("INFO"),
                                   QStringLiteral("尚未找到编辑器窗口，继续等待"));
    pendingEmbedPolls_ = kMaxEmbedPolls;
    embedTimer_->start(kEmbedPollIntervalMs);
    return;
  }

  QString error;
  if (deploymentPage_->embedder()->attach(embeddedWindowId_, &error))
  {
    adoptEmbeddedWindow();
  }
  else
  {
    appendCommLogSafe(QStringLiteral("ERR"),
                                   QStringLiteral("嵌入失败：%1").arg(error));
    deploymentPage_->setEmbeddedMode(false);
    deploymentPage_->setEmbedState(QStringLiteral("嵌入失败，保持独立窗口"));
  }
}

void MainWindow::pollForEditorWindow()
{
  if (deploymentPage_ == nullptr || deploymentPage_->embedder() == nullptr)
  {
    embedTimer_->stop();
    return;
  }
  if (!launcher_->running())
  {
    embedTimer_->stop();
    return;
  }

  const QList<qint64> pids = launcher_->processTree();
  const QList<launcher::WindowInfo> windows = launcher::findWindowsForPids(pids);
  if (!windows.isEmpty())
  {
    embedTimer_->stop();
    embeddedWindowId_ = windows.first().windowId;

    if (embedRequested_)
    {
      QString error;
      if (deploymentPage_->embedder()->attach(embeddedWindowId_, &error))
      {
        adoptEmbeddedWindow();
        appendCommLogSafe(
            QStringLiteral("INFO"),
            QStringLiteral("已嵌入窗口 0x%1（%2）")
                .arg(embeddedWindowId_, 0, 16)
                .arg(windows.first().title.isEmpty() ? QStringLiteral("无标题")
                                                     : windows.first().title));
      }
      else
      {
        appendCommLogSafe(QStringLiteral("ERR"),
                                       QStringLiteral("嵌入失败：%1").arg(error));
        deploymentPage_->setEmbeddedMode(false);
        deploymentPage_->setEmbedState(QStringLiteral("嵌入失败，保持独立窗口"));
      }
    }
    else
    {
      deploymentPage_->setEmbedState(QStringLiteral("独立窗口"));
    }
    return;
  }

  if (--pendingEmbedPolls_ <= 0)
  {
    embedTimer_->stop();
    deploymentPage_->setEmbedState(QStringLiteral("未找到窗口，保持独立"));
    appendCommLogSafe(
        QStringLiteral("INFO"),
        QStringLiteral("等待窗口超时；编辑器可能仍在加载，可稍后点“嵌入”重试"));
  }
}

void MainWindow::handleFrame(int connectionId, const QByteArray& raw, const QByteArray& body,
                             quint16 reserved, int frameBytes)
{
  const protocol::RouteResult result = router_->route(body);

  // 调试台旁路：不管路由是否成功都送一份，保证坏帧/未命中帧也能在工具1里看到。
  // connectionId < 0 是客户端帧在 handleClientFrame 末尾复用本函数做业务分发，
  // 该帧已经以"客户端网关"身份送过调试台，这里不能再记一次。
  if (tool1Page_ != nullptr && connectionId >= 0)
  {
    debug::IncomingFrame debugFrame;
    debugFrame.raw = raw;
    debugFrame.body = body;
    debugFrame.reserved = reserved;
    debugFrame.frameBytes = frameBytes;
    debugFrame.fromClient = false;
    debugFrame.connectionId = connectionId;
    debugFrame.peer = serverPeers_.value(connectionId);
    debugFrame.routeValid = result.valid;
    debugFrame.routed = result.routed;
    debugFrame.routeModule = protocol::TopicRouter::moduleName(result.module);
    debugFrame.routeNote = result.note;
    debugFrame.routeError = result.error;
    tool1Page_->recordIncomingFrame(debugFrame);
  }

  if (!result.valid)
  {
    appendCommLogSafe(
        QStringLiteral("ERR"),
        QStringLiteral("连接 %1 丢弃帧：%2").arg(connectionId).arg(result.error));
    if (traceEnabled())
    {
      std::fprintf(stderr, "[ant_ui][ERR] conn=%d %s\n", connectionId,
                   result.error.toLocal8Bit().constData());
      std::fflush(stderr);
    }
    return;
  }

  const protocol::Message& message = result.message;
  appendCommLogSafe(
      QStringLiteral("RX"),
      QStringLiteral("%1 %2/%3 %4B%5")
          .arg(message.topic, protocol::TopicRouter::operationName(message.op),
               protocol::TopicRouter::modeName(message.mode))
          .arg(frameBytes)
          .arg(reserved != 0
                   ? QStringLiteral(" (reserved=0x%1)").arg(reserved, 4, 16, QLatin1Char('0'))
                   : QString()));

  QString routeText = protocol::TopicRouter::moduleName(result.module);
  if (!result.note.isEmpty())
  {
    routeText += QStringLiteral("（%1）").arg(result.note);
  }
  if (result.module != protocol::Module::Debug &&
      result.module != protocol::Module::Tool1)
  {
    appendCommLogSafe(
        QStringLiteral("INFO"),
        QStringLiteral("%1 已路由到「%2」，该页尚未接入")
            .arg(message.topic, protocol::TopicRouter::moduleName(result.module)));
  }

  QList<QPair<QString, QString>> fields;
  fields.append({QStringLiteral("op"), protocol::TopicRouter::operationName(message.op)});
  fields.append({QStringLiteral("mode"), protocol::TopicRouter::modeName(message.mode)});
  fields.append({QStringLiteral("msg_type"),
                 message.msgType.isEmpty() ? QStringLiteral("-") : message.msgType});

  QString detail;

  if (message.mode == protocol::PayloadMode::Data)
  {
    const QJsonValue& content = message.content;
    if (content.isObject())
    {
      const QJsonObject object = content.toObject();
      for (auto it = object.begin(); it != object.end(); ++it)
      {
        fields.append({it.key(), summariseValue(it.value())});
      }
      detail = QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Indented));
    }
    else
    {
      detail = summariseValue(content);
      fields.append({QStringLiteral("content"), detail.simplified()});
    }
  }
  else
  {
    if (message.inlinePayload)
    {
      // 内联模式：内容随帧到达，不依赖本机文件系统，跨机器部署时可用。
      const QByteArray decoded = QByteArray::fromBase64(message.inlineBase64.toLatin1());
      const QString name = message.inlineName.isEmpty() ? QStringLiteral("<inline>")
                                                        : message.inlineName;      fields.append({QStringLiteral("file"), name});
      fields.append({QStringLiteral("mode"), QStringLiteral("inline(base64)")});
      fields.append({QStringLiteral("size"), QStringLiteral("%1 字节").arg(decoded.size())});
      detail = QStringLiteral("inline: %1 (%2 字节)").arg(name).arg(decoded.size());
    }
    else
    {
      // 客户端模式的帧：路径在车体上，交给文件服务异步读取；
      // 只有服务端模式（同机）才按本机路径处理。
      if (connectionId < 0 && remoteFileFetcher_ != nullptr)
      {
        handleRemoteFilePayload(message.topic, message.msgType, message.contentPath);
        return;
      }

      const QFileInfo info(message.contentPath);
      fields.append({QStringLiteral("file"), info.absoluteFilePath()});
      fields.append({QStringLiteral("mode"), QStringLiteral("path(本机)")});
      fields.append(
          {QStringLiteral("exists"), info.exists() ? QStringLiteral("是") : QStringLiteral("否")});
      fields.append({QStringLiteral("size"),
                     info.exists() ? QStringLiteral("%1 字节").arg(info.size())
                                   : QStringLiteral("-")});
      fields.append({QStringLiteral("readable"),
                     info.isReadable() ? QStringLiteral("是") : QStringLiteral("否")});
      detail = QStringLiteral("file: %1").arg(info.absoluteFilePath());

      if (!info.exists())
      {
        appendCommLogSafe(
            QStringLiteral("ERR"),
            QStringLiteral("路径模式读取失败：%1（本机不存在该文件）")
                .arg(message.contentPath));
      }
    }
  }

  // 数据面板只存在于回退的协议调试页；JSON 部署页不展示字段表，
  // 这里必须判空，否则整条收帧链路会崩。
  if (deploymentPage_ != nullptr)
  {
    deploymentPage_->showMessagePanel(message.topic, message.msgType, routeText, fields, detail);
  }

  if (traceEnabled())
  {
    std::fprintf(stderr, "[ant_ui][RX] conn=%d topic=%s op=%s mode=%s msg_type=%s route=%s bytes=%d\n",
                 connectionId, message.topic.toLocal8Bit().constData(),
                 protocol::TopicRouter::operationName(message.op).toLocal8Bit().constData(),
                 protocol::TopicRouter::modeName(message.mode).toLocal8Bit().constData(),
                 message.msgType.toLocal8Bit().constData(), routeText.toLocal8Bit().constData(),
                 frameBytes);
    std::fflush(stderr);
  }
}


void MainWindow::updateVersionLabel(QDockWidget* pageDock)
{
  if (versionLabel_ == nullptr || pageDock == nullptr)
  {
    return;
  }

  // 按模块页身份（display.pages 的固定 key）取版本号，而不是按页签标题：
  // 现场把「部署工具」改名后仍应显示 v2.3.0。
  QString pageKey;
  const int index = moduleDocks_.indexOf(pageDock);
  if (index >= 0 && index < modulePageSettings_.size() &&
      moduleDocks_.at(index) == pageDock)
  {
    pageKey = ui::modulePageKey(modulePageSettings_.at(index).page);
  }
  const QString text = ui::versionLabelTextForKey(pageKey);
  // 文本没变就不重新排版：切页签/浮动 Dock 会重复触发这里。
  if (versionLabel_->text() != text)
  {
    versionLabel_->setText(text);
  }
}

void MainWindow::createStatusBar()
{
  // 左侧：当前模块页的软件版本号（部署工具页 v2.3.0，其余页「待定」）。
  // 按页面身份而非页签名称匹配，改 display.pages.title 不影响版本号。
  // 用 addWidget 放到状态栏最左；临时消息显示期间 Qt 会暂时隐藏它，
  // 消息超时后自动恢复（QStatusBar::hideOrShow 的标准行为）。
  versionLabel_ = new QLabel(this);
  versionLabel_->setObjectName(QStringLiteral("statusBarVersionLabel"));
  versionLabel_->setContentsMargins(8, 0, 0, 0);
  versionLabel_->setStyleSheet(
      QStringLiteral("color:%1;").arg(ui::cssColor(ui::statusBarPalette().foreground)));
  versionLabel_->setTextFormat(Qt::PlainText);
  versionLabel_->setToolTip(QStringLiteral("当前模块页的软件版本号，切换页签会随之更新"));
  statusBar()->addWidget(versionLabel_);
  updateVersionLabel(moduleDocks_.value(firstVisiblePageIndex()));

  // 右侧只回答一个问题："和车体连上了吗、链路好不好"。
  // 服务端监听地址/客户端数属调试信息，放在「工具1」页的监听设置里。
  linkStatusLabel_ = new QLabel(this);
  // 固定最小宽度：RTT 数字变化时不至于让整条状态栏左右抖动。
  linkStatusLabel_->setMinimumWidth(460);
  linkStatusLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  linkStatusLabel_->setContentsMargins(0, 0, 8, 0);
  QString tooltip = QStringLiteral(
      "客户端模式：连车体网关（windows_bus_gateway / forklift_bus_gateway，默认 9100）\n");
  const auto& protocolConfig = protocol::ProtocolConfig::instance();
  if (protocolConfig.heartbeatEnabled())
  {
    tooltip += QStringLiteral("心跳 %1 ms；%2 ms 无应答判定断链并自动重连\n")
                   .arg(protocolConfig.heartbeatPeriodMs())
                   .arg(protocolConfig.heartbeatLostAfterMs());
  }
  else
  {
    tooltip += QStringLiteral(
        "心跳已关闭（ant_ui.json 的 protocol.heartbeat_enabled=false）："
        "不发 ping、不按心跳判失联\n");
  }
  tooltip += QStringLiteral("RTT 为平滑/最大；抖动=相邻 RTT 差平滑\n");
  const int tool1Index = ui::modulePageIndex(ui::ModulePage::Tool1);
  if (isModulePageEnabled(tool1Index))
  {
    tooltip += QStringLiteral("本机监听地址可在「%1」页的「监听设置…」中查看")
                   .arg(modulePageTitle(ui::ModulePage::Tool1));
  }
  else
  {
    tooltip += QStringLiteral(
                   "「%1」页已按 display.pages 禁用；本机监听地址请改 "
                   "ant_ui.json 的 protocol.server 段")
                   .arg(modulePageTitle(ui::ModulePage::Tool1));
  }
  linkStatusLabel_->setToolTip(tooltip);
  statusBar()->addPermanentWidget(linkStatusLabel_);
  refreshLinkStatus();

  updateListenStatus();
}

QWidget* MainWindow::statusMessageCanvas() const
{
  // 只有部署工具页在窗口中可见时才锚定它的地图画布；浮出 Dock 的坐标不属于
  // 主窗口客户区，其他模块页也没有同一块画布，统一回退为主窗口居中。
  if (jsonDeployPage_ == nullptr || !isModulePageEnabled(ui::ModulePage::Deployment))
  {
    return nullptr;
  }
  const int deploymentIndex = ui::modulePageIndex(ui::ModulePage::Deployment);
  QDockWidget* dock = moduleDocks_.value(deploymentIndex, nullptr);
  if (dock == nullptr || !dock->isVisible() || dock->isFloating())
  {
    return nullptr;
  }
  return jsonDeployPage_->canvasAnchorWidget();
}

void MainWindow::showStatusMessage(const QString& text, int durationMs)
{
  Q_UNUSED(durationMs);
  const QString message = text.trimmed();
  if (message.isEmpty())
  {
    return;
  }
  // 默认隐藏所有状态消息弹窗；例外是保存成功、点云导入/导出成功这类明确带
  // 文件位置的完成回执。其它状态消息不弹窗、不入队，调用方原有的日志/
  // 状态栏与业务命令保持不变。
  if (!ui::isSaveLocationStatusPopupText(message))
  {
    return;
  }
  showStatusPopup(message);
}

void MainWindow::showStatusPopup(const QString& text)
{
  const QString message = text.trimmed();
  if (message.isEmpty())
  {
    return;
  }
  // 保存成功弹窗：非模态，不阻塞主界面、不抢焦点；连续消息排队，关闭后显示下一条。
  if (statusMessagePopup_ == nullptr)
  {
    statusMessagePopup_ = new ui::StatusMessagePopup(this);
    connect(statusMessagePopup_, &ui::StatusMessagePopup::dismissed, this,
            &MainWindow::showNextStatusMessage);
  }
  // 每次显示都重新取当前画布：页面切换后仍落在可见画布上。
  statusMessagePopup_->setAnchorWidget(statusMessageCanvas());

  if (statusMessagePopup_->isVisible())
  {
    // 正在显示同一条：只抬到最前，不再堆一条。
    if (statusMessagePopup_->messageText() == message)
    {
      statusMessagePopup_->raise();
      return;
    }
    // 同文案已经在排队时也不重复入队。
    if (!pendingStatusMessages_.contains(message))
    {
      pendingStatusMessages_.enqueue(message);
    }
    statusMessagePopup_->raise();
    return;
  }

  statusMessagePopup_->showMessage(message);
}

void MainWindow::showTransientStatusMessage(const QString& text, int durationMs)
{
  Q_UNUSED(text);
  Q_UNUSED(durationMs);
  // 底部瞬态状态消息条统一隐藏：连接初始化/自动加载、进入/退出控制、编辑/保存设置、
  // 连接校验、车体活动错误码与页面操作通知等全部不再显示，也不写入状态栏。
  // 状态本身仍照常更新到页面、操作日志、右下角常驻链路状态与业务对话框。
}

void MainWindow::showNextStatusMessage()
{
  if (statusMessagePopup_ == nullptr || pendingStatusMessages_.isEmpty())
  {
    return;
  }
  statusMessagePopup_->setAnchorWidget(statusMessageCanvas());
  statusMessagePopup_->showMessage(pendingStatusMessages_.dequeue());
}

void MainWindow::clearStatusMessage()
{
  pendingStatusMessages_.clear();
  if (statusMessagePopup_ != nullptr)
  {
    statusMessagePopup_->hide();
  }
  if (messageManager_ != nullptr)
  {
    messageManager_->clearMessages();
  }
  statusBar()->clearMessage();
}

}  // namespace ant_ui
