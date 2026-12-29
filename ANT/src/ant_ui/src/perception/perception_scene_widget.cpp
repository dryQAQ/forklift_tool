#include "ant_ui/perception/perception_scene_widget.h"

#include "ant_ui/view/stl_mesh.h"

#include <QFileInfo>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLShader>
#include <QPainter>
#include <QPainterPath>
#include <QVector4D>
#include <QWheelEvent>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <limits>

namespace ant_ui
{
namespace perception
{
namespace
{

constexpr int kVertexFloats = 7;

struct Color
{
  float r{1.0f};
  float g{1.0f};
  float b{1.0f};
  float a{1.0f};
};

void putVertex(QVector<float>* out, const QVector3D& point, const Color& color)
{
  out->append(point.x());
  out->append(point.y());
  out->append(point.z());
  out->append(color.r);
  out->append(color.g);
  out->append(color.b);
  out->append(color.a);
}

void putLine(QVector<float>* out, const QVector3D& from, const QVector3D& to,
             const Color& color)
{
  putVertex(out, from, color);
  putVertex(out, to, color);
}

void putTriangle(QVector<float>* out, const QVector3D& a, const QVector3D& b,
                 const QVector3D& c, const Color& color)
{
  putVertex(out, a, color);
  putVertex(out, b, color);
  putVertex(out, c, color);
}

void putQuad(QVector<float>* out, const QVector3D& a, const QVector3D& b,
             const QVector3D& c, const QVector3D& d, const Color& color)
{
  putTriangle(out, a, b, c, color);
  putTriangle(out, a, c, d, color);
}

void putBox(QVector<float>* edges, QVector<float>* faces, const QVector3D& center,
            double length, double width, double height, const Color& edgeColor,
            const Color& faceColor)
{
  if (length <= 0.0 || width <= 0.0 || height <= 0.0)
  {
    return;
  }
  const float hx = static_cast<float>(length * 0.5);
  const float hy = static_cast<float>(width * 0.5);
  const float hz = static_cast<float>(height * 0.5);
  const float x = center.x();
  const float y = center.y();
  const float z = center.z();
  const QVector3D p[8] = {
      QVector3D(x - hx, y - hy, z - hz), QVector3D(x + hx, y - hy, z - hz),
      QVector3D(x + hx, y - hy, z + hz), QVector3D(x - hx, y - hy, z + hz),
      QVector3D(x - hx, y + hy, z - hz), QVector3D(x + hx, y + hy, z - hz),
      QVector3D(x + hx, y + hy, z + hz), QVector3D(x - hx, y + hy, z + hz),
  };
  static const int edgePairs[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
                                       {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
  for (const auto& pair : edgePairs)
  {
    putLine(edges, p[pair[0]], p[pair[1]], edgeColor);
  }
  // 底面、顶面、前后面和左右面；即使前面透明，也会写深度，线框因此保持清晰。
  putQuad(faces, p[0], p[1], p[2], p[3], faceColor);
  putQuad(faces, p[4], p[7], p[6], p[5], faceColor);
  putQuad(faces, p[0], p[4], p[5], p[1], faceColor);
  putQuad(faces, p[3], p[2], p[6], p[7], faceColor);
  putQuad(faces, p[0], p[3], p[7], p[4], faceColor);
  putQuad(faces, p[1], p[5], p[6], p[2], faceColor);
}

Color faceFor(const Color& color, float alpha)
{
  Color face = color;
  face.a = alpha;
  return face;
}

}  // namespace

PerceptionSceneWidget::PerceptionSceneWidget(QWidget* parent)
  : QOpenGLWidget(parent)
{
  setMinimumSize(320, 240);
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  setToolTip(QStringLiteral("左键旋转（俯视时平移），右键/中键平移，滚轮缩放，双击复位"));
  // 设置面板里已有 QOpenGLWidget 的画布；这个视图不透明，背景完全由自己的场景决定。
  setUpdateBehavior(QOpenGLWidget::NoPartialUpdate);
}

PerceptionSceneWidget::~PerceptionSceneWidget()
{
  if (context() != nullptr)
  {
    makeCurrent();
    releaseGl();
    doneCurrent();
  }
}

bool PerceptionSceneWidget::ensureProgram()
{
  if (program_ != nullptr)
  {
    return true;
  }
  program_ = new QOpenGLShaderProgram(this);
  static const char* vertexSource =
      "#version 330 core\n"
      "layout(location = 0) in vec3 aPos;\n"
      "layout(location = 1) in vec4 aColor;\n"
      "uniform mat4 uMvp;\n"
      "uniform float uPointSize;\n"
      "out vec4 vColor;\n"
      "void main() {\n"
      "  gl_Position = uMvp * vec4(aPos, 1.0);\n"
      "  gl_PointSize = uPointSize;\n"
      "  vColor = aColor;\n"
      "}\n";
  static const char* fragmentSource =
      "#version 330 core\n"
      "in vec4 vColor;\n"
      "out vec4 FragColor;\n"
      "void main() { FragColor = vColor; }\n";
  if (!program_->addShaderFromSourceCode(QOpenGLShader::Vertex, vertexSource) ||
      !program_->addShaderFromSourceCode(QOpenGLShader::Fragment, fragmentSource) ||
      !program_->link())
  {
    glMessage_ = QStringLiteral("感知视图着色器创建失败：%1").arg(program_->log().trimmed());
    delete program_;
    program_ = nullptr;
    return false;
  }
  return true;
}

void PerceptionSceneWidget::initializeGL()
{
  glReady_ = false;
  glMessage_.clear();
  if (!initializeOpenGLFunctions())
  {
    glMessage_ = QStringLiteral("当前显卡/驱动不支持 OpenGL 3.3 Core，感知三维视图不可用");
    emit renderInfoChanged();
    return;
  }
  const GLubyte* version = glGetString(GL_VERSION);
  if (!ensureProgram())
  {
    emit renderInfoChanged();
    return;
  }
  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LEQUAL);
  glDisable(GL_CULL_FACE);
  glReady_ = true;
  geometryDirty_ = true;
  cloudDirty_ = true;
  vehicleGeometryDirty_ = true;
  glMessage_ = version != nullptr ? QString::fromLatin1(reinterpret_cast<const char*>(version))
                                  : QString();
  emit renderInfoChanged();
}

void PerceptionSceneWidget::resizeGL(int, int)
{
  update();
}

void PerceptionSceneWidget::releaseGl()
{
  for (const auto& batch : liveBatches_)
  {
    glDeleteBuffers(1, &batch.vbo);
    glDeleteVertexArrays(1, &batch.vao);
  }
  liveBatches_.clear();
  const unsigned int vaos[] = {lines_.vao, fills_.vao, intrusionPoints_.vao,
                               calibrationPoints_.vao, vehicleMesh_.vao};
  for (unsigned int vao : vaos)
  {
    if (vao != 0)
    {
      glDeleteVertexArrays(1, &vao);
    }
  }
  const unsigned int vbos[] = {lines_.vbo, fills_.vbo, intrusionPoints_.vbo,
                               calibrationPoints_.vbo, vehicleMesh_.vbo};
  for (unsigned int vbo : vbos)
  {
    if (vbo != 0)
    {
      glDeleteBuffers(1, &vbo);
    }
  }
  lines_ = Batch();
  fills_ = Batch();
  intrusionPoints_ = Batch();
  calibrationPoints_ = Batch();
  vehicleMesh_ = Batch();
  delete program_;
  program_ = nullptr;
}

void PerceptionSceneWidget::uploadBatch(Batch* batch, const QVector<float>& data)
{
  if (batch == nullptr)
  {
    return;
  }
  batch->vertices = data.size() / kVertexFloats;
  if (batch->vertices == 0)
  {
    return;
  }
  if (!glReady_ || program_ == nullptr)
  {
    return;
  }
  if (batch->vao == 0)
  {
    glGenVertexArrays(1, &batch->vao);
    glGenBuffers(1, &batch->vbo);
    glBindVertexArray(batch->vao);
    glBindBuffer(GL_ARRAY_BUFFER, batch->vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, kVertexFloats * sizeof(float),
                          reinterpret_cast<const void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, kVertexFloats * sizeof(float),
                          reinterpret_cast<const void*>(3 * sizeof(float)));
  }
  glBindVertexArray(batch->vao);
  glBindBuffer(GL_ARRAY_BUFFER, batch->vbo);
  glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size() * sizeof(float)),
               data.constData(), GL_DYNAMIC_DRAW);
  glBindVertexArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void PerceptionSceneWidget::drawBatch(const Batch& batch, unsigned int mode)
{
  if (batch.vertices <= 0 || batch.vao == 0)
  {
    return;
  }
  glBindVertexArray(batch.vao);
  glDrawArrays(static_cast<GLenum>(mode), 0, batch.vertices);
  glBindVertexArray(0);
}

void PerceptionSceneWidget::rebuildGrid(QVector<float>* lines) const
{
  const int half = 5;
  for (int i = -half; i <= half; ++i)
  {
    const bool boundary = std::abs(i) == half;
    const Color gridColor = boundary ? Color{0.43f, 0.53f, 0.63f, 0.62f}
                                     : Color{0.28f, 0.36f, 0.45f, 0.58f};
    putLine(lines, QVector3D(-half, i, 0.0f), QVector3D(half, i, 0.0f), gridColor);
    putLine(lines, QVector3D(i, -half, 0.0f), QVector3D(i, half, 0.0f), gridColor);
  }
  // 保留 base_link 原点处的三轴指示，便于在三维视图中确认方向。
  putLine(lines, QVector3D(0.0f, 0.0f, 0.01f), QVector3D(1.4f, 0.0f, 0.01f),
          Color{0.96f, 0.39f, 0.35f, 0.95f});
  putLine(lines, QVector3D(0.0f, 0.0f, 0.01f), QVector3D(0.0f, 1.0f, 0.01f),
          Color{0.40f, 0.84f, 0.54f, 0.95f});
  putLine(lines, QVector3D(0.0f, 0.0f, 0.01f), QVector3D(0.0f, 0.0f, 1.0f),
          Color{0.36f, 0.62f, 0.98f, 0.95f});
}

void PerceptionSceneWidget::rebuildGeometry()
{
  QVector<float> lineData;
  QVector<float> fillData;
  lineData.reserve(6000);
  fillData.reserve(4000);
  rebuildGrid(&lineData);

  for (const DirectionSpec& direction : config_.directions)
  {
    if (!direction.enabled)
    {
      continue;
    }
    for (const RegionGroupSpec& group : direction.groups)
    {
      if (!group.enabled)
      {
        continue;
      }
      const bool selected = direction.id == selectedDirection_ && group.id == selectedGroup_;
      const Color decel{0.99f, 0.66f, 0.24f, 0.98f};
      const Color stop{0.98f, 0.34f, 0.31f, 0.99f};
      // 有真实车体模型时降低大面积填充，避免把模型盖成一层雾；线框和选中态保持清晰。
      const float fillAlpha = selected ? 0.29f : (hasVehicleModel() ? 0.055f : 0.13f);
      if (showZones_)
      {
        for (const BoxSpec& box : group.decelBoxes)
        {
          if (box.enabled)
          {
            putBox(&lineData, &fillData,
                   QVector3D(static_cast<float>(box.centerX), static_cast<float>(box.centerY),
                             static_cast<float>(box.centerZ)),
                   box.length, box.width, box.height, decel, faceFor(decel, fillAlpha));
          }
        }
        for (const BoxSpec& box : group.stopBoxes)
        {
          if (box.enabled)
          {
            putBox(&lineData, &fillData,
                   QVector3D(static_cast<float>(box.centerX), static_cast<float>(box.centerY),
                             static_cast<float>(box.centerZ)),
                   box.length, box.width, box.height, stop, faceFor(stop, fillAlpha));
          }
        }
      }
    }
  }

  if (showRoute_ && config_.route.enabled)
  {
    const Color routeDecel{0.28f, 0.73f, 0.98f, 0.95f};
    const Color routeStop{0.68f, 0.53f, 0.98f, 0.98f};
    const RouteZoneSpec* zones[] = {&config_.route.decelZone, &config_.route.stopZone};
    const Color colors[] = {routeDecel, routeStop};
    for (int z = 0; z < 2; ++z)
    {
      if (!zones[z]->enabled)
      {
        continue;
      }
      for (const BoxSpec& box : zones[z]->boxes)
      {
        if (box.enabled)
        {
          putBox(&lineData, &fillData,
                 QVector3D(static_cast<float>(box.centerX), static_cast<float>(box.centerY),
                           static_cast<float>(box.centerZ)),
                 box.length, box.width, box.height, colors[z], faceFor(colors[z], hasVehicleModel() ? 0.055f : 0.13f));
        }
      }
    }
  }

  // 未导入车体模型时不绘制白色占位框和车头方向箭头，避免遮挡真实感知数据；
  // base_link 坐标轴仍由 rebuildGrid() 保留。
  uploadBatch(&lines_, lineData);
  uploadBatch(&fills_, fillData);
  geometryDirty_ = false;
}

void PerceptionSceneWidget::setLiveClouds(const QHash<QString, QVector<Point3f>>& clouds,
                                          bool intrusion)
{
  if (liveClouds_.isEmpty() && clouds.isEmpty()) return;
  liveCount_ = 0;
  for (auto it = clouds.cbegin(); it != clouds.cend(); ++it)
  {
    liveCount_ += it.value().size();
    const auto old = liveClouds_.constFind(it.key());
    if (old == liveClouds_.cend() || old.value().constData() != it.value().constData())
      liveBatches_[it.key()].vertices = 0;
  }
  liveIntrusion_ = intrusion;
  liveClouds_ = clouds;
  // 隐藏页不会收到 paintGL，关掉显示时也应立即释放显存。
  if (clouds.isEmpty() && !isVisible() && glReady_ && context() && context()->isValid())
  {
    makeCurrent();
    rebuildLiveGeometry();
    doneCurrent();
  }
  cloudDirty_ = true;
  update();
}

void PerceptionSceneWidget::rebuildLiveGeometry()
{
  for (auto it = liveBatches_.begin(); it != liveBatches_.end();)
  {
    const auto current = liveClouds_.constFind(it.key());
    if (current != liveClouds_.cend() && !current.value().isEmpty()) { ++it; continue; }
    glDeleteBuffers(1, &it.value().vbo);
    glDeleteVertexArrays(1, &it.value().vao);
    it = liveBatches_.erase(it);
  }
  for (auto it = liveClouds_.cbegin(); it != liveClouds_.cend(); ++it)
  {
    const auto& points = it.value();
    if (points.isEmpty()) continue;
    auto& batch = liveBatches_[it.key()];
    if (batch.vertices != 0) continue;
    if (batch.vao == 0)
    {
      glGenVertexArrays(1, &batch.vao);
      glGenBuffers(1, &batch.vbo);
      glBindVertexArray(batch.vao);
      glBindBuffer(GL_ARRAY_BUFFER, batch.vbo);
      glEnableVertexAttribArray(0);
      glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Point3f), nullptr);
      glBindVertexArray(0);
    }
    // 每个话题只更新自己的 XYZ，整批共享颜色，不在 GUI 线程扩展每个点。
    glBindBuffer(GL_ARRAY_BUFFER, batch.vbo);
    glBufferData(GL_ARRAY_BUFFER, points.size() * sizeof(Point3f), points.constData(), GL_STREAM_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    batch.vertices = points.size();
  }
}

void PerceptionSceneWidget::rebuildCloudGeometry()
{
  QVector<float> intrusion;
  QVector<float> calibration;
  intrusion.reserve(intrusionCloud_.size() * kVertexFloats);
  calibration.reserve(calibrationCloud_.size() * kVertexFloats);
  const Color intrusionColor{1.0f, 0.72f, 0.29f, 0.94f};
  const Color calibrationColor{0.31f, 0.83f, 0.96f, 0.94f};
  for (const Point3f& point : intrusionCloud_)
  {
    if (std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z))
    {
      putVertex(&intrusion, QVector3D(point.x, point.y, point.z), intrusionColor);
    }
  }
  for (const Point3f& point : calibrationCloud_)
  {
    if (std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z))
    {
      putVertex(&calibration, QVector3D(point.x, point.y, point.z), calibrationColor);
    }
  }
  uploadBatch(&intrusionPoints_, intrusion);
  uploadBatch(&calibrationPoints_, calibration);
  cloudDirty_ = false;
}

QMatrix4x4 PerceptionSceneWidget::viewProjection() const
{
  const float width = static_cast<float>(qMax(1, this->width()));
  const float height = static_cast<float>(qMax(1, this->height()));
  const float aspect = width / height;
  QMatrix4x4 projection;
  QMatrix4x4 view;
  if (topView_)
  {
    projection.ortho(-orthoHalfHeight_ * aspect, orthoHalfHeight_ * aspect,
                     -orthoHalfHeight_, orthoHalfHeight_, 0.1f, 120.0f);
    QVector3D eye = target_;
    eye.setZ(target_.z() + 50.0f);
    view.lookAt(eye, target_, QVector3D(1.0f, 0.0f, 0.0f));
  }
  else
  {
    projection.perspective(42.0f, aspect, 0.08f, 300.0f);
    const float yaw = qDegreesToRadians(yawDeg_);
    const float pitch = qDegreesToRadians(pitchDeg_);
    const QVector3D direction(std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw),
                              std::sin(pitch));
    const QVector3D eye = target_ + direction * distance_;
    view.lookAt(eye, target_, QVector3D(0.0f, 0.0f, 1.0f));
  }
  return projection * view;
}

QVector3D PerceptionSceneWidget::sceneCenter() const
{
  return QVector3D(0.25f, 0.0f, 0.65f);
}

void PerceptionSceneWidget::fitCamera()
{
  target_ = sceneCenter();
  yawDeg_ = 38.0f;
  pitchDeg_ = 32.0f;
  distance_ = 9.0f;
  orthoHalfHeight_ = 5.6f;
  cameraInitialized_ = true;
}

void PerceptionSceneWidget::resetView()
{
  fitCamera();
  update();
}

void PerceptionSceneWidget::setTopView(bool topView)
{
  if (topView_ == topView)
  {
    return;
  }
  topView_ = topView;
  if (topView_)
  {
    // 从三维切到俯视时仍保持观察中心，只重置俯视朝向。
    yawDeg_ = 0.0f;
    pitchDeg_ = 90.0f;
    orthoHalfHeight_ = 5.6f;
  }
  else
  {
    yawDeg_ = 38.0f;
    pitchDeg_ = 32.0f;
    distance_ = 9.0f;
  }
  update();
}

void PerceptionSceneWidget::panByPixels(const QPoint& delta)
{
  if (delta.isNull())
  {
    return;
  }
  const float height = static_cast<float>(qMax(1, this->height()));
  if (topView_)
  {
    const float scale = (2.0f * orthoHalfHeight_) / height;
    target_.setX(qBound(-8.0f, target_.x() + delta.y() * scale, 8.0f));
    target_.setY(qBound(-8.0f, target_.y() + delta.x() * scale, 8.0f));
    return;
  }
  const float scale =
      (2.0f * distance_ * std::tan(qDegreesToRadians(21.0f))) / height;
  const float yaw = qDegreesToRadians(yawDeg_);
  const float pitch = qDegreesToRadians(pitchDeg_);
  const QVector3D direction(std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw),
                            std::sin(pitch));
  const QVector3D forward = -direction;
  const QVector3D right =
      QVector3D::crossProduct(forward, QVector3D(0.0f, 0.0f, 1.0f)).normalized();
  const QVector3D up = QVector3D::crossProduct(right, forward).normalized();
  target_ += (-right * (delta.x() * scale) + up * (delta.y() * scale));
  target_.setX(qBound(-8.0f, target_.x(), 8.0f));
  target_.setY(qBound(-8.0f, target_.y(), 8.0f));
}

void PerceptionSceneWidget::paintGL()
{
  if (!glReady_)
  {
    QPainter painter(this);
    painter.fillRect(rect(), QColor(16, 24, 34));
    painter.setPen(QColor(196, 208, 220));
    painter.setFont(QFont(QStringLiteral("Microsoft YaHei"), 10));
    painter.drawText(rect().adjusted(24, 24, -24, -24), Qt::AlignCenter | Qt::TextWordWrap,
                     glMessage_.isEmpty()
                         ? QStringLiteral("OpenGL 3.3 Core 感知视图不可用")
                         : glMessage_);
    return;
  }
  const qreal dpr = devicePixelRatioF();
  glViewport(0, 0, static_cast<int>(width() * dpr), static_cast<int>(height() * dpr));
  glClearColor(0.055f, 0.082f, 0.115f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glEnable(GL_DEPTH_TEST);
  glDepthMask(GL_TRUE);
  glDisable(GL_CULL_FACE);
  if (geometryDirty_)
  {
    rebuildGeometry();
  }
  if (cloudDirty_)
  {
    rebuildCloudGeometry();
    rebuildLiveGeometry();
  }
  if (vehicleGeometryDirty_)
  {
    rebuildVehicleGeometry();
  }

  program_->bind();
  const QMatrix4x4 mvp = viewProjection();
  program_->setUniformValue(program_->uniformLocation(QStringLiteral("uMvp")), mvp);

  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glDepthMask(GL_FALSE);
  drawBatch(fills_, GL_TRIANGLES);
  glDepthMask(GL_TRUE);
  // 真实车体模型写入深度，成为主视图中的实体；线框/点云仍由深度测试保持前后关系。
  drawBatch(vehicleMesh_, GL_TRIANGLES);
  glDisable(GL_BLEND);

  glLineWidth(1.0f);
  drawBatch(lines_, GL_LINES);

  if ((showIntrusionCloud_ && intrusionPointCount() > 0) ||
      (showCalibrationCloud_ && calibrationPointCount() > 0))
  {
    glEnable(GL_BLEND);
    glEnable(GL_PROGRAM_POINT_SIZE);
    program_->setUniformValue(program_->uniformLocation(QStringLiteral("uPointSize")),
                              static_cast<float>(3.0 * dpr));
    if (showCalibrationCloud_)
    {
      drawBatch(calibrationPoints_, GL_POINTS);
    }
    if (showIntrusionCloud_)
    {
      drawBatch(intrusionPoints_, GL_POINTS);
    }
    if (liveIntrusion_ ? showIntrusionCloud_ : showCalibrationCloud_)
    {
      if (liveIntrusion_) program_->setAttributeValue(1, 1.0f, 0.72f, 0.29f, 0.94f);
      else program_->setAttributeValue(1, 0.31f, 0.83f, 0.96f, 0.94f);
      for (const auto& batch : liveBatches_) drawBatch(batch, GL_POINTS);
    }
    glDisable(GL_PROGRAM_POINT_SIZE);
    glDisable(GL_BLEND);
  }
  program_->release();

  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);
  QFont font(QStringLiteral("Microsoft YaHei"));
  font.setPixelSize(11);
  painter.setFont(font);
  const QRectF infoRect(14.0, 14.0, 208.0, 98.0);
  QPainterPath path;
  path.addRoundedRect(infoRect, 7.0, 7.0);
  painter.fillPath(path, QColor(9, 16, 24, 214));
  painter.setPen(QPen(QColor(74, 96, 119), 1.0));
  painter.drawPath(path);
  painter.setPen(QColor(221, 232, 243));
  painter.drawText(QPointF(25.0, 32.0),
                   QStringLiteral("%1 · base_link").arg(topView_ ? QStringLiteral("俯视")
                                                                 : QStringLiteral("三维")));
  if (hasVehicleModel())
    painter.drawText(QPointF(25.0, 50.0), QStringLiteral("车体模型 · %1").arg(vehicleModelName_));
  else
    painter.drawText(QPointF(25.0, 50.0), QStringLiteral("车体模型 · 未导入 STL"));
  painter.setPen(QColor(144, 163, 182));
  painter.drawText(QPointF(25.0, 67.0), QStringLiteral("1 格 = 1 m · 边界 ±5 m"));
  int legendX = 25;
  const struct
  {
    QColor color;
    QString text;
  } legend[] = {
      {QColor(252, 169, 62), QStringLiteral("减速")},
      {QColor(250, 87, 79), QStringLiteral("停车")},
      {QColor(72, 186, 250), QStringLiteral("路线")},
  };
  for (const auto& item : legend)
  {
    painter.fillRect(QRectF(legendX, 79.0, 9.0, 9.0), item.color);
    painter.setPen(QColor(174, 190, 205));
    painter.drawText(QPointF(legendX + 14.0, 88.0), item.text);
    legendX += 51;
  }
  painter.setPen(QColor(116, 138, 158));
  painter.drawText(QPointF(25.0, 106.0), QStringLiteral("侵入 %1 点 · 标定 %2 点")
                                          .arg(showIntrusionCloud_ ? intrusionPointCount() : 0)
                                          .arg(showCalibrationCloud_ ? calibrationPointCount() : 0));

  // base_link 坐标原点圆点与轴向标签用屏幕投影绘制，保证在网格和点云之上始终可辨。
  auto projectToWidget = [this, &mvp](const QVector3D& point, QPointF* out) {
    const QVector4D clip = mvp * QVector4D(point, 1.0f);
    if (clip.w() <= 0.0001f) return false;
    out->setX((clip.x() / clip.w() + 1.0f) * 0.5f * width());
    out->setY((1.0f - clip.y() / clip.w()) * 0.5f * height());
    return true;
  };
  QFont axisFont(QStringLiteral("Microsoft YaHei"));
  axisFont.setPixelSize(13);
  axisFont.setBold(true);
  painter.setFont(axisFont);
  const struct
  {
    QVector3D point;
    QColor color;
    QString text;
  } axisLabels[] = {{{1.46f, 0.0f, 0.02f}, QColor(255, 118, 111), QStringLiteral("X")},
                     {{0.0f, 1.04f, 0.02f}, QColor(111, 225, 157), QStringLiteral("Y")},
                     {{0.0f, 0.0f, 1.04f}, QColor(111, 170, 255), QStringLiteral("Z")}};
  for (const auto& axis : axisLabels)
  {
    QPointF point;
    if (!projectToWidget(axis.point, &point)) continue;
    if (point.x() < 0.0 || point.y() < 0.0 || point.x() > width() || point.y() > height())
      continue;
    painter.setPen(axis.color);
    painter.drawText(point + QPointF(3.0, -3.0), axis.text);
  }
  QPointF origin;
  if (projectToWidget(QVector3D(0.0f, 0.0f, 0.0f), &origin))
  {
    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(95, 221, 255));
    painter.drawEllipse(origin, 4.0, 4.0);
    painter.restore();
  }
}

void PerceptionSceneWidget::setConfig(const PerceptionConfig& config)
{
  config_ = config;
  geometryDirty_ = true;
  if (!cameraInitialized_)
  {
    fitCamera();
  }
  update();
}

void PerceptionSceneWidget::setIntrusionCloud(const QVector<Point3f>& points)
{
  intrusionCloud_ = points;
  cloudDirty_ = true;
  update();
  emit renderInfoChanged();
}

void PerceptionSceneWidget::setCalibrationCloud(const QVector<Point3f>& points)
{
  calibrationCloud_ = points;
  cloudDirty_ = true;
  update();
  emit renderInfoChanged();
}

void PerceptionSceneWidget::clearIntrusionCloud()
{
  if (intrusionCloud_.isEmpty())
  {
    return;
  }
  intrusionCloud_.clear();
  cloudDirty_ = true;
  update();
  emit renderInfoChanged();
}

void PerceptionSceneWidget::clearCalibrationCloud()
{
  if (calibrationCloud_.isEmpty())
  {
    return;
  }
  calibrationCloud_.clear();
  cloudDirty_ = true;
  update();
  emit renderInfoChanged();
}

void PerceptionSceneWidget::setShowZones(bool show)
{
  if (showZones_ == show)
  {
    return;
  }
  showZones_ = show;
  geometryDirty_ = true;
  update();
}

void PerceptionSceneWidget::setShowRoute(bool show)
{
  if (showRoute_ == show)
  {
    return;
  }
  showRoute_ = show;
  geometryDirty_ = true;
  update();
}

void PerceptionSceneWidget::setShowIntrusionCloud(bool show)
{
  if (showIntrusionCloud_ == show) return;
  showIntrusionCloud_ = show;
  update();
}

void PerceptionSceneWidget::setShowCalibrationCloud(bool show)
{
  if (showCalibrationCloud_ == show) return;
  showCalibrationCloud_ = show;
  update();
}

void PerceptionSceneWidget::setSelection(const QString& directionId, const QString& groupId)
{
  if (selectedDirection_ == directionId && selectedGroup_ == groupId)
  {
    return;
  }
  selectedDirection_ = directionId;
  selectedGroup_ = groupId;
  geometryDirty_ = true;
  update();
}

bool PerceptionSceneWidget::loadVehicleModelFile(const QString& path, QString* error,
                                                  const QString& displayName)
{
  const view::StlLoadResult loaded = view::loadStlFile(path);
  if (!loaded.ok || loaded.mesh.isEmpty())
  {
    if (error != nullptr)
    {
      *error = loaded.ok ? QStringLiteral("车体模型没有有效三角面") : loaded.error;
    }
    return false;
  }

  view::VehicleModelAdjust adjust;
  const QMatrix4x4 transform =
      view::vehicleModelMatrix(loaded.mesh, adjust, 0.0, 0.0, 0.0);
  const int vertexCount = loaded.mesh.vertexCount();
  QVector<QVector3D> points;
  points.reserve(vertexCount);
  for (int i = 0; i < vertexCount; ++i)
  {
    const float* source = loaded.mesh.vertices.data() + i * 6;
    points.append(transform.map(QVector3D(source[0], source[1], source[2])));
  }

  QVector<float> fill;
  fill.reserve(static_cast<int>(loaded.mesh.indices.size()) * kVertexFloats);
  const QVector3D light = QVector3D(0.35f, -0.55f, 0.76f).normalized();
  const auto& indices = loaded.mesh.indices;
  for (std::size_t i = 0; i + 2 < indices.size(); i += 3)
  {
    if (indices[i] >= static_cast<std::size_t>(vertexCount) ||
        indices[i + 1] >= static_cast<std::size_t>(vertexCount) ||
        indices[i + 2] >= static_cast<std::size_t>(vertexCount))
      continue;
    const QVector3D a = points.at(static_cast<int>(indices[i]));
    const QVector3D b = points.at(static_cast<int>(indices[i + 1]));
    const QVector3D c = points.at(static_cast<int>(indices[i + 2]));
    const QVector3D normal = QVector3D::crossProduct(b - a, c - a);
    const float lambert =
        normal.lengthSquared() > 1e-20f
            ? std::abs(QVector3D::dotProduct(normal.normalized(), light))
            : 0.0f;
    const float shade = 0.66f + 0.30f * lambert;
    const Color color{0.94f * shade, 0.18f * shade, 0.18f * shade, 0.97f};
    putTriangle(&fill, a, b, c, color);
  }
  if (fill.isEmpty())
  {
    if (error != nullptr) *error = QStringLiteral("车体模型没有有效三角面");
    return false;
  }

  vehicleMeshFill_ = fill;
  vehicleModelTriangleCount_ = fill.size() / (kVertexFloats * 3);
  vehicleModelName_ = displayName.trimmed().isEmpty() ? QFileInfo(path).fileName()
                                                       : displayName.trimmed();
  // 防护框的填充透明度取决于 hasVehicleModel()；模型切换后必须重建
  // lines_/fills_，让已显示区域的填充强度随真实模型加载或清除而更新。
  geometryDirty_ = true;
  vehicleGeometryDirty_ = true;
  update();
  return true;
}

void PerceptionSceneWidget::clearVehicleModel()
{
  if (vehicleMeshFill_.isEmpty() && vehicleModelName_.isEmpty()) return;
  vehicleMeshFill_.clear();
  vehicleModelTriangleCount_ = 0;
  vehicleModelName_.clear();
  geometryDirty_ = true;
  vehicleGeometryDirty_ = true;
  update();
}

void PerceptionSceneWidget::rebuildVehicleGeometry()
{
  uploadBatch(&vehicleMesh_, vehicleMeshFill_);
  vehicleGeometryDirty_ = false;
}

void PerceptionSceneWidget::mousePressEvent(QMouseEvent* event)
{
  if (event->button() == Qt::LeftButton || event->button() == Qt::RightButton ||
      event->button() == Qt::MiddleButton)
  {
    mousePressed_ = true;
    mouseMoved_ = false;
    dragButton_ = event->button();
    pressPosition_ = event->pos();
    lastPosition_ = event->pos();
    setFocus();
    event->accept();
    return;
  }
  QOpenGLWidget::mousePressEvent(event);
}

void PerceptionSceneWidget::mouseMoveEvent(QMouseEvent* event)
{
  if (!mousePressed_)
  {
    QOpenGLWidget::mouseMoveEvent(event);
    return;
  }
  if ((event->pos() - pressPosition_).manhattanLength() > 2)
  {
    mouseMoved_ = true;
  }
  const QPoint delta = event->pos() - lastPosition_;
  lastPosition_ = event->pos();
  if (mouseMoved_)
  {
    if (dragButton_ == Qt::LeftButton && !topView_)
    {
      yawDeg_ += delta.x() * 0.36f;
      pitchDeg_ = qBound(7.0f, pitchDeg_ - delta.y() * 0.25f, 85.0f);
    }
    else
    {
      panByPixels(delta);
    }
    update();
  }
  event->accept();
}

void PerceptionSceneWidget::pickBox(const QPoint& position)
{
  if (!glReady_ || width() < 1 || height() < 1) return;
  bool invertible = false;
  const QMatrix4x4 inverse = viewProjection().inverted(&invertible);
  if (!invertible) return;
  const float x = 2.0f * position.x() / width() - 1.0f;
  const float y = 1.0f - 2.0f * position.y() / height();
  const QVector3D start = (inverse * QVector4D(x, y, -1, 1)).toVector3DAffine();
  const QVector3D end = (inverse * QVector4D(x, y, 1, 1)).toVector3DAffine();
  const QVector3D ray = end - start;
  float closest = std::numeric_limits<float>::infinity();
  QString directionId, groupId, boxId;
  int routeIndex = -1;
  const auto hits = [&](const BoxSpec& box) {
    if (!box.enabled) return false;
    const float center[] = {float(box.centerX), float(box.centerY), float(box.centerZ)};
    const float half[] = {float(box.length / 2), float(box.width / 2), float(box.height / 2)};
    float first = 0.0f, last = 1.0f;
    for (int axis = 0; axis < 3; ++axis)
    {
      const float lower = center[axis] - half[axis];
      const float upper = center[axis] + half[axis];
      if (qAbs(ray[axis]) < 0.000001f)
      {
        if (start[axis] < lower || start[axis] > upper) return false;
        continue;
      }
      const float a = (lower - start[axis]) / ray[axis];
      const float b = (upper - start[axis]) / ray[axis];
      first = qMax(first, qMin(a, b));
      last = qMin(last, qMax(a, b));
      if (first > last) return false;
    }
    // Keep the first result when boxes have identical front faces.
    if (first >= closest) return false;
    closest = first;
    return true;
  };
  if (showZones_)
  {
    for (const auto& direction : config_.directions)
    {
      if (!direction.enabled) continue;
      for (const auto& group : direction.groups)
      {
        if (!group.enabled) continue;
        for (const auto* boxes : {&group.decelBoxes, &group.stopBoxes})
        {
          for (const auto& box : *boxes)
          {
            if (!hits(box)) continue;
            directionId = direction.id;
            groupId = group.id;
            boxId = box.id;
          }
        }
      }
    }
  }
  if (showRoute_ && config_.route.enabled)
  {
    const RouteZoneSpec* zones[] = {&config_.route.stopZone, &config_.route.decelZone};
    for (int i = 0; i < 2; ++i)
    {
      if (!zones[i]->enabled) continue;
      for (const auto& box : zones[i]->boxes)
      {
        if (hits(box)) routeIndex = i;
      }
    }
  }
  if (routeIndex >= 0) emit routeZonePicked(routeIndex == 1);
  else if (!directionId.isEmpty()) emit protectionBoxPicked(directionId, groupId, boxId);
}

void PerceptionSceneWidget::mouseReleaseEvent(QMouseEvent* event)
{
  if (mousePressed_ && event->button() == dragButton_)
  {
    const bool pick = dragButton_ == Qt::LeftButton && !mouseMoved_;
    mousePressed_ = false;
    dragButton_ = Qt::NoButton;
    if (pick) pickBox(event->pos());
    event->accept();
    return;
  }
  QOpenGLWidget::mouseReleaseEvent(event);
}

void PerceptionSceneWidget::mouseDoubleClickEvent(QMouseEvent* event)
{
  if (event->button() == Qt::LeftButton)
  {
    resetView();
    event->accept();
    return;
  }
  QOpenGLWidget::mouseDoubleClickEvent(event);
}

void PerceptionSceneWidget::wheelEvent(QWheelEvent* event)
{
  const int steps = event->angleDelta().y() / 120;
  if (steps == 0)
  {
    event->ignore();
    return;
  }
  const float factor = std::pow(1.15f, -steps);
  if (topView_)
  {
    orthoHalfHeight_ = qBound(0.6f, orthoHalfHeight_ * factor, 28.0f);
  }
  else
  {
    distance_ = qBound(1.2f, distance_ * factor, 55.0f);
  }
  update();
  event->accept();
}

}  // namespace perception
}  // namespace ant_ui
