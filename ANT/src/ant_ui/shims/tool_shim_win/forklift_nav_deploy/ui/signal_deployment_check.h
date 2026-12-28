/**
 * @file signal_deployment_check.h
 * @brief Windows 下的部署检查替身（POSIX 版用 st_mtim 与外部程序）
 *
 * 工具原版比较 `struct stat` 的 `st_mtim/st_ctim`（POSIX timespec），
 * MinGW 的 `struct stat` 没有这两个成员。这一层做成"不可用"桩：
 * 界面上的"检查部署"会明确返回原因，而不是编译不过或假装成功。
 */
#ifndef FORKLIFT_NAV_DEPLOY_SIGNAL_DEPLOYMENT_CHECK_H
#define FORKLIFT_NAV_DEPLOY_SIGNAL_DEPLOYMENT_CHECK_H

#include <QObject>
#include <QString>
#include <QStringList>

#include "forklift_nav_deploy/ui/signal_config_document.h"

namespace forklift_nav
{

struct SignalDeploymentPrograms
{
  QString business;
  QString signal;
};

class SignalDeploymentCheck : public QObject
{
  Q_OBJECT
public:
  explicit SignalDeploymentCheck(QObject* parent = nullptr,
                                 const SignalDeploymentPrograms& programs = {});
  ~SignalDeploymentCheck() override;

  bool start(const SignalConfigDocument& document, QString* error);
  bool isRunning() const { return false; }
  bool hasResult() const { return false; }
  bool isCurrent(const SignalConfigDocument&) const { return false; }
  QString resultMessage() const { return message_; }
  void cancel() {}

signals:
  void completed(bool passed, const QString& message);
  void resultInvalidated();

private:
  SignalDeploymentPrograms programs_;
  QString message_;
};

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_SIGNAL_DEPLOYMENT_CHECK_H
