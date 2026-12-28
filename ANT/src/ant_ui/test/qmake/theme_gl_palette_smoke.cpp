/**
 * @file theme_gl_palette_smoke.cpp
 * @brief 画布底色「保存即生效」的真实渲染冒烟（需要桌面/GL 会话）
 *
 * 背景：`GlMapView::reloadCanvasPalette()` 只更新 `palette_` 并请求重绘；
 * 若清屏色只在 `initializeGL()` 里设置一次，调色板状态对了、屏幕上的底色却不会变
 * （theme_live_smoke 断言的是 `canvasBackground()`，抓不到这类“假生效”）。
 * 本用例直接读 `grabFramebuffer()` 的像素，验证运行期换色真的画到了画布上。
 *
 * 覆盖：
 *   1. 按 ConfigStore 的初始底色渲染；
 *   2. 改 ConfigStore（模拟设置保存）后调用 refreshAllCanvasPalettes()，
 *      同一画布无需重启就换底色；
 *   3. 默认 png 车体图片画进真实帧缓冲；
 *   4. 位姿有效时 base_link 中心画半透明红点（PNG 车体之上、直径取自
 *      display.vehicle_center_dot_size），位姿非法不画。
 *
 * 用法：
 *   qmake theme_gl_palette_smoke.pro && mingw32-make
 *   release\theme_gl_palette_smoke.exe        # 退出码 0 = 通过/跳过
 *
 * 无桌面会话（Linux 无 DISPLAY、offscreen 平台）或 GL 不可用时打印 SKIP 并退出 0，
 * 不阻塞无显示器 CI；Windows 交付机上的手工/脚本验收应实际跑出 PASS。
 */
#include <QApplication>
#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QThread>

#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>

#include "ant_ui/storage/config_store.h"
#include "ant_ui/view/gl_map_view.h"
#include "ant_ui/view/vehicle_image.h"

namespace
{

int g_failures = 0;

void expect(bool condition, const char* what)
{
  if (condition)
  {
    std::printf("  PASS  %s\n", what);
    return;
  }
  ++g_failures;
  std::printf("  FAIL  %s\n", what);
}

/** @brief 处理事件指定时长；QOpenGLWidget 的初始化/重绘依赖事件循环。 */
void pumpEvents(int milliseconds)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < milliseconds)
  {
    QApplication::processEvents(QEventLoop::AllEvents, 20);
    QThread::msleep(10);
  }
}

/** @brief 取画布中心像素；未渲染/无 GL 时返回无效颜色。 */
QColor centerPixel(const QImage& image)
{
  if (image.isNull() || image.width() <= 0 || image.height() <= 0)
  {
    return QColor();
  }
  return image.pixelColor(image.width() / 2, image.height() / 2);
}

bool colorNear(const QColor& actual, const QColor& expected, int tolerance = 2)
{
  return actual.isValid() && qAbs(actual.red() - expected.red()) <= tolerance &&
         qAbs(actual.green() - expected.green()) <= tolerance &&
         qAbs(actual.blue() - expected.blue()) <= tolerance;
}

/** @brief 统计偏红像素（内置 agv-6.png 的红色车身），用于确认 PNG 车体真的画出来了。 */
int countRedPixels(const QImage& image)
{
  if (image.isNull())
  {
    return 0;
  }
  int count = 0;
  for (int y = 0; y < image.height(); ++y)
  {
    for (int x = 0; x < image.width(); ++x)
    {
      const QColor pixel = image.pixelColor(x, y);
      if (pixel.red() > 120 && pixel.red() > pixel.green() + 60 &&
          pixel.red() > pixel.blue() + 60)
      {
        ++count;
      }
    }
  }
  return count;
}

void setCanvasColor(const QString& color)
{
  ant_ui::view::ConfigStore::setValue(QStringLiteral("canvas_background"), color);
}

void clearPointColorKeys()
{
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_color_mode"), QString());
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_color"), QString());
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_color_low"), QString());
  ant_ui::view::ConfigStore::setValue(QStringLiteral("pointcloud_color_high"), QString());
}

}  // namespace

int main(int argc, char** argv)
{
  // 无桌面的 Linux 构建机：不创建 QApplication（xcb 会直接失败），标记跳过。
#if defined(Q_OS_LINUX)
  if (qEnvironmentVariableIsEmpty("DISPLAY") && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
  {
    std::printf("SKIP  无桌面会话（DISPLAY/WAYLAND_DISPLAY 为空）\n");
    return 0;
  }
#endif
  if (qEnvironmentVariable("QT_QPA_PLATFORM") == QStringLiteral("offscreen"))
  {
    std::printf("SKIP  offscreen 平台不支持 QOpenGLWidget\n");
    return 0;
  }

  QApplication app(argc, argv);

  using ant_ui::view::ConfigStore;
  using ant_ui::view::GlMapView;

  ConfigStore::reset();
  setCanvasColor(QStringLiteral("#2B2F33"));
  clearPointColorKeys();

  GlMapView view;
  view.resize(320, 240);
  view.move(-4000, -4000);  // 桌面外，避免干扰现场
  view.show();
  pumpEvents(1200);

  QImage initial = view.grabFramebuffer();
  if (initial.isNull())
  {
    std::printf("SKIP  当前环境拿不到 GL 帧缓冲（QOpenGLWidget 不可用）\n");
    return 0;
  }

  std::printf("== 1. 画布按运行期配置渲染底色\n");
  std::printf("       初始像素 %s（期望 #2b2f33）\n",
              qPrintable(centerPixel(initial).name()));
  expect(colorNear(centerPixel(initial), QColor(QStringLiteral("#2B2F33"))),
         "初始底色与 ConfigStore 一致");

  std::printf("== 2. 保存设置后同一画布立即换底色\n");
  setCanvasColor(QStringLiteral("#FFFFFF"));
  // 与「设置 → 保存」后的调用路径一致：统一刷新入口，不依赖颜色差异标志。
  ant_ui::view::refreshAllCanvasPalettes();
  pumpEvents(600);

  const QImage refreshed = view.grabFramebuffer();
  const QColor actual = centerPixel(refreshed);
  std::printf("       换色后像素 %s（期望 #ffffff）\n", qPrintable(actual.name()));
  expect(colorNear(actual, QColor(QStringLiteral("#FFFFFF"))),
         "已有画布无需重启就换底色（真实帧缓冲）");

  setCanvasColor(QStringLiteral("#2B2F33"));
  clearPointColorKeys();

  std::printf("== 3. 车体 PNG 图标画到真实帧缓冲（默认 png 模式）\n");
  {
    setCanvasColor(QStringLiteral("#ffffff"));
    ant_ui::view::ConfigStore::setValue(ant_ui::view::vehicleDisplayModeConfigKey(),
                                        QStringLiteral("png"));
    ant_ui::view::ConfigStore::setValue(ant_ui::view::vehicleImageConfigKey(),
                                        QStringLiteral(":/agv-6.png"));
    ant_ui::view::ConfigStore::setValue(ant_ui::view::vehicleImageLengthConfigKey(),
                                        QStringLiteral("2.0"));
    // 非默认直径：同时验证 display.vehicle_center_dot_size 真的生效（默认 8）。
    ant_ui::view::ConfigStore::setValue(ant_ui::view::vehicleCenterDotSizeConfigKey(),
                                        QStringLiteral("12"));

    GlMapView vehicleView;
    vehicleView.resize(480, 360);
    vehicleView.move(-4000, -4000);
    vehicleView.show();
    pumpEvents(1200);

    QImage before = vehicleView.grabFramebuffer();
    if (before.isNull())
    {
      std::printf("SKIP  当前环境拿不到 GL 帧缓冲（QOpenGLWidget 不可用）\n");
      return 0;
    }
    expect(countRedPixels(before) == 0, "无位姿时不画车体图片");
    expect(colorNear(centerPixel(before), QColor(QStringLiteral("#ffffff"))),
           "默认白底（真实帧缓冲）");

    // 放大到 60 px/m：2 m 图标约 120 px 宽，红色车身应有数百像素。
    vehicleView.camera().setScale(60.0);
    vehicleView.setVehiclePose(0.0, 0.0, 0.0, true);
    vehicleView.forceRefresh();
    pumpEvents(600);

    const QImage posed = vehicleView.grabFramebuffer();
    const int red = countRedPixels(posed);
    std::printf("       红色像素 %d（期望 > 300）\n", red);
    expect(red > 300, "位姿有效时车体 PNG 已渲染");
    expect(colorNear(posed.pixelColor(5, 5), QColor(QStringLiteral("#ffffff"))),
           "车体图片不改变画布底色");

    std::printf("== 4. base_link 中心红点画到真实帧缓冲（PNG 车体之上、尺寸来自配置）\n");
    {
      // 纯函数：中心 = 位姿的屏幕位置；位姿非法不画。
      const QPointF expectedLogical = vehicleView.camera().worldToScreen(QPointF(0.0, 0.0));
      const std::optional<QPointF> center =
          ant_ui::view::vehicleCenterDotScreenPos(vehicleView.camera(), 0.0, 0.0);
      expect(center.has_value() && std::abs(center->x() - expectedLogical.x()) < 1e-6 &&
                 std::abs(center->y() - expectedLogical.y()) < 1e-6,
             "预览点中心 = 位姿的屏幕位置");
      expect(!ant_ui::view::vehicleCenterDotScreenPos(
                  vehicleView.camera(), std::numeric_limits<double>::quiet_NaN(), 0.0)
                  .has_value(),
             "位姿非法时不画预览点");

      // 帧缓冲是物理像素：逻辑坐标 × devicePixelRatio。
      const qreal dpr = vehicleView.devicePixelRatioF();
      const QPoint dotPixel(static_cast<int>(std::lround(expectedLogical.x() * dpr)),
                            static_cast<int>(std::lround(expectedLogical.y() * dpr)));
      const QColor dotColor = posed.pixelColor(dotPixel);
      std::printf("       红点像素 %s @ (%d,%d), dpr=%.2f\n", qPrintable(dotColor.name()),
                  dotPixel.x(), dotPixel.y(), dpr);
      expect(dotColor.isValid() && dotColor.red() >= 245 && dotColor.green() >= 90 &&
                 dotColor.green() <= 145 && std::abs(dotColor.green() - dotColor.blue()) <= 4,
             "base_link 中心是半透明红点（不是不透明纯红）");

      // 沿中心行数红点像素：直径应≈配置值（上面写入 12），证明大小来自
      // display.vehicle_center_dot_size 且是固定像素尺寸。
      int dotPixels = 0;
      for (int x = dotPixel.x() - 32; x <= dotPixel.x() + 32; ++x)
      {
        const QColor pixel = posed.pixelColor(x, dotPixel.y());
        if (pixel.red() >= 245 && pixel.green() >= 60 && pixel.green() <= 200 &&
            std::abs(pixel.green() - pixel.blue()) <= 6)
        {
          ++dotPixels;
        }
      }
      const int expectedPixels = static_cast<int>(std::lround(12.0 * dpr));
      std::printf("       红点直径像素 %d（配置 12 逻辑 px，期望≈%d）\n", dotPixels,
                  expectedPixels);
      expect(std::abs(dotPixels - expectedPixels) <= 4,
             "预览点直径来自 display.vehicle_center_dot_size");

      // 直径 12 → 半径 6；位姿右侧 10 逻辑像素处仍是白底（点保持“点”的尺寸，
      // 不铺开）。右侧是图片的透明区，左侧紧邻车体深色门架，不能用作底色判据。
      const QPoint rightPixel(static_cast<int>(std::lround((expectedLogical.x() + 10.0) * dpr)),
                              static_cast<int>(std::lround(expectedLogical.y() * dpr)));
      expect(colorNear(posed.pixelColor(rightPixel), QColor(QStringLiteral("#ffffff"))),
             "预览点尺寸固定（右侧 10 px 外为白底）");
    }
    if (argc > 1)
    {
      if (posed.save(QString::fromLocal8Bit(argv[1])))
      {
        std::printf("       截图已保存 %s\n", argv[1]);
      }
    }
  }
  setCanvasColor(QStringLiteral("#2B2F33"));
  clearPointColorKeys();

  std::printf("\n%s（失败 %d 项）\n", g_failures == 0 ? "全部通过" : "存在失败", g_failures);
  return g_failures == 0 ? 0 : 1;
}
