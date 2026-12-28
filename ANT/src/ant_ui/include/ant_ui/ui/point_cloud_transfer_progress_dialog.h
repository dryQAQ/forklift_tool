/**
 * @file point_cloud_transfer_progress_dialog.h
 * @brief 点云导入/导出共用的进度窗口。
 */
#ifndef ANT_UI_UI_POINT_CLOUD_TRANSFER_PROGRESS_DIALOG_H
#define ANT_UI_UI_POINT_CLOUD_TRANSFER_PROGRESS_DIALOG_H

#include <QDialog>
#include <QString>

class QLabel;
class QPushButton;

namespace ant_ui
{
namespace ui
{

class MaterialProgressBar;

class PointCloudTransferProgressDialog final : public QDialog
{
  Q_OBJECT

public:
  explicit PointCloudTransferProgressDialog(const QString& title, QWidget* parent = nullptr);
  /** @brief Esc/关闭键在可取消时转为取消请求，否则忽略；代码完成时用 hide()。 */
  void reject() override;

  void setStage(const QString& stage);
  void setDetail(const QString& detail);
  /** @brief 确定进度：completed / total，0 自动切换为不确定动画。 */
  void setProgress(int completed, int total);
  void setIndeterminate();
  void setCancelable(bool cancelable);
  void reloadTheme();

signals:
  void cancelRequested();

private:
  QLabel* stageLabel_{nullptr};
  QLabel* detailLabel_{nullptr};
  QLabel* valueLabel_{nullptr};
  MaterialProgressBar* bar_{nullptr};
  QPushButton* cancelButton_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_POINT_CLOUD_TRANSFER_PROGRESS_DIALOG_H
