/**
 * @file init_vehicle_pose_dialog.h
 * @brief 「初始化位置」弹窗：位置 + 四元数，读写车体 ndt_init_pose.yaml
 *
 * 弹窗只负责编辑与展示，不关心文件在车体还是本机：读写通过构造时注入的
 * 回调完成。这样页面可以选 RemoteVehicleFs（异步）或 LocalFs（本机），
 * 测试可以注入内存假文件，三者共用同一套 UI/校验逻辑。
 */
#ifndef ANT_UI_UI_INIT_VEHICLE_POSE_DIALOG_H
#define ANT_UI_UI_INIT_VEHICLE_POSE_DIALOG_H

#include <QByteArray>
#include <QString>

#include <functional>

#include "ant_ui/tool/ndt_init_pose.h"
#include "ant_ui/ui/ant_dialog.h"

class QDoubleSpinBox;
class QLabel;
class QPushButton;

namespace ant_ui
{
namespace ui
{

class InitVehiclePoseDialog final : public AntDialog
{
  Q_OBJECT

public:
  using ReadCallback =
      std::function<void(bool ok, const QByteArray& data, const QString& error)>;
  using WriteCallback = std::function<void(bool ok, const QString& error)>;
  using ReadFn = std::function<void(ReadCallback callback)>;
  using WriteFn = std::function<void(const QByteArray& content,
                                     const QByteArray& expectedSha256,
                                     WriteCallback callback)>;

  /**
   * @param displayPath 显示在「写入文件：」后的车体/本机路径。
   * @param read        异步读取原文件；失败时 error 里用 not-found 表示文件不存在。
   * @param write        异步写入；expectedSha256 为空表示文件原本不存在。
   * @param initial      读取完成前/文件不存在时的预填值。
   * @param currentPose  取最近一次完整车体位姿；没有有效位姿返回 false。
   */
  InitVehiclePoseDialog(QString displayPath, ReadFn read, WriteFn write,
                        tool::NdtInitPose initial,
                        std::function<bool(tool::NdtInitPose*)> currentPose,
                        QWidget* parent = nullptr);

  /** @brief 保存成功后的位姿；取消或失败时返回构造时的预填值。 */
  tool::NdtInitPose pose() const { return pose_; }

  QString displayPath() const { return displayPath_; }

protected:
  /** @brief 写入期间禁止 Esc/关闭按钮退出，避免车体写入与界面状态不一致。 */
  void reject() override;

private:
  void buildUi();
  void loadFile();
  void fillFromCurrentPose();
  void startSave();
  void finishSave(bool ok, const QString& error);
  void setBusy(bool busy, bool lockCancel);
  void setStatus(const QString& text, bool error = false);
  void applyValues(const tool::NdtInitPose& pose);
  tool::NdtInitPose currentValues() const;

  QString displayPath_;
  ReadFn read_;
  WriteFn write_;
  std::function<bool(tool::NdtInitPose*)> currentPose_;

  QByteArray original_;
  QByteArray expectedHash_;
  tool::NdtInitPose pose_;
  tool::NdtInitPose pendingPose_;

  bool readReady_{false};
  bool busy_{false};
  bool lockCancel_{false};

  QLabel* pathLabel_{nullptr};
  QLabel* statusLabel_{nullptr};
  QDoubleSpinBox* positionX_{nullptr};
  QDoubleSpinBox* positionY_{nullptr};
  QDoubleSpinBox* positionZ_{nullptr};
  QDoubleSpinBox* orientationX_{nullptr};
  QDoubleSpinBox* orientationY_{nullptr};
  QDoubleSpinBox* orientationZ_{nullptr};
  QDoubleSpinBox* orientationW_{nullptr};
  QPushButton* fillButton_{nullptr};
  QPushButton* cancelButton_{nullptr};
  QPushButton* saveButton_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_INIT_VEHICLE_POSE_DIALOG_H
