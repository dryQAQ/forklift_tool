// ============================================================================
// Esc 紧急停止冒烟：
//   - 控制中按 Esc 发出 stopRequested("emergency") 并消费事件；
//   - 设置编辑暂停 / 驾驶键禁用时 Esc 仍然生效；
//   - 宿主 stop 后驾驶键不再产生任何点动帧。
//
// 退出码 0 = 通过；失败时把中文原因写到 stderr 并返回 1。
// ============================================================================
#include <QApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QStringList>
#include <QTextStream>
#include <QVector>

#include "ant_ui/teleop/teleop_controller.h"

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

QJsonObject messageOf(const QByteArray& body)
{
  const QJsonObject root = QJsonDocument::fromJson(body).object();
  return root.value(QStringLiteral("content")).toObject()
      .value(QStringLiteral("msg")).toObject();
}

}  // namespace

int main(int argc, char** argv)
{
  QApplication app(argc, argv);

  bool ok = true;
  QVector<QByteArray> frames;
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([&frames](const QByteArray& body, QString*) {
    frames.append(body);
    return true;
  });
  QStringList stopReasons;
  QObject::connect(&controller, &ant_ui::teleop::TeleopController::stopRequested,
                   &controller, [&stopReasons](const QString& reason) {
                     stopReasons.append(reason);
                   });

  QString error;
  ok &= expect(controller.start(&error), QStringLiteral("进入控制失败：%1").arg(error));

  QObject receiver;
  QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(&receiver, &escape);
  ok &= expect(escape.isAccepted(), QStringLiteral("Esc 事件应被控制器消费"));
  ok &= expect(stopReasons.size() == 1 &&
                   stopReasons.first() == QStringLiteral("emergency"),
               QStringLiteral("Esc 应发出 emergency 停止请求"));

  // 模拟宿主紧急路径：先 stop（补 mode=0 零帧）再断开。
  controller.stop(QStringLiteral("emergency"));
  const int afterStop = frames.size();
  ok &= expect(afterStop > 0, QStringLiteral("stop 应至少发送一帧安全零帧"));
  if (afterStop > 0)
  {
    ok &= expect(messageOf(frames.last()).value(QStringLiteral("mode")).toInt() ==
                     ant_ui::teleop::kModeDisable,
                 QStringLiteral("最后发出的应是 mode=0 零速帧"));
  }

  QKeyEvent forward(QEvent::KeyPress, Qt::Key_W, Qt::NoModifier);
  QApplication::sendEvent(&receiver, &forward);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  ok &= expect(frames.size() == afterStop,
               QStringLiteral("紧急断开后驾驶键不得再发送点动帧"));

  // 设置编辑暂停态下 Esc 仍生效。
  stopReasons.clear();
  ok &= expect(controller.start(&error), QStringLiteral("再次进入控制失败：%1").arg(error));
  controller.suspendForSettingsEdit();
  QKeyEvent escapeSuspended(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(&receiver, &escapeSuspended);
  ok &= expect(!stopReasons.isEmpty() &&
                   stopReasons.first() == QStringLiteral("emergency"),
               QStringLiteral("设置编辑暂停时 Esc 仍应紧急停止"));
  controller.stop(QStringLiteral("test"));

  if (!ok)
  {
    return 1;
  }
  QTextStream(stdout) << "teleop_emergency_smoke: OK\n";
  return 0;
}
