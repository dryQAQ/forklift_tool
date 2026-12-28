/**
 * @file font_settings.h
 * @brief display.json 字体设置：全局字体 + 所有控件/内容条目的统一字体
 *
 * 仅设置 QApplication 字体时，代码里显式 setFont()（如表格的 monospace）
 * 和样式表里的 font-size/font-family 会继续压过全局字体。FontSettings 在控件
 * Polish/Show/StyleChange 时：按配置覆盖字体族/字号、剥离样式表里对应的字体
 * 声明、同步文本控件默认字体，因而列表/表格/日志等内容条目也使用同一套字体。
 */
#ifndef ANT_UI_VIEW_FONT_SETTINGS_H
#define ANT_UI_VIEW_FONT_SETTINGS_H

#include <QApplication>
#include <QFont>
#include <QString>
#include <QVariant>

class QWidget;
class QEvent;

namespace ant_ui
{
namespace view
{

class FontSettings
{
public:
  /**
   * @brief 从统一配置读取 font_family / font_size 并安装全局字体。
   *
   * 两项都为空/0 时恢复系统字体和现有界面样式，不强制统一字号；重复调用
   * 以首次捕获的基础字体为底，不会把上一次配置当成新的基准。
   */
  static void install();

  /**
   * @brief 重新读取字体配置并立即应用到当前已存在的所有控件。
   *
   * 供设置窗口保存后运行时生效：调用方先把新值写入 ConfigStore 的
   * font_family / font_size，再调用本函数。未配置字体时把控件恢复到配置前
   * 的字体与样式表（继承字体的控件重新继承父控件），地图画布/标尺继续用
   * 基础字体。必须在 GUI 线程调用。
   */
  static void reload();

  /** @brief 是否启用了“全部字体统一”模式。 */
  static bool enabled();

  /** @brief 当前配置字体。 */
  static QFont configuredFont();

  /**
   * @brief 应用字体配置之前的基础字体（系统字体）。
   *
   * 地图画布/标尺等非界面文字固定使用它，保证统一配置的字体设置
   * 只影响 Qt 界面控件，不改变站点名、标尺刻度等地图文字。
   *
   * 从 QApplication 动态属性读取，头文件内联实现：地图视图被打进测试目标时
   * 不需要额外链接 font_settings.cpp。
   */
  static QFont baseFont()
  {
    const QApplication* app = qApp;
    return app != nullptr ? app->property("antUiBaseFont").value<QFont>() : QFont();
  }

  /** @brief 移除 CSS 中的 font-size / font-family 声明。 */
  static QString stripFontDeclarations(const QString& styleSheet);

  /**
   * @brief 让控件及其子树保留作者样式表中的显式字号，不受全局 font_size 覆盖。
   *
   * 用于由独立配置键控制字号的区域（例如 deployment 工具栏的 sidebar_text_size）。
   * 只跳过字号处理：配置了的 font_family 仍会应用到这些控件；取消全局字体配置时
   * 仍按原有基线恢复。font_size 为 0（未启用全局字号）时行为本来就保留原样式。
   */
  static void preserveAuthorFontSizes(QWidget* root);

  /**
   * @brief 把一个控件的字体和样式表统一为配置字体（可重复调用）。
   *
   * 首次应用时记录控件配置前的字体/样式表；未配置字体时按记录还原。
   */
  static void applyToWidget(QWidget* widget);
};

/**
 * @brief 在控件 Polish/Show/StyleChange 时把 FontSettings 应用到每个控件。
 *
 * 必须替代 QApplication 使用，否则后续弹出的对话框/菜单不会归一化。
 */
class AntApplication : public QApplication
{
public:
  AntApplication(int& argc, char** argv);
  bool notify(QObject* receiver, QEvent* event) override;
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_FONT_SETTINGS_H
