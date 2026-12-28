/**
 * @file app_version.h
 * @brief ANT 的版本、更新记录以及按模块显示的状态栏版本号。
 *
 * 状态栏显示的是"当前模块页"的软件版本：部署工具页 v2.3.0；标定工具 /
 * 工具1 / 工具2 尚未定版，显示「待定」。升级版本或新页面定版时只改
 * 本文件，主窗口只负责把文案放到状态栏。
 *
 * 按模块页的稳定 key（display.pages 的 key，见 ui/page_settings.h）匹配，
 * 不按页签标题：现场用 display.pages 改名后，部署工具页仍显示 v2.3.0。
 *
 * 实现放在头文件里内联（理由同 ui/app_icon.h）：主程序直接调用即可，
 * 不需要额外的 .cpp 进入 qmake / CMake 两份源文件清单，也不影响已有的
 * 测试目标。部署工具页版本与 Windows 发布包 tools/package_windows.sh 的
 * VERSION（当前 2.3.0）保持一致。
 */
#ifndef ANT_UI_UI_APP_VERSION_H
#define ANT_UI_UI_APP_VERSION_H

#include <QString>

namespace ant_ui
{
namespace ui
{

inline QString applicationVersion()
{
  return QStringLiteral("v2.3.0");
}

inline QString applicationReleaseDate()
{
  return QStringLiteral("2026-12-24");
}

// 新版本放在最前面。发版时将上一版标题保留为固定文字。
inline QString applicationChangeHistory()
{
  return QStringLiteral(
      "## %1  %2\n"
      "- 点击全局菜单栏的「版本帮助」即可查看当前版本与更新记录。\n"
      "- 批量修改站点间路径时可筛选左侧或右侧，双向路径在两侧均可选。\n"
      "- 新建区域支持避让区、工作区域和暂存区，可在「区域站点」中按子类型筛选。\n"
      "## v2.2.14  部署工具\n"
      "- 支持在「配置」中设置车辆初始位置，在「视图」中开启快速添加站点。\n"
      "- 增加顶栏保存入口，修复连续按保存快捷键时重复打开窗口的问题。\n"
      "- 编辑成对的反向曲线路径时同步更新两条曲线。\n")
      .arg(applicationVersion(), applicationReleaseDate());
}

/**
 * @brief 模块页对应的软件版本号；空字符串表示尚未定版。
 *
 * 目前只有「部署工具」页定版（v2.3.0），其余页返回空，由
 * versionLabelTextForKey() 显示成「待定」。
 *
 * @param pageKey display.pages 的稳定 key：deployment / calibration / tool1 / tool2。
 */
inline QString pageSoftwareVersionForKey(const QString& pageKey)
{
  if (pageKey == QStringLiteral("deployment"))
  {
    return applicationVersion();
  }
  return QString();
}

/** @brief 状态栏版本标签的完整文案；未定版页面显示「版本号：待定」。 */
inline QString versionLabelTextForKey(const QString& pageKey)
{
  const QString version = pageSoftwareVersionForKey(pageKey);
  return QStringLiteral("版本号：%1")
      .arg(version.isEmpty() ? QStringLiteral("待定") : version);
}

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_APP_VERSION_H
