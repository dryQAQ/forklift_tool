#ifndef ANT_UI_UI_VEHICLE_LOG_PROGRESS_DIALOG_H
#define ANT_UI_UI_VEHICLE_LOG_PROGRESS_DIALOG_H

#include <QDialog>
#include <QString>

#include <array>

class QFrame;
class QLabel;
class QTimer;

namespace ant_ui
{
namespace ui
{

class AntButton;
class MaterialProgressBar;

class VehicleLogProgressDialog final : public QDialog
{
  Q_OBJECT

public:
  explicit VehicleLogProgressDialog(QWidget* parent = nullptr);
  bool isActive() const;
  void setProgress(qint64 written, qint64 total, double bytesPerSecond);
  void setFinished(const QString& path, const QString& error);
  QWidget* createSummary(QWidget* parent, const QString& source);
  void showDetails();

signals:
  void cancelRequested();
  void summaryChanged();

private:
  enum class Phase { Preparing, Transferring, Saving, Completed, Cancelling, Cancelled, Failed };

  void setPhase(Phase phase, const QString& detail = {});
  void requestCancel();

  Phase phase_ = Phase::Preparing;
  int step_ = 0;
  int percent_ = 0;
  QString savedPath_;
  QLabel* status_ = nullptr;
  QLabel* written_ = nullptr;
  QLabel* speed_ = nullptr;
  QLabel* remaining_ = nullptr;
  QLabel* detail_ = nullptr;
  std::array<QFrame*, 4> halos_{};
  std::array<QFrame*, 4> dots_{};
  std::array<QLabel*, 4> steps_{};
  MaterialProgressBar* progress_ = nullptr;
  AntButton* cancel_ = nullptr;
  AntButton* open_ = nullptr;
  AntButton* close_ = nullptr;
  QTimer* inactivity_ = nullptr;
};

}  // namespace ui
}  // namespace ant_ui

#endif
