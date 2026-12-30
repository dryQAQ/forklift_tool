/**
 * @file main.cpp
 * @brief 主程序入口：部署工具主界面（全屏 RViz + 浮层）
 */
#include <QApplication>
#include <QCoreApplication>
#include <QFileInfo>
#include <QIcon>
#include <QStringList>

#include <unistd.h>

#include "forklift_nav_deploy/ui/deploy_main_window.h"
#include "forklift_nav_deploy/ui/vehicle_model_selector.h"
#include "forklift_nav_deploy/utils/logger.h"
#include "forklift_nav_deploy/utils/path_utils.h"
#include "forklift_nav_deploy/version.h"
#include <ros/package.h>
#include <ros/ros.h>

namespace {

void configureDesktopInputMethodEnvironment() {
    // roslaunch may start the node without exporting the desktop session's
    // runtime directory. Recover the standard per-user locations before Qt
    // creates its platform input context.
    const QString runtime = QStringLiteral("/run/user/%1").arg(static_cast<qulonglong>(getuid()));
    if (qEnvironmentVariableIsEmpty("XDG_RUNTIME_DIR") && QFileInfo(runtime).isDir())
        qputenv("XDG_RUNTIME_DIR", runtime.toUtf8());
    if (qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS") &&
        QFileInfo::exists(runtime + QStringLiteral("/bus"))) {
        qputenv("DBUS_SESSION_BUS_ADDRESS", (QStringLiteral("unix:path=") + runtime + QStringLiteral("/bus")).toUtf8());
    }

    // Keep an explicitly selected input method. When roslaunch supplies no
    // selection, use the desktop's standard IBus Qt platform plugin.
    if (qEnvironmentVariableIsEmpty("QT_IM_MODULE")) qputenv("QT_IM_MODULE", "ibus");
    if (qEnvironmentVariableIsEmpty("XMODIFIERS")) qputenv("XMODIFIERS", "@im=ibus");
    if (qEnvironmentVariableIsEmpty("LANG")) qputenv("LANG", "zh_CN.UTF-8");
}

}  // namespace

int main(int argc, char** argv) {
    ros::init(argc, argv, "forklift_nav_deploy");
    ros::NodeHandle nh;

    configureDesktopInputMethodEnvironment();
    ROS_INFO("input method environment: QT_IM_MODULE=%s XMODIFIERS=%s XDG_RUNTIME_DIR=%s DBUS_SESSION_BUS_ADDRESS=%s",
             qgetenv("QT_IM_MODULE").constData(), qgetenv("XMODIFIERS").constData(),
             qgetenv("XDG_RUNTIME_DIR").constData(), qgetenv("DBUS_SESSION_BUS_ADDRESS").constData());

    // 先读取参数再使用日志
    bool enableLogPrint = false;
    if (ros::param::has("/forklift_nav_deploy/enable_log_print")) {
        ros::param::get("/forklift_nav_deploy/enable_log_print", enableLogPrint);
    }
    forklift_nav::Logger::setEnablePrint(enableLogPrint);

    // 创建 Qt 应用
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(true);
    app.setApplicationName("forklift_nav_deploy");
    app.setApplicationVersion(QStringLiteral(FORKLIFT_NAV_DEPLOY_VERSION));
    app.setOrganizationName("forklift_nav");
    app.setStyle("Fusion");

    const QString iconPath = QString::fromStdString(
        ros::package::getPath("forklift_nav_deploy") + "/icons/ant_ranger.jpg");
    const QIcon appIcon(iconPath);
    if (appIcon.isNull()) {
        ROS_WARN("Unable to load application icon: %s", iconPath.toLocal8Bit().constData());
    } else {
        app.setWindowIcon(appIcon);
    }

    // 生产环境默认车体模型：扫描 ~/work/PARAM 下的 *.STL（只有一个时用它，多个取最新）。
    // 必须在 QSettings 首次使用前执行，使本次启动忽略上次保存的手动选择。
    forklift_nav::VehicleModelSelector::applyStartupModelDefault();

    // 读取其他参数
    std::string mapDirStr;
    bool paramFound = ros::param::get("/forklift_nav_deploy/map_dir", mapDirStr);
    if (!paramFound) {
        LOG_WARN("main: /forklift_nav_deploy/map_dir not found in ROS parameter server");
    }
    QString mapDir = forklift_nav::expandHomePath(QString::fromStdString(mapDirStr));
    LOG_INFO("main: map_dir = %s", mapDir.toStdString().c_str());

    forklift_nav::DeployMainWindow deploy(mapDir);
    deploy.showMaximized();

    QObject::connect(&app, &QCoreApplication::aboutToQuit, []() {
        if (ros::isStarted()) ros::shutdown();
    });
    int result = app.exec();

    if (ros::isStarted()) ros::shutdown();
    return result;
}
