#include "ant_ui/ui/ui_lag_monitor.h"

#include <QDebug>
#include <QTimer>

#include <algorithm>

namespace ant_ui
{
namespace ui
{
namespace
{

constexpr int kStallThresholdMs = 100;
constexpr qint64 kSleepGapMs = 2000;
constexpr int kMaxSamples = 1024;

const char*& currentOperationSlot()
{
  static thread_local const char* operation = nullptr;
  return operation;
}

bool traceEnabled()
{
  static const bool enabled = !qgetenv("ANT_UI_TRACE_UI").isEmpty();
  return enabled;
}

}  // namespace

UiLagMonitor::UiLagMonitor(QObject* parent) : QObject(parent)
{
  timer_ = new QTimer(this);
  timer_->setSingleShot(false);
  connect(timer_, &QTimer::timeout, this, &UiLagMonitor::onTick);
}

UiLagMonitor::~UiLagMonitor() = default;

void UiLagMonitor::start(int intervalMs)
{
  intervalMs_ = intervalMs > 0 ? intervalMs : 20;
  samples_.clear();
  maxLagMs_ = 0;
  stallCount_ = 0;
  timer_->start(static_cast<int>(intervalMs_));
  sinceLastTick_.restart();
}

void UiLagMonitor::stop()
{
  timer_->stop();
}

void UiLagMonitor::pause()
{
  timer_->stop();
}

void UiLagMonitor::resume()
{
  if (!timer_->isActive())
  {
    sinceLastTick_.restart();
    timer_->start(static_cast<int>(intervalMs_));
  }
}

qint64 UiLagMonitor::p99LagMs() const
{
  if (samples_.isEmpty())
  {
    return 0;
  }
  QVector<qint64> sorted = samples_;
  const int index = std::min(sorted.size() - 1,
                             static_cast<int>((sorted.size() - 1) * 0.99));
  // 只找第 99 百分位，不需要全排序：O(n) 而不是 O(n log n)。
  std::nth_element(sorted.begin(), sorted.begin() + index, sorted.end());
  return sorted.at(index);
}

void UiLagMonitor::reset()
{
  samples_.clear();
  maxLagMs_ = 0;
  stallCount_ = 0;
  sinceLastTick_.restart();
}

void UiLagMonitor::onTick()
{
  const qint64 elapsed = sinceLastTick_.restart();

  // 系统休眠、调试器暂停、窗口最小化后恢复：不是 GUI 卡顿，直接丢弃。
  if (elapsed > kSleepGapMs)
  {
    return;
  }

  const qint64 lag = std::max<qint64>(0, elapsed - intervalMs_);
  samples_.append(lag);
  if (samples_.size() > kMaxSamples)
  {
    samples_.remove(0);
  }
  maxLagMs_ = std::max(maxLagMs_, lag);

  if (lag >= kStallThresholdMs)
  {
    ++stallCount_;
    const char* operation = currentOperation();
    const QString operationText =
        operation != nullptr ? QString::fromLatin1(operation) : QStringLiteral("unknown");
    if (traceEnabled())
    {
      qWarning().noquote() << QStringLiteral("[ui] 主线程卡顿 %1 ms，操作：%2")
                                  .arg(lag)
                                  .arg(operationText);
    }
    emit stallDetected(lag, operationText);
  }
}

void UiLagMonitor::setCurrentOperation(const char* operation)
{
  currentOperationSlot() = operation;
}

const char* UiLagMonitor::currentOperation()
{
  return currentOperationSlot();
}

ScopedUiOperation::ScopedUiOperation(const char* operation)
  : previous_(UiLagMonitor::currentOperation())
{
  UiLagMonitor::setCurrentOperation(operation);
}

ScopedUiOperation::~ScopedUiOperation()
{
  UiLagMonitor::setCurrentOperation(previous_);
}

}  // namespace ui
}  // namespace ant_ui
