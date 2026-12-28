// ============================================================================
// 状态消息弹窗冒烟（仅保存成功且带保存位置的状态消息可弹窗）：
//   - 标题、信息图标、正文和「确定」按钮；
//   - 不自动消失，必须由用户确认；
//   - 非模态、不抢焦点，确认后发出 dismissed。
//   - 筛选器只放行保存成功且带保存位置的消息，导入/导出等其它消息不弹窗。
// 用法：status_message_popup_smoke.exe [截图.png]
// 退出码 0 = 通过。
// ============================================================================
#include <QApplication>
#include <QByteArray>
#include <QColor>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QLabel>
#include <QPushButton>
#include <QTextStream>
#include <QThread>
#include <QWidget>

#include "ant_ui/ui/status_message_popup.h"

namespace
{

bool expect(bool ok, const QString& message)
{
  if (!ok)
  {
    QTextStream(stderr) << "FAIL " << message << '\n';
  }
  return ok;
}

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

}  // namespace

int main(int argc, char** argv)
{
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  QApplication app(argc, argv);

  bool ok = true;
  QWidget host;
  host.resize(1000, 700);
  host.show();
  QApplication::processEvents();

  ant_ui::ui::StatusMessagePopup popup(&host);
  int dismissed = 0;
  QObject::connect(&popup, &ant_ui::ui::StatusMessagePopup::dismissed, &popup,
                   [&dismissed]() { ++dismissed; });

  popup.showMessage(QStringLiteral("已保存地图压缩包：D:/maps/factory.zip"));
  QApplication::processEvents();
  ok &= expect(popup.isVisible(), QStringLiteral("showMessage 后弹窗应可见"));
  ok &= expect(popup.windowTitle() == QStringLiteral("状态消息"),
               QStringLiteral("标题应为「状态消息」"));
  ok &= expect(popup.findChild<QLabel*>(QStringLiteral("statusMessagePopupIcon")) != nullptr,
               QStringLiteral("应显示系统标准信息图标"));
  ok &= expect(popup.windowModality() == Qt::NonModal,
               QStringLiteral("应保持非模态"));
  ok &= expect(popup.messageText().contains(QStringLiteral("已保存地图压缩包")),
               QStringLiteral("消息文本应写入弹窗"));
  ok &= expect(!popup.styleSheet().contains(QStringLiteral("#bedbf9")),
               QStringLiteral("不应再使用旧浅蓝卡片"));

  QPushButton* confirm =
      popup.findChild<QPushButton*>(QStringLiteral("statusMessagePopupConfirm"));
  ok &= expect(confirm != nullptr, QStringLiteral("缺少系统「确定」按钮"));
  if (confirm != nullptr)
  {
    ok &= expect(confirm->text() == QStringLiteral("确定"),
                 QStringLiteral("确认按钮文案应为「确定」"));
  }

  // 不自动消失。
  pumpEvents(300);
  ok &= expect(popup.isVisible(), QStringLiteral("状态消息不应自动消失"));

  if (argc > 1)
  {
    const QString path = QString::fromLocal8Bit(argv[1]);
    ok &= expect(popup.grab().save(path), QStringLiteral("截图保存失败：%1").arg(path));
  }

  if (confirm != nullptr)
  {
    confirm->click();
    pumpEvents(30);
  }
  ok &= expect(!popup.isVisible(), QStringLiteral("确认后弹窗应隐藏"));
  ok &= expect(dismissed == 1, QStringLiteral("确认应发一次 dismissed 信号"));

  using ant_ui::ui::isSaveLocationStatusPopupText;
  ok &= expect(isSaveLocationStatusPopupText(
                   QStringLiteral("已保存地图压缩包：D:/maps/factory.zip")),
               QStringLiteral("保存成功且带保存位置的消息应允许弹窗"));
  ok &= expect(isSaveLocationStatusPopupText(
                   QStringLiteral("已保存到车体 MAPS/load（6 个文件）")),
               QStringLiteral("写回车体成功且带保存位置的消息应允许弹窗"));
  ok &= expect(isSaveLocationStatusPopupText(
                   QStringLiteral("已导出点云：D:/maps/pixel.png")),
               QStringLiteral("点云导出成功且带目标路径的消息应允许弹窗"));
  ok &= expect(isSaveLocationStatusPopupText(
                   QStringLiteral("已加载点云文件：\nD:/maps/a.pcd")),
               QStringLiteral("点云导入成功且带源文件路径的消息应允许弹窗"));
  ok &= expect(!isSaveLocationStatusPopupText(
                   QStringLiteral("已导入点云：1 个文件 → F1（共 4269368 点） · 正在生成点云图…")),
               QStringLiteral("点云导入状态不应弹窗"));
  ok &= expect(!isSaveLocationStatusPopupText(
                   QStringLiteral("F1 点云图已显示：4774 × 3793 px · 0.089 m/px · 点 63703 像素")),
               QStringLiteral("点云图显示状态不应弹窗"));
  ok &= expect(!isSaveLocationStatusPopupText(
                   QStringLiteral("已导入地图压缩包 222.zip（6 个文件）")),
               QStringLiteral("地图导入状态不应弹窗"));
  ok &= expect(!isSaveLocationStatusPopupText(QStringLiteral("设置已保存")),
               QStringLiteral("没有保存位置的设置已保存状态不应弹窗"));
  ok &= expect(!isSaveLocationStatusPopupText(
                   QStringLiteral("UiTick 超过 8 ms 预算：本次 20 ms，累计 1103 次")),
               QStringLiteral("UiTick 超预算诊断告警不应触发状态消息弹窗"));

  if (!ok)
  {
    return 1;
  }
  QTextStream(stdout) << "status_message_popup_smoke: OK\n";
  return 0;
}
