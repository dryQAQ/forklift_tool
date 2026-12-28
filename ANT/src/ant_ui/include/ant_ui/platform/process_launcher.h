/**
 * @file process_launcher.h
 * @brief 以独立进程启动外部程序（默认 forklift 编辑器），并跟踪 PID 与退出码。
 */
#ifndef ANT_UI_LAUNCHER_PROCESS_LAUNCHER_H
#define ANT_UI_LAUNCHER_PROCESS_LAUNCHER_H

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

class QTimer;

namespace ant_ui
{
namespace launcher
{

struct LaunchPreset
{
  QString name;
  QString program;
  QStringList arguments;
};

/** @brief 内置启动预设，第一项为默认。 */
QList<LaunchPreset> defaultPresets();

class ProcessLauncher final : public QObject
{
  Q_OBJECT

public:
  explicit ProcessLauncher(QObject* parent = nullptr);
  ~ProcessLauncher() override;

  /**
   * @brief 提交启动；立即返回，不阻塞 GUI 等待进程启动。
   *
   * @return false 只表示已有进程或参数立即非法；返回 true 仅表示已提交，
   *         真正的启动结果通过 started / errorOccurred 异步通知。
   */
  bool start(const QString& program, const QStringList& arguments, QString* error);

  /**
   * @brief 请求停止；立即返回，不阻塞 GUI 等待进程退出。
   *
   * 先 terminate；3 s 内未退出则 kill。完成通过 finished 信号通知。
   */
  void stop();

  bool running() const;
  qint64 pid() const;
  QString lastError() const { return lastError_; }

  /** @brief 进程及其所有后代 PID（覆盖 roslaunch 包装进程）。 */
  QList<qint64> processTree() const;

signals:
  void started(qint64 pid);
  void finished(int exitCode, QProcess::ExitStatus status);
  void outputReceived(const QString& text);
  void errorOccurred(const QString& text);

private:
  void pumpOutput();

  QProcess* process_;
  /** @brief terminate 后超时 kill；GUI 线程只启动/停止它，不等待进程。 */
  QTimer* killTimer_;
  /** @brief 正在主动停止：抑制 terminate/kill 产生的“进程崩溃”误报。 */
  bool stopping_{false};
  QString lastError_;
};

}  // namespace launcher
}  // namespace ant_ui

#endif  // ANT_UI_LAUNCHER_PROCESS_LAUNCHER_H
