/**
 * @file vehicle_connection_prompt_test.cpp
 * @brief 「未连接车体」提示窗 + 提示调度器冒烟：字段/按钮语义、首次延迟、
 *        关掉后继续、离线静默、连上停止、重连恢复、用户主动触发、宿主隐藏跳过。
 *
 * offscreen 运行：不依赖真实桌面与车体；所有重复周期都用 50~150 ms 的短定时器
 * 配事件泵验证，不等待生产默认的 800 ms / 2 分钟。
 */
#include <gtest/gtest.h>

#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QThread>
#include <QWidget>

#include "ant_ui/ui/vehicle_connection_prompt.h"
#include "ant_ui/ui/vehicle_connection_prompt_dialog.h"

using ant_ui::ui::VehicleConnectionPrompt;
using ant_ui::ui::VehicleConnectionPromptDialog;

namespace
{

/** @brief 处理事件循环 ms 毫秒：短睡 + 反复 processEvents，等价于 GUI 空闲。 */
void pumpEvents(int milliseconds)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < milliseconds)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    QThread::msleep(5);
  }
}

/** @brief 按对象名找控件；找不到时记一条断言失败（不用 ASSERT 以便返回指针）。 */
template <typename T>
T* find(QWidget& root, const char* name)
{
  T* widget = root.findChild<T*>(QString::fromLatin1(name));
  EXPECT_NE(widget, nullptr) << "缺少控件：" << name;
  return widget;
}

/** @brief 在宿主窗口下找控制器懒创建的提示窗；还没弹过时返回 nullptr。 */
VehicleConnectionPromptDialog* findDialog(QWidget& host)
{
  return host.findChild<VehicleConnectionPromptDialog*>();
}

/** @brief 显示宿主窗口：offscreen 下 show() 即可，尺寸给稳定值避免 overlay 抖动。 */
void showHost(QWidget& host)
{
  host.resize(800, 600);
  host.show();
  QApplication::processEvents();
}

/** @brief 在 host 行里按回车：QLineEdit 发 returnPressed，弹窗连到连接逻辑。 */
void pressEnterInHost(QLineEdit* hostEdit)
{
  QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
  QApplication::sendEvent(hostEdit, &press);
  QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
  QApplication::sendEvent(hostEdit, &release);
}

}  // namespace

// 弹窗字段：对象名、端口范围/默认值、空 host 禁用连接、正文与被控状态行。
TEST(VehicleConnectionPromptDialogTest, DialogUiFields)
{
  VehicleConnectionPromptDialog dialog;
  dialog.show();
  QApplication::processEvents();

  EXPECT_EQ(dialog.windowTitle(), QStringLiteral("未连接车体"));
  const QLabel* message = find<QLabel>(dialog, "vehiclePromptMessage");
  ASSERT_NE(message, nullptr);
  EXPECT_EQ(message->text(), QStringLiteral("提示：未连接车体，请连接车体使用本工具。"));
  EXPECT_TRUE(message->wordWrap()) << "正文要能换行";

  QLineEdit* hostEdit = find<QLineEdit>(dialog, "vehiclePromptHost");
  QSpinBox* portSpin = find<QSpinBox>(dialog, "vehiclePromptPort");
  QPushButton* connectButton = find<QPushButton>(dialog, "vehiclePromptConnect");
  QPushButton* offlineButton = find<QPushButton>(dialog, "vehiclePromptOffline");
  QPushButton* closeButton = find<QPushButton>(dialog, "vehiclePromptClose");
  QLabel* statusLabel = find<QLabel>(dialog, "vehiclePromptStatus");
  ASSERT_NE(hostEdit, nullptr);
  ASSERT_NE(portSpin, nullptr);
  ASSERT_NE(connectButton, nullptr);
  ASSERT_NE(offlineButton, nullptr);
  ASSERT_NE(closeButton, nullptr);
  ASSERT_NE(statusLabel, nullptr);

  EXPECT_EQ(hostEdit->placeholderText(), QStringLiteral("192.168.1.100"));
  EXPECT_EQ(portSpin->minimum(), 1024);
  EXPECT_EQ(portSpin->maximum(), 65535);
  EXPECT_EQ(portSpin->value(), 9100);
  EXPECT_EQ(connectButton->text(), QStringLiteral("连接车体"));
  EXPECT_EQ(offlineButton->text(), QStringLiteral("我已知晓，开启离线连接"));
  EXPECT_EQ(closeButton->text(), QStringLiteral("关闭弹窗"));

  // 空 host 不允许连接，避免回车把空地址发出去；setEndpoint 之后才可用。
  EXPECT_TRUE(hostEdit->text().isEmpty());
  EXPECT_FALSE(connectButton->isEnabled());
  dialog.setEndpoint(QStringLiteral(" 192.168.1.100 "), 9200);
  EXPECT_EQ(dialog.host(), QStringLiteral("192.168.1.100")) << "host() 应去掉首尾空白";
  EXPECT_EQ(dialog.port(), 9200);
  EXPECT_EQ(hostEdit->text(), QStringLiteral("192.168.1.100"));
  EXPECT_TRUE(connectButton->isEnabled());

  // 状态行：空串隐藏；busy 显示「正在连接车体…」并禁用连接按钮，结束后恢复原文。
  EXPECT_FALSE(statusLabel->isVisible());
  dialog.setStatusText(QStringLiteral("连接失败：超时"));
  EXPECT_TRUE(statusLabel->isVisible());
  EXPECT_TRUE(statusLabel->text().contains(QStringLiteral("连接失败")));
  dialog.setBusy(true);
  EXPECT_FALSE(connectButton->isEnabled());
  EXPECT_TRUE(statusLabel->text().contains(QStringLiteral("正在连接车体")));
  dialog.setBusy(false);
  EXPECT_TRUE(connectButton->isEnabled());
  EXPECT_TRUE(statusLabel->text().contains(QStringLiteral("连接失败")))
      << "忙碌结束后要恢复调用方给的状态文字";
  dialog.setStatusText(QString());
  EXPECT_FALSE(statusLabel->isVisible());
}

// 信号语义：host 行回车 = 点「连接车体」（弹窗不关）；离线发信号并关窗；关闭 = reject。
TEST(VehicleConnectionPromptDialogTest, DialogSignals)
{
  VehicleConnectionPromptDialog dialog;
  dialog.setEndpoint(QStringLiteral("192.168.1.100"), 9100);
  dialog.show();
  QApplication::processEvents();
  ASSERT_TRUE(dialog.isVisible());

  int connectCount = 0;
  QString connectHost;
  int connectPort = 0;
  QObject::connect(&dialog, &VehicleConnectionPromptDialog::connectRequested,
                   [&](const QString& requestedHost, int requestedPort) {
                     ++connectCount;
                     connectHost = requestedHost;
                     connectPort = requestedPort;
                   });
  int offlineCount = 0;
  QObject::connect(&dialog, &VehicleConnectionPromptDialog::offlineModeRequested,
                   [&]() { ++offlineCount; });

  QLineEdit* hostEdit = find<QLineEdit>(dialog, "vehiclePromptHost");
  QSpinBox* portSpin = find<QSpinBox>(dialog, "vehiclePromptPort");
  QPushButton* connectButton = find<QPushButton>(dialog, "vehiclePromptConnect");
  QPushButton* offlineButton = find<QPushButton>(dialog, "vehiclePromptOffline");
  QPushButton* closeButton = find<QPushButton>(dialog, "vehiclePromptClose");
  ASSERT_NE(hostEdit, nullptr);
  ASSERT_NE(portSpin, nullptr);
  ASSERT_NE(connectButton, nullptr);
  ASSERT_NE(offlineButton, nullptr);
  ASSERT_NE(closeButton, nullptr);

  hostEdit->setText(QStringLiteral("  10.0.0.5  "));
  portSpin->setValue(9300);
  pressEnterInHost(hostEdit);
  EXPECT_EQ(connectCount, 1);
  EXPECT_EQ(connectHost, QStringLiteral("10.0.0.5"));
  EXPECT_EQ(connectPort, 9300);
  EXPECT_TRUE(dialog.isVisible()) << "发出连接请求后弹窗保持打开，由调用方决定关闭";

  connectButton->click();
  EXPECT_EQ(connectCount, 2);
  EXPECT_EQ(connectHost, QStringLiteral("10.0.0.5"));
  EXPECT_EQ(connectPort, 9300);

  // 离线：先发信号，再 accept() 关窗。
  offlineButton->click();
  EXPECT_EQ(offlineCount, 1);
  EXPECT_FALSE(dialog.isVisible());

  // 「关闭弹窗」= reject()。
  dialog.show();
  QApplication::processEvents();
  ASSERT_TRUE(dialog.isVisible());
  closeButton->click();
  EXPECT_FALSE(dialog.isVisible());
  EXPECT_EQ(dialog.result(), QDialog::Rejected);
}

// start() 先等首次延迟（给自动连接留时间），到点才弹窗并用默认端点预填。
TEST(VehicleConnectionPromptTest, StartShowsPromptAfterFirstDelay)
{
  QWidget host;
  showHost(host);
  VehicleConnectionPrompt prompt(&host);
  prompt.setFirstPromptDelayMs(50);
  prompt.setIntervalMs(60000);
  EXPECT_FALSE(prompt.isPromptVisible()) << "start() 之前不该有弹窗";
  EXPECT_FALSE(prompt.offlineMode());

  prompt.start();
  EXPECT_FALSE(prompt.isPromptVisible()) << "首次延迟内不弹";
  pumpEvents(200);
  EXPECT_TRUE(prompt.isPromptVisible());

  VehicleConnectionPromptDialog* dialog = findDialog(host);
  ASSERT_NE(dialog, nullptr);
  EXPECT_EQ(dialog->host(), QStringLiteral("192.168.1.100")) << "未注入 provider 时用默认地址";
  EXPECT_EQ(dialog->port(), 9100);
  EXPECT_EQ(dialog->windowTitle(), QStringLiteral("未连接车体"));
}

// 关掉弹窗只是跳过这一轮：间隔后还要再提示。
TEST(VehicleConnectionPromptTest, CloseThenRepeatPrompts)
{
  QWidget host;
  showHost(host);
  VehicleConnectionPrompt prompt(&host);
  prompt.setFirstPromptDelayMs(50);
  prompt.setIntervalMs(150);
  prompt.start();
  pumpEvents(150);
  ASSERT_TRUE(prompt.isPromptVisible());

  VehicleConnectionPromptDialog* dialog = findDialog(host);
  ASSERT_NE(dialog, nullptr);
  dialog->reject();  // 等价于点「关闭弹窗」
  EXPECT_FALSE(prompt.isPromptVisible());

  pumpEvents(400);
  EXPECT_TRUE(prompt.isPromptVisible()) << "间隔到点应再次提示";
  EXPECT_FALSE(prompt.offlineMode());
}

// 「我已知晓，开启离线连接」：关窗、停表，之后不再自动提示。
TEST(VehicleConnectionPromptTest, OfflineStopsPrompts)
{
  QWidget host;
  showHost(host);
  VehicleConnectionPrompt prompt(&host);
  prompt.setFirstPromptDelayMs(50);
  prompt.setIntervalMs(150);
  prompt.start();
  pumpEvents(150);
  ASSERT_TRUE(prompt.isPromptVisible());

  VehicleConnectionPromptDialog* dialog = findDialog(host);
  ASSERT_NE(dialog, nullptr);
  QPushButton* offlineButton = find<QPushButton>(*dialog, "vehiclePromptOffline");
  ASSERT_NE(offlineButton, nullptr);
  offlineButton->click();

  EXPECT_TRUE(prompt.offlineMode());
  EXPECT_FALSE(prompt.isPromptVisible());
  pumpEvents(400);
  EXPECT_FALSE(prompt.isPromptVisible()) << "离线后必须彻底静默";
  EXPECT_TRUE(prompt.offlineMode());
}

// 连接请求透传；连上后关窗、停表、清离线标记。
TEST(VehicleConnectionPromptTest, ConnectStopsAndClearsOffline)
{
  QWidget host;
  showHost(host);
  VehicleConnectionPrompt prompt(&host);
  prompt.setFirstPromptDelayMs(50);
  prompt.setIntervalMs(60000);

  int connectCount = 0;
  QString connectHost;
  int connectPort = 0;
  QObject::connect(&prompt, &VehicleConnectionPrompt::connectRequested,
                   [&](const QString& requestedHost, int requestedPort) {
                     ++connectCount;
                     connectHost = requestedHost;
                     connectPort = requestedPort;
                   });
  prompt.start();
  pumpEvents(150);
  ASSERT_TRUE(prompt.isPromptVisible());

  VehicleConnectionPromptDialog* dialog = findDialog(host);
  ASSERT_NE(dialog, nullptr);
  QLineEdit* hostEdit = find<QLineEdit>(*dialog, "vehiclePromptHost");
  QPushButton* connectButton = find<QPushButton>(*dialog, "vehiclePromptConnect");
  ASSERT_NE(hostEdit, nullptr);
  ASSERT_NE(connectButton, nullptr);
  hostEdit->setText(QStringLiteral("192.168.1.101"));
  connectButton->click();

  EXPECT_EQ(connectCount, 1);
  EXPECT_EQ(connectHost, QStringLiteral("192.168.1.101"));
  EXPECT_EQ(connectPort, 9100);
  EXPECT_TRUE(prompt.isPromptVisible()) << "连接结果还没回来，弹窗不自己关";

  prompt.setConnected(true);
  EXPECT_FALSE(prompt.isPromptVisible());
  EXPECT_FALSE(prompt.offlineMode());
}

// 连上再断开：不必等 start()，立即重新提示。
TEST(VehicleConnectionPromptTest, DisconnectAfterConnectResumes)
{
  QWidget host;
  showHost(host);
  VehicleConnectionPrompt prompt(&host);
  prompt.setFirstPromptDelayMs(50);
  prompt.setIntervalMs(60000);
  prompt.setConnected(true);
  EXPECT_FALSE(prompt.isPromptVisible());

  prompt.setConnected(false);
  EXPECT_TRUE(prompt.isPromptVisible()) << "断开后应立即提示";
  EXPECT_FALSE(prompt.offlineMode());
}

// showNow() 无视离线：未连接时点了导入/保存车体，仍要提示一次且不改离线标记。
TEST(VehicleConnectionPromptTest, ShowNowIgnoresOffline)
{
  QWidget host;
  showHost(host);
  VehicleConnectionPrompt prompt(&host);
  prompt.setFirstPromptDelayMs(50);
  prompt.setIntervalMs(60000);
  prompt.start();
  pumpEvents(150);
  ASSERT_TRUE(prompt.isPromptVisible());

  VehicleConnectionPromptDialog* dialog = findDialog(host);
  ASSERT_NE(dialog, nullptr);
  QPushButton* offlineButton = find<QPushButton>(*dialog, "vehiclePromptOffline");
  ASSERT_NE(offlineButton, nullptr);
  offlineButton->click();
  ASSERT_TRUE(prompt.offlineMode());
  ASSERT_FALSE(prompt.isPromptVisible());

  prompt.showNow();
  EXPECT_TRUE(prompt.isPromptVisible()) << "用户主动触发必须显示";
  EXPECT_TRUE(prompt.offlineMode()) << "showNow 不该清离线标记";
}

// Esc 紧急断开：抑制自动断开提示，直到下一次连接成功后再次断开才恢复。
TEST(VehicleConnectionPromptTest, SuppressUntilReconnectSilencesDisconnectPrompt)
{
  QWidget host;
  showHost(host);
  VehicleConnectionPrompt prompt(&host);
  prompt.setFirstPromptDelayMs(50);
  prompt.setIntervalMs(60000);
  prompt.start();
  pumpEvents(150);
  ASSERT_TRUE(prompt.isPromptVisible());

  prompt.suppressUntilReconnect();
  EXPECT_TRUE(prompt.promptsSuppressed());
  EXPECT_FALSE(prompt.isPromptVisible()) << "抑制时必须收起当前弹窗";

  // 紧急断开后的链路断开回调：保持静默。
  prompt.setConnected(false);
  EXPECT_FALSE(prompt.isPromptVisible());
  // start() 也不能重新开始循环。
  prompt.start();
  pumpEvents(150);
  EXPECT_FALSE(prompt.isPromptVisible());

  // 用户主动导入/保存选车体：showNow() 仍允许显示一次，但不恢复自动循环。
  prompt.showNow();
  EXPECT_TRUE(prompt.isPromptVisible());

  // 重新连接成功清除抑制；再断开恢复原提示行为。
  prompt.setConnected(true);
  EXPECT_FALSE(prompt.promptsSuppressed());
  prompt.setConnected(false);
  EXPECT_TRUE(prompt.isPromptVisible()) << "重连后再断开应恢复提示";
}

// 宿主窗口不可见：本轮直接跳过，不创建弹窗去挡别的程序。
TEST(VehicleConnectionPromptTest, SkipsWhenHostHidden)
{
  QWidget host;
  showHost(host);
  VehicleConnectionPrompt prompt(&host);
  prompt.setFirstPromptDelayMs(50);
  prompt.setIntervalMs(60000);
  host.hide();
  QApplication::processEvents();
  ASSERT_FALSE(host.isVisible());

  prompt.start();
  pumpEvents(200);
  EXPECT_FALSE(prompt.isPromptVisible());
  EXPECT_EQ(findDialog(host), nullptr) << "跳过的轮次不该创建弹窗";
}

int main(int argc, char** argv)
{
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  QApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
