#include "ant_ui/platform/x11_window_finder.h"

#include <QSet>

#include <algorithm>

#if defined(ANT_UI_HAVE_X11)
#include <unistd.h>
#endif

#if defined(ANT_UI_HAVE_X11)
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <cstdio>
#endif

namespace ant_ui
{
namespace launcher
{

#if defined(ANT_UI_HAVE_X11)
namespace
{

/** @brief 读取窗口的 _NET_WM_PID；不存在返回 0。 */
qint64 windowPid(Display* display, Window window, Atom pidAtom)
{
  Atom type = None;
  int format = 0;
  unsigned long count = 0;
  unsigned long after = 0;
  unsigned char* data = nullptr;
  if (XGetWindowProperty(display, window, pidAtom, 0, 1, False, XA_CARDINAL, &type, &format,
                         &count, &after, &data) == Success &&
      data != nullptr && count > 0 && format == 32)
  {
    const qint64 pid = static_cast<qint64>(*reinterpret_cast<unsigned long*>(data));
    XFree(data);
    return pid;
  }
  if (data != nullptr)
  {
    XFree(data);
  }
  return 0;
}

QString windowTitle(Display* display, Window window)
{
  // 优先 _NET_WM_NAME（UTF-8），Qt/GTK 程序通常只设置这个。
  const Atom utf8Atom = XInternAtom(display, "UTF8_STRING", True);
  const Atom netWmName = XInternAtom(display, "_NET_WM_NAME", True);
  if (utf8Atom != None && netWmName != None)
  {
    Atom type = None;
    int format = 0;
    unsigned long count = 0;
    unsigned long after = 0;
    unsigned char* data = nullptr;
    if (XGetWindowProperty(display, window, netWmName, 0, 1024, False, utf8Atom, &type, &format,
                           &count, &after, &data) == Success &&
        data != nullptr && count > 0)
    {
      const QString title = QString::fromUtf8(reinterpret_cast<char*>(data),
                                              static_cast<int>(count));
      XFree(data);
      if (!title.isEmpty())
      {
        return title;
      }
    }
    if (data != nullptr)
    {
      XFree(data);
    }
  }

  char* name = nullptr;
  if (XFetchName(display, window, &name) != 0 && name != nullptr)
  {
    const QString title = QString::fromUtf8(name);
    XFree(name);
    return title;
  }
  return QString();
}

QString windowClass(Display* display, Window window)
{
  XClassHint hint{};
  if (XGetClassHint(display, window, &hint) == 0)
  {
    return QString();
  }
  const QString result = QString::fromUtf8(hint.res_name != nullptr ? hint.res_name : "")
                         + QLatin1Char(' ')
                         + QString::fromUtf8(hint.res_class != nullptr ? hint.res_class : "");
  if (hint.res_name != nullptr)
  {
    XFree(hint.res_name);
  }
  if (hint.res_class != nullptr)
  {
    XFree(hint.res_class);
  }
  return result;
}

struct Candidate
{
  WindowInfo info;
  long area{0};
  bool classMatch{false};
  bool hasTitle{false};
};

void collectWindows(Display* display, Window root, const QSet<qint64>& pids,
                    const QStringList& classKeywords, Atom pidAtom,
                    QList<Candidate>* out)
{
  Window rootReturn = 0;
  Window parentReturn = 0;
  Window* children = nullptr;
  unsigned int childCount = 0;
  if (XQueryTree(display, root, &rootReturn, &parentReturn, &children, &childCount) == 0)
  {
    return;
  }

  for (unsigned int i = 0; i < childCount; ++i)
  {
    const Window child = children[i];
    XWindowAttributes attributes{};
    if (XGetWindowAttributes(display, child, &attributes) != 0 &&
        attributes.map_state == IsViewable && attributes.width > 200 && attributes.height > 200)
    {
      const qint64 pid = windowPid(display, child, pidAtom);
      bool classMatch = false;
      const QString klass = windowClass(display, child).toLower();
      for (const QString& keyword : classKeywords)
      {
        if (!klass.isEmpty() && klass.contains(keyword))
        {
          classMatch = true;
          break;
        }
      }

      if ((pid > 0 && pids.contains(pid)) || classMatch)
      {
        Candidate candidate;
        candidate.info.windowId = child;
        candidate.info.title = windowTitle(display, child);
        candidate.area = static_cast<long>(attributes.width) * attributes.height;
        candidate.classMatch = classMatch;
        candidate.hasTitle = !candidate.info.title.isEmpty();
        out->append(candidate);
      }
    }
    collectWindows(display, child, pids, classKeywords, pidAtom, out);
  }

  if (children != nullptr)
  {
    XFree(children);
  }
}

}  // namespace
#endif  // ANT_UI_HAVE_X11

bool x11Available()
{
#if defined(ANT_UI_HAVE_X11)
  Display* display = XOpenDisplay(nullptr);
  if (display == nullptr)
  {
    return false;
  }
  XCloseDisplay(display);
  return true;
#else
  return false;
#endif
}

#if defined(ANT_UI_HAVE_X11)
namespace
{

/**
 * @brief 外部进程随时可能退出，对已销毁窗口的操作必然产生 BadWindow。
 *
 * 装一个进程级处理器：BadWindow 在被抑制时静默丢弃，其他错误照常打印，
 * 避免 Xlib 默认处理器把噪音刷到 stderr。
 */
int g_suppressBadWindowDepth = 0;
XErrorHandler g_previousErrorHandler = nullptr;

/**
 * @brief 进程级 X 错误处理器。
 *
 * Qt 的 QXcbConnection 也会装自己的处理器并把 BadWindow 打印到 stderr。
 * 本程序内嵌外部进程的窗口，该窗口随时可能被销毁，这类 BadWindow 属于
 * 预期噪声，因此这里：
 *   - BadWindow：始终静默丢弃（无论是否处于守卫作用域内）；
 *   - 其他错误：转发给装处理器前的那个处理器（通常是 Qt 的），保留其输出。
 */
int antUiXErrorHandler(Display* display, XErrorEvent* event)
{
  if (event->error_code == BadWindow)
  {
    return 0;
  }
  if (g_previousErrorHandler != nullptr)
  {
    return g_previousErrorHandler(display, event);
  }
  char text[256] = {0};
  XGetErrorText(display, event->error_code, text, sizeof(text));
  std::fprintf(stderr, "[ant_ui][x11] %s (request=%d resource=0x%lx)\n", text,
               event->request_code, event->resourceid);
  return 0;
}

void ensureXErrorHandler()
{
  static bool installed = false;
  if (!installed)
  {
    installed = true;
    // XSetErrorHandler 返回之前的处理器；链式转发以保留 Qt 的诊断输出。
    g_previousErrorHandler = XSetErrorHandler(antUiXErrorHandler);
  }
}

class ScopedBadWindowGuard
{
public:
  ScopedBadWindowGuard() { ++g_suppressBadWindowDepth; }
  ~ScopedBadWindowGuard() { --g_suppressBadWindowDepth; }
  ScopedBadWindowGuard(const ScopedBadWindowGuard&) = delete;
  ScopedBadWindowGuard& operator=(const ScopedBadWindowGuard&) = delete;
};

/** @brief 打开一个临时 Display 并在作用域结束时关闭。 */
class ScopedDisplay
{
public:
  ScopedDisplay()
    : display_(XOpenDisplay(nullptr))
  {
    ensureXErrorHandler();
  }
  ~ScopedDisplay()
  {
    if (display_ != nullptr)
    {
      XCloseDisplay(display_);
    }
  }
  Display* get() const { return display_; }
  explicit operator bool() const { return display_ != nullptr; }

private:
  Display* display_;
};

}  // namespace
#endif  // ANT_UI_HAVE_X11


void installXErrorHandler()
{
#if defined(ANT_UI_HAVE_X11)
  ensureXErrorHandler();
#endif
}

bool windowExists(unsigned long windowId)
{
#if defined(ANT_UI_HAVE_X11)
  if (windowId == 0)
  {
    return false;
  }
  ScopedDisplay display;
  if (!display)
  {
    return false;
  }
  ScopedBadWindowGuard guard;
  XWindowAttributes attributes{};
  return XGetWindowAttributes(display.get(), static_cast<Window>(windowId), &attributes) != 0;
#else
  Q_UNUSED(windowId);
  return false;
#endif
}

bool reparentWindowInto(unsigned long windowId, unsigned long parentWindowId, int width,
                        int height)
{
#if defined(ANT_UI_HAVE_X11)
  if (windowId == 0 || parentWindowId == 0)
  {
    return false;
  }
  ScopedDisplay display;
  if (!display)
  {
    return false;
  }
  ScopedBadWindowGuard guard;

  const Window child = static_cast<Window>(windowId);
  const Window parent = static_cast<Window>(parentWindowId);

  XReparentWindow(display.get(), child, parent, 0, 0);
  XSync(display.get(), False);

  // 必须回读父窗口确认 reparent 真的生效：
  // 未映射的僵尸窗口依然「存在」，只查存活会把失败误报成成功。
  Window rootReturn = 0;
  Window parentReturn = 0;
  Window* children = nullptr;
  unsigned int childCount = 0;
  if (XQueryTree(display.get(), child, &rootReturn, &parentReturn, &children, &childCount) == 0)
  {
    return false;
  }
  if (children != nullptr)
  {
    XFree(children);
  }
  if (parentReturn != parent)
  {
    return false;
  }

  XMoveResizeWindow(display.get(), child, 0, 0, static_cast<unsigned int>(qMax(1, width)),
                    static_cast<unsigned int>(qMax(1, height)));
  XMapRaised(display.get(), child);
  XSync(display.get(), False);
  return true;
#else
  Q_UNUSED(windowId);
  Q_UNUSED(parentWindowId);
  Q_UNUSED(width);
  Q_UNUSED(height);
  return false;
#endif
}

bool releaseReparentedWindow(unsigned long windowId, int width, int height)
{
#if defined(ANT_UI_HAVE_X11)
  if (windowId == 0)
  {
    return false;
  }
  ScopedDisplay display;
  if (!display)
  {
    return false;
  }
  ScopedBadWindowGuard guard;

  const Window child = static_cast<Window>(windowId);
  XReparentWindow(display.get(), child, DefaultRootWindow(display.get()), 0, 0);
  XMoveResizeWindow(display.get(), child, 0, 0, static_cast<unsigned int>(qMax(1, width)),
                    static_cast<unsigned int>(qMax(1, height)));
  XMapRaised(display.get(), child);
  XSync(display.get(), False);
  return true;
#else
  Q_UNUSED(windowId);
  Q_UNUSED(width);
  Q_UNUSED(height);
  return false;
#endif
}

bool moveResizeWindow(unsigned long windowId, int x, int y, int width, int height)
{
#if defined(ANT_UI_HAVE_X11)
  if (windowId == 0 || width <= 0 || height <= 0)
  {
    return false;
  }
  ScopedDisplay display;
  if (!display)
  {
    return false;
  }
  ScopedBadWindowGuard guard;

  XMoveResizeWindow(display.get(), static_cast<Window>(windowId), x, y,
                    static_cast<unsigned int>(width), static_cast<unsigned int>(height));
  XSync(display.get(), False);
  return true;
#else
  Q_UNUSED(windowId);
  Q_UNUSED(x);
  Q_UNUSED(y);
  Q_UNUSED(width);
  Q_UNUSED(height);
  return false;
#endif
}

QList<WindowInfo> findWindowsForPids(const QList<qint64>& pids)
{
  QList<WindowInfo> result;
#if defined(ANT_UI_HAVE_X11)
  Display* display = XOpenDisplay(nullptr);
  if (display == nullptr)
  {
    return result;
  }

  const Atom pidAtom = XInternAtom(display, "_NET_WM_PID", True);
  QSet<qint64> pidSet;
  for (const qint64 pid : pids)
  {
    pidSet.insert(pid);
  }
  const QStringList classKeywords{QStringLiteral("forklift"), QStringLiteral("rviz")};

  QList<Candidate> candidates;
  collectWindows(display, DefaultRootWindow(display), pidSet, classKeywords, pidAtom, &candidates);

  // 大窗口优先，其次类名匹配、有标题的窗口，避免误选工具提示或弹层。
  std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
    if (a.area != b.area) return a.area > b.area;
    if (a.classMatch != b.classMatch) return a.classMatch;
    return a.hasTitle && !b.hasTitle;
  });

  for (const Candidate& candidate : candidates)
  {
    result.append(candidate.info);
  }
  XCloseDisplay(display);
#else
  Q_UNUSED(pids);
#endif
  return result;
}

#if defined(ANT_UI_HAVE_X11)
namespace
{

constexpr int kMotifHintsDecorations = 1 << 1;

struct MotifHints
{
  unsigned long flags;
  unsigned long functions;
  unsigned long decorations;
  long inputMode;
  unsigned long status;
};

/** @brief 找到窗口里真正带 _NET_WM_PID 的客户端子窗口。 */
Window descendToClient(Display* display, Window top, Atom pidAtom)
{
  Window current = top;
  for (int depth = 0; depth < 8; ++depth)
  {
    Window rootReturn = 0;
    Window parentReturn = 0;
    Window* children = nullptr;
    unsigned int childCount = 0;
    if (XQueryTree(display, current, &rootReturn, &parentReturn, &children, &childCount) == 0 ||
        childCount == 0)
    {
      if (children != nullptr)
      {
        XFree(children);
      }
      break;
    }

    Window next = 0;
    for (unsigned int i = 0; i < childCount; ++i)
    {
      if (windowPid(display, children[i], pidAtom) > 0)
      {
        next = children[i];
        break;
      }
    }
    XFree(children);
    if (next == 0)
    {
      break;
    }
    current = next;
  }
  return current;
}

}  // namespace
#endif  // ANT_UI_HAVE_X11

unsigned long resolveClientWindow(unsigned long windowId)
{
#if defined(ANT_UI_HAVE_X11)
  if (windowId == 0)
  {
    return 0;
  }
  ScopedDisplay display;
  if (!display)
  {
    return windowId;
  }
  ScopedBadWindowGuard guard;

  Display* raw = display.get();
  const Atom pidAtom = XInternAtom(raw, "_NET_WM_PID", True);
  if (pidAtom == None)
  {
    return windowId;
  }

  // frame 自己没有 _NET_WM_PID，真正的应用窗口才有；顺着子窗口找下去。
  if (windowPid(raw, static_cast<Window>(windowId), pidAtom) > 0)
  {
    return windowId;
  }
  const Window client = descendToClient(raw, static_cast<Window>(windowId), pidAtom);
  return static_cast<unsigned long>(client);
#else
  return windowId;
#endif
}

bool prepareForeignWindow(unsigned long windowId, QString* error)
{
#if defined(ANT_UI_HAVE_X11)
  if (!windowExists(windowId))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("目标窗口已不存在");
    }
    return false;
  }

  ScopedDisplay display;
  if (!display)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法连接 X 服务器");
    }
    return false;
  }
  ScopedBadWindowGuard guard;
  Display* raw = display.get();

  // 调用方负责先用 resolveClientWindow() 把 frame 解析成 client，
  // 这里不再自行下钻，避免与调用方拿到不同的窗口。
  const Window client = static_cast<Window>(windowId);

  // 1) 让窗口管理器释放该窗口，之后它不再由 WM 管理。
  XWithdrawWindow(raw, client, DefaultScreen(raw));
  XSync(raw, False);
  usleep(60 * 1000);

  // 2) 关闭窗口装饰，避免嵌入后仍显示标题栏。
  const Atom motifAtom = XInternAtom(raw, "_MOTIF_WM_HINTS", False);
  MotifHints hints{};
  hints.flags = kMotifHintsDecorations;
  hints.decorations = 0;
  XChangeProperty(raw, client, motifAtom, motifAtom, 32, PropModeReplace,
                  reinterpret_cast<unsigned char*>(&hints), 5);
  XSync(raw, False);

  // 3) 重新映射，供 Qt 的 createWindowContainer 接管（该流程已验证可用）。
  XMapWindow(raw, client);
  XSync(raw, False);
  usleep(120 * 1000);

  return windowExists(static_cast<unsigned long>(client));
#else
  Q_UNUSED(windowId);
  if (error != nullptr)
  {
    *error = QStringLiteral("当前平台不支持窗口嵌入");
  }
  return false;
#endif
}

bool queryWindowSize(unsigned long windowId, int* width, int* height)
{
#if defined(ANT_UI_HAVE_X11)
  if (windowId == 0 || width == nullptr || height == nullptr)
  {
    return false;
  }
  ScopedDisplay display;
  if (!display)
  {
    return false;
  }
  ScopedBadWindowGuard guard;
  XWindowAttributes attributes{};
  const bool ok =
      XGetWindowAttributes(display.get(), static_cast<Window>(windowId), &attributes) != 0;
  if (ok)
  {
    *width = attributes.width;
    *height = attributes.height;
  }
  return ok;
#else
  Q_UNUSED(windowId);
  Q_UNUSED(width);
  Q_UNUSED(height);
  return false;
#endif
}

void resizeForeignWindow(unsigned long windowId, int width, int height)
{
#if defined(ANT_UI_HAVE_X11)
  if (windowId == 0 || width <= 0 || height <= 0)
  {
    return;
  }
  if (!windowExists(windowId))
  {
    return;
  }
  ScopedDisplay display;
  if (!display)
  {
    return;
  }
  ScopedBadWindowGuard guard;
  XResizeWindow(display.get(), static_cast<Window>(windowId),
                static_cast<unsigned int>(width), static_cast<unsigned int>(height));
  XSync(display.get(), False);
#else
  Q_UNUSED(windowId);
  Q_UNUSED(width);
  Q_UNUSED(height);
#endif
}

void restoreForeignWindow(unsigned long windowId)
{
#if defined(ANT_UI_HAVE_X11)
  if (windowId == 0 || !windowExists(windowId))
  {
    return;
  }
  ScopedDisplay display;
  if (!display)
  {
    return;
  }
  ScopedBadWindowGuard guard;
  const Atom motifAtom = XInternAtom(display.get(), "_MOTIF_WM_HINTS", False);
  MotifHints hints{};
  hints.flags = kMotifHintsDecorations;
  hints.decorations = 1;
  XChangeProperty(display.get(), static_cast<Window>(windowId), motifAtom, motifAtom, 32,
                  PropModeReplace, reinterpret_cast<unsigned char*>(&hints), 5);
  XMapRaised(display.get(), static_cast<Window>(windowId));
  XSync(display.get(), False);
#else
  Q_UNUSED(windowId);
#endif
}

bool raiseWindow(unsigned long windowId)
{
#if defined(ANT_UI_HAVE_X11)
  Display* display = XOpenDisplay(nullptr);
  if (display == nullptr)
  {
    return false;
  }
  const Window window = static_cast<Window>(windowId);
  XMapRaised(display, window);
  XFlush(display);
  XCloseDisplay(display);
  return true;
#else
  Q_UNUSED(windowId);
  return false;
#endif
}

}  // namespace launcher
}  // namespace ant_ui
