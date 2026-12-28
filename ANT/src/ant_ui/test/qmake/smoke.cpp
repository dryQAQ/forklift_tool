#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QTextStream>
#include <QTimer>
#include "ant_ui/platform/process_launcher.h"

int main(int argc, char** argv)
{
  QCoreApplication app(argc, argv);
  const QString ping = QStringLiteral("C:/Windows/System32/PING.EXE");
  if (!QFileInfo::exists(ping))
  {
    QTextStream(stderr) << "ping not found\n";
    return 2;
  }

  ant_ui::launcher::ProcessLauncher launcher;
  bool started = false;
  bool startError = false;
  bool stopping = false;
  QObject::connect(&launcher, &ant_ui::launcher::ProcessLauncher::started,
                   [&started](qint64) { started = true; });
  QObject::connect(&launcher, &ant_ui::launcher::ProcessLauncher::errorOccurred,
                   [&startError, &stopping](const QString& text) {
                     QTextStream(stderr) << "process error: " << text << "\n";
                     // stop() 的 kill 会以 Crashed 结束；这不是启动失败。
                     if (!stopping)
                     {
                       startError = true;
                     }
                   });

  QElapsedTimer startTimer;
  startTimer.start();
  QString error;
  const bool submitted = launcher.start(
      ping, {QStringLiteral("-n"), QStringLiteral("30"), QStringLiteral("127.0.0.1")}, &error);
  const qint64 startMs = startTimer.elapsed();

  QEventLoop startLoop;
  QObject::connect(&launcher, &ant_ui::launcher::ProcessLauncher::started, &startLoop,
                   &QEventLoop::quit);
  QObject::connect(&launcher, &ant_ui::launcher::ProcessLauncher::errorOccurred, &startLoop,
                   &QEventLoop::quit);
  QTimer::singleShot(4000, &startLoop, &QEventLoop::quit);
  if (submitted && launcher.running())
  {
    startLoop.exec();
  }

  QElapsedTimer stopTimer;
  qint64 stopMs = -1;
  if (launcher.running())
  {
    stopping = true;
    stopTimer.start();
    launcher.stop();
    stopMs = stopTimer.elapsed();
  }

  bool finished = false;
  QEventLoop finishLoop;
  QObject::connect(&launcher, &ant_ui::launcher::ProcessLauncher::finished, &finishLoop,
                   [&finished, &finishLoop]() { finished = true; finishLoop.quit(); });
  QTimer::singleShot(7000, &finishLoop, &QEventLoop::quit);
  if (launcher.running())
  {
    finishLoop.exec();
  }
  else
  {
    finished = true;
  }

  QTextStream out(stdout);
  out << "submitted=" << submitted << " start_ms=" << startMs << " started=" << started
      << " start_error=" << startError << " stop_ms=" << stopMs << " finished=" << finished
      << "\n";
  out.flush();

  const bool ok = submitted && startMs < 500 && started && !startError && stopMs >= 0 &&
                  stopMs < 150 && finished;
  return ok ? 0 : 1;
}
