/**
 * @file editor_point_cloud_controller.h
 * @brief 工具 EditorPointCloudController 的单进程替身（兼容层，非工具源码）
 *
 * 工具版本依赖 PCL（装载）与 OpenCV（出图）。ant_ui 两者都不引入：
 *   - 导入：走 `ant_ui::view::loadPointCloudFile()`（PCD/PLY 自研解析），
 *     结果推给当前画布替身；
 *   - 出图：`QOpenGLWidget::grab()` 后存 PNG。
 *
 * 公开签名与工具一致，工具编辑器因此不用改一行。
 */
#ifndef FORKLIFT_NAV_DEPLOY_EDITOR_POINT_CLOUD_CONTROLLER_H
#define FORKLIFT_NAV_DEPLOY_EDITOR_POINT_CLOUD_CONTROLLER_H

#include <functional>

#include <QObject>
#include <QPointer>
#include <QString>

// QPointer<RvizEmbedWidget> 需要完整类型：QPointer 内部要把它 static_cast 到
// QObject*，仅前向声明会编译失败（qmake 会对每个头生成 moc TU，必然踩到）。
#include "forklift_nav_deploy/ui/rviz_embed_widget.h"

class QWidget;
class QProgressDialog;

namespace ant_ui
{
namespace view
{
class PointCloudGridExportWorker;
}  // namespace view
}  // namespace ant_ui

namespace forklift_nav
{

class EditorPointCloudController : public QObject
{
  Q_OBJECT

public:
  using LogCallback = std::function<void(const QString&, const QString&)>;

  explicit EditorPointCloudController(QObject* parent = nullptr);
  ~EditorPointCloudController() override;

  /** @brief 绑定画布（导入的点云直接推给它）。 */
  void setCanvas(RvizEmbedWidget* canvas) { canvas_ = canvas; }

  void importPointCloud(QWidget* dialogParent, int currentFloor, QString* lastDirectory,
                        const LogCallback& log = LogCallback());
  void exportImage(QWidget* dialogParent, const LogCallback& log = LogCallback());

private:
  QPointer<RvizEmbedWidget> canvas_;
  /** @brief 正在进行的点云栅格导出（同一时间最多一个）。 */
  ant_ui::view::PointCloudGridExportWorker* exportWorker_{nullptr};
  /** @brief 导出进度框；导出结束时关闭并 deleteLater。父窗口先销毁时自动变空。 */
  QPointer<QProgressDialog> exportProgress_;
};

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_EDITOR_POINT_CLOUD_CONTROLLER_H
