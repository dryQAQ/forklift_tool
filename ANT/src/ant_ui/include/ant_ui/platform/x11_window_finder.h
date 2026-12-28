/**
 * @file x11_window_finder.h
 * @brief 在 X11 下按 PID 树查找顶层窗口。
 */
#ifndef ANT_UI_LAUNCHER_X11_WINDOW_FINDER_H
#define ANT_UI_LAUNCHER_X11_WINDOW_FINDER_H

#include <QList>
#include <QString>

namespace ant_ui
{
namespace launcher
{

struct WindowInfo
{
  unsigned long windowId{0};
  QString title;
};

/**
 * @brief 查找属于给定 PID 集合的可见顶层窗口。
 *
 * 优先使用 _NET_WM_PID；缺失时回退到 WM_CLASS 名称匹配。
 * 非 X11 平台返回空列表。
 */
QList<WindowInfo> findWindowsForPids(const QList<qint64>& pids);

/** @brief 当前是否运行在 X11 平台。 */
bool x11Available();

/**
 * @brief 安装进程级 X 错误处理器（幂等）。
 *
 * 需在 QApplication 构造之后调用：Qt 的 QXcbConnection 会先装自己的处理器，
 * 本函数保存它并链式转发非 BadWindow 的错误，同时静默内嵌窗口销毁产生的
 * BadWindow，避免终端刷屏。
 */
void installXErrorHandler();

/**
 * @brief 把 WM frame 窗口解析成真正的客户端窗口。
 *
 * 使用 reparent 型窗口管理器（Mutter / Openbox 等）时，根窗口的子窗口是
 * WM 画的 frame，真正的应用窗口嵌在 frame 内部（带 _NET_WM_PID）。
 * 嵌入时必须 reparent **client**，否则 withdraw 后 frame 失效，reparent 静默失败。
 *
 * 传入的窗口本身已是 client 时原样返回。
 */
unsigned long resolveClientWindow(unsigned long windowId);

/**
 * @brief 判断窗口是否仍存在。
 *
 * 内部抑制 X11 BadWindow，避免对已销毁窗口的探测在日志里刷屏。
 */
bool windowExists(unsigned long windowId);

/**
 * @brief 把外部窗口 reparent 到指定父窗口，并铺满其尺寸后 map。
 *
 * 与 QWindow::fromWinId + createWindowContainer 的区别：Qt 不接管该窗口，
 * 因此外部进程退出时 Qt 不会对已销毁的窗口发送 ReparentWindow 等请求。
 */
bool reparentWindowInto(unsigned long windowId, unsigned long parentWindowId, int width,
                        int height);

/** @brief 把 reparent 过的窗口交还给根窗口，恢复为带装饰的独立顶层窗口。 */
bool releaseReparentedWindow(unsigned long windowId, int width, int height);

/** @brief 同步指定窗口尺寸（内部做存活检查）。 */
bool moveResizeWindow(unsigned long windowId, int x, int y, int width, int height);

/** @brief 把窗口重新映射为独立顶层窗口。 */
bool raiseWindow(unsigned long windowId);

/**
 * @brief 嵌入前准备：从窗口管理器接管中取出窗口并去掉标题栏装饰。
 *
 * 先把窗口 withdraw，再设置 _MOTIF_WM_HINTS 关闭装饰，最后重新 map。
 * 不做这一步，嵌入后仍会带窗口管理器绘制的标题栏。
 */
bool prepareForeignWindow(unsigned long windowId, QString* error);

/** @brief 读取外部窗口当前尺寸；失败返回 false。 */
bool queryWindowSize(unsigned long windowId, int* width, int* height);

/** @brief 把已嵌入窗口调整到容器尺寸。 */
void resizeForeignWindow(unsigned long windowId, int width, int height);

/** @brief 脱离嵌入后恢复为带装饰的普通顶层窗口。 */
void restoreForeignWindow(unsigned long windowId);

}  // namespace launcher
}  // namespace ant_ui

#endif  // ANT_UI_LAUNCHER_X11_WINDOW_FINDER_H
