/**
 * @file point_cloud_worker.h
 * @brief 点云解析工作线程：PCD/PLY/xyz 数组解析不占用 GUI 线程。
 *
 * latest-only：只保留最后一次请求的结果；旧请求即使解析完成也会被丢弃，
 * 避免大 PCD 连续推送时队列无限增长。
 */
#ifndef ANT_UI_VIEW_POINT_CLOUD_WORKER_H
#define ANT_UI_VIEW_POINT_CLOUD_WORKER_H

#include <QByteArray>
#include <QJsonArray>
#include <QObject>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <cstdint>
#include <functional>

#include "ant_ui/view/point_cloud.h"

namespace ant_ui
{
namespace view
{

class PointCloudTask;

class PointCloudWorker : public QObject
{
  Q_OBJECT

public:
  explicit PointCloudWorker(QObject* parent = nullptr);
  ~PointCloudWorker() override;

  /** @brief 异步解析 PCD/PLY 字节；formatHint 可为空（按文件头判断）。 */
  quint64 loadBytes(const QByteArray& data, const QString& formatHint);
  /** @brief 异步解析 xyz 点数组（[[x,y,z],...]）。 */
  quint64 loadPoints(const QJsonArray& points);

  using FileCallback = std::function<void(bool ok, const PointCloudLoadResult& result)>;
  /**
   * @brief 异步读取并解析文件（读盘也在 worker 线程）。
   *
   * 用于「导入点云」：大 PCD/PLY 不在 GUI 线程读文件/解析。
   * 回调在对象线程（通常是 GUI）触发一次。
   * maxPoints=0 表示不按点数做体素降采样（pcd转png 的文件转换使用）；
   * 默认 200000 保持原有导入行为。
   */
  quint64 loadFile(const QString& path, const QString& formatHint, FileCallback callback,
                   std::size_t maxPoints = 200000);

  /** @brief 丢弃当前未完成请求；之后完成的结果不再发出信号。 */
  void cancel();

  /**
   * @brief 内部投递入口：worker 线程完成任务后切回对象线程调用。
   *
   * 公开仅因为 QRunnable 的 lambda 需要访问；业务代码不要直接调用。
   */
  void deliver(quint64 token, const PointCloudLoadResult& result);
  /** @brief 内部投递入口：文件加载完成后切回对象线程。 */
  void deliverFile(quint64 token, const PointCloudLoadResult& result, FileCallback callback);

signals:
  /**
   * @brief 解析完成；token 为最后一次请求时才有业务意义。
   *
   * 该信号在 worker 所属线程（通常是 GUI 线程）发出，接收方可直接更新界面。
   */
  void loaded(quint64 token, ant_ui::view::PointCloudLoadResult result);

private:
  friend class PointCloudTask;

  QThreadPool pool_;
  std::atomic<quint64> nextToken_{1};
  std::atomic<quint64> latestToken_{0};
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_POINT_CLOUD_WORKER_H
