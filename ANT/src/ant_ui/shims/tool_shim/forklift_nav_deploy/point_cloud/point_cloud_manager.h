/**
 * @file point_cloud_manager.h
 * @brief 工具 PointCloudManager 的单进程替身（兼容层，非工具源码）
 *
 * 工具里这个类基于 PCL，负责多楼层点云的装载与发布。ant_ui 不需要 PCL：
 *   - 装载由 ant_ui 的 `view::loadPointCloudFile()` 完成（PCD/PLY 自研解析）；
 *   - 显示由当前 RvizEmbedWidget 替身直接推给 GlMapView。
 *
 * 工具的编辑器只用到两个静态入口（`instance()` 与 `setCurrentFloor()`），
 * 因此这里只提供同样签名的最小实现，其余成员一概不提供——一旦有文件用到，
 * 编译期就会失败，而不是静默走一条不存在的路径。
 */
#ifndef FORKLIFT_NAV_DEPLOY_POINT_CLOUD_MANAGER_H
#define FORKLIFT_NAV_DEPLOY_POINT_CLOUD_MANAGER_H

#include <QObject>
#include <QString>

namespace forklift_nav
{

class PointCloudManager : public QObject
{
  Q_OBJECT

public:
  /** @brief 与工具同名常量：不区分楼层（任何楼层都可见）。 */
  static constexpr int kAllFloors = 0;

  static PointCloudManager& instance();

  /** @brief 记录当前楼层；变化时发 currentFloorChanged，供画布重新挑选该层点云。 */
  void setCurrentFloor(int floor);
  int currentFloor() const { return current_floor_; }

signals:
  /** @brief 当前楼层变了：点云图层据此重新按楼层过滤显示。 */
  void currentFloorChanged(int floor);
  /** @brief 点云装载完成（工具里用于刷新显示）。 */
  void pointCloudLoaded(const QString& path, int floor);
  void pointCloudRemoved(const QString& path, int floor);

private:
  explicit PointCloudManager(QObject* parent = nullptr);

  int current_floor_{1};
};

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_POINT_CLOUD_MANAGER_H
