#include "forklift_nav_deploy/point_cloud/point_cloud_manager.h"

namespace forklift_nav
{

PointCloudManager::PointCloudManager(QObject* parent) : QObject(parent) {}

PointCloudManager& PointCloudManager::instance()
{
  static PointCloudManager manager;
  return manager;
}

void PointCloudManager::setCurrentFloor(int floor)
{
  if (current_floor_ == floor)
  {
    return;
  }
  current_floor_ = floor;
  // 画布替身在构造时连这个信号，据此重新按楼层挑选点云。
  // 地图侧的楼层切换由工具自己的 markerPublisher 处理，两边互不影响。
  emit currentFloorChanged(floor);
}

}  // namespace forklift_nav
