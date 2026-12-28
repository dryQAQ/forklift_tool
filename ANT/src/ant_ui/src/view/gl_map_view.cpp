#include "ant_ui/view/gl_map_view.h"

#include "ant_ui/storage/config_store.h"
#include "ant_ui/view/font_settings.h"
#include "ant_ui/view/line_geometry.h"
#include "ant_ui/view/stl_mesh.h"
#include "ant_ui/view/text_layout.h"
#include "ant_ui/view/vehicle_image.h"
#include "ant_ui/view/viewport_export_plan.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QFont>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLFramebufferObject>
#include <QOpenGLPaintDevice>
#include <QOpenGLShaderProgram>
#include <QPainter>
#include <QPainterPath>
#include <QPair>
#include <QQuaternion>
#include <QSet>
#include <QSurfaceFormat>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <optional>

namespace ant_ui
{
namespace view
{
namespace
{

// MSVC 默认不定义 M_PI（需 _USE_MATH_DEFINES），这里用自己的常量。
constexpr float kPi = 3.14159265358979323846f;

constexpr int kMeshStride = 6;   // xyz + normal
constexpr int kFlatStride = 7;   // xyz + rgba

// 箭头低于这个屏幕尺寸就不画：缩到全景时箭头会退化成线上的噪点。
constexpr double kMinArrowHeadPixels = 3.0;
constexpr double kMinArrowLengthPixels = 6.0;
constexpr int kInstanceStride = 20;  // mat4 + rgba

/**
 * @brief 画布 MSAA 档位（QOpenGLWidget 自身 FBO 与离屏导出 FBO 共用）。
 *
 * QOpenGLWidget 会把请求格式里的 samples 从上下文格式里清掉（它渲染到 FBO，
 * 不需要多采样窗口），样本数只保留下来用于自己的 FBO。因此离屏导出必须用这个
 * 常量显式请求，不能读 context->format().samples()（恒为 0）。
 * QOpenGLFramebufferObject 会按 GL_MAX_SAMPLES 自动截断，无需自己再夹。
 */
constexpr int kCanvasMsaaSamples = 4;

/**
 * @brief Alt+左键平面旋转的灵敏度（度/像素）。
 *
 * 与透视视图左键拖动的 yaw 灵敏度（0.4°/px）保持一致：拖右 → 顺时针。
 */
constexpr double kPlaneRotateDegreesPerPixel = 0.4;

/**
 * @brief 松手时把接近 0° 的平面旋转吸附回正（度）。
 *
 * 0.4°/px 的手感下 2~3 px 就会离开 0°，而 hasPlaneRotation 的判据是 1e-9：
 * 不吸附的话标尺会长期停在"差一点点 0°"的倾斜状态，用户无法靠拖动精确归零。
 */
constexpr double kPlaneRotationSnapDegrees = 1.0;

/**
 * @brief 渲染统计开关：`ANT_UI_TRACE_RENDER=1` 时每 120 帧向 stderr 打印一次。
 *
 * 用于现场/验收脚本确认"静止帧真的在 50 FPS 以上"（`tools/perf_check.sh`）。
 * 默认关闭，不影响正常运行。
 */
bool renderTraceEnabled()
{
  static const bool enabled = qgetenv("ANT_UI_TRACE_RENDER") == QByteArrayLiteral("1");
  return enabled;
}


const char* kInstancedVertex = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in mat4 aModel;
layout(location = 6) in vec4 aColor;

uniform mat4 uViewProj;

out vec3 vNormal;
out vec4 vColor;
out vec3 vWorld;

void main()
{
  vec4 world = aModel * vec4(aPos, 1.0);
  vWorld = world.xyz;
  vNormal = mat3(aModel) * aNormal;
  vColor = aColor;
  gl_Position = uViewProj * world;
}
)";

const char* kInstancedFragment = R"(#version 330 core
in vec3 vNormal;
in vec4 vColor;
in vec3 vWorld;

uniform vec4 uLight;

out vec4 fragColor;

void main()
{
  vec3 normal = normalize(vNormal);
  float diffuse = max(dot(normal, normalize(uLight.xyz)), 0.0);
  float shade = 0.55 + 0.45 * diffuse;
  fragColor = vec4(vColor.rgb * shade, vColor.a);
}
)";

const char* kFlatVertex = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aColor;

uniform mat4 uViewProj;

out vec4 vColor;

void main()
{
  vColor = aColor;
  gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

const char* kPointVertex = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in float aHeight;

uniform mat4 uViewProj;
uniform float uZMin;
uniform float uZMax;
uniform vec3 uLowColor;
uniform vec3 uHighColor;

out vec3 vColor;

void main()
{
  float t = (uZMax > uZMin) ? clamp((aPos.z - uZMin) / (uZMax - uZMin), 0.0, 1.0) : 0.5;
  // 低处冷色、高处暖色；具体颜色按画布主题（浅底/深底）由 uLowColor/uHighColor 传入
  vColor = mix(uLowColor, uHighColor, t);
  gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

const char* kPointFragment = R"(#version 330 core
in vec3 vColor;
out vec4 fragColor;

void main()
{
  fragColor = vec4(vColor, 1.0);
}
)";

const char* kFlatFragment = R"(#version 330 core
in vec4 vColor;
out vec4 fragColor;

void main()
{
  fragColor = vColor;
}
)";

// 栅格图层：单位四边形按 uWorldRect 贴到世界地面；灰度纹理的 0=障碍、
// 255=背景，片元用 alpha=1-lum 把白底变透明，再乘统一障碍色。
const char* kImageVertex = R"(#version 330 core
layout(location = 0) in vec2 aUnit;
layout(location = 1) in vec2 aUv;

uniform mat4 uViewProj;
uniform vec4 uWorldRect;  // x, y, w, h（米）

out vec2 vUv;

void main()
{
  vec3 world = vec3(uWorldRect.x + aUnit.x * uWorldRect.z,
                    uWorldRect.y + aUnit.y * uWorldRect.w, 0.0);
  vUv = aUv;
  gl_Position = uViewProj * vec4(world, 1.0);
}
)";

const char* kImageFragment = R"(#version 330 core
in vec2 vUv;

uniform sampler2D uImage;
uniform vec4 uColor;
// 1 = 灰度掩码（0=障碍，255=背景，alpha=1-luma）
// 0 = RGBA 点图（背景 alpha=0，点 alpha=255）
uniform int uLumaMask;

out vec4 fragColor;

void main()
{
  vec4 texel = texture(uImage, vUv);
  float alpha = (uLumaMask != 0) ? (1.0 - texel.r) : texel.a;
  alpha *= uColor.a;
  if (alpha <= 0.004) {
    discard;
  }
  fragColor = vec4(uColor.rgb, alpha);
}
)";

void appendVertex(QVector<float>* data, float x, float y, float z, float nx, float ny, float nz)
{
  data->append(x);
  data->append(y);
  data->append(z);
  data->append(nx);
  data->append(ny);
  data->append(nz);
}

/** @brief 单位立方体：[-0.5, 0.5]^3，24 个顶点（每面独立法线）。 */
void buildCube(QVector<float>* vertices, QVector<unsigned int>* indices)
{
  const float h = 0.5f;
  struct Face
  {
    float normal[3];
    float corners[4][3];
  };
  const Face faces[6] = {
      {{0, 0, 1}, {{-h, -h, h}, {h, -h, h}, {h, h, h}, {-h, h, h}}},
      {{0, 0, -1}, {{h, -h, -h}, {-h, -h, -h}, {-h, h, -h}, {h, h, -h}}},
      {{1, 0, 0}, {{h, -h, h}, {h, -h, -h}, {h, h, -h}, {h, h, h}}},
      {{-1, 0, 0}, {{-h, -h, -h}, {-h, -h, h}, {-h, h, h}, {-h, h, -h}}},
      {{0, 1, 0}, {{-h, h, h}, {h, h, h}, {h, h, -h}, {-h, h, -h}}},
      {{0, -1, 0}, {{-h, -h, -h}, {h, -h, -h}, {h, -h, h}, {-h, -h, h}}},
  };

  for (const auto& face : faces)
  {
    const unsigned int base = static_cast<unsigned int>(vertices->size() / kMeshStride);
    for (const auto& corner : face.corners)
    {
      appendVertex(vertices, corner[0], corner[1], corner[2], face.normal[0], face.normal[1],
                   face.normal[2]);
    }
    indices->append(base);
    indices->append(base + 1);
    indices->append(base + 2);
    indices->append(base);
    indices->append(base + 2);
    indices->append(base + 3);
  }
}

/** @brief 单位球：半径 0.5，中心原点。 */
void buildSphere(QVector<float>* vertices, QVector<unsigned int>* indices, int slices = 20,
                 int stacks = 12)
{
  for (int stack = 0; stack <= stacks; ++stack)
  {
    const float v = static_cast<float>(stack) / static_cast<float>(stacks);
    const float phi = v * kPi;
    for (int slice = 0; slice <= slices; ++slice)
    {
      const float u = static_cast<float>(slice) / static_cast<float>(slices);
      const float theta = u * 2.0f * kPi;
      const float x = std::sin(phi) * std::cos(theta);
      const float y = std::sin(phi) * std::sin(theta);
      const float z = std::cos(phi);
      appendVertex(vertices, x * 0.5f, y * 0.5f, z * 0.5f, x, y, z);
    }
  }

  const int rowSize = slices + 1;
  for (int stack = 0; stack < stacks; ++stack)
  {
    for (int slice = 0; slice < slices; ++slice)
    {
      const unsigned int a = static_cast<unsigned int>(stack * rowSize + slice);
      const unsigned int b = static_cast<unsigned int>((stack + 1) * rowSize + slice);
      indices->append(a);
      indices->append(b);
      indices->append(a + 1);
      indices->append(a + 1);
      indices->append(b);
      indices->append(b + 1);
    }
  }
}

/** @brief 单位圆柱：半径 0.5，高 1，沿 +Z，中心原点。 */
void buildCylinder(QVector<float>* vertices, QVector<unsigned int>* indices, int slices = 20)
{
  for (int slice = 0; slice <= slices; ++slice)
  {
    const float theta =
        static_cast<float>(slice) / static_cast<float>(slices) * 2.0f * kPi;
    const float x = std::cos(theta);
    const float y = std::sin(theta);
    appendVertex(vertices, x * 0.5f, y * 0.5f, 0.5f, x, y, 0.0f);
    appendVertex(vertices, x * 0.5f, y * 0.5f, -0.5f, x, y, 0.0f);
  }
  for (int slice = 0; slice < slices; ++slice)
  {
    const unsigned int a = static_cast<unsigned int>(slice * 2);
    const unsigned int b = a + 1;
    const unsigned int c = a + 2;
    const unsigned int d = a + 3;
    indices->append(a);
    indices->append(b);
    indices->append(c);
    indices->append(c);
    indices->append(b);
    indices->append(d);
  }

  // 端盖
  for (int cap = 0; cap < 2; ++cap)
  {
    const float z = cap == 0 ? 0.5f : -0.5f;
    const float nz = cap == 0 ? 1.0f : -1.0f;
    const unsigned int center = static_cast<unsigned int>(vertices->size() / kMeshStride);
    appendVertex(vertices, 0.0f, 0.0f, z, 0.0f, 0.0f, nz);
    for (int slice = 0; slice <= slices; ++slice)
    {
      const float theta =
          static_cast<float>(slice) / static_cast<float>(slices) * 2.0f * kPi;
      appendVertex(vertices, std::cos(theta) * 0.5f, std::sin(theta) * 0.5f, z, 0.0f, 0.0f, nz);
    }
    for (int slice = 0; slice < slices; ++slice)
    {
      const unsigned int a = center + 1 + static_cast<unsigned int>(slice);
      const unsigned int b = a + 1;
      if (cap == 0)
      {
        indices->append(center);
        indices->append(a);
        indices->append(b);
      }
      else
      {
        indices->append(center);
        indices->append(b);
        indices->append(a);
      }
    }
  }
}

/** @brief 单位圆锥：底半径 0.5 在 z=-0.5，顶点 z=+0.5。 */
void buildCone(QVector<float>* vertices, QVector<unsigned int>* indices, int slices = 20)
{
  const unsigned int apex = 0;
  const float slope = 0.5f;
  appendVertex(vertices, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 1.0f);
  for (int slice = 0; slice <= slices; ++slice)
  {
    const float theta =
        static_cast<float>(slice) / static_cast<float>(slices) * 2.0f * kPi;
    const float x = std::cos(theta);
    const float y = std::sin(theta);
    const float length = std::sqrt(1.0f + slope * slope);
    appendVertex(vertices, x * 0.5f, y * 0.5f, -0.5f, x / length, y / length, slope / length);
  }
  for (int slice = 0; slice < slices; ++slice)
  {
    indices->append(apex);
    indices->append(apex + 1 + static_cast<unsigned int>(slice));
    indices->append(apex + 2 + static_cast<unsigned int>(slice));
  }

  const unsigned int center = static_cast<unsigned int>(vertices->size() / kMeshStride);
  appendVertex(vertices, 0.0f, 0.0f, -0.5f, 0.0f, 0.0f, -1.0f);
  for (int slice = 0; slice <= slices; ++slice)
  {
    const float theta =
        static_cast<float>(slice) / static_cast<float>(slices) * 2.0f * kPi;
    appendVertex(vertices, std::cos(theta) * 0.5f, std::sin(theta) * 0.5f, -0.5f, 0.0f, 0.0f,
                 -1.0f);
  }
  for (int slice = 0; slice < slices; ++slice)
  {
    indices->append(center);
    indices->append(center + 2 + static_cast<unsigned int>(slice));
    indices->append(center + 1 + static_cast<unsigned int>(slice));
  }
}

QMatrix4x4 instanceMatrix(const QVector3D& center, const QVector3D& scale,
                          const QVector3D& direction = QVector3D(0.0f, 0.0f, 1.0f))
{
  QMatrix4x4 matrix;
  matrix.setToIdentity();
  matrix.translate(center);
  if (direction != QVector3D(0.0f, 0.0f, 1.0f))
  {
    const QQuaternion rotation =
        QQuaternion::rotationTo(QVector3D(0.0f, 0.0f, 1.0f), direction.normalized());
    matrix.rotate(rotation);
  }
  matrix.scale(scale);
  return matrix;
}

void appendInstance(QVector<float>* instances, const QMatrix4x4& matrix, const Rgba& color)
{
  const float* data = matrix.constData();
  for (int i = 0; i < 16; ++i)
  {
    instances->append(data[i]);
  }
  instances->append(color.r);
  instances->append(color.g);
  instances->append(color.b);
  instances->append(color.a);
}

}  // namespace

bool GlMapView::glDisabledByEnvironment()
{
  const QByteArray value = qgetenv("ANT_UI_DISABLE_GL");
  return !value.isEmpty() && value != "0" && value.toLower() != "false";
}

GlMapView::GlMapView(QWidget* parent) : IMapView(parent)
{
  // 地图画布上的文字（站点名等）不属于界面字体配置范围，固定用基础字体。
  setProperty("antUiMapSurface", true);
  if (!FontSettings::baseFont().family().isEmpty())
  {
    setFont(FontSettings::baseFont());
  }
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  setMinimumSize(64, 64);
  loadCanvasPalette();
  loadVehicleImageConfig();
  loadVehicleCenterDotConfig();

  if (renderTraceEnabled())
  {
    // 帧率采样必须在“有连续重绘请求”时才有意义：正常使用时视图多数时间是静止的
    // （只在 marker/相机变化时 update）。这里仅在采样模式下以 ~60 Hz 请求重绘。
    traceTimer_.start();
    tracePump_ = new QTimer(this);
    tracePump_->setInterval(8);
    connect(tracePump_, &QTimer::timeout, this, [this]() {
      if (renderingActive_ && isVisible())
      {
        update();
      }
    });
    tracePump_->start();
  }

  if (glDisabledByEnvironment())
  {
    // 不请求 GL，也不初始化着色器；paintGL 只画一句提示。
    degradationReason_ =
        QStringLiteral("已通过 ANT_UI_DISABLE_GL 禁用 3D 渲染（诊断模式）");
    return;
  }

  QSurfaceFormat format;
  format.setVersion(3, 3);
  format.setProfile(QSurfaceFormat::CoreProfile);
  format.setDepthBufferSize(24);
  format.setStencilBufferSize(8);
  format.setSamples(kCanvasMsaaSamples);
  setFormat(format);

  // QOpenGLWidget 在 Qt 5.12 没有 aboutToBeDestroyed，用上下文的同名信号。
  // 共享上下文会延长 GL 资源寿命，所以必须显式释放。
}

GlMapView::~GlMapView()
{
  // 必须在基类析构之前释放：QOpenGLVertexArrayObject/Buffer 是成员，
  // 成员析构时若没有当前上下文，就会打印
  // "QOpenGLVertexArrayObject::destroy() failed to restore current context"
  // 并可能段错误。
  releaseGlResources();
}

void GlMapView::releaseGlResources()
{
  if (glReleased_)
  {
    return;
  }
  glReleased_ = true;

  // 关键点：QOpenGLVertexArrayObject / QOpenGLBuffer 的**成员析构**也会调用
  // destroy()，而那时上下文通常已经 gone，Qt 就会打印
  //   "QOpenGLVertexArrayObject::destroy() failed to restore current context"
  // 严重时直接段错误。因此必须在这里、上下文仍然有效时主动释放。
  QOpenGLContext* ctx = context();
  if (ctx == nullptr || !ctx->isValid())
  {
    // 上下文已经销毁：显存随它一起回收，这里只把状态复位，
    // 让后续的成员析构不再尝试触碰 GL 对象。
    for (Mesh* mesh : {&cubeMesh_, &sphereMesh_, &cylinderMesh_, &coneMesh_, &vehicleMesh_})
    {
      mesh->ready = false;
    }
    pointProgram_.reset();
    imageProgram_.reset();
    imageTextures_.clear();
    pendingImagePatches_.clear();
    imageLayersDirty_ = !imageLayers_.isEmpty();
    instancedProgram_.reset();
    flatProgram_.reset();
    gl_ = nullptr;
    return;
  }

  makeCurrent();
  if (QOpenGLContext::currentContext() == ctx)
  {
    for (Mesh* mesh : {&cubeMesh_, &sphereMesh_, &cylinderMesh_, &coneMesh_, &vehicleMesh_})
    {
      if (mesh->ready)
      {
        mesh->vao.destroy();
        mesh->vbo.destroy();
        mesh->ibo.destroy();
        mesh->ready = false;
      }
    }
    if (gridVao_.isCreated()) gridVao_.destroy();
    if (gridVbo_.isCreated()) gridVbo_.destroy();
    if (flatVao_.isCreated()) flatVao_.destroy();
    if (flatVbo_.isCreated()) flatVbo_.destroy();
    if (instanceVbo_.isCreated()) instanceVbo_.destroy();
    if (pointVao_.isCreated()) pointVao_.destroy();
    if (pointVbo_.isCreated()) pointVbo_.destroy();
    if (imageVao_.isCreated()) imageVao_.destroy();
    if (imageVbo_.isCreated()) imageVbo_.destroy();
    for (auto it = imageTextures_.begin(); it != imageTextures_.end(); ++it)
    {
      if (it->name != 0)
      {
        gl_->glDeleteTextures(1, &it->name);
      }
    }
    imageTextures_.clear();
    pendingImagePatches_.clear();
    imageLayersDirty_ = !imageLayers_.isEmpty();
    pointVboValid_ = false;
    // 上下文重建后 VBO 是空的：标脏让下一帧重新上传，否则点云会凭空消失。
    if (!pointCloud_.isEmpty())
    {
      pointCloudDirty_ = true;
    }
    doneCurrent();
  }

  pointProgram_.reset();
  imageProgram_.reset();
  instancedProgram_.reset();
  flatProgram_.reset();
  gl_ = nullptr;
}

// ---------------------------------------------------------------- 初始化 --

void GlMapView::initializeGL()
{
  if (glDisabledByEnvironment())
  {
    return;
  }

  QOpenGLContext* context = QOpenGLContext::currentContext();
  if (context == nullptr)
  {
    degradationReason_ = QStringLiteral("无法获取 OpenGL 上下文");
    emit rendererUnavailable(degradationReason_);
    return;
  }

  gl_ = context->versionFunctions<QOpenGLFunctions_3_3_Core>();
  if (gl_ == nullptr)
  {
    degradationReason_ =
        QStringLiteral("需要 OpenGL 3.3 Core，当前驱动为 %1").arg(context->format().majorVersion());
    emit rendererUnavailable(degradationReason_);
    return;
  }
  gl_->initializeOpenGLFunctions();
  // 上下文丢失后可能重新走到这里：必须把“已释放”标志复位，否则下一次
  // aboutToBeDestroyed 会被跳过，成员析构时在没有上下文的情况下 destroy() 崩掉。
  glReleased_ = false;

  connect(context, &QOpenGLContext::aboutToBeDestroyed, this,
          [this]() { releaseGlResources(); }, Qt::DirectConnection);

  instancedProgram_.reset(new QOpenGLShaderProgram(this));
  if (!instancedProgram_->addShaderFromSourceCode(QOpenGLShader::Vertex, kInstancedVertex) ||
      !instancedProgram_->addShaderFromSourceCode(QOpenGLShader::Fragment, kInstancedFragment) ||
      !instancedProgram_->link())
  {
    degradationReason_ = QStringLiteral("实例化着色器编译失败：%1")
                             .arg(instancedProgram_->log().trimmed());
    instancedProgram_.reset();
    gl_ = nullptr;
    emit rendererUnavailable(degradationReason_);
    return;
  }

  flatProgram_.reset(new QOpenGLShaderProgram(this));
  if (!flatProgram_->addShaderFromSourceCode(QOpenGLShader::Vertex, kFlatVertex) ||
      !flatProgram_->addShaderFromSourceCode(QOpenGLShader::Fragment, kFlatFragment) ||
      !flatProgram_->link())
  {
    degradationReason_ =
        QStringLiteral("基础着色器编译失败：%1").arg(flatProgram_->log().trimmed());
    flatProgram_.reset();
    instancedProgram_.reset();
    gl_ = nullptr;
    emit rendererUnavailable(degradationReason_);
    return;
  }

  pointProgram_.reset(new QOpenGLShaderProgram(this));
  if (!pointProgram_->addShaderFromSourceCode(QOpenGLShader::Vertex, kPointVertex) ||
      !pointProgram_->addShaderFromSourceCode(QOpenGLShader::Fragment, kPointFragment) ||
      !pointProgram_->link())
  {
    // 点云着色器失败不应该让整个视图不可用：只关闭点云能力。
    pointProgram_.reset();
  }

  pointVao_.create();
  pointVao_.bind();
  pointVbo_.create();
  pointVbo_.setUsagePattern(QOpenGLBuffer::DynamicDraw);
  pointVbo_.bind();
  gl_->glEnableVertexAttribArray(0);
  gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                             reinterpret_cast<void*>(0));
  gl_->glEnableVertexAttribArray(1);
  gl_->glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                             reinterpret_cast<void*>(3 * sizeof(float)));
  pointVao_.release();
  pointVbo_.release();

  // 栅格图层：着色器失败只关闭图片能力，不影响点云/Marker。
  imageProgram_.reset(new QOpenGLShaderProgram(this));
  if (!imageProgram_->addShaderFromSourceCode(QOpenGLShader::Vertex, kImageVertex) ||
      !imageProgram_->addShaderFromSourceCode(QOpenGLShader::Fragment, kImageFragment) ||
      !imageProgram_->link())
  {
    imageProgram_.reset();
  }
  else
  {
    imageVao_.create();
    imageVao_.bind();
    imageVbo_.create();
    imageVbo_.setUsagePattern(QOpenGLBuffer::StaticDraw);
    imageVbo_.bind();
    // 单位四边形：位置 (0..1)² + UV；uWorldRect 在顶点着色器里变换到世界坐标。
    // UV 的 v=0 对应图片顶行（世界 maxY），v=1 对应底行（世界 minY）。
    const float quad[] = {
        0.0f, 0.0f, 0.0f, 1.0f,
        1.0f, 0.0f, 1.0f, 1.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        1.0f, 1.0f, 1.0f, 0.0f,
    };
    imageVbo_.allocate(quad, static_cast<int>(sizeof(quad)));
    gl_->glEnableVertexAttribArray(0);
    gl_->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                               reinterpret_cast<void*>(0));
    gl_->glEnableVertexAttribArray(1);
    gl_->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                               reinterpret_cast<void*>(2 * sizeof(float)));
    imageVao_.release();
    imageVbo_.release();
  }

  createMeshes();

  flatVao_.create();
  flatVao_.bind();
  flatVbo_.create();
  flatVbo_.setUsagePattern(QOpenGLBuffer::DynamicDraw);
  flatVbo_.bind();
  gl_->glEnableVertexAttribArray(0);
  gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, kFlatStride * sizeof(float),
                             reinterpret_cast<void*>(0));
  gl_->glEnableVertexAttribArray(1);
  gl_->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, kFlatStride * sizeof(float),
                             reinterpret_cast<void*>(3 * sizeof(float)));
  flatVao_.release();
  flatVbo_.release();

  instanceVbo_.create();
  instanceVbo_.setUsagePattern(QOpenGLBuffer::DynamicDraw);

  gl_->glEnable(GL_DEPTH_TEST);
  gl_->glDepthFunc(GL_LEQUAL);
  gl_->glEnable(GL_BLEND);
  gl_->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  // 初始清屏色；paintGL() 每帧会按 palette_.background 重新设置，运行期换色
  // （reloadCanvasPalette）因此能立即生效。
  gl_->glClearColor(static_cast<float>(palette_.background.redF()),
                    static_cast<float>(palette_.background.greenF()),
                    static_cast<float>(palette_.background.blueF()), 1.0f);

  degradationReason_.clear();
  markersDirty_ = true;
  gridDirty_ = true;
}

void GlMapView::createMeshes()
{
  struct Target
  {
    Mesh* mesh;
    void (*builder)(QVector<float>*, QVector<unsigned int>*);
  };
  struct Builder
  {
    void (*fn)(QVector<float>*, QVector<unsigned int>*);
  };
  const Target targets[4] = {
      {&cubeMesh_, [](QVector<float>* v, QVector<unsigned int>* i) { buildCube(v, i); }},
      {&sphereMesh_, [](QVector<float>* v, QVector<unsigned int>* i) { buildSphere(v, i); }},
      {&cylinderMesh_, [](QVector<float>* v, QVector<unsigned int>* i) { buildCylinder(v, i); }},
      {&coneMesh_, [](QVector<float>* v, QVector<unsigned int>* i) { buildCone(v, i); }},
  };

  for (const auto& target : targets)
  {
    QVector<float> vertices;
    QVector<unsigned int> indices;
    target.builder(&vertices, &indices);

    Mesh& mesh = *target.mesh;
    mesh.vao.create();
    mesh.vao.bind();

    mesh.vbo.create();
    mesh.vbo.bind();
    mesh.vbo.allocate(vertices.constData(), vertices.size() * static_cast<int>(sizeof(float)));

    gl_->glEnableVertexAttribArray(0);
    gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, kMeshStride * sizeof(float),
                               reinterpret_cast<void*>(0));
    gl_->glEnableVertexAttribArray(1);
    gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, kMeshStride * sizeof(float),
                               reinterpret_cast<void*>(3 * sizeof(float)));

    mesh.ibo.create();
    mesh.ibo.bind();
    mesh.ibo.allocate(indices.constData(), indices.size() * static_cast<int>(sizeof(unsigned int)));
    mesh.indexCount = indices.size();

    mesh.vao.release();
    mesh.vbo.release();
    mesh.ibo.release();
    mesh.ready = true;
  }
}

void GlMapView::loadCanvasPalette()
{
  // 画布底色可在 ant_ui.json 的 display 模块改（任意 QColor 支持的写法：`#RRGGBB` / `#AARRGGBB` / 颜色名）。
  // 缺省/非法值按内置默认白色处理（与 ConfigStore::applyDefaults 保持一致）。
  const QString text =
      ConfigStore::value(QStringLiteral("canvas_background"), defaultCanvasBackground()).trimmed();
  QColor background(text);
  if (!background.isValid())
  {
    background = QColor(defaultCanvasBackground());
  }

  palette_ = CanvasPalette();
  palette_.background = background;
  palette_.fallbackFill = background;
  // 需求 8：站点名标签加粗由 display.station_label_bold 控制（默认 true）。
  palette_.stationLabelBold =
      ConfigStore::boolValue(QStringLiteral("station_label_bold"), true);

  // 网格已按需求关闭；坐标轴属于网格，也一并去掉。

  // 其余图元按底色明暗选对比度足够的一组：深底用亮蓝/亮黄，浅底用深蓝/深橙。
  const bool dark = background.lightnessF() < 0.5;
  if (dark)
  {
    palette_.selectionStroke = QColor(120, 200, 255);
    palette_.selectionFill = QColor(120, 200, 255, 32);
    palette_.fallbackText = QColor(220, 220, 220);
  }
  else
  {
    palette_.selectionStroke = QColor(26, 111, 212);
    palette_.selectionFill = QColor(26, 111, 212, 40);
    palette_.fallbackText = QColor(51, 51, 51);
  }

  // 点云颜色：默认单色 #55aaff（浅蓝，白底上清晰）；「设置 → 主题 → 点云」把
  // single/gradient/auto 写成本机 param/pointcloud_color* 覆盖，启动时由 ConfigStore 叠加进来。
  const PointCloudDisplayColors pointColors = resolvePointCloudDisplayColors(
      background,
      pointCloudColorModeFromKey(
          ConfigStore::value(QStringLiteral("pointcloud_color_mode"))),
      QColor(ConfigStore::value(QStringLiteral("pointcloud_color"))),
      QColor(ConfigStore::value(QStringLiteral("pointcloud_color_low"))),
      QColor(ConfigStore::value(QStringLiteral("pointcloud_color_high"))));
  palette_.pointLow = pointColors.low;
  palette_.pointHigh = pointColors.high;
  palette_.imageObstacle = pointColors.image;
}

void GlMapView::reloadCanvasPalette()
{
  if (viewportSnapshotActive_)
  {
    deferredViewportUpdates_.push_back([this]() { reloadCanvasPalette(); });
    return;
  }
  // 调色板只参与清屏色、选择框、文字描边与点云着色 uniform，每帧重新取值；
  // 不需要重传点云顶点/纹理，update() 触发下一帧即可。
  loadCanvasPalette();
  update();
}

int refreshAllCanvasPalettes()
{
  int refreshed = 0;
  const QWidgetList widgets = QApplication::allWidgets();
  for (QWidget* widget : widgets)
  {
    if (auto* mapView = qobject_cast<GlMapView*>(widget))
    {
      // reloadCanvasPalette() 内部已 update()；这里再请求一次重绘作为“必达”保证，
      // Qt 会把同一帧内的多次请求合并，不会多画一帧。
      mapView->reloadCanvasPalette();
      mapView->update();
      ++refreshed;
    }
  }
  return refreshed;
}

void GlMapView::resizeGL(int w, int h)
{
  Q_UNUSED(w);
  Q_UNUSED(h);
  // QOpenGLWidget 已按物理像素设置 glViewport；这里只更新逻辑像素视口。
  updateViewportFromWidget();
}

void GlMapView::updateViewportFromWidget()
{
  camera_.setViewport(QSizeF(width(), height()));
  gridDirty_ = true;
}

double GlMapView::markerPixelsPerMeter() const
{
  const qreal ratio = offscreenPixelSize_.isEmpty() ? devicePixelRatioF()
                                                   : offscreenMarkerPixelRatio_;
  return camera_.scale() * (ratio > 0.0 ? ratio : 1.0);
}

// ---------------------------------------------------------------- 数据 --

void GlMapView::setMarkers(const QVector<MapMarker>& markers)
{
  setMarkers(MarkerLayer::Base, markers);
}

void GlMapView::setMarkers(MarkerLayer layer, const QVector<MapMarker>& markers)
{
  if (markers.isEmpty())
  {
    return;
  }
  if (viewportSnapshotActive_)
  {
    const QVector<MapMarker> deferred = markers;
    deferredViewportUpdates_.push_back(
        [this, layer, deferred]() { setMarkers(layer, deferred); });
    return;
  }
  switch (layer)
  {
    case MarkerLayer::Base:
      baseStore_.apply(markers);
      break;
    case MarkerLayer::Overlay:
      overlayStore_.apply(markers);
      break;
    case MarkerLayer::Preview:
      previewStore_.apply(markers);
      break;
    case MarkerLayer::Highlight:
      highlightStore_.apply(markers);
      break;
    case MarkerLayer::Measure:
      measureStore_.apply(markers);
      break;
  }
  markersDirty_ = true;
  if (renderingActive_)
  {
    update();
  }
}

bool GlMapView::arrowVisibleAtScale(double headDiameterMeters, double lengthMeters,
                                    double pixelsPerMeter)
{
  if (!(headDiameterMeters > 0.0) || !(lengthMeters > 0.0) || !(pixelsPerMeter > 0.0))
  {
    return false;
  }
  return headDiameterMeters * pixelsPerMeter >= kMinArrowHeadPixels &&
         lengthMeters * pixelsPerMeter >= kMinArrowLengthPixels;
}

int GlMapView::markerCount(MarkerLayer layer) const
{
  switch (layer)
  {
    case MarkerLayer::Base:
      return baseStore_.markerCount();
    case MarkerLayer::Overlay:
      return overlayStore_.markerCount();
    case MarkerLayer::Preview:
      return previewStore_.markerCount();
    case MarkerLayer::Highlight:
      return highlightStore_.markerCount();
    case MarkerLayer::Measure:
      return measureStore_.markerCount();
  }
  return 0;
}

void GlMapView::clearMarkerLayer(MarkerLayer layer)
{
  if (viewportSnapshotActive_)
  {
    deferredViewportUpdates_.push_back([this, layer]() { clearMarkerLayer(layer); });
    return;
  }
  // 需求 12：setMarkers() 对空数组直接 return（空批不能清层），区域高亮必须能显式清。
  switch (layer)
  {
    case MarkerLayer::Base:
      baseStore_.clear();
      break;
    case MarkerLayer::Overlay:
      overlayStore_.clear();
      break;
    case MarkerLayer::Preview:
      previewStore_.clear();
      break;
    case MarkerLayer::Highlight:
      highlightStore_.clear();
      break;
    case MarkerLayer::Measure:
      measureStore_.clear();
      break;
  }
  markersDirty_ = true;
  if (renderingActive_)
  {
    update();
  }
}

void GlMapView::setPointCloud(const PointCloud& cloud)
{
  if (viewportSnapshotActive_)
  {
    const PointCloud deferred = cloud;
    deferredViewportUpdates_.push_back([this, deferred]() { setPointCloud(deferred); });
    return;
  }
  pointCloud_ = cloud;
  pointCloudDirty_ = true;
  if (renderingActive_)
  {
    update();
  }
}

void GlMapView::setPointSize(float pixels)
{
  if (viewportSnapshotActive_)
  {
    deferredViewportUpdates_.push_back([this, pixels]() { setPointSize(pixels); });
    return;
  }
  pointSize_ = std::clamp(pixels, 1.0f, 12.0f);
  update();
}

bool GlMapView::pointCloudBounds(QVector3D* minCorner, QVector3D* maxCorner) const
{
  if (pointCloud_.isEmpty())
  {
    return false;
  }
  QVector3D low;
  QVector3D high;
  pointCloud_.bounds(&low, &high);
  if (!std::isfinite(low.x()) || !std::isfinite(high.x()))
  {
    return false;
  }
  if (minCorner != nullptr)
  {
    *minCorner = low;
  }
  if (maxCorner != nullptr)
  {
    *maxCorner = high;
  }
  return true;
}

void GlMapView::setImageLayers(const QVector<MapImageLayer>& layers)
{
  if (viewportSnapshotActive_)
  {
    const QVector<MapImageLayer> deferred = layers;
    deferredViewportUpdates_.push_back([this, deferred]() { setImageLayers(deferred); });
    return;
  }
  if (layers.size() == imageLayers_.size())
  {
    bool unchanged = true;
    for (int i = 0; i < layers.size(); ++i)
    {
      const MapImageLayer& next = layers.at(i);
      const MapImageLayer& current = imageLayers_.at(i);
      if (next.id != current.id || next.revision != current.revision ||
          next.worldRect != current.worldRect ||
          next.image.cacheKey() != current.image.cacheKey())
      {
        unchanged = false;
        break;
      }
    }
    if (unchanged)
    {
      return;
    }
  }

  imageLayers_ = layers;
  // 图层内容整体替换：橡皮擦拖动中缓存的局部补丁可能已对应旧像素，丢弃，
  // 等本帧的完整纹理上传使用最新图。
  pendingImagePatches_.clear();
  imageLayersDirty_ = true;
  if (renderingActive_)
  {
    update();
  }
}

void GlMapView::clearImageLayers()
{
  if (viewportSnapshotActive_)
  {
    deferredViewportUpdates_.push_back([this]() { clearImageLayers(); });
    return;
  }
  if (imageLayers_.isEmpty() && imageTextures_.isEmpty() && pendingImagePatches_.isEmpty())
  {
    return;
  }
  imageLayers_.clear();
  pendingImagePatches_.clear();
  imageLayersDirty_ = true;
  if (renderingActive_)
  {
    update();
  }
}

void GlMapView::updateImageLayerPatch(quint64 id, const QImage& patch,
                                      const QPoint& imageTopLeft)
{
  if (id == 0 || patch.isNull() || patch.width() <= 0 || patch.height() <= 0)
  {
    return;
  }
  if (viewportSnapshotActive_)
  {
    const QImage deferred = patch;
    deferredViewportUpdates_.push_back(
        [this, id, deferred, imageTopLeft]() { updateImageLayerPatch(id, deferred, imageTopLeft); });
    return;
  }
  // 不修改 imageLayers_ 里的整图；只排队一个小矩形，paintGL 里 glTexSubImage2D。
  PendingImagePatch pending;
  pending.id = id;
  pending.topLeft = imageTopLeft;
  pending.patch = patch;
  pendingImagePatches_.append(pending);
  if (renderingActive_)
  {
    update();
  }
}

void GlMapView::setVehicleModelFile(const QString& path)
{
  if (path == vehicleModelPath_)
  {
    return;
  }
  if (viewportSnapshotActive_)
  {
    const QString deferred = path;
    deferredViewportUpdates_.push_back([this, deferred]() { setVehicleModelFile(deferred); });
    return;
  }
  vehicleModelPath_ = path;

  // 同一个路径只解析一次：在编辑过程中反复选同一个模型不应重新读盘。
  const auto cached = vehicleMeshCache_.constFind(path);
  if (!path.isEmpty() && cached != vehicleMeshCache_.constEnd())
  {
    vehicleMeshData_ = cached.value();
    vehicleMeshError_.clear();
  }
  else if (path.isEmpty())
  {
    vehicleMeshData_ = StlMesh();
    vehicleMeshError_.clear();
  }
  else
  {
    const StlLoadResult loaded = loadStlFile(path);
    if (loaded.ok)
    {
      vehicleMeshData_ = loaded.mesh;
      vehicleMeshError_.clear();
      if (vehicleMeshCache_.size() < 4)
      {
        vehicleMeshCache_.insert(path, loaded.mesh);
      }
    }
    else
    {
      // 失败时保持"无模型"，继续画方块+箭头，并把原因留给调用方显示。
      vehicleMeshData_ = StlMesh();
      vehicleMeshError_ = loaded.error;
      qWarning().noquote() << QStringLiteral("车体模型加载失败：%1").arg(loaded.error);
    }
  }

  vehicleMeshDirty_ = !vehicleMeshData_.isEmpty();
  rebuildVehicleMarkers();
  update();
}

void GlMapView::setVehicleModelTransform(const VehicleModelAdjust& adjust)
{
  if (viewportSnapshotActive_)
  {
    const VehicleModelAdjust deferred = adjust;
    deferredViewportUpdates_.push_back([this, deferred]() {
      setVehicleModelTransform(deferred);
    });
    return;
  }
  vehicleAdjust_ = adjust;
  update();
}

void GlMapView::loadVehicleImageConfig()
{
  QString warning;
  vehicleImageConfig_ = makeVehicleImageConfig(
      ConfigStore::value(vehicleDisplayModeConfigKey(), QStringLiteral("png")),
      ConfigStore::value(vehicleImageConfigKey(), QStringLiteral(":/agv-6.png")),
      ConfigStore::value(vehicleImageLengthConfigKey(), QString()), &warning);
  if (!warning.isEmpty())
  {
    qWarning().noquote() << QStringLiteral("车体显示配置：%1").arg(warning);
  }

  vehicleImage_ = QImage();
  vehicleImageError_.clear();
  if (vehicleImageConfig_.mode != VehicleDisplayMode::Png)
  {
    return;
  }

  vehicleImage_ = loadVehicleImage(vehicleImageConfig_.imagePath, &vehicleImageError_);
  if (vehicleImage_.isNull())
  {
    // 失败时保持 STL/方块+箭头回退，并把原因留给调用方显示。
    qWarning().noquote() << QStringLiteral("车体 PNG 显示模式不可用，回退 STL/方块+箭头：%1")
                                .arg(vehicleImageError_);
    return;
  }
  // 内置 agv-6.png 的叉子在图片左侧；按要求在画布显示前旋转 180°，使叉子朝车头。
  vehicleImage_ =
      orientVehicleImageForDisplay(vehicleImage_, vehicleImageConfig_.imagePath);
  // 锚点基于已做显示方向修正的图片：内置图用两叉臂黑点中点，自定义图用中心。
  vehicleImageAnchor_ =
      vehicleImageDefaultAnchorNormalized(vehicleImageConfig_.imagePath);
  qInfo().noquote() << QStringLiteral("车体显示方式：png（%1，长度 %2 m）")
                           .arg(vehicleImageConfig_.imagePath)
                           .arg(vehicleImageConfig_.lengthMeters);
}

void GlMapView::setVehicleImageAdjust(const VehicleImageAdjust& adjust)
{
  if (!std::isfinite(adjust.rotationDeg) ||
      !std::isfinite(adjust.offsetForwardMeters) ||
      !std::isfinite(adjust.offsetLeftMeters))
  {
    return;
  }
  if (viewportSnapshotActive_)
  {
    const VehicleImageAdjust deferred = adjust;
    deferredViewportUpdates_.push_back(
        [this, deferred]() { setVehicleImageAdjust(deferred); });
    return;
  }
  vehicleImageAdjust_ = adjust;
  update();
}

void GlMapView::loadVehicleCenterDotConfig()
{
  QString warning;
  vehicleCenterDotConfig_ = makeVehicleCenterDotConfig(
      ConfigStore::value(vehicleCenterDotSizeConfigKey(), QString()), &warning);
  if (!warning.isEmpty())
  {
    qWarning().noquote() << QStringLiteral("车体中心预览点配置：%1").arg(warning);
  }
}

bool GlMapView::vehicleImageVisible() const
{
  return vehicleImageConfig_.mode == VehicleDisplayMode::Png && !vehicleImage_.isNull();
}

QSizeF GlMapView::vehicleImageWorldSize() const
{
  if (vehicleImage_.isNull() || vehicleImage_.width() <= 0)
  {
    return QSizeF();
  }
  const double height = vehicleImageConfig_.lengthMeters * vehicleImage_.height() /
                        vehicleImage_.width();
  return QSizeF(vehicleImageConfig_.lengthMeters, height);
}

void GlMapView::setVehiclePose(double x, double y, double yawRadians, bool valid)
{
  if (viewportSnapshotActive_)
  {
    deferredViewportUpdates_.push_back(
        [this, x, y, yawRadians, valid]() { setVehiclePose(x, y, yawRadians, valid); });
    return;
  }
  vehiclePoseValid_ = valid;
  vehiclePoseX_ = x;
  vehiclePoseY_ = y;
  vehiclePoseYaw_ = yawRadians;
  rebuildVehicleMarkers();
  vehicleDirty_ = true;
  update();
}

void GlMapView::rebuildVehicleMarkers()
{
  vehicleStore_.clear();
  if (!vehiclePoseValid_)
  {
    vehicleDirty_ = true;
    return;
  }
  // 有 STL 模型时用模型表示车体；否则退回"方块 + 车头箭头"的图标形态。
  // PNG 模式且图片可用时由 paintGL 的 QPainter 叠加绘制，不建方块+箭头。
  if (vehicleImageVisible())
  {
    vehicleDirty_ = true;
    return;
  }
  if (!vehicleMeshData_.isEmpty())
  {
    vehicleDirty_ = true;
    return;
  }

  // 车体：底面方块 + 车头方向箭头。与工具"车体图标"的观感一致，
  // 尺寸按常见叉车（约 1.2 m 宽 × 2 m 长）取，便于看清朝向。
  const double x = vehiclePoseX_;
  const double y = vehiclePoseY_;
  const double yawRadians = vehiclePoseYaw_;
  MapMarker body;
  body.ns = QStringLiteral("ant_ui_vehicle");
  body.id = 1;
  body.shape = MarkerShape::Cube;
  body.position = QVector3D(static_cast<float>(x), static_cast<float>(y), 0.15f);
  const QQuaternion rotation = QQuaternion::fromAxisAndAngle(
      0.0f, 0.0f, 1.0f, static_cast<float>(yawRadians * 57.29577951308232));
  body.orientationXyzw = QVector4D(rotation.x(), rotation.y(), rotation.z(), rotation.scalar());
  body.scale = QVector3D(2.0f, 1.2f, 0.3f);
  body.color = Rgba{0.20f, 0.55f, 0.95f, 1.0f};
  vehicleStore_.apply({body});

  MapMarker heading;
  heading.ns = QStringLiteral("ant_ui_vehicle");
  heading.id = 2;
  heading.shape = MarkerShape::Arrow;
  heading.position = QVector3D(static_cast<float>(x + std::cos(yawRadians) * 0.9),
                               static_cast<float>(y + std::sin(yawRadians) * 0.9), 0.35f);
  heading.orientationXyzw = body.orientationXyzw;
  heading.scale = QVector3D(1.0f, 0.25f, 0.25f);
  heading.color = Rgba{0.15f, 0.75f, 1.0f, 1.0f};
  vehicleStore_.apply({heading});
  vehicleDirty_ = true;
}

// ---------------------------------------------------------------- 视角 --

void GlMapView::setViewType(const QString& viewType)
{
  if (camera_.setViewTypeString(viewType))
  {
    markersDirty_ = true;
    emit cameraChanged();
    update();
  }
}

QString GlMapView::viewType() const
{
  return camera_.viewTypeString();
}

void GlMapView::toggleView()
{
  setViewType(camera_.mode() == ViewMode::TopDownOrtho ? QStringLiteral("rviz/XYOrbit")
                                                       : QStringLiteral("rviz/TopDownOrtho"));
}

void GlMapView::resetViewOrientation()
{
  // 只清平面旋转：不改中心/比例，也不改俯视/透视模式（透视下没有平面旋转）。
  if (!camera_.hasPlaneRotation())
  {
    return;
  }
  camera_.setPlaneRotation(0.0);
  emit cameraChanged();
  update();
}

void GlMapView::focusOnPoint(double x, double y)
{
  camera_.setCenter(x, y);
  emit cameraChanged();
  update();
}

void GlMapView::focusOnPointAtScale(double x, double y, double pixelsPerMeter)
{
  updateViewportFromWidget();
  camera_.setCenter(x, y);
  camera_.setScale(pixelsPerMeter);
  gridDirty_ = true;
  markersDirty_ = true;
  emit cameraChanged();
  update();
}

void GlMapView::focusOnRegion(double minX, double minY, double maxX, double maxY)
{
  // 调用方（打开地图后取景）常常在第一次 paint/resize 之前到达：
  // 此时 camera 的 viewport 还是空的，focusOnRegion 会直接返回。
  // 这里先按当前控件尺寸同步一次，取景因此与调用时机无关。
  updateViewportFromWidget();
  camera_.focusOnRegion(QRectF(QPointF(minX, minY), QPointF(maxX, maxY)), 0.1);
  gridDirty_ = true;
  markersDirty_ = true;  // 缩放变了，线的像素下限需要重算
  emit cameraChanged();
  update();
}

QPointF GlMapView::viewCenter() const
{
  return camera_.center();
}

// ---------------------------------------------------------------- 坐标 --

QPointF GlMapView::screenToWorld(const QPoint& screenPos) const
{
  return camera_.screenToWorld(QPointF(screenPos));
}

QPolygonF GlMapView::screenRectToMap(const QPoint& start, const QPoint& end) const
{
  return camera_.screenRectToWorld(QPointF(start), QPointF(end));
}

// ---------------------------------------------------------------- 模式 --

void GlMapView::setDisplayOnly(bool displayOnly)
{
  displayOnly_ = displayOnly;
}

void GlMapView::setEditModeActive(bool active)
{
  editModeActive_ = active;
}

void GlMapView::setCurveControlModeActive(bool active)
{
  curveControlModeActive_ = active;
}

void GlMapView::setMeasureModeActive(bool active)
{
  measureModeActive_ = active;
}

void GlMapView::setCurveControlDragActive(bool active)
{
  curveControlDragActive_ = active;
}

void GlMapView::resetInteractionState()
{
  leftDragging_ = false;
  middleDragging_ = false;
  rightDragging_ = false;
  planeRotateDragging_ = false;
  boxSelectArmed_ = false;
  boxSelectActive_ = false;
  clickCandidate_ = false;
  curveControlDragGesture_ = false;
  curveControlDragActive_ = false;
  update();
}

void GlMapView::cancelBoxSelection()
{
  if (!boxSelectActive_)
  {
    return;
  }
  boxSelectActive_ = false;
  boxSelectArmed_ = false;
  emit boxSelectCanceled();
  update();
}

void GlMapView::forceRefresh()
{
  markersDirty_ = true;
  gridDirty_ = true;
  update();
}

void GlMapView::setRenderingActive(bool active)
{
  renderingActive_ = active;
  if (active)
  {
    update();
  }
}

void GlMapView::focusRenderPanel()
{
  setFocus(Qt::OtherFocusReason);
}

// ---------------------------------------------------------------- 绘制 --

void GlMapView::paintGL()
{
  if (!isGlReady())
  {
    QPainter painter(this);
    painter.fillRect(rect(), palette_.fallbackFill);
    painter.setPen(palette_.fallbackText);
    painter.drawText(rect().adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap,
                     degradationReason_.isEmpty() ? QStringLiteral("3D 视图不可用")
                                                  : degradationReason_);
    return;
  }

  if (!renderingActive_)
  {
    return;
  }

  // 采样模式下同时统计“纯绘制耗时”：桌面的合成器/垂直同步会把实际帧率压到
  // 60 FPS 以下，只有绘制耗时才能反映“渲染能力是否够 50 FPS”。
  QElapsedTimer paintTimer;
  if (renderTraceEnabled())
  {
    paintTimer.start();
  }

  if (offscreenPixelSize_.isEmpty())
  {
    updateViewportFromWidget();
  }
  // 跨屏拖动会改 devicePixelRatio（125% ↔ 100%）：线宽按像素换算、文字字号、
  // 点大小、视口都依赖它，必须重算而不是等下一次相机变化。
  const qreal dpr = devicePixelRatioF();
  if (!qFuzzyCompare(dpr, lastDevicePixelRatio_))
  {
    lastDevicePixelRatio_ = dpr;
    gridDirty_ = true;
    markersDirty_ = true;
    // 点云顶点与 dpr 无关（点大小在绘制时按 dpr 换算），不重传 VBO。
  }
  if (vehicleMeshDirty_)
  {
    uploadVehicleMesh();
  }
  if (markersDirty_)
  {
    // 先底图后叠加层：叠加层（高亮/预览）画在上面。
    geometry_ = baseStore_.build();
    const MarkerStore* merging[] = {&overlayStore_, &previewStore_, &highlightStore_,
                                    &measureStore_};
    for (const MarkerStore* store : merging)
    {
      MarkerGeometry extra = store->build();
      if (store == &measureStore_)
      {
        // 需求 7：测距距离文字在线条上方 2 个逻辑像素处显示。
        for (TextItem& text : extra.texts)
        {
          text.screenOffset = QPointF(0.0, -2.0);
        }
      }
      geometry_.spheres += extra.spheres;
      geometry_.boxes += extra.boxes;
      geometry_.arrows += extra.arrows;
      geometry_.lineList += extra.lineList;
      geometry_.lineStrips += extra.lineStrips;
      geometry_.triangles += extra.triangles;
      geometry_.texts += extra.texts;
    }
    uploadMarkers();
    markersDirty_ = false;
  }
  if (vehicleDirty_)
  {
    // 车体位姿是高频流：只重建 2 个车体 Marker，不触碰底图几何。
    vehicleGeometry_ = vehicleStore_.build();
    buildVehicleMarkerInstances();
    buildVehicleArrowInstances(markerPixelsPerMeter());
    vehicleDirty_ = false;
  }

  // 导出时 QPainter 必须画到离屏 FBO，而不是 QOpenGLWidget 自己的 FBO。
  // QOpenGLPaintDevice 的 ensureActiveTarget() 是空实现，会沿用当前绑定的 FBO。
  std::unique_ptr<QPainter> painter;
  if (exportPaintDevice_ != nullptr)
  {
    painter.reset(new QPainter(exportPaintDevice_));
  }
  else
  {
    painter.reset(new QPainter(this));
  }
  if (!painter->isActive())
  {
    return;
  }
  painter->beginNativePainting();

  // 关键：QPainter 的 GL 引擎会关闭 GL_MULTISAMPLE，而 beginNativePainting()
  // 只切回原生绘制、不替我们恢复 GL 状态。QOpenGLWidget 的 FBO 虽已开 4× MSAA，
  // 若这里不再打开，路线/曲线等所有 GL 图元都会被按单采样光栅化（线条硬台阶）。
  // 每帧都要开：上一帧的叠加层绘制又会把它关掉。
  gl_->glEnable(GL_MULTISAMPLE);

  // QPainter（画文字）会改 GL 状态，beginNativePainting 不会替我们恢复。
  // 必须在每帧开头重新声明混合与深度状态，否则半透明图元（库位填充、
  // 框选/旋转预览）会被画成不透明。
  // 导出时用离屏目标尺寸；正常绘制仍是 控件尺寸 × dpr。
  QSize viewportPixels =
      offscreenPixelSize_.isEmpty()
          ? QSize(static_cast<int>(width() * devicePixelRatioF()),
                  static_cast<int>(height() * devicePixelRatioF()))
          : offscreenPixelSize_;
  if (!offscreenViewportSize_.isEmpty())
  {
    // 视野导出瓦片：按瓦片尺寸建立 viewport，再在 NDC 上裁剪到对应输出区域，
    // 因此整幅输出尺寸可以超过 GL_MAX_VIEWPORT_DIMS。
    viewportPixels = offscreenViewportSize_;
  }
  const QPoint viewportOrigin =
      offscreenPixelSize_.isEmpty() ? QPoint(0, 0) : offscreenViewportOrigin_;
  gl_->glViewport(viewportOrigin.x(), viewportOrigin.y(), viewportPixels.width(),
                  viewportPixels.height());
  gl_->glEnable(GL_BLEND);
  gl_->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  gl_->glDisable(GL_CULL_FACE);
  gl_->glDepthMask(GL_TRUE);
  gl_->glEnable(GL_DEPTH_TEST);
  // 清屏色必须每帧按当前调色板设置：initializeGL() 里只设一次的话，
  // reloadCanvasPalette() 改了 palette_.background 也不会反映到画布上
  // （「设置 → 主题 → 地图画布」保存后看起来“没生效”，重启后才变）。
  // glClearColor 只是状态设置，每帧调用开销可忽略。
  gl_->glClearColor(static_cast<float>(palette_.background.redF()),
                    static_cast<float>(palette_.background.greenF()),
                    static_cast<float>(palette_.background.blueF()), 1.0f);
  gl_->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

  const QMatrix4x4 viewProj = renderViewProjection();
  FrameStats stats;
  stats.primitives = geometry_.totalPrimitives();

  // ---- 栅格图层（最底层；白底透明，只点亮障碍像素）----
  if (imageProgram_ != nullptr)
  {
    // 即使图层被清空也要同步一次，才能删除旧纹理（GL 上下文只在这里当前）。
    if (imageLayersDirty_)
    {
      syncImageTextures();
      imageLayersDirty_ = false;
    }
    // 橡皮擦拖动中的局部补丁：必须在完整纹理同步之后上传。
    applyPendingImagePatches();
    if (!imageLayers_.isEmpty() && !imageTextures_.isEmpty())
    {
      // 关深度测试/深度写：图片永远作底图，站点/路线/文字/点云都在它上面。
      gl_->glDisable(GL_DEPTH_TEST);
      gl_->glDepthMask(GL_FALSE);
      imageProgram_->bind();
      imageProgram_->setUniformValue("uViewProj", viewProj);
      imageProgram_->setUniformValue("uImage", 0);
      imageProgram_->setUniformValue(
          "uColor", QVector4D(static_cast<float>(palette_.imageObstacle.redF()),
                              static_cast<float>(palette_.imageObstacle.greenF()),
                              static_cast<float>(palette_.imageObstacle.blueF()), 1.0f));
      gl_->glActiveTexture(GL_TEXTURE0);
      imageVao_.bind();
      for (const MapImageLayer& layer : imageLayers_)
      {
        const auto texture = imageTextures_.constFind(layer.id);
        if (texture == imageTextures_.constEnd() || texture->name == 0)
        {
          continue;
        }
        imageProgram_->setUniformValue(
            "uWorldRect",
            QVector4D(static_cast<float>(layer.worldRect.x()),
                      static_cast<float>(layer.worldRect.y()),
                      static_cast<float>(layer.worldRect.width()),
                      static_cast<float>(layer.worldRect.height())));
        imageProgram_->setUniformValue("uLumaMask", texture->lumaMask ? 1 : 0);
        gl_->glBindTexture(GL_TEXTURE_2D, texture->name);
        // 导出放大时用最近邻：点云图每个点就是 1 px，插值会把 1 px 点摊成
        // 半透明糊点；最近邻保持点像素的 alpha，放大后仍能分辨。
        if (!offscreenPixelSize_.isEmpty())
        {
          gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        }
        gl_->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        if (!offscreenPixelSize_.isEmpty())
        {
          gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        }
        ++stats.drawCalls;
      }
      gl_->glBindTexture(GL_TEXTURE_2D, 0);
      imageVao_.release();
      imageProgram_->release();
      gl_->glEnable(GL_DEPTH_TEST);
      gl_->glDepthMask(GL_TRUE);
    }
  }

  // ---- 点云（底图之上、矢量之下）----
  if (!pointCloud_.isEmpty() && pointProgram_ != nullptr)
  {
    if (pointCloudDirty_)
    {
      uploadPointCloud();
      pointCloudDirty_ = !pointVboValid_ && !pointCloud_.isEmpty();
    }
    if (pointVboValid_ && pointVertexCount_ > 0)
    {
      gl_->glUseProgram(pointProgram_->programId());
      pointProgram_->setUniformValue("uViewProj", renderViewProjection());
      pointProgram_->setUniformValue("uZMin", pointZMin_);
      pointProgram_->setUniformValue("uZMax", pointZMax_);
      pointProgram_->setUniformValue(
          "uLowColor", QVector3D(static_cast<float>(palette_.pointLow.redF()),
                                 static_cast<float>(palette_.pointLow.greenF()),
                                 static_cast<float>(palette_.pointLow.blueF())));
      pointProgram_->setUniformValue(
          "uHighColor", QVector3D(static_cast<float>(palette_.pointHigh.redF()),
                                  static_cast<float>(palette_.pointHigh.greenF()),
                                  static_cast<float>(palette_.pointHigh.blueF())));

      pointVao_.bind();
      pointVbo_.bind();
      // 导出时按“输出像素 / 逻辑像素”放大点大小，保证与屏幕同比例。
      const qreal pointDpr =
          offscreenPixelSize_.isEmpty() ? devicePixelRatioF() : offscreenGlPointScale_;
      gl_->glPointSize(pointSize_ * static_cast<float>(pointDpr));
      gl_->glEnable(GL_PROGRAM_POINT_SIZE);
      gl_->glDrawArrays(GL_POINTS, 0, pointVertexCount_);
      pointVbo_.release();
      pointVao_.release();
      gl_->glUseProgram(0);
      ++stats.drawCalls;
    }
  }

  // ---- 网格（按需求关闭）----
  // 坐标轴也是网格的一部分，一并去掉；保留 gridDirty_ 标记与空实现，避免
  // 相机/缩放路径上散落的置脏语句变成无主状态，后续要恢复网格时只接回这里。
  gridDirty_ = false;

  // ---- 区域填充 ----
  if (!triangleVertices_.isEmpty())
  {
    gl_->glDepthMask(GL_FALSE);
    drawFlat(triangleVertices_, triangleVertices_.size() / kFlatStride, GL_TRIANGLES);
    gl_->glDepthMask(GL_TRUE);
    ++stats.drawCalls;
  }

  // ---- 模型实例 ----
  const QVector4D light(0.3f, -0.4f, 0.85f, 0.0f);

  // 实例数组只在图元变化（或缩放到箭头可见性改变）时重建，静止帧不重算。
  drawMesh(sphereMesh_, sphereInstances_, sphereInstances_.size() / kInstanceStride, light);
  stats.drawCalls += sphereInstances_.isEmpty() ? 0 : 1;

  drawMesh(cubeMesh_, boxInstances_, boxInstances_.size() / kInstanceStride, light);
  stats.drawCalls += boxInstances_.isEmpty() ? 0 : 1;

  // 箭头的可见性判据依赖相机比例，缩放跨越阈值时才重建。
  const double arrowPixelsPerMeter = markerPixelsPerMeter();
  if (arrowPixelsPerMeter != arrowInstancesPixelsPerMeter_)
  {
    buildArrowInstances(arrowPixelsPerMeter);
  }
  drawMesh(cylinderMesh_, arrowShaftInstances_, arrowShaftInstances_.size() / kInstanceStride,
           light);
  stats.drawCalls += arrowShaftInstances_.isEmpty() ? 0 : 1;
  drawMesh(coneMesh_, arrowHeadInstances_, arrowHeadInstances_.size() / kInstanceStride, light);
  stats.drawCalls += arrowHeadInstances_.isEmpty() ? 0 : 1;

  // ---- 车体图标（独立实例数组，不与底图/叠加层混在一起）----
  // 点云导出按规格可忽略车体；只跳过离屏导出瓦片，实时画布仍显示车体，
  // 避免导出期间（画布只读但可能被系统重绘）车体在屏幕上闪一下消失。
  // 旧的 renderSnapshot 路径（viewportSnapshotActive_=false）不受影响。
  const bool exportHidesVehicle =
      viewportSnapshotActive_ && !viewportSnapshotIncludeVehicle_ && !offscreenPixelSize_.isEmpty();
  if (!exportHidesVehicle)
  {
    const double vehicleArrowScale = markerPixelsPerMeter();
    if (vehicleArrowScale != vehicleArrowInstancesPixelsPerMeter_)
    {
      buildVehicleArrowInstances(vehicleArrowScale);
    }
    drawMesh(cubeMesh_, vehicleBoxInstances_, vehicleBoxInstances_.size() / kInstanceStride, light);
    stats.drawCalls += vehicleBoxInstances_.isEmpty() ? 0 : 1;
    drawMesh(cylinderMesh_, vehicleArrowShaftInstances_,
             vehicleArrowShaftInstances_.size() / kInstanceStride, light);
    stats.drawCalls += vehicleArrowShaftInstances_.isEmpty() ? 0 : 1;
    drawMesh(coneMesh_, vehicleArrowHeadInstances_,
             vehicleArrowHeadInstances_.size() / kInstanceStride, light);
    stats.drawCalls += vehicleArrowHeadInstances_.isEmpty() ? 0 : 1;

    // ---- 车体 STL 模型（有模型时代替方块+箭头；PNG 模式不画）----
    if (!vehicleImageVisible() && vehiclePoseValid_ && vehicleMesh_.ready && vehicleMesh_.indexCount > 0)
    {
      QVector<float> vehicleInstance;
      vehicleInstance.reserve(kInstanceStride);
      Rgba color;
      color.r = static_cast<float>(vehicleAdjust_.color.redF());
      color.g = static_cast<float>(vehicleAdjust_.color.greenF());
      color.b = static_cast<float>(vehicleAdjust_.color.blueF());
      color.a = 1.0f;
      appendInstance(&vehicleInstance, vehicleModelWorldMatrix(), color);
      drawMesh(vehicleMesh_, vehicleInstance, 1, light);
      ++stats.drawCalls;
    }
  }

  painter->endNativePainting();

  // 与参考的 QPainter 抗锯齿写法一致：叠加层（框选矩形等）也打开抗锯齿。
  // 故意放在 endNativePainting() 之后：在原生绘制期间改 QPainter 的渲染提示会
  // 连带改动 GL_MULTISAMPLE 等状态，让 GL 线条是否抗锯齿变成依赖 QPainter 的
  // 内部副作用；这里只让叠加层用这些提示，GL 线条的抗锯齿只由上面的 glEnable 决定。
  painter->setRenderHint(QPainter::Antialiasing, true);
  painter->setRenderHint(QPainter::TextAntialiasing, true);
  painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

  // QPainter 的 GL paint engine 只在 begin() 时关过深度/模板/裁剪测试。
  // beginNativePainting() 之后本帧又打开了 GL_DEPTH_TEST，若不复位，文字会被
  // 地图几何/点云的深度缓冲遮挡——表现为拖动地图时站点 ID 时有时无。
  // 这里显式回到 2D 叠加绘制需要的状态；下一帧开头会重新声明 3D 状态。
  gl_->glDisable(GL_DEPTH_TEST);
  gl_->glDepthMask(GL_FALSE);
  gl_->glDisable(GL_STENCIL_TEST);
  gl_->glDisable(GL_SCISSOR_TEST);
  gl_->glBindVertexArray(0);
  gl_->glUseProgram(0);

  // 分块导出时这里不能画叠加层：每块只覆盖整幅画面的一个子矩形。
  if (!suppressOverlays_)
  {
    drawVehicleImage(*painter);
    drawVehicleCenterDot(*painter, rect());
    drawTexts(*painter, rect());

    // 框选矩形用 QPainter 画在最上层
    if (boxSelectActive_)
    {
      painter->setPen(QPen(palette_.selectionStroke, 1.0, Qt::DashLine));
      painter->setBrush(palette_.selectionFill);
      painter->drawRect(QRect(boxSelectStart_, boxSelectCurrent_).normalized());
    }
  }
  stats.textItems = geometry_.texts.size();

  lastFrameStats_ = stats;

  if (renderTraceEnabled())
  {
    tracePaintNs_ += paintTimer.nsecsElapsed();
    ++traceFrames_;
    if (traceFrames_ % 120 == 0)
    {
      const double seconds = static_cast<double>(traceTimer_.nsecsElapsed()) / 1.0e9;
      const double avgMs = seconds > 0.0 ? seconds * 1000.0 / 120.0 : 0.0;
      std::fprintf(stderr,
                   "[render] frames=%d avg=%.2f ms (%.1f FPS) paint=%.2f ms drawCalls=%d "
                   "primitives=%d texts=%d\n",
                   traceFrames_, avgMs, avgMs > 0.0 ? 1000.0 / avgMs : 0.0,
                   static_cast<double>(tracePaintNs_) / 120.0 / 1.0e6, stats.drawCalls,
                   stats.primitives, stats.textItems);
      traceTimer_.restart();
      tracePaintNs_ = 0;
    }
  }
}

double GlMapView::pointCloudImagePixelsPerMeter() const
{
  double nativePixelsPerMeter = 0.0;
  for (const MapImageLayer& layer : imageLayers_)
  {
    if (!layer.isValid() || layer.worldRect.width() <= 0.0 ||
        layer.worldRect.height() <= 0.0)
    {
      continue;
    }
    nativePixelsPerMeter =
        std::max({nativePixelsPerMeter,
                  static_cast<double>(layer.image.width()) / layer.worldRect.width(),
                  static_cast<double>(layer.image.height()) / layer.worldRect.height()});
  }
  return nativePixelsPerMeter;
}

QSize GlMapView::recommendedSnapshotSize() const
{
  const int logicalWidth = std::max(1, width());
  const int logicalHeight = std::max(1, height());
  const qreal widgetDpr = devicePixelRatioF() > 0.0 ? devicePixelRatioF() : 1.0;

  double ratio = 2.0 * widgetDpr;
  if (camera_.mode() == ViewMode::TopDownOrtho && camera_.scale() > 0.0)
  {
    const double nativePixelsPerMeter = pointCloudImagePixelsPerMeter();
    if (nativePixelsPerMeter > 0.0)
    {
      ratio = std::max(ratio, nativePixelsPerMeter / camera_.scale());
    }
  }

  const double widthPx = std::max(1.0, std::round(logicalWidth * ratio));
  const double heightPx = std::max(1.0, std::round(logicalHeight * ratio));
  return QSize(static_cast<int>(widthPx), static_cast<int>(heightPx));
}

double GlMapView::visiblePointCloudImagePixelsPerMeter() const
{
  if (camera_.mode() != ViewMode::TopDownOrtho)
  {
    return 0.0;
  }
  const QRectF visible = camera_.visibleWorldRect();
  if (!visible.isValid() || visible.isEmpty())
  {
    return 0.0;
  }

  double nativePixelsPerMeter = 0.0;
  for (const MapImageLayer& layer : imageLayers_)
  {
    if (!layer.isValid() || layer.worldRect.width() <= 0.0 ||
        layer.worldRect.height() <= 0.0 || !visible.intersects(layer.worldRect))
    {
      continue;
    }
    nativePixelsPerMeter =
        std::max({nativePixelsPerMeter,
                  static_cast<double>(layer.image.width()) / layer.worldRect.width(),
                  static_cast<double>(layer.image.height()) / layer.worldRect.height()});
  }
  return nativePixelsPerMeter;
}

double GlMapView::viewportSnapshotPointCloudPixelsPerMeter() const
{
  return visiblePointCloudImagePixelsPerMeter();
}

QSize GlMapView::recommendedViewportSnapshotSize() const
{
  ViewportExportInput input;
  input.viewportSize = size();
  input.devicePixelRatio = devicePixelRatioF();
  input.orthographic = camera_.mode() == ViewMode::TopDownOrtho;
  input.screenPixelsPerMeter = input.orthographic ? camera_.scale() : 0.0;
  input.nativePointCloudPixelsPerMeter = visiblePointCloudImagePixelsPerMeter();
  return viewportExportPixelSize(input);
}

QMatrix4x4 GlMapView::renderViewProjection() const
{
  const QMatrix4x4 viewProjection = camera_.viewProjection();
  if (!offscreenNdcAdjustEnabled_)
  {
    return viewProjection;
  }
  return offscreenNdcAdjust_ * viewProjection;
}

void GlMapView::flushDeferredViewportUpdates()
{
  QVector<std::function<void()>> updates;
  updates.swap(deferredViewportUpdates_);
  for (const std::function<void()>& update : updates)
  {
    if (update)
    {
      update();
    }
  }
}

bool GlMapView::capturePointCloudExport(PointCloudExportSpec* spec, QString* error) const
{
  if (error != nullptr)
  {
    error->clear();
  }
  auto fail = [error](const QString& message) {
    if (error != nullptr)
    {
      *error = message;
    }
    return false;
  };

  if (spec == nullptr)
  {
    return fail(QStringLiteral("导出规格为空"));
  }
  const QSize logicalSize(width(), height());
  if (logicalSize.width() <= 0 || logicalSize.height() <= 0)
  {
    return fail(QStringLiteral("当前画布尺寸无效，无法记录导出范围"));
  }

  PointCloudExportSpec frozen;
  frozen.rangeMeters = QSizeF();
  // 导出图默认不带车体（车体 PNG 图标、STL/方块箭头和中心红点都不画）；
  // 现场确需保留时在 deployment 配置里显式打开。
  frozen.includeVehicle =
      ConfigStore::boolValue(QStringLiteral("export_pointcloud_include_vehicle"), false);
  if (camera_.mode() == ViewMode::TopDownOrtho)
  {
    if (!(camera_.scale() > 0.0) || !std::isfinite(camera_.scale()))
    {
      return fail(QStringLiteral("当前画布米制比例无效，无法导出点云"));
    }
    const QSizeF visibleMeters(
        static_cast<double>(logicalSize.width()) / camera_.scale(),
        static_cast<double>(logicalSize.height()) / camera_.scale());
    const QSize outputSize = pointCloudExportPixelSize(visibleMeters);
    if (outputSize.isEmpty())
    {
      return fail(QStringLiteral("当前视野范围无法按 1 m 刻度转换为有效图片"));
    }
    Camera targetCamera;
    if (!standardPointCloudExportCamera(camera_, outputSize, &targetCamera))
    {
      return fail(QStringLiteral("无法构造 1 m 标准比例导出相机"));
    }
    frozen.outputSize = outputSize;
    frozen.camera = targetCamera;
    frozen.logicalViewport = outputSize;
    frozen.pixelRatio = 1.0;
    frozen.standardMeters = true;
    frozen.rangeMeters = visibleMeters;
  }
  else
  {
    // 透视没有统一的 m/px：保留旧导出尺寸规则和当前投影，只冻结此刻的相机。
    const QSize outputSize = recommendedViewportSnapshotSize();
    if (outputSize.isEmpty())
    {
      return fail(QStringLiteral("当前透视视野的导出尺寸无效"));
    }
    Camera targetCamera = camera_;
    targetCamera.setViewport(QSizeF(logicalSize));
    const qreal pixelRatio =
        static_cast<qreal>(outputSize.width()) / std::max(1, logicalSize.width());
    if (!(pixelRatio > 0.0) || !std::isfinite(pixelRatio))
    {
      return fail(QStringLiteral("当前透视视野的导出像素比无效"));
    }
    frozen.outputSize = outputSize;
    frozen.camera = targetCamera;
    frozen.logicalViewport = logicalSize;
    frozen.pixelRatio = pixelRatio;
    frozen.standardMeters = false;
  }
  *spec = frozen;
  return true;
}

bool GlMapView::beginPointCloudExportSnapshot(const PointCloudExportSpec& spec,
                                              QString* error)
{
  return beginFrozenViewportSnapshot(spec, error);
}

bool GlMapView::beginViewportSnapshot(const QSize& pixelSize, QString* error)
{
  if (error != nullptr)
  {
    error->clear();
  }
  if (pixelSize.width() <= 0 || pixelSize.height() <= 0)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("当前视野的导出尺寸无效");
    }
    return false;
  }
  if (width() <= 0 || height() <= 0)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("画布尺寸无效，无法导出当前视野");
    }
    return false;
  }
  PointCloudExportSpec legacy;
  legacy.outputSize = pixelSize;
  legacy.camera = camera_;
  legacy.camera.setViewport(QSizeF(width(), height()));
  legacy.logicalViewport = QSize(width(), height());
  legacy.pixelRatio = static_cast<qreal>(pixelSize.width()) / std::max(1, width());
  legacy.standardMeters = false;
  legacy.rangeMeters = QSizeF();
  // 旧的按当前视野快照接口仍保持原行为：车体照常绘制。
  legacy.includeVehicle = true;
  return beginFrozenViewportSnapshot(legacy, error);
}

bool GlMapView::beginFrozenViewportSnapshot(const PointCloudExportSpec& spec, QString* error)
{
  if (error != nullptr)
  {
    error->clear();
  }
  auto fail = [error](const QString& message) {
    if (error != nullptr)
    {
      *error = message;
    }
    return false;
  };

  if (viewportSnapshotActive_)
  {
    return fail(QStringLiteral("已有正在进行的视野导出，请等待完成或取消"));
  }
  if (spec.outputSize.width() <= 0 || spec.outputSize.height() <= 0)
  {
    return fail(QStringLiteral("当前视野的导出尺寸无效"));
  }
  if (spec.logicalViewport.width() <= 0 || spec.logicalViewport.height() <= 0)
  {
    return fail(QStringLiteral("导出逻辑视口无效"));
  }
  if (!(spec.pixelRatio > 0.0) || !std::isfinite(spec.pixelRatio))
  {
    return fail(QStringLiteral("导出像素比无效"));
  }
  if (!isGlReady() || !renderingActive_)
  {
    return fail(QStringLiteral("当前环境无法离屏重绘，不能用超高清方式导出"));
  }
  QOpenGLContext* context = this->context();
  if (context == nullptr || !context->isValid())
  {
    return fail(QStringLiteral("OpenGL 上下文不可用，无法导出当前视野"));
  }

  Camera renderCamera = spec.camera;
  renderCamera.setViewport(QSizeF(spec.logicalViewport));
  viewportSnapshotCamera_ = renderCamera;
  viewportSnapshotLogicalSize_ = spec.logicalViewport;
  viewportSnapshotOutputSize_ = spec.outputSize;
  viewportSnapshotPixelRatio_ = spec.pixelRatio;
  viewportSnapshotStandardMeters_ = spec.standardMeters;
  viewportSnapshotIncludeVehicle_ = spec.includeVehicle;
  viewportSnapshotComposing_ = false;
  viewportSnapshotTargetGeometryPending_ = spec.standardMeters;
  viewportSnapshotActive_ = true;
  deferredViewportUpdates_.clear();
  return true;
}

QImage GlMapView::renderViewportSnapshotTile(const QRect& pixelRect, QString* error)
{
  if (error != nullptr)
  {
    error->clear();
  }
  if (!viewportSnapshotActive_)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("尚未开始视野导出");
    }
    return QImage();
  }
  const QRect outputRect(QPoint(0, 0), viewportSnapshotOutputSize_);
  if (pixelRect.isEmpty() || !outputRect.contains(pixelRect))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("视野导出瓦片区域无效");
    }
    return QImage();
  }
  if (!isGlReady())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("OpenGL 不可用，导出已取消");
    }
    return QImage();
  }

  QOpenGLContext* context = this->context();
  if (context == nullptr || !context->isValid())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("OpenGL 上下文不可用，导出已取消");
    }
    return QImage();
  }

  makeCurrent();
  if (QOpenGLContext::currentContext() != context)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法激活 OpenGL 上下文，导出已取消");
    }
    return QImage();
  }

  const Camera oldCamera = camera_;
  const QSize oldPixelSize = offscreenPixelSize_;
  const QPoint oldViewportOrigin = offscreenViewportOrigin_;
  const QSize oldViewportSize = offscreenViewportSize_;
  const qreal oldPointScale = offscreenGlPointScale_;
  const qreal oldMarkerRatio = offscreenMarkerPixelRatio_;
  const bool oldSuppress = suppressOverlays_;
  const bool oldNdcEnabled = offscreenNdcAdjustEnabled_;
  const QMatrix4x4 oldNdc = offscreenNdcAdjust_;
  QOpenGLPaintDevice* oldPaintDevice = exportPaintDevice_;

  camera_ = viewportSnapshotCamera_;
  offscreenPixelSize_ = viewportSnapshotOutputSize_;
  offscreenViewportOrigin_ = QPoint(0, 0);
  offscreenViewportSize_ = pixelRect.size();
  offscreenGlPointScale_ = viewportSnapshotPixelRatio_;
  offscreenMarkerPixelRatio_ = viewportSnapshotPixelRatio_;
  offscreenNdcAdjustEnabled_ = true;
  suppressOverlays_ = true;

  const double outputWidth = std::max(1, viewportSnapshotOutputSize_.width());
  const double outputHeight = std::max(1, viewportSnapshotOutputSize_.height());
  const double tileWidth = std::max(1, pixelRect.width());
  const double tileHeight = std::max(1, pixelRect.height());
  QMatrix4x4 ndcAdjust;
  ndcAdjust.setToIdentity();
  ndcAdjust(0, 0) = static_cast<float>(outputWidth / tileWidth);
  ndcAdjust(0, 3) = static_cast<float>(
      (outputWidth - 2.0 * pixelRect.x() - tileWidth) / tileWidth);
  ndcAdjust(1, 1) = static_cast<float>(outputHeight / tileHeight);
  ndcAdjust(1, 3) = static_cast<float>(
      (2.0 * pixelRect.y() + tileHeight - outputHeight) / tileHeight);
  offscreenNdcAdjust_ = ndcAdjust;

  auto restore = [&]() {
    camera_ = oldCamera;
    offscreenPixelSize_ = oldPixelSize;
    offscreenViewportOrigin_ = oldViewportOrigin;
    offscreenViewportSize_ = oldViewportSize;
    offscreenGlPointScale_ = oldPointScale;
    offscreenMarkerPixelRatio_ = oldMarkerRatio;
    suppressOverlays_ = oldSuppress;
    offscreenNdcAdjustEnabled_ = oldNdcEnabled;
    offscreenNdcAdjust_ = oldNdc;
    exportPaintDevice_ = oldPaintDevice;
  };

  QImage result;
  QString failure;
  // 不能读 context->format().samples()：QOpenGLWidget 会把它清成 0，
  // 这里显式请求画布同一档 MSAA（驱动不支持时 QOpenGLFramebufferObject 会截断，
  // 无效则下面回退到 0 采样）。
  int samples = kCanvasMsaaSamples;
  QOpenGLFramebufferObjectFormat format;
  format.setAttachment(QOpenGLFramebufferObject::Depth);
  format.setSamples(samples);
  std::unique_ptr<QOpenGLFramebufferObject> fbo(
      new QOpenGLFramebufferObject(pixelRect.size(), format));
  if (!fbo->isValid() && samples > 0)
  {
    samples = 0;
    format.setSamples(0);
    fbo.reset(new QOpenGLFramebufferObject(pixelRect.size(), format));
  }
  if (!fbo->isValid())
  {
    failure = QStringLiteral("显存不足，无法创建 %1×%2 的导出瓦片")
                  .arg(pixelRect.width())
                  .arg(pixelRect.height());
  }
  else
  {
    fbo->bind();
    {
      QOpenGLPaintDevice paintDevice(pixelRect.size());
      paintDevice.setDevicePixelRatio(viewportSnapshotPixelRatio_);
      exportPaintDevice_ = &paintDevice;
      if (viewportSnapshotTargetGeometryPending_)
      {
        // 路线的像素宽度下限等几何缓存依赖导出比例；标准导出首块必须按当前
        // 目标相机重建，不能沿用实时屏幕绘制留下的三角形。放在块内同步执行，
        // 避免 begin 后被一次普通重绘提前清掉 dirty。
        markersDirty_ = true;
      }
      paintGL();
      viewportSnapshotTargetGeometryPending_ = false;
      exportPaintDevice_ = nullptr;
    }
    fbo->release();
    result = fbo->toImage();
    if (result.isNull())
    {
      failure = QStringLiteral("读取导出瓦片失败");
    }
    else
    {
      result.setDevicePixelRatio(1.0);
    }
  }

  restore();
  doneCurrent();

  if (!failure.isEmpty())
  {
    if (error != nullptr)
    {
      *error = failure;
    }
    return QImage();
  }
  return result;
}

bool GlMapView::composeViewportSnapshot(QImage* target, QString* error)
{
  if (error != nullptr)
  {
    error->clear();
  }
  if (!viewportSnapshotActive_)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("尚未开始视野导出");
    }
    return false;
  }
  if (target == nullptr || target->isNull() || target->size() != viewportSnapshotOutputSize_)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("视野导出的成图尺寸不匹配");
    }
    return false;
  }

  const Camera oldCamera = camera_;
  camera_ = viewportSnapshotCamera_;

  viewportSnapshotComposing_ = true;
  const qreal oldTargetDpr = target->devicePixelRatio();
  target->setDevicePixelRatio(viewportSnapshotPixelRatio_);
  QRect logicalViewport(QPoint(0, 0), viewportSnapshotLogicalSize_);
  bool ok = true;
  {
    QPainter painter(target);
    if (!painter.isActive())
    {
      ok = false;
    }
    else
    {
      painter.setRenderHint(QPainter::Antialiasing, true);
      painter.setRenderHint(QPainter::TextAntialiasing, true);
      painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
      if (viewportSnapshotIncludeVehicle_)
      {
        drawVehicleImage(painter);
        drawVehicleCenterDot(painter, logicalViewport, 1.0);
      }
      drawTexts(painter, logicalViewport, 1.0);
    }
  }
  target->setDevicePixelRatio(oldTargetDpr);
  viewportSnapshotComposing_ = false;

  camera_ = oldCamera;

  if (!ok && error != nullptr)
  {
    *error = QStringLiteral("无法在导出成图上绘制标注");
  }
  return ok;
}

void GlMapView::endViewportSnapshot()
{
  if (!viewportSnapshotActive_)
  {
    return;
  }
  viewportSnapshotActive_ = false;
  viewportSnapshotOutputSize_ = QSize();
  viewportSnapshotLogicalSize_ = QSize();
  viewportSnapshotPixelRatio_ = 1.0;
  const bool restoreTargetMarkerGeometry = viewportSnapshotStandardMeters_;
  viewportSnapshotStandardMeters_ = false;
  viewportSnapshotIncludeVehicle_ = true;
  viewportSnapshotComposing_ = false;
  viewportSnapshotTargetGeometryPending_ = false;
  flushDeferredViewportUpdates();
  if (restoreTargetMarkerGeometry)
  {
    // 导出结束后丢弃按 80 px/m 生成的线宽几何，让下一次屏幕绘制按当前缩放重建。
    markersDirty_ = true;
    update();
  }
}

QImage GlMapView::renderSnapshot(const QSize& pixelSize, QString* error)
{
  const qreal exportDpr =
      std::max<qreal>(0.01, static_cast<qreal>(pixelSize.width()) / std::max(1, width()));
  return renderSnapshotInternal(pixelSize, rect(), exportDpr, true, true, error);
}

QImage GlMapView::renderSnapshotInternal(const QSize& pixelSize, const QRect& logicalViewport,
                                         qreal exportDpr, bool includeBoxSelection,
                                         bool syncCameraViewport, QString* error)
{
  if (error != nullptr)
  {
    error->clear();
  }
  if (pixelSize.isEmpty() || pixelSize.width() <= 0 || pixelSize.height() <= 0)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("导出尺寸无效");
    }
    return QImage();
  }
  if (!isGlReady() || !renderingActive_)
  {
    const QImage frame = grabFramebuffer();
    if (frame.isNull())
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("画布尚未就绪，无法导出图片");
      }
      return QImage();
    }
    if (error != nullptr)
    {
      *error = QStringLiteral("当前环境无法离屏重绘，已按截屏放大导出（清晰度受限）");
    }
    return frame.scaled(pixelSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  }

  QOpenGLContext* context = this->context();
  if (context == nullptr || !context->isValid())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("OpenGL 上下文不可用，无法导出图片");
    }
    return QImage();
  }
  makeCurrent();
  if (QOpenGLContext::currentContext() != context)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法激活 OpenGL 上下文，导出已取消");
    }
    return QImage();
  }

  const QSizeF oldViewport = camera_.viewport();
  if (syncCameraViewport)
  {
    updateViewportFromWidget();
  }
  exportDpr = std::max<qreal>(0.01, exportDpr);
  offscreenGlPointScale_ = syncCameraViewport ? devicePixelRatioF() : 1.0;
  offscreenMarkerPixelRatio_ = syncCameraViewport ? devicePixelRatioF() : exportDpr;

  GLint maxViewport[2] = {0, 0};
  gl_->glGetIntegerv(GL_MAX_VIEWPORT_DIMS, maxViewport);
  if (maxViewport[0] > 0 && maxViewport[1] > 0 &&
      (pixelSize.width() > maxViewport[0] || pixelSize.height() > maxViewport[1]))
  {
    camera_.setViewport(oldViewport);
    doneCurrent();
    if (error != nullptr)
    {
      *error = QStringLiteral("显卡视口上限 %1×%2，无法渲染 %3×%4 的导出图")
                   .arg(maxViewport[0])
                   .arg(maxViewport[1])
                   .arg(pixelSize.width())
                   .arg(pixelSize.height());
    }
    return QImage();
  }

  QImage image(pixelSize, QImage::Format_ARGB32_Premultiplied);
  if (image.isNull())
  {
    camera_.setViewport(oldViewport);
    doneCurrent();
    if (error != nullptr)
    {
      *error = QStringLiteral("内存不足，无法创建 %1×%2 的导出图像")
                   .arg(pixelSize.width())
                   .arg(pixelSize.height());
    }
    return QImage();
  }

  constexpr int kTileSize = 2048;
  // 同 renderViewportSnapshotTile：显式请求画布 MSAA，不读被
  // QOpenGLWidget 清零的上下文 samples。
  int samples = kCanvasMsaaSamples;
  bool ok = true;
  QString failure;

  offscreenPixelSize_ = pixelSize;

  for (int y = 0; y < pixelSize.height() && ok; y += kTileSize)
  {
    for (int x = 0; x < pixelSize.width() && ok; x += kTileSize)
    {
      const int tileWidth = std::min(kTileSize, pixelSize.width() - x);
      const int tileHeight = std::min(kTileSize, pixelSize.height() - y);

      QOpenGLFramebufferObjectFormat format;
      format.setAttachment(QOpenGLFramebufferObject::Depth);
      format.setSamples(samples);
      std::unique_ptr<QOpenGLFramebufferObject> fbo(
          new QOpenGLFramebufferObject(QSize(tileWidth, tileHeight), format));
      if (!fbo->isValid() && samples > 0)
      {
        samples = 0;
        format.setSamples(0);
        fbo.reset(new QOpenGLFramebufferObject(QSize(tileWidth, tileHeight), format));
      }
      if (!fbo->isValid())
      {
        ok = false;
        failure = QStringLiteral("显存不足，无法创建 %1×%2 的导出缓冲")
                      .arg(tileWidth)
                      .arg(tileHeight);
        break;
      }

      fbo->bind();
      offscreenViewportOrigin_ = QPoint(-x, y + tileHeight - pixelSize.height());
      suppressOverlays_ = true;
      {
        QOpenGLPaintDevice paintDevice(QSize(tileWidth, tileHeight));
        paintDevice.setDevicePixelRatio(exportDpr);
        exportPaintDevice_ = &paintDevice;
        paintGL();
        exportPaintDevice_ = nullptr;
      }
      suppressOverlays_ = false;
      fbo->release();

      QImage tile = fbo->toImage();
      if (tile.isNull())
      {
        ok = false;
        failure = QStringLiteral("读取导出缓冲失败");
        break;
      }
      if (tile.format() != image.format())
      {
        tile = tile.convertToFormat(image.format());
      }
      if (tile.width() != tileWidth || tile.height() != tileHeight)
      {
        ok = false;
        failure = QStringLiteral("导出缓冲尺寸异常（%1×%2，应为 %3×%4）")
                      .arg(tile.width())
                      .arg(tile.height())
                      .arg(tileWidth)
                      .arg(tileHeight);
        break;
      }
      for (int row = 0; row < tileHeight; ++row)
      {
        std::memcpy(image.scanLine(y + row) + x * 4, tile.constScanLine(row),
                    static_cast<std::size_t>(tileWidth) * 4);
      }
    }
  }

  offscreenPixelSize_ = QSize();
  offscreenViewportOrigin_ = QPoint();
  offscreenGlPointScale_ = 1.0;
  offscreenMarkerPixelRatio_ = 0.0;
  suppressOverlays_ = false;
  exportPaintDevice_ = nullptr;

  if (!ok)
  {
    camera_.setViewport(oldViewport);
    doneCurrent();
    if (error != nullptr)
    {
      *error = failure;
    }
    return QImage();
  }

  doneCurrent();

  image.setDevicePixelRatio(exportDpr);
  {
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    drawVehicleImage(painter);
    const double overlayPixelScale =
        syncCameraViewport ? 1.0 : 1.0 / std::max<qreal>(0.01, exportDpr);
    drawVehicleCenterDot(painter, logicalViewport, overlayPixelScale);
    // 整幅导出把字号上下限换算到输出像素：10px 逻辑字不再被 dpr 放大成巨块。
    drawTexts(painter, logicalViewport,
              syncCameraViewport ? 1.0 : 1.2 / std::max<qreal>(0.01, exportDpr));
    if (includeBoxSelection && boxSelectActive_)
    {
      painter.setPen(QPen(palette_.selectionStroke, 1.0, Qt::DashLine));
      painter.setBrush(palette_.selectionFill);
      painter.drawRect(QRect(boxSelectStart_, boxSelectCurrent_).normalized());
    }
  }
  image.setDevicePixelRatio(1.0);
  camera_.setViewport(oldViewport);

  const int sampleXs[3] = {0, image.width() / 2, image.width() - 1};
  const int sampleYs[3] = {0, image.height() / 2, image.height() - 1};
  bool hasOpaquePixel = false;
  for (int sy : sampleYs)
  {
    for (int sx : sampleXs)
    {
      if (qAlpha(image.pixel(sx, sy)) != 0)
      {
        hasOpaquePixel = true;
        break;
      }
    }
    if (hasOpaquePixel)
    {
      break;
    }
  }
  if (!hasOpaquePixel)
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("渲染结果为空（画布未绘制或 GL 上下文丢失），已取消导出");
    }
    return QImage();
  }

  return image;
}

void GlMapView::uploadVehicleMesh()
{
  vehicleMeshDirty_ = false;
  vehicleMesh_.ready = false;
  vehicleMesh_.indexCount = 0;

  if (vehicleMeshData_.isEmpty() || !isGlReady())
  {
    return;
  }

  QVector<float> vertices;
  vertices.resize(static_cast<int>(vehicleMeshData_.vertices.size()));
  std::copy(vehicleMeshData_.vertices.begin(), vehicleMeshData_.vertices.end(),
            vertices.begin());
  QVector<unsigned int> indices;
  indices.resize(static_cast<int>(vehicleMeshData_.indices.size()));
  std::copy(vehicleMeshData_.indices.begin(), vehicleMeshData_.indices.end(),
            indices.begin());

  vehicleMesh_.vao.create();
  vehicleMesh_.vao.bind();

  vehicleMesh_.vbo.create();
  vehicleMesh_.vbo.bind();
  vehicleMesh_.vbo.allocate(vertices.constData(),
                            vertices.size() * static_cast<int>(sizeof(float)));
  gl_->glEnableVertexAttribArray(0);
  gl_->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, kMeshStride * sizeof(float),
                             reinterpret_cast<void*>(0));
  gl_->glEnableVertexAttribArray(1);
  gl_->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, kMeshStride * sizeof(float),
                             reinterpret_cast<void*>(3 * sizeof(float)));

  vehicleMesh_.ibo.create();
  vehicleMesh_.ibo.bind();
  vehicleMesh_.ibo.allocate(indices.constData(),
                            indices.size() * static_cast<int>(sizeof(unsigned int)));
  vehicleMesh_.indexCount = indices.size();

  vehicleMesh_.vao.release();
  vehicleMesh_.vbo.release();
  vehicleMesh_.ibo.release();
  vehicleMesh_.ready = true;
}

QMatrix4x4 GlMapView::vehicleModelWorldMatrix() const
{
  if (vehicleMeshData_.isEmpty())
  {
    return QMatrix4x4();
  }
  return vehicleModelMatrix(vehicleMeshData_, vehicleAdjust_, vehiclePoseX_, vehiclePoseY_,
                            vehiclePoseYaw_);
}

void GlMapView::uploadMarkers()
{
  triangleVertices_.clear();
  triangleVertices_.reserve((geometry_.triangles.size() + geometry_.lineList.size() * 3 +
                             geometry_.lineStrips.size() * 12) *
                            kFlatStride);
  auto appendTriangle = [this](const TriangleVertex& vertex) {
    triangleVertices_ << vertex.position.x() << vertex.position.y() << vertex.position.z()
                      << vertex.color.r << vertex.color.g << vertex.color.b << vertex.color.a;
  };
  for (const auto& vertex : geometry_.triangles)
  {
    appendTriangle(vertex);
  }

  // ---- 线：展开成三角形，交给 MSAA 抗锯齿 ----
  // GL_LINES 的宽线在 3.3 Core 里是弃用特性，多数驱动**不做抗锯齿**（即使开了
  // MSAA），所以这里统一转成四边形；同时按当前缩放保证至少 1.2 px 宽，
  // 缩到全景时路线也不会细到看不见。
  const double pixelsPerMeter = std::max(1e-6, markerPixelsPerMeter());
  LineExpandOptions options;
  options.minWorldWidth = static_cast<float>(1.2 / pixelsPerMeter);
  options.extendCap = true;

  QVector<TriangleVertex> lineQuads;
  lineQuads.reserve(geometry_.lineList.size() * 3 + geometry_.lineStrips.size() * 12);
  appendLineListQuads(geometry_.lineList, options, &lineQuads);
  for (const auto& strip : geometry_.lineStrips)
  {
    appendLineStripQuads(strip, options, &lineQuads);
  }
  for (const auto& vertex : lineQuads)
  {
    appendTriangle(vertex);
  }

  if (!triangleVertices_.isEmpty())
  {
    flatVao_.bind();
    flatVbo_.bind();
    flatVbo_.allocate(triangleVertices_.size() * static_cast<int>(sizeof(float)));
    flatVao_.release();
    flatVbo_.release();
  }

  // 图元变化后重建实例数组；箭头按当前比例重建一次（之后只在缩放时重算）。
  buildMarkerInstances();
  buildArrowInstances(markerPixelsPerMeter());
}

void GlMapView::buildMarkerInstances()
{
  sphereInstances_.clear();
  sphereInstances_.reserve(geometry_.spheres.size() * kInstanceStride);
  for (const auto& sphere : geometry_.spheres)
  {
    appendInstance(&sphereInstances_,
                   instanceMatrix(sphere.center, sphere.radii * 2.0f, QVector3D(0, 0, 1)),
                   sphere.color);
  }

  boxInstances_.clear();
  boxInstances_.reserve(geometry_.boxes.size() * kInstanceStride);
  for (const auto& box : geometry_.boxes)
  {
    appendInstance(&boxInstances_, box.transform, box.color);
  }
}

void GlMapView::buildVehicleMarkerInstances()
{
  vehicleSphereInstances_.clear();
  vehicleBoxInstances_.clear();
  vehicleSphereInstances_.reserve(vehicleGeometry_.spheres.size() * kInstanceStride);
  for (const auto& sphere : vehicleGeometry_.spheres)
  {
    appendInstance(&vehicleSphereInstances_,
                   instanceMatrix(sphere.center, sphere.radii * 2.0f, QVector3D(0, 0, 1)),
                   sphere.color);
  }
  vehicleBoxInstances_.reserve(vehicleGeometry_.boxes.size() * kInstanceStride);
  for (const auto& box : vehicleGeometry_.boxes)
  {
    appendInstance(&vehicleBoxInstances_, box.transform, box.color);
  }
}

void GlMapView::buildVehicleArrowInstances(double pixelsPerMeter)
{
  vehicleArrowShaftInstances_.clear();
  vehicleArrowHeadInstances_.clear();
  vehicleArrowInstancesPixelsPerMeter_ = pixelsPerMeter;

  for (const auto& arrow : vehicleGeometry_.arrows)
  {
    const QVector3D delta = arrow.end - arrow.start;
    const float length = delta.length();
    if (length <= 1e-5f)
    {
      continue;
    }
    if (!arrowVisibleAtScale(arrow.headDiameter, length, pixelsPerMeter))
    {
      continue;
    }
    const QVector3D direction = delta / length;
    const float headLength = std::min(arrow.headLength, length * 0.9f);
    const QVector3D headStart = arrow.end - direction * headLength;
    const QVector3D shaftCenter = (arrow.start + headStart) * 0.5f;
    const float shaftLength = (headStart - arrow.start).length();
    if (shaftLength > 1e-4f)
    {
      appendInstance(
          &vehicleArrowShaftInstances_,
          instanceMatrix(shaftCenter,
                         QVector3D(arrow.shaftDiameter, arrow.shaftDiameter, shaftLength),
                         direction),
          arrow.color);
    }
    appendInstance(&vehicleArrowHeadInstances_,
                   instanceMatrix((headStart + arrow.end) * 0.5f,
                                  QVector3D(arrow.headDiameter, arrow.headDiameter, headLength),
                                  direction),
                   arrow.color);
  }
}

void GlMapView::buildArrowInstances(double pixelsPerMeter)
{
  arrowShaftInstances_.clear();
  arrowHeadInstances_.clear();
  arrowInstancesPixelsPerMeter_ = pixelsPerMeter;

  for (const auto& arrow : geometry_.arrows)
  {
    const QVector3D delta = arrow.end - arrow.start;
    const float length = delta.length();
    if (length <= 1e-5f)
    {
      continue;
    }
    // 缩得太小时箭头只剩几个像素、看起来像线上的噪点：直接不画（"缩小隐藏"）。
    if (!arrowVisibleAtScale(arrow.headDiameter, length, pixelsPerMeter))
    {
      continue;
    }
    const QVector3D direction = delta / length;
    const float headLength = std::min(arrow.headLength, length * 0.9f);
    const QVector3D headStart = arrow.end - direction * headLength;
    const QVector3D shaftCenter = (arrow.start + headStart) * 0.5f;
    const float shaftLength = (headStart - arrow.start).length();

    if (shaftLength > 1e-4f)
    {
      appendInstance(&arrowShaftInstances_,
                     instanceMatrix(shaftCenter,
                                    QVector3D(arrow.shaftDiameter, arrow.shaftDiameter, shaftLength),
                                    direction),
                     arrow.color);
    }
    appendInstance(&arrowHeadInstances_,
                   instanceMatrix((headStart + arrow.end) * 0.5f,
                                  QVector3D(arrow.headDiameter, arrow.headDiameter, headLength),
                                  direction),
                   arrow.color);
  }
}

void GlMapView::uploadPointCloud()
{
  pointVertices_.clear();
  pointVboValid_ = false;
  pointVertexCount_ = 0;
  if (pointCloud_.isEmpty())
  {
    pointZMin_ = 0.0f;
    pointZMax_ = 0.0f;
    return;
  }

  QVector3D low;
  QVector3D high;
  pointCloud_.bounds(&low, &high);
  pointZMin_ = low.z();
  pointZMax_ = high.z();

  pointVertices_.reserve(static_cast<int>(pointCloud_.size()) * 4);
  for (const auto& point : pointCloud_.points)
  {
    pointVertices_ << point.x << point.y << point.z << point.z;
  }

  if (!pointVbo_.isCreated())
  {
    // 上下文还没就绪：保持 dirty，下一次 paintGL 再试。
    pointCloudDirty_ = true;
    return;
  }

  // 整块点云只传一次显存。放在这里而不是 paintGL 里，是性能关键：
  // 每帧重传百万级点云会让平移/缩放直接卡死。
  pointVbo_.bind();
  pointVbo_.allocate(pointVertices_.constData(),
                     pointVertices_.size() * static_cast<int>(sizeof(float)));
  pointVbo_.release();
  pointVertexCount_ = pointVertices_.size() / 4;
  pointVboValid_ = true;

  // 顶点已经在显存里，CPU 这份可以放掉：百万级点云能省下一半内存。
  pointVertices_.clear();
  pointVertices_.squeeze();
}

void GlMapView::applyPendingImagePatches()
{
  if (gl_ == nullptr || pendingImagePatches_.isEmpty())
  {
    return;
  }

  QVector<PendingImagePatch> patches;
  patches.swap(pendingImagePatches_);
  for (const PendingImagePatch& pending : patches)
  {
    const auto texture = imageTextures_.constFind(pending.id);
    if (texture == imageTextures_.constEnd() || texture->name == 0 || texture->lumaMask)
    {
      continue;
    }
    // 纹理被 GL_MAX_TEXTURE_SIZE 缩小过时，整图坐标不能直接作为 subimage 坐标；
    // 丢弃局部补丁，松开鼠标后的整图提交会补齐。
    if (texture->uploadedWidth != texture->sourceWidth ||
        texture->uploadedHeight != texture->sourceHeight ||
        texture->sourceWidth <= 0 || texture->sourceHeight <= 0)
    {
      continue;
    }

    QImage patch = pending.patch;
    if (patch.format() != QImage::Format_RGBA8888)
    {
      patch = patch.convertToFormat(QImage::Format_RGBA8888);
    }
    const QRect target(pending.topLeft, patch.size());
    const QRect clipped = target.intersected(
        QRect(0, 0, texture->sourceWidth, texture->sourceHeight));
    if (patch.isNull() || clipped.isEmpty())
    {
      continue;
    }
    if (clipped != target)
    {
      patch = patch.copy(clipped.translated(-pending.topLeft));
    }

    gl_->glBindTexture(GL_TEXTURE_2D, texture->name);
    gl_->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl_->glPixelStorei(GL_UNPACK_ROW_LENGTH, patch.bytesPerLine() / 4);
    gl_->glTexSubImage2D(GL_TEXTURE_2D, 0, clipped.x(), clipped.y(), patch.width(),
                         patch.height(), GL_RGBA, GL_UNSIGNED_BYTE, patch.constBits());
    gl_->glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    gl_->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  }
  gl_->glBindTexture(GL_TEXTURE_2D, 0);
}

void GlMapView::syncImageTextures()
{
  if (gl_ == nullptr || imageProgram_ == nullptr)
  {
    return;
  }

  QSet<quint64> live;
  for (const MapImageLayer& layer : imageLayers_)
  {
    if (layer.isValid())
    {
      live.insert(layer.id);
    }
  }

  // 已移除/失效图层：删纹理。
  for (auto it = imageTextures_.begin(); it != imageTextures_.end();)
  {
    if (!live.contains(it.key()))
    {
      if (it->name != 0)
      {
        gl_->glDeleteTextures(1, &it->name);
      }
      for (int i = pendingImagePatches_.size() - 1; i >= 0; --i)
      {
        if (pendingImagePatches_.at(i).id == it.key())
        {
          pendingImagePatches_.removeAt(i);
        }
      }
      it = imageTextures_.erase(it);
    }
    else
    {
      ++it;
    }
  }

  // 新增图层或像素 revision 变化：重传。只改 worldRect 不需要重传。
  for (const MapImageLayer& layer : imageLayers_)
  {
    if (!layer.isValid())
    {
      continue;
    }
    // 灰度掩码图与 RGBA 点图使用不同纹理格式/取样方式；格式变化也要重传。
    const bool expectedLumaMask = !layer.image.hasAlphaChannel();
    auto existing = imageTextures_.find(layer.id);
    if (existing != imageTextures_.end() && existing->name != 0 &&
        existing->revision == layer.revision &&
        existing->lumaMask == expectedLumaMask)
    {
      continue;
    }

    const unsigned int oldName = existing != imageTextures_.end() ? existing->name : 0;
    // 整图即将重传：该层旧的局部补丁已无意义，丢弃避免重复/陈旧。
    for (int i = pendingImagePatches_.size() - 1; i >= 0; --i)
    {
      if (pendingImagePatches_.at(i).id == layer.id)
      {
        pendingImagePatches_.removeAt(i);
      }
    }
    const UploadedImageTexture uploaded = uploadImageLayerTexture(layer);
    if (oldName != 0)
    {
      gl_->glDeleteTextures(1, &oldName);
    }
    if (uploaded.name == 0)
    {
      imageTextures_.remove(layer.id);
      continue;
    }

    ImageTexture texture;
    texture.name = uploaded.name;
    texture.revision = layer.revision;
    texture.lumaMask = uploaded.lumaMask;
    texture.sourceWidth = uploaded.sourceWidth;
    texture.sourceHeight = uploaded.sourceHeight;
    texture.uploadedWidth = uploaded.uploadedWidth;
    texture.uploadedHeight = uploaded.uploadedHeight;
    imageTextures_.insert(layer.id, texture);
  }
}

GlMapView::UploadedImageTexture GlMapView::uploadImageLayerTexture(
    const MapImageLayer& layer)
{
  UploadedImageTexture uploaded;
  if (gl_ == nullptr || layer.image.isNull())
  {
    return uploaded;
  }

  // 带 alpha 的图（透明背景点图）按 RGBA 上传，直接用 alpha；
  // 不带 alpha 的灰度图按单通道掩码上传，alpha=1-luma（兼容旧障碍栅格）。
  const bool useRgba = layer.image.hasAlphaChannel();
  const QImage::Format targetFormat =
      useRgba ? QImage::Format_RGBA8888 : QImage::Format_Grayscale8;
  const int sourceWidth = layer.image.width();
  const int sourceHeight = layer.image.height();
  QImage image = layer.image;
  if (image.format() != targetFormat)
  {
    image = image.convertToFormat(targetFormat);
  }
  if (image.isNull())
  {
    return uploaded;
  }

  // 驱动纹理上限（常见 8192/16384）：超过时缩小后上传，世界矩形保持不变，
  // 即图片在画布上被拉伸显示，不会因为超限整层消失。
  GLint maxTextureSize = 0;
  gl_->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
  if (maxTextureSize > 0 &&
      (image.width() > maxTextureSize || image.height() > maxTextureSize))
  {
    image = image.scaled(maxTextureSize, maxTextureSize, Qt::KeepAspectRatio,
                         Qt::SmoothTransformation);
    if (image.format() != targetFormat)
    {
      image = image.convertToFormat(targetFormat);
    }
  }
  if (image.isNull() || image.width() <= 0 || image.height() <= 0)
  {
    return uploaded;
  }

  unsigned int texture = 0;
  gl_->glGenTextures(1, &texture);
  if (texture == 0)
  {
    return uploaded;
  }

  const int bytesPerPixel = useRgba ? 4 : 1;
  gl_->glBindTexture(GL_TEXTURE_2D, texture);
  gl_->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  // QImage 每行按 32 位对齐；GL_UNPACK_ROW_LENGTH 以像素为单位。
  gl_->glPixelStorei(GL_UNPACK_ROW_LENGTH, image.bytesPerLine() / bytesPerPixel);
  if (useRgba)
  {
    gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width(), image.height(), 0, GL_RGBA,
                      GL_UNSIGNED_BYTE, image.constBits());
  }
  else
  {
    gl_->glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, image.width(), image.height(), 0, GL_RED,
                      GL_UNSIGNED_BYTE, image.constBits());
  }
  gl_->glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  gl_->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  gl_->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gl_->glBindTexture(GL_TEXTURE_2D, 0);

  uploaded.name = texture;
  uploaded.lumaMask = !useRgba;
  uploaded.sourceWidth = sourceWidth;
  uploaded.sourceHeight = sourceHeight;
  uploaded.uploadedWidth = image.width();
  uploaded.uploadedHeight = image.height();
  return uploaded;
}

void GlMapView::uploadGrid()
{
  gridVertices_.clear();

  const QRectF visible = camera_.visibleWorldRect();
  if (visible.isEmpty())
  {
    return;
  }

  // 选择"屏幕上约 60 px 一格"的整数幂网格间距。
  double spacing = std::pow(10.0, std::ceil(std::log10(60.0 / camera_.scale())));
  if (!(spacing > 0.0))
  {
    spacing = 1.0;
  }

  const double margin = spacing * 2.0;
  const double minX = std::floor((visible.left() - margin) / spacing) * spacing;
  const double maxX = std::ceil((visible.right() + margin) / spacing) * spacing;
  const double minY = std::floor((visible.top() - margin) / spacing) * spacing;
  const double maxY = std::ceil((visible.bottom() + margin) / spacing) * spacing;

  const double countX = (maxX - minX) / spacing;
  const double countY = (maxY - minY) / spacing;
  if (countX * countY > 40000.0)
  {
    return;  // 防止异常缩放导致构造巨大缓冲
  }

  auto toRgba = [](const QColor& color) {
    return Rgba{static_cast<float>(color.redF()), static_cast<float>(color.greenF()),
                static_cast<float>(color.blueF()), static_cast<float>(color.alphaF())};
  };
  const Rgba minor = toRgba(palette_.gridMinor);
  const Rgba axisX = toRgba(palette_.axisX);
  const Rgba axisY = toRgba(palette_.axisY);

  auto appendLine = [&](double x1, double y1, double x2, double y2, const Rgba& color) {
    gridVertices_ << static_cast<float>(x1) << static_cast<float>(y1) << 0.0f << color.r
                  << color.g << color.b << color.a;
    gridVertices_ << static_cast<float>(x2) << static_cast<float>(y2) << 0.0f << color.r
                  << color.g << color.b << color.a;
  };

  for (int i = 0; i <= static_cast<int>(countX); ++i)
  {
    const double x = minX + i * spacing;
    const bool isAxis = std::abs(x) < spacing * 1e-3;
    appendLine(x, minY, x, maxY, isAxis ? axisY : minor);
  }
  for (int i = 0; i <= static_cast<int>(countY); ++i)
  {
    const double y = minY + i * spacing;
    const bool isAxis = std::abs(y) < spacing * 1e-3;
    appendLine(minX, y, maxX, y, isAxis ? axisX : minor);
  }
}

void GlMapView::drawMesh(Mesh& mesh, const QVector<float>& instances, int instanceCount,
                         const QVector4D& lightDirection)
{
  if (!mesh.ready || instanceCount <= 0 || instances.isEmpty())
  {
    return;
  }

  gl_->glUseProgram(instancedProgram_->programId());
  instancedProgram_->setUniformValue("uViewProj", renderViewProjection());
  instancedProgram_->setUniformValue("uLight", lightDirection);

  mesh.vao.bind();

  instanceVbo_.bind();
  instanceVbo_.allocate(instances.constData(),
                        instances.size() * static_cast<int>(sizeof(float)));

  const int stride = kInstanceStride * static_cast<int>(sizeof(float));
  for (int column = 0; column < 4; ++column)
  {
    const int location = 2 + column;
    gl_->glEnableVertexAttribArray(location);
    gl_->glVertexAttribPointer(location, 4, GL_FLOAT, GL_FALSE, stride,
                               reinterpret_cast<void*>(column * 4 * sizeof(float)));
    gl_->glVertexAttribDivisor(location, 1);
  }
  gl_->glEnableVertexAttribArray(6);
  gl_->glVertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, stride,
                             reinterpret_cast<void*>(16 * sizeof(float)));
  gl_->glVertexAttribDivisor(6, 1);

  gl_->glDrawElementsInstanced(GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_INT, nullptr,
                               instanceCount);

  for (int column = 0; column < 4; ++column)
  {
    gl_->glVertexAttribDivisor(2 + column, 0);
  }
  gl_->glVertexAttribDivisor(6, 0);

  instanceVbo_.release();
  mesh.vao.release();
  gl_->glUseProgram(0);
}

void GlMapView::drawFlat(const QVector<float>& vertices, int vertexCount, unsigned int mode)
{
  if (vertices.isEmpty() || vertexCount <= 0)
  {
    return;
  }

  gl_->glUseProgram(flatProgram_->programId());
  flatProgram_->setUniformValue("uViewProj", renderViewProjection());

  flatVao_.bind();
  flatVbo_.bind();
  flatVbo_.allocate(vertices.constData(),
                    vertices.size() * static_cast<int>(sizeof(float)));
  gl_->glDrawArrays(mode, 0, vertexCount);

  flatVbo_.release();
  flatVao_.release();
  gl_->glUseProgram(0);
}

namespace
{

/**
 * @brief 在给定位图内绘制停止点/充电点标识图标（需求 9）。
 *
 * 位置由 drawTexts() 根据图标请求的站点锚点计算（站点位置正上方一点点）；这里只
 * 负责画图：充电点=圆底白色闪电，停止点=八边形红底白色「停」。
 */
void drawStationIcon(QPainter& painter, const QRectF& iconRect, StationIconKind kind,
                     const QColor& color)
{
  if (kind == StationIconKind::None || iconRect.width() <= 0.0 || iconRect.height() <= 0.0)
  {
    return;
  }
  const QColor fill = color.isValid() ? color : QColor(0x9f, 0x28, 0xa9);

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(Qt::NoPen);
  if (kind == StationIconKind::Charge)
  {
    painter.setBrush(fill);
    painter.drawEllipse(iconRect.adjusted(0.5, 0.5, -0.5, -0.5));
    static constexpr qreal kBolt[][2] = {{0.60, 0.08}, {0.24, 0.55}, {0.46, 0.55},
                                         {0.36, 0.94}, {0.78, 0.43}, {0.54, 0.43}};
    QPolygonF bolt;
    for (const auto& point : kBolt)
    {
      bolt.append(QPointF(iconRect.left() + point[0] * iconRect.width(),
                          iconRect.top() + point[1] * iconRect.height()));
    }
    painter.setBrush(QColor(255, 255, 255));
    painter.drawPolygon(bolt);
  }
  else
  {
    QPainterPath octagon;
    const QPointF center = iconRect.center();
    const qreal radius = iconRect.width() / 2.0 - 0.5;
    constexpr double pi = 3.14159265358979323846;
    for (int index = 0; index < 8; ++index)
    {
      const qreal angle = pi / 8.0 + index * pi / 4.0;
      const QPointF point(center.x() + std::cos(angle) * radius,
                          center.y() + std::sin(angle) * radius);
      if (index == 0)
      {
        octagon.moveTo(point);
      }
      else
      {
        octagon.lineTo(point);
      }
    }
    octagon.closeSubpath();
    painter.setBrush(fill);
    painter.drawPath(octagon);
    QFont font = painter.font();
    font.setBold(true);
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(iconRect.width() * 0.62))));
    painter.setFont(font);
    painter.setPen(QColor(255, 255, 255));
    painter.drawText(iconRect, Qt::AlignCenter, QStringLiteral("停"));
  }
  painter.restore();
}

}  // namespace

void GlMapView::drawTexts(QPainter& painter, const QRect& viewport, double pixelSizeScale)
{
  if (geometry_.texts.isEmpty() || viewport.isEmpty())
  {
    return;
  }

  painter.setRenderHint(QPainter::TextAntialiasing, true);

  // 地图文字固定使用基础字体，不受 ant_ui.json 的 display.font_* 界面字体配置影响。
  // 需求 8：是否加粗走 CanvasPalette::stationLabelBold（局部拷贝，不能改坏全局基础字体）。
  QFont baseFont = FontSettings::baseFont();
  if (baseFont.family().isEmpty())
  {
    baseFont = painter.font();
  }
  baseFont.setBold(palette_.stationLabelBold);
  // 投影/裁剪/字号换算与分桶都在 layoutTexts 里完成（可单测、可基准）。
  // 旧视野导出沿用画布当前文字布局，只把 QPainter 目标换成更高的输出分辨率；
  // 标准 1 m 导出由目标相机决定字号/位置，且不继承当前屏幕 DPR（见下）。
  // 标准 1 m 刻度导出按目标图像自身像素排版，不能继承当前屏幕 DPR；旧的按当前
  // 相机投影导出保持原行为。
  const qreal dprForText =
      viewportSnapshotStandardMeters_ && viewportSnapshotComposing_ ? 1.0
                                                                    : devicePixelRatioF();
  const QVector<TextPlacement> placements =
      layoutTexts(geometry_.texts, camera_, viewport, dprForText, baseFont, pixelSizeScale);
  if (placements.isEmpty())
  {
    return;
  }

  QFont font = baseFont;
  int currentPixelSize = -1;
  qreal ascent = 0.0;
  const QRect viewportRect = viewport;
  const qreal iconScale =
      pixelSizeScale > 0.0 && std::isfinite(pixelSizeScale) ? pixelSizeScale : 1.0;
  for (const auto& placement : placements)
  {
    if (placement.pixelSize != currentPixelSize)
    {
      currentPixelSize = placement.pixelSize;
      font.setPixelSize(currentPixelSize);
      painter.setFont(font);
      ascent = QFontMetricsF(font).ascent();
    }
    // 需求 9：带标识图标的站点，图标画在站点位置正上方一点点，标签整体上移让位，
    // 避免图标压住站点名。图标尺寸跟随标签字号并夹在 [14,72]×pixelSizeScale。
    const bool hasIcon = placement.icon != StationIconKind::None;
    const qreal iconSize =
        hasIcon ? std::clamp<qreal>(placement.pixelSize * 1.25, 14.0 * iconScale,
                                    72.0 * iconScale)
                : 0.0;
    const qreal iconGap = hasIcon ? std::max<qreal>(3.0 * iconScale, iconSize * 0.2) : 0.0;
    const qreal labelShift = hasIcon ? iconSize + iconGap + 2.0 * iconScale : 0.0;
    // 标签在视口边缘时整体推入视口，避免站点 ID 只露出半截。
    // 未触发夹取时 baseline 与 placement.anchor（或图标让位后的位置）一致。
    QRectF textRect(placement.anchor.x(), placement.anchor.y() - labelShift - ascent,
                    placement.size.width(), placement.size.height());
    const qreal maxLeft =
        std::max<qreal>(qreal(0.0), viewportRect.width() - textRect.width());
    const qreal maxTop =
        std::max<qreal>(qreal(0.0), viewportRect.height() - textRect.height());
    const QPointF baseline(std::clamp(textRect.left(), qreal(0.0), maxLeft),
                           std::clamp(textRect.top(), qreal(0.0), maxTop) + ascent);
    // 浅色底上工具给的白色/浅色标签会看不清：给亮色文字加一层深色投影。
    // 只对亮色文字加，暗色文字在浅底本来就清楚，也避免无谓的绘制开销。
    if (placement.color.lightnessF() > 0.6)
    {
      painter.setPen(palette_.labelHalo);
      painter.drawText(baseline + QPointF(1.0, 1.0), placement.text);
    }
    painter.setPen(placement.color);
    painter.drawText(baseline, placement.text);
    if (hasIcon)
    {
      // 图标中心对准站点 x，底边比站点位置高 iconGap；屏幕空间绘制，始终清晰。
      const QPointF station =
          camera_.worldToScreen(QPointF(placement.iconWorld.x(), placement.iconWorld.y()));
      const qreal maxIconX = std::max<qreal>(0.0, viewportRect.width() - iconSize);
      const qreal maxIconY = std::max<qreal>(0.0, viewportRect.height() - iconSize);
      const qreal iconX =
          std::clamp(station.x() - iconSize * 0.5, qreal(0.0), maxIconX);
      const qreal iconY =
          std::clamp(station.y() - iconGap - iconSize, qreal(0.0), maxIconY);
      drawStationIcon(painter, QRectF(iconX, iconY, iconSize, iconSize), placement.icon,
                      placement.iconColor);
    }
  }
}

void GlMapView::drawVehicleImage(QPainter& painter)
{
  if (!vehiclePoseValid_ || !vehicleImageVisible())
  {
    return;
  }

  QTransform placement;
  if (!vehicleImageScreenTransform(camera_, vehicleImage_.size(), vehiclePoseX_, vehiclePoseY_,
                                   vehiclePoseYaw_, vehicleImageConfig_.lengthMeters,
                                   vehicleImageAnchor_, vehicleImageAdjust_, &placement))
  {
    return;
  }
  // 图片像素坐标直接用放置变换映射到屏幕逻辑像素；QPainter 负责 HiDPI/平滑缩放。
  painter.save();
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
  painter.setWorldTransform(placement);
  painter.drawImage(QPointF(0.0, 0.0), vehicleImage_);
  painter.restore();
}

void GlMapView::drawVehicleCenterDot(QPainter& painter, const QRect& viewport,
                                     double pixelSizeScale)
{
  if (!vehiclePoseValid_ || vehicleCenterDotConfig_.diameterPx <= 0)
  {
    return;
  }
  const std::optional<QPointF> center =
      vehicleCenterDotScreenPos(camera_, vehiclePoseX_, vehiclePoseY_);
  if (!center)
  {
    return;
  }
  // 位姿在视口外时不必画：既省一次叠加绘制，也避免透视 worldToScreen 的
  // (-1,-1)“视图外”哨兵在左上角留下半个红点。
  if (!QRectF(viewport).contains(*center))
  {
    return;
  }

  // 屏幕固定尺寸的参考点：直径来自 display.vehicle_center_dot_size（逻辑像素），
  // 不随地图缩放变化；整幅导出时换算到输出像素，避免小圆点变成大圆斑。
  const double dotScale = pixelSizeScale > 0.0 ? pixelSizeScale : 1.0;
  const double radius = vehicleCenterDotConfig_.diameterPx / 2.0 * dotScale;
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(Qt::NoPen);
  painter.setBrush(QColor(255, 0, 0, kVehicleCenterDotAlpha));
  painter.drawEllipse(*center, radius, radius);
  painter.restore();
}

// ---------------------------------------------------------------- 交互 --

void GlMapView::mousePressEvent(QMouseEvent* event)
{
  pressPos_ = event->pos();
  lastPos_ = pressPos_;
  clickCandidate_ = true;

  if (event->button() == Qt::LeftButton)
  {
    curveControlDragGesture_ = false;

    if (editModeActive_ && (event->modifiers() & Qt::ControlModifier))
    {
      if (curveControlModeActive_)
      {
        // 路径编辑期间 Ctrl+左键优先命中曲线控制点；框选快捷键暂时让位。
        // 工具命中后会同步 setCurveControlDragActive(true)，本次手势交给控制点。
        emit curveControlPointClicked(camera_.screenToWorld(QPointF(event->pos())), true);
        if (curveControlDragActive_)
        {
          curveControlDragGesture_ = true;
          clickCandidate_ = false;
        }
      }
      else
      {
        boxSelectArmed_ = true;
      }
    }
    else if (event->modifiers() & Qt::AltModifier)
    {
      // Alt+左键：平面旋转画布（俯视绕视图中心；透视只转 yaw）。
      // 不进入平移/点选路径，也不升级为框选。
      planeRotateDragging_ = true;
      clickCandidate_ = false;
    }
    else
    {
      leftDragging_ = true;
    }
  }
  else if (event->button() == Qt::MiddleButton)
  {
    middleDragging_ = true;
  }
  else if (event->button() == Qt::RightButton)
  {
    rightDragging_ = true;
  }

  emit mousePressedSignal(event);
  event->accept();
}

void GlMapView::mouseMoveEvent(QMouseEvent* event)
{
  if (planeRotateDragging_)
  {
    // Alt+左键：平面旋转。俯视绕视图中心转；透视只改 yaw（不抬俯仰）。
    // 先旋转再上报光标世界坐标，否则状态栏的 X/Y 会停留在旋转前的位置。
    const int dx = event->pos().x() - lastPos_.x();
    if (dx != 0)
    {
      if (camera_.mode() == ViewMode::TopDownOrtho)
      {
        camera_.rotateInPlaneBy(-dx * kPlaneRotateDegreesPerPixel);
      }
      else
      {
        camera_.rotateBy(-dx * kPlaneRotateDegreesPerPixel, 0.0);
      }
      emit cameraChanged();
      update();
    }
    emit mouseMovedSignal(event);
    emit worldMouseMovedSignal(camera_.screenToWorld(QPointF(event->pos())));
    lastPos_ = event->pos();
    event->accept();
    return;
  }

  emit mouseMovedSignal(event);
  emit worldMouseMovedSignal(camera_.screenToWorld(QPointF(event->pos())));

  if (curveControlModeActive_ && curveControlDragActive_ &&
      (event->buttons() & Qt::LeftButton))
  {
    emit curveControlMouseMoved(event->pos());
  }

  // 控制点拖拽手势由视图接管：不升级为框选，也不触发相机拖动/点选。
  if (curveControlDragGesture_ || curveControlDragActive_)
  {
    clickCandidate_ = false;
    lastPos_ = event->pos();
    event->accept();
    return;
  }

  const int dragDistance = (event->pos() - pressPos_).manhattanLength();
  if (dragDistance >= QApplication::startDragDistance())
  {
    clickCandidate_ = false;

    if (boxSelectArmed_ && !boxSelectActive_ && editModeActive_)
    {
      boxSelectArmed_ = false;
      boxSelectActive_ = true;
      boxSelectStart_ = pressPos_;
      emit boxSelectStarted(boxSelectStart_);
    }
  }

  if (boxSelectActive_)
  {
    boxSelectCurrent_ = event->pos();
    emit boxSelectUpdated(boxSelectCurrent_);
    update();
    event->accept();
    return;
  }

  const QPoint delta = event->pos() - lastPos_;

  if (leftDragging_)
  {
    if (camera_.mode() == ViewMode::TopDownOrtho)
    {
      camera_.panByPixels(delta.x(), delta.y());
      gridDirty_ = true;
    }
    else
    {
      camera_.rotateBy(-delta.x() * 0.4, delta.y() * 0.4);
    }
    emit cameraChanged();
    update();
  }
  else if (middleDragging_)
  {
    camera_.panByPixels(delta.x(), delta.y());
    gridDirty_ = true;
    emit cameraChanged();
    update();
  }

  lastPos_ = event->pos();
  event->accept();
}

void GlMapView::mouseReleaseEvent(QMouseEvent* event)
{
  if (planeRotateDragging_)
  {
    // 平面旋转手势结束：不产生点击选中，也不进入框选完成分支。
    planeRotateDragging_ = false;
    clickCandidate_ = false;

    // 接近 0° 时吸附回正，让标尺/角标回到"轴对齐"状态。
    if (camera_.mode() == ViewMode::TopDownOrtho && camera_.hasPlaneRotation())
    {
      const double degrees = camera_.planeRotationDegrees();
      if (degrees < kPlaneRotationSnapDegrees ||
          degrees > 360.0 - kPlaneRotationSnapDegrees)
      {
        camera_.setPlaneRotation(0.0);
        emit cameraChanged();
        update();
      }
    }
  }

  if (event->button() == Qt::LeftButton &&
      (curveControlDragGesture_ || curveControlDragActive_))
  {
    curveControlDragGesture_ = false;
    clickCandidate_ = false;
    boxSelectArmed_ = false;
    // 由工具完成坐标回填/预览提交；随后本地也清一次，避免信号接收方未清理时残留。
    emit curveControlDragEnded();
    curveControlDragActive_ = false;
  }
  else if (boxSelectActive_)
  {
    boxSelectActive_ = false;
    boxSelectArmed_ = false;
    emit boxSelectFinished(std::vector<int>());
    update();
  }
  else if (clickCandidate_)
  {
    const QPointF world = camera_.screenToWorld(QPointF(event->pos()));
    if (event->button() == Qt::LeftButton)
    {
      if (event->modifiers() & Qt::ControlModifier)
      {
        emit ctrlClickSignal(world, event->pos());
      }
      else
      {
        emit leftClickSignal(world);
      }
    }
    else if (event->button() == Qt::RightButton)
    {
      emit rightClickSignal(world, event->pos());
    }
  }

  leftDragging_ = false;
  middleDragging_ = false;
  rightDragging_ = false;
  clickCandidate_ = false;
  boxSelectArmed_ = false;

  emit mouseReleasedSignal(event);
  event->accept();
}

void GlMapView::wheelEvent(QWheelEvent* event)
{
  const double steps = event->angleDelta().y() / 120.0;
  if (std::abs(steps) < 1e-6)
  {
    event->accept();
    return;
  }
  const double factor = std::pow(1.2, steps);

  if (camera_.mode() == ViewMode::TopDownOrtho)
  {
    // 以光标下的世界点为锚点缩放，避免"缩放时目标跑掉"。
    const QPoint pos = event->pos();
    const QPointF before = camera_.screenToWorld(QPointF(pos));
    camera_.zoomBy(factor);
    const QPointF after = camera_.screenToWorld(QPointF(pos));
    camera_.setCenter(camera_.center().x() + (before.x() - after.x()),
                      camera_.center().y() + (before.y() - after.y()));
  }
  else
  {
    camera_.setPerspectiveDistance(camera_.perspectiveDistance() / factor);
  }

  gridDirty_ = true;
  // 线宽的世界下限按当前缩放算，缩放后必须重建几何，否则全景时线会变细。
  markersDirty_ = true;
  emit cameraChanged();
  update();
  event->accept();
}

void GlMapView::contextMenuEvent(QContextMenuEvent* event)
{
  // 菜单定位必须用 Qt 给的 globalPos：这是唯一没有二次换算误差的来源。
  // 用鼠标按下/松开的位置自己 mapToGlobal，在嵌套布局与 HiDPI 下都可能偏。
  const QPointF world = camera_.screenToWorld(QPointF(event->pos()));
  emit contextMenuRequested(world, event->globalPos());
  event->accept();
}

void GlMapView::keyPressEvent(QKeyEvent* event)
{
  emit keyPressedSignal(event->key(), event->modifiers());
  event->accept();
}

void GlMapView::keyReleaseEvent(QKeyEvent* event)
{
  emit keyReleasedSignal(event->key(), event->modifiers());
  event->accept();
}

}  // namespace view
}  // namespace ant_ui
