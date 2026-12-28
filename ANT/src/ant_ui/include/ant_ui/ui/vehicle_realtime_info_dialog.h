/**
 * @file vehicle_realtime_info_dialog.h
 * @brief 车体实时信息弹窗：显示声光控制实时状态。
 *
 * 弹窗本身不访问车体文件或网络，只从调用方提供的快照刷新显示；这样页面负责
 * 异步读取声光配置与维护 active_code 新鲜度，弹窗可单独构造测试。
 */
#ifndef ANT_UI_UI_VEHICLE_REALTIME_INFO_DIALOG_H
#define ANT_UI_UI_VEHICLE_REALTIME_INFO_DIALOG_H

#include <QString>

#include <functional>

#include "ant_ui/ui/ant_dialog.h"
#include "forklift_nav_deploy/ui/vehicle_error_state.h"

class QLabel;
class QShowEvent;
class QHideEvent;
class QTimer;

namespace ant_ui
{
namespace ui
{

/** @brief 某次刷新所需的完整显示数据。 */
struct VehicleRealtimeInfoSnapshot
{
  forklift_nav::VehicleErrorState state;
  /** @brief 车体声光输出 YAML 的显示路径（未配置时为空）。 */
  QString configPath;
  /** @brief 正在读取车体声光配置；状态字段暂以读取中占位。 */
  bool loadingConfig{false};
};

class VehicleRealtimeInfoDialog final : public AntDialog
{
public:
  using SnapshotProvider = std::function<VehicleRealtimeInfoSnapshot()>;

  explicit VehicleRealtimeInfoDialog(SnapshotProvider provider, QWidget* parent = nullptr);
  ~VehicleRealtimeInfoDialog() override;

  /** @brief 立即按当前快照刷新一次（打开时与定时刷新共用）。 */
  void refreshNow();

protected:
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;

private:
  void buildUi();

  SnapshotProvider provider_;
  QTimer* refreshTimer_{nullptr};
  QLabel* headingLabel_{nullptr};
  QLabel* connectionLabel_{nullptr};
  QLabel* codeLabel_{nullptr};
  QLabel* levelLabel_{nullptr};
  QLabel* nameLabel_{nullptr};
  QLabel* descriptionLabel_{nullptr};
  QLabel* sourceLabel_{nullptr};
  QLabel* configLabel_{nullptr};
  QLabel* receivedLabel_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_VEHICLE_REALTIME_INFO_DIALOG_H
