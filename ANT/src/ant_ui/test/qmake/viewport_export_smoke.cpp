/**
 * @file viewport_export_smoke.cpp
 * @brief 当前视野超高清导出冒烟（需要桌面 / GL 会话）
 *
 * 用真实 GlMapView + ViewportImageExportJob 验证：
 *   - 俯视导出按 1 m = 80 px 固定比例，尺寸只由记录范围决定；
 *   - 相机带 30° 平面旋转时，站点在成图中的位置与目标投影一致（NDC 分块
 *     裁剪、跨瓦片拼接、文字统一叠加都参与）；
 *   - 点击导出后改实时相机，成图仍使用已记录的范围；
 *   - 点云图、站点标记、站名标签在输出中可见；
 *   - 画布外的大站点不被带入成图；
 *   - 任务取消不留下 PNG 文件。
 *
 * 无桌面/GL 时打印 SKIP 并退出 0，与 theme_gl_palette_smoke 的 CI 策略一致。
 */
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

#include "ant_ui/storage/config_store.h"
#include "ant_ui/view/gl_map_view.h"
#include "ant_ui/view/map_image_layer.h"
#include "ant_ui/view/viewport_image_export_job.h"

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
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    QThread::msleep(10);
  }
}

QPoint outputPoint(const ant_ui::view::Camera& camera, const QPointF& world)
{
  const QPointF screen = camera.worldToScreen(world);
  return QPoint(static_cast<int>(std::lround(screen.x())),
                static_cast<int>(std::lround(screen.y())));
}

int countPixels(const QImage& image, const QPoint& center, int radius,
                const std::function<bool(const QColor&)>& predicate)
{
  if (image.isNull())
  {
    return 0;
  }
  int count = 0;
  const int left = std::max(0, center.x() - radius);
  const int right = std::min(image.width() - 1, center.x() + radius);
  const int top = std::max(0, center.y() - radius);
  const int bottom = std::min(image.height() - 1, center.y() + radius);
  for (int y = top; y <= bottom; ++y)
  {
    const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
    for (int x = left; x <= right; ++x)
    {
      if (predicate(QColor::fromRgb(line[x])))
      {
        ++count;
      }
    }
  }
  return count;
}

int countDifferentPixels(const QImage& first, const QImage& second)
{
  if (first.isNull() || second.isNull() || first.size() != second.size())
  {
    return -1;
  }
  const QImage a = first.convertToFormat(QImage::Format_ARGB32);
  const QImage b = second.convertToFormat(QImage::Format_ARGB32);
  int difference = 0;
  for (int y = 0; y < a.height(); ++y)
  {
    const QRgb* lineA = reinterpret_cast<const QRgb*>(a.constScanLine(y));
    const QRgb* lineB = reinterpret_cast<const QRgb*>(b.constScanLine(y));
    for (int x = 0; x < a.width(); ++x)
    {
      if (lineA[x] != lineB[x])
      {
        ++difference;
      }
    }
  }
  return difference;
}

bool waitForJob(ant_ui::view::ViewportImageExportJob& job, bool* finished, bool* ok,
                bool* canceled, QString* error, int timeoutMs)
{
  *finished = false;
  *ok = false;
  *canceled = false;
  error->clear();
  QObject::connect(&job, &ant_ui::view::ViewportImageExportJob::finished,
                   [finished, ok, canceled, error](bool succeeded, bool wasCanceled,
                                                  const QString&, const QString& message) {
                     *finished = true;
                     *ok = succeeded;
                     *canceled = wasCanceled;
                     *error = message;
                   });
  job.start();
  QElapsedTimer timer;
  timer.start();
  while (!*finished && timer.elapsed() < timeoutMs)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
    QThread::msleep(5);
  }
  return *finished;
}

bool runExport(ant_ui::view::GlMapView& view,
               const ant_ui::view::PointCloudExportSpec& spec, const QString& path,
               QString* error)
{
  bool finished = false;
  bool ok = false;
  bool canceled = false;
  QString message;
  ant_ui::view::ViewportImageExportJob job(&view, spec, path);
  const bool didFinish = waitForJob(job, &finished, &ok, &canceled, &message, 120000);
  QCoreApplication::processEvents();
  if (error != nullptr)
  {
    *error = message;
  }
  return didFinish && finished && ok && !canceled;
}

}  // namespace

int main(int argc, char** argv)
{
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
  using ant_ui::view::MapImageLayer;
  using ant_ui::view::MapMarker;
  using ant_ui::view::MarkerLayer;
  using ant_ui::view::MarkerShape;
  using ant_ui::view::PointCloudExportSpec;
  using ant_ui::view::Rgba;
  using ant_ui::view::ViewportImageExportJob;

  ConfigStore::reset();
  ConfigStore::setValue(QStringLiteral("pointcloud_color_mode"), QStringLiteral("single"));
  ConfigStore::setValue(QStringLiteral("pointcloud_color"), QStringLiteral("#55AAFF"));
  ConfigStore::setValue(QStringLiteral("export_pointcloud_include_vehicle"),
                        QStringLiteral("false"));

  GlMapView view;
  view.resize(400, 300);
  view.move(-4000, -4000);
  view.show();
  pumpEvents(1200);
  if (view.grabFramebuffer().isNull())
  {
    std::printf("SKIP  当前环境拿不到 GL 帧缓冲（QOpenGLWidget 不可用）\n");
    return 0;
  }

  view.camera().setScale(10.0);
  view.camera().setCenter(0.0, 0.0);
  view.camera().setPlaneRotation(30.0);

  MapImageLayer cloud;
  cloud.id = ant_ui::view::nextMapImageLayerId();
  cloud.image = QImage(400, 300, QImage::Format_RGBA8888);
  cloud.image.fill(QColor(255, 255, 255, 255));
  cloud.worldRect = QRectF(-20.0, -15.0, 40.0, 30.0);
  view.setImageLayers({cloud});

  auto sphere = [](const QString& ns, int id, const QVector3D& position, const Rgba& color) {
    MapMarker marker;
    marker.ns = ns;
    marker.id = id;
    marker.shape = MarkerShape::Sphere;
    marker.position = position;
    marker.scale = QVector3D(1.2f, 1.2f, 1.2f);
    marker.color = color;
    return marker;
  };
  MapMarker labelMarker;
  labelMarker.ns = QStringLiteral("export_label");
  labelMarker.id = 99;
  labelMarker.shape = MarkerShape::TextViewFacing;
  labelMarker.position = QVector3D(0.0f, 0.0f, 0.2f);
  labelMarker.scale = QVector3D(1.0f, 1.0f, 0.5f);
  labelMarker.text = QStringLiteral("EXPORT-STATION");
  labelMarker.color = Rgba{0.0f, 0.0f, 0.0f, 1.0f};
  view.setMarkers({sphere(QStringLiteral("export_red"), 1, QVector3D(5.0f, 0.0f, 0.2f),
                          Rgba{1.0f, 0.0f, 0.0f, 1.0f}),
                   sphere(QStringLiteral("export_green"), 2, QVector3D(-5.0f, 0.0f, 0.2f),
                          Rgba{0.0f, 1.0f, 0.0f, 1.0f}),
                   // 在当前 40 m × 30 m 视野之外，导出中不应出现。用黄色而不是蓝色，
                   // 避免与点云图的主题蓝底、黑字或红/绿站点抗锯齿边缘混在一起。
                   sphere(QStringLiteral("export_yellow_outside"), 3,
                           QVector3D(40.0f, 0.0f, 0.2f), Rgba{1.0f, 1.0f, 0.0f, 1.0f}),
                   labelMarker});
  pumpEvents(400);

  PointCloudExportSpec spec;
  QString specError;
  const bool captured = view.capturePointCloudExport(&spec, &specError);
  expect(captured, "点击导出时能冻结当前视野");
  if (!captured)
  {
    std::printf("       捕获错误：%s\n", qPrintable(specError));
    return 1;
  }
  const QSize outputSize = spec.outputSize;
  std::printf("   viewport 400x300, camera 10 px/m @30deg -> %dx%d\n", outputSize.width(),
              outputSize.height());
  expect(spec.standardMeters, "俯视正交走 1 m 标准比例导出");
  expect(std::abs(spec.rangeMeters.width() - 40.0) < 1e-9 &&
             std::abs(spec.rangeMeters.height() - 30.0) < 1e-9,
         "记录当前画布可见范围（40 m × 30 m）");
  expect(outputSize == QSize(3200, 2400),
         "输出尺寸只由范围决定：40×30 m 按 80 px/m 得 3200×2400");
  expect(std::abs(spec.camera.scale() - 80.0) < 1e-9 && spec.pixelRatio == 1.0,
         "导出相机为 80 px/m，且 1 输出像素 = 1 逻辑像素");
  expect(!spec.includeVehicle, "配置未开启时导出规格不绘制车体");

  // 捕获之后改实时相机：导出任务必须使用已冻结的中心/旋转/比例。
  view.camera().setScale(40.0);
  view.camera().setCenter(7.0, -3.0);
  view.camera().setPlaneRotation(70.0);
  pumpEvents(100);

  QTemporaryDir tempDir;
  expect(tempDir.isValid(), "临时目录可用");
  const QString outputPath = tempDir.filePath(QStringLiteral("viewport_30deg.png"));

  bool finished = false;
  bool ok = false;
  bool canceled = false;
  QString error;
  {
    ViewportImageExportJob job(&view, spec, outputPath);
    const bool didFinish = waitForJob(job, &finished, &ok, &canceled, &error, 120000);
    expect(didFinish, "异步导出在超时前结束");
    expect(!canceled, "正常完成不是取消");
    expect(ok, "异步导出成功");
    if (!ok)
    {
      std::printf("       任务错误：%s\n", qPrintable(error));
    }
  }
  QCoreApplication::processEvents();

  QImage exported;
  if (!outputPath.isEmpty())
  {
    exported = QImage(outputPath);
    std::printf("       输出 %s，尺寸 %dx%d\n", qPrintable(QDir::toNativeSeparators(outputPath)),
                exported.width(), exported.height());
  }
  expect(!exported.isNull(), "PNG 已写入且可读");
  expect(exported.size() == outputSize, "PNG 尺寸等于目标尺寸");
  if (exported.isNull())
  {
    return 1;
  }

  const int radius = 70;

  const QPoint red = outputPoint(spec.camera, QPointF(5.0, 0.0));
  const QPoint green = outputPoint(spec.camera, QPointF(-5.0, 0.0));
  const QPoint center = outputPoint(spec.camera, QPointF(0.0, 0.0));
  const QPoint cloudSample = outputPoint(spec.camera, QPointF(-8.0, 8.0));
  ant_ui::view::Camera unrotatedCamera = spec.camera;
  unrotatedCamera.setPlaneRotation(0.0);
  const QPoint wrongRotationPoint =
      outputPoint(unrotatedCamera, QPointF(5.0, 0.0));

  const int redPixels = countPixels(exported, red, radius, [](const QColor& c) {
    return c.red() > 100 && c.green() < 70 && c.blue() < 70;
  });
  const int greenPixels = countPixels(exported, green, radius, [](const QColor& c) {
    return c.green() > 100 && c.red() < 70 && c.blue() < 70;
  });
  // 若导出错误地忽略了 30° 平面旋转，世界 (5,0) 会落在未旋转的
  // 屏幕 (250,150) 处；该位置不应出现红站点。
  const int wrongRotationRed =
      countPixels(exported, wrongRotationPoint, radius, [](const QColor& c) {
        return c.red() > 100 && c.green() < 70 && c.blue() < 70;
      });
  const int labelDark = countPixels(exported, center, 520, [](const QColor& c) {
    return c.red() < 50 && c.green() < 50 && c.blue() < 50;
  });
  const int outsideYellow =
      countPixels(exported, QPoint(exported.width() / 2, exported.height() / 2),
                  std::max(exported.width(), exported.height()), [](const QColor& c) {
                    return c.red() > 150 && c.green() > 150 && c.blue() < 100;
                  });
  const int cloudPixels = countPixels(exported, cloudSample, 12, [](const QColor& c) {
    return c.blue() > 220 && c.green() > 130 && c.green() < 210 && c.red() < 130;
  });

  std::printf("       红站点 %d px，绿站点 %d px，标签暗像素 %d，错误旋转位置红像素 %d，"
              "画布外黄色站点 %d，点云图样 %d\n",
              redPixels, greenPixels, labelDark, wrongRotationRed, outsideYellow, cloudPixels);
  expect(redPixels > 500, "30° 平面旋转后的红站点落在导出预期位置");
  expect(greenPixels > 500, "第二个站点（不同视野位置）也被画出");
  expect(wrongRotationRed < 20, "未旋转位置没有错误重影（旋转视角生效）");
  expect(labelDark > 100, "站点文字在统一叠加阶段被重绘");
  expect(outsideYellow == 0, "画布外站点未进入成图");
  expect(cloudPixels > 50, "点云图在导出成图中可见");

  // 车体开关：有车体位姿/图片时，配置默认关闭必须在导出图中完全忽略车体；
  // 打开后同一场景才保留车体。
  view.camera().setScale(10.0);
  view.camera().setCenter(0.0, 0.0);
  view.camera().setPlaneRotation(30.0);
  view.setVehiclePose(0.0, 0.0, 0.0, true);
  pumpEvents(200);

  PointCloudExportSpec vehicleHiddenSpec;
  QString vehicleHiddenCaptureError;
  const bool vehicleHiddenCaptured =
      view.capturePointCloudExport(&vehicleHiddenSpec, &vehicleHiddenCaptureError);
  expect(vehicleHiddenCaptured, "带车体位姿时仍能捕获导出规格");
  expect(!vehicleHiddenSpec.includeVehicle, "车体开关默认关闭");
  if (!vehicleHiddenCaptured)
  {
    std::printf("       车体隐藏规格捕获错误：%s\n",
                qPrintable(vehicleHiddenCaptureError));
    return 1;
  }
  const QString vehicleHiddenPath =
      tempDir.filePath(QStringLiteral("viewport_vehicle_hidden.png"));
  QString vehicleExportError;
  const bool vehicleHiddenExported =
      runExport(view, vehicleHiddenSpec, vehicleHiddenPath, &vehicleExportError);
  expect(vehicleHiddenExported, "忽略车体的导出任务成功");
  if (!vehicleHiddenExported)
  {
    std::printf("       忽略车体导出错误：%s\n", qPrintable(vehicleExportError));
  }
  else
  {
    const QImage hiddenImage(vehicleHiddenPath);
    const int difference = countDifferentPixels(exported, hiddenImage);
    std::printf("       关闭车体导出与无车体基准差异像素：%d\n", difference);
    expect(difference == 0,
           "车体位姿存在时，默认导出图与无车体基准完全一致（车体图/中心红点均被忽略）");
  }

  ConfigStore::setValue(QStringLiteral("export_pointcloud_include_vehicle"),
                        QStringLiteral("true"));
  PointCloudExportSpec vehicleShownSpec;
  QString vehicleShownCaptureError;
  const bool vehicleShownCaptured =
      view.capturePointCloudExport(&vehicleShownSpec, &vehicleShownCaptureError);
  expect(vehicleShownCaptured && vehicleShownSpec.includeVehicle,
         "配置开启后导出规格保留车体");
  if (vehicleShownCaptured)
  {
    const QString vehicleShownPath =
        tempDir.filePath(QStringLiteral("viewport_vehicle_shown.png"));
    QString shownError;
    expect(runExport(view, vehicleShownSpec, vehicleShownPath, &shownError),
           "保留车体的导出任务成功");
    QImage shownImage(vehicleShownPath);
    const int difference = countDifferentPixels(exported, shownImage);
    std::printf("       开启车体导出与无车体基准差异像素：%d\n", difference);
    expect(difference > 100, "配置开启后导出图中保留车体");
  }
  else
  {
    std::printf("       车体显示规格捕获错误：%s\n",
                qPrintable(vehicleShownCaptureError));
  }
  ConfigStore::setValue(QStringLiteral("export_pointcloud_include_vehicle"),
                        QStringLiteral("false"));

  if (argc > 1)
  {
    exported.save(QString::fromLocal8Bit(argv[1]));
  }

  // 取消：启动后立即取消，应不写文件。
  const QString canceledPath = tempDir.filePath(QStringLiteral("canceled.png"));
  {
    ViewportImageExportJob job(&view, spec, canceledPath);
    bool cancelFinished = false;
    bool cancelOk = true;
    bool cancelCanceled = false;
    QString cancelError;
    QObject::connect(&job, &ViewportImageExportJob::finished,
                     [&cancelFinished, &cancelOk, &cancelCanceled, &cancelError](
                         bool success, bool wasCanceled, const QString&, const QString& message) {
                       cancelFinished = true;
                       cancelOk = success;
                       cancelCanceled = wasCanceled;
                       cancelError = message;
                     });
    job.start();
    job.cancel();
    QElapsedTimer timer;
    timer.start();
    while (!cancelFinished && timer.elapsed() < 5000)
    {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
      QThread::msleep(5);
    }
    expect(cancelFinished && cancelCanceled && !cancelOk,
           "取消产生 canceled 结果且不报告成功");
    expect(!QFileInfo::exists(canceledPath), "取消不留下文件");
  }
  QCoreApplication::processEvents();

  // 渲染阶段中途取消：第一块瓦片完成时取消，不写文件也不重复发 finished。
  const QString midCancelPath = tempDir.filePath(QStringLiteral("mid_canceled.png"));
  {
    ViewportImageExportJob job(&view, spec, midCancelPath);
    int finishCount = 0;
    bool midFinished = false;
    bool midOk = true;
    bool midCanceled = false;
    QObject::connect(&job, &ViewportImageExportJob::progressChanged,
                     [&job](int completed, int, const QString&) {
                       if (completed > 0)
                       {
                         job.cancel();
                       }
                     });
    QObject::connect(&job, &ViewportImageExportJob::finished,
                     [&finishCount, &midFinished, &midOk, &midCanceled](
                         bool success, bool wasCanceled, const QString&, const QString&) {
                       ++finishCount;
                       midFinished = true;
                       midOk = success;
                       midCanceled = wasCanceled;
                     });
    job.start();
    QElapsedTimer timer;
    timer.start();
    while (!midFinished && timer.elapsed() < 30000)
    {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
      QThread::msleep(5);
    }
    QCoreApplication::processEvents();
    expect(midFinished && midCanceled && !midOk,
           "渲染阶段中途取消产生 canceled 结果");
    expect(finishCount == 1, "取消只发一次 finished");
    expect(!QFileInfo::exists(midCancelPath), "中途取消不留下文件");
  }

  // 场景快照：导出进行中到达的 Marker 更新排队，不污染成图；结束后补放。
  {
    const int baseBefore = view.markerCount(MarkerLayer::Base);
    QString snapshotError;
    const bool began = view.beginPointCloudExportSnapshot(spec, &snapshotError);
    expect(began, "可以直接开始一次视野快照");
    if (began)
    {
      view.setMarkers({sphere(QStringLiteral("export_queued"), 7,
                              QVector3D(0.0f, 5.0f, 0.2f),
                              Rgba{1.0f, 0.0f, 1.0f, 1.0f})});
      expect(view.markerCount(MarkerLayer::Base) == baseBefore,
             "快照期间到达的 Marker 更新不立即进入导出场景");
      view.endViewportSnapshot();
      expect(view.markerCount(MarkerLayer::Base) == baseBefore + 1,
             "结束快照后排队更新被补放");
    }
  }

  // 透视视角：同一套导出路径，不应退回正交俯视或截屏。
  view.setViewType(QStringLiteral("rviz/XYOrbit"));
  view.camera().setCenter(0.0, 0.0);
  view.camera().setRotation(15.0, 50.0);
  view.camera().setPerspectiveDistance(30.0);
  PointCloudExportSpec perspectiveSpec;
  QString perspectiveCaptureError;
  const bool perspectiveCaptured =
      view.capturePointCloudExport(&perspectiveSpec, &perspectiveCaptureError);
  expect(perspectiveCaptured, "透视视角也能冻结导出规格");
  if (!perspectiveCaptured)
  {
    std::printf("       透视捕获错误：%s\n", qPrintable(perspectiveCaptureError));
    return 1;
  }
  expect(!perspectiveSpec.standardMeters, "透视导出不冒充 1 m 标准比例");
  const QSize perspectiveSize = perspectiveSpec.outputSize;
  const QString perspectivePath = tempDir.filePath(QStringLiteral("viewport_perspective.png"));
  {
    ViewportImageExportJob job(&view, perspectiveSpec, perspectivePath);
    const bool didFinish =
        waitForJob(job, &finished, &ok, &canceled, &error, 120000);
    expect(didFinish && ok && !canceled, "透视视角异步导出成功");
    if (!ok)
    {
      std::printf("       透视任务错误：%s\n", qPrintable(error));
    }
  }
  QCoreApplication::processEvents();
  QImage perspective = QImage(perspectivePath);
  if (!perspective.isNull())
  {
    const QPoint whole(perspective.width() / 2, perspective.height() / 2);
    const int extent = std::max(perspective.width(), perspective.height());
    const int perspectiveRed = countPixels(perspective, whole, extent, [](const QColor& c) {
      return c.red() > 100 && c.green() < 70 && c.blue() < 70;
    });
    const int perspectiveGreen = countPixels(perspective, whole, extent, [](const QColor& c) {
      return c.green() > 100 && c.red() < 70 && c.blue() < 70;
    });
    std::printf("       透视成图 %dx%d，红站点 %d px，绿站点 %d px\n", perspective.width(),
                perspective.height(), perspectiveRed, perspectiveGreen);
    expect(perspective.size() == perspectiveSize, "透视成图尺寸等于当前视野目标尺寸");
    expect(perspectiveRed > 200 && perspectiveGreen > 200,
           "透视视角下站点仍被正确绘制（含分块裁剪）");
  }
  else
  {
    expect(false, "透视成图可读");
  }

  pumpEvents(100);
  ConfigStore::reset();
  std::printf("\n%s（失败 %d 项）\n", g_failures == 0 ? "全部通过" : "存在失败", g_failures);
  return g_failures == 0 ? 0 : 1;
}
