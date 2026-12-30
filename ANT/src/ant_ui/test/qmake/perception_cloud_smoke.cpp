#include "ant_ui/perception/perception_controller.h"
#include "ant_ui/perception/perception_page.h"
#include "ant_ui/perception/perception_protocol.h"
#include "ant_ui/perception/perception_scene_widget.h"

#include <QApplication>
#include <QCheckBox>
#include <QDataStream>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QSurfaceFormat>
#include <QThread>

#include <cstdio>
#include <limits>

using namespace ant_ui::perception;

namespace
{
void check(bool ok, const char* message)
{
  if (!ok) qFatal("FAIL: %s", message);
}

// Two rows, padded stride, fields deliberately out of order.
QByteArray cloud(float y, bool bigEndian, const QByteArray& frame = "base_link")
{
  const Point3f points[] = {{-3, y, 0}, {-1, y, 0}, {1, y, 0}, {3, y, 0},
                            {-3.5f, y, 0.5f}, {1, y, 0.51f}, {20, y, 0},
                            {std::numeric_limits<float>::quiet_NaN(), y, 0}};
  QByteArray bytes;
  QDataStream out(&bytes, QIODevice::WriteOnly);
  out.setByteOrder(QDataStream::LittleEndian);
  out << quint32(1) << quint32(2) << quint32(3) << frame << quint32(2) << quint32(4) << quint32(3);
  const quint32 n = bigEndian ? 8 : 4;
  const quint32 stride = 4 * 3 * n + 4;
  for (int i = 0; i < 3; ++i)
    out << QByteArray(1, "zxy"[i]) << quint32(i * n) << quint8(bigEndian ? 8 : 7) << quint32(1);
  out << quint8(bigEndian) << quint32(3 * n) << stride << quint32(2 * stride);
  out.setByteOrder(bigEndian ? QDataStream::BigEndian : QDataStream::LittleEndian);
  out.setFloatingPointPrecision(bigEndian ? QDataStream::DoublePrecision : QDataStream::SinglePrecision);
  for (int i = 0; i < 8; ++i)
  {
    out << points[i].z << points[i].x << points[i].y;
    if (i % 4 == 3) out << quint32(0);
  }
  out << quint8(0);
  return bytes;
}

BoxSpec box(double x)
{
  BoxSpec b;
  b.centerX = x;
  return b;
}

void expect(PerceptionSceneWidget* scene, int full, int intrusion)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < 2200)
  {
    QApplication::processEvents();
    if (scene->calibrationPointCount() == full && scene->intrusionPointCount() == intrusion)
      return;
    QThread::msleep(5);
  }
  qFatal("expected full/intrusion %d/%d, got %d/%d", full, intrusion,
         scene->calibrationPointCount(), scene->intrusionPointCount());
}

void expectStableForOneSecond(PerceptionSceneWidget* scene, int full, int intrusion)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < 1000)
  {
    QApplication::processEvents();
    if (scene->calibrationPointCount() != full || scene->intrusionPointCount() != intrusion)
      qFatal("point cloud disappeared %lld ms into a 1 s gap between messages",
             static_cast<long long>(timer.elapsed()));
    QThread::msleep(5);
  }
}
}  // namespace

int main(int argc, char** argv)
{
  QSurfaceFormat format;
  format.setVersion(3, 3);
  format.setProfile(QSurfaceFormat::CoreProfile);
  format.setDepthBufferSize(24);
  QSurfaceFormat::setDefaultFormat(format);
  QApplication app(argc, argv);
  app.setOrganizationName("ANT Smoke");
  app.setApplicationName("perception_cloud_smoke");
  PerceptionPage page;
  const bool render = app.arguments().contains("--render");
  if (render)
  {
    page.setAttribute(Qt::WA_DontShowOnScreen);
    page.resize(1480, 940);
    page.show();
    app.processEvents();
  }

  QCheckBox* full = nullptr;
  QCheckBox* intrusion = nullptr;
  for (auto* button : page.findChildren<QCheckBox*>())
  {
    if (button->text() == QStringLiteral("全量标定")) full = button;
    if (button->text() == QStringLiteral("侵入点云")) intrusion = button;
  }
  check(full && intrusion, "cloud buttons");

  auto* message = page.findChild<QLabel*>(QStringLiteral("percMessage"));
  check(message && message->text() == QStringLiteral("未连接车体网关。"), "initial connection message");
  page.setGatewayConnected(true);
  check(message->text() == QStringLiteral("正在等待车体感知服务就绪…"), "waiting for gateway");
  page.setGatewayPong({});
  check(message->text().contains(QStringLiteral("车体感知服务未运行")), "missing gateway capability");
  QString helloId;
  auto capture = QObject::connect(page.controller(), &PerceptionController::sendFramesRequested,
                                   &page, [&helloId](const QVector<QByteArray>& frames, int) {
    const auto content = QJsonDocument::fromJson(frames.value(0)).object()
                             .value(QStringLiteral("content")).toObject();
    if (content.value(QStringLiteral("method")).toString() == QStringLiteral("hello"))
      helloId = content.value(QStringLiteral("id")).toString();
  });
  page.setGatewayPong({{QStringLiteral("capabilities"), QJsonArray{QStringLiteral("perception-console")}}});
  QObject::disconnect(capture);
  check(!helloId.isEmpty() && message->text() == QStringLiteral("正在等待车体感知服务就绪…"),
        "handshake connection message");
  const QJsonObject helloResult{{QStringLiteral("protocol"), kPerceptionProtocol},
                                {QStringLiteral("model_schema"), kPerceptionModelSchema},
                                {QStringLiteral("features"), QJsonArray{}}};
  page.handleGatewayFrame(wrapPerceptionEnvelope(makeResponseContent(helloId, helloResult)));
  check(message->text() == QStringLiteral("感知服务已连接，正在通过车体网关接收数据。"),
        "ready connection message");
  page.controller()->setCalibrationDisplayEnabled(true);
  check(message->text().contains(QStringLiteral("车端未开放点云预览能力")), "operation warning remains visible");
  page.setGatewayConnected(false);
  check(message->text() == QStringLiteral("未连接车体网关。"), "connection message after disconnect");

  page.setVehicleLinkState(true);
  QStringList topics;
  QJsonArray advertised;
  for (const auto* part : {"bleft/filtered", "bright/filtered", "left/filtered",
                           "right/filtered", "main/filtered", "top/filtered", "points_fused"})
  {
    topics << QStringLiteral("/forklift_perception/") + part;
    advertised.append(QJsonObject{{"topic", topics.last()}, {"channel", 3}});
  }
  page.setGatewayPong({{"capabilities", QJsonArray{"cloud-topics"}}, {"topics", advertised}});
  PerceptionConfig config;
  RegionGroupSpec group;
  group.decelBoxes = {box(-3), box(-3)};
  group.stopBoxes = {box(-1)};
  DirectionSpec direction;
  direction.groups = {group};
  config.directions = {direction};
  config.route.stopZone.boxes = {box(1)};
  config.route.decelZone.boxes = {box(3)};
  auto* scene = page.scene();
  scene->setConfig(config);
  const auto feed = [&]() {
    for (int i = 0; i < topics.size(); ++i)
      page.cloudStream()->receive(topics[i], cloud((i - 3) / 8.0f, i % 2 != 0));
  };
  feed();
  page.cloudStream()->receive("/unrelated", cloud(0, false));
  expect(scene, 0, 0);
  full->click();
  QThread::msleep(60);
  app.processEvents();
  check(scene->calibrationPointCount() == 0, "ignore frames received while off");
  feed();
  expect(scene, 49, 0);
  expectStableForOneSecond(scene, 49, 0);
  if (render) check(scene->grabFramebuffer().save("full.png"), "full framebuffer");
  intrusion->click();
  feed();
  check(!full->isChecked() && intrusion->isChecked(), "mutually exclusive buttons");
  expect(scene, 0, 35);
  expectStableForOneSecond(scene, 0, 35);
  if (render) check(scene->grabFramebuffer().save("intrusion.png"), "intrusion framebuffer");
  config.route.stopZone.enabled = false;
  scene->setConfig(config);
  QThread::msleep(35);
  app.processEvents();
  feed();
  expect(scene, 0, 28);
  config.directions[0].groups[0].enabled = false;
  scene->setConfig(config);
  QThread::msleep(35);
  app.processEvents();
  feed();
  expect(scene, 0, 7);
  config.route.enabled = false;
  scene->setConfig(config);
  QThread::msleep(35);
  app.processEvents();
  feed();
  expect(scene, 0, 0);
  full->click();
  expect(scene, 0, 0);
  feed();
  expect(scene, 49, 0);
  page.cloudStream()->receive(topics[0], cloud(0, false, "map"));
  page.cloudStream()->receive(topics[1], cloud(0, false).chopped(1));
  expect(scene, 35, 0);
  page.clearTopicClouds();
  expect(scene, 0, 0);
  feed();
  expect(scene, 49, 0);
  full->click();
  expect(scene, 0, 0);
  full->click();
  expect(scene, 0, 0);
  feed();
  expect(scene, 49, 0);
  expect(scene, 0, 0);  // each topic must expire even if no new packets arrive
  feed();
  expect(scene, 49, 0);
  page.setVehicleLinkState(false);
  expect(scene, 0, 0);
  check(!full->isChecked() && !intrusion->isChecked(), "disconnect");
  std::puts("PASS: seven topics, full=49, intrusion=35, disabled zones, stale and invalid messages");
  return 0;
}
