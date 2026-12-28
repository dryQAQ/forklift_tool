/**
 * @file app_icon.h
 * @brief 系统栏（标题栏 / 任务栏）窗体图标：取 qrc 里的品牌 logo.ico。
 *
 * 图标本体是 resources/logo.ico（由 tools/gen_app_icon.py 生成的方形多尺寸 ICO，
 * 含 16/20/24/32/40/48/64/96 的 DIB 帧与 256 的 PNG 帧），经 ant_ui.qrc 编成
 * :/logo.ico。同一个文件还被 resources/ant_ui.rc 用作 exe 的文件图标，因此
 * 资源管理器、桌面快捷方式与运行时窗口图标始终是同一张图。
 *
 * ICO 解码依赖 Qt 的 imageformats/qico.dll（Windows 部署清单里属于可选项，
 * tools/build_mingw_cross.sh 会随包收集）；插件缺失时退回同造型的 :/logo.png，
 * 避免标题栏图标变成空白。
 *
 * 实现放在头文件里内联（理由同 view/font_settings.h 的 baseFont()）：主程序
 * 直接调用即可，不需要额外的 .cpp 进入 qmake / CMake 两份源文件清单，也不影响
 * 已有的测试目标。
 */
#ifndef ANT_UI_UI_APP_ICON_H
#define ANT_UI_UI_APP_ICON_H

#include <QIcon>
#include <QPixmap>
#include <QString>

namespace ant_ui
{
namespace ui
{

/**
 * @brief 系统栏（标题栏 / 任务栏）窗体图标。
 *
 * 必须在 QApplication / QGuiApplication 构造之后调用（QIcon / QPixmap 依赖
 * 平台集成）。
 */
inline QIcon windowIcon()
{
  // QIcon 按请求尺寸取帧：标题栏/任务栏在 100%~200% 缩放下都能拿到原生像素，
  // 不必让系统把 256 缩到 16 再糊一次。
  QIcon icon(QStringLiteral(":/logo.ico"));
  if (icon.pixmap(16, 16).isNull())
  {
    // 缺 imageformats/qico.dll：退回同造型的 PNG，不让标题栏图标空白。
    icon = QIcon(QStringLiteral(":/logo.png"));
  }
  return icon;
}

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_APP_ICON_H
