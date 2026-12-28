/**
 * @file teleop_test.cpp
 * @brief 键盘点动：解算/编码/控制器启停、固定速度、失焦清键与页面隐藏。
 *
 * 控制器用注入的 FrameSink 捕获发送内容，不依赖网络、ROS 或 GUI。
 */
#include <gtest/gtest.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMetaObject>
#include <QVector>

#include <cmath>

#include "ant_ui/teleop/teleop_controller.h"
#include "ant_ui/teleop/teleop_encoder.h"
#include "ant_ui/teleop/teleop_solver.h"
#include "ant_ui/teleop/teleop_types.h"

namespace
{

ant_ui::teleop::KeyState keysWith(bool forward, bool backward, bool left, bool right,
                                  bool liftUp = false, bool liftDown = false,
                                  bool tiltBack = false, bool tiltForward = false)
{
  ant_ui::teleop::KeyState keys;
  keys.forward = forward;
  keys.backward = backward;
  keys.left = left;
  keys.right = right;
  keys.liftUp = liftUp;
  keys.liftDown = liftDown;
  keys.tiltBack = tiltBack;
  keys.tiltForward = tiltForward;
  return keys;
}

QJsonObject parseBody(const QByteArray& body)
{
  const QJsonDocument document = QJsonDocument::fromJson(body);
  return document.isObject() ? document.object() : QJsonObject();
}

QJsonObject messageOf(const QByteArray& body)
{
  return parseBody(body).value(QStringLiteral("content")).toObject()
      .value(QStringLiteral("msg")).toObject();
}

void sendKey(QObject* receiver, QEvent::Type type, int key)
{
  QKeyEvent event(type, key, Qt::NoModifier);
  QCoreApplication::sendEvent(receiver, &event);
}

constexpr double kHalfPi = ant_ui::teleop::kSteeringAngleDegrees *
                           ant_ui::teleop::kDegreesToRadians;

}  // namespace

TEST(TeleopSolver, MapsKeysToKeyboardControlFields)
{
  ant_ui::teleop::TeleopLimits limits;
  limits.maxVx = 0.5;
  limits.liftSpeedPercent = 70;
  limits.tiltSpeedPercent = 30;

  ant_ui::teleop::TeleopCommand command =
      ant_ui::teleop::TeleopSolver::solve(keysWith(true, false, false, false), limits);
  EXPECT_DOUBLE_EQ(command.vx, 0.5);
  EXPECT_DOUBLE_EQ(command.steeringAngleRad, 0.0);
  EXPECT_EQ(command.lift, ant_ui::teleop::kLiftHold);
  EXPECT_EQ(command.tilt, ant_ui::teleop::kTiltStop);
  EXPECT_EQ(command.liftSpeedPercent, 70);
  EXPECT_EQ(command.tiltSpeedPercent, 30);

  command = ant_ui::teleop::TeleopSolver::solve(keysWith(false, true, false, false), limits);
  EXPECT_DOUBLE_EQ(command.vx, -0.5);

  command = ant_ui::teleop::TeleopSolver::solve(keysWith(false, false, true, false), limits);
  EXPECT_DOUBLE_EQ(command.vx, 0.0);
  EXPECT_NEAR(command.steeringAngleRad, kHalfPi, 1e-12);

  command = ant_ui::teleop::TeleopSolver::solve(keysWith(false, false, false, true), limits);
  EXPECT_NEAR(command.steeringAngleRad, -kHalfPi, 1e-12);

  command = ant_ui::teleop::TeleopSolver::solve(keysWith(true, false, true, false), limits);
  EXPECT_DOUBLE_EQ(command.vx, 0.5);
  EXPECT_NEAR(command.steeringAngleRad, kHalfPi, 1e-12);

  command = ant_ui::teleop::TeleopSolver::solve(keysWith(true, true, true, true), limits);
  EXPECT_DOUBLE_EQ(command.vx, 0.0);
  EXPECT_DOUBLE_EQ(command.steeringAngleRad, 0.0);

  command = ant_ui::teleop::TeleopSolver::solve(
      keysWith(false, false, false, false, true, false, true, false), limits);
  EXPECT_EQ(command.lift, ant_ui::teleop::kLiftRaise);
  EXPECT_EQ(command.tilt, ant_ui::teleop::kTiltBackward);

  command = ant_ui::teleop::TeleopSolver::solve(
      keysWith(false, false, false, false, false, true, false, true), limits);
  EXPECT_EQ(command.lift, ant_ui::teleop::kLiftLower);
  EXPECT_EQ(command.tilt, ant_ui::teleop::kTiltForward);

  command = ant_ui::teleop::TeleopSolver::solve(
      keysWith(false, false, false, false, true, true, true, true), limits);
  EXPECT_EQ(command.lift, ant_ui::teleop::kLiftHold);
  EXPECT_EQ(command.tilt, ant_ui::teleop::kTiltStop);

  ant_ui::teleop::KeyState zero = keysWith(false, false, false, false);
  zero.tiltZero = true;
  command = ant_ui::teleop::TeleopSolver::solve(zero, limits);
  EXPECT_EQ(command.tilt, ant_ui::teleop::kTiltZero);
}

TEST(TeleopEncoder, BuildsKeyboardControlMessage)
{
  ant_ui::teleop::TeleopLimits limits;
  ant_ui::teleop::TeleopCommand command;
  command.vx = 0.35;  // m/s
  command.steeringAngleRad = kHalfPi;
  command.lift = ant_ui::teleop::kLiftRaise;
  command.tilt = ant_ui::teleop::kTiltBackward;
  command.liftSpeedPercent = 70;
  command.tiltSpeedPercent = 30;

  const QJsonObject body =
      parseBody(ant_ui::teleop::TeleopEncoder::encode(command, limits,
                                                      ant_ui::teleop::kModeEnable));
  EXPECT_EQ(body.value(QStringLiteral("topic")).toString(), QStringLiteral("/twist_deploy"));
  EXPECT_EQ(body.value(QStringLiteral("op")).toString(), QStringLiteral("publish"));
  EXPECT_EQ(body.value(QStringLiteral("msg_type")).toString(),
            QStringLiteral("warehouse_msgs/KeyboardControl"));

  const QJsonObject content = body.value(QStringLiteral("content")).toObject();
  EXPECT_EQ(content.value(QStringLiteral("mode")).toString(), QStringLiteral("data"));
  EXPECT_FALSE(content.contains(QStringLiteral("header")));
  EXPECT_FALSE(content.contains(QStringLiteral("twist")));

  const QJsonObject message = content.value(QStringLiteral("msg")).toObject();
  EXPECT_EQ(message.value(QStringLiteral("header")).toObject()
                .value(QStringLiteral("frame_id")).toString(),
            QStringLiteral("base_link"));
  EXPECT_EQ(message.value(QStringLiteral("mode")).toInt(), 1);
  EXPECT_EQ(message.value(QStringLiteral("lift")).toInt(),
            ant_ui::teleop::kLiftRaise);
  EXPECT_EQ(message.value(QStringLiteral("tilt")).toInt(),
            ant_ui::teleop::kTiltBackward);
  EXPECT_EQ(message.value(QStringLiteral("lift_speed_percent")).toInt(), 70);
  EXPECT_EQ(message.value(QStringLiteral("tilt_speed_percent")).toInt(), 30);
  EXPECT_FALSE(message.contains(QStringLiteral("angle")));

  const QJsonObject twist = message.value(QStringLiteral("twist")).toObject();
  const QJsonObject linear = twist.value(QStringLiteral("linear")).toObject();
  const QJsonObject angular = twist.value(QStringLiteral("angular")).toObject();
  // 内部 0.35 m/s 发送时换算为 1.26 km/h；angular.z 是转向角 rad。
  EXPECT_DOUBLE_EQ(linear.value(QStringLiteral("x")).toDouble(), 1.26);
  EXPECT_DOUBLE_EQ(linear.value(QStringLiteral("y")).toDouble(), 0.0);
  EXPECT_DOUBLE_EQ(linear.value(QStringLiteral("z")).toDouble(), 0.0);
  EXPECT_DOUBLE_EQ(angular.value(QStringLiteral("x")).toDouble(), 0.0);
  EXPECT_DOUBLE_EQ(angular.value(QStringLiteral("y")).toDouble(), 0.0);
  EXPECT_NEAR(angular.value(QStringLiteral("z")).toDouble(), kHalfPi, 1e-12);
}

TEST(TeleopController, SendsOnlyWhileActiveAndStopsSafeFrames)
{
  QVector<QByteArray> frames;
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([&frames](const QByteArray& body, QString*) {
    frames.append(body);
    return true;
  });
  controller.setLiftSpeedPercent(70);
  controller.setTiltSpeedPercent(30);

  // 未启动：不应有任何帧。
  EXPECT_FALSE(controller.active());
  EXPECT_TRUE(frames.isEmpty());

  QString error;
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  EXPECT_TRUE(controller.active());
  ASSERT_EQ(frames.size(), 1) << "启动应立即补一帧安全零帧";
  const QJsonObject startMessage = messageOf(frames.last());
  EXPECT_EQ(startMessage.value(QStringLiteral("mode")).toInt(),
            ant_ui::teleop::kModeEnable);
  EXPECT_EQ(startMessage.value(QStringLiteral("lift")).toInt(),
            ant_ui::teleop::kLiftHold);
  EXPECT_EQ(startMessage.value(QStringLiteral("tilt")).toInt(),
            ant_ui::teleop::kTiltStop);
  EXPECT_EQ(startMessage.value(QStringLiteral("lift_speed_percent")).toInt(), 70);
  EXPECT_EQ(startMessage.value(QStringLiteral("tilt_speed_percent")).toInt(), 30);
  EXPECT_DOUBLE_EQ(startMessage.value(QStringLiteral("twist")).toObject()
                       .value(QStringLiteral("linear")).toObject()
                       .value(QStringLiteral("x")).toDouble(),
                   0.0);

  // W/A 驱动，1/3 属具；只映射到约定字段。
  QObject receiver;
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_W);
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_A);
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_1);
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_3);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);

  ASSERT_GT(frames.size(), 1);
  const QJsonObject message = messageOf(frames.last());
  const QJsonObject twist = message.value(QStringLiteral("twist")).toObject();
  // 第一帧就必须是固定设定值，不再从 0 斜坡递增：0.5 m/s → 1.8 km/h。
  EXPECT_DOUBLE_EQ(twist.value(QStringLiteral("linear")).toObject()
                       .value(QStringLiteral("x")).toDouble(),
                   ant_ui::teleop::kDefaultMaxVx * ant_ui::teleop::kKmhPerMps);
  EXPECT_NEAR(twist.value(QStringLiteral("angular")).toObject()
                  .value(QStringLiteral("z")).toDouble(),
              kHalfPi, 1e-9);
  EXPECT_DOUBLE_EQ(twist.value(QStringLiteral("linear")).toObject()
                       .value(QStringLiteral("y")).toDouble(),
                   0.0);
  EXPECT_EQ(message.value(QStringLiteral("mode")).toInt(),
            ant_ui::teleop::kModeEnable);
  EXPECT_EQ(message.value(QStringLiteral("lift")).toInt(),
            ant_ui::teleop::kLiftRaise);
  EXPECT_EQ(message.value(QStringLiteral("tilt")).toInt(),
            ant_ui::teleop::kTiltBackward);

  sendKey(&receiver, QEvent::KeyRelease, Qt::Key_W);
  sendKey(&receiver, QEvent::KeyRelease, Qt::Key_A);
  sendKey(&receiver, QEvent::KeyRelease, Qt::Key_1);
  sendKey(&receiver, QEvent::KeyRelease, Qt::Key_3);
  controller.stop(QStringLiteral("test"));
  EXPECT_FALSE(controller.active());
  ASSERT_GE(frames.size(), 2);
  const QJsonObject zeroMessage = messageOf(frames.last());
  const QJsonObject zeroTwist = zeroMessage.value(QStringLiteral("twist")).toObject();
  EXPECT_DOUBLE_EQ(zeroTwist.value(QStringLiteral("linear")).toObject()
                       .value(QStringLiteral("x")).toDouble(),
                   0.0);
  EXPECT_DOUBLE_EQ(zeroTwist.value(QStringLiteral("angular")).toObject()
                       .value(QStringLiteral("z")).toDouble(),
                   0.0);
  EXPECT_EQ(zeroMessage.value(QStringLiteral("mode")).toInt(),
            ant_ui::teleop::kModeDisable);
  EXPECT_EQ(zeroMessage.value(QStringLiteral("lift")).toInt(),
            ant_ui::teleop::kLiftHold);
  EXPECT_EQ(zeroMessage.value(QStringLiteral("tilt")).toInt(),
            ant_ui::teleop::kTiltStop);

  // 停止后不再发送。
  const int countAfterStop = frames.size();
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_EQ(frames.size(), countAfterStop);
}

TEST(TeleopController, SupportsTiltZeroKeys0And5)
{
  QVector<QByteArray> frames;
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([&frames](const QByteArray& body, QString*) {
    frames.append(body);
    return true;
  });

  QString error;
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  QObject receiver;

  // 新增的 5 键与原有 0 键都发 tilt=回零(2)，松开回固定角度(3)。
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_5);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  ASSERT_FALSE(frames.isEmpty());
  EXPECT_EQ(messageOf(frames.last()).value(QStringLiteral("tilt")).toInt(),
            ant_ui::teleop::kTiltZero);

  sendKey(&receiver, QEvent::KeyRelease, Qt::Key_5);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_EQ(messageOf(frames.last()).value(QStringLiteral("tilt")).toInt(),
            ant_ui::teleop::kTiltStop);

  sendKey(&receiver, QEvent::KeyPress, Qt::Key_0);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_EQ(messageOf(frames.last()).value(QStringLiteral("tilt")).toInt(),
            ant_ui::teleop::kTiltZero);

  // 0 和 5 同时按住时松开其中一个，仍应保持回零。
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_5);
  sendKey(&receiver, QEvent::KeyRelease, Qt::Key_0);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_EQ(messageOf(frames.last()).value(QStringLiteral("tilt")).toInt(),
            ant_ui::teleop::kTiltZero);

  sendKey(&receiver, QEvent::KeyRelease, Qt::Key_5);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_EQ(messageOf(frames.last()).value(QStringLiteral("tilt")).toInt(),
            ant_ui::teleop::kTiltStop);
  controller.stop(QStringLiteral("test"));
}

TEST(TeleopController, ApplicationDeactivateOnlyReleasesKeys)
{
  QVector<QByteArray> frames;
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([&frames](const QByteArray& body, QString*) {
    frames.append(body);
    return true;
  });
  int stopRequests = 0;
  QObject::connect(&controller, &ant_ui::teleop::TeleopController::stopRequested,
                   &controller, [&stopRequests](const QString&) { ++stopRequests; });

  QString error;
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  QObject receiver;
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_W);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  ASSERT_FALSE(frames.isEmpty());
  EXPECT_DOUBLE_EQ(messageOf(frames.last())
                       .value(QStringLiteral("twist")).toObject()
                       .value(QStringLiteral("linear")).toObject()
                       .value(QStringLiteral("x")).toDouble(),
                   ant_ui::teleop::kDefaultMaxVx * ant_ui::teleop::kKmhPerMps);

  // 应用失焦：立即清键并补 mode=1 零帧，但控制态必须保留。
  QEvent deactivate(QEvent::ApplicationDeactivate);
  QCoreApplication::sendEvent(QCoreApplication::instance(), &deactivate);
  EXPECT_TRUE(controller.active()) << "失焦不应退出控制";
  EXPECT_EQ(stopRequests, 0);
  ASSERT_FALSE(frames.isEmpty());
  const QJsonObject zeroMessage = messageOf(frames.last());
  EXPECT_EQ(zeroMessage.value(QStringLiteral("mode")).toInt(),
            ant_ui::teleop::kModeEnable);
  EXPECT_DOUBLE_EQ(zeroMessage.value(QStringLiteral("twist")).toObject()
                       .value(QStringLiteral("linear")).toObject()
                       .value(QStringLiteral("x")).toDouble(),
                   0.0);

  // 后续仍需按 20 Hz 发零帧保活；W 已不再处于按下状态。
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_TRUE(controller.active());
  EXPECT_EQ(stopRequests, 0);
  EXPECT_DOUBLE_EQ(messageOf(frames.last())
                       .value(QStringLiteral("twist")).toObject()
                       .value(QStringLiteral("linear")).toObject()
                       .value(QStringLiteral("x")).toDouble(),
                   0.0);
  controller.stop(QStringLiteral("test"));
}

TEST(TeleopController, EscapeRequestsEmergencyStop)
{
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
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  QObject receiver;
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_W);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);

  QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QCoreApplication::sendEvent(&receiver, &escape);
  EXPECT_TRUE(escape.isAccepted()) << "Esc 必须被控制器消费，不落到工具取消/橡皮擦";
  ASSERT_EQ(stopReasons.size(), 1);
  EXPECT_EQ(stopReasons.first(), QStringLiteral("emergency"));

  // 控制器只发意图，宿主收到后立即 stop；验证停发后驾驶键不再产生任何帧。
  controller.stop(QStringLiteral("emergency"));
  const int countAfterStop = frames.size();
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_W);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_EQ(frames.size(), countAfterStop) << "紧急断开后控制键不得再发送点动帧";
}

TEST(TeleopController, EscapeWorksWhileSettingsSuspendedOrDriveKeysDisabled)
{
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
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  QObject receiver;

  // 设置编辑暂停态：控制器不发送，但事件过滤器仍保留给 Esc。
  controller.suspendForSettingsEdit();
  ASSERT_TRUE(controller.settingsEditSuspended());
  QKeyEvent escapeSuspend(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QCoreApplication::sendEvent(&receiver, &escapeSuspend);
  EXPECT_TRUE(escapeSuspend.isAccepted());
  ASSERT_EQ(stopReasons.size(), 1);
  EXPECT_EQ(stopReasons.first(), QStringLiteral("emergency"));

  controller.stop(QStringLiteral("test"));
  stopReasons.clear();

  // 页面隐藏等场景会 setDriveKeysEnabled(false)：Esc 仍必须能紧急停止。
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  controller.setDriveKeysEnabled(false);
  QKeyEvent escapeDisabled(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QCoreApplication::sendEvent(&receiver, &escapeDisabled);
  EXPECT_TRUE(escapeDisabled.isAccepted());
  ASSERT_EQ(stopReasons.size(), 1);
  EXPECT_EQ(stopReasons.first(), QStringLiteral("emergency"));
  controller.stop(QStringLiteral("test"));
}

TEST(TeleopController, DisabledDriveKeysKeepControlButIgnoreWASD)
{
  QVector<QByteArray> frames;
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([&frames](const QByteArray& body, QString*) {
    frames.append(body);
    return true;
  });

  QString error;
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  QObject receiver;
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_W);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_DOUBLE_EQ(messageOf(frames.last())
                       .value(QStringLiteral("twist")).toObject()
                       .value(QStringLiteral("linear")).toObject()
                       .value(QStringLiteral("x")).toDouble(),
                   ant_ui::teleop::kDefaultMaxVx * ant_ui::teleop::kKmhPerMps);

  // 页面隐藏：暂停驾驶键，但控制态与 mode=1 零帧保活不变。
  controller.setDriveKeysEnabled(false);
  EXPECT_TRUE(controller.active());
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_DOUBLE_EQ(messageOf(frames.last())
                       .value(QStringLiteral("twist")).toObject()
                       .value(QStringLiteral("linear")).toObject()
                       .value(QStringLiteral("x")).toDouble(),
                   0.0);

  // 页面回来：重新开启键捕获，再按 W 立即按固定速度发送。
  controller.setDriveKeysEnabled(true);
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_W);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_DOUBLE_EQ(messageOf(frames.last())
                       .value(QStringLiteral("twist")).toObject()
                       .value(QStringLiteral("linear")).toObject()
                       .value(QStringLiteral("x")).toDouble(),
                   ant_ui::teleop::kDefaultMaxVx * ant_ui::teleop::kKmhPerMps);
  controller.stop(QStringLiteral("test"));
}

TEST(TeleopController, RefusesToStartWhenDisconnected)
{
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([](const QByteArray&, QString*) { return true; });
  controller.setLinkConnected(false);

  QString error;
  EXPECT_FALSE(controller.start(&error)) << "未连接不应进入控制态";
  EXPECT_FALSE(error.isEmpty());
  EXPECT_FALSE(controller.active());
}

TEST(TeleopController, StopsWhenSendFails)
{
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([](const QByteArray&, QString* error) {
    if (error != nullptr) *error = QStringLiteral("offline");
    return false;
  });

  QString error;
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  EXPECT_TRUE(controller.active());
  // 控制器只发 stopRequested；实际停止由宿主的槽调用 stop()。单测里补上这一跳。
  QObject::connect(&controller, &ant_ui::teleop::TeleopController::stopRequested,
                   &controller, [&controller](const QString& reason) {
                     controller.stop(reason);
                   });
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_FALSE(controller.active()) << "发送失败应退出控制，不等待重连自动补发";
}

TEST(TeleopController, RefusesToStartWithoutSink)
{
  ant_ui::teleop::TeleopController controller;
  QString error;
  EXPECT_FALSE(controller.start(&error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_FALSE(controller.active());
}

TEST(TeleopController, SanitizesSpeedSettings)
{
  ant_ui::teleop::TeleopController controller;

  controller.setMaxLinearSpeed(1.25);
  EXPECT_DOUBLE_EQ(controller.maxVxMps(), 1.25);

  // 负数 / NaN → 回退默认，不能让非法值进入求解器。
  controller.setMaxLinearSpeed(-1.0);
  EXPECT_DOUBLE_EQ(controller.maxVxMps(), ant_ui::teleop::kDefaultMaxVx);
  controller.setMaxLinearSpeed(std::nan(""));
  EXPECT_DOUBLE_EQ(controller.maxVxMps(), ant_ui::teleop::kDefaultMaxVx);

  // 超过客户端硬上限 → 夹取。
  controller.setMaxLinearSpeed(100.0);
  EXPECT_DOUBLE_EQ(controller.maxVxMps(), ant_ui::teleop::kHardMaxVx);

  // 0 是合法的软限速（车不动）。
  controller.setMaxLinearSpeed(0.0);
  EXPECT_DOUBLE_EQ(controller.maxVxMps(), 0.0);

  controller.setLiftSpeedPercent(-5);
  controller.setTiltSpeedPercent(150);
  // 没有 getter；通过一次发送帧核对夹取结果。
  QVector<QByteArray> frames;
  controller.setFrameSink([&frames](const QByteArray& body, QString*) {
    frames.append(body);
    return true;
  });
  QString error;
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  ASSERT_FALSE(frames.isEmpty());
  EXPECT_EQ(messageOf(frames.last()).value(QStringLiteral("lift_speed_percent")).toInt(), 0);
  EXPECT_EQ(messageOf(frames.last()).value(QStringLiteral("tilt_speed_percent")).toInt(), 100);
  controller.stop(QStringLiteral("test"));
}

TEST(TeleopController, HardMaxSpeedCapsSettings)
{
  ant_ui::teleop::TeleopController controller;

  // 默认内部硬上限 6.5 km/h（绝对上限）。
  EXPECT_DOUBLE_EQ(controller.hardMaxVxMps(), ant_ui::teleop::kHardMaxVx);

  // 配置调低硬上限后，运行速度被夹到新上限。
  controller.setHardMaxLinearSpeed(1.0);
  EXPECT_DOUBLE_EQ(controller.hardMaxVxMps(), 1.0);
  controller.setMaxLinearSpeed(2.0);
  EXPECT_DOUBLE_EQ(controller.maxVxMps(), 1.0);

  // 超过绝对上限/非法值一律回到绝对上限，配置不能把上限调高。
  controller.setHardMaxLinearSpeed(100.0);
  EXPECT_DOUBLE_EQ(controller.hardMaxVxMps(), ant_ui::teleop::kHardMaxVx);
  controller.setHardMaxLinearSpeed(-1.0);
  EXPECT_DOUBLE_EQ(controller.hardMaxVxMps(), ant_ui::teleop::kHardMaxVx);
  controller.setHardMaxLinearSpeed(std::nan(""));
  EXPECT_DOUBLE_EQ(controller.hardMaxVxMps(), ant_ui::teleop::kHardMaxVx);

  // 硬上限调低时，已设置的运行速度同步夹回；非法速度回退默认也要受硬上限约束。
  controller.setMaxLinearSpeed(1.5);
  controller.setHardMaxLinearSpeed(0.5);
  EXPECT_DOUBLE_EQ(controller.maxVxMps(), 0.5);
  controller.setHardMaxLinearSpeed(0.2);
  controller.setMaxLinearSpeed(-1.0);
  EXPECT_DOUBLE_EQ(controller.maxVxMps(), 0.2);
}

TEST(TeleopController, EmitsCommandTelemetryOnStartTickAndStop)
{
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([](const QByteArray&, QString*) { return true; });

  QVector<double> linear;
  QVector<double> steering;
  QVector<int> liftValues;
  QVector<int> tiltValues;
  QObject::connect(&controller, &ant_ui::teleop::TeleopController::commandUpdated,
                   &controller,
                   [&](double vx, double angle, std::uint8_t lift, std::uint8_t tilt) {
                     linear.append(vx);
                     steering.append(angle);
                     liftValues.append(static_cast<int>(lift));
                     tiltValues.append(static_cast<int>(tilt));
                   });

  QString error;
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  ASSERT_EQ(linear.size(), 1) << "进入控制应先显示零速";
  EXPECT_DOUBLE_EQ(linear.last(), 0.0);
  EXPECT_DOUBLE_EQ(steering.last(), 0.0);
  EXPECT_EQ(liftValues.last(), ant_ui::teleop::kLiftHold);
  EXPECT_EQ(tiltValues.last(), ant_ui::teleop::kTiltStop);

  QObject receiver;
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_W);
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_A);
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_1);
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_3);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  ASSERT_GT(linear.size(), 1) << "每个 tick 都应刷新遥测";
  // 固定速度：第一帧就是设定值，不再从 0 斜坡递增。
  EXPECT_DOUBLE_EQ(linear.last(),
                   ant_ui::teleop::kDefaultMaxVx);
  EXPECT_NEAR(steering.last(), kHalfPi, 1e-9);
  EXPECT_EQ(liftValues.last(), ant_ui::teleop::kLiftRaise);
  EXPECT_EQ(tiltValues.last(), ant_ui::teleop::kTiltBackward);

  sendKey(&receiver, QEvent::KeyRelease, Qt::Key_A);
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_D);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_NEAR(steering.last(), -kHalfPi, 1e-9);

  controller.stop(QStringLiteral("test"));
  EXPECT_DOUBLE_EQ(linear.last(), 0.0) << "退出控制应补发安全零帧遥测";
  EXPECT_DOUBLE_EQ(steering.last(), 0.0);
  EXPECT_EQ(liftValues.last(), ant_ui::teleop::kLiftHold);
  EXPECT_EQ(tiltValues.last(), ant_ui::teleop::kTiltStop);
}

TEST(TeleopController, RestartSendsDisableThenEnableWithoutLeavingControl)
{
  QVector<QByteArray> frames;
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([&frames](const QByteArray& body, QString*) {
    frames.append(body);
    return true;
  });
  controller.setMaxLinearSpeed(0.5);
  controller.setLiftSpeedPercent(70);
  controller.setTiltSpeedPercent(30);

  QString error;
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  EXPECT_TRUE(controller.active());
  ASSERT_EQ(frames.size(), 1);

  int stoppedCount = 0;
  QObject::connect(&controller, &ant_ui::teleop::TeleopController::stopped, &controller,
                   [&stoppedCount](const QString&) { ++stoppedCount; });

  // 保存设置：新速度/泵速在内部重启时生效，但不应广播退出控制。
  controller.setMaxLinearSpeed(1.25);
  controller.setLiftSpeedPercent(80);
  controller.setTiltSpeedPercent(20);
  ASSERT_TRUE(controller.restart(&error)) << error.toStdString();
  EXPECT_TRUE(controller.active());
  EXPECT_DOUBLE_EQ(controller.maxVxMps(), 1.25);
  ASSERT_EQ(frames.size(), 3) << "重启应恰好补 mode=0 与 mode=1 两帧";

  const QJsonObject disableMessage = messageOf(frames.at(1));
  EXPECT_EQ(disableMessage.value(QStringLiteral("mode")).toInt(),
            ant_ui::teleop::kModeDisable);
  EXPECT_EQ(disableMessage.value(QStringLiteral("lift")).toInt(),
            ant_ui::teleop::kLiftHold);
  EXPECT_EQ(disableMessage.value(QStringLiteral("tilt")).toInt(),
            ant_ui::teleop::kTiltStop);
  EXPECT_EQ(disableMessage.value(QStringLiteral("lift_speed_percent")).toInt(), 80);
  EXPECT_EQ(disableMessage.value(QStringLiteral("tilt_speed_percent")).toInt(), 20);

  const QJsonObject enableMessage = messageOf(frames.at(2));
  EXPECT_EQ(enableMessage.value(QStringLiteral("mode")).toInt(),
            ant_ui::teleop::kModeEnable);
  EXPECT_EQ(enableMessage.value(QStringLiteral("lift_speed_percent")).toInt(), 80);
  EXPECT_EQ(enableMessage.value(QStringLiteral("tilt_speed_percent")).toInt(), 20);

  // 重启清空按键表；重新按 W 后下一 tick 直接发送新速度（固定值，无斜坡）。
  QObject receiver;
  sendKey(&receiver, QEvent::KeyPress, Qt::Key_W);
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  ASSERT_GT(frames.size(), 3);
  const double vxKmh = messageOf(frames.last())
                           .value(QStringLiteral("twist")).toObject()
                           .value(QStringLiteral("linear")).toObject()
                           .value(QStringLiteral("x")).toDouble();
  EXPECT_DOUBLE_EQ(vxKmh, 1.25 * ant_ui::teleop::kKmhPerMps);
  EXPECT_EQ(stoppedCount, 0) << "内部重启不应广播 stopped()";

  controller.stop(QStringLiteral("test"));
}

TEST(TeleopController, RestartWithoutActiveIsRejected)
{
  QVector<QByteArray> frames;
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([&frames](const QByteArray& body, QString*) {
    frames.append(body);
    return true;
  });

  QString error;
  EXPECT_FALSE(controller.restart(&error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_FALSE(controller.active());
  EXPECT_TRUE(frames.isEmpty()) << "未进入控制时不应发送任何帧";
}

TEST(TeleopController, RestartFailsCleanlyWhenDisconnected)
{
  QVector<QByteArray> frames;
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([&frames](const QByteArray& body, QString*) {
    frames.append(body);
    return true;
  });

  QString error;
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  controller.setLinkConnected(false);
  EXPECT_FALSE(controller.restart(&error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_FALSE(controller.active()) << "重启失败应回到非控制态，由宿主退出控制";
}

TEST(TeleopController, SuspendForSettingsEditPausesSendingAndKeepsControl)
{
  QVector<QByteArray> frames;
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([&frames](const QByteArray& body, QString*) {
    frames.append(body);
    return true;
  });
  controller.setMaxLinearSpeed(0.5);
  controller.setLiftSpeedPercent(70);
  controller.setTiltSpeedPercent(30);

  QString error;
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  ASSERT_EQ(frames.size(), 1);

  int stoppedCount = 0;
  QObject::connect(&controller, &ant_ui::teleop::TeleopController::stopped, &controller,
                   [&stoppedCount](const QString&) { ++stoppedCount; });

  controller.suspendForSettingsEdit();
  EXPECT_TRUE(controller.active()) << "编辑暂停只停发送，不退出控制态";
  EXPECT_TRUE(controller.settingsEditSuspended());
  ASSERT_EQ(frames.size(), 2) << "进入编辑应补一帧 mode=0";
  EXPECT_EQ(messageOf(frames.at(1)).value(QStringLiteral("mode")).toInt(),
            ant_ui::teleop::kModeDisable);
  EXPECT_EQ(stoppedCount, 0) << "暂停发送不应广播 stopped()";

  controller.suspendForSettingsEdit();
  EXPECT_EQ(frames.size(), 2) << "重复进入编辑不应重复发零帧";
  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  EXPECT_EQ(frames.size(), 2) << "暂停期间 tick 不得补发 mode=1";

  // 保存设置：新速度/泵速在 restart 的 mode=0 → mode=1 中恢复发送。
  controller.setMaxLinearSpeed(1.25);
  controller.setLiftSpeedPercent(80);
  controller.setTiltSpeedPercent(20);
  ASSERT_TRUE(controller.restart(&error)) << error.toStdString();
  EXPECT_TRUE(controller.active());
  EXPECT_FALSE(controller.settingsEditSuspended());
  ASSERT_EQ(frames.size(), 4) << "保存重启应恰好补 mode=0 与 mode=1 两帧";
  EXPECT_EQ(messageOf(frames.at(2)).value(QStringLiteral("mode")).toInt(),
            ant_ui::teleop::kModeDisable);
  EXPECT_EQ(messageOf(frames.at(3)).value(QStringLiteral("mode")).toInt(),
            ant_ui::teleop::kModeEnable);
  EXPECT_EQ(messageOf(frames.at(3)).value(QStringLiteral("lift_speed_percent")).toInt(), 80);
  EXPECT_EQ(messageOf(frames.at(3)).value(QStringLiteral("tilt_speed_percent")).toInt(), 20);

  QMetaObject::invokeMethod(&controller, "onTick", Qt::DirectConnection);
  ASSERT_GT(frames.size(), 4);
  const double vxKmh = messageOf(frames.last())
                           .value(QStringLiteral("twist")).toObject()
                           .value(QStringLiteral("linear")).toObject()
                           .value(QStringLiteral("x")).toDouble();
  EXPECT_DOUBLE_EQ(vxKmh, 1.25 * ant_ui::teleop::kKmhPerMps);

  controller.stop(QStringLiteral("test"));
}

TEST(TeleopController, SuspendForSettingsEditWithoutActiveIsIgnored)
{
  QVector<QByteArray> frames;
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([&frames](const QByteArray& body, QString*) {
    frames.append(body);
    return true;
  });

  controller.suspendForSettingsEdit();
  EXPECT_FALSE(controller.active());
  EXPECT_FALSE(controller.settingsEditSuspended());
  EXPECT_TRUE(frames.isEmpty()) << "未进入控制时暂停设置不应发送任何帧";
}

TEST(TeleopController, StopWhileSuspendedLeavesControl)
{
  QVector<QByteArray> frames;
  ant_ui::teleop::TeleopController controller;
  controller.setFrameSink([&frames](const QByteArray& body, QString*) {
    frames.append(body);
    return true;
  });

  QString error;
  ASSERT_TRUE(controller.start(&error)) << error.toStdString();
  controller.suspendForSettingsEdit();
  ASSERT_EQ(frames.size(), 2);

  controller.stop(QStringLiteral("test"));
  EXPECT_FALSE(controller.active());
  EXPECT_FALSE(controller.settingsEditSuspended());
  ASSERT_EQ(frames.size(), 3) << "从编辑暂停态手动失去控制仍应补一帧 mode=0";
  EXPECT_EQ(messageOf(frames.at(2)).value(QStringLiteral("mode")).toInt(),
            ant_ui::teleop::kModeDisable);
}

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
