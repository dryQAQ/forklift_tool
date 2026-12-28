/**
 * @file canvas_antialias_smoke.cpp
 * @brief 画布线条抗锯齿的真实帧缓冲冒烟（需要桌面 / GL 会话）
 *
 * 背景：QPainter 的 GL 引擎会关闭 GL_MULTISAMPLE，而 beginNativePainting()
 * 不恢复 GL 状态；QOpenGLWidget 又把上下文格式的 samples 清成 0（只给自己的
 * FBO 留样本数）。结果即使请求了 4× MSAA，屏幕和导出图的路线边缘仍是无抗锯齿
 * 的硬台阶。本用例用一条斜线直接读像素，能同时抓住这两个回归。
 *
 * 覆盖：
 *   1. 屏幕帧缓冲 grabFramebuffer()：斜线边缘有介于线与底色之间的中间色；
 *   2. 当前视野导出（beginViewportSnapshot + renderViewportSnapshotTile）；
 *   3. 旧视口快照导出（renderSnapshot）。
 *
 * 用法：
 *   qmake canvas_antialias_smoke.pro && mingw32-make
 *   release\canvas_antialias_smoke.exe        # 退出码 0 = 通过/跳过
 *
 * 无桌面会话（Linux 无 DISPLAY、offscreen 平台）或 GL 不可用时打印 SKIP 并退出 0。
 * 该用例必须在 Windows 桌面/GUI 平台跑出 PASS 才算有效；offscreen 不支持
 * QOpenGLWidget，会直接跳过。
 */
#include <QApplication>
#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QThread>
#include <QVector>

#include <cstdio>

#include "ant_ui/storage/config_store.h"
#include "ant_ui/view/gl_map_view.h"
#include "ant_ui/view/marker_types.h"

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

/**
 * @brief 统计斜线边缘的抗锯齿灰阶像素。
 *
 * 画布只有一条纯黑线、白底，没有文字和图标：没有 MSAA 时只会有纯黑/纯白两种像素；
 * 有 4× MSAA 时边缘会出现 64/128/191 之类的灰阶。这里按“三通道相等且夹在中间”
 * 计数，避免把底色或线条本体的像素算进来。
 */
int countAntialiasPixels(const QImage& image)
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
      if (pixel.red() == pixel.green() && pixel.green() == pixel.blue() &&
          pixel.red() > 8 && pixel.red() < 247)
      {
        ++count;
      }
    }
  }
  return count;
}

ant_ui::view::MapMarker diagonalBlackLine()
{
  ant_ui::view::MapMarker marker;
  marker.ns = QStringLiteral("canvas_antialias_smoke");
  marker.id = 1;
  marker.shape = ant_ui::view::MarkerShape::LineList;
  marker.action = ant_ui::view::MarkerAction::Add;
  marker.color = ant_ui::view::Rgba{0.0f, 0.0f, 0.0f, 1.0f};
  marker.scale = QVector3D(0.08f, 1.0f, 1.0f);
  // 明确非轴对齐的斜率；按 72 px/m 计算线宽约 6 px，屏幕与 2× 导出里都足够宽。
  marker.points = QVector<QVector3D>{QVector3D(-1.35f, -0.95f, 0.0f),
                                     QVector3D(1.25f, 1.05f, 0.0f)};
  return marker;
}

const char* antialiasCountLabel(int count)
{
  static char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "抗锯齿灰阶像素 = %d", count);
  return buffer;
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
  ConfigStore::setValue(QStringLiteral("canvas_background"), QStringLiteral("#ffffff"));

  GlMapView view;
  view.resize(420, 340);
  view.move(-4000, -4000);  // 桌面外，避免干扰现场
  view.show();
  pumpEvents(1200);

  view.camera().setScale(72.0);
  view.setMarkers(QVector<ant_ui::view::MapMarker>{diagonalBlackLine()});
  view.forceRefresh();
  pumpEvents(600);

  std::printf("== 1. 屏幕帧缓冲中的线条抗锯齿\n");
  {
    const QImage frame = view.grabFramebuffer();
    if (frame.isNull())
    {
      std::printf("SKIP  当前环境拿不到 GL 帧缓冲（QOpenGLWidget 不可用）\n");
      return 0;
    }
    const int count = countAntialiasPixels(frame);
    std::printf("       %s\n", antialiasCountLabel(count));
    expect(count > 30, "grabFramebuffer 的斜线边缘有 MSAA 灰阶（QPainter 关闭后已恢复）");
  }

  std::printf("== 2. 当前视野导出（瓦片路径）的线条抗锯齿\n");
  {
    QString error;
    const QSize outputSize(840, 680);
    if (!view.beginViewportSnapshot(outputSize, &error))
    {
      std::printf("  FAIL  开始视野导出失败：%s\n", qPrintable(error));
      ++g_failures;
    }
    else
    {
      const QImage tile =
          view.renderViewportSnapshotTile(QRect(QPoint(0, 0), outputSize), &error);
      view.endViewportSnapshot();
      if (tile.isNull())
      {
        std::printf("  FAIL  导出瓦片渲染失败：%s\n", qPrintable(error));
        ++g_failures;
      }
      else
      {
        const int count = countAntialiasPixels(tile);
        std::printf("       %s\n", antialiasCountLabel(count));
        expect(count > 60, "导出瓦片的斜线边缘有 MSAA 灰阶（离屏 FBO 显式请求了样本）");
      }
    }
  }

  std::printf("== 3. 旧视口快照导出的线条抗锯齿\n");
  {
    QString error;
    const QImage snapshot = view.renderSnapshot(QSize(840, 680), &error);
    if (snapshot.isNull())
    {
      std::printf("  FAIL  快照渲染失败：%s\n", qPrintable(error));
      ++g_failures;
    }
    else
    {
      const int count = countAntialiasPixels(snapshot);
      std::printf("       %s\n", antialiasCountLabel(count));
      expect(count > 60, "renderSnapshot 的斜线边缘有 MSAA 灰阶");
    }
  }

  ConfigStore::reset();
  if (g_failures == 0)
  {
    std::printf("PASS\n");
    return 0;
  }
  std::printf("FAIL: %d 项未通过\n", g_failures);
  return 1;
}
