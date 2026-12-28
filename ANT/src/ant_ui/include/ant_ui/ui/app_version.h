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
      "## 2.2.14-v1.2 2026.12.24\n"
      "- 编辑器顶部新增“版本帮助”按钮，点击查看本文件中的改动历史。\n"
      "- 边类型新增“航向自适应行驶”（turn_angle_forward_reverse）。\n"
      "- 路径修改界面加入方向筛选下拉框，可选左/右方向，以所选路径为准，双向路径会两个方向都记入。\n"
      "- 地图恢复网格底色使用，恢复原点云导入，暂不引入10-40cm显示保留操作\n"
      " ## 2.2.14-v1.1 2026.12.23\n"
      "- 12.23-批量添加属性导致闪退问题解决\n"
      "- 12.22-区域站点：类型：node_group/polygon、区域站点的搜索框、区域类型：通用区域新增：DEADLOCK_AVOID避让区、工作区新增：WORKSPACE工作区域、STAGING暂存区\n"
      "- 12.18-地图底色白色，点云取距地面10-40cm高度\n"
      "- 12.15-边类型添加：仅左-右转，更新图标，可使用colcon编译\n"
      "- 12.4-install安装后即使删除源码也可以图标快捷方式启动\n"
      "- 11.19-避障设置的前后输入框放在左右下方\n"
      "- 11.18-添加保存按钮、修复保存弹窗重复、添加快捷键加站点\n"
      "- 11.16-添加按钮：手动初始化车辆位置坐标\n"
      "- 11.12-根据车体参数适配对应模型文件\n"
      "- 11.11-动作属性与前置典属性并存、运行时关机会保存为空白文件、对于两条方向不同的路径，编辑为曲线路径时，只会调整一条路径、隐藏移动时起始点的黄标提示\n"
      "- 11.10-感知模板路径修改\n"
      "- 11.9-修改适配：业务约束配置字段（safe相关）、修改文件默认路径\n"
      "- 11.5-渲染车体模型、调整位姿\n"
      " ## 2.2.13 2026.10.30\n"
      "- 10.30-更新节点方向选择、避障显示默认关闭-交付版（v2.2.13）、将感知设置名称输入改为下拉框选择\n"
      "- 10.29-避障虚线编辑或选择时显现、适配新协议字段toNodeID、增加属性中的目标节点方向选择\n"
      "- 10.28-配置文件字段修改、软件做适配、小车base_link大小调整、修复显示问题：曲线段箭杆依然是直线\n"
      "- 10.27-添加功能：ctrl+左键=选中多个点、修复bug：修改路径属性方向时，存在其他同节点多路径而导致无法应用到其他路径\n"
      "- 10.23-ui显示调整、框选点整体旋转、修复bug:上下移按钮导致崩溃、框选点整体旋转、UI恢复原版\n"
      ).arg(applicationVersion(), applicationReleaseDate());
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
