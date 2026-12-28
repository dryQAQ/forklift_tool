#include "ant_ui/platform/process_launcher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QTextStream>
#include <QTimer>

namespace ant_ui
{
namespace launcher
{
namespace
{

/** @brief 读 /proc/<pid>/stat 的父进程 PID（第 4 字段）。 */
qint64 parentPid(qint64 pid)
{
  QFile file(QStringLiteral("/proc/%1/stat").arg(pid));
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
  {
    return -1;
  }
  const QString content = QString::fromUtf8(file.readAll());
  // comm 字段可能含空格，需跳过最外层括号。
  const int close = content.lastIndexOf(QLatin1Char(')'));
  if (close < 0)
  {
    return -1;
  }
  const QStringList fields = content.mid(close + 2).split(QLatin1Char(' '));
  if (fields.size() < 2)
  {
    return -1;
  }
  bool ok = false;
  const qint64 ppid = fields.at(1).toLongLong(&ok);
  return ok ? ppid : -1;
}

QList<qint64> allPids()
{
  QList<qint64> pids;
  QDir proc(QStringLiteral("/proc"));
  const QStringList entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
  for (const QString& entry : entries)
  {
    bool ok = false;
    const qint64 pid = entry.toLongLong(&ok);
    if (ok && pid > 0)
    {
      pids.append(pid);
    }
  }
  return pids;
}

}  // namespace

QList<LaunchPreset> defaultPresets()
{
  return {
    {QStringLiteral("roslaunch 编辑器"),
     QStringLiteral("roslaunch"),
     {QStringLiteral("forklift_nav_deploy"), QStringLiteral("forklift_nav_editor.launch")}},
    {QStringLiteral("rosrun 编辑器"),
     QStringLiteral("rosrun"),
     {QStringLiteral("forklift_nav_deploy"), QStringLiteral("forklift_nav_editor")}},
  };
}

ProcessLauncher::ProcessLauncher(QObject* parent)
  : QObject(parent)
  , process_(new QProcess(this))
  , killTimer_(new QTimer(this))
{
  // 停止采用 terminate → 3 s 后 kill 的异步策略：GUI 只启动计时器，
  // 不再 waitForFinished；真正退出由 finished 信号回传。
  killTimer_->setSingleShot(true);
  connect(killTimer_, &QTimer::timeout, this, [this]() {
    if (process_->state() != QProcess::NotRunning)
    {
      process_->kill();
    }
  });

  process_->setProcessChannelMode(QProcess::MergedChannels);
  connect(process_, &QProcess::started, this, [this]() {
    // QProcess::start() 是异步的：started 才代表真正启动成功。
    emit started(process_->processId());
  });
  connect(process_, &QProcess::readyReadStandardOutput, this, &ProcessLauncher::pumpOutput);
  connect(process_, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this](int exitCode, QProcess::ExitStatus status) {
            if (killTimer_ != nullptr)
            {
              killTimer_->stop();
            }
            emit finished(exitCode, status);
          });
  connect(process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    // 主动 stop() 时 terminate/kill 会报 Crashed；这不是异常，不往 UI 抛。
    if (stopping_)
    {
      return;
    }
    lastError_ = process_->errorString();
    emit errorOccurred(QStringLiteral("进程错误(%1)：%2")
                           .arg(static_cast<int>(error))
                           .arg(lastError_));
  });
}

ProcessLauncher::~ProcessLauncher()
{
  if (killTimer_ != nullptr)
  {
    killTimer_->stop();
  }
  if (process_->state() != QProcess::NotRunning)
  {
    // 先断开所有信号：waitForFinished() 会同步重发 errorOccurred，
    // 此时宿主窗口（及其控件）可能已进入析构，回调会访问悬空指针。
    disconnect(process_, nullptr, this, nullptr);
    process_->kill();
    process_->waitForFinished(2000);
  }
}

bool ProcessLauncher::start(const QString& program, const QStringList& arguments, QString* error)
{
  if (running())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("进程已在运行");
    }
    return false;
  }

  lastError_.clear();
  stopping_ = false;
  // 上一次 stop 的 kill 定时器可能还在：新进程启动前必须失效，避免误杀。
  if (killTimer_ != nullptr)
  {
    killTimer_->stop();
  }
  process_->setProgram(program);
  process_->setArguments(arguments);
  process_->start();

  // start() 只提交启动；若 Qt 已同步判定无法进入 Starting（空程序等），
  // 立即返回失败。其余启动失败通过 errorOccurred 异步上报。
  if (process_->state() == QProcess::NotRunning)
  {
    lastError_ = process_->errorString().isEmpty() ? QStringLiteral("启动失败") : process_->errorString();
    if (error != nullptr)
    {
      *error = lastError_;
    }
    return false;
  }
  return true;
}

void ProcessLauncher::stop()
{
  if (!running())
  {
    return;
  }
  stopping_ = true;
  // 先起定时器再 terminate：若 terminate 同步触发 finished，finished 处理器会停掉它；
  // 若异步，3 s 后仍存活则 kill。stopping_ 保持到下一次 start()，抑制迟到的 Crashed。
  if (killTimer_ != nullptr)
  {
    killTimer_->start(3000);
  }
  process_->terminate();
}

bool ProcessLauncher::running() const
{
  return process_->state() != QProcess::NotRunning;
}

qint64 ProcessLauncher::pid() const
{
  return process_->processId();
}

QList<qint64> ProcessLauncher::processTree() const
{
  QList<qint64> result;
  const qint64 root = pid();
  if (root <= 0)
  {
    return result;
  }

  const QList<qint64> pids = allPids();
  QHash<qint64, QList<qint64>> children;
  for (const qint64 candidate : pids)
  {
    const qint64 ppid = parentPid(candidate);
    if (ppid > 0)
    {
      children[ppid].append(candidate);
    }
  }

  QList<qint64> queue{root};
  QSet<qint64> seen{root};
  while (!queue.isEmpty())
  {
    const qint64 current = queue.takeFirst();
    result.append(current);
    for (const qint64 child : children.value(current))
    {
      if (!seen.contains(child))
      {
        seen.insert(child);
        queue.append(child);
      }
    }
  }
  return result;
}

void ProcessLauncher::pumpOutput()
{
  const QString text = QString::fromUtf8(process_->readAllStandardOutput());
  if (!text.isEmpty())
  {
    emit outputReceived(text);
  }
}

}  // namespace launcher
}  // namespace ant_ui
