#include "ant_ui/platform/x11_window_finder.h"
#include "ant_ui/main_window.h"
#include "ant_ui/ui/app_version.h"
#include "ant_ui/ui/app_icon.h"

#if defined(ANT_UI_HAVE_TOOL)
#include "ant_ui/storage/config_store.h"
#include "ant_ui/view/font_settings.h"
#endif
#include "ant_ui/protocol/vehicle_client.h"
#include "ant_ui/protocol/vehicle_server.h"
#include "ant_ui/storage/log_export.h"

#include <QApplication>
#include <QAction>
#include <QSurfaceFormat>
#include <QCoreApplication>
#include <QDebug>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

#if defined(ANT_UI_WITH_ROS)
#include <ros/init.h>
#endif

#if defined(_WIN32)
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#endif

#include <cstdio>

namespace
{

/**
 * @brief 无界面自检：本机起监听 + 客户端回环发送一帧，验证 HP-Socket 分帧链路。
 *
 * 用法：ant_ui --selftest [端口]
 */
int runSelfTest(int argc, char** argv)
{
  QCoreApplication app(argc, argv);

  int port = 19201;
  for (int i = 1; i + 1 < argc; ++i)
  {
    if (QString::fromLocal8Bit(argv[i]) == QStringLiteral("--selftest"))
    {
      bool ok = false;
      const int parsed = QString::fromLocal8Bit(argv[i + 1]).toInt(&ok);
      if (ok && parsed > 0 && parsed < 65536)
      {
        port = parsed;
      }
    }
  }

  ant_ui::protocol::VehicleServer server;
  ant_ui::protocol::VehicleClient client;
  bool failed = false;

  QObject::connect(&server, &ant_ui::protocol::VehicleServer::frameReceived, &app,
                   [&](int, const QByteArray& raw, const QByteArray& body, quint16 reserved,
                       int frameBytes) {
                     const QJsonObject object = QJsonDocument::fromJson(body).object();
                     const bool ok = object.value(QStringLiteral("topic")).toString() ==
                                         QStringLiteral("/chassis/battery") &&
                                     reserved == 7 && frameBytes == body.size() + 8 &&
                                     raw.size() == frameBytes &&
                                     static_cast<unsigned char>(raw.at(0)) == 0xAA;
                     std::printf("server received %d bytes, reserved=%u, frame=%d -> %s\n",
                                 static_cast<int>(body.size()), reserved, frameBytes,
                                 ok ? "OK" : "MISMATCH");
                     if (!ok)
                     {
                       failed = true;
                     }
                     app.quit();
                   });

  QString error;
  if (!server.start(QStringLiteral("127.0.0.1"), static_cast<quint16>(port), &error))
  {
    std::fprintf(stderr, "selftest: %s\n", error.toLocal8Bit().constData());
    return 2;
  }

  QObject::connect(&client, &ant_ui::protocol::VehicleClient::connectedToPeer, &app,
                   [&](const QString&, quint16) {
                     const QByteArray body =
                         QByteArrayLiteral("{\"topic\":\"/chassis/battery\",\"op\":\"publish\","
                                           "\"msg_type\":\"custom_msgs/"
                                           "BatteryState\",\"content\":{\"mode\":\"data\","
                                           "\"percent\":86}}");
                     QString sendError;
                     if (!client.sendFrame(body, 7, &sendError))
                     {
                       std::fprintf(stderr, "selftest: %s\n",
                                    sendError.toLocal8Bit().constData());
                       failed = true;
                       app.quit();
                     }
                   });

  QObject::connect(&client, &ant_ui::protocol::VehicleClient::protocolError, &app,
                   [&](const QString& text) {
                     std::fprintf(stderr, "selftest client error: %s\n",
                                  text.toLocal8Bit().constData());
                     failed = true;
                     app.quit();
                   });

  if (!client.connectTo(QStringLiteral("127.0.0.1"), static_cast<quint16>(port), &error))
  {
    std::fprintf(stderr, "selftest: %s\n", error.toLocal8Bit().constData());
    server.stop();
    return 2;
  }

  QTimer::singleShot(5000, &app, [&]() {
    std::fprintf(stderr, "selftest: timeout\n");
    failed = true;
    app.quit();
  });

  app.exec();
  client.disconnectFromPeer();
  server.stop();
  return failed ? 1 : 0;
}

bool hasFlag(int argc, char** argv, const char* flag)
{
  for (int i = 1; i < argc; ++i)
  {
    if (QString::fromLocal8Bit(argv[i]) == QString::fromLocal8Bit(flag))
    {
      return true;
    }
  }
  return false;
}

quint16 parsePortOption(int argc, char** argv, const char* flag, quint16 fallback)
{
  for (int i = 1; i + 1 < argc; ++i)
  {
    if (QString::fromLocal8Bit(argv[i]) == QString::fromLocal8Bit(flag))
    {
      bool ok = false;
      const int parsed = QString::fromLocal8Bit(argv[i + 1]).toInt(&ok);
      if (ok && parsed > 0 && parsed < 65536)
      {
        return static_cast<quint16>(parsed);
      }
    }
  }
  return fallback;
}

}  // namespace

#if defined(_WIN32)
/**
 * @brief 以 GUI 子系统链接时，控制台输出默认没有宿主。
 *
 * 双击运行不应该出现黑框；但 `--selftest` 与 `ANT_UI_TRACE*` 需要把日志
 * 打到调用方的控制台（cmd / PowerShell / CI）。这里只在需要时附加到父进程
 * 的控制台，并把 stdout/stderr 重新指过去。
 */
static void attachParentConsoleIfNeeded(int argc, char** argv)
{
  bool needsConsole = false;
  for (int i = 1; i < argc; ++i)
  {
    const char* arg = argv[i];
    if (arg != nullptr && std::strcmp(arg, "--selftest") == 0)
    {
      needsConsole = true;
      break;
    }
  }
  if (!needsConsole &&
      (std::getenv("ANT_UI_TRACE") != nullptr || std::getenv("ANT_UI_TRACE_RENDER") != nullptr))
  {
    needsConsole = true;
  }
  if (!needsConsole)
  {
    return;
  }
  if (AttachConsole(ATTACH_PARENT_PROCESS) == 0 && AllocConsole() == 0)
  {
    return;
  }
  FILE* stream = nullptr;
  freopen_s(&stream, "CONOUT$", "w", stdout);
  freopen_s(&stream, "CONOUT$", "w", stderr);
}

#endif

int main(int argc, char** argv)
{
#if defined(_WIN32)
  attachParentConsoleIfNeeded(argc, argv);
#endif

  if (hasFlag(argc, argv, "--selftest"))
  {
    return runSelfTest(argc, argv);
  }

  const quint16 listenPort = parsePortOption(argc, argv, "--listen", 0);

#if defined(ANT_UI_WITH_ROS)
  // 仅用于向 ROS master 查询话题名；不订阅、不发布任何话题数据。
  // NoSigintHandler：Ctrl+C 仍由 Qt 处理，避免与 ROS 的信号处理冲突。
  // 未启用 ANT_UI_WITH_ROS 时（Windows / 纯 Qt 构建）整段跳过，壳不依赖 ROS。
  try
  {
    ros::init(argc, argv, "ant_ui",
              ros::init_options::AnonymousName | ros::init_options::NoSigintHandler);
  }
  catch (const std::exception& error)
  {
    std::fprintf(stderr, "ros::init failed: %s\n", error.what());
  }
#endif

  // 必须在 QApplication 之前设置：3D 视图要 3.3 Core，
  // 且多视图（主窗口 + 浮动 Dock）需要共享上下文才能不重复占显存。
  QSurfaceFormat format;
  format.setVersion(3, 3);
  format.setProfile(QSurfaceFormat::CoreProfile);
  format.setDepthBufferSize(24);
  format.setStencilBufferSize(8);
  format.setSamples(4);
  QSurfaceFormat::setDefaultFormat(format);
  QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);

#if defined(ANT_UI_HAVE_TOOL)
  // 字体统一由 FontSettings 在控件 Polish/Show/StyleChange 时落到所有控件，
  // 包括列表/表格/日志等内容条目；AntApplication 负责转发这些事件。
  ant_ui::view::AntApplication app(argc, argv);
#else
  QApplication app(argc, argv);
#endif
  QApplication::setApplicationName(QStringLiteral("ANT UI"));
  QApplication::setApplicationVersion(ant_ui::ui::applicationVersion());
  QApplication::setOrganizationName(QStringLiteral("ANT"));
  // 标题栏/任务栏图标：resources/logo.ico（与 exe 的文件图标同源），见 ui/app_icon.h。
  QApplication::setWindowIcon(ant_ui::ui::windowIcon());

  // QApplication 之后安装：链上 Qt 自己的 X 错误处理器，仅静默 BadWindow。
  ant_ui::launcher::installXErrorHandler();

  // 日志功能默认开启：尽早安装 Qt 消息处理器并应用 logging.enabled，把配置加载、
  // 协议链路等启动阶段的后台输出也收进「导出日志」缓冲；处理器幂等，MainWindow
  // 构造时会再确保一次。
  ant_ui::storage::RuntimeLog::instance().installQtMessageHandler();
  const ant_ui::storage::LogExportSettings logExportSettings =
      ant_ui::storage::resolveLogExportSettings();
  ant_ui::storage::RuntimeLog::instance().setEnabled(logExportSettings.enabled);

#if defined(ANT_UI_HAVE_TOOL)
  // 单机模式：配置来自本地（QSettings / JSON），不再读 ROS master。
  // 数据根目录默认取程序目录，可用 --data-root <目录> 覆盖。
  QString dataRoot;
  for (int i = 1; i + 1 < argc; ++i)
  {
    if (QString::fromLocal8Bit(argv[i]) == QStringLiteral("--data-root"))
    {
      dataRoot = QString::fromLocal8Bit(argv[i + 1]);
      break;
    }
  }
  ant_ui::view::ConfigStore::install(dataRoot);

  // 字体设置应用到全部控件（含列表/表格/日志等内容条目），
  // 不再只设置 QApplication 后让样式表里的字号压过去。
  ant_ui::view::FontSettings::install();
#endif

  ant_ui::MainWindow window(listenPort);
  window.show();


  // 冒烟用：设置 ANT_UI_EXIT_AFTER_MS 后自动退出，便于脚本验证"正常关闭不崩溃"。
  // 不设置时行为完全不变。
  const int exitAfterMs = qEnvironmentVariableIntValue("ANT_UI_EXIT_AFTER_MS");
  if (exitAfterMs > 0)
  {
    // 先关所有顶层窗口（含模态对话框），再退出：
    // 这样析构路径（GL 资源释放）也会被走到，才算真的验证"退出不崩"。
    // 可选截图：ANT_UI_SCREENSHOT=<png> 在退出前抓一张主窗口图，便于无人值守核对布局。
    const QString shotPath = qEnvironmentVariable("ANT_UI_SCREENSHOT");
    if (!shotPath.isEmpty())
    {
      QTimer::singleShot(exitAfterMs / 2, &window, [&window, shotPath]() {
        if (window.grab().save(shotPath))
        {
          qInfo().noquote() << QStringLiteral("已截图 %1").arg(shotPath);
        }
      });
    }

    QTimer::singleShot(exitAfterMs, &app, []() {
      QApplication::closeAllWindows();
      QCoreApplication::quit();
    });
  }

  // 冒烟/无人值守验收用：设 ANT_UI_OPEN_LOG_SERVER=1 后，在事件循环启动时触发
  // 「日志 → 日志服务器」菜单入口（与用户实际点击走同一个 QAction）。不设置时无影响。
  if (qEnvironmentVariableIsSet("ANT_UI_OPEN_LOG_SERVER"))
  {
    QTimer::singleShot(0, &window, [&window]() {
      if (QAction* action = window.findChild<QAction*>(QStringLiteral("logServerAction")))
      {
        action->trigger();
      }
    });
  }

  // --connect host:port：启动即连车体（现场做桌面快捷方式用，省一次点击）。
  for (int i = 1; i + 1 < argc; ++i)
  {
    if (QString::fromLocal8Bit(argv[i]) == QStringLiteral("--connect"))
    {
      window.connectToEndpoint(QString::fromLocal8Bit(argv[i + 1]));
      break;
    }
  }

  // --open-map <目录>：启动后直接打开地图视图。
  // 单机调试与"双击即看地图"都用得上；也让 wine 冒烟能覆盖 GL 渲染路径。
  for (int i = 1; i + 1 < argc; ++i)
  {
    if (QString::fromLocal8Bit(argv[i]) == QStringLiteral("--open-map"))
    {
      const QString directory = QString::fromLocal8Bit(argv[i + 1]);
      QTimer::singleShot(0, &window, [&window, directory]() {
        window.openMapViewAt(directory);
      });
      break;
    }
  }

  return app.exec();
}
