/**
 * @file viewport_image_export_job.h
 * @brief 点云导出的异步任务（按冻结规格分片渲染 + 后台 PNG 写入）
 *
 * GL 渲染必须留在 GUI 线程，所以任务不把 GL 搬到工作线程，而是按时间片逐块
 * 调用 IMapView 的点云导出快照接口并在块间让出事件循环；文字/标签统一绘制后，
 * PNG 编码与 QSaveFile 写盘放到独立线程。这样大图不会以一个阻塞调用占满
 * GUI 线程，取消也能在下一块瓦片前生效。
 *
 * 范围、相机、逻辑视口、像素比都在规格里冻结，任务启动时不再读取实时视图
 * 参数；俯视标准导出按 1 m = 80 px 的规格出图，透视回退保留捕获时的投影。
 *
 * 任务不弹任何对话框；页面通过 progressChanged/writingStarted/finished
 * 驱动进度窗、禁用取消和提示结果。
 */
#ifndef ANT_UI_VIEW_VIEWPORT_IMAGE_EXPORT_JOB_H
#define ANT_UI_VIEW_VIEWPORT_IMAGE_EXPORT_JOB_H

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QVector>

#include <memory>

#include "ant_ui/view/map_view.h"

class QThread;

namespace ant_ui
{
namespace view
{

class ViewportImageExportJob : public QObject
{
  Q_OBJECT

public:
  /**
   * @param view        画布；任务启动后按冻结规格建立快照
   * @param spec        点击导出时捕获的完整渲染规格（尺寸不设上限）
   * @param outputPath  最终 PNG 路径（调用方负责补 .png）
   */
  ViewportImageExportJob(IMapView* view, const PointCloudExportSpec& spec,
                         const QString& outputPath,
                         QObject* parent = nullptr);
  ~ViewportImageExportJob() override;

  /** @brief 启动渲染；可重复调用时忽略。 */
  void start();
  /** @brief 渲染阶段取消；写入 PNG 阶段忽略（写入是原子提交，不能安全打断）。 */
  void cancel();
  /** @brief 是否已进入后台写 PNG 阶段。 */
  bool isWritingPng() const { return writingPng_; }

signals:
  /** @brief 瓦片进度与当前阶段文案；total 为 0 表示阶段不可细分。 */
  void progressChanged(int completed, int total, const QString& stage);
  /** @brief 开始写 PNG：页面此时应禁用取消按钮。 */
  void writingStarted();
  /** @brief 任务结束；同一任务只发一次。 */
  void finished(bool ok, bool canceled, const QString& path, const QString& error);

private:
  struct SaveResult
  {
    bool ok{false};
    QString error;
  };

  void scheduleNextStep();
  void renderStep();
  void startPngWriter();
  void finishWithError(const QString& error);
  void finishCanceled();

  QPointer<IMapView> view_;
  PointCloudExportSpec spec_;
  QSize outputSize_;
  QString outputPath_;
  QImage image_;
  QVector<QRect> tiles_;
  int nextTile_{0};
  bool started_{false};
  bool done_{false};
  bool canceled_{false};
  bool writingPng_{false};
  QThread* writerThread_{nullptr};
  std::shared_ptr<SaveResult> saveResult_;
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_VIEWPORT_IMAGE_EXPORT_JOB_H
