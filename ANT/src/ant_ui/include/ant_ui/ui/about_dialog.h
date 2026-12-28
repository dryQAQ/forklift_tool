/**
 * @file about_dialog.h
 * @brief 菜单栏「版本帮助」：浅色 AntDialog 卡片的版本信息窗口。
 *
 * 信息全部来自调用方传入的 AboutInfo（默认 applicationAboutInfo()，见
 * ui/app_about.h）。本窗口不读文件、不联网；更新记录文本不会被当作 HTML 执行。
 *
 * 交互参考 MIT 许可的 version_help_widget：版本信息和更新记录由调用方以参数
 * 提供，支持 ## 标题 / 无序点 / 有序点 / 普通段落。界面按 ant_ui 的 AntDialog
 * 浅色样式重新实现，不使用参考工程的深色样式或头文件。
 */
#ifndef ANT_UI_UI_ABOUT_DIALOG_H
#define ANT_UI_UI_ABOUT_DIALOG_H

#include <QString>

#include "ant_ui/ui/ant_dialog.h"
#include "ant_ui/ui/app_about.h"

namespace ant_ui
{
namespace ui
{

/** @brief 去掉行首的 // 注释前缀（可连续多个），其余文字原样保留。 */
QString stripAboutCommentPrefix(const QString& line);

/**
 * @brief 把多行更新记录渲染为 QTextBrowser 可安全显示的 HTML。
 *
 * 所有正文都会经过 HTML 转义；支持规则见 ui/app_about.h 文件头。
 * 内容为空时返回「暂无更新记录。」的安全占位。
 */
QString renderAboutHistoryHtml(const QString& historyText);

class AboutDialog final : public AntDialog
{
  Q_OBJECT

public:
  /** @brief 使用 applicationAboutInfo() 中当前编写好的版本信息。 */
  explicit AboutDialog(QWidget* parent = nullptr);
  /** @brief 使用调用方提供的信息（供测试或特殊入口复用本窗口）。 */
  explicit AboutDialog(const AboutInfo& info, QWidget* parent = nullptr);
  ~AboutDialog() override;

  /** @brief 创建窗口时使用的信息副本。 */
  const AboutInfo& info() const { return info_; }

private:
  void buildUi();

  AboutInfo info_;
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_ABOUT_DIALOG_H
