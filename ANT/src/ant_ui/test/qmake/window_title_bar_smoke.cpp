// ============================================================================
// 自绘标题栏冒烟：不依赖 GTest / CMake / 显示器。
//
// 用法：
//   qmake window_title_bar_smoke.pro CONFIG+=release && mingw32-make
//   set QT_QPA_PLATFORM=offscreen && release\window_title_bar_smoke.exe
//
// 覆盖：自绘标题栏的图标/标题显示、最小化/最大化/还原/关闭按钮、窗口状态切换
// 时的按钮显隐、双击最大/还原、标题变化刷新、主题颜色注入。
// ============================================================================
#include "ant_ui/ui/app_theme.h"
#include "ant_ui/ui/window_title_bar.h"

#include <QAbstractButton>
#include <QApplication>
#include <QByteArray>
#include <QColor>
#include <QIcon>
#include <QLabel>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPixmap>

#include <cstdio>

namespace
{

int gFailures = 0;

void expect(bool ok, const QString& what)
{
  if (!ok)
  {
    ++gFailures;
    std::printf("FAIL %s\n", what.toUtf8().constData());
  }
}

void expectEq(const QString& actual, const QString& expected, const QString& what)
{
  expect(actual == expected,
         QStringLiteral("%1（实际：%2，期望：%3）").arg(what, actual, expected));
}

void pump()
{
  QCoreApplication::processEvents();
}

}  // namespace

int main(int argc, char** argv)
{
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  QApplication app(argc, argv);
  QApplication::setApplicationDisplayName(QStringLiteral("ANT"));

  QMainWindow window;
  window.setWindowFlags(window.windowFlags() | Qt::FramelessWindowHint);
  window.setWindowTitle(QStringLiteral("部署工具 v2.3.0"));
  QPixmap iconPixmap(32, 32);
  iconPixmap.fill(QColor(QStringLiteral("#17a673")));
  window.setWindowIcon(QIcon(iconPixmap));
  window.resize(900, 640);

  auto* bar = new ant_ui::ui::WindowTitleBar(&window);
  window.setMenuWidget(bar);

  ant_ui::ui::RegionPalette palette;
  palette.background = QColor(QStringLiteral("#101418"));
  palette.foreground = QColor(QStringLiteral("#e6edf3"));
  palette.hover = QColor(QStringLiteral("#26323c"));
  palette.pressed = QColor(QStringLiteral("#1a252d"));
  palette.border = QColor(QStringLiteral("#3a4752"));
  bar->applyTheme(palette);

  window.show();
  pump();

  auto* iconLabel = bar->findChild<QLabel*>(QStringLiteral("titleBarIconLabel"));
  auto* titleLabel = bar->findChild<QLabel*>(QStringLiteral("titleBarTitleLabel"));
  auto* minButton = bar->findChild<QAbstractButton*>(QStringLiteral("titleBarMinButton"));
  auto* maxButton = bar->findChild<QAbstractButton*>(QStringLiteral("titleBarMaxButton"));
  auto* restoreButton =
      bar->findChild<QAbstractButton*>(QStringLiteral("titleBarRestoreButton"));
  auto* closeButton = bar->findChild<QAbstractButton*>(QStringLiteral("titleBarCloseButton"));

  expect(iconLabel != nullptr && titleLabel != nullptr, QStringLiteral("标题栏缺少图标/标题控件"));
  expect(minButton != nullptr && maxButton != nullptr && restoreButton != nullptr &&
             closeButton != nullptr,
         QStringLiteral("标题栏缺少窗口控制按钮"));
  if (iconLabel == nullptr || titleLabel == nullptr || minButton == nullptr ||
      maxButton == nullptr || restoreButton == nullptr || closeButton == nullptr)
  {
    return 1;
  }

  expectEq(titleLabel->text(), QStringLiteral("部署工具 v2.3.0"),
           QStringLiteral("标题栏未显示窗口标题"));
  expect(iconLabel->pixmap() != nullptr && !iconLabel->pixmap()->isNull(),
         QStringLiteral("标题栏未显示窗口图标"));
  expect(titleLabel->styleSheet().contains(QStringLiteral("#e6edf3")),
         QStringLiteral("标题栏文字未应用主题前景色"));
  expect(bar->height() == 40, QStringLiteral("标题栏高度应为 40"));

  int minCount = 0;
  int maxCount = 0;
  int restoreCount = 0;
  int closeCount = 0;
  QObject::connect(bar, &ant_ui::ui::WindowTitleBar::minimizeRequested, &window,
                   [&minCount]() { ++minCount; });
  QObject::connect(bar, &ant_ui::ui::WindowTitleBar::maximizeRequested, &window,
                   [&maxCount]() { ++maxCount; });
  QObject::connect(bar, &ant_ui::ui::WindowTitleBar::restoreRequested, &window,
                   [&restoreCount]() { ++restoreCount; });
  QObject::connect(bar, &ant_ui::ui::WindowTitleBar::closeRequested, &window,
                   [&closeCount]() { ++closeCount; });

  minButton->click();
  maxButton->click();
  restoreButton->click();
  closeButton->click();
  expect(minCount == 1 && maxCount == 1 && restoreCount == 1 && closeCount == 1,
         QStringLiteral("标题栏按钮未发出对应窗口操作信号"));

  expect(!restoreButton->isVisible() && maxButton->isVisible(),
         QStringLiteral("初始应为最大化图标"));
  window.showMaximized();
  pump();
  expect(!maxButton->isVisible() && restoreButton->isVisible(),
         QStringLiteral("最大化后应切换为还原图标"));
  window.showNormal();
  pump();
  expect(maxButton->isVisible() && !restoreButton->isVisible(),
         QStringLiteral("还原后应切回最大化图标"));

  const QPointF center(bar->width() / 2.0, bar->height() / 2.0);
  QMouseEvent dbl(QEvent::MouseButtonDblClick, center, Qt::LeftButton, Qt::LeftButton,
                  Qt::NoModifier);
  QCoreApplication::sendEvent(bar, &dbl);
  pump();
  expect(maxCount == 2, QStringLiteral("双击标题栏应请求最大化"));

  window.setWindowTitle(QStringLiteral("新标题"));
  pump();
  expectEq(titleLabel->text(), QStringLiteral("新标题"),
           QStringLiteral("窗口标题变化未同步到标题栏"));

  palette.foreground = QColor(QStringLiteral("#ffcc00"));
  bar->applyTheme(palette);
  expect(titleLabel->styleSheet().contains(QStringLiteral("#ffcc00")),
         QStringLiteral("重新注入主题后标题栏文字未更新"));

  bar->refreshWindowState();
  window.close();
  pump();
  if (gFailures > 0)
  {
    std::printf("window_title_bar_smoke: %d 项失败\n", gFailures);
    return 1;
  }
  std::printf("window_title_bar_smoke: OK\n");
  return 0;
}
