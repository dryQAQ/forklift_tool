#include "ant_ui/ui/vehicle_connection_prompt.h"

#include <QApplication>
#include <QDialog>
#include <QTimer>

#include <utility>

namespace ant_ui
{
namespace ui
{
namespace
{

/**
 * @brief 重复提示周期的硬下限。
 *
 * 需求给的是 1 s；GUI 测试要用 150 ms 级周期验证「关掉后还会再提示」，所以硬
 * 下限放到 50 ms。生产由 MainWindow 按配置传 >= 60000，不会走到这个下限。
 * 周期默认值（120000）与首次延迟默认值（800）见头文件的成员初始化。
 */
constexpr int kMinIntervalMs = 50;
/** @brief 未注入 EndpointProvider 时的默认车体端口。 */
constexpr int kDefaultPort = 9100;

QPair<QString, int> fallbackEndpoint()
{
  return qMakePair(QStringLiteral("192.168.1.100"), kDefaultPort);
}

}  // namespace

VehicleConnectionPrompt::VehicleConnectionPrompt(QWidget* hostWindow, QObject* parent)
  : QObject(parent), hostWindow_(hostWindow)
{
  timer_ = new QTimer(this);
  // 首延迟与重复间隔共用一个单发定时器：每次只需要重排"什么时候再提示一次"。
  timer_->setSingleShot(true);
  connect(timer_, &QTimer::timeout, this, &VehicleConnectionPrompt::onTimerTimeout);
}

VehicleConnectionPrompt::~VehicleConnectionPrompt()
{
  if (timer_ != nullptr)
  {
    timer_->stop();
  }
  if (dialog_ != nullptr)
  {
    dialog_->hide();
    delete dialog_.data();
  }
}

void VehicleConnectionPrompt::setIntervalMs(int ms)
{
  intervalMs_ = qMax(kMinIntervalMs, ms);
}

int VehicleConnectionPrompt::intervalMs() const
{
  return intervalMs_;
}

void VehicleConnectionPrompt::setFirstPromptDelayMs(int ms)
{
  firstPromptDelayMs_ = qMax(0, ms);
}

void VehicleConnectionPrompt::setEndpointProvider(EndpointProvider provider)
{
  endpointProvider_ = std::move(provider);
}

void VehicleConnectionPrompt::setShouldPrompt(PromptChecker checker)
{
  shouldPrompt_ = std::move(checker);
}

void VehicleConnectionPrompt::start()
{
  if (suppressUntilReconnect_)
  {
    // Esc 紧急断开后：用户故意断网，重连成功前不再自动提示。
    return;
  }
  if (offlineMode_)
  {
    // 离线模式下不再自动提示：只有连接成功再断开、或用户 showNow() 才恢复。
    return;
  }
  stopped_ = false;
  started_ = true;
  armTimer(firstPromptDelayMs_);
}

void VehicleConnectionPrompt::stop()
{
  stopped_ = true;
  started_ = false;
  stopTimer();
  if (dialog_ != nullptr && dialog_->isVisible())
  {
    // 只收窗，不 reject/accept：stop() 不产生任何对外信号。
    dialog_->hide();
  }
}

void VehicleConnectionPrompt::setConnected(bool connected)
{
  if (connected)
  {
    // 连上了：清离线/抑制标记与"已叫停"状态（下次断开要能重新提示），停表并关窗。
    offlineMode_ = false;
    suppressUntilReconnect_ = false;
    stopped_ = false;
    started_ = false;
    stopTimer();
    destroyDialog();
    return;
  }

  if (suppressUntilReconnect_ || offlineMode_ || stopped_)
  {
    // 用户已明确离线、刚执行紧急断开，或窗口正在关闭：保持静默，
    // 等下一次连接成功后再断开才恢复。
    return;
  }

  started_ = true;
  // 断开后立刻提示一次（不再等首次延迟），随后按间隔重复。
  showPrompt();
  if (started_ && !offlineMode_)
  {
    armTimer(intervalMs_);
  }
}

void VehicleConnectionPrompt::suppressUntilReconnect()
{
  suppressUntilReconnect_ = true;
  started_ = false;
  stopTimer();
  destroyDialog();
}

void VehicleConnectionPrompt::showNow()
{
  // 用户主动触发：即使处于离线模式也要显示一次；定时循环状态保持不变。
  showPrompt();
}

bool VehicleConnectionPrompt::offlineMode() const
{
  return offlineMode_;
}

bool VehicleConnectionPrompt::isPromptVisible() const
{
  return dialog_ != nullptr && dialog_->isVisible();
}

bool VehicleConnectionPrompt::canPrompt() const
{
  if (hostWindow_ == nullptr || !hostWindow_->isVisible() || hostWindow_->isMinimized())
  {
    // 主窗口还没显示/已最小化：这时弹出来只会挡在别的程序前面。
    return false;
  }
  QWidget* modal = QApplication::activeModalWidget();
  if (modal != nullptr && modal != dialog_.data())
  {
    // 别的模态窗（设置、文件浏览器等）正开着，不叠一层。
    return false;
  }
  if (shouldPrompt_ && !shouldPrompt_())
  {
    return false;
  }
  return true;
}

void VehicleConnectionPrompt::showPrompt()
{
  if (!canPrompt())
  {
    // 本轮跳过：循环还在跑就排下一轮；否则什么都不做（showNow 不重启循环）。
    if (started_)
    {
      armTimer(intervalMs_);
    }
    return;
  }

  if (dialog_ == nullptr)
  {
    dialog_ = new VehicleConnectionPromptDialog(hostWindow_);
    // 应用级模态 + show()（不用 exec()）：挡住主窗口但不阻塞事件循环。
    // Qt5 的模态是 windowModality 属性，Qt::ApplicationModal 不在 Qt::WindowType
    // 里，所以用 setWindowModality（语义等同 show() 前设置该窗口标志）。
    dialog_->setWindowModality(Qt::ApplicationModal);
    connect(dialog_.data(), &VehicleConnectionPromptDialog::connectRequested, this,
            &VehicleConnectionPrompt::onDialogConnectRequested);
    connect(dialog_.data(), &VehicleConnectionPromptDialog::offlineModeRequested, this,
            &VehicleConnectionPrompt::onDialogOfflineRequested);
    connect(dialog_.data(), &QDialog::finished, this,
            &VehicleConnectionPrompt::onDialogFinished);
  }

  if (dialog_->isVisible())
  {
    // 已经开着：只抬到最前，不覆盖用户正在改的 IP。
    dialog_->raise();
    return;
  }

  // 每次弹出前用 provider 刷新地址（设置窗口/「连接IP…」改过之后不用重建控制器）。
  const QPair<QString, int> target = endpoint();
  dialog_->setEndpoint(target.first, target.second);
  dialog_->show();
  dialog_->raise();
}

void VehicleConnectionPrompt::armTimer(int ms)
{
  if (timer_ == nullptr)
  {
    return;
  }
  timer_->start(qMax(0, ms));
}

void VehicleConnectionPrompt::stopTimer()
{
  if (timer_ != nullptr)
  {
    timer_->stop();
  }
}

void VehicleConnectionPrompt::onTimerTimeout()
{
  if (suppressUntilReconnect_)
  {
    return;
  }
  if (offlineMode_)
  {
    // 离线后静默：只有 showNow() 能再弹一次。
    return;
  }
  showPrompt();
  if (started_ && !offlineMode_)
  {
    armTimer(intervalMs_);
  }
}

void VehicleConnectionPrompt::onDialogConnectRequested(const QString& host, int port)
{
  emit connectRequested(host, port);
  // 连接结果由调用方处理（成功 → setConnected(true) 关窗；失败 → 下一轮再提示）。
  if (started_ && !offlineMode_)
  {
    armTimer(intervalMs_);
  }
}

void VehicleConnectionPrompt::onDialogOfflineRequested()
{
  offlineMode_ = true;
  started_ = false;
  stopTimer();
  if (dialog_ != nullptr)
  {
    // 弹窗自己会 accept()；这里只保证窗口收起，不再 reject() 免得重复发 finished。
    dialog_->hide();
  }
}

void VehicleConnectionPrompt::onDialogFinished()
{
  // 关掉弹窗 = 只跳过这一轮，间隔后继续；离线或循环已停时保持静默。
  if (offlineMode_ || !started_)
  {
    return;
  }
  armTimer(intervalMs_);
}

void VehicleConnectionPrompt::destroyDialog()
{
  if (dialog_ == nullptr)
  {
    return;
  }
  VehicleConnectionPromptDialog* dialog = dialog_.data();
  // 先断开弹窗到本控制器的信号：销毁动作不能再触发一次"关闭后重排"。
  dialog->disconnect(this);
  dialog->hide();
  dialog->deleteLater();
  dialog_ = nullptr;
}

QPair<QString, int> VehicleConnectionPrompt::endpoint() const
{
  if (endpointProvider_)
  {
    const QPair<QString, int> provided = endpointProvider_();
    return qMakePair(provided.first.trimmed(), provided.second);
  }
  return fallbackEndpoint();
}

}  // namespace ui
}  // namespace ant_ui
