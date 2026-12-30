/**
 * @file ndt_init_pose_dialog.h
 * @brief 初始化位置对话框：手动填写位姿并写入 NDT 初始定位文件
 */
#ifndef FORKLIFT_NAV_DEPLOY_NDT_INIT_POSE_DIALOG_H
#define FORKLIFT_NAV_DEPLOY_NDT_INIT_POSE_DIALOG_H

#include <QDialog>
#include <QPoint>
#include <QString>
#include <array>

#include "forklift_nav_deploy/ui/ndt_init_pose_writer.h"

class QGridLayout;
class QLineEdit;
class QMouseEvent;

namespace forklift_nav {

/**
 * 7 个数值分别对应 position.x/y/z 与 orientation.x/y/z/w。
 * 数值按输入原文写入，不做归一化等任何变换；文件中其他数据原样保留。
 * 整个窗体都可按住左键拖动。
 */
class NdtInitPoseDialog : public QDialog {
  Q_OBJECT

 public:
  NdtInitPoseDialog(const NdtInitPose& initial, const QString& filePath,
                    QWidget* parent = nullptr);

  /** 把位姿回填到输入框（“使用当前车辆位姿”时调用）。 */
  void setPose(const NdtInitPose& pose);

  /** 解析输入框；任一数值非法时返回 false 并写入 error。 */
  bool parsePose(NdtInitPose* pose, QString* error) const;

  /** 保存成功后为 true，resultMessage 保存提示文本。 */
  bool wroteFile() const { return wroteFile_; }
  QString resultMessage() const { return resultMessage_; }

  /** 以非模态独立窗口显示：不阻塞主界面，可自由拖动。 */
  void openModeless(QWidget* owner);

 signals:
  /** 用户点击“使用当前车辆位姿”，由调用方提供最新位姿。 */
  void currentPoseRequested();

 protected:
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;

 private slots:
  void onSave();
  void onUseCurrentPose();

 private:
  void setupUi();
  QLineEdit* addField(QGridLayout* grid, int row, const QString& label, int index);

  QString filePath_;
  std::array<QLineEdit*, 7> fields_{{nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr}};
  QPoint dragOffset_;
  bool dragging_ = false;
  bool wroteFile_ = false;
  QString resultMessage_;
};

/**
 * 以非模态方式打开“初始化位置”对话框并立即返回：主界面保持可操作，
 * 对话框是独立窗口，可自由拖动。保存成功后写入 NDT 初始定位文件并提示，
 * 对话框自行关闭释放；同一时间只会存在一个对话框。
 * 预填顺序：最近一帧 /current_pose -> 文件中已有位姿 -> 默认值。
 */
void showNdtInitPoseDialog(QWidget* parent);

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_NDT_INIT_POSE_DIALOG_H
