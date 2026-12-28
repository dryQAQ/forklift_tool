/**
 * @file app_about.h
 * @brief 全局菜单栏「版本帮助」的软件信息。
 *
 * 名称和简介在本文件维护，版本、日期和更新记录在 app_version.h 维护。
 * 窗口本身不读磁盘、不联网。所有字段都是普通 QString 参数，
 * 界面按纯文本显示（更新记录的行标记见下），不会执行 HTML。
 *
 * changeHistory 的书写规则（按 \n 拆分，每行一条）：
 *   ## v2.3.0 2026-12-24         粗体版本小标题（日期可写可不写）
 *   - 无序条目（* / + / • 也可以）  缩进圆点条目
 *   1. 有序条目                   缩进编号条目
 *   普通文字                      普通段落
 *   // 注释                       去掉行首 // 后按正文显示
 *   空行                          只用于分段，不显示
 *
 * 例：新增一个历史版本
 *   ## v2.3.0 2026-12-24
 *   - 本版本的主要内容。
 *
 *   ## v2.2.0 2026-10-01
 *   - 上一版本的主要内容。
 */
#ifndef ANT_UI_UI_APP_ABOUT_H
#define ANT_UI_UI_APP_ABOUT_H

#include "ant_ui/ui/app_version.h"

namespace ant_ui
{
namespace ui
{

/**
 * @brief 版本信息窗体显示的全部可编辑文字。
 *
 * 空字段会被优雅省略；version 为空时显示「未标注」，changeHistory 为空时显示
 * 「暂无更新记录。」。applicationName 用于窗体标题与主标题。
 */
struct AboutInfo
{
  /** @brief 软件名称，显示在顶部主标题和「版本帮助 …」窗口标题中。 */
  QString applicationName;
  /** @brief 一句话副标题，可空。 */
  QString tagline;
  /** @brief 当前版本号（例如 v2.3.0），原样显示；空则显示「未标注」。 */
  QString version;
  /** @brief 发布日期（例如 2026-12-24），可空。 */
  QString releaseDate;
  /** @brief 软件简介，可空；支持多行。 */
  QString description;
  /** @brief 编写者/维护者，可空；显示在底部左侧。 */
  QString author;
  /** @brief 版权声明，可空；显示在底部左侧。 */
  QString copyright;
  /** @brief 多行更新记录，写法见文件头注释。 */
  QString changeHistory;
};

/** @brief 提供「版本帮助」窗口的版本信息。 */
inline AboutInfo applicationAboutInfo()
{
  AboutInfo info;
  info.applicationName = QStringLiteral("ANT 叉车上位机");
  info.tagline = QStringLiteral("感知控制台 · 部署工具");
  info.version = applicationVersion();
  info.releaseDate = applicationReleaseDate();
  info.description = QStringLiteral(
      "Windows 10/11 x64 叉车上位机，集成感知控制台、地图部署与运行监控。");
  // 可选的编写者/维护者，例如：info.author = QStringLiteral("编写：你的名字");
  info.author = QString();
  info.copyright = QStringLiteral("© 2026 ANT");
  info.changeHistory = applicationChangeHistory();
  return info;
}

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_APP_ABOUT_H
