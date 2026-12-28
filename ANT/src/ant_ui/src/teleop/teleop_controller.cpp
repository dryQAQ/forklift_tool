#include "ant_ui/teleop/teleop_controller.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QWidget>

#include <algorithm>
#include <cmath>

#include "ant_ui/teleop/teleop_encoder.h"
#include "ant_ui/teleop/teleop_solver.h"

namespace ant_ui
{
namespace teleop
{

TeleopController::TeleopController(QObject* parent)
  : QObject(parent)
{
  timer_.setTimerType(Qt::PreciseTimer);
  timer_.setInterval(std::max(10, 1000 / std::max(1, limits_.rateHz)));
  connect(&timer_, &QTimer::timeout, this, &TeleopController::onTick);
}

TeleopController::~TeleopController()
{
  timer_.stop();
  removeApplicationFilter();
  if (active_)
  {
    active_ = false;
    QString ignored;
    sendBody(TeleopEncoder::encode(TeleopCommand(), limits_, kModeDisable), &ignored);
  }
}

void TeleopController::setOwnerWindow(QWidget* window)
{
  ownerWindow_ = window;
}

void TeleopController::setFrameSink(FrameSink sink)
{
  frameSink_ = std::move(sink);
}

void TeleopController::setHardMaxLinearSpeed(double hardMaxVxMps)
{
  // 配置只能把内部硬上限调低：非法值/超过绝对上限一律夹到 kHardMaxVx。
  const double sanitized =
      std::isfinite(hardMaxVxMps) && hardMaxVxMps > 0.0
          ? std::min(hardMaxVxMps, kHardMaxVx)
          : kHardMaxVx;
  limits_.hardMaxVx = sanitized;
  if (limits_.maxVx > limits_.hardMaxVx)
  {
    limits_.maxVx = limits_.hardMaxVx;
  }
}

void TeleopController::setMaxLinearSpeed(double maxVxMps)
{
  // 0 是合法的软限速（车不动）；负数/NaN/Inf 视为非法，回退默认；
  // 超过运行期硬上限一律夹取（配置 hard_max_linear_speed_kmh 可调低该上限）。
  limits_.maxVx = std::isfinite(maxVxMps) && maxVxMps >= 0.0
                      ? std::min(maxVxMps, limits_.hardMaxVx)
                      : std::min(kDefaultMaxVx, limits_.hardMaxVx);
}

void TeleopController::setLiftSpeedPercent(int percent)
{
  limits_.liftSpeedPercent = static_cast<std::uint8_t>(std::clamp(percent, 0, 100));
}

void TeleopController::setTiltSpeedPercent(int percent)
{
  limits_.tiltSpeedPercent = static_cast<std::uint8_t>(std::clamp(percent, 0, 100));
}

void TeleopController::releaseDriveKeys()
{
  if (!active_ || keys_.empty())
  {
    return;
  }
  clearKeys();
  emit commandUpdated(0.0, 0.0, kLiftHold, kTiltStop);
  // 只补一帧 mode=1 零帧；20 Hz 零帧由 onTick 继续发送，控制态不变。
  sendZeroNow(kModeEnable);
}

void TeleopController::setDriveKeysEnabled(bool enabled)
{
  if (driveKeysEnabled_ == enabled)
  {
    return;
  }
  driveKeysEnabled_ = enabled;
  if (!enabled)
  {
    releaseDriveKeys();
  }
}

void TeleopController::suspendForSettingsEdit()
{
  if (!active_ || settingsEditSuspended_)
  {
    return;
  }
  settingsEditSuspended_ = true;
  // 暂停发送：停定时器；事件过滤器保留，但 eventFilter 在暂停态只处理 Esc
  // 紧急断开，驾驶键全部放行（不发送也不吞键）。
  timer_.stop();
  clearKeys();
  // 等同失去控制：立即补一帧 mode=0 零速；此后编辑期间不再发送。
  sendZeroNow(kModeDisable);
  emit commandUpdated(0.0, 0.0, kLiftHold, kTiltStop);
}

bool TeleopController::start(QString* error)
{
  if (active_)
  {
    // 已处于控制态但正为设置编辑暂停发送：走恢复路径，避免返回成功却仍不发送。
    if (settingsEditSuspended_)
    {
      return restart(error);
    }
    return true;
  }
  if (!frameSink_)
  {
    if (error != nullptr) *error = QStringLiteral("点动发送未配置");
    return false;
  }
  if (!linkConnected_)
  {
    if (error != nullptr) *error = QStringLiteral("未连接车体");
    return false;
  }

  clearKeys();
  active_ = true;
  settingsEditSuspended_ = false;
  installApplicationFilter();
  elapsed_.start();
  timer_.start();
  sendZeroNow(kModeEnable);
  emit commandUpdated(0.0, 0.0, kLiftHold, kTiltStop);
  emit started();
  return true;
}

void TeleopController::stop(const QString& reason)
{
  if (!active_)
  {
    return;
  }
  active_ = false;
  settingsEditSuspended_ = false;
  timer_.stop();
  removeApplicationFilter();
  clearKeys();
  // 失去控制的唯一例外汇总：立即补一帧安全零帧（mode=0），然后不再发送任何帧。
  sendZeroNow(kModeDisable);
  emit commandUpdated(0.0, 0.0, kLiftHold, kTiltStop);
  emit stopped(reason);
}

bool TeleopController::restart(QString* error)
{
  const auto fail = [error](const QString& text) {
    if (error != nullptr) *error = text;
    return false;
  };

  if (!active_)
  {
    return fail(QStringLiteral("未在控制中"));
  }
  if (!frameSink_)
  {
    stop(QStringLiteral("save-reapply-failed"));
    return fail(QStringLiteral("点动发送未配置"));
  }
  if (!linkConnected_)
  {
    stop(QStringLiteral("link-lost"));
    return fail(QStringLiteral("未连接车体"));
  }

  // 内部“失去控制”：停定时器/事件过滤，清空按键后补一帧 mode=0。
  // 这里不发出 stopped()，宿主界面继续显示「控制中」，避免保存设置时页签闪退。
  timer_.stop();
  removeApplicationFilter();
  clearKeys();
  sendZeroNow(kModeDisable);

  // 内部“再控制车辆”：恢复定时器/事件过滤，再补一帧 mode=1；下一 tick 起带新设置。
  elapsed_.start();
  installApplicationFilter();
  timer_.start();

  QString sendError;
  if (!sendZeroNow(kModeEnable, &sendError))
  {
    // 重新取得控制失败：回到非控制态，由宿主按正常停止路径更新界面。
    active_ = false;
    settingsEditSuspended_ = false;
    timer_.stop();
    removeApplicationFilter();
    emit commandUpdated(0.0, 0.0, kLiftHold, kTiltStop);
    emit stopped(QStringLiteral("save-reapply-failed"));
    return fail(sendError.isEmpty() ? QStringLiteral("重新进入控制失败") : sendError);
  }
  settingsEditSuspended_ = false;
  emit commandUpdated(0.0, 0.0, kLiftHold, kTiltStop);
  return true;
}

void TeleopController::setLinkConnected(bool connected)
{
  const bool wasConnected = linkConnected_;
  linkConnected_ = connected;
  if (active_ && wasConnected && !connected)
  {
    requestStop(QStringLiteral("link-lost"));
  }
}

void TeleopController::onTick()
{
  if (!active_ || settingsEditSuspended_)
  {
    return;
  }
  if (!linkConnected_)
  {
    requestStop(QStringLiteral("link-lost"));
    return;
  }
  // 焦点在输入框/模态框、窗口不在前台、页面隐藏时只是暂时收不到驾驶键：
  // 清空已按下的键并继续发 mode=1 零帧，控制态保持不变，避免自动退出。
  if (keyCaptureBlocked())
  {
    releaseDriveKeys();
  }
  const qint64 elapsedMs = elapsed_.restart();
  if (elapsedMs > 500)
  {
    // 休眠/卡顿恢复后不带着旧按键继续动，但也不因此退出控制。
    releaseDriveKeys();
  }

  // 线速度直接用求解器的固定值（W/S = ±limits_.maxVx），不再做斜坡递增；
  // 编码时由 TeleopEncoder 把内部 m/s 换算成 km/h。
  const TeleopCommand command = TeleopSolver::solve(keys_, limits_);
  emit commandUpdated(command.vx, command.steeringAngleRad, command.lift, command.tilt);
  QString error;
  if (!sendBody(TeleopEncoder::encode(command, limits_, kModeEnable), &error))
  {
    // 发送失败说明链路/发送不可用，立即退出；不缓存按键，也不在重连后自动补发。
    requestStop(QStringLiteral("send-failed"));
  }
}

bool TeleopController::sendBody(const QByteArray& body, QString* error)
{
  if (!frameSink_)
  {
    if (error != nullptr) *error = QStringLiteral("点动发送未配置");
    return false;
  }
  return frameSink_(body, error);
}

bool TeleopController::sendZeroNow(std::uint8_t mode, QString* error)
{
  TeleopCommand zero;
  zero.liftSpeedPercent = limits_.liftSpeedPercent;
  zero.tiltSpeedPercent = limits_.tiltSpeedPercent;
  QString sendError;
  if (!sendBody(TeleopEncoder::encode(zero, limits_, mode), &sendError))
  {
    if (error != nullptr) *error = sendError;
    if (!sendError.isEmpty())
    {
      emit statusMessage(QStringLiteral("安全零帧发送失败：%1").arg(sendError));
    }
    return false;
  }
  return true;
}

bool TeleopController::keyCaptureBlocked() const
{
  if (!active_)
  {
    return false;
  }
  if (settingsEditSuspended_ || !driveKeysEnabled_)
  {
    return true;
  }
  auto* app = qobject_cast<QApplication*>(QCoreApplication::instance());
  if (app == nullptr)
  {
    return false;
  }
  if (QApplication::activeModalWidget() != nullptr)
  {
    return true;
  }
  if (ownerWindow_ != nullptr)
  {
    QWidget* active = QApplication::activeWindow();
    if (active != nullptr && active != ownerWindow_ && !ownerWindow_->isAncestorOf(active))
    {
      return true;
    }
  }
  return isTextInput(QApplication::focusWidget());
}

bool TeleopController::isDriveKey(int key)
{
  return key == Qt::Key_W || key == Qt::Key_A || key == Qt::Key_S || key == Qt::Key_D ||
         key == Qt::Key_0 || key == Qt::Key_1 || key == Qt::Key_2 || key == Qt::Key_3 ||
         key == Qt::Key_4 || key == Qt::Key_5;
}

bool TeleopController::isTextInput(const QWidget* widget)
{
  if (widget == nullptr)
  {
    return false;
  }
  if (qobject_cast<const QLineEdit*>(widget) != nullptr ||
      qobject_cast<const QTextEdit*>(widget) != nullptr ||
      qobject_cast<const QPlainTextEdit*>(widget) != nullptr ||
      qobject_cast<const QAbstractSpinBox*>(widget) != nullptr)
  {
    return true;
  }
  const auto* combo = qobject_cast<const QComboBox*>(widget);
  return combo != nullptr && combo->isEditable();
}

void TeleopController::clearKeys()
{
  keys_.clear();
  tiltZeroKey0_ = false;
  tiltZeroKey5_ = false;
}

void TeleopController::setKeyState(int key, bool pressed)
{
  switch (key)
  {
    case Qt::Key_W: keys_.forward = pressed; break;
    case Qt::Key_S: keys_.backward = pressed; break;
    case Qt::Key_A: keys_.left = pressed; break;
    case Qt::Key_D: keys_.right = pressed; break;
    case Qt::Key_1: keys_.liftUp = pressed; break;
    case Qt::Key_2: keys_.liftDown = pressed; break;
    case Qt::Key_3: keys_.tiltBack = pressed; break;
    case Qt::Key_4: keys_.tiltForward = pressed; break;
    // 0 和 5 都触发门架回零；分开记录，松一个不会把另一个仍按住的回零取消。
    case Qt::Key_0:
      tiltZeroKey0_ = pressed;
      keys_.tiltZero = tiltZeroKey0_ || tiltZeroKey5_;
      break;
    case Qt::Key_5:
      tiltZeroKey5_ = pressed;
      keys_.tiltZero = tiltZeroKey0_ || tiltZeroKey5_;
      break;
    default: break;
  }
}

void TeleopController::installApplicationFilter()
{
  if (appFilterInstalled_)
  {
    return;
  }
  if (auto* app = QCoreApplication::instance())
  {
    app->installEventFilter(this);
    appFilterInstalled_ = true;
  }
}

void TeleopController::removeApplicationFilter()
{
  if (!appFilterInstalled_)
  {
    return;
  }
  if (auto* app = QCoreApplication::instance())
  {
    app->removeEventFilter(this);
  }
  appFilterInstalled_ = false;
}

void TeleopController::requestStop(const QString& reason)
{
  if (!active_)
  {
    return;
  }
  emit stopRequested(reason);
}

bool TeleopController::eventFilter(QObject* watched, QEvent* event)
{
  if (!active_)
  {
    return QObject::eventFilter(watched, event);
  }

  if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress ||
      event->type() == QEvent::KeyRelease)
  {
    auto* keyEvent = static_cast<QKeyEvent*>(event);
    // Esc 紧急断开：最高优先级，先于文本输入/模态框/工具取消与橡皮擦 Esc。
    // 只消费事件，真正的「停点动 → 补零速帧 → 断开」由 MainWindow 立即执行。
    if (keyEvent->key() == Qt::Key_Escape)
    {
      keyEvent->accept();
      if (event->type() != QEvent::KeyRelease && !keyEvent->isAutoRepeat())
      {
        requestStop(QStringLiteral("emergency"));
      }
      return true;
    }
    // 设置编辑暂停：过滤器只为 Esc 保留，驾驶键全部放行给界面。
    if (settingsEditSuspended_)
    {
      return QObject::eventFilter(watched, event);
    }
    if (!isDriveKey(keyEvent->key()) || keyCaptureBlocked())
    {
      return QObject::eventFilter(watched, event);
    }
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease)
    {
      if (!keyEvent->isAutoRepeat())
      {
        setKeyState(keyEvent->key(), event->type() == QEvent::KeyPress);
      }
    }
    keyEvent->accept();
    return true;
  }

  if (settingsEditSuspended_)
  {
    return QObject::eventFilter(watched, event);
  }

  // 失焦/窗口切换不再退出控制：先清掉可能仍按住的键并补一帧零，
  // 回到本窗口后重新按键即可继续；只有手动「失去控制」才改变控制态。
  if (event->type() == QEvent::ApplicationDeactivate)
  {
    releaseDriveKeys();
    return false;
  }
  if (event->type() == QEvent::WindowDeactivate && watched == ownerWindow_)
  {
    releaseDriveKeys();
    return false;
  }
  // 输入框（速度/泵速编辑）拿到焦点时先松开所有驾驶键，随后这些键作为文本
  // 输入交给输入框；不会触发「焦点被占用 → 退出控制」。
  if (event->type() == QEvent::FocusIn &&
      isTextInput(qobject_cast<QWidget*>(watched)))
  {
    releaseDriveKeys();
    return false;
  }
  return QObject::eventFilter(watched, event);
}

}  // namespace teleop
}  // namespace ant_ui
