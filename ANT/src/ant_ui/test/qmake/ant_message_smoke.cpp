// ============================================================================
// AntMessage 画布状态消息条冒烟：不依赖 GTest / CMake。
//
// 用法：
//   qmake ant_message_smoke.pro CONFIG+=release && mingw32-make
//   release\ant_message_smoke.exe [截图.png]
//
// 退出码 0 = 通过。
// ============================================================================
#include "ant_ui/ui/ant_message.h"
#include "ant_ui/ui/ant_message_manager.h"

#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QEventLoop>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QThread>
#include <QWidget>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace
{

int g_failures = 0;

void expect(bool ok, const QString& what)
{
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL %s\n", what.toUtf8().constData());
  }
}

void pump(int ms)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < ms)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QThread::msleep(1);
  }
}

/** @brief 消息在 host 坐标系中的矩形。 */
QRect rectInHost(const QWidget* widget, const QWidget* host)
{
  return QRect(widget->mapTo(host, QPoint(0, 0)), widget->size());
}

/** @brief 取当前所有消息，按屏幕位置从上到下排序。 */
QList<ant_ui::ui::AntMessage*> sortedMessages(QWidget* host)
{
  QList<ant_ui::ui::AntMessage*> messages = host->findChildren<ant_ui::ui::AntMessage*>();
  std::sort(messages.begin(), messages.end(),
            [host](const ant_ui::ui::AntMessage* left, const ant_ui::ui::AntMessage* right) {
              return rectInHost(left, host).top() < rectInHost(right, host).top();
            });
  return messages;
}

}  // namespace

int main(int argc, char** argv)
{
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  QApplication app(argc, argv);

  QWidget host;
  host.resize(1100, 800);
  host.setStyleSheet(QStringLiteral("QWidget#smokeHost { background:#202428; }"));
  host.setObjectName(QStringLiteral("smokeHost"));

  auto* canvas = new QWidget(&host);
  canvas->setObjectName(QStringLiteral("smokeCanvas"));
  canvas->setGeometry(170, 90, 760, 560);
  canvas->setStyleSheet(QStringLiteral("QWidget#smokeCanvas { background:#2B2F33; }"));

  host.show();
  pump(60);

  ant_ui::ui::AntMessageManager manager(canvas, &host);
  expect(manager.messageCount() == 0, QStringLiteral("初始消息数应为 0"));
  expect(manager.bottomMargin() == 24, QStringLiteral("底边距应为 24px"));

  // ---- 类型 / 堆叠 / 最多 3 条 ----
  manager.showMessage(ant_ui::ui::AntMessage::Info,
                      QStringLiteral("正在读取车体文件，请稍候…"));
  manager.showMessage(ant_ui::ui::AntMessage::Success, QStringLiteral("已保存到车体"));
  manager.showMessage(ant_ui::ui::AntMessage::Warning,
                      QStringLiteral("控制车辆中：键盘点动暂停"));
  pump(350);
  expect(manager.messageCount() == 3, QStringLiteral("三条消息应全部入队"));

  // 第 4 条挤掉最旧一条。
  manager.showMessage(ant_ui::ui::AntMessage::Error,
                      QStringLiteral("读取车体点云失败：连接已断开"));
  pump(350);
  expect(manager.messageCount() == 3, QStringLiteral("最多同时显示 3 条"));

  QList<ant_ui::ui::AntMessage*> messages = sortedMessages(&host);
  expect(messages.size() == 3, QStringLiteral("宿主下应有 3 个消息控件"));
  for (ant_ui::ui::AntMessage* message : messages)
  {
    expect(message->hasIcon(), QStringLiteral("消息图标应加载成功"));
    expect(message->isVisible(), QStringLiteral("消息应可见"));
  }

  const QRect canvasRect = rectInHost(canvas, &host);
  if (!messages.isEmpty())
  {
    ant_ui::ui::AntMessage* newest = messages.last();
    const QRect newestRect = rectInHost(newest, &host);
    expect(std::abs(newestRect.center().x() - canvasRect.center().x()) <= 1,
           QStringLiteral("最新消息应水平居中于画布"));
    expect(std::abs(newestRect.bottom() - (canvasRect.bottom() - manager.bottomMargin())) <= 1,
           QStringLiteral("最新消息底边应贴画布底部 24px"));

    // 自上而下每条消息底边间距 = 10（QRect::bottom 含端点，故再减 1）。
    for (int i = 1; i < messages.size(); ++i)
    {
      const QRect upper = rectInHost(messages.at(i - 1), &host);
      const QRect lower = rectInHost(messages.at(i), &host);
      expect(qAbs((lower.top() - upper.bottom() - 1) - 10) <= 1,
             QStringLiteral("堆叠间距应为 10px"));
    }
  }

  // ---- 重复文案去重 ----
  const int countBeforeDedupe = manager.messageCount();
  manager.showMessage(ant_ui::ui::AntMessage::Error,
                      QStringLiteral("读取车体点云失败：连接已断开"));
  pump(40);
  expect(manager.messageCount() == countBeforeDedupe,
         QStringLiteral("相同文案应续期而不是新增"));

  // ---- 画布 resize 后仍底部居中 ----
  canvas->setGeometry(60, 120, 500, 300);
  pump(80);
  messages = sortedMessages(&host);
  expect(!messages.isEmpty(), QStringLiteral("resize 后消息应仍存在"));
  if (!messages.isEmpty())
  {
    const QRect resizedCanvas = rectInHost(canvas, &host);
    const QRect newestRect = rectInHost(messages.last(), &host);
    expect(std::abs(newestRect.center().x() - resizedCanvas.center().x()) <= 1,
           QStringLiteral("resize 后消息应重新水平居中"));
    expect(std::abs(newestRect.bottom() - (resizedCanvas.bottom() - manager.bottomMargin())) <= 1,
           QStringLiteral("resize 后消息应仍贴底"));
  }

  // ---- 底部边距提供者：主窗口用它把消息抬到底部状态栏上方 ----
  manager.setBottomMarginProvider([]() { return 80; });
  pump(80);
  expect(manager.bottomMargin() == 80, QStringLiteral("provider 底边距应为 80px"));
  messages = sortedMessages(&host);
  if (!messages.isEmpty())
  {
    const QRect providerCanvas = rectInHost(canvas, &host);
    const QRect newestRect = rectInHost(messages.last(), &host);
    expect(std::abs(newestRect.bottom() - (providerCanvas.bottom() - 80)) <= 1,
           QStringLiteral("provider 生效后消息应贴到指定底边距"));
  }
  manager.setBottomMarginProvider({});
  expect(manager.bottomMargin() == 24, QStringLiteral("清空 provider 后恢复 24px"));

  // ---- 清空 ----
  manager.clearMessages();
  pump(60);
  expect(manager.messageCount() == 0, QStringLiteral("clearMessages 后队列应为 0"));
  expect(host.findChildren<ant_ui::ui::AntMessage*>().isEmpty(),
         QStringLiteral("clearMessages 后控件应销毁"));

  // ---- 超时自动清理 ----
  manager.showMessage(ant_ui::ui::AntMessage::Info, QStringLiteral("超时消息"), 60);
  pump(500);
  expect(manager.messageCount() == 0, QStringLiteral("短时长消息应超时清理"));

  // ---- 截图（可选）----
  manager.showMessage(ant_ui::ui::AntMessage::Info,
                      QStringLiteral("正在读取车体文件，请稍候…"), 60000);
  manager.showMessage(ant_ui::ui::AntMessage::Success, QStringLiteral("已保存到车体"), 60000);
  manager.showMessage(ant_ui::ui::AntMessage::Error,
                      QStringLiteral("读取车体点云失败：连接已断开"), 60000);
  pump(450);
  if (argc > 1)
  {
    const QString path = QString::fromLocal8Bit(argv[1]);
    if (host.grab().save(path))
    {
      std::printf("screenshot: %s\n", path.toUtf8().constData());
    }
    else
    {
      std::printf("WARN 截图保存失败：%s\n", path.toUtf8().constData());
    }
  }

  if (g_failures > 0)
  {
    std::printf("ant_message_smoke: %d 项失败\n", g_failures);
    return 1;
  }
  std::printf("ant_message_smoke: OK\n");
  return 0;
}
