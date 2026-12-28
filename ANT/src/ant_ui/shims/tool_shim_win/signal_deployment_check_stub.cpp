/**
 * @file signal_deployment_check_stub.cpp
 * @brief Windows 下的部署检查桩：明确报告"仅 Linux 提供"
 */
#ifdef ANT_UI_DEPLOYMENT_CHECK_UNAVAILABLE

#include "forklift_nav_deploy/ui/signal_deployment_check.h"

namespace forklift_nav
{

SignalDeploymentCheck::SignalDeploymentCheck(QObject* parent,
                                             const SignalDeploymentPrograms& programs)
  : QObject(parent), programs_(programs)
{
}

SignalDeploymentCheck::~SignalDeploymentCheck() = default;

bool SignalDeploymentCheck::start(const SignalConfigDocument&, QString* error)
{
  message_ = QStringLiteral("部署检查需要 POSIX 文件时间戳与外部程序，Windows 版暂不提供。");
  if (error != nullptr)
  {
    *error = message_;
  }
  return false;
}

}  // namespace forklift_nav

#endif  // ANT_UI_DEPLOYMENT_CHECK_UNAVAILABLE
