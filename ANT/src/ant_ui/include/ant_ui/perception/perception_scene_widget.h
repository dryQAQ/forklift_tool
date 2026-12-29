/**
 * @file perception_scene_widget.h
 * @brief 感知控制台的 Qt OpenGL 3.3 Core 场景。
 *
 * 仅绘制服务端/模型提供的显示几何；不订阅话题、不开 ROS/TF，也不做区域
 * 筛选或点云采样。点云到达这里时已经是 base_link 下、预算内的显示结果。
 */
#ifndef ANT_UI_PERCEPTION_PERCEPTION_SCENE_WIDGET_H
#define ANT_UI_PERCEPTION_PERCEPTION_SCENE_WIDGET_H

#include "ant_ui/perception/perception_types.h"

#include <QHash>
#include <QMatrix4x4>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>
#include <QPoint>
#include <QVector>
#include <QVector3D>

namespace ant_ui
{
namespace perception
{

class PerceptionSceneWidget final : public QOpenGLWidget,
                                     protected QOpenGLFunctions_3_3_Core
{
  Q_OBJECT

public:
  explicit PerceptionSceneWidget(QWidget* parent = nullptr);
  ~PerceptionSceneWidget() override;

  void setConfig(const PerceptionConfig& config);
  const PerceptionConfig& config() const { return config_; }
  void setLiveClouds(const QHash<QString, QVector<Point3f>>& clouds, bool intrusion);
  void setIntrusionCloud(const QVector<Point3f>& points);
  void setCalibrationCloud(const QVector<Point3f>& points);
  void clearIntrusionCloud();
  void clearCalibrationCloud();
  void setShowZones(bool show);
  void setShowRoute(bool show);
  void setShowIntrusionCloud(bool show);
  void setShowCalibrationCloud(bool show);
  void setSelection(const QString& directionId, const QString& groupId);
  /** 加载已导入的 STL 缓存；只负责显示，不改写车辆调整参数。 */
  bool loadVehicleModelFile(const QString& path, QString* error = nullptr,
                            const QString& displayName = QString());
  void clearVehicleModel();
  bool hasVehicleModel() const { return vehicleModelTriangleCount_ > 0; }
  QString vehicleModelName() const { return vehicleModelName_; }
  int vehicleModelTriangleCount() const { return vehicleModelTriangleCount_; }

  void setTopView(bool topView);
  bool isTopView() const { return topView_; }
  void resetView();
  bool isOpenGLAvailable() const { return glReady_; }
  QString openGLMessage() const { return glMessage_; }
  int intrusionPointCount() const { return intrusionCloud_.size() + (liveIntrusion_ ? liveCount_ : 0); }
  int calibrationPointCount() const { return calibrationCloud_.size() + (liveIntrusion_ ? 0 : liveCount_); }

signals:
  void renderInfoChanged();
  void protectionBoxPicked(const QString& direction, const QString& group, const QString& boxId);
  void routeZonePicked(bool decel);

protected:
  void initializeGL() override;
  void resizeGL(int width, int height) override;
  void paintGL() override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;

private:
  struct Batch
  {
    unsigned int vao{0};
    unsigned int vbo{0};
    int vertices{0};
  };
  void releaseGl();
  bool ensureProgram();
  void uploadBatch(Batch* batch, const QVector<float>& data);
  void drawBatch(const Batch& batch, unsigned int mode);
  void rebuildGeometry();
  void rebuildCloudGeometry();
  void rebuildLiveGeometry();
  QHash<QString, QVector<Point3f>> liveClouds_;
  QHash<QString, Batch> liveBatches_;
  bool liveIntrusion_{false};
  int liveCount_{0};
  void rebuildVehicleGeometry();
  void rebuildGrid(QVector<float>* lines) const;
  QMatrix4x4 viewProjection() const;
  QVector3D sceneCenter() const;
  void fitCamera();
  void panByPixels(const QPoint& delta);
  void pickBox(const QPoint& position);

  PerceptionConfig config_;
  QVector<Point3f> intrusionCloud_;
  QVector<Point3f> calibrationCloud_;
  QString selectedDirection_;
  QString selectedGroup_;
  bool showZones_{true};
  bool showRoute_{true};
  bool showIntrusionCloud_{true};
  bool showCalibrationCloud_{true};
  bool topView_{false};
  bool cameraInitialized_{false};
  bool geometryDirty_{true};
  bool cloudDirty_{true};
  bool vehicleGeometryDirty_{false};
  bool glReady_{false};
  QString glMessage_;
  bool mousePressed_{false};
  bool mouseMoved_{false};
  Qt::MouseButton dragButton_{Qt::NoButton};
  QPoint pressPosition_;
  QPoint lastPosition_;
  float yawDeg_{38.0f};
  float pitchDeg_{32.0f};
  float distance_{9.0f};
  float orthoHalfHeight_{5.5f};
  QVector3D target_{0.0f, 0.0f, 0.6f};

  QOpenGLShaderProgram* program_{nullptr};
  Batch lines_;
  Batch fills_;
  Batch intrusionPoints_;
  Batch calibrationPoints_;
  Batch vehicleMesh_;
  QVector<float> vehicleMeshFill_;
  QString vehicleModelName_;
  int vehicleModelTriangleCount_{0};
};

}  // namespace perception
}  // namespace ant_ui

#endif  // ANT_UI_PERCEPTION_PERCEPTION_SCENE_WIDGET_H
