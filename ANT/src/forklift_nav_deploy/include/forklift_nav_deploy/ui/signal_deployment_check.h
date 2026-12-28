#ifndef FORKLIFT_NAV_DEPLOY_SIGNAL_DEPLOYMENT_CHECK_H
#define FORKLIFT_NAV_DEPLOY_SIGNAL_DEPLOYMENT_CHECK_H

#include "forklift_nav_deploy/ui/signal_config_document.h"
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QHash>
#include <memory>

class QTemporaryDir;

namespace forklift_nav {

struct SignalDeploymentPrograms {
  QString business;
  QString signal;
};

class SignalDeploymentCheck : public QObject {
  Q_OBJECT
public:
  explicit SignalDeploymentCheck(QObject* parent = nullptr, const SignalDeploymentPrograms& programs = {});
  ~SignalDeploymentCheck() override;
  bool start(const SignalConfigDocument& document, QString* error);
  bool isRunning() const { return running_; }
  bool hasResult() const { return hasResult_; }
  bool isCurrent(const SignalConfigDocument& document) const;
  QString resultMessage() const { return message_; }
  void cancel();

signals:
  void completed(bool passed, const QString& message);
  void resultInvalidated();

private:
  QStringList programs() const;
  void runNext();
  void finish(bool passed, const QString& message);
  bool filesCurrent() const;
  QProcess process_;
  QTimer timeout_, watch_;
  SignalDeploymentPrograms overrides_;
  std::unique_ptr<QTemporaryDir> snapshot_;
  YAML::Node signal_, constraints_;
  QString outputPath_, constraintsPath_, message_;
  QStringList programs_, reports_;
  QHash<QString, QByteArray> revisions_;
  int next_ = 0;
  bool running_ = false, hasResult_ = false, timedOut_ = false, cancelled_ = false;
};

}  // namespace forklift_nav

#endif
